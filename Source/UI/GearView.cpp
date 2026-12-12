#include "UI/GearView.h"
#include "Modules/ModuleControls.h"

namespace
{
    const String dot = String (CharPointer_UTF8 (" \xc2\xb7 "));
    constexpr int pedalW = 118, cabW = 196, eqW = 290, addW = 64, ampMinW = 520, arrowW = 22, gap = 10, gearH = 160;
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

    if (switchArea().expanded (8.0f).contains (e.position))
        engine.setEngaged (slot, ! slot->isEngaged());
    else if (onOpen)
        onOpen (slot);
}

void GearFace::paintCard (Graphics& g, Colour strip)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Theme::card);
    g.fillRoundedRectangle (r, 16.0f);
    g.setColour (Theme::outline2);
    g.drawRoundedRectangle (r, 16.0f, 1.0f);

    // flat colour strip along the top edge
    Path p;
    p.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), 12.0f, 16.0f, 16.0f, true, true, false, false);
    g.saveState();
    g.reduceClipRegion (r.withHeight (5.0f).toNearestInt());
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

//==============================================================================
namespace
{
    KnobComponent::Config smallKnob (Colour c, float label)
    {
        KnobComponent::Config cfg;
        cfg.ringColour = c;
        cfg.labelBelow = true;
        cfg.labelSize = label;
        cfg.labelColour = Theme::dim2;
        return cfg;
    }

    class PedalGear final : public GearFace
    {
    public:
        PedalGear (ChainEngine& e, SlotProcessor* s, bool lane) : GearFace (e, s, lane)
        {
            colour = Blocks::colour (slot->getSpec());
            const auto all = slot->getControls();
            for (auto& c : ModuleControls::forFace (all, slot->getSpec().role, 2, 0))
                addAndMakeVisible (knobs.add (makeControlKnob (engine, slot, c, smallKnob (colour, 11.0f)).release()));
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (6, 0).withTrimmedTop (12);
            auto row = r.removeFromTop (56);
            const int w = knobs.size() > 0 ? row.getWidth() / knobs.size() : 0;
            for (auto* k : knobs)
                k->setBounds (row.removeFromLeft (w).withSizeKeepingCentre (jmin (w, 52), 56));
        }

        void paint (Graphics& g) override
        {
            const bool on = slot->isEngaged();
            paintCard (g, colour);

            auto r = getLocalBounds().toFloat().reduced (6.0f, 0.0f);
            r.removeFromTop (70.0f);
            drawFittedLine (g, slot->isPlaceholder() ? "NOT LOADED" : slot->getSpec().title(), r.removeFromTop (22.0f),
                            Justification::centred, Theme::font (18.0f, true), slot->isPlaceholder() ? Theme::danger : Theme::text);
            drawFittedLine (g, sourceText(), r.removeFromTop (18.0f), Justification::centred,
                            Theme::font (14.0f, true), sourceColour());

            auto sw = switchArea();
            g.setColour (on ? Theme::led : Theme::outline2);
            g.drawEllipse (sw.reduced (1.5f), 3.0f);
            g.setColour (on ? Theme::led : Theme::ledOff);
            g.fillEllipse (sw.withSizeKeepingCentre (14.0f, 14.0f));
            paintSplitBadge (g);
        }

    private:
        Rectangle<float> switchArea() const override
        {
            return Rectangle<float> ((float) getWidth() * 0.5f - 19.0f, (float) getHeight() - 48.0f, 38.0f, 38.0f);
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

            // the plugin's doubler (kept on the amp block): its own switch and spread under the amp's name
            for (auto it = all.begin(); it != all.end();)
            {
                if (it->childTag == ModuleControls::globalTag && it->attr.startsWith ("doubler"))
                {
                    auto cfg = smallKnob (Theme::warn, 12.0f);
                    auto knob = makeControlKnob (engine, slot, *it, cfg);
                    (it->isToggle ? doublerSwitch : doublerSpread).reset (knob.release());
                    it = all.erase (it);
                }
                else
                {
                    ++it;
                }
            }
            for (auto* k : { doublerSwitch.get(), doublerSpread.get() })
                if (k != nullptr)
                    addAndMakeVisible (*k);

            for (auto& c : ModuleControls::forFace (all, ModuleRole::amp, 7, 0))
                addAndMakeVisible (knobs.add (makeControlKnob (engine, slot, c, smallKnob (Theme::warn, 13.0f)).release()));
            selectedVariant = slot->getSelectedVariant();
        }

        void resized() override
        {
            auto r = rightArea();
            r.removeFromTop (44);
            const int w = knobs.size() > 0 ? r.getWidth() / jmax (knobs.size(), 5) : 0;
            for (auto* k : knobs)
                k->setBounds (r.removeFromLeft (w).withSizeKeepingCentre (jmin (w, 70), r.getHeight()));

            // doubler: bottom of the left column, under the name
            auto d = getLocalBounds().reduced (16, 14).removeFromLeft (132);
            d.removeFromTop (52 + 8 + 28 + 20 + 6);
            d = d.removeFromBottom (jmin (d.getHeight(), 78));
            if (doublerSwitch != nullptr)
                doublerSwitch->setBounds (d.removeFromLeft (doublerSpread != nullptr ? d.getWidth() / 2 : d.getWidth()));
            if (doublerSpread != nullptr)
                doublerSpread->setBounds (d);
        }

        void paint (Graphics& g) override
        {
            const bool on = slot->isEngaged();
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (Theme::card);
            g.fillRoundedRectangle (r, 18.0f);
            g.setColour (Theme::outline2);
            g.drawRoundedRectangle (r, 18.0f, 1.0f);

            auto left = getLocalBounds().toFloat().reduced (16.0f, 14.0f).removeFromLeft (132.0f);
            auto top = left.removeFromTop (52.0f);
            {
                Graphics::ScopedSaveState ss (g);
                    Blocks::drawTypeTile (g, top.removeFromLeft (52.0f), slot->getSpec(), 15.0f);
            }
            g.setColour (on ? Theme::led : Theme::ledOff);
            g.fillEllipse (switchArea().withSizeKeepingCentre (15.0f, 15.0f));

            left.removeFromTop (8.0f);
            String title = slot->getSpec().isNative() ? slot->getSpec().title() : String ("Amp");
            if (isPositiveAndBelow (selectedVariant, variants.size()))
                title = ModuleTypes::humanise (variants[selectedVariant]);
            drawFittedLine (g, slot->isPlaceholder() ? "NOT LOADED" : title, left.removeFromTop (28.0f),
                            Justification::centredLeft, Theme::display (24.0f), slot->isPlaceholder() ? Theme::danger : Theme::text);
            drawFittedLine (g, sourceText(), left.removeFromTop (20.0f), Justification::centredLeft,
                            Theme::font (15.0f, true), sourceColour());

            // divider
            const float dx = 16.0f + 132.0f + 8.0f;
            g.setColour (Theme::divider);
            g.fillRect (Rectangle<float> (dx, 14.0f, 1.0f, (float) getHeight() - 28.0f));

            // channel selector
            auto ch = rightArea().removeFromTop (36).toFloat();
            g.setColour (Theme::panel);
            g.fillRoundedRectangle (ch, 10.0f);
            g.setColour (Theme::outline);
            g.drawRoundedRectangle (ch, 10.0f, 1.0f);

            for (int i = 0; i < variants.size(); ++i)
            {
                auto a = channelArea (i);
                const bool sel = i == selectedVariant;
                if (sel)
                {
                    g.setColour (Theme::warn);
                    g.fillRoundedRectangle (a, 7.0f);
                }
                drawFittedLine (g, NdspModelTitle (variants[i]), a, Justification::centred,
                                Theme::font (14.0f, true).withExtraKerningFactor (0.06f), sel ? Colour (0xff1a1206) : Theme::dim);
            }

            if (variants.isEmpty())
                drawFittedLine (g, slot->getSpec().isNative() ? "NAM CAPTURE" : "AMP", ch, Justification::centred, Theme::font (14.0f, true), Theme::dim);

            paintSplitBadge (g);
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
        static String NdspModelTitle (const String& tag)
        {
            return ModuleTypes::humanise (tag).replace (" Amp", "").toUpperCase();
        }

        Rectangle<int> rightArea() const
        {
            return getLocalBounds().reduced (16, 14).withTrimmedLeft (132 + 17);
        }

        Rectangle<float> channelArea (int i) const
        {
            auto ch = rightArea().removeFromTop (36).toFloat().reduced (3.0f);
            const float w = ch.getWidth() / (float) jmax (1, variants.size());
            return { ch.getX() + w * (float) i, ch.getY(), w, ch.getHeight() };
        }

        Rectangle<float> switchArea() const override
        {
            return { 16.0f + 132.0f - 26.0f, 14.0f, 26.0f, 26.0f };
        }

        StringArray variants;
        int selectedVariant = 0;
        std::unique_ptr<KnobComponent> doublerSwitch, doublerSpread;   // the plugin's doubler (on the amp block)
    };

    class CabGear final : public GearFace
    {
    public:
        using GearFace::GearFace;

        void paint (Graphics& g) override
        {
            const bool on = slot->isEngaged();
            const auto colour = Blocks::colour (slot->getSpec());
            paintCard (g, colour);

            auto r = getLocalBounds().toFloat().reduced (12.0f, 10.0f).withTrimmedTop (4.0f);
            auto bottom = r.removeFromBottom (40.0f);
            const float d = jmin (72.0f, r.getHeight() - 6.0f);
            const float spacing = (r.getWidth() - 2.0f * d) / 3.0f;

            for (int i = 0; i < 2; ++i)
            {
                auto s = Rectangle<float> (r.getX() + spacing + (float) i * (d + spacing), r.getCentreY() - d * 0.5f, d, d);
                g.setColour (Theme::panel);
                g.fillEllipse (s);
                g.setColour (Theme::outline2);
                g.drawEllipse (s.reduced (1.0f), 2.0f);
                g.setColour (Theme::outline);
                g.drawEllipse (s.reduced (d * 0.17f), 2.0f);
                g.setColour (colour);
                g.fillEllipse (s.withSizeKeepingCentre (d * 0.3f, d * 0.3f));
            }

            const int cabs = slot->getCabCount();
            auto text = bottom;
            text.removeFromRight (24.0f);
            const String cabTitle = slot->getSpec().isNative() ? slot->getSpec().title()
                                  : (cabs > 1 ? "Cab " + String (slot->getSelectedCab() + 1) + " / " + String (cabs) : String ("Cab"));
            drawFittedLine (g, slot->isPlaceholder() ? "NOT LOADED" : cabTitle,
                            text.removeFromTop (21.0f), Justification::centredLeft, Theme::font (17.0f, true),
                            slot->isPlaceholder() ? Theme::danger : Theme::text);
            drawFittedLine (g, sourceText(), text, Justification::centredLeft, Theme::font (14.0f, true), sourceColour());

            g.setColour (on ? Theme::led : Theme::ledOff);
            g.fillEllipse (switchArea().withSizeKeepingCentre (15.0f, 15.0f));
            paintSplitBadge (g);
        }

        void mouseUp (const MouseEvent& e) override
        {
            // tap the speakers to step through the plugin's cabs
            const int cabs = slot->getCabCount();
            if (e.mouseWasClicked() && cabs > 1 && e.position.y < (float) getHeight() - 52.0f)
            {
                engine.selectCab (slot, (slot->getSelectedCab() + 1) % cabs);
                repaint();
                return;
            }
            GearFace::mouseUp (e);
        }

    private:
        Rectangle<float> switchArea() const override
        {
            return { (float) getWidth() - 36.0f, (float) getHeight() - 42.0f, 26.0f, 26.0f };
        }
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
                sl->getProperties().set ("faderColour", (int64) colour.getARGB());
                sl->setRange (0.0, 1.0);
                sl->setDoubleClickReturnValue (true, 0.5);
                sl->setValue (slot->getControlValue (c).normalised, dontSendNotification);
                sl->setViewportIgnoreDragFlag (true);
                const auto control = c;
                sl->onValueChange = [this, sl, control] { engine.setControl (slot, control, (float) sl->getValue(), ! sl->isMouseButtonDown()); };
                sl->onDragEnd = [this, sl, control] { engine.setControl (slot, control, (float) sl->getValue(), true); };
                addAndMakeVisible (sl);
                bands.push_back (c);
            }
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (10, 0).withTrimmedTop (40).withTrimmedBottom (26);
            const int w = sliders.size() > 0 ? r.getWidth() / sliders.size() : 0;
            for (auto* s : sliders)
                s->setBounds (r.removeFromLeft (w).withSizeKeepingCentre (30, r.getHeight()));
        }

        void paint (Graphics& g) override
        {
            const bool on = slot->isEngaged();
            paintCard (g, Blocks::colour (slot->getSpec()));

            auto top = getLocalBounds().toFloat().reduced (12.0f, 0.0f).withTrimmedTop (9.0f).withHeight (26.0f);
            drawFittedLine (g, slot->isPlaceholder() ? "NOT LOADED" : String ("Graphic EQ"), top.withTrimmedRight (120.0f),
                            Justification::centredLeft, Theme::font (17.0f, true), slot->isPlaceholder() ? Theme::danger : Theme::text);
            drawFittedLine (g, sourceText(), top.withTrimmedRight (26.0f).withTrimmedLeft (100.0f),
                            Justification::centredRight, Theme::font (14.0f, true), sourceColour());
            g.setColour (on ? Theme::led : Theme::ledOff);
            g.fillEllipse (switchArea().withSizeKeepingCentre (15.0f, 15.0f));

            for (size_t i = 0; i < bands.size(); ++i)
            {
                auto b = sliders[(int) i]->getBounds().toFloat();
                auto label = bands[i].label.fromLastOccurrenceOf (" ", false, false);
                if (label.isEmpty()) label = bands[i].label;
                drawFittedLine (g, label.toUpperCase(), Rectangle<float> (b.getCentreX() - 24.0f, b.getBottom() + 4.0f, 48.0f, 18.0f),
                                Justification::centred, Theme::font (13.0f, true), Theme::dim2);
            }

            if (bands.empty())
                drawFittedLine (g, "tap to edit", getLocalBounds().toFloat(), Justification::centred, Theme::font (14.0f), Theme::dim);

            paintSplitBadge (g);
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
            return { (float) getWidth() - 36.0f, 9.0f, 26.0f, 26.0f };
        }

        std::vector<ModuleControls::Control> bands;
        OwnedArray<Slider> sliders;
    };
}

class GearView::AddTile final : public Component
{
public:
    std::function<void()> onClick;

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (Theme::sunken);
        g.fillRoundedRectangle (r, 16.0f);
        Path outline;
        outline.addRoundedRectangle (r, 16.0f);
        Path dashed;
        const float lengths[] = { 7.0f, 6.0f };
        PathStrokeType (2.0f).createDashedStroke (dashed, outline, lengths, 2);
        g.setColour (Theme::outline2);
        g.fillPath (dashed);
        Icons::draw (g, Icons::get (Icons::plus), r.withSizeKeepingCentre (28.0f, 28.0f), Theme::faint);
    }

    void mouseUp (const MouseEvent& e) override
    {
        if (e.mouseWasClicked() && onClick)
            onClick();
    }
};

//==============================================================================
void GearView::Tier::paint (Graphics& g)
{
    for (size_t i = 0; i < items.size(); ++i)
    {
        if (! arrowBefore[i] || i == 0)
            continue;

        auto b = items[i]->getBounds().toFloat();
        auto a = Rectangle<float> (b.getX() - (float) gap - (float) arrowW, b.getCentreY() - 11.0f, (float) arrowW, 22.0f);
        Icons::draw (g, Icons::get (Icons::right), a, Theme::accent, 2.6f);
    }
}

GearView::GearView (ChainEngine& e) : engine (e)
{
    for (auto* v : { &view1, &view2 })
    {
        v->setScrollBarsShown (false, true, false, true);
        v->setScrollBarThickness (10);
        v->setScrollOnDragMode (Viewport::ScrollOnDragMode::all);   // swipe the row of gear (knobs ignore it)
        addAndMakeVisible (*v);
    }

    view1.setViewedComponent (&tier1, false);
    view2.setViewedComponent (&tier2, false);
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
}

void GearView::slotAboutToBeRemoved (SlotProcessor* s)
{
    // Only the face of that block goes (now - its timer polls the block); the view is rebuilt right after.
    // Spare instances and spillover tails are removed too, and they were never on screen: the gear stays.
    for (int i = faces.size(); --i >= 0;)
    {
        if (faces[i]->getSlot() != s)
            continue;

        for (auto* t : { &tier1, &tier2 })
            for (size_t k = 0; k < t->items.size(); ++k)
                if (t->items[k] == faces[i])
                {
                    t->items.erase (t->items.begin() + (long) k);
                    t->arrowBefore.erase (t->arrowBefore.begin() + (long) k);
                    break;
                }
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
        rebuild();
    else
        for (auto* f : faces)
            f->repaint();
}

void GearView::rebuild()
{
    lastSignature = signature();
    tier1.items.clear();
    tier2.items.clear();
    tier1.arrowBefore.clear();
    tier2.arrowBefore.clear();
    faces.clear();
    addTiles.clear();

    // blocks in column order; lane blocks after the main-row block of the same column
    struct Entry { SlotProcessor* slot; CellPos pos; };
    std::vector<Entry> entries;
    for (int c = 0; c < ChainEngine::numCols; ++c)
        for (int r = 0; r < ChainEngine::numRows; ++r)
            if (auto* s = engine.getAt ({ path, r, c }))
                entries.push_back ({ s, { path, r, c } });

    // tier 1 = everything up to and including the main-row amp
    int ampCol = -1;
    for (auto& en : entries)
        if (en.pos.row == 0 && en.slot->getSpec().role == ModuleRole::amp)
            ampCol = en.pos.col;

    const int splitCol = ampCol >= 0 ? ampCol : (entries.empty() ? 0 : entries[entries.size() / 2].pos.col - 1);

    auto addItem = [this] (Tier& t, Component* c, bool arrow)
    {
        t.items.push_back (c);
        t.arrowBefore.push_back (arrow);
        t.addAndMakeVisible (c);
    };

    auto firstFreeColumn = [this] (int from, int to)
    {
        for (int c = from; c <= to; ++c)
            if (engine.getAt ({ path, 0, c }) == nullptr)
                return c;
        return -1;
    };

    auto makeAdd = [this] (int col) -> Component*
    {
        auto* t = new AddTile();
        t->onClick = [this, col] { if (onAddBlock) onAddBlock ({ path, 0, col }); };
        t->setSize (addW, gearH);
        addTiles.add (t);
        return t;
    };

    bool prevWasPedal = false;
    bool addedPreTile = false;

    for (auto& en : entries)
    {
        const auto role = en.slot->getSpec().role;
        auto& tier = en.pos.col <= splitCol ? tier1 : tier2;
        const bool lane = en.pos.row == 1;

        // the "add pre FX" tile goes right before the amp
        if (role == ModuleRole::amp && ! lane && ! addedPreTile)
        {
            const int col = firstFreeColumn (0, en.pos.col - 1);
            if (col >= 0)
            {
                addItem (tier1, makeAdd (col), false);
                prevWasPedal = true;
            }
            addedPreTile = true;
        }

        GearFace* face = nullptr;
        if (role == ModuleRole::amp)       face = new AmpGear (engine, en.slot, lane);
        else if (role == ModuleRole::cab)  face = new CabGear (engine, en.slot, lane);
        else if (role == ModuleRole::eq)   face = new EqGear (engine, en.slot, lane);
        else                               face = new PedalGear (engine, en.slot, lane);

        face->setSize (role == ModuleRole::amp ? ampMinW : (role == ModuleRole::cab ? cabW : (role == ModuleRole::eq ? eqW : pedalW)), gearH);
        face->onOpen = [this] (SlotProcessor* s) { if (onOpenBlock) onOpenBlock (s); };
        face->onMenu = [this] (SlotProcessor* s) { if (onBlockMenu) onBlockMenu (s); };
        faces.add (face);

        const bool isPedal = ModuleTypes::isPedal (role);
        const bool arrow = ! (isPedal && prevWasPedal) && ! tier.items.empty();
        addItem (tier, face, arrow);
        prevWasPedal = isPedal;

        if (&tier == &tier1 && en.pos.col == splitCol)
            prevWasPedal = false;
    }

    // "add" tiles: pre FX (when there is no amp yet) and post FX at the end
    if (! addedPreTile)
        if (const int col = firstFreeColumn (0, ChainEngine::numCols - 1); col >= 0)
            addItem (tier1, makeAdd (col), ! tier1.items.empty());

    if (const int col = firstFreeColumn (jmax (0, splitCol + 1), ChainEngine::numCols - 1); col >= 0 && ampCol >= 0)
        addItem (tier2, makeAdd (col), false);

    label1 = String (path == 0 ? "IN 1" : "IN 2") + dot + "PRE FX" + dot + "AMP";
    label2 = "CAB" + dot + "EQ" + dot + "POST FX";
    resized();
    repaint();
}

void GearView::layoutTier (Tier& tier, Viewport& view, Rectangle<int> area)
{
    view.setBounds (area);

    int fixed = 0;
    Component* amp = nullptr;
    for (size_t i = 0; i < tier.items.size(); ++i)
    {
        auto* c = tier.items[i];
        if (dynamic_cast<AmpGear*> (c) != nullptr)
            amp = c;
        else
            fixed += c->getWidth();
        if (i > 0)
            fixed += gap + (tier.arrowBefore[i] ? arrowW + gap : 0);
    }

    if (amp != nullptr)
        amp->setSize (jmax (ampMinW, area.getWidth() - fixed), gearH);

    int x = 0;
    for (size_t i = 0; i < tier.items.size(); ++i)
    {
        if (i > 0)
            x += gap + (tier.arrowBefore[i] ? arrowW + gap : 0);
        auto* c = tier.items[i];
        c->setTopLeftPosition (x, 0);
        x += c->getWidth();
    }

    tier.setSize (jmax (x, area.getWidth()), gearH + 10);
}

void GearView::resized()
{
    auto r = getLocalBounds();
    const int labelH = 28;
    const int tierH = gearH + 10;
    const int spare = jmax (0, r.getHeight() - 2 * (labelH + tierH));

    r.removeFromTop (spare / 3);
    r.removeFromTop (labelH);
    layoutTier (tier1, view1, r.removeFromTop (tierH));
    r.removeFromTop (spare / 3);
    r.removeFromTop (labelH);
    layoutTier (tier2, view2, r.removeFromTop (tierH));
}

void GearView::paint (Graphics& g)
{
    const auto f = Theme::font (16.0f, true).withExtraKerningFactor (0.08f);
    auto l1 = view1.getBounds().toFloat().withHeight (22.0f).translated (0.0f, -28.0f);
    auto l2 = view2.getBounds().toFloat().withHeight (22.0f).translated (0.0f, -28.0f);

    g.setColour (Theme::accent);
    g.fillEllipse (l1.getX(), l1.getCentreY() - 6.0f, 12.0f, 12.0f);
    drawFittedLine (g, label1, l1.withTrimmedLeft (20.0f), Justification::centredLeft, f, Theme::accentInk);
    drawFittedLine (g, "CONTINUES BELOW", l1, Justification::centredRight, f, Theme::dim);
    drawFittedLine (g, label2, l2, Justification::centredLeft, f, Theme::accentInk);
    g.setColour (Theme::accent);
    g.fillEllipse (l2.getRight() - 12.0f, l2.getCentreY() - 6.0f, 12.0f, 12.0f);
    drawFittedLine (g, path == 0 ? "OUT 1" : "OUT 2", l2.withTrimmedRight (20.0f), Justification::centredRight, f, Theme::accentInk);

    if (faces.isEmpty())
        drawFittedLine (g, "Empty preset - tap + to add an amp, cab or pedal", getLocalBounds().toFloat(), Justification::centred,
                        Theme::font (20.0f, true), Theme::dim);
}
