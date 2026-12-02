#include "UI/TunerView.h"
#include "Presets/PresetLibrary.h"

TunerView::TunerView()
{
    setInterceptsMouseClicks (true, false);
}

void TunerView::visibilityChanged()
{
    if (isVisible())
    {
        Tuner::get().reset();
        startTimerHz (30);
    }
    else
    {
        stopTimer();
    }
}

void TunerView::timerCallback()
{
    auto r = Tuner::get().analyse();
    if (r.valid)
    {
        reading = r;
        lastValidMs = Time::getMillisecondCounter();
        shownCents += (r.cents - shownCents) * 0.45f;
    }
    else if (Time::getMillisecondCounter() - lastValidMs > 1200)
    {
        reading.valid = false;
    }
    repaint();
}

void TunerView::paint (Graphics& g)
{
    g.fillAll (Theme::bg);
    auto r = getLocalBounds().toFloat().reduced (40.0f, 30.0f);

    auto top = r.removeFromTop (40.0f);
    drawFittedLine (g, "TUNER", top, Justification::centredLeft, Theme::font (22.0f, true).withExtraKerningFactor (0.12f), Theme::accentInk);
    drawFittedLine (g, "OUTPUT MUTED   A = " + String (Tuner::get().getReferenceHz(), 0) + " Hz", top, Justification::centredRight,
                    Theme::font (20.0f, true).withExtraKerningFactor (0.08f), Theme::warn);

    const bool valid = reading.valid;
    const float cents = valid ? shownCents : 0.0f;
    const bool inTune = valid && std::abs (cents) < 3.0f;
    const Colour noteColour = ! valid ? Theme::faint : (inTune ? Colour (0xff45c27a) : Theme::text);

    // note name
    auto noteArea = r.removeFromTop (r.getHeight() * 0.58f);
    g.setColour (noteColour);
    g.setFont (Theme::display (300.0f));
    const auto note = valid ? reading.noteName : String ("-");
    g.drawText (note, noteArea, Justification::centred, false);
    if (valid)
    {
        const float w = GlyphArrangement::getStringWidth (Theme::display (300.0f), note);
        g.setFont (Theme::display (64.0f));
        g.setColour (Theme::dim);
        g.drawText (String (reading.octave), Rectangle<float> (noteArea.getCentreX() + w * 0.5f + 10.0f, noteArea.getCentreY() + 40.0f, 100.0f, 80.0f),
                    Justification::centredLeft, false);
    }

    // cents bar: 41 segments
    auto bar = r.removeFromTop (70.0f).reduced (40.0f, 0.0f);
    const int segs = 41;
    const float gap = 6.0f;
    const float w = (bar.getWidth() - gap * (segs - 1)) / segs;
    const int lit = valid ? jlimit (0, segs - 1, roundToInt ((cents + 50.0f) / 100.0f * (segs - 1))) : -1;
    for (int i = 0; i < segs; ++i)
    {
        const bool centre = i == segs / 2;
        auto s = Rectangle<float> (bar.getX() + (float) i * (w + gap), bar.getY() + (centre ? 0.0f : 12.0f), w, bar.getHeight() - (centre ? 0.0f : 24.0f));
        Colour c = Theme::control.brighter (0.06f);
        if (i == lit)
            c = inTune ? Colour (0xff45c27a) : (std::abs (cents) < 15.0f ? Theme::warn : Theme::led);
        else if (centre)
            c = Theme::outline;
        g.setColour (c);
        g.fillRoundedRectangle (s, 4.0f);
    }

    auto labels = r.removeFromTop (60.0f).reduced (40.0f, 0.0f);
    const auto lf = Theme::font (22.0f, true);
    drawFittedLine (g, "FLAT", labels, Justification::centredLeft, lf, Theme::dim);
    drawFittedLine (g, "SHARP", labels, Justification::centredRight, lf, Theme::dim);
    drawFittedLine (g, valid ? String (cents >= 0.0f ? "+" : "") + String (roundToInt (cents)) + " cents   " + String (reading.hz, 1) + " Hz"
                             : String ("play a string"),
                    labels, Justification::centred, Theme::font (26.0f, true), valid ? Theme::text : Theme::dim);

    drawFittedLine (g, "TAP ANYWHERE OR PRESS ANY FOOTSWITCH TO CLOSE", r.removeFromBottom (30.0f), Justification::centred,
                    Theme::font (17.0f, true).withExtraKerningFactor (0.08f), Theme::faint);
}

//==============================================================================
class PresetsPanel::Slot final : public Component
{
public:
    Slot (PresetsPanel& p, int i) : owner (p), index (i) {}

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        const auto name = owner.getName ? owner.getName (index) : String();
        const bool current = owner.getCurrent && owner.getCurrent() == index;
        const bool empty = name.isEmpty();

        g.setColour (current ? Theme::accent.withAlpha (0.12f) : (empty ? Theme::sunken : Theme::control));
        g.fillRoundedRectangle (r, 13.0f);
        g.setColour (current ? Theme::accent : Theme::outline);
        g.drawRoundedRectangle (r.reduced (current ? 1.5f : 0.0f), 13.0f, current ? 3.0f : 1.0f);

        auto inner = r.reduced (12.0f, 6.0f);
        drawFittedLine (g, PresetLibrary::slotLetter (index), inner.removeFromLeft (22.0f), Justification::centredLeft,
                        Theme::font (16.0f, true), Theme::dim);
        drawFittedLine (g, empty ? String ("empty") : name, inner, Justification::centredLeft, Theme::font (18.0f, ! empty),
                        empty ? Theme::faint : Theme::text);
    }

    void mouseUp (const MouseEvent& e) override
    {
        if (! e.mouseWasClicked())
            return;

        switch (owner.action.getSelected())
        {
            case 0: if (owner.onLoad) owner.onLoad (index); break;
            case 1: if (owner.onSaveHere) owner.onSaveHere (index); break;
            case 2: if (owner.onDelete) owner.onDelete (index); break;
            default: break;
        }
        owner.refresh();
    }

    PresetsPanel& owner;
    const int index;
};

PresetsPanel::PresetsPanel()
{
    action.setFontSize (15.0f);
    addAndMakeVisible (action);

    pluginPresetsButton.setFontSize (15.0f);
    pluginPresetsButton.onClick = [this] { if (onPluginPresets) onPluginPresets(); };
    addAndMakeVisible (pluginPresetsButton);

    for (int i = 0; i < PresetLibrary::numPresets; ++i)
        holder.addAndMakeVisible (slots.add (new Slot (*this, i)));

    view.setViewedComponent (&holder, false);
    view.setScrollBarsShown (true, false);
    view.setScrollOnDragMode (Viewport::ScrollOnDragMode::all);
    addAndMakeVisible (view);
}

PresetsPanel::~PresetsPanel() = default;

void PresetsPanel::refresh()
{
    for (auto* s : slots)
        s->repaint();

    // keep the current bank in view
    if (getCurrent)
        view.setViewPosition (0, jmax (0, PresetLibrary::bankOf (getCurrent()) * 58 - 58));
}

void PresetsPanel::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (48);
    action.setBounds (top.removeFromLeft (520));
    pluginPresetsButton.setBounds (top.removeFromRight (250));
    r.removeFromTop (10);
    view.setBounds (r);

    const int labelW = 110;
    const int w = (r.getWidth() - 14 - labelW - 3 * 8) / 4;
    for (int i = 0; i < slots.size(); ++i)
        slots[i]->setBounds (labelW + (i % 4) * (w + 8), (i / 4) * 58, w, 50);
    holder.setSize (r.getWidth() - 14, PresetLibrary::numBanks * 58);
}

void PresetsPanel::paint (Graphics&) {}

void PresetsPanel::Holder::paint (Graphics& g)
{
    for (int b = 0; b < PresetLibrary::numBanks; ++b)
        drawFittedLine (g, "BANK " + String (b + 1).paddedLeft ('0', 2), Rectangle<float> (0.0f, (float) b * 58.0f, 100.0f, 50.0f),
                        Justification::centredLeft, Theme::font (17.0f, true).withExtraKerningFactor (0.06f), Theme::dim);
}
