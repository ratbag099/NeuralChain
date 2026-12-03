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
    powerButton.setIcon (Icons::power);
    backButton.setFontSize (18.0f);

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
    powerButton.onClick = [this] { if (slot != nullptr) engine.setEngaged (slot, powerButton.getToggleState()); };

    for (auto* b : { &backButton, &swapButton, &windowButton, &allButton, &powerButton, &stompButton })
        addAndMakeVisible (*b);

    linkButton.setFontSize (15.0f);
    linkButton.onClick = [this] { engine.setRigLinked (linkButton.getToggleState()); };
    addChildComponent (linkButton);

    channels.setFontSize (17.0f);
    channels.onChange = [this] (int i)
    {
        if (slot == nullptr) return;
        if (slot->getSpec().role == ModuleRole::cab)
            engine.selectCab (slot, i);
        else
            engine.selectVariant (slot, i);
    };
    addChildComponent (channels);

    scope.setFontSize (15.0f);
    scope.onChange = [this] (int i) { engine.setEditScope (i == 0 ? ChainEngine::EditScope::thisScene : ChainEngine::EditScope::allScenes); };
    addAndMakeVisible (scope);

    knobView.setViewedComponent (&knobHolder, false);
    knobView.setScrollBarsShown (true, false);
    knobView.setScrollOnDragMode (Viewport::ScrollOnDragMode::all);
    addAndMakeVisible (knobView);

    engine.addChangeListener (this);
    startTimerHz (10);
}

BlockEditor::~BlockEditor()
{
    engine.removeChangeListener (this);
}

void BlockEditor::setSlot (SlotProcessor* s)
{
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

void BlockEditor::rebuild()
{
    knobs.clear();
    inGain.reset();
    outGain.reset();

    if (slot == nullptr)
        return;

    const auto& spec = slot->getSpec();
    const auto colour = Blocks::colour (spec);

    for (auto& c : slot->getControls())
    {
        KnobComponent::Config cfg;
        cfg.ringColour = colour;
        cfg.labelBelow = true;
        cfg.valueBelow = true;
        cfg.labelSize = 16.0f;
        cfg.valueSize = 23.0f;
        cfg.labelColour = Theme::dim2;
        knobHolder.addAndMakeVisible (knobs.add (makeControlKnob (engine, slot, c, cfg).release()));
    }

    auto gainKnob = [this] (const String& name, bool input)
    {
        KnobComponent::Config cfg;
        cfg.name = name;
        cfg.min = -24.0; cfg.max = 24.0; cfg.defaultValue = 0.0; cfg.interval = 0.1;
        auto* s = slot;
        cfg.get = [s, input] { return (double) (input ? s->getInputGainDb() : s->getOutputGainDb()); };
        cfg.set = [this, s, input] (double v) { engine.setBlockGainDb (s, input, (float) v); };
        cfg.commit = [this, set = cfg.set] (double v) { set (v); engine.markDirty(); };
        cfg.textFor = [] (double v) { return (v > 0.0 ? "+" : "") + String (v, 1) + " dB"; };
        cfg.labelRight = true;
        cfg.labelSize = 13.0f;
        cfg.valueSize = 18.0f;
        cfg.ringColour = Theme::accent;
        auto k = std::make_unique<KnobComponent> (cfg);
        addAndMakeVisible (*k);
        return k;
    };

    inGain = gainKnob ("Block in", true);
    outGain = gainKnob ("Block out", false);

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
        k->refresh();
    if (inGain) inGain->refresh();
    if (outGain) outGain->refresh();

    powerButton.setToggleState (slot->isEngaged(), dontSendNotification);
    const int sw = engine.stompIndexOf (slot);
    const auto st = sw >= 0 ? "STOMP " + String (sw + 1) : String ("NO STOMP");
    if (stompButton.getButtonText() != st)
        stompButton.setButtonText (st);
    repaint (cpuArea);
}

void BlockEditor::resized()
{
    auto r = getLocalBounds().reduced (16, 12);

    auto title = r.removeFromTop (60);
    backButton.setBounds (title.removeFromLeft (128).withSizeKeepingCentre (128, 56));
    title.removeFromLeft (14);
    powerButton.setBounds (title.removeFromRight (68).withSizeKeepingCentre (68, 56));
    title.removeFromRight (10);
    allButton.setBounds (title.removeFromRight (140).withSizeKeepingCentre (140, 56));
    title.removeFromRight (10);
    windowButton.setBounds (title.removeFromRight (176).withSizeKeepingCentre (176, 56));
    title.removeFromRight (10);
    swapButton.setBounds (title.removeFromRight (148).withSizeKeepingCentre (148, 56));
    title.removeFromRight (14);
    titleArea = title;

    r.removeFromTop (10);
    miniArea = r.removeFromTop (52);
    miniItems.clear();
    {
        auto blocks = rowBlocks();
        auto m = miniArea;
        const int w = blocks.empty() ? 0 : jmin (170, (m.getWidth() - 8 * ((int) blocks.size() - 1)) / (int) blocks.size());
        for (auto* b : blocks)
        {
            miniItems.push_back ({ b, m.removeFromLeft (w) });
            m.removeFromLeft (8);
        }
    }

    r.removeFromTop (10);
    if (hasChannels)
    {
        channelArea = r.removeFromTop (50);
        channels.setBounds (channelArea);
        r.removeFromTop (8);
    }

    auto bottom = r.removeFromBottom (52);
    r.removeFromBottom (8);

    if (inGain) inGain->setBounds (bottom.removeFromLeft (180));
    bottom.removeFromLeft (8);
    if (outGain) outGain->setBounds (bottom.removeFromLeft (186));
    bottom.removeFromLeft (14);
    scope.setBounds (bottom.removeFromLeft (340));
    bottom.removeFromLeft (14);
    stompButton.setBounds (bottom.removeFromLeft (150));
    bottom.removeFromLeft (10);
    if (linkButton.isVisible() || (slot != nullptr && ModuleTypes::isCore (slot->getSpec().role)))
        linkButton.setBounds (bottom.removeFromLeft (jmin (176, bottom.getWidth() - 90)));
    cpuArea = bottom.withTrimmedLeft (8);

    knobView.setBounds (r);
    const int cols = 7;
    const int cellW = (r.getWidth() - 14) / cols;
    const int cellH = jmin (196, jmax (150, r.getHeight()));
    const int rows = (knobs.size() + cols - 1) / cols;
    knobHolder.setSize (r.getWidth() - 14, jmax (1, rows) * cellH);

    for (int i = 0; i < knobs.size(); ++i)
        knobs[i]->setBounds (Rectangle<int> ((i % cols) * cellW, (i / cols) * cellH, cellW, cellH).reduced (8, 4));
}

void BlockEditor::paint (Graphics& g)
{
    g.fillAll (Theme::bg);

    if (slot == nullptr)
        return;

    const auto& spec = slot->getSpec();
    auto t = titleArea.toFloat();
    Blocks::drawTypeTile (g, t.removeFromLeft (56.0f).withSizeKeepingCentre (56.0f, 56.0f), spec, 16.0f);
    t.removeFromLeft (14.0f);

    String title = spec.title();
    if (spec.role == ModuleRole::amp)
    {
        const auto v = slot->getVariants();
        if (isPositiveAndBelow (slot->getSelectedVariant(), v.size()))
            title = ModuleTypes::humanise (v[slot->getSelectedVariant()]);
    }
    if (slot->isPlaceholder())
        title = "NOT LOADED: " + spec.title();

    drawFittedLine (g, title, t.removeFromTop (36.0f).translated (0.0f, -2.0f), Justification::bottomLeft, Theme::display (32.0f),
                    slot->isPlaceholder() ? Theme::danger : Theme::text);

    String sub = spec.plugin.name + dot + ModuleTypes::roleTitle (spec.role);
    if (auto* n = dynamic_cast<NativeBlock*> (slot->getInner()))
        sub = spec.plugin.name + dot + n->getStatus();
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
        for (auto* m : { root })
            if (m != slot) others.add (m->getSpec().title());
        for (auto* g2 : root->getGuests())
            if (g2 != slot) others.add (g2->getSpec().title());
        sub << dot << "one instance with " << others.joinIntoString (", ");
    }
    drawFittedLine (g, sub, t, Justification::topLeft, Theme::font (16.0f, true), slot->isShared() ? Theme::shared : Theme::dim2);

    // mini chain
    for (auto& [s, r] : miniItems)
    {
        auto rf = r.toFloat();
        const bool sel = s == slot;
        g.setColour (sel ? Theme::accent.withAlpha (0.10f) : Theme::card);
        g.fillRoundedRectangle (rf, 14.0f);
        g.setColour (sel ? Theme::accent : Theme::outline2);
        g.drawRoundedRectangle (rf.reduced (sel ? 1.5f : 0.5f), 14.0f, sel ? 3.0f : 1.0f);
        auto inner = rf.reduced (8.0f, 7.0f);
        Blocks::drawTypeTile (g, inner.removeFromLeft (38.0f), s->getSpec(), 11.0f, s->isEngaged() ? 1.0f : 0.5f);
        inner.removeFromLeft (9.0f);
        drawFittedLine (g, s->getSpec().title(), inner, Justification::centredLeft, Theme::font (17.0f, true),
                        s->isEngaged() ? Theme::text : Theme::dim);
    }

    g.setColour (Theme::dim);
    g.setFont (Theme::font (15.0f, true));
    String cpu = slot->isProcessing() ? "CPU " + String (slot->getCpuLoad() * 100.0f, 1) + " %" : String ("ASLEEP");
    if (slot->isGuest())
        cpu = "SHARED INSTANCE";
    else if (slot->isShared())
        cpu << " (" << (int) slot->getGuests().size() + 1 << " blocks)";
    g.drawText (cpu, cpuArea, Justification::centredRight);

    if (knobs.isEmpty())
        drawFittedLine (g, slot->isPlaceholder() ? slot->getErrorText() : String ("No controls found - use PLUGIN WINDOW"),
                        knobView.getBounds().toFloat(), Justification::centred, Theme::font (20.0f, true), Theme::dim);
}

void BlockEditor::mouseUp (const MouseEvent& e)
{
    if (! e.mouseWasClicked())
        return;

    for (auto& [s, r] : miniItems)
        if (r.contains (e.getPosition()) && s != slot)
        {
            setSlot (s);
            return;
        }
}
