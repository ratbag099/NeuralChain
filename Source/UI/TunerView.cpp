#include "UI/TunerView.h"
#include "UI/TouchMenu.h"
#include "Presets/PresetLibrary.h"
#include "Settings/AppSettings.h"

namespace
{
    const Colour inTuneColour { 0xff45c27a };
    const char* noteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

    /** Sharp / flat signs drawn as shapes (no font has to have the glyphs). */
    void drawSharp (Graphics& g, Rectangle<float> r, Colour c)
    {
        g.setColour (c);
        const float w = r.getWidth(), h = r.getHeight();
        for (float fx : { 0.36f, 0.66f })
            g.drawLine (r.getX() + fx * w + 0.04f * w, r.getY() + 0.04f * h, r.getX() + fx * w - 0.04f * w, r.getBottom() - 0.04f * h, jmax (1.5f, w * 0.085f));
        for (float fy : { 0.36f, 0.62f })
            g.drawLine (r.getX() + 0.08f * w, r.getY() + (fy + 0.05f) * h, r.getRight() - 0.08f * w, r.getY() + (fy - 0.05f) * h, jmax (2.0f, w * 0.14f));
    }

    void drawFlat (Graphics& g, Rectangle<float> r, Colour c)
    {
        const float w = r.getWidth(), h = r.getHeight(), x = r.getX() + 0.3f * w;
        Path p;
        p.startNewSubPath (x, r.getY());
        p.lineTo (x, r.getBottom());
        p.cubicTo (x + 0.9f * w, r.getBottom() - 0.25f * h, x + 0.75f * w, r.getY() + 0.42f * h, x, r.getY() + 0.6f * h);
        g.setColour (c);
        g.strokePath (p, PathStrokeType (jmax (2.0f, w * 0.12f), PathStrokeType::curved, PathStrokeType::rounded));
    }

    /** "F#" as F + a raised sharp sign. Returns the width used. 'left' = x where it starts. */
    float drawNote (Graphics& g, const String& name, float left, float baseline, Font f, Colour c, bool measureOnly = false)
    {
        const auto letter = name.substring (0, 1);
        const float lw = GlyphArrangement::getStringWidth (f, letter);
        const bool sharp = name.containsChar ('#');
        const float fs = f.getHeight();
        const float sw = sharp ? fs * 0.38f : 0.0f;
        if (! measureOnly)
        {
            g.setColour (c);
            g.setFont (f);
            g.drawSingleLineText (letter, roundToInt (left), roundToInt (baseline));
            if (sharp)
                drawSharp (g, { left + lw + fs * 0.02f, baseline - fs * 0.74f, sw, sw * 1.15f }, c);
        }
        return lw + (sharp ? sw + fs * 0.04f : 0.0f);
    }
}

std::vector<int> TunerView::stringNotes (int numStrings, int tun)
{
    std::vector<int> n { 40, 45, 50, 55, 59, 64 };          // E2 A2 D3 G3 B3 E4
    if (numStrings >= 7) n.insert (n.begin(), 35);           // B1
    if (numStrings >= 8) n.insert (n.begin(), 30);           // F#1
    const int down = tun == 2 || tun == 4 ? 1 : (tun == 3 ? 2 : 0);
    for (auto& x : n) x -= down;
    if (tun == 1 || tun == 4) n.front() -= 2;
    return n;
}

String TunerView::tuningName (int numStrings, int tun)
{
    const int low = stringNotes (numStrings, tun).front();
    switch (tun)
    {
        case 1: case 4: return "DROP " + String (noteNames[low % 12]);
        case 2:         return "HALF STEP DOWN";
        case 3:         return "WHOLE STEP DOWN";
        default:        return "STANDARD";
    }
}

TunerView::TunerView()
{
    setInterceptsMouseClicks (true, true);

    auto& st = AppSettings::get();
    Tuner::get().setReferenceHz ((float) (double) st.getValue ("tunerRef", 440.0));
    strings = jlimit (6, 8, (int) st.getValue ("tunerStrings", 6));
    tuning = jlimit (0, numTunings - 1, (int) st.getValue ("tunerTuning", 0));

    for (auto* b : { &refDown, &refUp })
    {
        b->setFontSize (26.0f);
        b->setCornerRadius (22.0f);
        addAndMakeVisible (*b);
    }
    refDown.onClick = [this] { setReference (Tuner::get().getReferenceHz() - 1.0f); };
    refUp.onClick = [this] { setReference (Tuner::get().getReferenceHz() + 1.0f); };

    tuningButton.setFontSize (18.0f);
    tuningButton.setCornerRadius (28.0f);
    tuningButton.onClick = [this] { showTuningMenu(); };
    addAndMakeVisible (tuningButton);

    stringCount.setFontSize (22.0f);
    stringCount.setSelected (strings - 6);
    stringCount.onChange = [this] (int i) { setStrings (6 + i); };
    addAndMakeVisible (stringCount);
    tuningButton.setButtonText (tuningName (strings, tuning) + String (CharPointer_UTF8 ("  \xe2\x96\xbe")));
}

void TunerView::setReference (float hz)
{
    Tuner::get().setReferenceHz (hz);
    AppSettings::get().setValue ("tunerRef", (double) Tuner::get().getReferenceHz());
    repaint();
}

void TunerView::setStrings (int n)
{
    strings = n;
    AppSettings::get().setValue ("tunerStrings", n);
    tuningButton.setButtonText (tuningName (strings, tuning) + String (CharPointer_UTF8 ("  \xe2\x96\xbe")));
    repaint();
}

void TunerView::showTuningMenu()
{
    PopupMenu m;
    for (int t = 0; t < numTunings; ++t)
    {
        String text = tuningName (strings, t) + "   ";
        for (auto n : stringNotes (strings, t))
            text << noteNames[n % 12] << " ";
        m.addItem (t + 1, text.trim(), true, t == tuning);
    }

    TouchMenu::show (m, &tuningButton,
                     [safe = SafePointer<TunerView> (this)] (int r)
                     {
                         if (safe == nullptr || r <= 0)
                             return;
                         safe->tuning = r - 1;
                         AppSettings::get().setValue ("tunerTuning", safe->tuning);
                         safe->setStrings (safe->strings);
                     });
}

AffineTransform TunerView::designTransform() const
{
    const float s = jmax (0.01f, jmin ((float) getWidth() / designWidth, (float) getHeight() / designHeight));
    return AffineTransform::scale (s).translated (((float) getWidth() - designWidth * s) * 0.5f,
                                                  ((float) getHeight() - designHeight * s) * 0.5f);
}

void TunerView::resized()
{
    // bounds in design coordinates; the transform puts them on the centred surface
    refDown.setBounds (838, 30, 44, 44);
    refUp.setBounds (1108, 30, 44, 44);
    tuningButton.setBounds (40, 698, 220, 56);
    stringCount.setBounds (964, 698, 196, 56);

    const auto t = designTransform();
    for (auto* c : { static_cast<Component*> (&refDown), static_cast<Component*> (&refUp),
                     static_cast<Component*> (&tuningButton), static_cast<Component*> (&stringCount) })
        c->setTransform (t);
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
    g.addTransform (designTransform());   // everything below is in design coordinates (1200 x 800)

    const bool valid = reading.valid;
    const float cents = valid ? jlimit (-50.0f, 50.0f, shownCents) : 0.0f;
    const bool inTune = valid && std::abs (cents) < 3.0f;
    const Colour col = ! valid ? Theme::faint : (inTune ? inTuneColour : (std::abs (cents) < 15.0f ? Theme::warn : Theme::led));

    // --- top bar: TUNER, OUTPUT MUTED, reference pitch
    auto pill = [&g] (Rectangle<float> r, Colour fill, Colour line)
    {
        g.setColour (fill);
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setColour (line);
        g.drawRoundedRectangle (r.reduced (0.5f), r.getHeight() * 0.5f, 1.0f);
    };
    pill ({ 40.0f, 30.0f, 132.0f, 44.0f }, Theme::control, Theme::outline);
    g.setColour (Theme::accent);
    g.fillEllipse (58.0f, 46.0f, 12.0f, 12.0f);
    drawFittedLine (g, "TUNER", { 78.0f, 30.0f, 90.0f, 44.0f }, Justification::centredLeft, Theme::font (20.0f, true).withExtraKerningFactor (0.12f), Theme::accentInk);
    pill ({ 186.0f, 30.0f, 210.0f, 44.0f }, Theme::warn.withAlpha (0.12f), Theme::warn.withAlpha (0.35f));
    drawFittedLine (g, "OUTPUT MUTED", { 186.0f, 30.0f, 210.0f, 44.0f }, Justification::centred, Theme::font (17.0f, true).withExtraKerningFactor (0.1f), Theme::warn);
    pill ({ 830.0f, 26.0f, 330.0f, 52.0f }, Theme::control, Theme::outline);
    drawFittedLine (g, "A = " + String (Tuner::get().getReferenceHz(), 0) + " Hz", { 890.0f, 26.0f, 210.0f, 52.0f }, Justification::centred,
                    Theme::font (26.0f, true), Theme::text);

    // --- gauge: -50 .. +50 cents over +-62 degrees
    const float cx = 600.0f, cy = 520.0f, R = 350.0f, span = degreesToRadians (62.0f);
    auto angle = [span] (float c) { return c / 50.0f * span; };
    auto at = [&] (float r, float c) { const float a = angle (c); return Point<float> (cx + std::sin (a) * r, cy - std::cos (a) * r); };
    auto arc = [&] (float c1, float c2, float width, Colour colour, bool round)
    {
        if (c2 < c1) std::swap (c1, c2);
        Path p;
        p.addCentredArc (cx, cy, R, R, 0.0f, angle (c1), angle (c2), true);
        g.setColour (colour);
        g.strokePath (p, PathStrokeType (width, PathStrokeType::curved, round ? PathStrokeType::rounded : PathStrokeType::butt));
    };

    arc (-50.0f, 50.0f, 16.0f, Theme::card, true);
    arc (-3.0f, 3.0f, 16.0f, inTune ? inTuneColour : inTuneColour.withAlpha (0.25f), false);
    for (int k = -50; k <= 50; k += 5)
    {
        const bool major = k % 25 == 0, mid = k % 10 == 0;
        const auto a = at (R - (major ? 46.0f : (mid ? 34.0f : 24.0f)), (float) k), b = at (R - 20.0f, (float) k);
        g.setColour (k == 0 ? Theme::text : (major ? Theme::dim : Theme::ledOff));
        g.drawLine ({ a, b }, major ? 4.0f : 3.0f);
    }
    for (int k : { -50, -25, 0, 25, 50 })
    {
        const auto p = at (R - 76.0f, (float) k);
        drawFittedLine (g, k == 0 ? String ("0") : (k > 0 ? "+" : String (CharPointer_UTF8 ("\xe2\x88\x92"))) + String (std::abs (k)),
                        Rectangle<float> (70.0f, 26.0f).withCentre (p), Justification::centred, Theme::font (20.0f, true), Theme::faint);
    }

    if (valid)
    {
        if (! inTune)
            arc (0.0f, cents, 16.0f, col, false);

        g.setColour (col);
        g.drawLine ({ at (R - 64.0f, cents), at (R - 12.0f, cents) }, 7.0f);
        const float a = angle (cents);
        const auto tip = at (R + 14.0f, cents), base = at (R + 38.0f, cents);
        const Point<float> side (std::cos (a) * 14.0f, std::sin (a) * 14.0f);
        Path tri;
        tri.addTriangle (tip, base - side, base + side);
        g.fillPath (tri);
    }

    drawFlat (g, { 210.0f, 340.0f, 30.0f, 56.0f }, valid && ! inTune && cents < 0.0f ? col : Theme::ledOff);
    drawSharp (g, { 960.0f, 348.0f, 34.0f, 44.0f }, valid && ! inTune && cents > 0.0f ? col : Theme::ledOff);

    // --- the note, huge, with its octave
    {
        const auto big = Theme::display (260.0f);
        const auto name = valid ? reading.noteName : String ("-");
        const float w = drawNote (g, name, 0.0f, 0.0f, big, {}, true);
        const float left = 600.0f - w * 0.5f;
        drawNote (g, name, left, 488.0f, big, valid ? (inTune ? inTuneColour : Theme::text) : Theme::faint);
        if (valid)
        {
            g.setFont (Theme::display (64.0f));
            g.setColour (Theme::dim);
            g.drawSingleLineText (String (reading.octave), roundToInt (left + w + 14.0f), 488);
        }
    }

    // --- how far off
    String status = "play a string";
    if (valid)
        status = inTune ? String ("IN TUNE")
                        : (cents > 0.0f ? "+" : String (CharPointer_UTF8 ("\xe2\x88\x92"))) + String (roundToInt (std::abs (cents))) + " cents  "
                              + (cents < 0.0f ? "tune up" : "tune down");
    drawFittedLine (g, status, { 200.0f, 518.0f, 800.0f, 52.0f }, Justification::centred, Theme::font (44.0f, true), valid ? col : Theme::dim);
    if (valid)
        drawFittedLine (g, String (reading.hz, 1) + " Hz", { 400.0f, 570.0f, 400.0f, 28.0f }, Justification::centred,
                        Theme::font (22.0f, true).withExtraKerningFactor (0.06f), Theme::dim);

    // --- neighbouring notes
    {
        Rectangle<float> rib (300.0f, 612.0f, 600.0f, 62.0f);
        g.setColour (Theme::panel);
        g.fillRoundedRectangle (rib, 31.0f);
        g.setColour (Theme::divider);
        g.drawRoundedRectangle (rib.reduced (0.5f), 31.0f, 1.0f);
        if (valid)
        {
            const int ci = ((reading.midiNote % 12) + 12) % 12;
            for (int i = -3; i <= 3; ++i)
            {
                const float x = 600.0f + (float) i * 84.0f;
                if (i == 0)
                {
                    Rectangle<float> cur (x - 40.0f, 618.0f, 80.0f, 50.0f);
                    g.setColour (inTune ? inTuneColour.withAlpha (0.16f) : Theme::cardTop);
                    g.fillRoundedRectangle (cur, 25.0f);
                    g.setColour (inTune ? inTuneColour : Theme::ledOff);
                    g.drawRoundedRectangle (cur.reduced (1.0f), 25.0f, 2.0f);
                }
                const String n = noteNames[(ci + i + 12) % 12];
                const auto f = Theme::font (i == 0 ? 28.0f : 24.0f, true);
                const float nw = drawNote (g, n, 0.0f, 0.0f, f, {}, true);
                const Colour c = i == 0 ? (inTune ? inTuneColour : Theme::text) : (std::abs (i) == 3 ? Theme::outline2 : Theme::faint);
                drawNote (g, n, x - nw * 0.5f, 652.0f, f, c);
            }
        }
    }

    // --- the strings, nearest one lit
    {
        const auto notes = stringNotes (strings, tuning);
        const int n = (int) notes.size();
        int nearest = -1;
        if (valid)
        {
            const float noteF = (float) reading.midiNote + cents / 100.0f;
            float best = 2.5f;
            for (int i = 0; i < n; ++i)
                if (std::abs (noteF - (float) notes[(size_t) i]) < best)
                {
                    best = std::abs (noteF - (float) notes[(size_t) i]);
                    nearest = i;
                }
        }

        const float sp = n == 8 ? 88.0f : (n == 7 ? 98.0f : 108.0f), r = n == 8 ? 29.0f : 30.0f;
        for (int i = 0; i < n; ++i)
        {
            const float x = 600.0f + ((float) i - (float) (n - 1) * 0.5f) * sp;
            const bool on = i == nearest;
            const auto circle = Rectangle<float> (2.0f * r, 2.0f * r).withCentre ({ x, 726.0f });
            g.setColour (on ? (inTune ? inTuneColour.withAlpha (0.16f) : Theme::cardTop) : Theme::sunken);
            g.fillEllipse (circle);
            g.setColour (on ? (inTune ? inTuneColour : Theme::accent) : Theme::outline);
            g.drawEllipse (circle.reduced (on ? 1.5f : 0.75f), on ? 3.0f : 1.5f);

            const String name = noteNames[notes[(size_t) i] % 12];
            const auto f = Theme::font (name.length() > 1 ? 22.0f : 26.0f, true);
            const float nw = drawNote (g, name, 0.0f, 0.0f, f, {}, true);
            drawNote (g, name, x - nw * 0.5f, 735.0f, f, on ? (inTune ? inTuneColour : Theme::text) : Theme::dim);
            drawFittedLine (g, String (n - i), { x + r - 8.0f, 690.0f, 20.0f, 16.0f }, Justification::centredLeft, Theme::font (14.0f, true), Theme::faint);
        }
    }

    drawFittedLine (g, "STRINGS", { 964.0f, 672.0f, 196.0f, 18.0f }, Justification::centred, Theme::font (13.0f, true).withExtraKerningFactor (0.15f), Theme::faint);
    drawFittedLine (g, "TAP ANYWHERE OR PRESS ANY FOOTSWITCH TO CLOSE", { 0.0f, 772.0f, 1200.0f, 22.0f }, Justification::centred,
                    Theme::font (14.0f, true).withExtraKerningFactor (0.1f), Theme::ledOff);
}

//==============================================================================
class PresetsPanel::Slot final : public Component,
                                private Timer
{
public:
    Slot (PresetsPanel& p, int i) : owner (p), index (i) {}

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        const auto name = owner.getName ? owner.getName (index) : String();
        const bool current = owner.getCurrent && owner.getCurrent() == index;
        const bool empty = name.isEmpty();
        const auto tags = owner.getTags ? owner.getTags (index) : StringArray();

        g.setColour (current ? Theme::accent.withAlpha (0.12f) : (empty ? Theme::sunken : Theme::control));
        g.fillRoundedRectangle (r, 13.0f);
        g.setColour (current ? Theme::accent : Theme::outline);
        g.drawRoundedRectangle (r.reduced (current ? 1.5f : 0.0f), 13.0f, current ? 3.0f : 1.0f);

        // dragging a preset: the one picked up is dimmed, the slot it would go to is outlined
        if (owner.dragFrom == index)
            g.setOpacity (0.45f);
        if (owner.dragTo == index && owner.dragFrom != index)
        {
            g.setColour (empty ? Theme::accent : Theme::danger);
            g.drawRoundedRectangle (r.reduced (1.5f), 13.0f, 3.0f);
        }

        auto inner = r.reduced (12.0f, 5.0f);
        const bool flat = owner.filtering();
        drawFittedLine (g, flat ? PresetLibrary::shortLocation (index) : PresetLibrary::slotLetter (index), inner.removeFromLeft (flat ? 42.0f : 22.0f),
                        Justification::centredLeft, Theme::font (16.0f, true), Theme::dim);
        if (! tags.isEmpty() && ! empty)
        {
            drawFittedLine (g, name, inner.removeFromTop (inner.getHeight() * 0.58f), Justification::bottomLeft, Theme::font (18.0f, true), Theme::text);
            drawFittedLine (g, tags.joinIntoString (String (CharPointer_UTF8 (" \xc2\xb7 "))), inner, Justification::topLeft, Theme::font (13.0f), Theme::accentInk.withAlpha (0.8f));
        }
        else
        {
            drawFittedLine (g, empty ? String ("empty") : name, inner, Justification::centredLeft, Theme::font (18.0f, ! empty),
                            empty ? Theme::faint : Theme::text);
        }
    }

    // hold a preset (TAP TO LOAD) for half a second, then drag it onto another slot to move it there
    void mouseDown (const MouseEvent&) override
    {
        if (owner.action.getSelected() == 0 && owner.onMove && owner.getName && owner.getName (index).isNotEmpty())
            startTimer (450);
    }

    void timerCallback() override
    {
        stopTimer();
        if (! isMouseButtonDown())
            return;

        pickedUp = true;
        setViewportIgnoreDragFlag (true);   // the drag moves the preset, not the list
        owner.dragFrom = index;
        owner.dragTo = -1;
        owner.holder.repaint();
        for (auto* s : owner.slots)
            s->repaint();
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (! pickedUp)
        {
            if (e.getDistanceFromDragStart() > 10)
                stopTimer();   // a swipe: the list scrolls
            return;
        }

        // the slot under the finger (scrolling the list near its top / bottom edge)
        const auto inView = e.getEventRelativeTo (&owner.view).getPosition();
        owner.view.autoScroll (inView.x, inView.y, 40, 12);
        const auto inHolder = e.getEventRelativeTo (&owner.holder).getPosition();
        int target = -1;
        if (auto* s = dynamic_cast<Slot*> (owner.holder.getComponentAt (inHolder)); s != nullptr && s->isVisible())
            target = s->index;
        if (target != owner.dragTo)
        {
            owner.dragTo = target;
            for (auto* s : owner.slots)
                s->repaint();
        }
    }

    void mouseUp (const MouseEvent& e) override
    {
        stopTimer();

        if (pickedUp)
        {
            pickedUp = false;
            setViewportIgnoreDragFlag (false);
            const int from = owner.dragFrom, to = owner.dragTo;
            owner.dragFrom = owner.dragTo = -1;
            for (auto* s : owner.slots)
                s->repaint();
            if (to >= 0 && to != from && owner.onMove)
                owner.onMove (from, to);
            return;
        }

        if (! e.mouseWasClicked())
            return;

        switch (owner.action.getSelected())
        {
            case 0: if (owner.onLoad) owner.onLoad (index); break;
            case 1: if (owner.onSaveHere) owner.onSaveHere (index); break;
            case 2: if (owner.onEditTags) owner.onEditTags (index); break;
            case 3: if (owner.onDelete) owner.onDelete (index); break;
            default: break;
        }
        owner.refresh();
    }

    PresetsPanel& owner;
    const int index;
    bool pickedUp = false;
};

PresetsPanel::PresetsPanel()
{
    action.setFontSize (15.0f);
    addAndMakeVisible (action);

    pluginPresetsButton.setFontSize (15.0f);
    pluginPresetsButton.onClick = [this] { if (onPluginPresets) onPluginPresets(); };
    addAndMakeVisible (pluginPresetsButton);

    search.setFont (Theme::font (18.0f));
    search.setTextToShowWhenEmpty ("Search name or tag", Theme::faint);
    search.setIndents (14, 10);
    search.setColour (TextEditor::backgroundColourId, Theme::sunken);
    search.setColour (TextEditor::outlineColourId, Theme::outline);
    search.setColour (TextEditor::focusedOutlineColourId, Theme::accent);
    search.setColour (TextEditor::textColourId, Theme::text);
    search.onTextChange = [this] { layoutSlots(); };
    addAndMakeVisible (search);

    clearButton.setFontSize (14.0f);
    clearButton.onClick = [this] { search.clear(); tagFilter = {}; rebuildTagChips(); layoutSlots(); };
    addChildComponent (clearButton);

    for (int i = 0; i < PresetLibrary::numPresets; ++i)
        holder.addAndMakeVisible (slots.add (new Slot (*this, i)));

    view.setViewedComponent (&holder, false);
    view.setScrollBarsShown (true, false);
    view.setScrollOnDragMode (Viewport::ScrollOnDragMode::all);
    addAndMakeVisible (view);
}

PresetsPanel::~PresetsPanel() = default;

void PresetsPanel::rebuildTagChips()
{
    const auto all = getAllTags ? getAllTags() : StringArray();
    if (! all.contains (tagFilter))
        tagFilter = {};

    if (all != chipTags || tagChips.size() != all.size())
    {
        chipTags = all;
        tagChips.clear();
        for (auto& t : all)
        {
            auto* b = tagChips.add (new BarButton (t, true));
            b->setFontSize (14.0f);
            b->setCornerRadius (18.0f);
            b->setClickingTogglesState (false);
            b->onClick = [this, t] { tagFilter = tagFilter == t ? String() : t; rebuildTagChips(); layoutSlots(); };
            addAndMakeVisible (b);
        }
    }

    for (int i = 0; i < tagChips.size(); ++i)
        tagChips[i]->setToggleState (chipTags[i] == tagFilter, dontSendNotification);
    resized();
}

void PresetsPanel::refresh()
{
    rebuildTagChips();
    layoutSlots();
    for (auto* s : slots)
        s->repaint();

    // keep the current bank in view
    if (getCurrent && ! filtering())
        view.setViewPosition (0, jmax (0, PresetLibrary::bankOf (getCurrent()) * 58 - 58));
}

void PresetsPanel::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (48);
    action.setBounds (top.removeFromLeft (560));
    pluginPresetsButton.setBounds (top.removeFromRight (250));
    r.removeFromTop (10);

    filterRow = r.removeFromTop (46);
    {
        auto f = filterRow;
        search.setBounds (f.removeFromLeft (300));
        f.removeFromLeft (10);
        clearButton.setBounds (f.removeFromRight (90));
        f.removeFromRight (8);
        for (auto* b : tagChips)
        {
            const int w = (int) GlyphArrangement::getStringWidth (Theme::font (14.0f, true), b->getButtonText()) + 34;
            b->setVisible (w <= f.getWidth());
            if (b->isVisible())
                b->setBounds (f.removeFromLeft (w).reduced (0, 3));
            f.removeFromLeft (6);
        }
    }
    r.removeFromTop (10);
    view.setBounds (r);
    layoutSlots();
}

void PresetsPanel::layoutSlots()
{
    const bool flat = filtering();
    clearButton.setVisible (flat);
    holder.showBanks = ! flat;

    const int width = view.getWidth() - 14;
    const int labelW = flat ? 0 : 110;
    const int w = (width - labelW - 3 * 8) / 4;
    int n = 0;
    for (int i = 0; i < slots.size(); ++i)
    {
        auto* s = slots[i];
        const bool show = ! flat || (matches && matches (i, search.getText(), tagFilter));
        s->setVisible (show);
        if (! show)
            continue;
        const int k = flat ? n : i;
        s->setBounds (labelW + (k % 4) * (w + 8), (k / 4) * 58, w, 50);
        ++n;
        s->repaint();
    }
    numMatches = n;
    holder.setSize (width, flat ? jmax (58, ((n + 3) / 4) * 58) : PresetLibrary::numBanks * 58);
    holder.repaint();
    if (flat)
        view.setViewPosition (0, 0);
}

void PresetsPanel::paint (Graphics&) {}

void PresetsPanel::Holder::paint (Graphics& g)
{
    if (! showBanks)
    {
        if (! getChildren().isEmpty() && std::none_of (getChildren().begin(), getChildren().end(), [] (Component* c) { return c->isVisible(); }))
            drawFittedLine (g, "No preset matches", getLocalBounds().toFloat().withHeight (50.0f), Justification::centredLeft, Theme::font (18.0f, true), Theme::faint);
        return;
    }
    for (int b = 0; b < PresetLibrary::numBanks; ++b)
        drawFittedLine (g, "BANK " + String (b + 1).paddedLeft ('0', 2), Rectangle<float> (0.0f, (float) b * 58.0f, 100.0f, 50.0f),
                        Justification::centredLeft, Theme::font (17.0f, true).withExtraKerningFactor (0.06f), Theme::dim);
}
