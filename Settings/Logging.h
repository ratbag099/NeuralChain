#pragma once
#include "Common.h"
#include "Settings/AppSettings.h"

/** File logging with simple rotation (keeps the newest N log files). Logs live in %APPDATA%\NeuralChain\logs.
    Crash reports are handled separately by CrashHandler / SessionMonitor. */
namespace Logging
{
    inline std::unique_ptr<FileLogger>& logger()
    {
        static std::unique_ptr<FileLogger> l;
        return l;
    }

    inline File& currentLogFile()
    {
        static File f;
        return f;
    }

    inline void rotate (const File& dir, int keep = 15)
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
        currentLogFile() = file;
        logger().reset (new FileLogger (file, "NeuralChain " + String (JUCE_APPLICATION_VERSION_STRING), 0));
        Logger::setCurrentLogger (logger().get());
    }

    inline void stop()
    {
        Logger::setCurrentLogger (nullptr);
        logger().reset();
    }
}
