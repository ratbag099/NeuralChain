#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"
#include "UI/Widgets.h"

/** The grid of one input path: the main row and the parallel lane, 8 slots each.

        IN 1 ●                                                         OUT 1 ●
        [comp] [drive] [amp] [cab] [eq] [delay] [reverb] [ + ]
        LANE                                                 A -3 dB · B -3 dB
               [ + ]   [chorus][octaver] [ + ] ...

    Tap a block = edit it, tap its LED (top right) = switch it on / off, tap an empty slot = add a block, long-press a block = menu, drag a block onto another
    slot = move it (swaps with the block there). The lane runs in parallel to the main row between its first and
    last block. */
class GridView final : public Component,
                       private ChangeListener,
                       private Timer
{
public:
    explicit GridView (ChainEngine&);
    ~GridView() override;

    void setPath (int p)                           { path = p; repaint(); }
    int getPath() const noexcept                   { return path; }
    void setHighlighted (SlotProcessor* s)         { highlighted = s; repaint(); }

    std::function<void (SlotProcessor*)> onOpenBlock;
    std::function<void (CellPos)> onAddBlock;
    std::function<void (SlotProcessor*)> onBlockMenu;
    std::function<void (int path)> onMixMenu;
    std::function<void (const String&)> onError;

    void paint (Graphics&) override;
    void mouseDown (const MouseEvent&) override;
    void mouseDrag (const MouseEvent&) override;
    void mouseUp (const MouseEvent&) override;

    /** Cell rectangle in this component (also used for the picker subtitle). */
    Rectangle<float> cellArea (int row, int col) const;

private:
    void changeListenerCallback (ChangeBroadcaster*) override  { repaint(); }
    void timerCallback() override;
    std::optional<std::pair<int, int>> cellAt (Point<float>) const;
    Rectangle<float> rowLabelArea (int row) const;
    void paintTile (Graphics&, SlotProcessor*, Rectangle<float>, float alpha);
    static Rectangle<float> ledArea (Rectangle<float> tile);

    ChainEngine& engine;
    int path = 0;
    SlotProcessor* highlighted = nullptr;

    // touch state
    SlotProcessor* pressed = nullptr;
    std::optional<std::pair<int, int>> pressedCell;
    bool dragging = false, longPressFired = false, pressedLed = false, wasLoading = false;
    Point<float> dragPos, dragOffset;
    uint32 downTime = 0;
    std::map<SlotProcessor*, bool> lastLeds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GridView)
};
