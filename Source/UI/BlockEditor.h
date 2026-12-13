#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"
#include "UI/ControlKnob.h"
#include "UI/Widgets.h"

/** Full-width editor of one block (tap a block in the grid or gear view), laid out for a small touch screen:

        [BACK] [comp *] [drive *] [AMP *] [cab *] [eq *] [delay *] ...     the row: tap = edit it, its LED = on / off
        +--------------------------------------------------------------------------------------+
        |  ( ON )      [ CLEAN | CRUNCH | LEAD ]                                          [<]  |
        |  Amp name     (GAIN) (BASS) (MID) (TREBLE) (PRESENCE)                           1/2  |
        |  plugin ...                                                                     [>]  |
        +--------------------------------------------------------------------------------------+
        [SWAP MODEL] [PLUGIN WINDOW] [ALL PARAMS] [STOMP 2] [LINK AMP/CAB/EQ]     [THIS SCENE | ALL SCENES]

    Big ON / OFF footswitch, big knobs five to a page (‹ › to page; the block's in / out gain are the last two),
    amp channels / cabs as big buttons. Knob changes go through the engine, so in "this scene" mode they are stored in
    the current scene. */
class BlockEditor final : public Component,
                          private ChangeListener,
                          private Timer
{
public:
    explicit BlockEditor (ChainEngine&);
    ~BlockEditor() override;

    void setSlot (SlotProcessor*);
    SlotProcessor* getSlot() const noexcept     { return slot; }

    std::function<void()> onClose;
    std::function<void (SlotProcessor*)> onSwap, onPluginWindow, onAllParameters, onStompMenu, onChooseFile;

    void resized() override;
    void paint (Graphics&) override;
    void mouseUp (const MouseEvent&) override;

    static constexpr int knobsPerPage = 5;

private:
    void changeListenerCallback (ChangeBroadcaster*) override;
    void timerCallback() override;
    void rebuild();
    std::vector<SlotProcessor*> rowBlocks() const;
    int numPages() const;
    void setPage (int);
    static Rectangle<float> chipLedArea (Rectangle<int> chip);

    ChainEngine& engine;
    SlotProcessor* slot = nullptr;

    BarButton backButton { "BACK" }, swapButton { "SWAP MODEL" }, windowButton { "PLUGIN WINDOW" },
              allButton { "ALL PARAMS" }, stompButton { "STOMP -" },
              linkButton { "LINK AMP/CAB/EQ", true, Theme::warn },
              prevPage { {} }, nextPage { {} };
    SegmentedControl channels { {}, Theme::warn };
    SegmentedControl scope { { "THIS SCENE", "ALL SCENES" } };
    OwnedArray<KnobComponent> knobs;               // the block's controls, then its in / out gain
    int page = 0;

    Rectangle<int> stripArea, panelArea, leftArea, pageLabelArea;
    Rectangle<float> footswitchArea;
    std::vector<std::pair<SlotProcessor*, Rectangle<int>>> chips;
    std::vector<bool> shownLeds;
    int shownVariant = -1, shownCab = -1;
    bool hasChannels = false, shownOn = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BlockEditor)
};
