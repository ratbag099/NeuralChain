#include "UI/ChainBoard.h"
#include "UI/Theme.h"

namespace
{
    constexpr int margin = 16;
    constexpr int arrowW = 34;
    constexpr int endW = 54, endH = 72;
}

//==============================================================================
class ChainBoard::Content final : public Component
{
public:
    std::vector<std::unique_ptr<SlotCard>> cards;
    bool loading = false;

    void layoutCards()
    {
        int x = margin + endW + arrowW;
        const int y = margin;

        for (auto& c : cards)
        {
            c->setTopLeftPosition (x, y);
            x += SlotCard::cardWidth + arrowW;
        }

        if (cards.empty())
            x = margin + endW + arrowW + 380;   // room for the empty hint

        setSize (x + endW + margin, SlotCard::cardHeight + 2 * margin);
        repaint();
    }

    int outX() const
    {
        return getWidth() - margin - endW;
    }

    void paint (Graphics& g) override
    {
        const int cy = margin + SlotCard::cardHeight / 2;

        auto drawEnd = [&] (int x, const String& label)
        {
            auto r = Rectangle<float> ((float) x, (float) (cy - endH / 2), (float) endW, (float) endH);
            g.setColour (Colour (0xff0e0e13));
            g.fillRoundedRectangle (r, 8.0f);
            g.setColour (Theme::outline);
            g.drawRoundedRectangle (r, 8.0f, 1.0f);
            g.setColour (Theme::accent);
            g.setFont (FontOptions (13.0f, Font::bold));
            g.drawText (label, r, Justification::centred);
        };

        drawEnd (margin, "IN");
        drawEnd (outX(), "OUT");

        auto drawArrow = [&] (int x1, int x2)
        {
            const float y = (float) cy;
            g.setColour (Theme::accent.withAlpha (0.55f));
            g.drawLine ((float) x1 + 4.0f, y, (float) x2 - 4.0f, y, 2.0f);

            Path head;
            head.addTriangle ((float) x2 - 4.0f, y, (float) x2 - 13.0f, y - 5.5f, (float) x2 - 13.0f, y + 5.5f);
            g.fillPath (head);
        };

        int from = margin + endW;

        for (auto& c : cards)
        {
            drawArrow (from, c->getX());
            from = c->getRight();
        }

        drawArrow (from, outX());

        if (cards.empty())
        {
            g.setColour (Theme::dim);
            g.setFont (FontOptions (15.0f));
            g.drawFittedText (loading ? "Loading plugins..."
                                      : "The chain is empty.\nDouble-click a plugin in the list to add it.",
                              Rectangle<int> (margin + endW + arrowW + 10, cy - 40, 360, 80), Justification::centred, 3);
        }
    }
};

//==============================================================================
/** Scrolls sideways with the mouse wheel when there is nothing to scroll vertically. */
class ChainBoard::BoardViewport final : public Viewport
{
public:
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& wheel) override
    {
        auto d = wheel;

        if (! isVerticalScrollBarShown() && isHorizontalScrollBarShown() && d.deltaX == 0.0f)
        {
            d.deltaX = d.deltaY;
            d.deltaY = 0.0f;
        }

        Viewport::mouseWheelMove (e, d);
    }
};

//==============================================================================
ChainBoard::ChainBoard (ChainEngine& e) : engine (e)
{
    viewport = std::make_unique<BoardViewport>();
    viewport->setScrollBarsShown (true, true);
    viewport->setScrollBarThickness (12);

    content = new Content();
    viewport->setViewedComponent (content, true);
    addAndMakeVisible (*viewport);

    engine.addChangeListener (this);
    rebuild();
}

ChainBoard::~ChainBoard()
{
    engine.removeChangeListener (this);
    viewport->setViewedComponent (nullptr, true);   // destroys the cards, which stop their timers
}

void ChainBoard::resized()
{
    viewport->setBounds (getLocalBounds());
}

void ChainBoard::changeListenerCallback (ChangeBroadcaster*)
{
    rebuild();
}

void ChainBoard::slotAboutToBeRemoved (SlotProcessor* s)
{
    auto& cards = content->cards;
    cards.erase (std::remove_if (cards.begin(), cards.end(),
                                 [s] (const std::unique_ptr<SlotCard>& c) { return c->getSlot() == s; }),
                 cards.end());

    if (selected == s)
    {
        selected = nullptr;
        if (onSelectionChanged)
            onSelectionChanged (nullptr);
    }

    content->layoutCards();
}

void ChainBoard::rebuild()
{
    const int numSlots = engine.getNumSlots();
    const bool added = numSlots > lastNumSlots;
    lastNumSlots = numSlots;

    std::vector<std::unique_ptr<SlotCard>> next;
    SlotCard* newest = nullptr;

    for (int i = 0; i < numSlots; ++i)
    {
        auto* s = engine.getSlot (i);
        auto it = std::find_if (content->cards.begin(), content->cards.end(),
                                [s] (const std::unique_ptr<SlotCard>& c) { return c != nullptr && c->getSlot() == s; });

        if (it != content->cards.end())
        {
            next.push_back (std::move (*it));
        }
        else
        {
            auto card = std::make_unique<SlotCard> (engine, s);
            card->onSelect = [this] (SlotCard* c) { selectSlot (c->getSlot()); };
            card->onOpenEditor = [this] (SlotProcessor* p) { if (onOpenEditor) onOpenEditor (p); };
            content->addAndMakeVisible (*card);
            newest = card.get();
            next.push_back (std::move (card));
        }
    }

    content->cards.swap (next);   // whatever is left in 'next' belonged to removed slots and is destroyed here
    content->loading = engine.isLoading();
    content->layoutCards();

    // Keep the selection valid
    if (selected != nullptr && engine.indexOfSlot (selected) < 0)
        selected = nullptr;

    if (added && newest != nullptr && ! engine.isLoading())
        selectSlot (newest->getSlot());
    else if (selected == nullptr && numSlots > 0)
        selectSlot (engine.getSlot (0));
    else if (numSlots == 0 && onSelectionChanged)
        onSelectionChanged (nullptr);

    for (auto& c : content->cards)
        c->setSelected (c->getSlot() == selected);

    if (added && newest != nullptr)
    {
        const int x = jmax (0, newest->getX() - 60);
        viewport->setViewPosition (x, viewport->getViewPositionY());
    }
}

void ChainBoard::selectSlot (SlotProcessor* s)
{
    if (s == selected)
        return;

    selected = s;

    for (auto& c : content->cards)
        c->setSelected (c->getSlot() == selected);

    if (onSelectionChanged)
        onSelectionChanged (selected);
}

void ChainBoard::selectNext (int delta)
{
    const int n = engine.getNumSlots();
    if (n == 0)
        return;

    const int current = selected != nullptr ? engine.indexOfSlot (selected) : -1;
    selectSlot (engine.getSlot (jlimit (0, n - 1, current < 0 ? 0 : current + delta)));
}
