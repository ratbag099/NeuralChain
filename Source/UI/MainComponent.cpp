#include "UI/MainComponent.h"
#include "Presets/ChainFile.h"
#include "Settings/AppSettings.h"
#include "Settings/CrashHandler.h"
#include "Settings/SessionMonitor.h"

MainComponent::MainComponent()
{
    startTimeMs = Time::getMillisecondCounter();

    LookAndFeel::setDefaultLookAndFeel (&lnf);
    applyTheme (AppSettings::get().isDarkTheme());

    // --- plugin formats + cached plugin list
    formatManager.addFormat (new VST3PluginFormat());
    scanner.loadCache();

    // --- audio device (restore the last setup; on first run prefer ASIO when drivers exist)
    auto savedAudio = AppSettings::get().getAudioDeviceState();
    const auto audioError = deviceManager.initialise (2, 2, savedAudio.get(), true);
    if (audioError.isNotEmpty())
        Logger::writeToLog ("Audio device init: " + audioError);
    if (savedAudio == nullptr)
        preferAsioOnFirstRun();
    deviceManager.addChangeListener (this);

    if (auto* dev = deviceManager.getCurrentAudioDevice())
        Logger::writeToLog ("Audio device: " + dev->getName() + " (" + dev->getTypeName() + "), "
                            + String (dev->getCurrentSampleRate()) + " Hz, buffer " + String (dev->getCurrentBufferSizeSamples()));

    // --- wiring
    engine.addChangeListener (this);

    engine.onSlotAboutToBeRemoved = [this] (SlotProcessor* s)
    {
        windows.erase (s);                      // closes the editor before the plugin is destroyed
        board.slotAboutToBeRemoved (s);         // destroys the card (and its knobs) synchronously
        if (paramPanel.getSlot() == s)
            paramPanel.setSlot (nullptr);
    };
    engine.onMessage = [this] (const String& m) { showMessage (m); };

    browser.onAddPlugin = [this] (const PluginDescription& d) { engine.addPlugin (d); };
    board.onSelectionChanged = [this] (SlotProcessor* s) { paramPanel.setSlot (s); };
    board.onOpenEditor = [this] (SlotProcessor* s) { togglePluginWindow (s); };
    paramPanel.onToggleGui = [this] { togglePluginWindow (board.getSelectedSlot()); };

    // --- UI
    addAndMakeVisible (browser);
    addAndMakeVisible (board);
    addAndMakeVisible (paramPanel);

    newButton.onClick     = [this] { newChain(); };
    openButton.onClick    = [this] { openChain(); };
    saveButton.onClick    = [this] { saveChain(); };
    saveAsButton.onClick  = [this] { saveChainAs(); };
    audioButton.onClick   = [this] { showAudioSettings(); };
    crashButton.onClick   = [this] { openCrashFolder(); };
    crashButton.setTooltip ("Open the folder with crash reports and logs. (Ctrl+Alt+Shift+click simulates a crash to test the reporting.)");
    themeButton.onClick   = [this]
    {
        const bool dark = ! AppSettings::get().isDarkTheme();
        AppSettings::get().setDarkTheme (dark);
        applyTheme (dark);
    };

    for (auto* b : { &newButton, &openButton, &saveButton, &saveAsButton, &audioButton, &themeButton, &crashButton })
        addAndMakeVisible (*b);

    fileLabel.setJustificationType (Justification::centredLeft);
    fileLabel.setColour (Label::textColourId, Theme::dim);
    addAndMakeVisible (fileLabel);

    inputModeBox.addItem ("Mono: input 1", 1);
    inputModeBox.addItem ("Mono: input 2", 2);
    inputModeBox.addItem ("Stereo", 3);
    inputModeBox.setSelectedId (3, dontSendNotification);
    inputModeBox.onChange = [this] { engine.getInput().setInputMode (inputModeBox.getSelectedId() - 1); };
    inputModeBox.setTooltip ("Which interface input feeds the chain. Use Mono for a guitar on a stereo interface.");

    auto setupGain = [] (Slider& s, double minDb, double maxDb)
    {
        s.setSliderStyle (Slider::LinearHorizontal);
        s.setTextBoxStyle (Slider::TextBoxRight, false, 64, 20);
        s.setRange (minDb, maxDb, 0.1);
        s.setDoubleClickReturnValue (true, 0.0);
        s.setTextValueSuffix (" dB");
        s.setValue (0.0, dontSendNotification);
    };
    setupGain (inputGain, -24.0, 24.0);
    setupGain (masterGain, -60.0, 12.0);
    inputGain.onValueChange  = [this] { engine.getInput().setGainDb ((float) inputGain.getValue()); };
    masterGain.onValueChange = [this] { engine.getMaster().setGainDb ((float) masterGain.getValue()); };

    muteButton.setTooltip ("Silence the output immediately");
    muteButton.onClick = [this] { engine.getMaster().setMuted (muteButton.getToggleState()); };

    for (auto* c : std::initializer_list<Component*> { &inputLabel, &masterLabel, &inputModeBox, &inputGain, &masterGain,
                                                       &inputMeter, &masterMeter, &muteButton, &statusLabel, &messageLabel })
        addAndMakeVisible (*c);

    for (auto* l : { &inputLabel, &masterLabel })
        l->setColour (Label::textColourId, Theme::accent);

    messageLabel.setJustificationType (Justification::centredRight);
    messageLabel.setColour (Label::textColourId, Theme::warn);
    statusLabel.setFont (FontOptions (13.0f));

    setSize (1500, 900);
    updateFileLabel();

    // --- start up: restore last session, then refresh the plugin list in the background
    ChainFile::restoreAutosave (engine);
    scanner.startScan (false);
    startTimerHz (15);

    const auto& previous = SessionMonitor::getPreviousSessionMessage();
    if (previous.isNotEmpty())
    {
        showMessage (previous, 60000);
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "NeuralChain",
                                          previous + "\n\nThe report is in the crash folder - use the \"Crash logs\" button.");
    }
}

MainComponent::~MainComponent()
{
    stopTimer();
    deviceManager.removeChangeListener (this);
    engine.removeChangeListener (this);

    if (! engine.isLoading())
        ChainFile::autosave (engine);

    AppSettings::get().setAudioDeviceState (deviceManager.createStateXml().get());
    AppSettings::get().save();

    engine.onSlotAboutToBeRemoved = nullptr;
    engine.onMessage = nullptr;
    board.onSelectionChanged = nullptr;
    paramPanel.setSlot (nullptr);
    windows.clear();

    LookAndFeel::setDefaultLookAndFeel (nullptr);
}

//==============================================================================
void MainComponent::paint (Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (ResizableWindow::backgroundColourId));
}

void MainComponent::resized()
{
    auto r = getLocalBounds().reduced (10);

    auto top = r.removeFromTop (30);
    themeButton.setBounds (top.removeFromRight (90));
    top.removeFromRight (4);
    crashButton.setBounds (top.removeFromRight (90));
    top.removeFromRight (4);
    audioButton.setBounds (top.removeFromRight (130));
    top.removeFromRight (12);
    newButton.setBounds (top.removeFromLeft (60));
    top.removeFromLeft (4);
    openButton.setBounds (top.removeFromLeft (80));
    top.removeFromLeft (4);
    saveButton.setBounds (top.removeFromLeft (60));
    top.removeFromLeft (4);
    saveAsButton.setBounds (top.removeFromLeft (90));
    top.removeFromLeft (12);
    fileLabel.setBounds (top);

    r.removeFromTop (8);

    auto status = r.removeFromBottom (22);
    statusLabel.setBounds (status.removeFromLeft ((int) (status.getWidth() * 0.7f)));
    messageLabel.setBounds (status);
    r.removeFromBottom (6);

    auto strip = r.removeFromBottom (40);
    r.removeFromBottom (8);

    auto left = strip.removeFromLeft (strip.getWidth() / 2 - 6);
    strip.removeFromLeft (12);

    inputLabel.setBounds (left.removeFromLeft (60));
    inputModeBox.setBounds (left.removeFromLeft (120).reduced (0, 6));
    left.removeFromLeft (6);
    inputMeter.setBounds (left.removeFromRight (150).reduced (0, 8));
    inputGain.setBounds (left);

    masterLabel.setBounds (strip.removeFromLeft (64));
    muteButton.setBounds (strip.removeFromRight (120));
    masterMeter.setBounds (strip.removeFromRight (150).reduced (0, 8));
    masterGain.setBounds (strip);

    browser.setBounds (r.removeFromLeft (jlimit (300, 380, (int) (r.getWidth() * 0.22f))));
    r.removeFromLeft (10);

    const int boardHeight = jmin (SlotCard::cardHeight + 32 + 14, (int) (r.getHeight() * 0.66f));
    board.setBounds (r.removeFromTop (boardHeight));
    r.removeFromTop (8);
    paramPanel.setBounds (r);
}

//==============================================================================
void MainComponent::changeListenerCallback (ChangeBroadcaster* source)
{
    if (source == &engine)
    {
        syncStageControls();
    }
    else if (source == &deviceManager)
    {
        AppSettings::get().setAudioDeviceState (deviceManager.createStateXml().get());
        AppSettings::get().save();

        if (auto* dev = deviceManager.getCurrentAudioDevice())
            Logger::writeToLog ("Audio device changed: " + dev->getName() + " (" + dev->getTypeName() + "), "
                                + String (dev->getCurrentSampleRate()) + " Hz, buffer " + String (dev->getCurrentBufferSizeSamples()));
    }
}

void MainComponent::timerCallback()
{
    auto& in = engine.getInput();
    auto& master = engine.getMaster();
    inputMeter.setLevels (in.takePeak (0), in.takePeak (1));
    masterMeter.setLevels (master.takePeak (0), master.takePeak (1));

    ++tick;

    if (tick % 4 == 0)
        updateStatusBar();

    if (tick % 15 == 0)                            // once a second
        heartbeat (tick % 75 == 0);                // ...and to disk every 5 s

    if (tick % 450 == 0 && ! engine.isLoading())   // ~ every 30 s
        ChainFile::autosave (engine);

    if (messageExpiry != 0 && Time::getMillisecondCounter() > messageExpiry)
    {
        messageLabel.setText ({}, dontSendNotification);
        messageExpiry = 0;
    }
}

void MainComponent::updateStatusBar()
{
    String text;
    bool warn = false;

    if (auto* dev = deviceManager.getCurrentAudioDevice())
    {
        const double sr = jmax (1.0, dev->getCurrentSampleRate());
        const double roundTripMs = 1000.0 * (dev->getInputLatencyInSamples() + dev->getOutputLatencyInSamples()) / sr;
        const double chainMs = 1000.0 * engine.getTotalLatencySamples() / sr;
        const double cpu = deviceManager.getCpuUsage() * 100.0;
        const int deviceXruns = dev->getXRunCount();
        const int overloads = deviceManager.getXRunCount() - jmax (0, deviceXruns);

        text << dev->getName() << " (" << dev->getTypeName() << ")   |   "
             << String (sr / 1000.0, 1) << " kHz   |   " << dev->getCurrentBufferSizeSamples() << " smp   |   "
             << "round-trip ~" << String (roundTripMs, 1) << " ms   |   chain latency " << String (chainMs, 1) << " ms   |   "
             << "CPU " << String (cpu, 0) << "%   |   dropouts " << (deviceXruns >= 0 ? String (deviceXruns) : String ("n/a"))
             << "   |   overloads " << overloads;

        if (cpu > 80.0)     { text << "   -   WARNING: CPU is high"; warn = true; }
        if (chainMs > 15.0) { text << "   -   WARNING: chain latency is high"; warn = true; }
    }
    else
    {
        text = "No audio device - open \"Audio settings...\"";
        warn = true;
    }

    statusLabel.setText (text, dontSendNotification);
    statusLabel.setColour (Label::textColourId, warn ? Theme::warn : getLookAndFeel().findColour (Label::textColourId));
}

/** Once a second: refresh what the crash reporter knows, log dropouts, and defend the crash filter. */
void MainComponent::heartbeat (bool writeToDisk)
{
    String s;
    const int xruns = deviceManager.getXRunCount();
    const double cpu = deviceManager.getCpuUsage() * 100.0;

    s << "time: " << Time::getCurrentTime().toString (true, true, true, true) << "\n"
      << "uptime: " << String ((Time::getMillisecondCounter() - startTimeMs) / 1000) << " s\n";

    if (auto* dev = deviceManager.getCurrentAudioDevice())
        s << "device: " << dev->getName() << " (" << dev->getTypeName() << ") " << String (dev->getCurrentSampleRate())
          << " Hz, buffer " << dev->getCurrentBufferSizeSamples() << ", device-reported dropouts "
          << dev->getXRunCount() << "\n";
    else
        s << "device: none\n";

    s << "dropouts+overloads total: " << xruns << "   audio CPU: " << String (cpu, 1) << " %\n"
      << "process: " << String (CrashHandler::processStats()) << "\n"
      << "chain latency: " << engine.getTotalLatencySamples() << " samples, plugin CPU "
      << String (engine.getTotalPluginCpu() * 100.0f, 1) << " %\n";

    s << "plugin scan: " << (scanner.isScanning() ? "RUNNING (" + scanner.getCurrentPluginName() + ")" : String ("idle")) << "\n";

    for (int i = 0; i < engine.getNumSlots(); ++i)
        if (auto* slot = engine.getSlot (i))
            s << "slot "<< (i + 1) << ": " << slot->getDescription().name << " | " << slot->getDescription().manufacturerName
              << " | " << (slot->isPlaceholder() ? "NOT LOADED" : (slot->isBypassed() ? "bypassed" : "active"))
              << " | cpu " << String (slot->getCpuLoad() * 100.0f, 1) << " % | latency " << slot->getLatencySamples()
              << " | " << slot->getDescription().fileOrIdentifier << "\n";

    CrashHandler::setHeartbeat (s.toStdString());

    if (writeToDisk)
    {
        SessionMonitor::writeHeartbeat (s);

        if (CrashHandler::reassert())
            Logger::writeToLog ("A plugin replaced the process crash filter - restored ours");
    }

    if (xruns > lastLoggedXruns)
    {
        Logger::writeToLog ("Dropouts: +" + String (xruns - lastLoggedXruns) + " (total " + String (xruns) + "), audio CPU "
                            + String (cpu, 0) + " %, plugin CPU " + String (engine.getTotalPluginCpu() * 100.0f, 0) + " %, "
                            + CrashHandler::processStats());
    }

    lastLoggedXruns = xruns;
}

void MainComponent::openCrashFolder()
{
    if (ModifierKeys::currentModifiers.isShiftDown() && ModifierKeys::currentModifiers.isCtrlDown()
        && ModifierKeys::currentModifiers.isAltDown())
    {
        Logger::writeToLog ("Simulating a crash (Ctrl+Alt+Shift+click on Crash logs)");
        CrashHandler::simulateCrash();
        return;
    }

    auto dir = AppSettings::get().getCrashDir();
    dir.createDirectory();
    dir.startAsProcess();
}

void MainComponent::showMessage (const String& m, int milliseconds)
{
    messageLabel.setText (m, dontSendNotification);
    messageExpiry = Time::getMillisecondCounter() + (uint32) milliseconds;
}

void MainComponent::syncStageControls()
{
    inputGain.setValue (engine.getInput().getGainDb(), dontSendNotification);
    inputModeBox.setSelectedId (engine.getInput().getInputMode() + 1, dontSendNotification);
    masterGain.setValue (engine.getMaster().getGainDb(), dontSendNotification);
    muteButton.setToggleState (engine.getMaster().isMuted(), dontSendNotification);
}

//==============================================================================
void MainComponent::preferAsioOnFirstRun()
{
    for (auto* type : deviceManager.getAvailableDeviceTypes())
    {
        if (type->getTypeName() != "ASIO")
            continue;

        type->scanForDevices();

        if (type->getDeviceNames().size() > 0)
        {
            const auto previous = deviceManager.getCurrentAudioDeviceType();
            deviceManager.setCurrentAudioDeviceType ("ASIO", true);

            if (deviceManager.getCurrentAudioDevice() == nullptr)   // ASIO driver could not be opened
                deviceManager.setCurrentAudioDeviceType (previous, true);
        }

        break;
    }
}

void MainComponent::showAudioSettings()
{
    // Channels are shown individually (not as stereo pairs) so a guitar can use a single input.
    auto* selector = new AudioDeviceSelectorComponent (deviceManager, 0, 2, 0, 2, false, false, false, false);
    selector->setSize (520, 460);

    DialogWindow::LaunchOptions o;
    o.content.setOwned (selector);
    o.dialogTitle = "Audio settings";
    o.componentToCentreAround = this;
    o.dialogBackgroundColour = getLookAndFeel().findColour (ResizableWindow::backgroundColourId);
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

//==============================================================================
void MainComponent::updateFileLabel()
{
    fileLabel.setText (currentFile == File() ? String ("Untitled chain") : currentFile.getFullPathName(),
                       dontSendNotification);
}

void MainComponent::newChain()
{
    engine.clearChain();
    currentFile = File();
    updateFileLabel();
}

void MainComponent::openChain()
{
    chooser = std::make_unique<FileChooser> ("Open chain", AppSettings::get().getLastChainDir(), "*" + ChainFile::extension);

    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                          [this] (const FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (f == File())
            return;

        AppSettings::get().setLastChainDir (f.getParentDirectory());
        const auto error = ChainFile::load (engine, f);

        if (error.isNotEmpty())
        {
            showMessage (error);
        }
        else
        {
            currentFile = f;
            updateFileLabel();
        }
    });
}

void MainComponent::saveChain()
{
    if (currentFile == File())
        saveChainAs();
    else
        writeChain (currentFile);
}

void MainComponent::saveChainAs()
{
    chooser = std::make_unique<FileChooser> ("Save chain", AppSettings::get().getLastChainDir(), "*" + ChainFile::extension);

    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles
                              | FileBrowserComponent::warnAboutOverwriting,
                          [this] (const FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == File())
            return;

        AppSettings::get().setLastChainDir (f.getParentDirectory());
        writeChain (f.withFileExtension (ChainFile::extension));
    });
}

void MainComponent::writeChain (const File& f)
{
    if (engine.isLoading())
    {
        showMessage ("The chain is still loading - try saving again in a moment.");
        return;
    }

    if (ChainFile::save (engine, f))
    {
        currentFile = f;
        updateFileLabel();
        showMessage ("Saved " + f.getFileName());
    }
    else
    {
        showMessage ("Could not save " + f.getFullPathName());
    }
}

//==============================================================================
void MainComponent::togglePluginWindow (SlotProcessor* slot)
{
    if (slot == nullptr || slot->getInner() == nullptr)
        return;

    if (auto it = windows.find (slot); it != windows.end())
    {
        windows.erase (it);
        return;
    }

    if (! slot->getInner()->hasEditor())
    {
        showMessage (slot->getDescription().name + " has no editor of its own.");
        return;
    }

    auto* editor = slot->getInner()->createEditorIfNeeded();
    if (editor == nullptr)
        return;

    windows[slot] = std::make_unique<PluginWindow> (editor, slot->getDescription().name,
        [safe = SafePointer<MainComponent> (this), slot]
        {
            // Delete the window after the close-button handler has returned
            MessageManager::callAsync ([safe, slot]
            {
                if (safe != nullptr)
                    safe->windows.erase (slot);
            });
        });
}

void MainComponent::applyTheme (bool dark)
{
    lnf.setTheme (dark);
    sendLookAndFeelChange();

    if (auto* top = getTopLevelComponent())
        top->sendLookAndFeelChange();
}
