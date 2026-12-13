#include "UI/GridView.h"

namespace
{
    constexpr float labelH = 22.0f, labelGap = 6.0f, rowGap = 14.0f, cellGap = 8.0f, barH = 52.0f, bigTile = 112.0f;

    /** Lines (1 or 2) for a block's title and plugin name so both fit in 'height'. Text is never shrunk: a name that
        is too wide wraps onto a second line when there is room (the plugin name keeps its second line longest). */
    void fitTileLines (const String& title, const Font& titleFont, float titleH,
                       const String& source, const Font& sourceFont, float sourceH,
                       float width, float height, int& titleLines, int& sourceLines)
    {
        titleLines  = jmax (1, wrapLines (title, titleFont, width, 2).size());
        sourceLines = jmax (1, wrapLines (source, sourceFont, width, 2).size());
        while ((float) titleLines * titleH + (float) sourceLines * sourceH > height && (titleLines > 1 || sourceLines > 1))
        {
            if (titleLines > 1) --titleLines;
            else                --sourceLines;
        }
    }

    /** The plugin name line(s) of a block: the amp's channel first for amps (and blocks linked to an amp). */
    String tileSource (ChainEngine& engine, SlotProcessor* s)
    {
        const auto& spec = s->getSpec();
        String source = spec.sourceName();
        const bool linked = engine.linkedAmpOf (s) != nullptr;
        if (spec.role == ModuleRole::amp || linked)
        {
            const auto variants = s->getVariants().isEmpty() && linked ? engine.linkedAmpOf (s)->getVariants() : s->getVariants();
            if (isPositiveAndBelow (s->getSelectedVariant(), variants.size()))
                source = ModuleTypes::humanise (variants[s->getSelectedVariant()]).replace (" Amp", "") + String (CharPointer_UTF8 (" \xc2\xb7 ")) + source;
        }
        return source;
    }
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
    if (laneCollapsed())
    {
        if (row == 0)
            return { 0.0f, 0.0f, (float) getWidth(), labelH };
        return { 0.0f, (float) getHeight() - barH, (float) getWidth(), 0.0f };   // no label: the bar is the lane
    }
    const float cellH = ((float) getHeight() - 2.0f * (labelH + labelGap) - rowGap) * 0.5f;
    const float y = (float) row * (labelH + labelGap + cellH + rowGap);
    return { 0.0f, y, (float) getWidth(), labelH };
}

namespace
{
    const char* laneTitle (bool active)  { return active ? "PARALLEL LANE" : "PARALLEL LANE - add a block to split the signal"; }
    Font laneLabelFont()                 { return Theme::font (16.0f, true).withExtraKerningFactor (0.08f); }
    constexpr float removeW = 150.0f;
}

Rectangle<float> GridView::laneRemoveArea() const
{
    if (laneCollapsed())
        return {};

    // right after the lane's title, left of the mix read-out (the right 40 % opens the mix box)
    const bool active = engine.getLane (path).active;
    const auto l = rowLabelArea (1);
    const float titleW = GlyphArrangement::getStringWidth (laneLabelFont(), laneTitle (active));
    const float maxX = active ? l.getWidth() * 0.6f - removeW - 8.0f : l.getRight() - removeW;
    const float x = jmax (0.0f, jmin (titleW + 18.0f, maxX));
    return { x, l.getY(), removeW, l.getHeight() };
}

Rectangle<float> GridView::cellArea (int row, int col) const
{
    const float cellW = ((float) getWidth() - cellGap * (float) (ChainEngine::numCols - 1)) / (float) ChainEngine::numCols;
    if (laneCollapsed())
    {
        if (row == 0)
            return { (float) col * (cellW + cellGap), labelH + labelGap, cellW, (float) getHeight() - barH - rowGap - labelH - labelGap };
        return { (float) col * (cellW + cellGap), (float) getHeight() - barH, cellW, barH };   // slices of the bar
    }
    const float cellH = ((float) getHeight() - 2.0f * (labelH + labelGap) - rowGap) * 0.5f;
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

    // the loading box only shows once a load has taken more than a second (quick changes from reused / spare
    // instances finish without it - no flicker)
    const bool loading = engine.isLoading();
    if (loading && ! wasLoading)
        loadingSinceMs = Time::getMillisecondCounter();
    const bool boxNow = loading && Time::getMillisecondCounter() - loadingSinceMs >= 1000;
    if (changed || boxNow || boxShown != boxNow)
        repaint();
    wasLoading = loading;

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
    if (isBigTile (tile))   // the badge on the icon tile's top-right corner
    {
        const float x = tile.getCentreX() + bigTile * 0.5f;
        return { x - 56.0f, tile.getY() + 6.0f, 64.0f, 64.0f };
    }
    // the LED sits in the top-right corner; its touch area is the whole 52 x 58 corner of the tile
    return { tile.getRight() - 52.0f, tile.getY(), 52.0f, 58.0f };
}

void GridView::paintBigTile (Graphics& g, SlotProcessor* s, Rectangle<float> r, float alpha, float a)
{
    const auto& spec = s->getSpec();
    const bool on = s->isEngaged();

    auto inner = r.reduced (6.0f, 12.0f);
    auto icon = inner.removeFromTop (bigTile).withSizeKeepingCentre (bigTile, bigTile);
    Blocks::drawTypeTile (g, icon, spec, 22.0f, a);

    // LED badge on the corner of the icon tile
    auto led = Rectangle<float> (30.0f, 30.0f).withCentre ({ icon.getRight() - 6.0f, icon.getY() + 6.0f });
    g.setColour (Theme::bg.withMultipliedAlpha (alpha));
    g.fillEllipse (led.expanded (5.0f));
    g.setColour ((on ? Theme::led : Theme::ledOff).withMultipliedAlpha (alpha));
    g.fillEllipse (led.reduced (3.0f));
    g.setColour ((on ? Theme::led.withAlpha (0.35f) : Theme::outline2).withMultipliedAlpha (alpha));
    g.drawEllipse (led.reduced (0.5f), 1.5f);

    inner.removeFromTop (8.0f);

    // pills: footswitch number | SC | 1X
    struct Pill { String text; Colour fill, ink; float w; };
    std::vector<Pill> pills;
    const int sw = engine.stompIndexOf (s);
    if (sw >= 0)
        pills.push_back ({ String (sw + 1), Theme::control, Theme::text2, 34.0f });
    if (engine.countSceneValues (s) > 0)
        pills.push_back ({ "SC", Theme::accent.withAlpha (0.18f), Theme::accentInk, 38.0f });
    if (s->isShared())
        pills.push_back ({ "1X", Theme::shared.withAlpha (0.20f), Theme::shared, 38.0f });

    // title and plugin name at fixed sizes, each on up to two lines in the space above the pills
    const String title = s->isPlaceholder() ? "NOT LOADED" : spec.title();
    const String source = tileSource (engine, s);
    const bool linked = engine.linkedAmpOf (s) != nullptr;
    const auto titleFont = Theme::font (20.0f, true), sourceFont = Theme::font (15.0f, false).boldened();
    constexpr float titleH = 24.0f, sourceH = 19.0f;
    int titleLines = 1, sourceLines = 1;
    fitTileLines (title, titleFont, titleH, source, sourceFont, sourceH, inner.getWidth(), inner.getHeight() - (pills.empty() ? 0.0f : 34.0f),
                  titleLines, sourceLines);
    inner.removeFromTop (drawWrappedLines (g, title, inner, Justification::centredTop, titleFont,
                                           (s->isPlaceholder() ? Theme::danger : Theme::text).withMultipliedAlpha (a), titleLines, titleH));
    inner.removeFromTop (drawWrappedLines (g, source, inner, Justification::centredTop, sourceFont,
                                           (linked ? Theme::warn.withAlpha (0.85f) : Theme::dim2).withMultipliedAlpha (a), sourceLines, sourceH));
    inner.removeFromTop (8.0f);
    if (! pills.empty())
    {
        float total = 6.0f * (float) (pills.size() - 1);
        for (auto& p : pills) total += p.w;
        float x = inner.getCentreX() - total * 0.5f;
        for (auto& p : pills)
        {
            auto b = Rectangle<float> (x, inner.getY(), p.w, 26.0f);
            g.setColour (p.fill.withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (b, 8.0f);
            drawFittedLine (g, p.text, b, Justification::centred, Theme::font (15.0f, true), p.ink.withMultipliedAlpha (alpha));
            x += p.w + 6.0f;
        }
    }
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

    if (isBigTile (r))
    {
        paintBigTile (g, s, r, alpha, a);
        return;
    }

    auto inner = r.reduced (10.0f, 10.0f);

    // title and plugin name at fixed sizes, wrapping onto a second line when too wide: the icon gives up height for
    // them (down to 48 px) before a line is dropped
    const String title = s->isPlaceholder() ? "NOT LOADED" : spec.title();
    const String source = tileSource (engine, s);
    const bool linked = engine.linkedAmpOf (s) != nullptr;
    const auto titleFont = Theme::font (19.0f, true), sourceFont = Theme::font (15.0f, false).boldened();
    constexpr float titleH = 22.0f, sourceH = 18.0f, minIcon = 48.0f;
    int titleLines = 1, sourceLines = 1;
    float textW = inner.getWidth(), iconSize = 0.0f;
    auto layoutText = [&]
    {
        fitTileLines (title, titleFont, titleH, source, sourceFont, sourceH, textW, inner.getHeight() - 6.0f - minIcon,
                      titleLines, sourceLines);
        const float textH = (float) titleLines * titleH + (float) sourceLines * sourceH;
        iconSize = jmax (minIcon, jmin (84.0f, inner.getWidth() - 40.0f, inner.getHeight() - 6.0f - textH));
    };
    layoutText();

    // the badges (stomp number, SC, 1X) run down the right edge under the LED: text that reaches them keeps clear
    const int numBadges = (engine.stompIndexOf (s) >= 0 ? 1 : 0) + (engine.countSceneValues (s) > 0 ? 1 : 0) + (s->isShared() ? 1 : 0);
    const float badgesBottom = r.getY() + 38.0f + 24.0f * (float) numBadges;
    if (numBadges > 0 && badgesBottom > inner.getY() + iconSize + 6.0f)
    {
        textW = inner.getWidth() - 34.0f;
        layoutText();
    }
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
    inner = inner.withWidth (textW);
    inner.removeFromTop (drawWrappedLines (g, title, inner, Justification::topLeft, titleFont,
                                           (s->isPlaceholder() ? Theme::danger : Theme::text).withMultipliedAlpha (a), titleLines, titleH));
    drawWrappedLines (g, source, inner, Justification::topLeft, sourceFont,
                      (linked ? Theme::warn.withAlpha (0.85f) : Theme::dim2).withMultipliedAlpha (a), sourceLines, sourceH);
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
        if (! laneCollapsed())
        {
            const auto rm = laneRemoveArea();
            drawFittedLine (g, laneTitle (lane.active), l.withRight (rm.getX() - 8.0f), Justification::centredLeft,
                            labelFont, Theme::dim2);

            // REMOVE LANE: closes the empty lane, or (after asking) deletes the lane's blocks
            g.setColour (Theme::outline2);
            g.drawRoundedRectangle (rm.reduced (0.5f), rm.getHeight() * 0.5f, 1.5f);
            Icons::draw (g, Icons::get (Icons::close), rm.withWidth (rm.getHeight()).reduced (6.0f).translated (6.0f, 0.0f),
                         Theme::dim2, 2.0f);
            drawFittedLine (g, "REMOVE LANE", rm.withTrimmedLeft (rm.getHeight() + 6.0f), Justification::centredLeft,
                            Theme::font (13.0f, true).withExtraKerningFactor (0.06f), Theme::dim2);
        }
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

    const bool collapsed = laneCollapsed();
    if (collapsed)
    {
        auto bar = Rectangle<float> (0.0f, (float) getHeight() - barH, (float) getWidth(), barH);
        const bool dropHere = target && target->first == 1;
        g.setColour (Theme::sunken);
        g.fillRoundedRectangle (bar, 16.0f);
        Path outline;
        outline.addRoundedRectangle (bar.reduced (1.0f), 16.0f);
        Path dashed;
        const float lengths[] = { 7.0f, 6.0f };
        PathStrokeType (2.0f).createDashedStroke (dashed, outline, lengths, 2);
        g.setColour (dropHere ? Theme::accent : Theme::outline2);
        g.fillPath (dashed);
        auto content = bar.reduced (0.0f, 0.0f);
        Icons::draw (g, Icons::get (Icons::plus), content.withSizeKeepingCentre (26.0f, 26.0f).translated (-100.0f, 0.0f), dropHere ? Theme::accent : Theme::dim);
        drawFittedLine (g, "PARALLEL LANE", content.withSizeKeepingCentre (200.0f, 30.0f).translated (24.0f, 0.0f), Justification::centredLeft,
                        Theme::font (17.0f, true).withExtraKerningFactor (0.1f), dropHere ? Theme::accent : Theme::dim);
    }

    for (int r = 0; r < ChainEngine::numRows; ++r)
        for (int c = 0; c < ChainEngine::numCols; ++c)
        {
            if (collapsed && r == 1)
                continue;
            auto area = cellArea (r, c);
            auto* s = engine.getAt ({ path, r, c });
            const bool isTarget = target && target->first == r && target->second == c;

            if (s != nullptr && ! isDragged (s))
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

            if (isTarget && s != nullptr && ! isDragged (s))
            {
                g.setColour (Theme::accent);
                g.drawRoundedRectangle (area.reduced (1.5f), 17.0f, 3.0f);
            }
        }

    // --- grouped amp / cab / EQ: an outline around the rig, and the clasp that groups / ungroups it
    {
        const auto rig = rigInRow();
        if (engine.isRigGrouped() && ! rig.empty())
        {
            Rectangle<float> u;
            for (auto* m : rig)
                u = u.isEmpty() ? tileRect (m) : u.getUnion (tileRect (m));
            g.setColour (Theme::accent.withAlpha (0.45f));
            g.drawRoundedRectangle (u.expanded (5.0f), 22.0f, 2.0f);
        }
        if (auto clasp = claspArea())
        {
            // just the chain link: a dark halo keeps it readable over the group outline
            const bool on = engine.isRigGrouped();
            static const Path link = Drawable::parseSVGPath ("M10 13a5 5 0 0 0 7.5.5l3-3a5 5 0 0 0-7-7l-1.7 1.7M14 11a5 5 0 0 0-7.5-.5l-3 3a5 5 0 0 0 7 7l1.7-1.7");
            Icons::draw (g, link, clasp->reduced (3.0f), Theme::bg, 6.0f);
            Icons::draw (g, link, clasp->reduced (3.0f), on ? Theme::accent : Theme::dim, 2.6f);
        }
    }

    if (dragging && pressed != nullptr)
        for (auto* m : dragGroup)
            if (auto pos = engine.positionOf (m))
                paintTile (g, m, cellArea (pos->row, pos->col) + dragDelta(), 0.85f);

    // --- shared instances: ropes between the blocks that run in one plugin instance
    if (! ropesStarted)
        syncRopes();   // first paint (or no display refresh yet): the ropes start at rest
    paintRopes (g);

    boxShown = engine.isLoading() && Time::getMillisecondCounter() - loadingSinceMs >= 1000 && wasLoading;
    if (boxShown)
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

std::vector<SlotProcessor*> GridView::rigInRow() const
{
    for (int c = 0; c < ChainEngine::numCols; ++c)
        if (auto* s = engine.getAt ({ path, 0, c }); s != nullptr && s->getSpec().role == ModuleRole::amp)
        {
            auto rig = engine.rigOf (s);
            if (rig.size() >= 2)
                return rig;
        }
    return {};
}

std::optional<Rectangle<float>> GridView::claspArea() const
{
    const auto rig = rigInRow();
    if (rig.empty() || dragging)
        return std::nullopt;
    // on top of the group, in the middle: sits on the group's outline
    Rectangle<float> u;
    for (auto* m : rig)
        u = u.isEmpty() ? tileRect (m) : u.getUnion (tileRect (m));
    if (u.isEmpty())
        return std::nullopt;
    return Rectangle<float> (36.0f, 36.0f).withCentre ({ u.getCentreX(), u.getY() - 5.0f });
}

Point<float> GridView::dragDelta() const
{
    if (! pressedCell)
        return {};
    return (dragPos - dragOffset) - cellArea (pressedCell->first, pressedCell->second).getPosition();
}

void GridView::mouseDown (const MouseEvent& e)
{
    // a second finger (pinch): drop the press / drag of the first one
    if (e.source.getIndex() != activeSource && (pressed != nullptr || dragging || pressedClasp) && e.source.isTouch())
    {
        pressed = nullptr;
        dragging = false;
        pressedClasp = false;
        longPressFired = true;
        repaint();
        return;
    }
    activeSource = e.source.getIndex();
    pressedClasp = false;
    if (auto clasp = claspArea(); clasp && clasp->expanded (6.0f).contains (e.position))
    {
        pressedClasp = true;
        pressed = nullptr;
        pressedCell.reset();
        dragging = false;
        return;
    }

    pressedCell = cellAt (e.position);
    pressed = pressedCell ? engine.getAt ({ path, pressedCell->first, pressedCell->second }) : nullptr;
    pressedLed = false;
    dragging = false;
    dragSnapped = false;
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

    // a grouped amp / cab / EQ moves as one
    dragGroup.clear();
    if (pressed != nullptr)
    {
        if (engine.isRigGrouped())
            dragGroup = engine.rigOf (pressed);
        if (dragGroup.size() < 2)
            dragGroup = { pressed };
    }
}

void GridView::mouseDrag (const MouseEvent& e)
{
    if (e.source.getIndex() != activeSource || pressed == nullptr || longPressFired)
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
    if (e.source.getIndex() != activeSource)
        return;

    if (pressedClasp)
    {
        pressedClasp = false;
        if (e.mouseWasClicked())
        {
            const bool g = ! engine.isRigGrouped();
            engine.setRigGrouped (g);
            if (onError)
                onError (g ? "Amp, cab and EQ grouped - drag one to move all three. Tap the clasp again to ungroup."
                           : "Amp, cab and EQ ungrouped - each block moves on its own.");
        }
        repaint();
        return;
    }

    auto* p = pressed;
    const bool wasDragging = dragging;
    pressed = nullptr;
    dragging = false;
    dragSnapped = false;
    repaint();

    if (longPressFired)
        return;

    if (wasDragging && p != nullptr)
    {
        if (auto c = cellAt (e.position))
        {
            const CellPos to { path, c->first, c->second };
            const auto error = dragGroup.size() > 1 ? engine.moveRig (p, to) : engine.moveModule (p, to);
            if (error.isNotEmpty() && onError)
                onError (error);
        }
        return;
    }

    if (! e.mouseWasClicked())
        return;

    if (laneRemoveArea().expanded (4.0f, 3.0f).contains (e.position))
    {
        // an empty lane just closes; one with blocks closes once they are removed (the app asks first)
        laneOpen = false;
        ropes.clear();
        ropesStarted = false;
        repaint();
        if (engine.getLane (path).active && onRemoveLane)
            onRemoveLane (path);
        return;
    }

    if ((rowLabelArea (1).withTrimmedLeft ((float) getWidth() * 0.6f).contains (e.position) && engine.getLane (path).active)
        || rowLabelArea (0).withTrimmedLeft ((float) getWidth() * 0.7f).expanded (0.0f, 8.0f).contains (e.position))
    {
        if (onMixMenu) onMixMenu (path);   // lane mix, path level and pan
        return;
    }

    if (! pressedCell)
        return;

    if (laneCollapsed() && pressedCell->first == 1 && p == nullptr)
    {
        laneOpen = true;
        ropes.clear();
        ropesStarted = false;
        repaint();
        return;
    }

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

//==============================================================================
// Ropes

namespace
{
    constexpr int ropePoints = 12;
    constexpr float ropeSag = 16.0f, ropeOpacity = 0.3f, ropeGravity = 0.45f;

    /** Length of a rope spanning 'd' that hangs 'sag' deep in the middle (parabola arc). */
    float ropeLength (float d, float sag)
    {
        float len = 0.0f, px = 0.0f, py = 0.0f;
        for (int i = 1; i <= 48; ++i)
        {
            const float x = d * (float) i / 48.0f, y = 4.0f * sag * x * (d - x) / jmax (1.0f, d * d);
            len += std::hypot (x - px, y - py);
            px = x;
            py = y;
        }
        return len;
    }

    SlotProcessor* rootOf (SlotProcessor* p)
    {
        return p->isGuest() ? p->getHost() : (p->getGuests().empty() ? nullptr : p);
    }
}

Rectangle<float> GridView::tileRect (SlotProcessor* s) const
{
    if (isDragged (s))
        if (auto pos = engine.positionOf (s))
            return cellArea (pos->row, pos->col) + dragDelta();
    if (auto pos = engine.positionOf (s); pos && pos->path == path)
        return cellArea (pos->row, pos->col);
    return {};
}

std::vector<std::pair<SlotProcessor*, SlotProcessor*>> GridView::wantedLinks() const
{
    // neighbours in a row (empty cells skipped) that run in the same instance; a dragged block that tore its ropes
    // is left out, so its neighbours tie up
    std::vector<std::pair<SlotProcessor*, SlotProcessor*>> out;
    for (int r = 0; r < ChainEngine::numRows; ++r)
    {
        SlotProcessor* prev = nullptr;
        for (int c = 0; c < ChainEngine::numCols; ++c)
        {
            auto* s = engine.getAt ({ path, r, c });
            if (s == nullptr || (dragging && dragSnapped && s == pressed))
                continue;
            if (prev != nullptr && rootOf (s) != nullptr && rootOf (s) == rootOf (prev))
                out.push_back ({ prev, s });
            prev = s;
        }
    }
    return out;
}

void GridView::snapRope (Rope& r)
{
    // breaks in the middle: each half stays tied to its block, falls and fades
    const auto mid = r.pts.size() / 2;
    Rope left, right;
    left.a = r.a;
    left.pts.assign (r.pts.begin(), r.pts.begin() + (long) mid + 1);
    left.old.assign (r.old.begin(), r.old.begin() + (long) mid + 1);
    right.b = r.b;
    right.pts.assign (r.pts.begin() + (long) mid, r.pts.end());
    right.old.assign (r.old.begin() + (long) mid, r.old.end());
    for (auto* h : { &left, &right })
    {
        h->seg = r.seg;
        h->half = true;
        h->limit = 1.0e9f;
    }
    r.dead = true;
    // not into 'ropes' right away: the callers are looping over it, and growing it would leave them reading freed
    // memory (the crash when a rope snapped in 0.8)
    newHalves.push_back (std::move (left));
    newHalves.push_back (std::move (right));
}

void GridView::addNewHalves()
{
    for (auto& h : newHalves)
        ropes.push_back (std::move (h));
    newHalves.clear();
}

void GridView::syncRopes()
{
    const auto want = wantedLinks();

    for (auto& r : ropes)
        if (! r.half && ! r.dead
            && std::none_of (want.begin(), want.end(), [&] (auto& w) { return w.first == r.a && w.second == r.b; }))
        {
            if (engine.contains (r.a) && engine.contains (r.b))
                snapRope (r);
            else
                r.dead = true;   // a block went away
        }

    addNewHalves();

    for (auto& [a, b] : want)
        if (std::none_of (ropes.begin(), ropes.end(), [&] (const Rope& r) { return ! r.half && ! r.dead && r.a == a && r.b == b; }))
        {
            const auto ta = tileRect (a), tb = tileRect (b);
            const Point<float> p1 (ta.getRight() - 9.0f, ta.getBottom() - 7.0f), p2 (tb.getX() + 9.0f, tb.getBottom() - 7.0f);
            const float d = p1.getDistanceFrom (p2);

            Rope r;
            r.a = a;
            r.b = b;
            r.seg = ropeLength (d, ropeSag) / (float) (ropePoints - 1);
            r.limit = ropeLength (d, ropeSag) + 150.0f;
            r.grow = ropesStarted ? 0.0f : 1.0f;   // ties on visibly, except when the view first appears
            for (int i = 0; i < ropePoints; ++i)
            {
                const float t = (float) i / (float) (ropePoints - 1);
                const Point<float> p (p1.x + (p2.x - p1.x) * t, p1.y + (p2.y - p1.y) * t + 4.0f * ropeSag * t * (1.0f - t));
                r.pts.push_back (p);
                r.old.push_back (p);
            }
            ropes.push_back (std::move (r));
        }

    ropes.erase (std::remove_if (ropes.begin(), ropes.end(), [] (const Rope& r) { return r.dead || r.fade <= 0.0f; }), ropes.end());
    ropesStarted = true;
}

void GridView::stepRopes (bool evenWhenHidden)
{
    if (! evenWhenHidden && ! isShowing())
        return;

    syncRopes();
    float motion = 0.0f;
    bool anim = dragging;

    for (auto& r : ropes)
    {
        const size_t n = r.pts.size();
        for (size_t i = 0; i < n; ++i)
        {
            auto& p = r.pts[i];
            auto& o = r.old[i];
            const auto v = (p - o) * 0.985f;
            o = p;
            p += v + Point<float> (0.0f, ropeGravity);
        }

        const auto ta = r.a != nullptr ? tileRect (r.a) : Rectangle<float>();
        const auto tb = r.b != nullptr ? tileRect (r.b) : Rectangle<float>();
        const bool pinA = r.a != nullptr && ! ta.isEmpty(), pinB = r.b != nullptr && ! tb.isEmpty();
        const Point<float> pa (ta.getRight() - 9.0f, ta.getBottom() - 7.0f), pb (tb.getX() + 9.0f, tb.getBottom() - 7.0f);

        // the rope's length follows the gap: blocks brought closer take it in (it never hangs slack), and once nobody
        // pulls it, it settles back to its normal sag; while a block is dragged away it keeps its length and stretches
        if (! r.half && pinA && pinB && n > 1)
        {
            const float wanted = ropeLength (pa.getDistanceFrom (pb), ropeSag) / (float) (n - 1);
            const bool pulled = dragging && (isDragged (r.a) || isDragged (r.b) || r.a == pressed || r.b == pressed);
            if (wanted < r.seg)
                r.seg += (wanted - r.seg) * 0.25f;
            else if (! pulled)
                r.seg += (wanted - r.seg) * 0.1f;
            r.limit = r.seg * (float) (n - 1) + 150.0f;
        }

        const float seg = r.seg * (r.half ? 1.0f : jmax (0.05f, r.grow));

        for (int k = 0; k < 16; ++k)
        {
            if (pinA) r.pts.front() = pa;
            if (pinB) r.pts.back() = pb;
            for (size_t i = 1; i < n; ++i)
            {
                auto& p = r.pts[i - 1];
                auto& q = r.pts[i];
                const auto delta = q - p;
                const float d = jmax (1.0e-4f, delta.getDistanceFromOrigin());
                const auto corr = delta * ((d - seg) / d * 0.5f);
                const bool fixP = i - 1 == 0 && pinA, fixQ = i == n - 1 && pinB;
                if (fixP && fixQ) continue;
                if (fixP)      q -= corr * 2.0f;
                else if (fixQ) p += corr * 2.0f;
                else           { p += corr; q -= corr; }
            }
        }

        for (size_t i = 0; i < n; ++i)
            motion = jmax (motion, r.pts[i].getDistanceFrom (r.old[i]));

        if (r.grow < 1.0f) { r.grow = jmin (1.0f, r.grow + 0.06f); anim = true; }
        if (r.half)        { r.fade -= 0.02f; anim = true; }

        // a dragged block pulled its rope past the limit: it snaps, the neighbours tie up
        if (! r.half && pinA && pinB && dragging && (r.a == pressed || r.b == pressed) && pa.getDistanceFrom (pb) > r.limit)
        {
            dragSnapped = true;
            snapRope (r);
        }
    }

    addNewHalves();

    if (anim || motion > 0.03f)
        repaint();
}

void GridView::paintRopes (Graphics& g)
{
    for (auto& r : ropes)
    {
        if (r.dead || r.pts.size() < 2)
            continue;

        const float alpha = ropeOpacity * jlimit (0.0f, 1.0f, r.fade) * (r.half ? 1.0f : jmin (1.0f, 0.3f + r.grow));
        Path path;
        path.startNewSubPath (r.pts.front());
        for (size_t i = 1; i + 1 < r.pts.size(); ++i)
            path.quadraticTo (r.pts[i], (r.pts[i] + r.pts[i + 1]) * 0.5f);
        path.lineTo (r.pts.back());

        g.setColour (Theme::shared.darker (0.9f).withAlpha (alpha));
        g.strokePath (path, PathStrokeType (7.0f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (Theme::shared.withAlpha (alpha));
        g.strokePath (path, PathStrokeType (5.0f, PathStrokeType::curved, PathStrokeType::rounded));

        for (auto [blk, pt] : { std::make_pair (r.a, r.pts.front()), std::make_pair (r.b, r.pts.back()) })
            if (blk != nullptr)
            {
                auto ring = Rectangle<float> (9.0f, 9.0f).withCentre (pt);
                g.setColour (Theme::card.withAlpha (alpha * 2.0f));
                g.fillEllipse (ring);
                g.setColour (Theme::shared.withAlpha (alpha));
                g.drawEllipse (ring, 2.2f);
            }
    }
}
