#include "UI/BlockEditor.h"
#include "Native/NativeBlocks.h"
#include "Modules/NdspModel.h"

namespace
{
    const String dot = String (CharPointer_UTF8 (" \xc2\xb7 "));

    String channelTitle (const String& tag)
    {
        return ModuleTypes::humanise (tag).replace (" Amp", "").replace (" EQ", "").toUpperCase();
    }
}

BlockEditor::BlockEditor (ChainEngine& e) : engine (e)
{
    backButton.setIcon (Icons::back);
    backButton.setFontSize (18.0f);
    prevPage.setIcon (Icons::left);
    nextPage.setIcon (Icons::right);

    backButton.onClick = [this] { if (onClose) onClose(); };
    swapButton.onClick = [this] { if (slot != nullptr && onSwap) onSwap (slot); };
    windowButton.onClick = [this]
    {
        if (slot == nullptr)
            return;
        if (slot->getSpec().isNativeFile()) { if (onChooseFile) onChooseFile (slot); }
        else if (onPluginWindow)        onPluginWindow (slot);
    };
    allButton.onClick = [this] { if (slot != nullptr && onAllParameters) onAllParameters (slot); };
    stompButton.onClick = [this] { if (slot != nullptr && onStompMenu) onStompMenu (slot); };
    prevPage.onClick = [this] { setPage (page - 1); };
    nextPage.onClick = [this] { setPage (page + 1); };

    for (auto* b : { &backButton, &swapButton, &windowButton, &allButton, &stompButton })
    {
        b->setFontSize (17.0f);
        addAndMakeVisible (*b);
    }
    addChildComponent (prevPage);
    addChildComponent (nextPage);

    linkButton.setFontSize (15.0f);
    linkButton.onClick = [this] { engine.setRigLinked (linkButton.getToggleState()); };
    addChildComponent (linkButton);

    channels.setFontSize (19.0f);
    channels.onChange = [this] (int i)
    {
        if (slot == nullptr) return;
        if (slot->getSpec().role == ModuleRole::cab)
            engine.selectCab (slot, i);
        else
            engine.selectVariant (slot, i);
    };
    addChildComponent (channels);

    scope.setFontSize (16.0f);
    scope.onChange = [this] (int i) { engine.setEditScope (i == 0 ? ChainEngine::EditScope::thisScene : ChainEngine::EditScope::allScenes); };
    addAndMakeVisible (scope);

    engine.addChangeListener (this);
    startTimerHz (10);
}

BlockEditor::~BlockEditor()
{
    engine.removeChangeListener (this);
}

void BlockEditor::setSlot (SlotProcessor* s)
{
    if (s != slot)
        page = 0;
    slot = s;
    rebuild();
}

std::vector<SlotProcessor*> BlockEditor::rowBlocks() const
{
    std::vector<SlotProcessor*> out;
    if (auto pos = engine.positionOf (slot))
        for (int c = 0; c < ChainEngine::numCols; ++c)
            if (auto* s = engine.getAt ({ pos->path, pos->row, c }))
                out.push_back (s);
    return out;
}

int BlockEditor::numPages() const
{
    return jmax (1, (knobs.size() + knobsPerPage - 1) / knobsPerPage);
}

void BlockEditor::setPage (int p)
{
    const int n = numPages();
    page = (p % n + n) % n;   // wraps round
    resized();
    repaint();
}

Rectangle<float> BlockEditor::chipLedArea (Rectangle<int> chip)
{
    // the top-right corner of a chip: tap = block on / off
    return chip.toFloat().removeFromTop (44.0f).removeFromRight (52.0f);
}

void BlockEditor::rebuild()
{
    knobs.clear();

    if (slot == nullptr)
        return;

    const auto& spec = slot->getSpec();
    const auto colour = Blocks::colour (spec);

    auto bigKnob = [] (KnobComponent::Config cfg)
    {
        cfg.labelBelow = true;
        cfg.valueBelow = true;
        cfg.labelSize = 18.0f;
        cfg.valueSize = 22.0f;
        cfg.labelColour = Theme::dim2;
        return cfg;
    };

    for (auto& c : slot->getControls())
    {
        KnobComponent::Config cfg;
        cfg.ringColour = colour;
        addChildComponent (knobs.add (makeControlKnob (engine, slot, c, bigKnob (cfg)).release()));
    }

    // the block's own in / out gain: the last two knobs
    for (const bool input : { true, false })
    {
        KnobComponent::Config cfg;
        cfg.name = input ? "Block in" : "Block out";
        cfg.min = -24.0; cfg.max = 24.0; cfg.defaultValue = 0.0; cfg.interval = 0.1;
        auto* s = slot;
        cfg.get = [s, input] { return (double) (input ? s->getInputGainDb() : s->getOutputGainDb()); };
        cfg.set = [this, s, input] (double v) { engine.setBlockGainDb (s, input, (float) v); };
        cfg.commit = [this, set = cfg.set] (double v) { set (v); engine.markDirty(); };
        cfg.textFor = [] (double v) { return (v > 0.0 ? "+" : "") + String (v, 1) + " dB"; };
        cfg.ringColour = Theme::accent;
        addChildComponent (knobs.add (new KnobComponent (bigKnob (cfg))));
    }

    // amp channels / EQ curves / cabs
    StringArray items;
    if (spec.role == ModuleRole::cab)
    {
        for (int i = 0; i < slot->getCabCount(); ++i)
            items.add ("CAB " + String (i + 1));
        shownCab = slot->getSelectedCab();
        channels.setItems (items.size() > 1 ? items : StringArray());
        channels.setSelected (shownCab);
    }
    else
    {
        for (auto& v : slot->getVariants())
            items.add (channelTitle (v));
        shownVariant = slot->getSelectedVariant();
        channels.setItems (items);
        channels.setSelected (shownVariant);
    }

    hasChannels = items.size() > 1;
    channels.setVisible (hasChannels);
    linkButton.setVisible (ModuleTypes::isCore (spec.role) && ! spec.isNative());
    linkButton.setToggleState (engine.isRigLinked(), dontSendNotification);
    if (slot->getSpec().isNative() && ! slot->getSpec().isNativeFile())
    {
        windowButton.setVisible (false);
    }
    else if (slot->getSpec().isNative())
    {
        windowButton.setVisible (true);
        windowButton.setButtonText (slot->getSpec().role == ModuleRole::cab ? "CHOOSE IR" : "CHOOSE CAPTURE");
        windowButton.setEnabled (true);
    }
    else
    {
        windowButton.setVisible (true);
        windowButton.setButtonText ("PLUGIN WINDOW");
        windowButton.setEnabled (slot->getInner() != nullptr && slot->getInner()->hasEditor());
    }

    shownOn = slot->isEngaged();
    page = jlimit (0, numPages() - 1, page);
    resized();
    repaint();
}

void BlockEditor::changeListenerCallback (ChangeBroadcaster*)
{
    if (slot != nullptr && ! engine.contains (slot))
    {
        slot = nullptr;
        if (onClose) onClose();
        return;
    }

    scope.setSelected (engine.getEditScope() == ChainEngine::EditScope::thisScene ? 0 : 1);
    linkButton.setToggleState (engine.isRigLinked(), dontSendNotification);
    resized();   // blocks may have been added / moved in the row
    repaint();
}

void BlockEditor::timerCallback()
{
    if (slot == nullptr)
        return;

    if (slot->getSelectedVariant() != shownVariant && slot->getSpec().role != ModuleRole::cab)
    {
        rebuild();   // another channel: other knobs
        return;
    }

    if (slot->getSpec().role == ModuleRole::cab && slot->getSelectedCab() != shownCab)
    {
        shownCab = slot->getSelectedCab();
        channels.setSelected (shownCab);
    }

    for (auto* k : knobs)
        if (k->isVisible())
            k->refresh();

    if (slot->isEngaged() != shownOn)
    {
        shownOn = slot->isEngaged();
        repaint (leftArea);
    }

    // the row from the engine (a block may have gone since the last layout), then its LEDs (footswitches, MIDI and
    // scenes switch blocks too)
    const auto blocks = rowBlocks();
    bool same = blocks.size() == chips.size();
    for (size_t i = 0; same && i < blocks.size(); ++i)
        same = blocks[i] == chips[i].first;
    if (! same)
    {
        resized();
        repaint (stripArea);
    }

    std::vector<bool> leds;
    for (auto* b : blocks)
        leds.push_back (b->isEngaged());
    if (leds != shownLeds)
    {
        shownLeds = leds;
        repaint (stripArea);
    }

    const int sw = engine.stompIndexOf (slot);
    const auto st = sw >= 0 ? "STOMP " + String (sw + 1) : String ("NO STOMP");
    if (stompButton.getButtonText() != st)
        stompButton.setButtonText (st);
    repaint (leftArea.withTrimmedTop (leftArea.getHeight() - 24));   // CPU
}

void BlockEditor::resized()
{
    auto r = getLocalBounds().reduced (16, 12);

    // top: BACK and the row's blocks
    auto top = r.removeFromTop (88);
    backButton.setBounds (top.removeFromLeft (112));
    top.removeFromLeft (12);
    stripArea = top;
    chips.clear();
    {
        const auto blocks = rowBlocks();
        const int n = (int) blocks.size();
        const int w = n == 0 ? 0 : jmin (150, (top.getWidth() - 8 * (n - 1)) / n);
        for (auto* b : blocks)
        {
            chips.push_back ({ b, top.removeFromLeft (w) });
            top.removeFromLeft (8);
        }
    }

    // bottom: the block's actions and the knob scope
    r.removeFromTop (10);
    auto bar = r.removeFromBottom (54);
    r.removeFromBottom (10);
    scope.setBounds (bar.removeFromRight (290));
    bar.removeFromRight (12);
    auto place = [&bar] (Component& c, int w)
    {
        if (! c.isVisible())
            return;
        c.setBounds (bar.removeFromLeft (jmin (w, bar.getWidth())));
        bar.removeFromLeft (10);
    };
    place (swapButton, 156);
    place (windowButton, 180);
    place (allButton, 148);
    place (stompButton, 134);
    place (linkButton, 180);

    // the panel: footswitch and name on the left, channels and a page of knobs on the right
    panelArea = r;
    auto p = r.reduced (16, 12);
    leftArea = p.removeFromLeft (220);
    p.removeFromLeft (16);
    footswitchArea = Rectangle<float> (96.0f, 96.0f).withCentre ({ (float) leftArea.getCentreX(), (float) leftArea.getY() + 50.0f });

    const int pages = numPages();
    auto pager = p.removeFromRight (76);
    p.removeFromRight (8);
    prevPage.setVisible (pages > 1);
    nextPage.setVisible (pages > 1);
    {
        auto col = pager.withSizeKeepingCentre (76, 64 + 36 + 64);
        prevPage.setBounds (col.removeFromTop (64));
        pageLabelArea = col.removeFromTop (36);
        nextPage.setBounds (col);
    }

    if (hasChannels)
    {
        channels.setBounds (p.removeFromTop (56));
        p.removeFromTop (8);
    }

    const int cellW = p.getWidth() / knobsPerPage;
    const int cellH = jmin (p.getHeight(), 196);
    for (int i = 0; i < knobs.size(); ++i)
    {
        const int j = i - page * knobsPerPage;
        const bool shown = j >= 0 && j < knobsPerPage;
        knobs[i]->setVisible (shown);
        if (shown)
            knobs[i]->setBounds (Rectangle<int> (p.getX() + j * cellW, p.getY() + (p.getHeight() - cellH) / 2, cellW, cellH).reduced (6, 0));
    }
}

void BlockEditor::paint (Graphics& g)
{
    g.fillAll (Theme::bg);

    if (slot == nullptr)
        return;

    // --- the row: a chip per block (colour strip, LED, name, plugin / channel)
    for (auto& [s, r] : chips)
    {
        if (! engine.contains (s))
            continue;   // removed since the last layout (the timer lays the row out again)
        auto rf = r.toFloat();
        const bool sel = s == slot, on = s->isEngaged();
        g.setColour (sel ? Theme::accent.withAlpha (0.10f) : Theme::card);
        g.fillRoundedRectangle (rf, 16.0f);
        g.setColour (sel ? Theme::accent : Theme::outline2);
        g.drawRoundedRectangle (rf.reduced (sel ? 1.5f : 0.75f), 16.0f, sel ? 3.0f : 1.5f);

        auto led = chipLedArea (r);
        g.setColour (Theme::divider);
        g.drawLine (led.getX(), led.getY() + 6.0f, led.getX(), led.getBottom());
        g.drawLine (led.getX(), led.getBottom(), led.getRight() - 6.0f, led.getBottom());
        auto dot = led.withSizeKeepingCentre (30.0f, 30.0f);
        g.setColour (on ? Theme::led : Theme::outline2);
        g.drawEllipse (dot.reduced (1.5f), 3.0f);
        g.setColour (on ? Theme::led : Theme::ledOff);
        g.fillEllipse (dot.withSizeKeepingCentre (12.0f, 12.0f));

        auto inner = rf.reduced (10.0f, 0.0f);
        auto stripe = inner.removeFromTop (44.0f).withTrimmedRight (56.0f);
        g.setColour (Blocks::colour (s->getSpec()).withMultipliedAlpha (on ? 1.0f : 0.5f));
        g.fillRoundedRectangle (stripe.withSizeKeepingCentre (stripe.getWidth(), 6.0f).withWidth (jmin (40.0f, stripe.getWidth())), 3.0f);

        String sub = s->getSpec().sourceName();
        if (s->getSpec().role == ModuleRole::amp)
        {
            const auto v = s->getVariants();
            if (isPositiveAndBelow (s->getSelectedVariant(), v.size()))
                sub = channelTitle (v[s->getSelectedVariant()]);
        }
        drawWrappedLines (g, s->getSpec().title(), inner.removeFromTop (22.0f), Justification::centredLeft,
                          Theme::font (18.0f, true), on ? Theme::text : Theme::dim, 1, 22.0f);
        drawWrappedLines (g, sub, inner.removeFromTop (19.0f), Justification::centredLeft,
                          Theme::font (15.0f, false).boldened(), Theme::dim2, 1, 19.0f);
    }

    // --- the panel
    g.setColour (Theme::panel);
    g.fillRoundedRectangle (panelArea.toFloat(), 20.0f);
    g.setColour (Theme::outline);
    g.drawRoundedRectangle (panelArea.toFloat().reduced (0.75f), 20.0f, 1.5f);
    g.setColour (Theme::divider);
    g.fillRect (Rectangle<float> ((float) leftArea.getRight() + 7.0f, (float) leftArea.getY() + 4.0f, 1.0f, (float) leftArea.getHeight() - 8.0f));

    // the footswitch: tap = block on / off
    const bool on = slot->isEngaged();
    g.setColour (on ? Theme::led : Theme::outline2);
    g.drawEllipse (footswitchArea.reduced (4.5f), 9.0f);
    drawFittedLine (g, on ? "ON" : "OFF", footswitchArea, Justification::centred, Theme::font (24.0f, true),
                    on ? Theme::led : Theme::dim);

    const auto& spec = slot->getSpec();
    String title = spec.title();
    if (spec.role == ModuleRole::amp)
    {
        const auto v = slot->getVariants();
        if (isPositiveAndBelow (slot->getSelectedVariant(), v.size()))
            title = ModuleTypes::humanise (v[slot->getSelectedVariant()]);
    }
    if (slot->isPlaceholder())
        title = "NOT LOADED: " + spec.title();

    auto left = leftArea.toFloat().withTrimmedTop (footswitchArea.getBottom() - (float) leftArea.getY() + 8.0f);
    left.removeFromTop (drawWrappedLines (g, title, left, Justification::topLeft, Theme::font (22.0f, true),
                                          slot->isPlaceholder() ? Theme::danger : Theme::text, 1, 28.0f));

    String sub = spec.sourceName() + dot + ModuleTypes::roleTitle (spec.role);
    if (auto* n = dynamic_cast<NativeBlock*> (slot->getInner()))
        sub = spec.sourceName() + dot + n->getStatus();
    if (const int n = engine.countSceneValues (slot); n > 0)
        sub << dot << n << (n == 1 ? " value" : " values") << " per scene";
    if (auto* amp = engine.linkedAmpOf (slot))
    {
        const auto v = amp->getVariants();
        if (isPositiveAndBelow (amp->getSelectedVariant(), v.size()))
            sub << dot << "follows the amp: " << channelTitle (v[amp->getSelectedVariant()]);
    }
    if (slot->isShared())
    {
        // the blocks that run in one plugin instance with this one
        auto* root = slot->isGuest() ? slot->getHost() : slot;
        StringArray others;
        if (root != slot) others.add (root->getSpec().title());
        for (auto* g2 : root->getGuests())
            if (g2 != slot) others.add (g2->getSpec().title());
        sub << dot << "one instance with " << others.joinIntoString (", ");
    }
    auto cpuRow = left.removeFromBottom (22.0f);
    drawWrappedLines (g, sub, left, Justification::topLeft, Theme::font (15.0f, true), slot->isShared() ? Theme::shared : Theme::dim2,
                      jmax (1, (int) (left.getHeight() / 19.0f)), 19.0f);

    String cpu = slot->isProcessing() ? "CPU " + String (slot->getCpuLoad() * 100.0f, 1) + " %" : String ("ASLEEP");
    if (slot->isGuest())
        cpu = "SHARED INSTANCE";
    else if (slot->isShared())
        cpu << " (" << (int) slot->getGuests().size() + 1 << " blocks)";
    drawWrappedLines (g, cpu, cpuRow, Justification::centredLeft, Theme::font (14.0f, true), Theme::dim, 1, 22.0f);

    if (numPages() > 1)
        drawFittedLine (g, String (page + 1) + " / " + String (numPages()), pageLabelArea.toFloat(), Justification::centred,
                        Theme::font (18.0f, true), Theme::dim2);

    if (knobs.size() <= 2)   // only the in / out gain
    {
        auto msg = panelArea.toFloat().withTrimmedLeft ((float) (leftArea.getRight() - panelArea.getX()) + 16.0f).removeFromTop (60.0f)
                       .translated (0.0f, hasChannels ? 76.0f : 12.0f);
        drawWrappedLines (g, slot->isPlaceholder() ? slot->getErrorText() : String ("No controls found - use PLUGIN WINDOW"),
                          msg, Justification::centredLeft, Theme::font (18.0f, true), Theme::dim, 2, 24.0f);
    }
}

void BlockEditor::mouseUp (const MouseEvent& e)
{
    if (! e.mouseWasClicked() || slot == nullptr)
        return;

    const auto pos = e.position;

    if (footswitchArea.expanded (8.0f).contains (pos))
    {
        engine.setEngaged (slot, ! slot->isEngaged());
        repaint();
        return;
    }

    for (auto& [s, r] : chips)
    {
        if (! r.toFloat().contains (pos) || ! engine.contains (s))
            continue;

        if (chipLedArea (r).contains (pos))
        {
            engine.setEngaged (s, ! s->isEngaged());   // the chip's LED: that block on / off, stay here
            repaint();
        }
        else if (s != slot)
        {
            setSlot (s);
        }
        return;
    }
}
