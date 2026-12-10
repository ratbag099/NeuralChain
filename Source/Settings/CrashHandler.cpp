#include "Settings/CrashHandler.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <csignal>
#include <exception>

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <dbghelp.h>
 #include <psapi.h>
 #ifdef _MSC_VER
  #pragma comment (lib, "psapi.lib")
  #pragma comment (lib, "user32.lib")
 #endif
#endif

namespace CrashHandler
{
#ifndef _WIN32

void install (const std::string&, const std::string&, const std::string&) {}
void installSilentWorkerMode()                {}
bool reassert()                               { return false; }
void setHeartbeat (const std::string&)        {}
std::string processStats()                    { return {}; }
void simulateCrash()                          {}

#else

namespace
{
    // ---- state shared with the crash path (fixed buffers: no heap use while crashing) --------------------
    constexpr size_t heartbeatCapacity = 8192;
    char gHeartbeat[2][heartbeatCapacity] = {};
    std::atomic<int> gHeartbeatIndex { 0 };

    wchar_t gCrashDir[1024] = {};
    char gLogPath[1024] = {};
    char gVersion[64] = {};

    // only the standalone app calls install(): in a host (plugin build) or a worker, reassert() must not take over
    std::atomic<bool> gInstalled { false };

    constexpr size_t reportCapacity = 96 * 1024;
    char gReport[reportCapacity];
    size_t gReportLen = 0;

    void add (const char* fmt, ...)
    {
        if (gReportLen + 1 >= reportCapacity)
            return;

        va_list args;
        va_start (args, fmt);
        const int n = vsnprintf (gReport + gReportLen, reportCapacity - gReportLen, fmt, args);
        va_end (args);

        if (n > 0)
            gReportLen = (gReportLen + (size_t) n < reportCapacity) ? gReportLen + (size_t) n : reportCapacity - 1;
    }

    void wideToUtf8 (const wchar_t* in, char* out, size_t outSize)
    {
        if (outSize == 0)
            return;

        if (WideCharToMultiByte (CP_UTF8, 0, in, -1, out, (int) outSize, nullptr, nullptr) == 0)
            out[0] = 0;
    }

    const char* exceptionName (DWORD code)
    {
        switch (code)
        {
            case EXCEPTION_ACCESS_VIOLATION:        return "ACCESS_VIOLATION";
            case EXCEPTION_IN_PAGE_ERROR:           return "IN_PAGE_ERROR";
            case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:   return "ARRAY_BOUNDS_EXCEEDED";
            case EXCEPTION_DATATYPE_MISALIGNMENT:   return "DATATYPE_MISALIGNMENT";
            case EXCEPTION_FLT_DIVIDE_BY_ZERO:      return "FLT_DIVIDE_BY_ZERO";
            case EXCEPTION_FLT_INVALID_OPERATION:   return "FLT_INVALID_OPERATION";
            case EXCEPTION_ILLEGAL_INSTRUCTION:     return "ILLEGAL_INSTRUCTION";
            case EXCEPTION_INT_DIVIDE_BY_ZERO:      return "INT_DIVIDE_BY_ZERO";
            case EXCEPTION_PRIV_INSTRUCTION:        return "PRIV_INSTRUCTION";
            case EXCEPTION_STACK_OVERFLOW:          return "STACK_OVERFLOW";
            case 0xC0000409:                        return "STACK_BUFFER_OVERRUN / fast-fail";
            case 0xC0000374:                        return "HEAP_CORRUPTION";
            case 0xE06D7363:                        return "unhandled C++ exception";
            default:                                return "unknown";
        }
    }

    /** "C:\...\Plugin.vst3\Contents\x86_64-win\Plugin.vst3 + 0x1A2B3C" */
    void describeAddress (DWORD64 address, char* out, size_t outSize)
    {
        HMODULE module = nullptr;

        if (GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                reinterpret_cast<LPCWSTR> (address), &module) && module != nullptr)
        {
            wchar_t wide[MAX_PATH] = {};
            char utf8[MAX_PATH * 3] = {};
            GetModuleFileNameW (module, wide, MAX_PATH);
            wideToUtf8 (wide, utf8, sizeof (utf8));
            snprintf (out, outSize, "%s + 0x%llX", utf8, (unsigned long long) (address - (DWORD64) module));
        }
        else
        {
            snprintf (out, outSize, "0x%llX (no module)", (unsigned long long) address);
        }
    }

    int captureFrames (const CONTEXT* contextIn, DWORD64* frames, int maxFrames)
    {
        int n = 0;

       #if defined (_M_X64) && defined (_MSC_VER)
        CONTEXT ctx = *contextIn;

        __try
        {
            while (n < maxFrames && ctx.Rip != 0)
            {
                frames[n++] = ctx.Rip;

                DWORD64 imageBase = 0;
                PRUNTIME_FUNCTION entry = RtlLookupFunctionEntry (ctx.Rip, &imageBase, nullptr);

                if (entry == nullptr)
                {
                    ctx.Rip = *reinterpret_cast<DWORD64*> (ctx.Rsp);   // leaf function: return address is on top of the stack
                    ctx.Rsp += 8;
                }
                else
                {
                    PVOID handlerData = nullptr;
                    DWORD64 establisher = 0;
                    RtlVirtualUnwind (UNW_FLAG_NHANDLER, imageBase, ctx.Rip, entry, &ctx, &handlerData, &establisher, nullptr);
                }
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }
       #else
        (void) contextIn;
        void* raw[62] = {};
        const USHORT got = CaptureStackBackTrace (0, (DWORD) (maxFrames < 62 ? maxFrames : 62), raw, nullptr);
        for (USHORT i = 0; i < got; ++i)
            frames[n++] = (DWORD64) raw[i];
       #endif

        return n;
    }

    /** Writes into a caller-supplied buffer so it is safe to use on the crash path (no heap allocation). */
    void statsInto (char* buf, size_t bufSize)
    {
        PROCESS_MEMORY_COUNTERS_EX pmc = {};
        pmc.cb = sizeof (pmc);
        DWORD handles = 0;

        const bool haveMem = GetProcessMemoryInfo (GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*> (&pmc), sizeof (pmc)) != 0;
        GetProcessHandleCount (GetCurrentProcess(), &handles);

        snprintf (buf, bufSize, "workingSetMB=%.0f peakWorkingSetMB=%.0f privateMB=%.0f handles=%lu gdiObjects=%lu userObjects=%lu",
                  haveMem ? (double) pmc.WorkingSetSize / 1048576.0 : -1.0,
                  haveMem ? (double) pmc.PeakWorkingSetSize / 1048576.0 : -1.0,
                  haveMem ? (double) pmc.PrivateUsage / 1048576.0 : -1.0,
                  (unsigned long) handles,
                  (unsigned long) GetGuiResources (GetCurrentProcess(), GR_GDIOBJECTS),
                  (unsigned long) GetGuiResources (GetCurrentProcess(), GR_USEROBJECTS));
    }

    bool writeFile (const wchar_t* path, const void* data, size_t size)
    {
        HANDLE h = CreateFileW (path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE)
            return false;

        DWORD written = 0;
        const BOOL ok = WriteFile (h, data, (DWORD) size, &written, nullptr);
        FlushFileBuffers (h);
        CloseHandle (h);
        return ok != 0;
    }

    bool writeMiniDump (const wchar_t* path, EXCEPTION_POINTERS* ep)
    {
        using MiniDumpWriteDumpFn = BOOL (WINAPI*) (HANDLE, DWORD, HANDLE, MINIDUMP_TYPE,
                                                    PMINIDUMP_EXCEPTION_INFORMATION,
                                                    PMINIDUMP_USER_STREAM_INFORMATION,
                                                    PMINIDUMP_CALLBACK_INFORMATION);

        HMODULE dbghelp = LoadLibraryW (L"dbghelp.dll");
        if (dbghelp == nullptr)
            return false;

        auto fn = reinterpret_cast<MiniDumpWriteDumpFn> (reinterpret_cast<void*> (GetProcAddress (dbghelp, "MiniDumpWriteDump")));
        if (fn == nullptr)
            return false;

        HANDLE file = CreateFileW (path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;

        MINIDUMP_EXCEPTION_INFORMATION info = {};
        info.ThreadId = GetCurrentThreadId();
        info.ExceptionPointers = ep;
        info.ClientPointers = FALSE;

        const auto type = (MINIDUMP_TYPE) (MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithThreadInfo);
        const BOOL ok = fn (GetCurrentProcess(), GetCurrentProcessId(), file, type, ep != nullptr ? &info : nullptr, nullptr, nullptr);
        CloseHandle (file);
        return ok != 0;
    }

    void writeReport (const char* reason, EXCEPTION_POINTERS* ep)
    {
        static std::atomic<bool> busy { false };
        if (busy.exchange (true))
            return;

        SYSTEMTIME now = {};
        GetLocalTime (&now);

        wchar_t base[1400], txtPath[1450], dmpPath[1450];
        swprintf_s (base, L"%ls\\crash_%04d-%02d-%02d_%02d-%02d-%02d", gCrashDir,
                    now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
        swprintf_s (txtPath, L"%ls.txt", base);
        swprintf_s (dmpPath, L"%ls.dmp", base);

        CONTEXT captured = {};
        const CONTEXT* context = nullptr;

        if (ep != nullptr && ep->ContextRecord != nullptr)
        {
            context = ep->ContextRecord;
        }
        else
        {
            RtlCaptureContext (&captured);
            context = &captured;
        }

        gReportLen = 0;
        add ("NeuralChain crash report\r\n========================\r\n");
        add ("Version : %s\r\n", gVersion);
        add ("Time    : %04d-%02d-%02d %02d:%02d:%02d (local)\r\n", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
        add ("Reason  : %s\r\n", reason);
        add ("Thread  : %lu\r\n", (unsigned long) GetCurrentThreadId());

        if (ep != nullptr && ep->ExceptionRecord != nullptr)
        {
            auto* er = ep->ExceptionRecord;
            char where[1200];
            describeAddress ((DWORD64) er->ExceptionAddress, where, sizeof (where));

            add ("Exception: 0x%08lX  %s\r\n", (unsigned long) er->ExceptionCode, exceptionName (er->ExceptionCode));
            add ("Address  : %s\r\n", where);

            if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters >= 2)
                add ("Detail   : %s address 0x%llX\r\n",
                     er->ExceptionInformation[0] == 0 ? "read of" : (er->ExceptionInformation[0] == 1 ? "write to" : "execute at"),
                     (unsigned long long) er->ExceptionInformation[1]);
        }

        add ("\r\nCall stack (top = where it crashed; the module name tells you whose code it was):\r\n");
        DWORD64 frames[64];
        const int numFrames = captureFrames (context, frames, 64);

        for (int i = 0; i < numFrames; ++i)
        {
            char where[1200];
            describeAddress (frames[i], where, sizeof (where));
            add ("  #%02d  %s\r\n", i, where);
        }

        char stats[400];
        statsInto (stats, sizeof (stats));
        add ("\r\nProcess: %s\r\n", stats);
        add ("Log file: %s\r\n", gLogPath);

        const int hb = gHeartbeatIndex.load();
        add ("\r\nLast heartbeat (state of the app shortly before the crash):\r\n%s\r\n", gHeartbeat[hb]);

        add ("\r\nLoaded modules outside the Windows folder:\r\n");
        {
            wchar_t windir[MAX_PATH] = {};
            GetWindowsDirectoryW (windir, MAX_PATH);
            const size_t windirLen = wcslen (windir);

            static HMODULE modules[1024];
            DWORD needed = 0;

            if (EnumProcessModules (GetCurrentProcess(), modules, sizeof (modules), &needed))
            {
                const DWORD count = (needed / sizeof (HMODULE)) < 1024 ? (needed / sizeof (HMODULE)) : 1024;

                for (DWORD i = 0; i < count; ++i)
                {
                    wchar_t path[MAX_PATH] = {};
                    if (GetModuleFileNameW (modules[i], path, MAX_PATH) == 0)
                        continue;
                    if (_wcsnicmp (path, windir, windirLen) == 0)
                        continue;

                    char utf8[MAX_PATH * 3] = {};
                    wideToUtf8 (path, utf8, sizeof (utf8));
                    add ("  %s\r\n", utf8);
                }
            }
        }

        char dumpUtf8[1500];
        wideToUtf8 (dmpPath, dumpUtf8, sizeof (dumpUtf8));
        add ("\r\nMinidump: %s  (written right after this report)\r\n", dumpUtf8);

        writeFile (txtPath, gReport, gReportLen);   // text first: quick and the most likely to succeed
        const bool dumpOk = writeMiniDump (dmpPath, ep);

        if (! dumpOk)
        {
            add ("Minidump could not be written.\r\n");
            writeFile (txtPath, gReport, gReportLen);
        }

        MessageBoxA (nullptr, "NeuralChain has crashed.\n\nA crash report was saved in\n%APPDATA%\\NeuralChain\\crashes\n\nPlease send the newest .txt file (and the .dmp) for diagnosis.",
                     "NeuralChain", MB_OK | MB_ICONERROR | MB_TOPMOST);
    }

    LONG WINAPI crashFilter (EXCEPTION_POINTERS* ep)
    {
        writeReport ("Unhandled exception", ep);
        return EXCEPTION_EXECUTE_HANDLER;
    }

    void terminateHandler()
    {
        writeReport ("std::terminate (an exception escaped a noexcept function / thread, or terminate() was called)", nullptr);
        TerminateProcess (GetCurrentProcess(), 3);
    }

    void abortSignalHandler (int)
    {
        writeReport ("abort() / SIGABRT", nullptr);
        TerminateProcess (GetCurrentProcess(), 3);
    }

    void invalidParameterHandler (const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t)
    {
        writeReport ("Invalid parameter passed to a CRT function", nullptr);
        TerminateProcess (GetCurrentProcess(), 3);
    }

    // --- scan worker: die quietly -------------------------------------------------------------------------
    constexpr UINT workerCrashExitCode = 0xC0DE0001u;

    LONG WINAPI workerFilter (EXCEPTION_POINTERS*)
    {
        TerminateProcess (GetCurrentProcess(), workerCrashExitCode);
        return EXCEPTION_EXECUTE_HANDLER;
    }

    void workerTerminate()                { TerminateProcess (GetCurrentProcess(), workerCrashExitCode); }
    void workerAbort (int)                { TerminateProcess (GetCurrentProcess(), workerCrashExitCode); }
}

void installSilentWorkerMode()
{
    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    SetUnhandledExceptionFilter (workerFilter);
    std::set_terminate (workerTerminate);
    std::signal (SIGABRT, workerAbort);

   #ifdef _MSC_VER
    _set_abort_behavior (0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
   #endif
}

void install (const std::string& crashDirUtf8, const std::string& logFileUtf8, const std::string& versionUtf8)
{
    MultiByteToWideChar (CP_UTF8, 0, crashDirUtf8.c_str(), -1, gCrashDir, (int) (sizeof (gCrashDir) / sizeof (wchar_t)));
    snprintf (gLogPath, sizeof (gLogPath), "%s", logFileUtf8.c_str());
    snprintf (gVersion, sizeof (gVersion), "%s", versionUtf8.c_str());
    snprintf (gHeartbeat[0], heartbeatCapacity, "(no heartbeat yet)");

    SetUnhandledExceptionFilter (crashFilter);
    gInstalled = true;
    std::set_terminate (terminateHandler);
    std::signal (SIGABRT, abortSignalHandler);
    _set_invalid_parameter_handler (invalidParameterHandler);

   #ifdef _MSC_VER
    _set_abort_behavior (0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);   // no extra abort dialog; our handler already ran
   #endif
}

bool reassert()
{
    if (! gInstalled)
        return false;

    auto previous = SetUnhandledExceptionFilter (crashFilter);
    return previous != nullptr && previous != crashFilter;
}

void setHeartbeat (const std::string& utf8)
{
    const int next = 1 - gHeartbeatIndex.load();
    snprintf (gHeartbeat[next], heartbeatCapacity, "%s", utf8.c_str());
    gHeartbeatIndex.store (next);
}

std::string processStats()
{
    char buf[400];
    statsInto (buf, sizeof (buf));
    return buf;
}

void simulateCrash()
{
    volatile int* p = nullptr;
    *p = 1;
}

#endif
}
