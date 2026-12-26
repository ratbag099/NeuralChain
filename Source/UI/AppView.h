#pragma once
#include "UI/GatePanel.h"
#include "UI/MainMenuPanel.h"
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
#include "UI/LoopLibraryPanel.h"
#include "UI/CapturesPanel.h"
#include "UI/TunerView.h"
#include "UI/StageView.h"
#include "UI/TransportBoxes.h"

/** Everything the user sees, laid out on a 1200 x 800 design surface (MainComponent scales it uniformly):

        HEADER     menu  < BANK 03 · PRESET B / Petrucci Lead >          CLICK  MUTE  MASTER  CPU
        TOOLBAR    [GRID | GEAR | STAGE]        scene              [INPUT 1 | INPUT 2] or [+ ADD INPUT 2]
        CONTENT    grid (main row + parallel lane) or gear view
        FOOTER     five thin mode strips (the active one wide + labelled), six footswitches
                   six footswitches

    Overlays: block editor, block picker, tuner, stage view, drawers. */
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
    /** A red bar over every view (stage view too) until the text is empty again or it is tapped; a new text shows again. */
    void setAlert (const String&);
    void slotAboutToBeRemoved (SlotProcessor*);
    /** The block's processor changed (shared instance joined / left): keep its editor open on the new one. */
    void slotReplaced (SlotProcessor* old, SlotProcessor* now);
    void refreshPresets()                           { presetsPanel.refresh(); }

    void toggleDrawer (int index);
    /** The main menu panel (in the app, not a popup). */
    void showMenuPanel (std::vector<MainMenuPanel::Column>, std::function<void (int)> onPick, std::function<void (int)> onToggle);
    void closeMenuPanel();
    bool isMenuPanelOpen() const                    { return menuPanel != nullptr; }
    void showPluginPresets()                        { if (openDrawer != pluginPresetsDrawer) toggleDrawer (pluginPresetsDrawer); }
    void showLoops()                                { if (openDrawer != loopsDrawer) toggleDrawer (loopsDrawer); }   // jam to a saved loop
    /** The capture / IR browser for a built-in block (NAM, IR). */
    void showCaptures (SlotProcessor*);
    /** Shows INPUT 1 (0) or INPUT 2 (1) in the grid / gear view. */
    void showPath (int p)                           { if (pathTabs.isVisible()) pathTabs.setSelected (p, sendNotificationSync); }
    bool closeOverlays();                           // returns true if something was open
    void toggleTuner();
    bool isTunerOpen() const                        { return tuner.isVisible(); }
    void toggleStageView();
    bool isStageViewOpen() const                    { return stage.isVisible(); }
    void openEditor (SlotProcessor*);
    void showPicker (CellPos, SlotProcessor* current);
    void setGearView (bool);
    void openLooper()                               { showLooperBox(); }
    void openMetronome()                            { showMetronomeBox(); }

    /** Touch-friendly yes / no question over everything. */
    void confirm (const String& title, const String& message, const String& okText, bool danger, std::function<void()> onOk);

    std::function<void()> onMenu, onPrevPreset, onNextPreset;
    std::function<void()> onShowSetlists;          // long press of a footswitch in SETLIST mode
    std::function<void (int)> onLoadPreset, onSavePresetAt, onDeletePreset, onEditPresetTags;
    std::function<void (int from, int to)> onMovePreset;   // drag in PRESETS (already confirmed)
    /** A/B compare: 0 nothing to compare, 1 edits, 2 on A (edits), 3 on B (saved). */
    std::function<int()> getCompareState;
    std::function<void()> onCompare;
    std::function<void (SlotProcessor*)> onOpenPluginWindow;
    std::function<void (const PluginPresets::Entry&, const String& pluginName)> onImportPluginPreset;

    void resized() override;
    void paint (Graphics&) override;
    void paintOverChildren (Graphics&) override;
    void mouseUp (const MouseEvent&) override;

private:
    public:
    enum DrawerIndex { presetsDrawer = 0, pluginsDrawer, midiDrawer, audioDrawer, paramsDrawer, pluginPresetsDrawer, capturesDrawer, loopsDrawer, gateDrawer };
private:

    /** Two fingers on the blocks: spread = gear view, pinch = grid. */
    struct Pinch final : public MouseListener
    {
        std::function<void (bool spread)> onPinch;
        std::map<int, Point<float>> touches;
        float startDistance = 0.0f;
        bool fired = false;

        float distance() const
        {
            return touches.size() < 2 ? 0.0f : touches.begin()->second.getDistanceFrom (std::next (touches.begin())->second);
        }
        void mouseDown (const MouseEvent& e) override
        {
            touches[e.source.getIndex()] = e.getScreenPosition().toFloat();
            if (touches.size() == 2)
            {
                startDistance = distance();
                fired = false;
            }
        }
        void mouseDrag (const MouseEvent& e) override
        {
            touches[e.source.getIndex()] = e.getScreenPosition().toFloat();
            if (touches.size() != 2 || fired || startDistance < 40.0f)
                return;
            const float ratio = distance() / startDistance;
            if (ratio > 1.35f || ratio < 0.74f)
            {
                fired = true;
                if (onPinch) onPinch (ratio > 1.0f);
            }
        }
        void mouseUp (const MouseEvent& e) override
        {
            touches.erase (e.source.getIndex());
            if (touches.size() < 2)
                startDistance = 0.0f;
        }
    };
    Pinch pinch;

    struct Backdrop final : public Component
    {
        std::function<void()> onClick;
        void paint (Graphics& g) override               { g.fillAll (Colours::black.withAlpha (0.55f)); }
        void mouseDown (const MouseEvent&) override     { if (onClick) onClick(); }
    };

    struct AlertBar final : public Component
    {
        String text;
        void paint (Graphics&) override;
        void mouseUp (const MouseEvent&) override       { setVisible (false); }
    };
    AlertBar alertBar;
    void placeAlert();

    void changeListenerCallback (ChangeBroadcaster*) override;
    void timerCallback() override;
    void showBlockMenu (SlotProcessor*);
    void showStompMenu (SlotProcessor*);
    void showSwitchMenu (int sw);
    void showSceneMenu (int scene);         // rename / copy a scene (scene switch long-press, or tap the toolbar chip)
    Rectangle<float> sceneChipArea() const;
    void showMixBox (int path);
    void showMasterBox();
    void showCpuBox();
    void showMetronomeBox();
    void showLooperBox();
    void saveLoop();
    void toggleRecording();
    void updateToolbar();
    void copyBlock (SlotProcessor*);
    void pasteBlock (CellPos);

    /** A copied block: plugin, model, settings - pasted into any preset. */
    struct BlockClip { ModuleSpec spec; MemoryBlock state; float inDb = 0.0f, outDb = 0.0f; bool on = true; };
    std::optional<BlockClip> clipboard;
    int currentPath() const                         { return pathTabs.isVisible() ? pathTabs.getSelected() : 0; }
    Rectangle<int> contentArea() const;

    ChainEngine& engine;
    ModuleCatalog& catalog;
    FootController& foot;
    PresetLibrary& library;

    HeaderBar header;
    SegmentedControl viewToggle { { "GRID", "GEAR", "STAGE" } };
    SegmentedControl pathTabs { { "INPUT 1", "INPUT 2" } };
    BarButton addInput2 { "ADD INPUT 2" };
    BarButton compareButton { "A/B", true, Theme::warn };
    int lastCompareState = -1;
    GridView grid;
    GearView gear;
    FooterBar footer;

    BlockEditor editor;
    BlockPicker picker;
    TunerView tuner;
    StageView stage;
    Backdrop backdrop;
    DrawerFrame drawer;
    PresetsPanel presetsPanel;
    PluginPresetsPanel pluginPresetsPanel;
    LoopLibraryPanel loopLibrary;
    CapturesPanel capturesPanel;
    SlotProcessor* captureTarget = nullptr;
    PluginsPanel pluginsPanel;
    ModuleParamsPanel paramsPanel;
    MidiPanel midiPanel;
    AudioPanel audioPanel;
    GateTransposePanel gatePanel;
    std::unique_ptr<MainMenuPanel> menuPanel;
    Backdrop menuBackdrop;
    struct ModeFlash;
    std::unique_ptr<ModeFlash> modeFlash;

    std::unique_ptr<ConfirmBox> confirmBox;
    int openDrawer = -1;
    bool tunerMutedMaster = false;
    String message, status;
    bool statusWarn = false;
    uint32 messageExpiry = 0;
    Rectangle<int> toolbarArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AppView)
};
