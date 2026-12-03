#include "Settings/SessionMonitor.h"
#include "Settings/AppSettings.h"

namespace SessionMonitor
{
    static String& previousMessage()
    {
        static String s;
        return s;
    }

    static void prune (const File& dir, const String& pattern, int keep)
    {
        auto files = dir.findChildFiles (File::findFiles, false, pattern);

        std::sort (files.begin(), files.end(), [] (const File& a, const File& b)
                   { return a.getLastModificationTime() > b.getLastModificationTime(); });   // newest first

        for (int i = keep; i < files.size(); ++i)
            files.getReference (i).deleteFile();
    }

    static String tailOfFile (const File& f, int numLines)
    {
        StringArray lines;
        lines.addLines (f.loadFileAsString());

        if (lines.size() > numLines)
            lines.removeRange (0, lines.size() - numLines);

        return lines.joinIntoString ("\n");
    }

    String begin()
    {
        auto& settings = AppSettings::get();
        const auto crashDir = settings.getCrashDir();
        crashDir.createDirectory();

        const auto lock = settings.getSessionLockFile();
        String message;

        if (lock.existsAsFile())
        {
            const auto lockText = lock.loadFileAsString();
            const int64 startedMs = lockText.upToFirstOccurrenceOf ("\n", false, false).trim().getLargeIntValue();

            // Did the crash handler manage to write a report during that session?
            File newestReport;
            for (auto& f : crashDir.findChildFiles (File::findFiles, false, "crash_*.txt"))
                if (f.getLastModificationTime().toMilliseconds() >= startedMs - 2000
                    && (newestReport == File() || f.getLastModificationTime() > newestReport.getLastModificationTime()))
                    newestReport = f;

            if (newestReport != File())
            {
                message = "NeuralChain crashed last time. Crash report: " + newestReport.getFileName();
            }
            else
            {
                // No handler report: the process died without us getting a chance to write one.
                const auto report = crashDir.getChildFile ("unclean_" + Time::getCurrentTime().formatted ("%Y-%m-%d_%H-%M-%S") + ".txt");

                String text;
                text << "NeuralChain - previous session did not end cleanly\n"
                     << "=================================================\n"
                     << "No crash report was written, so the process was probably killed, ran out of stack, or its crash\n"
                     << "handler was replaced. (If you ended NeuralChain from Task Manager this is expected.)\n\n"
                     << "Session started (lock file):\n" << lockText << "\n\n"
                     << "Last heartbeat before it stopped:\n" << settings.getHeartbeatFile().loadFileAsString() << "\n\n";

                auto logs = settings.getLogDir().findChildFiles (File::findFiles, false, "neuralchain_*.log");
                std::sort (logs.begin(), logs.end(), [] (const File& a, const File& b) { return a.getFileName() < b.getFileName(); });

                if (! logs.isEmpty())
                    text << "Tail of previous log (" << logs.getLast().getFileName() << "):\n" << tailOfFile (logs.getLast(), 150) << "\n";

                report.replaceWithText (text);
                message = "NeuralChain did not shut down cleanly last time. Details: " + report.getFileName();
            }
        }

        lock.replaceWithText (String (Time::currentTimeMillis()) + "\n" + String (JUCE_APPLICATION_VERSION_STRING) + "\n");

        prune (crashDir, "crash_*.txt", 20);
        prune (crashDir, "unclean_*.txt", 20);
        prune (crashDir, "crash_*.dmp", 5);   // dumps are large

        previousMessage() = message;
        return message;
    }

    void end()
    {
        AppSettings::get().getSessionLockFile().deleteFile();
        AppSettings::get().getHeartbeatFile().deleteFile();
    }

    void writeHeartbeat (const String& text)
    {
        AppSettings::get().getHeartbeatFile().replaceWithText (text);
    }

    const String& getPreviousSessionMessage()
    {
        return previousMessage();
    }
}
