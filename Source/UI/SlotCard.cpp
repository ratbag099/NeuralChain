#include "UI/SlotCard.h"
#include "UI/ParamText.h"
#include "UI/PluginHelpers.h"
#include "UI/Theme.h"

namespace
{
    constexpr int pad = 14;
    constexpr int knobCols = 4;
    constexpr int knobCellW = (SlotCard::cardWidth - 2 * pad) / knobCols;   // 86
    constexpr int knobCellH = 100;
    constexpr int gridTop = 84;
    constexpr int footerH = 70;
}

//==============================================================================
/** Round power switch; lit = the slot is active (not bypassed). */
class SlotCard::PowerButton final : public Button
{
public:
    PowerButton() : Button ("power")
    {
        setClickingTogglesState (true);
        setTooltip ("Bypass / activate this slot");
    }

    void paintButton (Graphics& g, bool over, bool) override
    {
        auto r = getLocalBounds().toFloat().reduced (2.0f);
        const bool active = getToggleState();

        g.setColour (active ? Theme::accent.withAlpha (over ? 0.28f : 0.18f) : Colour (over ? 0xff20202a : 0xff17171d));
        g.fillEllipse (r);
        g.setColour (active ? Theme::accent : Theme::dim);
        g.drawEllipse (r.reduced (0.5f), 1.5f);

        const auto c = r.getCentre();
        const float rad = r.getWidth() * 0.27f;
        Path p;
        p.addCentredArc (c.x, c.y, rad, rad, 0.0f, 0.65f, MathConstants<float>::twoPi - 0.65f, true);
        p.startNewSubPath (c.x, c.y - rad * 1.2f);
        p.lineTo (c.x, c.y - rad * 0.15f);
        g.strokePath (p, PathStrokeType (1.9f, PathStrokeType::curved, PathStrokeType::rounded));
    }
};

/** Lets the card select itself when a child (knob, button) is clicked, without taking over the child's events. */
struct SlotCard::ChildMouseSpy final : public MouseListener
{
    explicit ChildMouseSpy (SlotCard& o) : owner (o) {}

    void mouseDown (const MouseEvent&) override
    {
        if (owner.onSelect)
            owner.onSelect (&owner);
    }

    SlotCard& owner;
};

//==============================================================================
SlotCard::SlotCard (ChainEngine& e, SlotProcessor* s) : engine (e), slot (s)
{
    spy = std::make_unique<ChildMouseSpy> (*this);
    addMouseListener (spy.get(), true);

    powerButton = std::make_unique<PowerButton>();
    powerButton->setToggleState (! slot->isBypassed(), dontSendNotification);
    powerButton->onClick = [this]
    {
        slot->setBypassed (! powerButton->getToggleState());
        repaint();
    };
    addAndMakeVisible (*powerButton);

    guiButton.setTooltip ("Open the plugin's own window");
    guiButton.onClick = [this] { if (onOpenEditor) onOpenEditor (slot); };
    guiButton.setEnabled (! slot->isPlaceholder());

    knobsButton.setTooltip ("Choose which parameters are shown as knobs on this card");
    knobsButton.onClick = [this] { togglePicker(); };
    knobsButton.setEnabled (! slot->isPlaceholder());

    dupButton.setTooltip ("Duplicate this slot (including its settings)");
    dupButton.onClick = [this]
    {
        const int index = engine.indexOfSlot (slot);
        MessageManager::callAsync ([&e = engine, index] { e.duplicateSlot (index); });
    };

    removeButton.setTooltip ("Remove this slot");
    removeButton.onClick = [this]
    {
        const int index = engine.indexOfSlot (slot);
        MessageManager::callAsync ([&e = engine, index] { e.removeSlot (index); });   // deletes this card, so not from inside its own callback
    };

    for (auto* b : { &guiButton, &knobsButton, &dupButton, &removeButton })
        addAndMakeVisible (*b);

    // Footer gain knobs
    {
        KnobComponent::Config c;
        c.name = "IN";
        c.min = -24.0; c.max = 24.0; c.defaultValue = 0.0; c.interval = 0.1;
        c.get = [this] { return (double) slot->getInputGainDb(); };
        c.set = [this] (double v) { slot->setInputGainDb ((float) v); };
        c.textFor = [] (double v) { return String (v, 1) + " dB"; };
        inKnob = std::make_unique<KnobComponent> (c);

        c.name = "OUT";
        c.get = [this] { return (double) slot->getOutputGainDb(); };
        c.set = [this] (double v) { slot->setOutputGainDb ((float) v); };
        outKnob = std::make_unique<KnobComponent> (c);

        addAndMakeVisible (*inKnob);
        addAndMakeVisible (*outKnob);
    }

    rebuildKnobs();
    setSize (cardWidth, cardHeight);
    startTimerHz (20);
}

SlotCard::~SlotCard()
{
    stopTimer();
    removeMouseListener (spy.get());
    picker.reset();
}

void SlotCard::setSelected (bool s)
{
    if (selected != s)
    {
        selected = s;
        repaint();
    }
}

//==============================================================================
void SlotCard::rebuildKnobs()
{
    knobs.clear();

    if (auto* inner = slot->getInner())
    {
        const auto& params = inner->getParameters();

        for (int index : slot->getCardParams())
        {
            if (! isPositiveAndBelow (index, params.size()))
                continue;

            auto* p = params[index];

            KnobComponent::Config c;
            c.name = p->getName (40);
            c.defaultValue = p->getDefaultValue();

            const int steps = p->getNumSteps();
            c.isToggle = p->isBoolean() || (p->isDiscrete() && steps == 2);
            if (p->isDiscrete() && steps > 2 && steps < 400)
                c.interval = 1.0 / (double) (steps - 1);

            c.get = [p] { return (double) p->getValue(); };
            c.set = [p] (double v) { p->setValueNotifyingHost ((float) v); };
            c.begin = [p] { p->beginChangeGesture(); };
            c.end = [p] { p->endChangeGesture(); };
            c.textFor = [p] (double v) { return ParamText::format (*p, (float) v); };
            c.onRemove = [safe = SafePointer<SlotCard> (this), index]
            {
                MessageManager::callAsync ([safe, index]
                {
                    if (safe == nullptr)
                        return;

                    auto cards = safe->slot->getCardParams();
                    cards.erase (std::remove (cards.begin(), cards.end(), index), cards.end());
                    safe->slot->setCardParams (std::move (cards));
                    safe->rebuildKnobs();
                });
            };

            auto* k = knobs.add (new KnobComponent (c));
            addAndMakeVisible (k);
        }
    }

    layoutKnobs();
    repaint();
}

void SlotCard::layoutKnobs()
{
    for (int i = 0; i < knobs.size(); ++i)
    {
        const int col = i % knobCols, row = i / knobCols;
        knobs[i]->setBounds (pad + col * knobCellW, gridTop + row * knobCellH, knobCellW, knobCellH);
    }
}

void SlotCard::togglePicker()
{
    if (picker != nullptr)
    {
        picker->toFront (true);
        return;
    }

    picker = std::make_unique<KnobPickerWindow> (*slot,
        [safe = SafePointer<SlotCard> (this)] { if (safe != nullptr) safe->rebuildKnobs(); },
        [safe = SafePointer<SlotCard> (this)]
        {
            MessageManager::callAsync ([safe] { if (safe != nullptr) safe->picker.reset(); });
        });
}

//==============================================================================
void SlotCard::resized()
{
    auto r = getLocalBounds();

    powerButton->setBounds (pad, 12, 28, 28);
    removeButton.setBounds (r.getRight() - pad - 24, 12, 24, 24);

    auto buttons = Rectangle<int> (pad, 50, r.getWidth() - 2 * pad, 24);
    guiButton.setBounds (buttons.removeFromLeft (52));
    buttons.removeFromLeft (6);
    knobsButton.setBounds (buttons.removeFromLeft (64));
    buttons.removeFromLeft (6);
    dupButton.setBounds (buttons.removeFromLeft (48));

    layoutKnobs();

    const int footerTop = r.getHeight() - footerH;
    inKnob->setBounds (pad, footerTop + 4, 84, footerH - 8);
    outKnob->setBounds (pad + 88, footerTop + 4, 84, footerH - 8);
}

void SlotCard::paint (Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    const auto& desc = slot->getDescription();
    const auto category = PluginHelpers::categoryOf (desc);

    g.setGradientFill (ColourGradient (Theme::cardTop, 0.0f, 0.0f, Theme::card, 0.0f, (float) getHeight(), false));
    g.fillRoundedRectangle (r, 10.0f);

    // category stripe along the top edge
    {
        Graphics::ScopedSaveState state (g);
        Path clip;
        clip.addRoundedRectangle (r, 10.0f);
        g.reduceClipRegion (clip);
        g.setColour (Theme::categoryColour (category).withAlpha (slot->isBypassed() ? 0.35f : 0.95f));
        g.fillRect (r.withHeight (4.0f));
    }

    g.setColour (dropHighlight ? Colours::white.withAlpha (0.8f) : (selected ? Theme::accent : Theme::outline));
    g.drawRoundedRectangle (r, 10.0f, (selected || dropHighlight) ? 2.0f : 1.0f);

    // title
    auto title = Rectangle<int> (pad + 38, 10, getWidth() - 2 * pad - 38 - 30, 20);
    g.setColour (slot->isPlaceholder() ? Theme::warn : Theme::text);
    g.setFont (FontOptions (16.0f, Font::bold));
    g.drawText ((slot->isPlaceholder() ? "[not loaded] " : "") + desc.name, title, Justification::centredLeft, true);

    g.setColour (Theme::dim);
    g.setFont (FontOptions (11.5f));
    g.drawText (desc.manufacturerName + "  -  " + category, title.translated (0, 20).withHeight (16), Justification::centredLeft, true);

    // placeholder message instead of knobs
    if (slot->isPlaceholder())
    {
        g.setColour (Theme::warn);
        g.setFont (FontOptions (13.0f));
        g.drawFittedText (slot->getErrorText() + "\n\nThe slot is kept (and saved) so nothing is lost. "
                          "Install or authorise the plugin and reopen the chain.",
                          Rectangle<int> (pad, gridTop, getWidth() - 2 * pad, 200), Justification::topLeft, 10);
    }
    else if (knobs.isEmpty())
    {
        g.setColour (Theme::dim);
        g.setFont (FontOptions (13.0f));
        g.drawFittedText ("No knobs chosen.\nClick \"Knobs\" to pick parameters to control from here.",
                          Rectangle<int> (pad, gridTop + 30, getWidth() - 2 * pad, 80), Justification::centred, 3);
    }

    // footer
    const int footerTop = getHeight() - footerH;
    g.setColour (Theme::outline);
    g.drawHorizontalLine (footerTop, (float) pad, (float) (getWidth() - pad));

    const int rx = pad + 2 * 88 + 8;
    const int rw = getWidth() - pad - rx;

    g.setColour (slot->isPlaceholder() ? Theme::warn : Theme::dim);
    g.setFont (FontOptions (11.5f));
    g.drawText (statusText, rx, footerTop + 8, rw, 16, Justification::centredLeft, true);

    // stereo output meter
    const float levels[2] = { levelL, levelR };
    for (int i = 0; i < 2; ++i)
    {
        auto bar = Rectangle<float> ((float) rx, (float) (footerTop + 34 + i * 10), (float) rw, 6.0f);
        g.setColour (Colour (0xff0a0a0d));
        g.fillRoundedRectangle (bar, 3.0f);

        const float db = Decibels::gainToDecibels (levels[i], -60.0f);
        const float frac = jlimit (0.0f, 1.0f, jmap (db, -60.0f, 0.0f, 0.0f, 1.0f));   // above 0 dBFS: full, not past the track
        if (frac > 0.0f)
        {
            g.setColour (db > -1.0f ? Theme::danger : (db > -9.0f ? Theme::warn : Theme::accent));
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * frac), 3.0f);
        }
    }

    g.setColour (Theme::dim);
    g.setFont (FontOptions (10.0f));
    g.drawText ("OUT LEVEL", rx, footerTop + 54, rw, 12, Justification::centredLeft);
}

void SlotCard::paintOverChildren (Graphics& g)
{
    if (slot->isBypassed())
    {
        g.setColour (Colours::black.withAlpha (0.42f));
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f).withTrimmedTop (80.0f), 10.0f);

        g.setColour (Theme::dim);
        g.setFont (FontOptions (13.0f, Font::bold));
        g.drawText ("BYPASSED", 0, gridTop + 6, getWidth(), 20, Justification::centred);
    }
}

//==============================================================================
void SlotCard::timerCallback()
{
    for (auto* k : knobs)
        k->refresh();

    levelL = jmax (slot->takeOutputPeak (0), levelL * 0.86f);
    levelR = jmax (slot->takeOutputPeak (1), levelR * 0.86f);

    if (++tickCount % 5 == 0)
    {
        String text;

        if (slot->isPlaceholder())
        {
            text = "not loaded";
        }
        else
        {
            const double sr = jmax (1.0, engine.getSampleRate());
            const int lat = slot->getLatencySamples();
            text = String::formatted ("CPU %.1f%%  |  latency %.1f ms", slot->getCpuLoad() * 100.0f, 1000.0 * lat / sr);
        }

        statusText = text;
        powerButton->setToggleState (! slot->isBypassed(), dontSendNotification);
    }

    const int footerTop = getHeight() - footerH;
    repaint (pad + 2 * 88 + 8, footerTop + 1, getWidth(), footerH);
}

void SlotCard::mouseDown (const MouseEvent&)
{
    if (onSelect)
        onSelect (this);
}

void SlotCard::mouseDrag (const MouseEvent& e)
{
    if (e.originalComponent != this || e.getDistanceFromDragStart() < 8)
        return;

    if (auto* container = DragAndDropContainer::findParentDragContainerFor (this))
        if (! container->isDragAndDropActive())
            container->startDragging ("slot:" + String (engine.indexOfSlot (slot)), this,
                                      ScaledImage (createComponentSnapshot (getLocalBounds(), true, 0.5f), 0.5), false);
}

bool SlotCard::isInterestedInDragSource (const SourceDetails& d)
{
    return d.description.toString().startsWith ("slot:");
}

void SlotCard::itemDropped (const SourceDetails& d)
{
    dropHighlight = false;
    repaint();

    const int from = d.description.toString().fromFirstOccurrenceOf ("slot:", false, false).getIntValue();
    const int to = engine.indexOfSlot (slot);

    MessageManager::callAsync ([&e = engine, from, to] { e.moveSlot (from, to); });
}
