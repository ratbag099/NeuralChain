#pragma once
#include "Common.h"
#include "Control/FootController.h"
#include "Presets/PresetLibrary.h"
#include "UI/BlockEditor.h"
#include "UI/BlockPicker.h"
#include "UI/GearView.h"
#include "UI/GridView.h"
#include "UI/HeaderFooter.h"
#include "UI/Panels.h"
#include "UI/PluginPresetsPanel.h"
#include "UI/CapturesPanel.h"
#include "UI/TunerView.h"
#include "UI/TransportBoxes.h"

/** Everything the user sees, laid out on a 1200 x 800 design surface (MainComponent scales it uniformly):

        HEADER     menu  < BANK 03 · PRESET B / Petrucci Lead >          GATE / TRANSPOSE
        TOOLBAR    [GRID | GEAR VIEW]        scene              [INPUT 1 | INPUT 2] or [+ ADD INPUT 2]
        CONTENT    grid (main row + parallel lane) or gear view
        FOOTER     [SCENES | STOMPS | PRESETS | LOOPER]  CLICK [=]  MASTER   PRESETS PLUGINS MIDI AUDIO  [ ]
                   six footswitches

    Overlays: block editor, block picker, tuner, drawers. */
class AppView final : public Component,
                      private ChangeListener,
                      private Timer
{
public:
    static constexpr int designWidth = 1200, designHeight = 800;

    AppView (ChainEngine&, ModuleCatalog&, PluginScanner&, KnownPluginList&, AudioDeviceManager&, FootController&, PresetLibrary&);
    ~AppView() override;

    HeaderBar& getHeader() noexcept                 { return header; }
    void setPreset (const String& location, const String& name, bool edited)  { header.setPreset (location, name, edited); }
    void showMessage (const String&, int milliseconds = 6000);
    void setStatus (const String&, bool warn);
    void slotAboutToBeRemoved (SlotProcessor*);
    /** The block's processor changed (shared instance joined / left): keep its editor open on the new one. */
    void slotReplaced (SlotProcessor* old, SlotProcessor* now);
    void refreshPresets()                           { presetsPanel.refresh(); }

    void toggleDrawer (int index);
    void showPluginPresets()                        { if (openDrawer != pluginPresetsDrawer) toggleDrawer (pluginPresetsDrawer); }
    /** The capture / IR browser for a built-in block (NAM, IR). */
    void showCaptures (SlotProcessor*);
    /** Shows INPUT 1 (0) or INPUT 2 (1) in the grid / gear view. */
    void showPath (int p)                           { if (pathTabs.isVisible()) pathTabs.setSelected (p, sendNotificationSync); }
    bool closeOverlays();                           // returns true if something was open
    void toggleTuner();
    bool isTunerOpen() const                        { return tuner.isVisible(); }
    void openEditor (SlotProcessor*);
    void showPicker (CellPos, SlotProcessor* current);
    void setGearView (bool);
    void openLooper()                               { showLooperBox(); }
    void openMetronome()                            { showMetronomeBox(); }

    /** Touch-friendly yes / no question over everything. */
    void confirm (const String& title, const String& message, const String& okText, bool danger, std::function<void()> onOk);

    std::function<void()> onMenu, onPrevPreset, onNextPreset, onFullscreen;
    std::function<void (int)> onLoadPreset, onSavePresetAt, onDeletePreset;
    std::function<void (SlotProcessor*)> onOpenPluginWindow;
    std::function<void (const PluginPresets::Entry&, const String& pluginName)> onImportPluginPreset;

    void resized() override;
    void paint (Graphics&) override;
    void paintOverChildren (Graphics&) override;

private:
    enum DrawerIndex { presetsDrawer = 0, pluginsDrawer, midiDrawer, audioDrawer, paramsDrawer, pluginPresetsDrawer, capturesDrawer };

    struct Backdrop final : public Component
    {
        std::function<void()> onClick;
        void paint (Graphics& g) override               { g.fillAll (Colours::black.withAlpha (0.55f)); }
        void mouseDown (const MouseEvent&) override     { if (onClick) onClick(); }
    };

    void changeListenerCallback (ChangeBroadcaster*) override;
    void timerCallback() override;
    void showBlockMenu (SlotProcessor*);
    void showStompMenu (SlotProcessor*);
    void showSwitchMenu (int sw);
    void showMixBox (int path);
    void showMasterBox();
    void showCpuBox();
    void showMetronomeBox();
    void showLooperBox();
    void saveLoop();
    void toggleRecording();
    void updateToolbar();
    int currentPath() const                         { return pathTabs.isVisible() ? pathTabs.getSelected() : 0; }
    Rectangle<int> contentArea() const;

    ChainEngine& engine;
    ModuleCatalog& catalog;
    FootController& foot;
    PresetLibrary& library;

    HeaderBar header;
    SegmentedControl viewToggle { { "GRID", "GEAR VIEW" } };
    SegmentedControl pathTabs { { "INPUT 1", "INPUT 2" } };
    BarButton addInput2 { "ADD INPUT 2" };
    GridView grid;
    GearView gear;
    FooterBar footer;

    BlockEditor editor;
    BlockPicker picker;
    TunerView tuner;
    Backdrop backdrop;
    DrawerFrame drawer;
    PresetsPanel presetsPanel;
    PluginPresetsPanel pluginPresetsPanel;
    CapturesPanel capturesPanel;
    SlotProcessor* captureTarget = nullptr;
    PluginsPanel pluginsPanel;
    ModuleParamsPanel paramsPanel;
    MidiPanel midiPanel;
    AudioPanel audioPanel;

    std::unique_ptr<ConfirmBox> confirmBox;
    int openDrawer = -1;
    bool tunerMutedMaster = false;
    String message, status;
    bool statusWarn = false;
    uint32 messageExpiry = 0;
    Rectangle<int> toolbarArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AppView)
};
