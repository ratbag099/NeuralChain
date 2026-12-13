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
    /** Title and plugin lines at the top-left of the card (one line each, "..." when too long). */
    void paintTitle (Graphics&, const String& title, float width);
    /** A big ON / OFF button and a big round footswitch. */
    void paintOnButton (Graphics&, Rectangle<float>);
    void paintFootswitch (Graphics&, Rectangle<float>, bool withText);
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

/** Every block of one path on one board, in signal order, at touch size; swipe it sideways. Above it an overview bar
    shows all the gear in its colours and the part on screen: tap or drag it to jump.

        [comp][drive][ amp          ][cab ][ EQ ][delay][rev]          <- overview (the window = what is on screen)
        [Compressor] > [Overdrive] > [Amp: channels, knobs, ON] > [Cab ‹ 2/4 ›] > [EQ faders] > ... > [+]

    Pedals: their knobs and a big round footswitch. Amp: big channel buttons and all its knobs. Cab: big ‹ › for the
    plugin's cabs. EQ: wide faders. Tap a card's empty part to open the block editor; long-press for the block menu.
    Lane blocks appear in their column position with SPLIT before the plugin name. */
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
    struct Row final : public Component
    {
        std::vector<Component*> items;      // faces and add tiles, in order
        void paint (Graphics&) override;
    };

    struct Board final : public Viewport
    {
        std::function<void()> onMoved;
        void visibleAreaChanged (const Rectangle<int>&) override   { if (onMoved) onMoved(); }
    };

    class Overview;
    class AddTile;

    void changeListenerCallback (ChangeBroadcaster*) override;
    void handleAsyncUpdate() override     { rebuild(); }
    void rebuild();
    String signature() const;

    ChainEngine& engine;
    int path = 0;
    String lastSignature;

    OwnedArray<GearFace> faces;
    OwnedArray<Component> addTiles;
    Row row;
    Board board;
    std::unique_ptr<Overview> overview;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GearView)
};
