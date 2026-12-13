#include "UI/HeaderFooter.h"
#include "Audio/Tempo.h"
#include "Audio/Metronome.h"

//==============================================================================
HeaderBar::HeaderBar (ChainEngine& e) : engine (e)
{
    menuButton.setIcon (Icons::menu);
    prevButton.setIcon (Icons::left);
    nextButton.setIcon (Icons::right);
    menuButton.setCornerRadius (16.0f);

    menuButton.onClick = [this] { if (onMenu) onMenu(); };
    prevButton.onClick = [this] { if (onPrevious) onPrevious(); };
    nextButton.onClick = [this] { if (onNext) onNext(); };

    for (auto* b : { &menuButton, &prevButton, &nextButton })
        addAndMakeVisible (*b);

    // metronome: tap = start / stop (flashes on the beat), the button next to it = settings
    clickButton.setFontSize (18.0f);
    clickButton.setClickingTogglesState (false);
    clickButton.onClick = [this] { Metronome::get().toggle(); timerCallback(); };
    addAndMakeVisible (clickButton);

    clickMenuButton.setIcon (Icons::menu);
    clickMenuButton.onClick = [this] { if (onMetronome) onMetronome(); };
    addAndMakeVisible (clickMenuButton);

    muteButton.setIcon (Icons::mute);
    muteButton.setClickingTogglesState (false);
    muteButton.onClick = [this]
    {
        auto& master = engine.getMaster();
        master.setMuted (! master.isMuted());
        timerCallback();
        repaint (masterArea);
    };
    addAndMakeVisible (muteButton);

    startTimerHz (20);
}

HeaderBar::~HeaderBar() = default;

void HeaderBar::setPreset (const String& loc, const String& n, bool e)
{
    if (loc == location && n == name && e == edited)
        return;
    location = loc;
    if (n != name)
    {
        name = n;
        nameWidth = GlyphArrangement::getStringWidth (Theme::display (81.0f), name);
        tickerOffset = 0.0f;
        tickerStartMs = Time::getMillisecondCounterHiRes();
    }
    edited = e;
    repaint();
}

Rectangle<float> HeaderBar::nameRowArea() const
{
    // the same split as paint(): the BANK · PRESET line, then the name row
    auto n = nameArea.toFloat();
    n.removeFromTop (n.getHeight() * 0.5f - 40.0f);
    return n.removeFromTop (84.0f);
}

float HeaderBar::nameOverflow() const
{
    return nameWidth - nameRowArea().getWidth();
}

void HeaderBar::stepTicker()
{
    const float overflow = nameOverflow();
    if (overflow <= 0.0f)
    {
        if (tickerOffset != 0.0f)
        {
            tickerOffset = 0.0f;
            repaint (nameArea);
        }
        return;
    }

    constexpr double pauseMs = 1000.0, pixelsPerSecond = 70.0;
    const double travelMs = (double) overflow / pixelsPerSecond * 1000.0;
    const double cycleMs = 2.0 * (pauseMs + travelMs);
    const double t = std::fmod (Time::getMillisecondCounterHiRes() - tickerStartMs, cycleMs);

    double frac;
    if (t < pauseMs)                           frac = 0.0;                                      // still at the start
    else if (t < pauseMs + travelMs)           frac = (t - pauseMs) / travelMs;                 // to the end
    else if (t < 2.0 * pauseMs + travelMs)     frac = 1.0;                                      // still at the end
    else                                       frac = 1.0 - (t - 2.0 * pauseMs - travelMs) / travelMs;   // back

    const float offset = (float) (overflow * jlimit (0.0, 1.0, frac));
    if (std::abs (offset - tickerOffset) >= 0.25f)
    {
        tickerOffset = offset;
        repaint (nameRowArea().getSmallestIntegerContainer());
    }
}

void HeaderBar::syncFromEngine()
{
    repaint (masterArea);
}

void HeaderBar::timerCallback()
{
    const auto bpm = Tempo::get().getBpm();
    const auto t = "CLICK " + String (bpm, bpm == std::round (bpm) ? 0 : 1) + (Tempo::get().isFromMidiClock() ? " MIDI" : "");
    if (t != clickButton.getButtonText())
        clickButton.setButtonText (t);

    auto& met = Metronome::get();
    const bool running = met.isRunning();
    const bool beat = running && Time::getMillisecondCounter() - met.getLastBeatMs() < 110;
    if (clickButton.getToggleState() != running)
        clickButton.setToggleState (running, dontSendNotification);
    clickButton.setFilled (beat);

    const bool muted = engine.getMaster().isMuted();   // also muted by the tuner or the master box
    if (muteButton.getToggleState() != muted)
    {
        muteButton.setToggleState (muted, dontSendNotification);
        muteButton.setFilled (muted);
        repaint (masterArea);
    }

    bool changed = false;
    for (int c = 0; c < 2; ++c)
    {
        const float next = jmax (engine.getMaster().takePeak (c), meter[c] * 0.85f);
        changed = changed || std::abs (next - meter[c]) > 0.002f;
        meter[c] = next < 0.001f ? 0.0f : next;
    }
    if (changed)
        repaint (masterArea);

    const float c = cpu * 0.8f + engine.getAudioCpu() * 0.2f;
    if (std::abs (c - cpu) > 0.004f)
    {
        cpu = c;
        repaint (cpuArea);
    }
}

void HeaderBar::resized()
{
    auto r = getLocalBounds().reduced (20, 0);
    menuButton.setBounds (r.removeFromLeft (62).withSizeKeepingCentre (62, 62));
    r.removeFromLeft (12);
    prevButton.setBounds (r.removeFromLeft (52).withSizeKeepingCentre (52, 96));
    r.removeFromLeft (10);

    // the right-hand panel: CLICK / settings / MUTE / CPU on the top row, MASTER and its meter below
    panelArea = r.removeFromRight (488).withSizeKeepingCentre (488, 110);
    r.removeFromRight (18);
    nextButton.setBounds (r.removeFromRight (52).withSizeKeepingCentre (52, 96));
    r.removeFromRight (10);
    nameArea = r;

    auto inner = panelArea.reduced (12, 7);
    auto top = inner.removeFromTop (48);
    clickButton.setBounds (top.removeFromLeft (172));
    top.removeFromLeft (8);
    clickMenuButton.setBounds (top.removeFromLeft (58));
    top.removeFromLeft (8);
    muteButton.setBounds (top.removeFromLeft (58));
    top.removeFromLeft (14);
    cpuArea = top;
    inner.removeFromTop (2);
    masterArea = inner;
}

void HeaderBar::paint (Graphics& g)
{
    g.fillAll (Theme::panel);
    g.setColour (Theme::divider);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);

    g.setColour (Theme::control);
    g.fillRoundedRectangle (panelArea.toFloat(), 16.0f);
    g.setColour (Theme::divider.brighter (0.1f));
    g.drawRoundedRectangle (panelArea.toFloat().reduced (0.5f), 16.0f, 1.0f);

    // CPU: the audio callback's load - tap for the details per block
    {
        auto c = cpuArea.toFloat();
        const auto col = cpu > 0.8f ? Theme::danger : (cpu > 0.6f ? Theme::warn : Theme::accent);
        drawFittedLine (g, "CPU", c.removeFromTop (18.0f).withTrimmedLeft (4.0f), Justification::centredLeft,
                        Theme::font (14.0f, true).withExtraKerningFactor (0.1f), Theme::dim);
        drawFittedLine (g, String (roundToInt (cpu * 100.0f)) + " %", c.removeFromTop (26.0f).withTrimmedLeft (4.0f),
                        Justification::centredLeft, Theme::font (22.0f, true), col.brighter (0.3f));
        auto bar = c.withTrimmedLeft (4.0f).removeFromTop (5.0f);
        g.setColour (Theme::track);
        g.fillRoundedRectangle (bar, 2.5f);
        g.setColour (col);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * jlimit (0.0f, 1.0f, cpu)), 2.5f);
    }

    // master: level text + two flat meter bars - tap for the master level / output EQ
    {
        auto m = masterArea.toFloat();
        const bool muted = engine.getMaster().isMuted();
        auto text = m.removeFromLeft (236.0f);
        drawFittedLine (g, muted ? "MUTED" : "MASTER", text.removeFromLeft (84.0f), Justification::centredLeft,
                        Theme::font (14.0f, true).withExtraKerningFactor (0.08f), muted ? Theme::danger : Theme::dim);
        drawFittedLine (g, String (engine.getMaster().getGainDb(), 1) + " dB", text, Justification::centredLeft,
                        Theme::font (25.0f, true), Theme::text);

        m.removeFromLeft (6.0f);
        auto bars = m.withSizeKeepingCentre (m.getWidth(), 22.0f);
        for (int c = 0; c < 2; ++c)
        {
            auto lane = bars.removeFromTop (10.0f);
            bars.removeFromTop (2.0f);
            g.setColour (Theme::control.brighter (0.08f));
            g.fillRoundedRectangle (lane, 4.0f);
            const float db = Decibels::gainToDecibels (meter[c], -60.0f);
            const float frac = jlimit (0.0f, 1.0f, jmap (db, -60.0f, 0.0f, 0.0f, 1.0f));   // above 0 dBFS: full, not past the track
            g.setColour (db > -3.0f ? Theme::danger : (db > -12.0f ? Theme::warn : Theme::accent));
            g.fillRoundedRectangle (lane.withWidth (lane.getWidth() * frac), 4.0f);
        }
    }

    auto n = nameArea.toFloat();
    auto loc = n.removeFromTop (n.getHeight() * 0.5f - 40.0f).removeFromBottom (22.0f);
    const auto locFont = Theme::font (16.0f, true).withExtraKerningFactor (0.12f);
    drawFittedLine (g, location, loc, Justification::centredLeft, locFont, Theme::dim);
    if (edited)
    {
        const float w = GlyphArrangement::getStringWidth (locFont, location);
        drawFittedLine (g, String (CharPointer_UTF8 ("\xc2\xb7  EDITED")), loc.withTrimmedLeft (w + 10.0f), Justification::centredLeft, locFont, Theme::warn);
    }

    auto nameRow = n.removeFromTop (84.0f);
    // always the full size: a name too long for the row scrolls (stepTicker) instead of shrinking
    {
        Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (nameRow.getSmallestIntegerContainer());
        g.setColour (Theme::text);
        g.setFont (Theme::display (81.0f));
        g.drawText (name, nameRow.withX (nameRow.getX() - tickerOffset).withWidth (jmax (nameRow.getWidth(), nameWidth + 4.0f)),
                    Justification::centredLeft, false);
    }
}

void HeaderBar::mouseUp (const MouseEvent& e)
{
    // swipe across the preset name: next (to the left) / previous (to the right) preset
    const int dx = e.getDistanceFromDragStartX(), dy = e.getDistanceFromDragStartY();
    if (nameArea.contains (e.getMouseDownPosition()) && std::abs (dx) > 90 && std::abs (dx) > 2 * std::abs (dy))
    {
        if (dx < 0) { if (onNext) onNext(); }
        else        { if (onPrevious) onPrevious(); }
        return;
    }

    if (! e.mouseWasClicked())
        return;

    if (nameArea.contains (e.getPosition()) && onPresetName)
        onPresetName();
    else if (masterArea.contains (e.getPosition()) && onMaster)
        onMaster();
    else if (cpuArea.contains (e.getPosition()) && onCpu)
        onCpu();
}

//==============================================================================
FootswitchButton::FootswitchButton (FootController& f, int i) : foot (f), index (i)
{
    update();
}

void FootswitchButton::update()
{
    auto next = foot.describe (index);
    if (next.label != info.label || next.sub != info.sub || next.lit != info.lit || next.colour != info.colour
        || next.enabled != info.enabled || next.hold != info.hold)
    {
        info = next;
        repaint();
    }
}

void FootswitchButton::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.5f);
    const bool down = isMouseButtonDown();

    g.setColour (info.lit ? info.colour.withAlpha (0.14f) : (down ? Theme::control.brighter (0.1f) : Theme::control));
    g.fillRoundedRectangle (r, 20.0f);
    g.setColour (info.lit ? info.colour : Theme::outline);
    g.drawRoundedRectangle (r, 20.0f, info.lit ? 3.0f : 1.5f);

    // number in the corner (matches the switch on the floor)
    drawFittedLine (g, String (index + 1), r.reduced (16.0f, 10.0f).removeFromTop (24.0f), Justification::topLeft,
                    Theme::font (20.0f, true), Theme::dim);
    if (info.hold.isNotEmpty())
        drawWrappedLines (g, info.hold, r.reduced (14.0f, 12.0f).removeFromTop (20.0f).withTrimmedLeft (30.0f), Justification::topRight,
                          Theme::font (14.0f, true).withExtraKerningFactor (0.05f), Theme::dim, 1, 20.0f);

    // the big ring (filled when the switch is on)
    const float ringSize = jmin (78.0f, r.getHeight() * 0.48f);
    auto ring = Rectangle<float> (ringSize, ringSize).withCentre ({ r.getCentreX(), r.getY() + 30.0f + ringSize * 0.5f });
    g.setColour (info.enabled ? info.colour : Theme::outline2);
    g.drawEllipse (ring.reduced (4.5f), 9.0f);
    if (info.lit)
        g.fillEllipse (ring.withSizeKeepingCentre (ringSize * 0.34f, ringSize * 0.34f));

    // one line each at fixed sizes: too long ends in an ellipsis (never shrunk, squeezed or wrapped)
    auto text = r.withTrimmedTop (30.0f + ringSize + 4.0f).reduced (8.0f, 0.0f).withTrimmedBottom (8.0f);
    const auto labelInk = info.enabled ? Theme::text : Theme::dim;
    if (info.sub.isNotEmpty())
    {
        auto label = text.removeFromTop (text.getHeight() * 0.6f);
        drawWrappedLines (g, info.label, label, Justification::centred, Theme::font (24.0f, true).withExtraKerningFactor (0.02f),
                          labelInk, 1, label.getHeight());
        drawWrappedLines (g, info.sub, text, Justification::centredTop, Theme::font (16.0f, true), Theme::dim2, 1, 20.0f);
    }
    else
    {
        drawWrappedLines (g, info.label, text, Justification::centred, Theme::font (24.0f, true).withExtraKerningFactor (0.02f),
                          labelInk, 1, text.getHeight());
    }
}

void FootswitchButton::mouseDown (const MouseEvent&)
{
    foot.switchDown (index, true);
    repaint();
}

void FootswitchButton::mouseUp (const MouseEvent&)
{
    foot.switchUp (index, true);
    repaint();
}

//==============================================================================
StringArray ModeStrips::names()
{
    return { "SCENES", "STOMPS", "PRESETS", "LOOPER", "SETLIST" };   // in FootController::Mode order
}

Colour ModeStrips::colourFor (int mode)
{
    static const Colour c[] = { Colour (0xff4fd1e8), Colour (0xffe879f9), Colour (0xffa3e635), Colour (0xfffb7185), Colour (0xfffbbf24) };
    return c[jlimit (0, 4, mode)];
}

ModeStrips::ModeStrips() {}

void ModeStrips::setMode (int mode, bool animate)
{
    mode = jlimit (0, 4, mode);
    if (mode == selected && animate)
        return;

    selected = mode;
    if (animate)
    {
        startTimerHz (60);
    }
    else
    {
        for (int i = 0; i < 5; ++i)
            grow[(size_t) i] = i == selected ? 1.0f : 0.0f;
        repaint();
    }
}

void ModeStrips::timerCallback()
{
    bool moving = false;
    for (int i = 0; i < 5; ++i)
    {
        const float target = i == selected ? 1.0f : 0.0f;
        float& v = grow[(size_t) i];
        v += (target - v) * 0.26f;
        if (std::abs (target - v) < 0.004f)
            v = target;
        else
            moving = true;
    }
    if (! moving)
        stopTimer();
    repaint();
}

std::array<Rectangle<float>, 5> ModeStrips::stripAreas() const
{
    constexpr float gap = 8.0f;
    const auto b = getLocalBounds().toFloat();
    float weights[5], sum = 0.0f;
    for (int i = 0; i < 5; ++i)
    {
        weights[i] = 1.0f + 2.0f * grow[(size_t) i];
        sum += weights[i];
    }

    const float total = b.getWidth() - gap * 4.0f;
    std::array<Rectangle<float>, 5> out;
    float x = b.getX();
    for (int i = 0; i < 5; ++i)
    {
        const float w = total * weights[i] / sum;
        const float h = 8.0f + 18.0f * grow[(size_t) i];
        out[(size_t) i] = Rectangle<float> (x, b.getCentreY() - h * 0.5f, w, h);
        x += w + gap;
    }
    return out;
}

void ModeStrips::paint (Graphics& g)
{
    const auto areas = stripAreas();
    const auto n = names();
    for (int i = 0; i < 5; ++i)
    {
        const float t = grow[(size_t) i];
        const auto colour = colourFor (i).withAlpha (0.5f + 0.5f * t);
        g.setColour (colour);
        g.fillRoundedRectangle (areas[(size_t) i], jmin (5.0f, areas[(size_t) i].getHeight() * 0.5f));

        const float labelAlpha = jlimit (0.0f, 1.0f, (t - 0.5f) * 2.0f);
        if (labelAlpha > 0.01f)
            drawFittedLine (g, n[i], areas[(size_t) i], Justification::centred,
                            Theme::font (15.0f, true).withExtraKerningFactor (0.16f), Colour (0xff071014).withAlpha (labelAlpha));
    }
}

void ModeStrips::mouseUp (const MouseEvent& e)
{
    if (! e.mouseWasClicked())
        return;

    const auto areas = stripAreas();
    int best = -1;
    float bestDistance = 1.0e9f;
    for (int i = 0; i < 5; ++i)
    {
        const float d = std::abs (areas[(size_t) i].getCentreX() - e.position.x);
        const bool inside = e.position.x >= areas[(size_t) i].getX() - 4.0f && e.position.x <= areas[(size_t) i].getRight() + 4.0f;
        if (inside && d < bestDistance)
        {
            best = i;
            bestDistance = d;
        }
    }

    if (best >= 0 && best != selected && onPick)
        onPick (best);
}

//==============================================================================
FooterBar::FooterBar (ChainEngine& e, FootController& f) : engine (e), foot (f)
{
    strips.onPick = [this] (int i) { foot.setMode ((FootController::Mode) i); };
    strips.setMode ((int) foot.getMode(), false);
    lastMode = (int) foot.getMode();
    addAndMakeVisible (strips);

    for (int i = 0; i < FootController::numSwitches; ++i)
        addAndMakeVisible (switches.add (new FootswitchButton (foot, i)));

    foot.addChangeListener (this);
    engine.addChangeListener (this);
    startTimerHz (20);
}

FooterBar::~FooterBar()
{
    foot.removeChangeListener (this);
    engine.removeChangeListener (this);
}

void FooterBar::changeListenerCallback (ChangeBroadcaster*)
{
    const int mode = (int) foot.getMode();
    if (mode != lastMode)
    {
        lastMode = mode;
        strips.setMode (mode);
        if (onModeChanged)
            onModeChanged (mode);
    }

    for (auto* s : switches)
        s->update();
}

void FooterBar::timerCallback()
{
    for (auto* s : switches)
        s->update();
}

void FooterBar::resized()
{
    auto r = getLocalBounds().reduced (16, 0);
    strips.setBounds (r.removeFromTop (42).withTrimmedTop (2));
    r.removeFromTop (2);
    r = r.withTrimmedBottom (12);

    const int gap = 12;
    const int w = (r.getWidth() - gap * (switches.size() - 1)) / switches.size();
    for (auto* s : switches)
    {
        s->setBounds (r.removeFromLeft (w));
        r.removeFromLeft (gap);
    }
}

void FooterBar::paint (Graphics& g)
{
    g.fillAll (Colours::black);
}
