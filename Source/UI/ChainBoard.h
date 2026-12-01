#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"
#include "UI/SlotCard.h"

/** The chain as a horizontal pedalboard: IN -> card -> card -> ... -> OUT, scrollable, with one SlotCard per slot. */
class ChainBoard final : public Component,
                         private ChangeListener
{
public:
    explicit ChainBoard (ChainEngine&);
    ~ChainBoard() override;

    SlotProcessor* getSelectedSlot() const noexcept     { return selected; }
    void selectSlot (SlotProcessor*);
    void selectNext (int delta);

    /** Must be called synchronously from ChainEngine::onSlotAboutToBeRemoved, before the slot is destroyed. */
    void slotAboutToBeRemoved (SlotProcessor*);

    std::function<void (SlotProcessor*)> onSelectionChanged;   // nullptr when nothing is selected
    std::function<void (SlotProcessor*)> onOpenEditor;

    void resized() override;

private:
    class Content;
    class BoardViewport;

    void changeListenerCallback (ChangeBroadcaster*) override;
    void rebuild();

    ChainEngine& engine;
    std::unique_ptr<BoardViewport> viewport;
    Content* content = nullptr;   // owned by the viewport
    SlotProcessor* selected = nullptr;
    int lastNumSlots = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChainBoard)
};
