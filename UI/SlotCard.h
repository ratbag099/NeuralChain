#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"
#include "UI/KnobComponent.h"
#include "UI/KnobPicker.h"

/** One module of the chain, drawn like a piece of gear: title, power switch, the plugin's most useful knobs,
    input/output gain, CPU/latency and an output meter. Click to select (drives the parameter panel),
    drag an empty part of the card onto another card to reorder. */
class SlotCard final : public Component,
                       public DragAndDropTarget,
                       private Timer
{
public:
    static constexpr int cardWidth = 372, cardHeight = 456;

    SlotCard (ChainEngine&, SlotProcessor*);
    ~SlotCard() override;

    SlotProcessor* getSlot() const noexcept     { return slot; }
    void setSelected (bool);

    std::function<void (SlotCard*)> onSelect;
    std::function<void (SlotProcessor*)> onOpenEditor;

    void paint (Graphics&) override;
    void paintOverChildren (Graphics&) override;
    void resized() override;
    void mouseDown (const MouseEvent&) override;
    void mouseDrag (const MouseEvent&) override;

    // DragAndDropTarget
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override      { dropHighlight = true; repaint(); }
    void itemDragExit (const SourceDetails&) override       { dropHighlight = false; repaint(); }
    void itemDropped (const SourceDetails&) override;

private:
    class PowerButton;
    struct ChildMouseSpy;

    void rebuildKnobs();
    void togglePicker();
    void timerCallback() override;
    void layoutKnobs();

    ChainEngine& engine;
    SlotProcessor* slot;

    std::unique_ptr<PowerButton> powerButton;
    TextButton guiButton { "GUI" }, knobsButton { "Knobs" }, dupButton { "Dup" }, removeButton { "x" };
    OwnedArray<KnobComponent> knobs;
    std::unique_ptr<KnobComponent> inKnob, outKnob;
    std::unique_ptr<KnobPickerWindow> picker;
    std::unique_ptr<ChildMouseSpy> spy;

    String statusText;
    float levelL = 0.0f, levelR = 0.0f;
    int tickCount = 0;
    bool selected = false, dropHighlight = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SlotCard)
};
