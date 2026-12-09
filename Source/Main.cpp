#include "Common.h"
#include "Settings/AppSettings.h"
#include "Plugins/ScanWorker.h"
#include "Plugins/RemoteHost.h"
#include "Plugins/WineBridge.h"
#include "Native/NativeBlocks.h"
#include "Settings/CrashHandler.h"
#include "Settings/Logging.h"
#include "Settings/SessionMonitor.h"
#include "UI/MainComponent.h"

class NeuralChainApplication final : public JUCEApplication
{
public:
    const String getApplicationName() override       { return "NeuralChain"; }
    const String getApplicationVersion() override    { return JUCE_APPLICATION_VERSION_STRING; }
    // The plugin-scan worker is a second copy of this exe, so it must be allowed to run next to the main one.
    bool moreThanOneInstanceAllowed() override
    {
        const auto cmd = JUCEApplicationBase::getCommandLineParameters();
        return ScanWorker::isWorkerCommandLine (cmd) || RemoteHost::isWorkerCommandLine (cmd);
    }

    void initialise (const String& commandLine) override
    {
        if (ScanWorker::isWorkerCommandLine (commandLine))
        {
            // Worker mode: no window, no logging, no session bookkeeping - just scan one plugin file and exit.
            workerMode = true;
            CrashHandler::installSilentWorkerMode();

            MessageManager::callAsync ([this, commandLine]
            {
                setApplicationReturnValue (ScanWorker::run (commandLine));
                quit();
            });
            return;
        }

        if (RemoteHost::isWorkerCommandLine (commandLine))
        {
            // Helper mode: hosts one plugin for the main app (plugins in separate processes). If the plugin crashes,
            // only this process goes.
            workerMode = true;
            CrashHandler::installSilentWorkerMode();
            RemoteHost::startWorker (commandLine, [] (AudioPluginFormatManager& f)
            {
                f.addFormat (new VST3PluginFormat());
                f.addFormat (new NativeFormat());
            });
            return;
        }

        // Before the new log file exists, so the previous session's log is still the newest one.
        const auto previous = SessionMonitor::begin();

        Logging::start();
        CrashHandler::install (AppSettings::get().getCrashDir().getFullPathName().toStdString(),
                               Logging::currentLogFile().getFullPathName().toStdString(),
                               String (JUCE_APPLICATION_VERSION_STRING).toStdString());

        Logger::writeToLog ("Started. " + SystemStats::getOperatingSystemName() + ", " + SystemStats::getCpuModel());
        if (previous.isNotEmpty())
            Logger::writeToLog ("Previous session: " + previous);

        // Linux: Windows plugins in Bottles run with their bottle's Wine (inherited by the scanner / host processes)
        WineBridge::installWineLoader();

        mainWindow = std::make_unique<MainWindow> (getApplicationName());
    }

    void shutdown() override
    {
        if (workerMode)
        {
            RemoteHost::stopWorker();
            return;   // must not touch the main app's lock file, settings or log
        }

        mainWindow = nullptr;
        Logger::writeToLog ("Clean shutdown.");
        SessionMonitor::end();
        AppSettings::shutdown();
        Logging::stop();
    }

    void systemRequestedQuit() override              { quit(); }
    void anotherInstanceStarted (const String&) override {}

    class MainWindow final : public DocumentWindow
    {
    public:
        explicit MainWindow (const String& name)
            : DocumentWindow (name, Colours::darkgrey, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent(), true);
            setResizable (true, true);
            setResizeLimits (600, 400, 8000, 6000);

            const auto state = AppSettings::get().getWindowState();
            if (state.isNotEmpty())
                restoreWindowStateFromString (state);
            else
                centreWithSize (1200, 800);

            setVisible (true);
        }

        ~MainWindow() override
        {
            AppSettings::get().setWindowState (getWindowStateAsString());
        }

        void closeButtonPressed() override
        {
            JUCEApplication::getInstance()->systemRequestedQuit();
        }

    private:
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
    };

private:
    std::unique_ptr<MainWindow> mainWindow;
    bool workerMode = false;
};

START_JUCE_APPLICATION (NeuralChainApplication)
