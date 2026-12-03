#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"
#include "UI/ControlKnob.h"
#include "UI/Widgets.h"

/** Full-width editor of one block (tap a block in the grid or gear view):

        [< BACK] [icon] Amp                   [SWAP] [PLUGIN WINDOW] [ALL PARAMS] [power]
                 Petrucci X · amp
        [comp] [drive] [amp] [cab] [eq] [delay] ...      (the row, tap to jump)
        [ PIEZO | CLEAN | RHYTHM | LEAD ]                (amp channel / cab / EQ curve)
          (GAIN) (BASS) (MID) (TREBLE) (PRESENCE) (MASTER) (LEVEL)
        IN +0.0 dB   OUT +0.0 dB   [KNOBS: THIS SCENE | ALL SCENES]   [STOMP 2]   CPU 4 %

    Knob changes go through the engine, so in "this scene" mode they are stored in the current scene. */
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

private:
    void changeListenerCallback (ChangeBroadcaster*) override;
    void timerCallback() override;
    void rebuild();
    std::vector<SlotProcessor*> rowBlocks() const;

    ChainEngine& engine;
    SlotProcessor* slot = nullptr;

    BarButton backButton { "BACK" }, swapButton { "SWAP MODEL" }, windowButton { "PLUGIN WINDOW" },
              allButton { "ALL PARAMS" }, powerButton { {}, true, Theme::led }, stompButton { "STOMP -" },
              linkButton { "LINK AMP/CAB/EQ", true, Theme::warn };
    SegmentedControl channels { {}, Theme::warn };
    SegmentedControl scope { { "KNOBS: THIS SCENE", "ALL SCENES" } };
    OwnedArray<KnobComponent> knobs;
    std::unique_ptr<KnobComponent> inGain, outGain;
    Viewport knobView;
    Component knobHolder;

    Rectangle<int> titleArea, miniArea, channelArea, cpuArea;
    std::vector<std::pair<SlotProcessor*, Rectangle<int>>> miniItems;
    int shownVariant = -1, shownCab = -1;
    bool hasChannels = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BlockEditor)
};
