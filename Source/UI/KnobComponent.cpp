#include "UI/KnobComponent.h"

/** Slider whose right-click / long-press opens our menu instead of turning the knob. */
class KnobComponent::KnobSlider final : public Slider,
                                        private Timer
{
public:
    KnobSlider() : Slider (Slider::RotaryHorizontalVerticalDrag, Slider::NoTextBox)
    {
        setViewportIgnoreDragFlag (true);   // turning a knob must not scroll a row
    }

    std::function<void()> onMenu;

    void mouseDown (const MouseEvent& e) override
    {
        ignoring = e.mods.isPopupMenu();
        if (ignoring) { if (onMenu) onMenu(); return; }

        valueAtDown = getValue();
        moved = false;
        startTimer (650);
        Slider::mouseDown (e);
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (ignoring)
            return;

        if (e.getDistanceFromDragStart() > 6)
        {
            moved = true;
            stopTimer();
        }
        Slider::mouseDrag (e);
    }

    void mouseUp (const MouseEvent& e) override
    {
        stopTimer();
        if (! ignoring)
            Slider::mouseUp (e);
        ignoring = false;
    }

private:
    void timerCallback() override
    {
        stopTimer();
        if (moved || ! isMouseButtonDown())
            return;

        // long-press: undo any tiny movement and open the menu instead
        ignoring = true;
        setValue (valueAtDown, sendNotificationSync);
        if (onMenu) onMenu();
    }

    bool ignoring = false, moved = false;
    double valueAtDown = 0.0;
};

KnobComponent::KnobComponent (Config c) : cfg (std::move (c))
{
    if (cfg.textFor == nullptr)
        cfg.textFor = [] (double v) { return String (v, 2); };
    if (cfg.valueSize <= 0.0f)
        cfg.valueSize = cfg.labelSize;

    setViewportIgnoreDragFlag (true);

    if (! cfg.isToggle)
    {
        slider = std::make_unique<KnobSlider>();
        slider->setRange (cfg.min, cfg.max, cfg.interval);
        slider->setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
        slider->setMouseDragSensitivity (240);
        slider->setDoubleClickReturnValue (true, cfg.defaultValue);
        slider->setValue (cfg.defaultValue, dontSendNotification);
        slider->getProperties().set ("ringColour", (int64) cfg.ringColour.getARGB());

        slider->onDragStart = [this]
        {
            if (cfg.begin) cfg.begin();
            repaint();
        };

        slider->onDragEnd = [this]
        {
            applyFinal (slider->getValue());
            if (cfg.end) cfg.end();
            repaint();
        };

        slider->onValueChange = [this]
        {
            const double v = slider->getValue();
            lastValue = v;
            if (cfg.set) cfg.set (v);
            valueText = cfg.textFor (v);

            if (! slider->isMouseButtonDown())   // double-click reset, mouse wheel
                applyFinal (v);

            repaint();
        };

        slider->onMenu = [this] { showContextMenu(); };
        addAndMakeVisible (*slider);
    }

    refresh();
}

KnobComponent::~KnobComponent() = default;

bool KnobComponent::isTurning() const
{
    return slider != nullptr && slider->isMouseButtonDown();
}

void KnobComponent::applyFinal (double v)
{
    if (cfg.commit)
        cfg.commit (v);
}

void KnobComponent::refresh()
{
    if (! cfg.get || isTurning())
        return;

    const double v = cfg.get();
    if (v == lastValue)
        return;

    lastValue = v;

    if (slider != nullptr)
        slider->setValue (v, dontSendNotification);

    valueText = cfg.textFor (v);
    repaint();
}

void KnobComponent::resized()
{
    auto r = getLocalBounds();
    const int nameH = (int) std::ceil (cfg.labelSize * 1.3f);
    const int valueH = (int) std::ceil (cfg.valueSize * 1.25f);

    if (cfg.isToggle)
    {
        nameArea = r.removeFromBottom (nameH);
        toggleArea = r.withSizeKeepingCentre (jmin (r.getWidth() - 6, 64), jmin (r.getHeight() - 4, 34));
        return;
    }

    if (cfg.labelRight)
    {
        const int size = jmin (r.getHeight(), (int) (r.getWidth() * 0.45f));
        slider->setBounds (r.removeFromLeft (size).withSizeKeepingCentre (size, size));
        r.removeFromLeft (10);
        auto text = r.withSizeKeepingCentre (r.getWidth(), nameH + valueH);
        nameArea = text.removeFromTop (nameH);
        valueArea = text;
        return;
    }

    if (cfg.labelBelow)
    {
        if (cfg.valueBelow)
            valueArea = r.removeFromBottom (valueH);
        nameArea = r.removeFromBottom (nameH);
        if (! cfg.valueBelow)
            valueArea = nameArea;
        r.removeFromBottom (2);
    }
    else
    {
        nameArea = r.removeFromTop (nameH);
        valueArea = r.removeFromBottom (valueH);
    }

    const int size = jmin (r.getWidth() - 2, r.getHeight());
    slider->setBounds (r.withSizeKeepingCentre (size, size));
}

void KnobComponent::paint (Graphics& g)
{
    const auto nameFont = Theme::font (cfg.labelSize, true).withExtraKerningFactor (0.05f);
    const auto valueFont = Theme::font (cfg.valueSize, true);

    if (cfg.isToggle)
    {
        const bool on = lastValue > 0.5;
        auto r = toggleArea.toFloat();

        g.setColour (on ? cfg.ringColour : Theme::track);
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);

        const float d = r.getHeight() - 8.0f;
        auto thumb = Rectangle<float> (on ? r.getRight() - 4.0f - d : r.getX() + 4.0f, r.getY() + 4.0f, d, d);
        g.setColour (on ? Theme::inkFor (cfg.ringColour) : Theme::dim);
        g.fillEllipse (thumb);

        g.setColour (on ? cfg.valueColour : cfg.labelColour);
        g.setFont (nameFont);
        g.drawFittedText (cfg.name.toUpperCase(), nameArea, Justification::centred, 1, 0.6f);
        return;
    }

    if (cfg.labelRight)
    {
        g.setColour (cfg.labelColour);
        g.setFont (nameFont);
        g.drawFittedText (cfg.name.toUpperCase(), nameArea, Justification::bottomLeft, 1, 0.7f);
        g.setColour (cfg.valueColour);
        g.setFont (valueFont);
        g.drawFittedText (valueText, valueArea, Justification::topLeft, 1, 0.7f);
        return;
    }

    if (cfg.labelBelow)
    {
        const bool turning = isTurning();
        if (cfg.valueBelow)
        {
            g.setColour (cfg.labelColour);
            g.setFont (nameFont);
            g.drawFittedText (cfg.name.toUpperCase(), nameArea, Justification::centred, 1, 0.55f);
            g.setColour (turning ? cfg.ringColour : cfg.valueColour);
            g.setFont (valueFont);
            g.drawFittedText (valueText, valueArea, Justification::centred, 1, 0.6f);
            return;
        }

        g.setColour (turning ? cfg.valueColour : cfg.labelColour);
        g.setFont (nameFont);
        g.drawFittedText (turning ? valueText : cfg.name.toUpperCase(), nameArea, Justification::centred, 1, 0.55f);
        return;
    }

    g.setColour (cfg.labelColour);
    g.setFont (nameFont);
    g.drawFittedText (cfg.name, nameArea, Justification::centred, 1, 0.75f);
    g.setColour (cfg.valueColour);
    g.setFont (valueFont);
    g.drawFittedText (valueText, valueArea, Justification::centred, 1, 0.75f);
}

void KnobComponent::mouseDown (const MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        showContextMenu();
}

void KnobComponent::mouseUp (const MouseEvent& e)
{
    if (! cfg.isToggle || e.mods.isPopupMenu())
        return;

    if (e.mouseWasClicked() && toggleArea.expanded (6).contains (e.getPosition()))
    {
        const bool turnOn = ! (lastValue > 0.5);
        const double v = turnOn ? cfg.max : cfg.min;

        if (cfg.begin) cfg.begin();
        if (cfg.set) cfg.set (v);
        applyFinal (v);
        if (cfg.end) cfg.end();

        lastValue = std::numeric_limits<double>::quiet_NaN();
        refresh();
    }
}

void KnobComponent::showContextMenu()
{
    PopupMenu m;
    if (! cfg.isToggle)
        m.addItem (1, "Reset");
    if (cfg.onLearn)
        m.addItem (3, "MIDI learn (move an expression pedal next)");
    if (cfg.onRemove)
        m.addItem (2, "Remove");

    if (m.getNumItems() == 0)
        return;

    m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withStandardItemHeight (Theme::menuItemHeight),
                     [safe = SafePointer<KnobComponent> (this)] (int result)
    {
        if (safe == nullptr)
            return;

        if (result == 1 && safe->slider != nullptr)
            safe->slider->setValue (safe->cfg.defaultValue, sendNotificationSync);
        else if (result == 3 && safe->cfg.onLearn)
            safe->cfg.onLearn();
        else if (result == 2 && safe->cfg.onRemove)
            safe->cfg.onRemove();   // may delete this knob
    });
}
