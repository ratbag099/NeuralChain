#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"
#include "Plugins/PluginScanner.h"
#include "UI/ChainView.h"
#include "UI/LevelMeter.h"
#include "UI/ParameterPanel.h"
#include "UI/PluginBrowser.h"
#include "UI/PluginWindow.h"

/** Main window content: plugin browser | chain | parameter panel, with input/master controls and a status bar. */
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
    void togglePluginWindow (int slotIndex);
    void applyTheme (bool dark);
    void syncStageControls();
    void updateStatusBar();
    void showMessage (const String&);

    // Declaration order matters for destruction: the look-and-feel outlives all components,
    // and the engine outlives the editor windows and the parameter panel.
    LookAndFeel_V4 lnf;
    AudioPluginFormatManager formatManager;
    KnownPluginList knownList;
    AudioDeviceManager deviceManager;
    ChainEngine engine { formatManager, deviceManager };
    PluginScanner scanner { formatManager, knownList };
    std::map<SlotProcessor*, std::unique_ptr<PluginWindow>> windows;

    PluginBrowser browser { knownList, scanner };
    ChainView chainView { engine };
    ParameterPanel paramPanel;

    TextButton newButton { "New" }, openButton { "Open..." }, saveButton { "Save" }, saveAsButton { "Save as..." },
               audioButton { "Audio settings..." }, themeButton { "Light / dark" };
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
    int tick = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
