#include "UI/HeaderFooter.h"
#include "Audio/Tempo.h"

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

    auto makeKnob = [this] (const String& n, double min, double max, double def, double interval, Colour c,
                            std::function<double()> get, std::function<void (double)> set, std::function<String (double)> text)
    {
        KnobComponent::Config cfg;
        cfg.name = n;
        cfg.min = min; cfg.max = max; cfg.defaultValue = def; cfg.interval = interval;
        cfg.get = std::move (get);
        cfg.set = set;
        cfg.commit = [this, set] (double v) { set (v); engine.markDirty(); };
        cfg.textFor = std::move (text);
        cfg.ringColour = c;
        cfg.labelRight = true;
        cfg.labelSize = 14.0f;
        cfg.valueSize = 24.0f;
        cfg.labelColour = Theme::dim;
        auto k = std::make_unique<KnobComponent> (cfg);
        addAndMakeVisible (*k);
        return k;
    };

    gateKnob = makeKnob ("Gate", -96.0, -10.0, -60.0, 0.5, Theme::accent,
                         [this] { return (double) engine.getInput().getGateThresholdDb(); },
                         [this] (double v) { engine.getInput().setGateThresholdDb ((float) v); },
                         [] (double v) { return String (roundToInt (v)) + " dB"; });

    transposeKnob = makeKnob ("Transpose", -12.0, 12.0, 0.0, 1.0, Theme::warn,
                              [this] { return (double) engine.getTranspose(); },
                              [this] (double v) { if (roundToInt (v) != engine.getTranspose()) engine.setTranspose (roundToInt (v)); },
                              [] (double v) { const int s = roundToInt (v); return (s > 0 ? "+" : "") + String (s) + " st"; });

    gatePower.onClick = [this] { engine.getInput().setGateEnabled (gatePower.getToggleState()); engine.markDirty(); repaint(); };
    addAndMakeVisible (gatePower);

    syncFromEngine();
    startTimerHz (15);
}

HeaderBar::~HeaderBar() = default;

void HeaderBar::setPreset (const String& loc, const String& n, bool e)
{
    if (loc == location && n == name && e == edited)
        return;
    location = loc;
    name = n;
    edited = e;
    repaint();
}

void HeaderBar::syncFromEngine()
{
    gatePower.setToggleState (engine.getInput().isGateEnabled(), dontSendNotification);
    gateKnob->refresh();
    transposeKnob->refresh();
}

void HeaderBar::timerCallback()
{
    gateKnob->refresh();
    transposeKnob->refresh();

    const bool open = engine.getInput().isGateEnabled() && engine.getInput().isGateOpen();
    if (open != gateWasOpen)
    {
        gateWasOpen = open;
        repaint (gatePill);
    }
}

void HeaderBar::resized()
{
    auto r = getLocalBounds().reduced (20, 0);
    menuButton.setBounds (r.removeFromLeft (62).withSizeKeepingCentre (62, 62));
    r.removeFromLeft (12);
    prevButton.setBounds (r.removeFromLeft (52).withSizeKeepingCentre (52, 96));
    r.removeFromLeft (10);

    // gate and transpose side by side
    auto right = r.removeFromRight (2 * 232 + 12);
    right = right.withSizeKeepingCentre (right.getWidth(), 86);
    gatePill = right.removeFromLeft (232);
    right.removeFromLeft (12);
    transposePill = right.removeFromLeft (232);

    r.removeFromRight (18);
    nextButton.setBounds (r.removeFromRight (52).withSizeKeepingCentre (52, 96));
    r.removeFromRight (10);
    nameArea = r;

    gateKnob->setBounds (gatePill.reduced (4, 4).withTrimmedRight (40));
    gatePower.setBounds (gatePill.removeFromRight (44).withSizeKeepingCentre (30, 30));
    transposeKnob->setBounds (transposePill.reduced (4, 4).withTrimmedRight (40));
}

void HeaderBar::paint (Graphics& g)
{
    g.fillAll (Theme::panel);
    g.setColour (Theme::divider);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);

    for (auto pill : { gatePill.withRight (gatePill.getRight() + 44), transposePill })
    {
        g.setColour (Theme::control);
        g.fillRoundedRectangle (pill.toFloat(), 16.0f);
        g.setColour (Theme::divider.brighter (0.1f));
        g.drawRoundedRectangle (pill.toFloat().reduced (0.5f), 16.0f, 1.0f);
    }

    if (gateWasOpen)
    {
        g.setColour (Theme::accent);
        g.fillEllipse (gatePower.getBounds().toFloat().withSizeKeepingCentre (10.0f, 10.0f));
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
    g.setColour (Theme::text);
    auto f = Theme::display (81.0f);
    const float w = GlyphArrangement::getStringWidth (f, name);
    if (w > nameRow.getWidth())
        f = f.withHeight (jmax (48.0f, 81.0f * nameRow.getWidth() / w));
    g.setFont (f);
    g.drawText (name, nameRow, Justification::centredLeft, true);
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

    if (e.mouseWasClicked() && nameArea.contains (e.getPosition()) && onPresetName)
        onPresetName();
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
    g.fillRoundedRectangle (r, 18.0f);
    g.setColour (info.lit ? info.colour : Theme::outline);
    g.drawRoundedRectangle (r, 18.0f, info.lit ? 3.0f : 1.0f);

    // number in the corner (matches the switch on the floor)
    drawFittedLine (g, String (index + 1), r.reduced (14.0f, 10.0f).removeFromTop (18.0f), Justification::topLeft,
                    Theme::font (15.0f, true), Theme::dim);
    if (info.hold.isNotEmpty())
        drawFittedLine (g, info.hold, r.reduced (12.0f, 10.0f).removeFromTop (18.0f).withTrimmedLeft (20.0f), Justification::topRight,
                        Theme::font (11.0f, true).withExtraKerningFactor (0.05f), Theme::faint);

    auto content = r.reduced (10.0f, 8.0f).withTrimmedTop (16.0f);
    auto ring = content.removeFromTop (30.0f).withSizeKeepingCentre (28.0f, 28.0f);
    g.setColour (info.enabled ? info.colour : Theme::outline2);
    g.drawEllipse (ring.reduced (2.0f), 4.0f);
    if (info.lit)
        g.fillEllipse (ring.reduced (9.0f));

    content.removeFromTop (6.0f);
    drawFittedLine (g, info.label, content.removeFromTop (26.0f), Justification::centred,
                    Theme::font (21.0f, true).withExtraKerningFactor (0.03f), info.enabled ? Theme::text : Theme::faint);
    drawFittedLine (g, info.sub, content.removeFromTop (19.0f), Justification::centred, Theme::font (15.0f, true), Theme::dim2);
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
FooterBar::FooterBar (ChainEngine& e, FootController& f) : engine (e), foot (f)
{
    modes.setFontSize (14.0f);
    modes.setSelected ((int) foot.getMode());
    modes.onChange = [this] (int i) { foot.setMode ((FootController::Mode) i); };
    addAndMakeVisible (modes);

    // metronome: tap = start / stop (flashes on the beat), the button next to it = settings
    clickButton.setFontSize (15.0f);
    clickButton.setClickingTogglesState (false);
    clickButton.onClick = [this] { Metronome::get().toggle(); timerCallback(); };
    addAndMakeVisible (clickButton);

    clickMenuButton.setIcon (Icons::menu);
    clickMenuButton.onClick = [this] { if (onMetronome) onMetronome(); };
    addAndMakeVisible (clickMenuButton);

    for (auto* n : { "PRESETS", "PLUGINS", "MIDI", "AUDIO" })
    {
        auto* b = drawerButtons.add (new BarButton (n, false));
        b->setFontSize (16.0f);
        const int index = drawerButtons.size() - 1;
        b->onClick = [this, index] { if (onDrawer) onDrawer (index); };
        addAndMakeVisible (b);
    }

    fullscreenButton.setIcon (Icons::fullscreen);
    fullscreenButton.onClick = [this] { if (onFullscreen) onFullscreen(); };
    addAndMakeVisible (fullscreenButton);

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

void FooterBar::setActiveDrawer (int d)
{
    for (int i = 0; i < drawerButtons.size(); ++i)
        drawerButtons[i]->setToggleState (i == d, dontSendNotification);
}

void FooterBar::changeListenerCallback (ChangeBroadcaster*)
{
    modes.setSelected ((int) foot.getMode());
    for (auto* s : switches)
        s->update();
}

void FooterBar::timerCallback()
{
    for (auto* s : switches)
        s->update();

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

void FooterBar::resized()
{
    auto r = getLocalBounds().reduced (16, 0).withTrimmedTop (10).withTrimmedBottom (14);
    auto top = r.removeFromTop (52);
    r.removeFromTop (10);

    modes.setBounds (top.removeFromLeft (420).withSizeKeepingCentre (420, 52));
    top.removeFromLeft (10);
    clickButton.setBounds (top.removeFromLeft (112).withSizeKeepingCentre (112, 48));
    top.removeFromLeft (4);
    clickMenuButton.setBounds (top.removeFromLeft (40).withSizeKeepingCentre (40, 48));

    fullscreenButton.setBounds (top.removeFromRight (52));
    top.removeFromRight (8);
    for (int i = drawerButtons.size(); --i >= 0;)
    {
        const int w = i == 2 ? 62 : (i == 3 ? 74 : 86);
        drawerButtons[i]->setBounds (top.removeFromRight (w));
        top.removeFromRight (8);
    }

    masterArea = top.reduced (6, 0);
    cpuArea = masterArea.removeFromLeft (jmin (88, masterArea.getWidth() / 3));
    masterArea.removeFromLeft (10);
    muteButton.setBounds (masterArea.removeFromRight (48).withSizeKeepingCentre (48, 48));
    masterArea.removeFromRight (6);

    const int gap = 10;
    const int w = (r.getWidth() - gap * (switches.size() - 1)) / switches.size();
    for (auto* s : switches)
    {
        s->setBounds (r.removeFromLeft (w));
        r.removeFromLeft (gap);
    }
}

void FooterBar::paint (Graphics& g)
{
    g.fillAll (Theme::panel);
    g.setColour (Theme::divider);
    g.fillRect (0, 0, getWidth(), 1);

    // master: two flat bars + level
    auto m = masterArea.toFloat();
    auto content = m.withSizeKeepingCentre (jmin (m.getWidth(), 150.0f), 46.0f);

    // CPU: the audio callback's load - tap for the details per block
    {
        auto c = cpuArea.toFloat().withSizeKeepingCentre ((float) cpuArea.getWidth(), 50.0f);
        g.setColour (Theme::control);
        g.fillRoundedRectangle (c, 13.0f);
        const auto col = cpu > 0.8f ? Theme::danger : (cpu > 0.6f ? Theme::warn : Theme::accent);
        g.setColour (Theme::outline);
        g.drawRoundedRectangle (c.reduced (0.5f), 13.0f, 1.0f);
        auto inner = c.reduced (12.0f, 6.0f);
        drawFittedLine (g, "CPU", inner.removeFromTop (16.0f), Justification::centredLeft,
                        Theme::font (13.0f, true).withExtraKerningFactor (0.1f), Theme::dim);
        auto bar = inner.removeFromBottom (5.0f);
        drawFittedLine (g, String (roundToInt (cpu * 100.0f)) + " %", inner, Justification::centredLeft, Theme::font (19.0f, true), col.brighter (0.3f));
        g.setColour (Theme::track);
        g.fillRoundedRectangle (bar, 2.5f);
        g.setColour (col);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * jlimit (0.0f, 1.0f, cpu)), 2.5f);
    }
    auto bars = content.removeFromLeft (22.0f);
    for (int c = 0; c < 2; ++c)
    {
        auto lane = bars.withWidth (9.0f).translated ((float) c * 13.0f, 0.0f);
        g.setColour (Theme::control.brighter (0.05f));
        g.fillRoundedRectangle (lane, 4.0f);
        const float db = Decibels::gainToDecibels (meter[c], -60.0f);
        const float frac = jmap (db, -60.0f, 0.0f, 0.0f, 1.0f);
        g.setColour (db > -3.0f ? Theme::danger : (db > -12.0f ? Theme::warn : Theme::accent));
        g.fillRoundedRectangle (lane.withTrimmedTop (lane.getHeight() * (1.0f - frac)), 4.0f);
    }

    content.removeFromLeft (12.0f);
    const bool muted = engine.getMaster().isMuted();
    drawFittedLine (g, muted ? "MUTED" : "MASTER", content.removeFromTop (18.0f), Justification::centredLeft,
                    Theme::font (14.0f, true).withExtraKerningFactor (0.08f), muted ? Theme::danger : Theme::dim);
    drawFittedLine (g, String (engine.getMaster().getGainDb(), 1) + " dB", content, Justification::centredLeft, Theme::font (22.0f, true), Theme::text);
}

void FooterBar::mouseUp (const MouseEvent& e)
{
    if (e.mouseWasClicked() && masterArea.contains (e.getPosition()) && onMaster)
        onMaster();
    else if (e.mouseWasClicked() && cpuArea.contains (e.getPosition()) && onCpu)
        onCpu();
}
