#pragma once
#include "Common.h"
#include "Settings/AppSettings.h"

/** File logging with simple rotation (keeps the newest N log files) and a crash-handler
    that writes a stack trace to the log. Logs live in %APPDATA%\NeuralChain\logs. */
namespace Logging
{
    inline std::unique_ptr<FileLogger>& logger()
    {
        static std::unique_ptr<FileLogger> l;
        return l;
    }

    inline void rotate (const File& dir, int keep = 10)
    {
        auto files = dir.findChildFiles (File::findFiles, false, "neuralchain_*.log");
        std::sort (files.begin(), files.end(), [] (const File& a, const File& b)
                   { return a.getFileName() < b.getFileName(); });

        for (int i = 0; i < files.size() - keep; ++i)
            files.getReference (i).deleteFile();
    }

    inline void start()
    {
        auto dir = AppSettings::get().getLogDir();
        dir.createDirectory();
        rotate (dir);

        auto file = dir.getChildFile ("neuralchain_" + Time::getCurrentTime().formatted ("%Y-%m-%d_%H-%M-%S") + ".log");
        logger().reset (new FileLogger (file, "NeuralChain " + String (JUCE_APPLICATION_VERSION_STRING), 0));
        Logger::setCurrentLogger (logger().get());

        SystemStats::setApplicationCrashHandler ([] (void*)
        {
            Logger::writeToLog ("CRASH - stack trace:\n" + SystemStats::getStackBacktrace());
        });
    }

    inline void stop()
    {
        Logger::setCurrentLogger (nullptr);
        logger().reset();
    }
}
