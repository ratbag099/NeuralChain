#include "Common.h"
#include "Settings/AppSettings.h"
#include "Settings/CrashHandler.h"
#include "Settings/Logging.h"
#include "Settings/SessionMonitor.h"
#include "UI/MainComponent.h"

class NeuralChainApplication final : public JUCEApplication
{
public:
    const String getApplicationName() override       { return "NeuralChain"; }
    const String getApplicationVersion() override    { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override       { return false; }

    void initialise (const String&) override
    {
        // Before the new log file exists, so the previous session's log is still the newest one.
        const auto previous = SessionMonitor::begin();

        Logging::start();
        CrashHandler::install (AppSettings::get().getCrashDir().getFullPathName().toStdString(),
                               Logging::currentLogFile().getFullPathName().toStdString(),
                               String (JUCE_APPLICATION_VERSION_STRING).toStdString());

        Logger::writeToLog ("Started. " + SystemStats::getOperatingSystemName() + ", " + SystemStats::getCpuModel());
        if (previous.isNotEmpty())
            Logger::writeToLog ("Previous session: " + previous);

        mainWindow = std::make_unique<MainWindow> (getApplicationName());
    }

    void shutdown() override
    {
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
            setResizeLimits (1000, 600, 4000, 3000);

            const auto state = AppSettings::get().getWindowState();
            if (state.isNotEmpty())
                restoreWindowStateFromString (state);
            else
                centreWithSize (1500, 900);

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
};

START_JUCE_APPLICATION (NeuralChainApplication)
