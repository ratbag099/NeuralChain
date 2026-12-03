#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"
#include "UI/ControlKnob.h"
#include "UI/Widgets.h"

/** One block drawn as flat "gear": pedal, amp head, cab or EQ. Polls its values from a timer. */
class GearFace : public Component,
                 private Timer
{
public:
    GearFace (ChainEngine&, SlotProcessor*, bool inLane);
    ~GearFace() override;

    SlotProcessor* getSlot() const noexcept     { return slot; }
    std::function<void (SlotProcessor*)> onOpen;
    std::function<void (SlotProcessor*)> onMenu;

    void mouseDown (const MouseEvent&) override;
    void mouseUp (const MouseEvent&) override;

protected:
    /** Area that switches the block on/off when tapped (footswitch / LED). */
    virtual Rectangle<float> switchArea() const = 0;
    virtual void poll() {}
    void paintCard (Graphics&, Colour accentStrip);
    void paintSplitBadge (Graphics&);
    String sourceText() const;
    Colour sourceColour() const;
    /** Switched-off pedals / cab / EQ are drawn faded (the amp keeps full contrast for its controls). */
    void updateDimming()                        { if (! dimExempt) setAlpha (lastOn ? 1.0f : 0.55f); }
    bool dimExempt = false;

    ChainEngine& engine;
    SlotProcessor* slot;
    bool inLane;
    OwnedArray<KnobComponent> knobs;
    bool lastOn = true;

private:
    void timerCallback() override;
    uint32 downTime = 0;
    bool menuShown = false;
};

/** Flat gear layout of one path, in two tiers that read like text:
        IN 1 · PRE FX · AMP      [pedal] [pedal] [+]  >  [ amp head                       ]
        CAB · EQ · POST FX       [cab]  >  [EQ]  >  [pedal] [pedal] [pedal] [+]      OUT 1
    Lane blocks appear in their column position with a SPLIT badge. */
class GearView final : public Component,
                       private ChangeListener,
                       private AsyncUpdater
{
public:
    explicit GearView (ChainEngine&);
    ~GearView() override;

    void setPath (int p);
    /** Call synchronously when a block is about to be destroyed. */
    void slotAboutToBeRemoved (SlotProcessor*);

    std::function<void (SlotProcessor*)> onOpenBlock;
    std::function<void (SlotProcessor*)> onBlockMenu;
    std::function<void (CellPos)> onAddBlock;

    void resized() override;
    void paint (Graphics&) override;

private:
    struct Tier final : public Component
    {
        std::vector<Component*> items;      // faces and add tiles, in order
        std::vector<bool> arrowBefore;
        void paint (Graphics&) override;
    };

    class AddTile;

    void changeListenerCallback (ChangeBroadcaster*) override;
    void handleAsyncUpdate() override     { rebuild(); }
    void rebuild();
    String signature() const;
    void layoutTier (Tier&, Viewport&, Rectangle<int>);

    ChainEngine& engine;
    int path = 0;
    String lastSignature;

    OwnedArray<GearFace> faces;
    OwnedArray<Component> addTiles;
    Tier tier1, tier2;
    Viewport view1, view2;
    String label1 = "PRE FX · AMP", label2 = "CAB · EQ · POST FX";

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GearView)
};
