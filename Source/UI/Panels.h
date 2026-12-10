#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"
#include "Modules/ModuleCatalog.h"
#include "Plugins/PluginScanner.h"
#include "UI/Widgets.h"
#include "UI/KnobComponent.h"
#include "Control/FootController.h"
#include "UI/ParameterPanel.h"
#include "UI/PluginBrowser.h"

/** Frame of a drawer that slides up from the bottom bar: title, close button and one content component. */
class DrawerFrame final : public Component
{
public:
    DrawerFrame();

    void setContent (Component* contentNotOwned, const String& title);
    std::function<void()> onClose;

    void resized() override;
    void paint (Graphics&) override;

private:
    Component* content = nullptr;
    String title;
    BarButton closeButton { "CLOSE" };
};

//==============================================================================
/** Every control of the selected module as big touch rows, plus module gain, "plugin window" and "change". */
class ModuleParamsPanel final : public Component,
                                private Timer
{
public:
    explicit ModuleParamsPanel (ChainEngine&);
    ~ModuleParamsPanel() override;

    void setSlot (SlotProcessor*);
    SlotProcessor* getSlot() const noexcept     { return slot; }

    std::function<void (SlotProcessor*)> onOpenPluginWindow;
    std::function<void (SlotProcessor*)> onChangeSource;

    void resized() override;
    void paint (Graphics&) override;

private:
    struct Row;
    void timerCallback() override;
    void rebuildRows();

    ChainEngine& engine;
    SlotProcessor* slot = nullptr;
    BarButton windowButton { "PLUGIN WINDOW" }, sourceButton { "CHANGE" }, allButton { "ALL PLUGIN PARAMETERS", true };
    Viewport viewport;
    Component list;
    OwnedArray<Row> rows;
    ParameterPanel allParams;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ModuleParamsPanel)
};

//==============================================================================
/** Installed plugins, scan / analysis status, modules found, and the plugins that were skipped (with the reason). */
class PluginsPanel final : public Component,
                           private ChangeListener,
                           private Timer
{
public:
    PluginsPanel (KnownPluginList&, PluginScanner&, ModuleCatalog&);
    ~PluginsPanel() override;

    void resized() override;
    void paint (Graphics&) override;

private:
    void changeListenerCallback (ChangeBroadcaster*) override;
    void timerCallback() override;
    void updateInfo();
    void updateBottles();          // Linux: Bottles / yabridge status (runs yabridgectl list - not on every tick)
    void visibilityChanged() override   { if (isVisible()) updateBottles(); }

    PluginScanner& scanner;
    ModuleCatalog& catalog;
    PluginBrowser browser;
    BarButton retryButton { "RETRY SKIPPED" };
    String infoText, skippedText, bottlesText;
    bool wasScanning = false;
    Rectangle<int> infoArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginsPanel)
};

//==============================================================================
/** MIDI: inputs, the foot controller setup (Blackstar Live Logic defaults), expression pedal mappings, monitor. */
class MidiPanel final : public Component,
                        private ChangeListener,
                        private Timer
{
public:
    MidiPanel (FootController&, ChainEngine&);
    ~MidiPanel() override;

    void resized() override;
    void paint (Graphics&) override;
    void visibilityChanged() override       { if (isVisible()) refresh(); }

private:
    void changeListenerCallback (ChangeBroadcaster*) override   { refreshMaps(); repaint(); }
    void timerCallback() override;
    void refresh();
    void refreshMaps();

    FootController& foot;
    ChainEngine& engine;
    OwnedArray<BarButton> deviceButtons;
    ComboBox channelBox;
    OwnedArray<ComboBox> ccBoxes;
    BarButton learnButton { "LEARN SWITCHES" };
    SegmentedControl switchType { { "MOMENTARY", "TOGGLE" } };
    BarButton pcButton { "PROGRAM CHANGE LOADS PRESETS", true }, clockButton { "MIDI CLOCK SETS TEMPO", true };
    BarButton holdLess { "-" }, holdMore { "+" };
    OwnedArray<BarButton> mapButtons;
    Rectangle<int> devicesArea, setupArea, mapsArea, holdArea;
    String shownMessage;
    void updateLearnButton();
};

//==============================================================================
/** Audio device, sample rate and buffer size, plus the inputs (which input the guitar is on, levels) and tuner pitch. */
class AudioPanel final : public Component,
                         private Timer
{
public:
    AudioPanel (AudioDeviceManager&, ChainEngine&);
    void resized() override;
    void paint (Graphics&) override;

private:
    void timerCallback() override;

    ChainEngine& engine;
    AudioDeviceSelectorComponent selector;
    SegmentedControl inputMode { { "INPUT 1", "INPUT 2", "STEREO" } };
    std::unique_ptr<KnobComponent> inGain, in2Gain, path2Gain, refPitch, pan1, pan2, sparesKnob, tailsKnob;
    BarButton shareButton { "SHARE INSTANCES", true }, gaplessButton { "GAPLESS PRESET CHANGES", true };
    BarButton spillButton { "SPILLOVER (TAILS RING OUT)", true }, arrangeButton { "ARRANGE TO SHARE", true };
};
