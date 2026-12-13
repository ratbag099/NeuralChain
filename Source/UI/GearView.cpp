#include "UI/GearView.h"
#include "Modules/ModuleControls.h"

namespace
{
    const String dot = String (CharPointer_UTF8 (" \xc2\xb7 "));

    // touch sizes (design pixels)
    constexpr int knobW = 104;          // one knob column
    constexpr int knobH = 130;          // ring, value and name
    constexpr int ampLeftW = 190;       // amp: name and ON footswitch column
    constexpr int faderW = 76;          // one EQ fader column
    constexpr int addW = 100;
    constexpr int arrowW = 34;          // the arrow between two cards
    constexpr int overviewH = 44, overviewGap = 12;
    constexpr int maxGearH = 296, minGearH = 230;
}

//==============================================================================
GearFace::GearFace (ChainEngine& e, SlotProcessor* s, bool lane) : engine (e), slot (s), inLane (lane)
{
    lastOn = slot->isEngaged();
    startTimerHz (10);
    updateDimming();
}

GearFace::~GearFace() = default;

void GearFace::timerCallback()
{
    for (auto* k : knobs)
        k->refresh();

    const bool on = slot->isEngaged();
    if (on != lastOn)
    {
        lastOn = on;
        updateDimming();
        repaint();
        if (auto* gv = findParentComponentOfClass<GearView>())
            gv->repaint();   // the overview shows on / off
    }

    poll();

    if (isMouseButtonDown() && ! menuShown && Time::getMillisecondCounter() - downTime > 600)
    {
        menuShown = true;
        if (onMenu) onMenu (slot);
    }
}

void GearFace::mouseDown (const MouseEvent& e)
{
    downTime = Time::getMillisecondCounter();
    menuShown = false;

    if (e.mods.isPopupMenu())
    {
        menuShown = true;
        if (onMenu) onMenu (slot);
    }
}

void GearFace::mouseUp (const MouseEvent& e)
{
    if (menuShown || ! e.mouseWasClicked())
        return;

    if (switchArea().expanded (6.0f).contains (e.position))
        engine.setEngaged (slot, ! slot->isEngaged());
    else if (onOpen)
        onOpen (slot);
}

void GearFace::paintCard (Graphics& g, Colour strip)
{
    auto r = getLocalBounds().toFloat().reduced (0.75f);
    g.setColour (Theme::card);
    g.fillRoundedRectangle (r, 18.0f);
    g.setColour (Theme::outline2);
    g.drawRoundedRectangle (r, 18.0f, 1.5f);

    // flat colour strip along the top edge
    Path p;
    p.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), 14.0f, 18.0f, 18.0f, true, true, false, false);
    g.saveState();
    g.reduceClipRegion (r.withHeight (6.0f).toNearestInt());
    g.setColour (strip);
    g.fillPath (p);
    g.restoreState();
}

void GearFace::paintSplitBadge (Graphics&) {}

String GearFace::sourceText() const
{
    return inLane ? "SPLIT" + dot + slot->getSpec().sourceName() : slot->getSpec().sourceName();
}

Colour GearFace::sourceColour() const
{
    return inLane ? Theme::text2 : Theme::dim2;
}

void GearFace::paintTitle (Graphics& g, const String& title, float width)
{
    drawWrappedLines (g, slot->isPlaceholder() ? "NOT LOADED: " + slot->getSpec().title() : title,
                      { 16.0f, 14.0f, width, 26.0f }, Justification::centredLeft, Theme::font (20.0f, true),
                      slot->isPlaceholder() ? Theme::danger : Theme::text, 1, 26.0f);
    drawWrappedLines (g, sourceText(), { 16.0f, 40.0f, width, 20.0f }, Justification::centredLeft,
                      Theme::font (15.0f, true), sourceColour(), 1, 20.0f);
}

void GearFace::paintOnButton (Graphics& g, Rectangle<float> r)
{
    const bool on = slot->isEngaged();
    g.setColour (Theme::control);
    g.fillRoundedRectangle (r, 14.0f);
    g.setColour (on ? Theme::led : Theme::outline);
    g.drawRoundedRectangle (r.reduced (0.75f), 14.0f, 1.5f);
    drawFittedLine (g, on ? "ON" : "OFF", r, Justification::centred, Theme::font (19.0f, true), on ? Theme::led : Theme::dim);
}

void GearFace::paintFootswitch (Graphics& g, Rectangle<float> r, bool withText)
{
    const bool on = slot->isEngaged();
    g.setColour (on ? Theme::led : Theme::outline2);
    g.drawEllipse (r.reduced (4.0f), 8.0f);
    if (withText)
    {
        drawFittedLine (g, on ? "ON" : "OFF", r, Justification::centred, Theme::font (18.0f, true), on ? Theme::led : Theme::dim);
    }
    else
    {
        g.setColour (on ? Theme::led : Theme::ledOff);
        g.fillEllipse (r.withSizeKeepingCentre (22.0f, 22.0f));
    }
}

//==============================================================================
namespace
{
    KnobComponent::Config gearKnob (Colour c)
    {
        KnobComponent::Config cfg;
        cfg.ringColour = c;
        cfg.labelBelow = true;
        cfg.valueBelow = true;
        cfg.labelSize = 17.0f;
        cfg.valueSize = 19.0f;
        cfg.labelColour = Theme::dim2;
        return cfg;
    }

    /** Lays knobs out in a row of knobW columns from x, centred on the row's height. */
    void layoutKnobs (OwnedArray<KnobComponent>& knobs, int x, int y, int h)
    {
        for (auto* k : knobs)
        {
            k->setBounds (x, y, knobW, h);
            x += knobW;
        }
    }

    class PedalGear final : public GearFace
    {
    public:
        static constexpr int maxKnobs = 4;

        PedalGear (ChainEngine& e, SlotProcessor* s, bool lane) : GearFace (e, s, lane)
        {
            colour = Blocks::colour (slot->getSpec());
            for (auto& c : ModuleControls::forFace (slot->getControls(), slot->getSpec().role, maxKnobs, 0))
                addAndMakeVisible (knobs.add (makeControlKnob (engine, slot, c, gearKnob (colour)).release()));
        }

        static int widthFor (int numKnobs)         { return jmax (3, numKnobs) * knobW + 24; }

        void resized() override
        {
            const int h = jmin (knobH, getHeight() - 70 - 92);
            layoutKnobs (knobs, (getWidth() - knobs.size() * knobW) / 2, 70, h);
        }

        void paint (Graphics& g) override
        {
            paintCard (g, colour);
            paintTitle (g, slot->getSpec().title(), (float) getWidth() - 32.0f);
            paintFootswitch (g, switchArea(), false);

            if (knobs.isEmpty())
                drawWrappedLines (g, "tap to edit", getLocalBounds().toFloat().withTrimmedTop (70.0f).withTrimmedBottom (92.0f),
                                  Justification::centred, Theme::font (16.0f, true), Theme::dim, 1);
        }

    private:
        Rectangle<float> switchArea() const override
        {
            return Rectangle<float> (76.0f, 76.0f).withCentre ({ (float) getWidth() * 0.5f, (float) getHeight() - 50.0f });
        }

        Colour colour;
    };

    class AmpGear final : public GearFace
    {
    public:
        AmpGear (ChainEngine& e, SlotProcessor* s, bool lane) : GearFace (e, s, lane)
        {
            dimExempt = true;
            setAlpha (1.0f);
            variants = slot->getVariants();
            auto all = slot->getControls();

            // the plugin's doubler (kept on the amp block): after the amp's knobs
            std::vector<ModuleControls::Control> doubler;
            for (auto it = all.begin(); it != all.end();)
            {
                if (it->childTag == ModuleControls::globalTag && it->attr.startsWith ("doubler"))
                {
                    doubler.push_back (*it);
                    it = all.erase (it);
                }
                else
                {
                    ++it;
                }
            }

            for (auto& c : ModuleControls::forFace (all, ModuleRole::amp, 7, 0))
                addAndMakeVisible (knobs.add (makeControlKnob (engine, slot, c, gearKnob (Theme::warn)).release()));
            for (auto& c : doubler)
                addAndMakeVisible (knobs.add (makeControlKnob (engine, slot, c, gearKnob (Theme::warn)).release()));
            selectedVariant = slot->getSelectedVariant();
        }

        static int widthFor (int numKnobs)         { return ampLeftW + jmax (4, numKnobs) * knobW + 24; }

        void resized() override
        {
            const int top = 18 + 60 + 22;
            layoutKnobs (knobs, ampLeftW + 14, top, jmin (knobH + 20, getHeight() - top - 12));
        }

        void paint (Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (0.75f);
            g.setColour (Theme::card);
            g.fillRoundedRectangle (r, 18.0f);
            g.setColour (Theme::outline2);
            g.drawRoundedRectangle (r, 18.0f, 1.5f);
            {
                Path p;
                p.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), 14.0f, 18.0f, 18.0f, true, true, false, false);
                Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (r.withHeight (6.0f).toNearestInt());
                g.setColour (Blocks::colour (slot->getSpec()));
                g.fillPath (p);
            }

            String title = slot->getSpec().isNative() ? slot->getSpec().title() : String ("Amp");
            if (isPositiveAndBelow (selectedVariant, variants.size()))
                title = ModuleTypes::humanise (variants[selectedVariant]);
            paintTitle (g, title, (float) ampLeftW - 28.0f);

            if (isPositiveAndBelow (selectedVariant, variants.size()))
                drawWrappedLines (g, channelTitle (variants[selectedVariant]) + " CHANNEL", { 16.0f, 64.0f, (float) ampLeftW - 28.0f, 20.0f },
                                  Justification::centredLeft, Theme::font (15.0f, true), Theme::warn, 1, 20.0f);

            paintFootswitch (g, switchArea(), true);

            g.setColour (Theme::divider);
            g.fillRect (Rectangle<float> ((float) ampLeftW - 4.0f, 14.0f, 1.0f, (float) getHeight() - 28.0f));

            // channel buttons
            for (int i = 0; i < variants.size(); ++i)
            {
                auto a = channelArea (i);
                const bool sel = i == selectedVariant;
                g.setColour (sel ? Theme::warn : Theme::control);
                g.fillRoundedRectangle (a, 14.0f);
                if (! sel)
                {
                    g.setColour (Theme::outline);
                    g.drawRoundedRectangle (a.reduced (0.75f), 14.0f, 1.5f);
                }
                drawWrappedLines (g, channelTitle (variants[i]), a.reduced (6.0f, 0.0f), Justification::centred,
                                  Theme::font (19.0f, true), sel ? Colour (0xff412402) : Theme::text, 1);
            }

            if (variants.isEmpty())
                drawFittedLine (g, slot->getSpec().isNative() ? "NAM CAPTURE" : "AMP", channelRow(), Justification::centredLeft,
                                Theme::font (17.0f, true), Theme::dim);
        }

        void mouseUp (const MouseEvent& e) override
        {
            if (e.mouseWasClicked())
                for (int i = 0; i < variants.size(); ++i)
                    if (channelArea (i).contains (e.position))
                    {
                        engine.selectVariant (slot, i);
                        return;   // the view rebuilds (knobs of the new channel)
                    }

            GearFace::mouseUp (e);
        }

    private:
        static String channelTitle (const String& tag)
        {
            return ModuleTypes::humanise (tag).replace (" Amp", "").toUpperCase();
        }

        Rectangle<float> channelRow() const
        {
            return { (float) ampLeftW + 14.0f, 18.0f, (float) getWidth() - (float) ampLeftW - 30.0f, 60.0f };
        }

        Rectangle<float> channelArea (int i) const
        {
            auto ch = channelRow();
            const float w = ch.getWidth() / (float) jmax (1, variants.size());
            return Rectangle<float> (ch.getX() + w * (float) i, ch.getY(), w, ch.getHeight()).withTrimmedRight (8.0f);
        }

        Rectangle<float> switchArea() const override
        {
            return Rectangle<float> (80.0f, 80.0f).withCentre ({ (float) ampLeftW * 0.5f - 6.0f, (float) getHeight() - 62.0f });
        }

        StringArray variants;
        int selectedVariant = 0;
    };

    class CabGear final : public GearFace
    {
    public:
        static constexpr int baseW = 340;

        CabGear (ChainEngine& e, SlotProcessor* s, bool lane) : GearFace (e, s, lane)
        {
            colour = Blocks::colour (slot->getSpec());
            for (auto& c : ModuleControls::forFace (slot->getControls(), ModuleRole::cab, 2, 0))
                addAndMakeVisible (knobs.add (makeControlKnob (engine, slot, c, gearKnob (colour)).release()));
        }

        static int widthFor (int numKnobs)         { return baseW + numKnobs * (knobW + 6) + (numKnobs > 0 ? 16 : 0); }

        void resized() override
        {
            const int top = 84;
            layoutKnobs (knobs, baseW - 4, top, jmin (knobH, getHeight() - top - 20));

            const float y = (float) getHeight() - 76.0f;
            prevArea = { 24.0f, y, 72.0f, 60.0f };
            nextArea = { 238.0f, y, 72.0f, 60.0f };
        }

        void paint (Graphics& g) override
        {
            paintCard (g, colour);
            paintTitle (g, slot->getSpec().isNative() ? slot->getSpec().title() : String ("Cab"), (float) getWidth() - 136.0f);
            paintOnButton (g, switchArea());

            // two speakers
            const float d = jmin (120.0f, (float) getHeight() - 82.0f - 92.0f);
            for (int i = 0; i < 2; ++i)
            {
                auto s = Rectangle<float> (40.0f + (float) i * 140.0f + (120.0f - d) * 0.5f, 74.0f, d, d);
                g.setColour (Theme::sunken);
                g.fillEllipse (s);
                g.setColour (Theme::outline2);
                g.drawEllipse (s.reduced (1.5f), 3.0f);
                g.setColour (Theme::outline);
                g.drawEllipse (s.reduced (d * 0.19f), 3.0f);
                g.setColour (colour);
                g.fillEllipse (s.withSizeKeepingCentre (d * 0.29f, d * 0.29f));
            }

            const int cabs = slot->getCabCount();
            if (cabs > 1)
            {
                for (auto* a : { &prevArea, &nextArea })
                {
                    const auto r = *a;
                    g.setColour (Theme::control);
                    g.fillRoundedRectangle (r, 14.0f);
                    g.setColour (Theme::outline);
                    g.drawRoundedRectangle (r.reduced (0.75f), 14.0f, 1.5f);
                    Icons::draw (g, Icons::get (a == &prevArea ? Icons::left : Icons::right), r.withSizeKeepingCentre (24.0f, 24.0f),
                                 Theme::text, 2.8f);
                }
                drawFittedLine (g, "CAB " + String (slot->getSelectedCab() + 1) + " / " + String (cabs),
                                { prevArea.getRight(), prevArea.getY(), nextArea.getX() - prevArea.getRight(), prevArea.getHeight() },
                                Justification::centred, Theme::font (21.0f, true), Theme::text);
            }
        }

        void mouseUp (const MouseEvent& e) override
        {
            const int cabs = slot->getCabCount();
            if (e.mouseWasClicked() && cabs > 1)
            {
                const int step = prevArea.expanded (4.0f).contains (e.position) ? -1
                               : nextArea.expanded (4.0f).contains (e.position) ? 1 : 0;
                if (step != 0)
                {
                    engine.selectCab (slot, (slot->getSelectedCab() + step + cabs) % cabs);
                    repaint();
                    return;
                }
            }
            GearFace::mouseUp (e);
        }

    private:
        void poll() override
        {
            if (slot->getSelectedCab() != shownCab)
            {
                shownCab = slot->getSelectedCab();
                repaint();
            }
        }

        Rectangle<float> switchArea() const override
        {
            return { (float) getWidth() - 104.0f, 14.0f, 88.0f, 52.0f };
        }

        Colour colour;
        Rectangle<float> prevArea, nextArea;
        int shownCab = -1;
    };

    class EqGear final : public GearFace
    {
    public:
        EqGear (ChainEngine& e, SlotProcessor* s, bool lane) : GearFace (e, s, lane)
        {
            const auto colour = Blocks::colour (slot->getSpec());
            for (auto& c : ModuleControls::eqBands (slot->getControls()))
            {
                if (bands.size() >= 7)
                    break;

                auto* sl = sliders.add (new Slider (Slider::LinearVertical, Slider::NoTextBox));
                sl->getProperties().set ("eqFader", true);
                sl->getProperties().set ("bigFader", true);
                sl->getProperties().set ("faderColour", (int64) colour.getARGB());
                sl->setRange (0.0, 1.0);
                sl->setDoubleClickReturnValue (true, 0.5);
                sl->setSliderSnapsToMousePosition (false);   // a tap on the track does not jump the band
                sl->setValue (slot->getControlValue (c).normalised, dontSendNotification);
                sl->setViewportIgnoreDragFlag (true);
                const auto control = c;
                sl->onValueChange = [this, sl, control] { engine.setControl (slot, control, (float) sl->getValue(), ! sl->isMouseButtonDown()); };
                sl->onDragEnd = [this, sl, control] { engine.setControl (slot, control, (float) sl->getValue(), true); };
                addAndMakeVisible (sl);
                bands.push_back (c);
            }
        }

        static int widthFor (int numBands)         { return jmax (300, 24 + numBands * faderW + 24); }

        void resized() override
        {
            int x = 24;
            for (auto* s : sliders)
            {
                s->setBounds (x, 70, faderW - 8, getHeight() - 70 - 40);
                x += faderW;
            }
        }

        void paint (Graphics& g) override
        {
            paintCard (g, Blocks::colour (slot->getSpec()));
            paintTitle (g, slot->getSpec().isNative() ? slot->getSpec().title() : String ("Graphic EQ"), (float) getWidth() - 136.0f);
            paintOnButton (g, switchArea());

            for (size_t i = 0; i < bands.size(); ++i)
            {
                auto b = sliders[(int) i]->getBounds().toFloat();
                auto label = bands[i].label.fromLastOccurrenceOf (" ", false, false);
                if (label.isEmpty()) label = bands[i].label;
                drawFittedLine (g, label.toUpperCase(), Rectangle<float> (b.getX() - 4.0f, b.getBottom() + 6.0f, b.getWidth() + 8.0f, 22.0f),
                                Justification::centred, Theme::font (16.0f, true), Theme::dim2);
            }

            if (bands.empty())
                drawFittedLine (g, "tap to edit", getLocalBounds().toFloat().withTrimmedTop (70.0f), Justification::centred,
                                Theme::font (16.0f, true), Theme::dim);
        }

    private:
        void poll() override
        {
            for (size_t i = 0; i < bands.size(); ++i)
                if (! sliders[(int) i]->isMouseButtonDown())
                    sliders[(int) i]->setValue (slot->getControlValue (bands[i]).normalised, dontSendNotification);
        }

        Rectangle<float> switchArea() const override
        {
            return { (float) getWidth() - 104.0f, 14.0f, 88.0f, 52.0f };
        }

        std::vector<ModuleControls::Control> bands;
        OwnedArray<Slider> sliders;
    };
}

//==============================================================================
class GearView::AddTile final : public Component
{
public:
    std::function<void()> onClick;

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (Theme::sunken);
        g.fillRoundedRectangle (r, 18.0f);
        Path outline;
        outline.addRoundedRectangle (r, 18.0f);
        Path dashed;
        const float lengths[] = { 8.0f, 7.0f };
        PathStrokeType (2.0f).createDashedStroke (dashed, outline, lengths, 2);
        g.setColour (Theme::outline2);
        g.fillPath (dashed);
        Icons::draw (g, Icons::get (Icons::plus), r.withSizeKeepingCentre (36.0f, 36.0f), Theme::faint, 2.6f);
    }

    void mouseUp (const MouseEvent& e) override
    {
        if (e.mouseWasClicked() && onClick)
            onClick();
    }
};

/** All the gear in its colours, the part on screen framed: tap or drag to jump there. */
class GearView::Overview final : public Component
{
public:
    explicit Overview (GearView& v) : view (v) {}

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (Theme::panel);
        g.fillRoundedRectangle (r, 12.0f);
        g.setColour (Theme::outline);
        g.drawRoundedRectangle (r.reduced (0.75f), 12.0f, 1.5f);

        const float total = (float) jmax (1, view.row.getWidth());
        const float f = r.getWidth() / total;

        for (auto* item : view.row.items)
        {
            auto* face = dynamic_cast<GearFace*> (item);
            if (face == nullptr)
                continue;

            auto* s = face->getSlot();
            auto b = Rectangle<float> ((float) item->getX() * f, 7.0f, jmax (6.0f, (float) item->getWidth() * f - 2.0f), r.getHeight() - 14.0f);
            const bool on = s->isEngaged() || s->getSpec().role == ModuleRole::amp;
            g.setColour (Blocks::colour (s->getSpec()).withAlpha (on ? 0.85f : 0.3f));
            g.fillRoundedRectangle (b, 6.0f);
            if (b.getWidth() > 30.0f)
                drawWrappedLines (g, s->getSpec().title(), b.reduced (5.0f, 0.0f), Justification::centredLeft,
                                  Theme::font (12.0f, true), Colours::black, 1);
        }

        const auto vis = view.board.getViewArea();
        auto win = Rectangle<float> ((float) vis.getX() * f, 0.0f, (float) vis.getWidth() * f, r.getHeight());
        win = win.getIntersection (r);
        g.setColour (Theme::accent.withAlpha (0.10f));
        g.fillRoundedRectangle (win, 10.0f);
        g.setColour (Theme::accent);
        g.drawRoundedRectangle (win.reduced (1.5f), 10.0f, 3.0f);
    }

    void mouseDown (const MouseEvent& e) override     { jump (e.position.x); }
    void mouseDrag (const MouseEvent& e) override     { jump (e.position.x); }

private:
    void jump (float x)
    {
        const float total = (float) view.row.getWidth();
        const int target = roundToInt (x / (float) jmax (1, getWidth()) * total) - view.board.getWidth() / 2;
        view.board.setViewPosition (jlimit (0, jmax (0, view.row.getWidth() - view.board.getWidth()), target), 0);
    }

    GearView& view;
};

//==============================================================================
void GearView::Row::paint (Graphics& g)
{
    for (size_t i = 1; i < items.size(); ++i)
    {
        auto b = items[i]->getBounds().toFloat();
        auto a = Rectangle<float> (b.getX() - (float) arrowW, b.getCentreY() - 12.0f, (float) arrowW, 24.0f);
        Icons::draw (g, Icons::get (Icons::right), a.withSizeKeepingCentre (16.0f, 24.0f), Theme::accent, 2.6f);
    }
}

GearView::GearView (ChainEngine& e) : engine (e)
{
    board.setScrollBarsShown (false, false, false, true);
    board.setScrollOnDragMode (Viewport::ScrollOnDragMode::all);   // swipe the board (knobs and faders ignore it)
    board.setViewedComponent (&row, false);
    board.onMoved = [this] { if (overview) overview->repaint(); };
    addAndMakeVisible (board);

    overview = std::make_unique<Overview> (*this);
    addAndMakeVisible (*overview);

    engine.addChangeListener (this);
    rebuild();
}

GearView::~GearView()
{
    cancelPendingUpdate();
    engine.removeChangeListener (this);
}

void GearView::setPath (int p)
{
    if (p == path)
        return;
    path = p;
    rebuild();
    board.setViewPosition (0, 0);
}

void GearView::slotAboutToBeRemoved (SlotProcessor* s)
{
    // Only the face of that block goes (now - its timer polls the block); the view is rebuilt right after.
    // Spare instances and spillover tails are removed too, and they were never on screen: the gear stays.
    for (int i = faces.size(); --i >= 0;)
    {
        if (faces[i]->getSlot() != s)
            continue;

        auto& items = row.items;
        items.erase (std::remove (items.begin(), items.end(), static_cast<Component*> (faces[i])), items.end());
        faces.remove (i);
        lastSignature = {};
        triggerAsyncUpdate();
    }
}

String GearView::signature() const
{
    String s;
    s << path << ";";
    for (int r = 0; r < ChainEngine::numRows; ++r)
        for (int c = 0; c < ChainEngine::numCols; ++c)
            if (auto* p = engine.getAt ({ path, r, c }))
                s << r << c << ":" << String::toHexString ((pointer_sized_int) p) << ":" << p->getSelectedVariant() << ";";
    return s;
}

void GearView::changeListenerCallback (ChangeBroadcaster*)
{
    if (signature() != lastSignature)
    {
        rebuild();
    }
    else
    {
        for (auto* f : faces)
            f->repaint();
        overview->repaint();
    }
}

void GearView::rebuild()
{
    lastSignature = signature();
    const auto keepX = board.getViewPositionX();

    row.items.clear();
    faces.clear();
    addTiles.clear();

    // blocks in column order; lane blocks after the main-row block of the same column
    struct Entry { SlotProcessor* slot; CellPos pos; };
    std::vector<Entry> entries;
    for (int c = 0; c < ChainEngine::numCols; ++c)
        for (int r = 0; r < ChainEngine::numRows; ++r)
            if (auto* s = engine.getAt ({ path, r, c }))
                entries.push_back ({ s, { path, r, c } });

    auto firstFreeColumn = [this] (int from, int to)
    {
        for (int c = from; c <= to; ++c)
            if (engine.getAt ({ path, 0, c }) == nullptr)
                return c;
        return -1;
    };

    auto addItem = [this] (Component* c)
    {
        row.items.push_back (c);
        row.addAndMakeVisible (c);
    };

    auto makeAdd = [this] (int col) -> Component*
    {
        auto* t = new AddTile();
        t->onClick = [this, col] { if (onAddBlock) onAddBlock ({ path, 0, col }); };
        t->setSize (addW, maxGearH);
        addTiles.add (t);
        return t;
    };

    int ampCol = -1;
    for (auto& en : entries)
        if (en.pos.row == 0 && en.slot->getSpec().role == ModuleRole::amp)
            ampCol = en.pos.col;

    bool addedPreTile = false;

    for (auto& en : entries)
    {
        const auto role = en.slot->getSpec().role;
        const bool lane = en.pos.row == 1;

        // the "add pre FX" tile goes right before the amp
        if (role == ModuleRole::amp && ! lane && ! addedPreTile)
        {
            if (const int col = firstFreeColumn (0, en.pos.col - 1); col >= 0)
                addItem (makeAdd (col));
            addedPreTile = true;
        }

        GearFace* face = nullptr;
        int w = 0;
        if (role == ModuleRole::amp)       { face = new AmpGear (engine, en.slot, lane); }
        else if (role == ModuleRole::cab)  { face = new CabGear (engine, en.slot, lane); }
        else if (role == ModuleRole::eq)   { face = new EqGear (engine, en.slot, lane); }
        else                               { face = new PedalGear (engine, en.slot, lane); }

        faces.add (face);
        const int knobCount = face->getNumChildComponents();
        if (role == ModuleRole::amp)       w = AmpGear::widthFor (knobCount);
        else if (role == ModuleRole::cab)  w = CabGear::widthFor (knobCount);
        else if (role == ModuleRole::eq)   w = EqGear::widthFor (knobCount);
        else                               w = PedalGear::widthFor (knobCount);

        face->setSize (w, maxGearH);
        face->onOpen = [this] (SlotProcessor* s) { if (onOpenBlock) onOpenBlock (s); };
        face->onMenu = [this] (SlotProcessor* s) { if (onBlockMenu) onBlockMenu (s); };
        addItem (face);
    }

    // "add" tiles: pre FX when there is no amp yet, post FX at the end
    if (! addedPreTile)
    {
        if (const int col = firstFreeColumn (0, ChainEngine::numCols - 1); col >= 0)
            addItem (makeAdd (col));
    }
    else if (const int col = firstFreeColumn (ampCol + 1, ChainEngine::numCols - 1); col >= 0)
    {
        addItem (makeAdd (col));
    }

    resized();
    board.setViewPosition (jlimit (0, jmax (0, row.getWidth() - board.getWidth()), keepX), 0);
    repaint();
}

void GearView::resized()
{
    auto r = getLocalBounds();
    const int gearH = jlimit (minGearH, maxGearH, r.getHeight() - overviewH - overviewGap - 8);
    const int used = overviewH + overviewGap + gearH;
    r.removeFromTop (jmax (0, (r.getHeight() - used) / 3));

    overview->setBounds (r.removeFromTop (overviewH));
    r.removeFromTop (overviewGap);
    board.setBounds (r.removeFromTop (gearH));

    int x = 0;
    for (size_t i = 0; i < row.items.size(); ++i)
    {
        if (i > 0)
            x += arrowW;
        auto* c = row.items[i];
        c->setBounds (x, 0, c->getWidth(), gearH);
        x += c->getWidth();
    }

    row.setSize (jmax (x, board.getWidth()), gearH);
    overview->repaint();
}

void GearView::paint (Graphics& g)
{
    if (faces.isEmpty())
        drawFittedLine (g, "Empty preset - tap + to add an amp, cab or pedal",
                        board.getBounds().toFloat().withTrimmedLeft ((float) addW + 40.0f), Justification::centred,
                        Theme::font (20.0f, true), Theme::dim);
}
