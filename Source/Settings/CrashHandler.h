#pragma once
#include <string>

/** Low-level crash reporting. Deliberately free of JUCE types so the crash path does as little as possible.

    On Windows, if the process dies from an unhandled exception (access violation in a plugin, stack buffer
    overrun, std::terminate, abort(), invalid CRT parameter ...) a report and a minidump are written to the
    crash folder:
        crash_YYYY-MM-DD_HH-MM-SS.txt   exception, faulting module + offset, call stack, memory/handle counts,
                                        the last heartbeat (dropouts, CPU, chain contents) and loaded modules
        crash_YYYY-MM-DD_HH-MM-SS.dmp   minidump, can be opened in Visual Studio / WinDbg
    On other platforms every function is a harmless no-op. */
namespace CrashHandler
{
    void install (const std::string& crashDirUtf8, const std::string& logFileUtf8, const std::string& versionUtf8);

    /** Plugins sometimes replace the process-wide exception filter. Call this regularly to put ours back.
        Returns true if something else had replaced it. Does nothing unless install() was called (so never in the
        plugin build, where the process belongs to the DAW). */
    bool reassert();

    /** Text that is copied into the next crash report (latest state of the app). Thread-safe. */
    void setHeartbeat (const std::string& utf8);

    /** "workingSet=.. handles=.. gdi=.." style summary of this process, or empty where unsupported. */
    std::string processStats();

    /** For the plugin-scan worker process: no error dialogs and no reports, any crash just ends the process
        immediately with a non-zero exit code (the parent app treats that as "plugin crashed"). */
    void installSilentWorkerMode();

    /** Deliberate access violation, to verify the crash reporting works. */
    void simulateCrash();
}
