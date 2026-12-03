#include "UI/GridView.h"

namespace
{
    constexpr float labelH = 22.0f, labelGap = 6.0f, rowGap = 14.0f, cellGap = 8.0f;
}

GridView::GridView (ChainEngine& e) : engine (e)
{
    engine.addChangeListener (this);
    startTimerHz (12);
}

GridView::~GridView()
{
    engine.removeChangeListener (this);
}

Rectangle<float> GridView::rowLabelArea (int row) const
{
    const float cellH = ((float) getHeight() - 2.0f * (labelH + labelGap) - rowGap) * 0.5f;
    const float y = (float) row * (labelH + labelGap + cellH + rowGap);
    return { 0.0f, y, (float) getWidth(), labelH };
}

Rectangle<float> GridView::cellArea (int row, int col) const
{
    const float cellH = ((float) getHeight() - 2.0f * (labelH + labelGap) - rowGap) * 0.5f;
    const float cellW = ((float) getWidth() - cellGap * (float) (ChainEngine::numCols - 1)) / (float) ChainEngine::numCols;
    const float y = rowLabelArea (row).getBottom() + labelGap;
    return { (float) col * (cellW + cellGap), y, cellW, cellH };
}

std::optional<std::pair<int, int>> GridView::cellAt (Point<float> p) const
{
    for (int r = 0; r < ChainEngine::numRows; ++r)
        for (int c = 0; c < ChainEngine::numCols; ++c)
            if (cellArea (r, c).expanded (cellGap * 0.5f).contains (p))
                return std::make_pair (r, c);
    return std::nullopt;
}

void GridView::timerCallback()
{
    // repaint when an LED changed (footswitch, MIDI, scene)
    bool changed = false;
    for (auto* s : engine.getAllInOrder())
    {
        const bool on = s->isEngaged();
        auto it = lastLeds.find (s);
        if (it == lastLeds.end() || it->second != on)
        {
            lastLeds[s] = on;
            changed = true;
        }
    }

    if (changed || engine.isLoading() || wasLoading)
        repaint();
    wasLoading = engine.isLoading();

    // long-press on a block opens its menu
    if (pressed != nullptr && ! dragging && ! longPressFired && isMouseButtonDown()
        && Time::getMillisecondCounter() - downTime > 600)
    {
        longPressFired = true;
        if (onBlockMenu)
            onBlockMenu (pressed);
    }
}

Rectangle<float> GridView::ledArea (Rectangle<float> tile)
{
    // the LED sits in the top-right corner; its touch area is the whole 52 x 58 corner of the tile
    return { tile.getRight() - 52.0f, tile.getY(), 52.0f, 58.0f };
}

void GridView::paintTile (Graphics& g, SlotProcessor* s, Rectangle<float> r, float alpha)
{
    const auto& spec = s->getSpec();
    const bool on = s->isEngaged();
    const bool sel = s == highlighted;
    const float a = alpha * (on ? 1.0f : 0.55f);

    g.setColour (Theme::card.withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (r, 18.0f);

    if (sel)
    {
        g.setColour (Theme::accent.withAlpha (0.18f * alpha));
        g.drawRoundedRectangle (r.expanded (3.0f), 21.0f, 5.0f);
        g.setColour (Theme::accent.withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (r.reduced (1.5f), 17.0f, 3.0f);
    }
    else
    {
        g.setColour (Theme::outline2.withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (r.reduced (0.5f), 18.0f, 1.0f);
    }

    auto inner = r.reduced (10.0f, 10.0f);
    const float iconSize = jmin (84.0f, inner.getWidth() - 40.0f, inner.getHeight() - 52.0f);
    auto top = inner.removeFromTop (iconSize);

    Blocks::drawTypeTile (g, top.removeFromLeft (iconSize), spec, 18.0f, a);

    // LED = footswitch: tap it to switch the block on / off
    auto led = ledArea (r).withSizeKeepingCentre (26.0f, 26.0f).translated (4.0f, -6.0f);
    g.setColour ((on ? Theme::led : Theme::ledOff).withMultipliedAlpha (alpha));
    g.fillEllipse (led.reduced (3.0f));
    g.setColour ((on ? Theme::led.withAlpha (0.35f) : Theme::outline2).withMultipliedAlpha (alpha));
    g.drawEllipse (led.reduced (0.5f), 1.5f);

    // stomp switch number / scene values
    float badgeY = led.getBottom() + 6.0f;
    const float badgeX = r.getRight() - 10.0f - 28.0f;
    const int sw = engine.stompIndexOf (s);
    if (sw >= 0)
    {
        auto b = Rectangle<float> (badgeX, badgeY, 28.0f, 20.0f);
        g.setColour (Theme::control.withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (b, 6.0f);
        g.setColour (Theme::outline.withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (b, 6.0f, 1.0f);
        drawFittedLine (g, String (sw + 1), b, Justification::centred, Theme::font (13.0f, true), Theme::text2.withMultipliedAlpha (alpha));
        badgeY += 24.0f;
    }

    if (engine.countSceneValues (s) > 0)
    {
        auto b = Rectangle<float> (badgeX, badgeY, 28.0f, 20.0f);
        g.setColour (Theme::accent.withAlpha (0.18f * alpha));
        g.fillRoundedRectangle (b, 6.0f);
        drawFittedLine (g, "SC", b, Justification::centred, Theme::font (12.0f, true), Theme::accentInk.withMultipliedAlpha (alpha));
        badgeY += 24.0f;
    }

    // shared instance: this block runs inside a neighbour's plugin instance (or hosts neighbours)
    if (s->isShared())
    {
        auto b = Rectangle<float> (badgeX, badgeY, 28.0f, 20.0f);
        g.setColour (Theme::shared.withAlpha (0.20f * alpha));
        g.fillRoundedRectangle (b, 6.0f);
        drawFittedLine (g, "1X", b, Justification::centred, Theme::font (12.0f, true), Theme::shared.withMultipliedAlpha (alpha));
    }

    inner.removeFromTop (6.0f);
    const auto title = s->isPlaceholder() ? "NOT LOADED" : spec.title();
    drawFittedLine (g, title, inner.removeFromTop (24.0f), Justification::centredLeft, Theme::font (19.0f, true),
                    (s->isPlaceholder() ? Theme::danger : Theme::text).withMultipliedAlpha (a));

    String source = spec.sourceName();
    const bool linked = engine.linkedAmpOf (s) != nullptr;
    if (spec.role == ModuleRole::amp || linked)
    {
        const auto variants = s->getVariants().isEmpty() && linked ? engine.linkedAmpOf (s)->getVariants() : s->getVariants();
        if (isPositiveAndBelow (s->getSelectedVariant(), variants.size()))
            source = ModuleTypes::humanise (variants[s->getSelectedVariant()]).replace (" Amp", "") + String (CharPointer_UTF8 (" \xc2\xb7 ")) + source;
    }
    drawFittedLine (g, source, inner.removeFromTop (19.0f), Justification::centredLeft, Theme::font (15.0f, false).boldened(),
                    (linked ? Theme::warn.withAlpha (0.85f) : Theme::dim2).withMultipliedAlpha (a));
}

void GridView::paint (Graphics& g)
{
    const auto lane = engine.getLane (path);
    const String in = path == 0 ? "IN 1" : "IN 2", out = path == 0 ? "OUT 1" : "OUT 2";
    const auto labelFont = Theme::font (16.0f, true).withExtraKerningFactor (0.08f);

    // --- row labels
    {
        auto r = rowLabelArea (0);
        g.setColour (Theme::accent);
        g.fillEllipse (r.getX(), r.getCentreY() - 6.0f, 12.0f, 12.0f);
        g.fillEllipse (r.getRight() - 12.0f, r.getCentreY() - 6.0f, 12.0f, 12.0f);
        drawFittedLine (g, in, r.withTrimmedLeft (20.0f), Justification::centredLeft, labelFont, Theme::accentInk);
        const float pan = engine.getPathPan (path);
        String outText = out;
        if (std::abs (pan) > 0.005f)
            outText << "  " << (pan < 0.0f ? "L " : "R ") << roundToInt (std::abs (pan) * 100.0f);
        drawFittedLine (g, outText, r.withTrimmedRight (20.0f), Justification::centredRight, labelFont, Theme::accentInk);

        auto l = rowLabelArea (1);
        drawFittedLine (g, lane.active ? "PARALLEL LANE" : "PARALLEL LANE - add a block to split the signal",
                        l, Justification::centredLeft, labelFont, Theme::dim2);
        if (lane.active)
        {
            const auto mix = "MIX   A " + String (engine.getLaneGainDb (path, 0), 1) + " dB   B "
                           + String (engine.getLaneGainDb (path, 1), 1) + " dB";
            drawFittedLine (g, mix, l, Justification::centredRight, labelFont, Theme::text2);
        }
    }

    // --- signal lines
    const float y0 = cellArea (0, 0).getCentreY();
    g.setColour (Theme::accent);
    g.fillRect (Rectangle<float> (0.0f, y0 - 1.5f, (float) getWidth(), 3.0f));

    if (lane.active)
    {
        const float y1 = cellArea (1, 0).getCentreY();
        const float x0 = cellArea (1, lane.from).getX() - cellGap * 0.5f;
        const float x1 = cellArea (1, lane.to).getRight() + cellGap * 0.5f;
        g.setColour (Theme::laneLine);
        g.fillRect (Rectangle<float> (x0, y1 - 1.5f, x1 - x0, 3.0f));
        g.fillRect (Rectangle<float> (x0 - 1.5f, y0, 3.0f, y1 - y0));
        g.fillRect (Rectangle<float> (x1 - 1.5f, y0, 3.0f, y1 - y0));
    }

    // --- cells
    const auto target = dragging ? cellAt (dragPos) : std::nullopt;

    for (int r = 0; r < ChainEngine::numRows; ++r)
        for (int c = 0; c < ChainEngine::numCols; ++c)
        {
            auto area = cellArea (r, c);
            auto* s = engine.getAt ({ path, r, c });
            const bool isTarget = target && target->first == r && target->second == c;

            if (s != nullptr && ! (dragging && s == pressed))
            {
                paintTile (g, s, area, 1.0f);
            }
            else
            {
                g.setColour (Theme::sunken);
                g.fillRoundedRectangle (area, 18.0f);

                Path outline;
                outline.addRoundedRectangle (area.reduced (1.0f), 18.0f);
                Path dashed;
                const float lengths[] = { 7.0f, 6.0f };
                PathStrokeType (2.0f).createDashedStroke (dashed, outline, lengths, 2);
                g.setColour (isTarget ? Theme::accent : Theme::outline2);
                g.fillPath (dashed);

                Icons::draw (g, Icons::get (Icons::plus), area.withSizeKeepingCentre (30.0f, 30.0f), isTarget ? Theme::accent : Theme::faint);
            }

            if (isTarget && s != nullptr && s != pressed)
            {
                g.setColour (Theme::accent);
                g.drawRoundedRectangle (area.reduced (1.5f), 17.0f, 3.0f);
            }
        }

    // --- shared instances: a bar joins the blocks that run in one plugin instance
    for (int r = 0; r < ChainEngine::numRows; ++r)
    {
        SlotProcessor* prev = nullptr;
        int prevCol = -1;

        for (int c = 0; c < ChainEngine::numCols; ++c)
        {
            auto* s = engine.getAt ({ path, r, c });
            if (s == nullptr || (dragging && s == pressed))
                continue;

            auto rootOf = [] (SlotProcessor* p) { return p->isGuest() ? p->getHost() : (p->getGuests().empty() ? nullptr : p); };

            if (prev != nullptr && rootOf (s) != nullptr && rootOf (s) == rootOf (prev))
            {
                const auto a = cellArea (r, prevCol), b = cellArea (r, c);
                auto bar = Rectangle<float>::leftTopRightBottom (a.getRight() - 14.0f, a.getBottom() - 12.0f,
                                                                 b.getX() + 14.0f, a.getBottom() - 6.0f);
                g.setColour (Theme::shared);
                g.fillRoundedRectangle (bar, 3.0f);
            }

            prev = s;
            prevCol = c;
        }
    }

    if (dragging && pressed != nullptr)
    {
        auto r = cellArea (0, 0).withPosition (dragPos - dragOffset);
        paintTile (g, pressed, r, 0.85f);
    }

    if (engine.isLoading())
    {
        const auto [done, total] = engine.getLoadProgress();
        auto box = getLocalBounds().toFloat().withSizeKeepingCentre (420.0f, 96.0f);
        g.setColour (Theme::panel.withAlpha (0.94f));
        g.fillRoundedRectangle (box, 18.0f);
        g.setColour (Theme::accent);
        g.drawRoundedRectangle (box.reduced (1.0f), 18.0f, 2.0f);

        auto inner = box.reduced (26.0f, 18.0f);
        drawFittedLine (g, total > 0 ? "LOADING PRESET  " + String (done) + " / " + String (total) : String ("LOADING ..."),
                        inner.removeFromTop (30.0f), Justification::centredLeft, Theme::font (22.0f, true).withExtraKerningFactor (0.05f), Theme::text);
        inner.removeFromTop (10.0f);
        g.setColour (Theme::track);
        g.fillRoundedRectangle (inner, 5.0f);
        if (total > 0)
        {
            g.setColour (Theme::accent);
            g.fillRoundedRectangle (inner.withWidth (inner.getWidth() * (float) done / (float) total), 5.0f);
        }
    }
}

void GridView::mouseDown (const MouseEvent& e)
{
    pressedCell = cellAt (e.position);
    pressed = pressedCell ? engine.getAt ({ path, pressedCell->first, pressedCell->second }) : nullptr;
    pressedLed = false;
    dragging = false;
    longPressFired = false;
    downTime = Time::getMillisecondCounter();

    if (pressed != nullptr && e.mods.isPopupMenu())
    {
        longPressFired = true;
        if (onBlockMenu)
            onBlockMenu (pressed);
        return;
    }

    if (pressedCell)
    {
        const auto cell = cellArea (pressedCell->first, pressedCell->second);
        dragOffset = e.position - cell.getPosition();
        pressedLed = pressed != nullptr && ledArea (cell).contains (e.position);
    }
}

void GridView::mouseDrag (const MouseEvent& e)
{
    if (pressed == nullptr || longPressFired)
        return;

    if (! dragging && e.getDistanceFromDragStart() > 12)
        dragging = true;

    if (dragging)
    {
        dragPos = e.position;
        repaint();
    }
}

void GridView::mouseUp (const MouseEvent& e)
{
    auto* p = pressed;
    const bool wasDragging = dragging;
    pressed = nullptr;
    dragging = false;
    repaint();

    if (longPressFired)
        return;

    if (wasDragging && p != nullptr)
    {
        if (auto c = cellAt (e.position))
        {
            const auto error = engine.moveModule (p, { path, c->first, c->second });
            if (error.isNotEmpty() && onError)
                onError (error);
        }
        return;
    }

    if (! e.mouseWasClicked())
        return;

    if ((rowLabelArea (1).withTrimmedLeft ((float) getWidth() * 0.6f).contains (e.position) && engine.getLane (path).active)
        || rowLabelArea (0).withTrimmedLeft ((float) getWidth() * 0.7f).expanded (0.0f, 8.0f).contains (e.position))
    {
        if (onMixMenu) onMixMenu (path);   // lane mix, path level and pan
        return;
    }

    if (! pressedCell)
        return;

    if (p != nullptr)
    {
        if (pressedLed)
        {
            engine.setEngaged (p, ! p->isEngaged());   // the LED is the block's footswitch
            repaint();
        }
        else if (onOpenBlock)
        {
            onOpenBlock (p);
        }
    }
    else if (onAddBlock)
    {
        onAddBlock ({ path, pressedCell->first, pressedCell->second });
    }
}
