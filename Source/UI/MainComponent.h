#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"
#include "Plugins/PluginScanner.h"
#include "UI/ChainBoard.h"
#include "UI/LevelMeter.h"
#include "UI/ParameterPanel.h"
#include "UI/PluginBrowser.h"
#include "UI/PluginWindow.h"
#include "UI/Theme.h"

/** Main window content: plugin browser | pedalboard (chain cards) over the full parameter panel,
    with input/master controls and a status bar. */
class MainComponent final : public Component,
                            public DragAndDropContainer,
                            private ChangeListener,
                            private Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (Graphics&) override;
    void resized() override;

private:
    void changeListenerCallback (ChangeBroadcaster*) override;
    void timerCallback() override;

    void preferAsioOnFirstRun();
    void newChain();
    void openChain();
    void saveChain();
    void saveChainAs();
    void writeChain (const File&);
    void updateFileLabel();
    void showAudioSettings();
    void togglePluginWindow (SlotProcessor*);
    void applyTheme (bool dark);
    void syncStageControls();
    void updateStatusBar();
    void heartbeat (bool writeToDisk);
    void openCrashFolder();
    void showMessage (const String&, int milliseconds = 10000);

    // Declaration order matters for destruction: the look-and-feel outlives all components,
    // and the engine outlives the editor windows and the parameter panel.
    NeuralLookAndFeel lnf;
    AudioPluginFormatManager formatManager;
    KnownPluginList knownList;
    AudioDeviceManager deviceManager;
    ChainEngine engine { formatManager, deviceManager };
    PluginScanner scanner { formatManager, knownList };
    std::map<SlotProcessor*, std::unique_ptr<PluginWindow>> windows;

    PluginBrowser browser { knownList, scanner };
    ChainBoard board { engine };
    ParameterPanel paramPanel;

    TextButton newButton { "New" }, openButton { "Open..." }, saveButton { "Save" }, saveAsButton { "Save as..." },
               audioButton { "Audio settings..." }, themeButton { "Light / dark" }, crashButton { "Crash logs" };
    Label fileLabel;

    Label inputLabel { {}, "INPUT" }, masterLabel { {}, "MASTER" };
    ComboBox inputModeBox;
    Slider inputGain, masterGain;
    LevelMeter inputMeter, masterMeter;
    ToggleButton muteButton { "Mute (panic)" };

    Label statusLabel, messageLabel;

    File currentFile;
    std::unique_ptr<FileChooser> chooser;
    uint32 messageExpiry = 0;
    uint32 startTimeMs = 0;
    int tick = 0;
    int lastLoggedXruns = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
