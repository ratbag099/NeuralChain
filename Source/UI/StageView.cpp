#include "UI/StageView.h"
#include "UI/Widgets.h"
#include "Audio/Metronome.h"
#include "Audio/Tempo.h"

namespace
{
    constexpr uint32 beatFlashMs = 140;   // the dot of a new beat flashes brighter this long
}

StageView::StageView (ChainEngine& e, FootController& f) : engine (e), foot (f)
{
    setInterceptsMouseClicks (true, false);
}

void StageView::visibilityChanged()
{
    if (isVisible())
    {
        lastSignature = {};
        lastMetronome = {};
        startTimerHz (30);
    }
    else
    {
        stopTimer();
    }
}

String StageView::signature() const
{
    String s;
    s << (getLocation ? getLocation() : String()) << "|" << (getName ? getName() : String()) << "|" << engine.getCurrentScene()
      << "|" << engine.getSceneName (engine.getCurrentScene()) << "|";
    const int path = getPath ? getPath() : 0;
    for (int r = 0; r < ChainEngine::numRows; ++r)
        for (int c = 0; c < ChainEngine::numCols; ++c)
            if (auto* p = engine.getAt ({ path, r, c }))
                s << r << c << p->getSpec().title() << (p->isEngaged() ? "1" : "0") << ";";
    for (int i = 0; i < FootController::numSwitches; ++i)
    {
        const auto d = foot.describe (i);
        s << d.label << d.sub << d.hold << (d.lit ? "*" : "") << (d.enabled ? "" : "x") << d.colour.toString();
    }
    return s;
}

void StageView::timerCallback()
{
    // meters ease towards the values the footer measures
    const float level = getLevel ? getLevel() : 0.0f;
    const float cpu = getCpu ? getCpu() : 0.0f;
    const bool meters = std::abs (level - shownLevel) > 0.004f || std::abs (cpu - shownCpu) > 0.004f;
    shownLevel = level;
    shownCpu = cpu;

    const auto sig = signature();
    if (sig != lastSignature)
    {
        lastSignature = sig;
        repaint();
    }
    else if (meters)
    {
        const float w = designWidth();
        repaintDesign ({ 0.0f, 20.0f, 220.0f, 60.0f });
        repaintDesign ({ w - 220.0f, 20.0f, 220.0f, 60.0f });
    }

    if (const auto m = metronomeState(); m != lastMetronome)
    {
        lastMetronome = m;
        repaintDesign (metronomeArea (designWidth()));
    }
}

float StageView::designWidth() const
{
    // full screen: the app in kiosk mode, or its window covering a whole display (e.g. Game Mode on the Steam Deck)
    bool fullScreen = false;
    if (auto* top = getTopLevelComponent())
    {
        auto& desktop = Desktop::getInstance();
        if (desktop.getKioskModeComponent() == top)
            fullScreen = true;
        else if (top->isOnDesktop())
            if (auto* display = desktop.getDisplays().getDisplayForRect (top->getScreenBounds()))
                fullScreen = top->getScreenBounds() == display->totalArea;
    }
    return fullScreen ? fullScreenWidth : windowWidth;
}

AffineTransform StageView::designTransform() const
{
    const float w = designWidth();
    const float s = jmax (0.01f, jmin ((float) getWidth() / w, (float) getHeight() / designHeight));
    return AffineTransform::scale (s).translated (((float) getWidth() - w * s) * 0.5f, ((float) getHeight() - designHeight * s) * 0.5f);
}

void StageView::repaintDesign (Rectangle<float> designArea)
{
    repaint (designArea.transformedBy (designTransform()).getSmallestIntegerContainer().expanded (2));
}

String StageView::metronomeState() const
{
    auto& met = Metronome::get();
    const bool running = met.isRunning();
    const bool flash = running && Time::getMillisecondCounter() - met.getLastBeatMs() < beatFlashMs;
    String s;
    s << (running ? 1 : 0) << "|" << met.getBeats() << "|" << (running ? met.getLastBeatInBar() : -1) << "|" << (flash ? 1 : 0)
      << "|" << (met.getAccent() ? 1 : 0) << "|" << String (Tempo::get().getBpm(), 1);
    return s;
}

void StageView::paintMetronome (Graphics& g, Rectangle<float> r)
{
    auto& met = Metronome::get();
    const bool running = met.isRunning();
    const int beats = met.getBeats();
    const int current = running ? met.getLastBeatInBar() : -1;
    const bool flash = running && Time::getMillisecondCounter() - met.getLastBeatMs() < beatFlashMs;

    // one dot per beat of the bar; the beat the click is on is lit, beat 1 in its own colour when accented
    const float d = 26.0f, gap = 14.0f;
    const float total = (float) beats * d + (float) (beats - 1) * gap;
    float x = r.getCentreX() - total * 0.5f;
    const float y = r.getY() + 8.0f;

    for (int i = 0; i < beats; ++i, x += d + gap)
    {
        auto dot = Rectangle<float> (x, y, d, d);
        const Colour c = (i == 0 && met.getAccent()) ? Theme::warn : Theme::accent;

        if (i == current)
        {
            g.setColour (flash ? c.brighter (0.35f) : c);
            g.fillEllipse (flash ? dot.expanded (3.0f) : dot);
        }
        else
        {
            g.setColour (running ? c.withAlpha (0.16f) : Theme::divider);
            g.fillEllipse (dot);
            g.setColour (running ? c.withAlpha (0.55f) : Theme::outline);
            g.drawEllipse (dot.reduced (1.5f), 2.5f);
        }
    }

    const auto bpm = Tempo::get().getBpm();
    String text = String (bpm, bpm == std::round (bpm) ? 0 : 1) + " BPM";
    if (! running)
        text << String (CharPointer_UTF8 ("  \xc2\xb7  CLICK OFF"));
    drawFittedLine (g, text, { r.getX(), y + d + 10.0f, r.getWidth(), 26.0f }, Justification::centred,
                    Theme::font (19.0f, true).withExtraKerningFactor (0.08f), running ? Theme::text2 : Theme::faint);
}

void StageView::mouseUp (const MouseEvent& e)
{
    const int dx = e.getDistanceFromDragStartX(), dy = e.getDistanceFromDragStartY();
    if (std::abs (dx) > 120 && std::abs (dx) > 2 * std::abs (dy))
    {
        if (dx < 0) { if (onNextPreset) onNextPreset(); }
        else        { if (onPrevPreset) onPrevPreset(); }
        return;
    }
    if (e.mouseWasClicked() && onClose)
        onClose();
}

void StageView::paint (Graphics& g)
{
    g.fillAll (Theme::bg);

    // everything below is in design coordinates: W x 800, scaled and centred (16:10 locked in full screen)
    const float W = designWidth(), cx = W * 0.5f;
    g.addTransform (designTransform());

    // --- meters: CPU top left, output level top right
    auto bar = [&g] (Rectangle<float> r, const String& label, float value, Colour colour)
    {
        drawFittedLine (g, label, r.removeFromLeft (42.0f), Justification::centredLeft, Theme::font (13.0f, true).withExtraKerningFactor (0.12f), Theme::faint);
        r.removeFromLeft (12.0f);
        auto track = r.withSizeKeepingCentre (r.getWidth(), 12.0f);
        g.setColour (Theme::divider);
        g.fillRoundedRectangle (track, 6.0f);
        g.setColour (colour);
        g.fillRoundedRectangle (track.withWidth (track.getWidth() * jlimit (0.0f, 1.0f, value)), 6.0f);
    };
    bar ({ 40.0f, 34.0f, 150.0f, 24.0f }, "CPU", shownCpu, shownCpu > 0.8f ? Theme::danger : (shownCpu > 0.6f ? Theme::warn : Theme::accent));
    const float db = Decibels::gainToDecibels (shownLevel, -60.0f);
    bar ({ W - 190.0f, 34.0f, 150.0f, 24.0f }, "OUT", (db + 60.0f) / 60.0f, shownLevel >= 0.99f ? Theme::danger : Theme::accent);

    // --- where we are and what is playing
    drawFittedLine (g, (getLocation ? getLocation() : String()).toUpperCase(), { 220.0f, 20.0f, W - 440.0f, 30.0f }, Justification::centred,
                    Theme::font (24.0f, true).withExtraKerningFactor (0.2f), Theme::dim);
    {
        const auto name = getName ? getName() : String();
        float size = 140.0f;
        while (size > 56.0f && GlyphArrangement::getStringWidth (Theme::display (size), name) > W - 50.0f)
            size -= 4.0f;
        g.setColour (Theme::text);
        g.setFont (Theme::display (size));
        g.drawText (name, Rectangle<float> (0.0f, 46.0f, W, 150.0f), Justification::centred, false);
    }

    // --- scene pill
    {
        const int scene = engine.getCurrentScene();
        const Colour c = FootController::sceneColour (scene);
        auto r = Rectangle<float> (cx - 210.0f, 202.0f, 420.0f, 80.0f);
        g.setColour (Theme::bg.interpolatedWith (c, 0.14f));
        g.fillRoundedRectangle (r, 40.0f);
        g.setColour (c);
        g.drawRoundedRectangle (r.reduced (2.0f), 38.0f, 4.0f);

        auto name = engine.getSceneName (scene).toUpperCase();
        if (name.isEmpty())
            name = "SCENE " + String::charToString ((juce_wchar) ('A' + scene));
        const auto f = Theme::font (44.0f, true).withExtraKerningFactor (0.1f);
        const float tw = jmin (310.0f, GlyphArrangement::getStringWidth (f, name));
        const float x = r.getCentreX() - (tw + 50.0f) * 0.5f;
        auto dot = Rectangle<float> (x, r.getCentreY() - 14.0f, 28.0f, 28.0f);
        g.drawEllipse (dot.reduced (3.0f), 6.0f);
        g.fillEllipse (dot.reduced (9.0f));
        drawFittedLine (g, name, { x + 50.0f, r.getY(), tw + 4.0f, r.getHeight() }, Justification::centredLeft, f, Theme::text);
    }

    paintMetronome (g, metronomeArea (W));
    paintChain (g, { 19.0f, 282.0f, W - 38.0f, 284.0f });   // between the scene pill and the footswitches
    paintSwitches (g, { 20.0f, 566.0f, W - 40.0f, 168.0f });

    drawFittedLine (g, String (CharPointer_UTF8 ("TAP ANYWHERE TO CLOSE  \xc2\xb7  SWIPE FOR THE NEXT PRESET")), { cx - 300.0f, 764.0f, 600.0f, 24.0f }, Justification::centred,
                    Theme::font (15.0f, true).withExtraKerningFactor (0.12f), Theme::faint);
}

void StageView::paintChain (Graphics& g, Rectangle<float> area)
{
    const int path = getPath ? getPath() : 0;
    const auto lane = engine.getLane (path);

    std::vector<int> cols;
    for (int c = 0; c < ChainEngine::numCols; ++c)
        if (engine.getAt ({ path, 0, c }) != nullptr || engine.getAt ({ path, 1, c }) != nullptr)
            cols.push_back (c);

    // one chain: centred between the scene and the footswitches; with a parallel lane it starts higher to fit both rows
    if (lane.active)
        area.removeFromTop (30.0f);
    else
        area.removeFromTop (jmax (20.0f, (area.getHeight() - 120.0f) * 0.5f));

    if (cols.empty())
    {
        drawFittedLine (g, "Empty preset", area.removeFromTop (80.0f), Justification::centred, Theme::font (22.0f, true), Theme::faint);
        return;
    }

    const int n = (int) cols.size();
    const float slotW = jmin (150.0f, area.getWidth() / (float) n);
    const float icon = jmin (lane.active ? 68.0f : 84.0f, slotW - 28.0f);
    const float x0 = area.getX() + (area.getWidth() - slotW * (float) n) * 0.5f;
    const float rowH = icon + 36.0f;
    const float y0 = area.getY(), y1 = y0 + rowH + 16.0f;
    auto centreX = [&] (int i) { return x0 + slotW * ((float) i + 0.5f); };
    auto indexOf = [&] (int col) { return (int) (std::find (cols.begin(), cols.end(), col) - cols.begin()); };

    // the signal line behind the main row, and the lane's split / merge
    {
        g.setColour (Theme::outline2);
        g.drawLine (centreX (0), y0 + icon * 0.5f, centreX (n - 1), y0 + icon * 0.5f, 3.0f);
    }
    if (lane.active)
    {
        const int a = indexOf (lane.from), b = indexOf (lane.to);
        const float sx = centreX (a) - slotW * 0.5f, mx = centreX (b) + slotW * 0.5f;
        const float my = y0 + icon * 0.5f, ly = y1 + icon * 0.5f;
        Path p;
        p.startNewSubPath (sx, my);
        p.lineTo (sx, ly - 8.0f);
        p.quadraticTo (sx, ly, sx + 8.0f, ly);
        p.lineTo (mx - 8.0f, ly);
        p.quadraticTo (mx, ly, mx, ly - 8.0f);
        p.lineTo (mx, my);
        g.setColour (Theme::accent.withAlpha (0.75f));
        g.strokePath (p, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (Theme::accent);
        g.fillEllipse (sx - 5.5f, my - 5.5f, 11.0f, 11.0f);
        g.fillEllipse (mx - 5.5f, my - 5.5f, 11.0f, 11.0f);
    }

    auto block = [&] (SlotProcessor* s, float cx, float top)
    {
        const bool on = s->isEngaged();
        auto r = Rectangle<float> (icon, icon).withCentre ({ cx, top + icon * 0.5f });
        g.setColour (Theme::bg);
        g.fillRoundedRectangle (r.expanded (4.0f), icon * 0.24f);
        Blocks::drawTypeTile (g, r, s->getSpec(), icon * 0.21f, on ? 1.0f : 0.28f);

        auto led = Rectangle<float> (icon * 0.26f, icon * 0.26f).withCentre (r.getTopRight().translated (-4.0f, 4.0f));
        g.setColour (Theme::bg);
        g.fillEllipse (led.expanded (4.0f));
        g.setColour (on ? Theme::led : Theme::ledOff);
        g.fillEllipse (led);

        drawFittedLine (g, s->getSpec().title().toUpperCase(), { cx - slotW * 0.5f + 3.0f, top + icon + 8.0f, slotW - 6.0f, 26.0f }, Justification::centred,
                        Theme::font (icon < 80.0f ? 17.0f : 19.0f, true), on ? Theme::text2 : Theme::faint);
    };

    for (int i = 0; i < n; ++i)
    {
        if (auto* s = engine.getAt ({ path, 0, cols[(size_t) i] }))
            block (s, centreX (i), y0);
        if (auto* s = engine.getAt ({ path, 1, cols[(size_t) i] }))
            block (s, centreX (i), y1);
    }
}

void StageView::paintSwitches (Graphics& g, Rectangle<float> area)
{
    const int n = FootController::numSwitches;
    const float gap = 10.0f, w = (area.getWidth() - gap * (float) (n - 1)) / (float) n;

    for (int i = 0; i < n; ++i)
    {
        const auto d = foot.describe (i);
        auto r = Rectangle<float> (area.getX() + (float) i * (w + gap), area.getY(), w, area.getHeight());
        const float alpha = d.enabled ? 1.0f : 0.45f;

        g.setColour (d.lit ? Theme::bg.interpolatedWith (d.colour, 0.14f) : Colour (0xff0f1014));
        g.fillRoundedRectangle (r, 24.0f);
        g.setColour ((d.lit ? d.colour : Theme::outline).withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (r.reduced (d.lit ? 2.0f : 1.0f), 24.0f, d.lit ? 4.0f : 2.0f);

        drawFittedLine (g, String (i + 1), { r.getX() + 16.0f, r.getY() + 8.0f, 30.0f, 30.0f }, Justification::centredLeft, Theme::font (26.0f, true), Theme::dim);
        if (d.hold.isNotEmpty())
            drawWrappedLines (g, d.hold.toUpperCase(), { r.getX() + 44.0f, r.getY() + 12.0f, r.getWidth() - 58.0f, 20.0f }, Justification::centredRight,
                              Theme::font (15.0f, true).withExtraKerningFactor (0.06f), Theme::dim, 1, 20.0f);

        auto ring = Rectangle<float> (44.0f, 44.0f).withCentre ({ r.getCentreX(), r.getY() + 66.0f });
        g.setColour (d.colour.withMultipliedAlpha (alpha));
        g.drawEllipse (ring.reduced (4.0f), 8.0f);
        if (d.lit)
            g.fillEllipse (ring.withSizeKeepingCentre (13.0f, 13.0f));

        // one line each at fixed sizes, the same on every switch: too long ends in "..." (never shrunk or squeezed)
        auto text = Rectangle<float> (r.getX() + 10.0f, r.getY() + 96.0f, r.getWidth() - 20.0f, 64.0f);
        const auto ink = (d.lit ? Theme::text : Theme::text2).withMultipliedAlpha (alpha);
        if (d.sub.isNotEmpty())
        {
            drawWrappedLines (g, d.label.toUpperCase(), text.removeFromTop (36.0f), Justification::centred, Theme::font (26.0f, true), ink, 1, 36.0f);
            drawWrappedLines (g, d.sub.toUpperCase(), text.removeFromTop (26.0f), Justification::centredTop, Theme::font (19.0f, true),
                              Theme::dim, 1, 26.0f);
        }
        else
        {
            drawWrappedLines (g, d.label.toUpperCase(), text, Justification::centred, Theme::font (26.0f, true), ink, 1, 36.0f);
        }
    }
}
