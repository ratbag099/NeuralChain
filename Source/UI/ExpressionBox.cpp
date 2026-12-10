#include "UI/ExpressionBox.h"

ExpressionBox::ExpressionBox (ChainEngine& e, int mapIndex)
    : engine (e), index (mapIndex),
      cc (isPositiveAndBelow (mapIndex, (int) e.getExpressionMaps().size()) ? e.getExpressionMaps()[(size_t) mapIndex].cc : -1)
{
    // heel / toe: from the pedal's position right now (rock it to that end first)
    heelButton.onClick = [this]
    {
        if (const int v = engine.getLastCCValue (cc); v >= 0)
            apply ([v] (ChainEngine::ExprMap& m) { m.heel = v; });
    };
    toeButton.onClick = [this]
    {
        if (const int v = engine.getLastCCValue (cc); v >= 0)
            apply ([v] (ChainEngine::ExprMap& m) { m.toe = v; });
    };
    resetButton.onClick = [this] { apply ([] (ChainEngine::ExprMap& m) { m.heel = 0; m.toe = 127; }); };

    curve.setSelected (current().curve);
    curve.onChange = [this] (int i) { apply ([i] (ChainEngine::ExprMap& m) { m.curve = i; }); };

    auto knob = [this] (const String& name, bool isHi)
    {
        KnobComponent::Config c;
        c.name = name;
        c.min = 0.0; c.max = 100.0; c.defaultValue = isHi ? 100.0 : 0.0;
        c.get = [this, isHi] { const auto m = current(); return (double) (isHi ? m.hi : m.lo) * 100.0; };
        c.set = [this, isHi] (double v)
        {
            apply ([isHi, v] (ChainEngine::ExprMap& m) { (isHi ? m.hi : m.lo) = (float) (v / 100.0); });
        };
        c.commit = c.set;
        c.textFor = [] (double v) { return String (roundToInt (v)) + " %"; };
        c.labelRight = true;
        c.labelSize = 13.0f;
        c.valueSize = 19.0f;
        auto k = std::make_unique<KnobComponent> (c);
        addAndMakeVisible (*k);
        return k;
    };
    loKnob = knob ("Knob at heel", false);
    hiKnob = knob ("Knob at toe", true);

    for (auto* b : { &heelButton, &toeButton, &resetButton, &removeButton })
    {
        b->setFontSize (16.0f);
        addAndMakeVisible (*b);
    }
    curve.setFontSize (15.0f);
    addAndMakeVisible (curve);

    removeButton.onClick = [this]
    {
        if (valid())
            engine.removeExpressionMap (index);
        close();
    };

    setSize (600, 470);
    startTimerHz (20);
}

bool ExpressionBox::valid() const
{
    const auto& maps = engine.getExpressionMaps();
    return isPositiveAndBelow (index, (int) maps.size()) && maps[(size_t) index].cc == cc;
}

ChainEngine::ExprMap ExpressionBox::current() const
{
    return valid() ? engine.getExpressionMaps()[(size_t) index] : ChainEngine::ExprMap();
}

void ExpressionBox::apply (const std::function<void (ChainEngine::ExprMap&)>& change)
{
    if (! valid())
        return;
    auto m = current();
    change (m);
    engine.setExpressionMap (index, m);
    repaint();
}

void ExpressionBox::close()
{
    stopTimer();
    if (auto* box = findParentComponentOfClass<CallOutBox>())
        box->dismiss();
}

void ExpressionBox::timerCallback()
{
    if (! valid())
    {
        close();   // the mapping went away (another preset, removed)
        return;
    }

    if (const int v = engine.getLastCCValue (cc); v != shownValue)
    {
        shownValue = v;
        repaint (meterArea.expanded (4));
        repaint (calibArea);
    }
    loKnob->refresh();
    hiKnob->refresh();
}

void ExpressionBox::resized()
{
    auto r = getLocalBounds().reduced (22, 18);
    titleArea = r.removeFromTop (34);
    r.removeFromTop (10);
    meterArea = r.removeFromTop (70);
    r.removeFromTop (14);

    calibArea = r.removeFromTop (22);
    r.removeFromTop (6);
    auto row = r.removeFromTop (48);
    const int w = (row.getWidth() - 20) / 3;
    heelButton.setBounds (row.removeFromLeft (w));
    row.removeFromLeft (10);
    toeButton.setBounds (row.removeFromLeft (w));
    row.removeFromLeft (10);
    resetButton.setBounds (row);
    r.removeFromTop (14);

    curveLabel = r.removeFromTop (22);
    r.removeFromTop (6);
    curve.setBounds (r.removeFromTop (46));
    r.removeFromTop (14);

    rangeLabel = r.removeFromTop (22);
    auto knobs = r.removeFromTop (64);
    loKnob->setBounds (knobs.removeFromLeft (knobs.getWidth() / 2));
    hiKnob->setBounds (knobs);

    removeButton.setBounds (r.removeFromBottom (46).removeFromRight (220));
}

void ExpressionBox::paint (Graphics& g)
{
    const auto m = current();

    String what = "missing block";
    if (auto* p = engine.byId (m.blockId))
    {
        what = p->getSpec().title();
        if (auto ctl = p->findControl (m.key))
            what << " " << ctl->label;
    }
    drawFittedLine (g, "CC " + String (cc) + "  >  " + what, titleArea.toFloat(), Justification::centredLeft, Theme::font (21.0f, true), Theme::text);

    // live: the raw CC (thin, with the heel / toe marks) and the knob position it gives (thick)
    auto meter = meterArea.toFloat();
    const int raw = engine.getLastCCValue (cc);
    auto rawBar = meter.removeFromTop (18.0f);
    meter.removeFromTop (8.0f);
    auto posBar = meter.removeFromTop (28.0f);
    auto caption = meter;

    g.setColour (Theme::sunken);
    g.fillRoundedRectangle (rawBar, 4.0f);
    g.fillRoundedRectangle (posBar, 8.0f);
    g.setColour (Theme::outline);
    g.drawRoundedRectangle (posBar, 8.0f, 1.0f);

    auto xFor = [&] (Rectangle<float> bar, float v01) { return bar.getX() + bar.getWidth() * jlimit (0.0f, 1.0f, v01); };
    if (raw >= 0)
    {
        g.setColour (Theme::dim);
        g.fillRoundedRectangle (rawBar.withWidth (rawBar.getWidth() * (float) raw / 127.0f), 4.0f);
    }
    g.setColour (Theme::warn);
    for (auto end : { m.heel, m.toe })
    {
        const float x = xFor (rawBar, (float) end / 127.0f);
        g.fillRect (x - 1.0f, rawBar.getY() - 3.0f, 2.0f, rawBar.getHeight() + 6.0f);
    }

    const float pos = raw >= 0 ? ChainEngine::expressionPosition (m, raw) : 0.0f;
    const float knob = m.lo + (m.hi - m.lo) * pos;
    if (raw >= 0)
    {
        g.setColour (Theme::accent);
        g.fillRoundedRectangle (posBar.withWidth (jmax (posBar.getHeight(), posBar.getWidth() * knob)), 8.0f);
    }
    drawFittedLine (g, raw >= 0 ? "Pedal sends " + String (raw) + "   >   knob at " + String (roundToInt (knob * 100.0f)) + " %"
                                : String ("Move the pedal to see it here"),
                    caption, Justification::centredLeft, Theme::font (15.0f), Theme::dim2);

    drawFittedLine (g, "HEEL " + String (m.heel) + "   TOE " + String (m.toe) + "   - rock the pedal to one end, then tap SET",
                    calibArea.toFloat(), Justification::centredLeft, Theme::font (14.0f, true), Theme::dim);
    drawFittedLine (g, "CURVE", curveLabel.toFloat(), Justification::centredLeft, Theme::font (14.0f, true).withExtraKerningFactor (0.08f), Theme::dim);
    drawFittedLine (g, "KNOB RANGE  (toe below heel turns it around)", rangeLabel.toFloat(), Justification::centredLeft,
                    Theme::font (14.0f, true).withExtraKerningFactor (0.04f), Theme::dim);
}
