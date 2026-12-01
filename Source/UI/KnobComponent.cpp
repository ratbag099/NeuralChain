#include "UI/KnobComponent.h"
#include "UI/Theme.h"

/** Slider whose right-click opens our menu instead of starting a drag. */
class KnobComponent::KnobSlider final : public Slider
{
public:
    KnobSlider() : Slider (Slider::RotaryHorizontalVerticalDrag, Slider::NoTextBox) {}

    std::function<void()> onRightClick;

    void mouseDown (const MouseEvent& e) override
    {
        ignoring = e.mods.isPopupMenu();
        if (ignoring) { if (onRightClick) onRightClick(); return; }
        Slider::mouseDown (e);
    }

    void mouseDrag (const MouseEvent& e) override   { if (! ignoring) Slider::mouseDrag (e); }
    void mouseUp (const MouseEvent& e) override     { if (! ignoring) Slider::mouseUp (e); ignoring = false; }

private:
    bool ignoring = false;
};

KnobComponent::KnobComponent (Config c) : cfg (std::move (c))
{
    if (cfg.textFor == nullptr)
        cfg.textFor = [] (double v) { return String (v, 2); };

    valueText = cfg.textFor (cfg.defaultValue);

    if (! cfg.isToggle)
    {
        slider = std::make_unique<KnobSlider>();
        slider->setRange (cfg.min, cfg.max, cfg.interval);
        slider->setRotaryParameters (MathConstants<float>::pi * 1.2f, MathConstants<float>::pi * 2.8f, true);
        slider->setMouseDragSensitivity (220);
        slider->setDoubleClickReturnValue (true, cfg.defaultValue);
        slider->setValue (cfg.defaultValue, dontSendNotification);

        slider->onDragStart = [this] { if (cfg.begin) cfg.begin(); };
        slider->onDragEnd   = [this] { if (cfg.end) cfg.end(); };
        slider->onValueChange = [this]
        {
            const double v = slider->getValue();
            lastValue = v;
            if (cfg.set) cfg.set (v);
            valueText = cfg.textFor (v);
            repaint (valueArea);
        };
        slider->onRightClick = [this] { showContextMenu(); };
        addAndMakeVisible (*slider);
    }
}

KnobComponent::~KnobComponent() = default;   // here, where KnobSlider is a complete type

void KnobComponent::refresh()
{
    if (! cfg.get)
        return;

    if (slider != nullptr && slider->isMouseButtonDown())
        return;   // the user is turning it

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

    if (cfg.isToggle)
    {
        toggleArea = r.withSizeKeepingCentre (jmin (r.getWidth() - 8, 76), 28);
        return;
    }

    nameArea = r.removeFromTop (14);
    valueArea = r.removeFromBottom (14);

    const int size = jmin (r.getWidth() - 4, r.getHeight());
    slider->setBounds (r.withSizeKeepingCentre (size, size));
}

void KnobComponent::paint (Graphics& g)
{
    if (cfg.isToggle)
    {
        const bool on = lastValue > 0.5;
        auto r = toggleArea.toFloat();

        g.setColour (on ? Theme::accent.withAlpha (0.22f) : Colour (0xff15151b));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (on ? Theme::accent : Theme::outline);
        g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.2f);

        auto led = r.removeFromLeft (18.0f).withSizeKeepingCentre (7.0f, 7.0f);
        g.setColour (on ? Theme::accent : Colour (0xff3a3a44));
        g.fillEllipse (led);

        g.setColour (on ? Theme::text : Theme::dim);
        g.setFont (FontOptions (11.0f));
        g.drawText (cfg.name, r.reduced (2.0f, 0.0f), Justification::centredLeft, true);
        return;
    }

    g.setColour (Theme::dim);
    g.setFont (FontOptions (11.0f));
    g.drawText (cfg.name, nameArea, Justification::centred, true);

    g.setColour (Theme::text);
    g.setFont (FontOptions (11.5f));
    g.drawText (valueText, valueArea, Justification::centred, true);
}

void KnobComponent::mouseUp (const MouseEvent& e)
{
    if (! cfg.isToggle)
        return;

    if (e.mods.isPopupMenu())
    {
        showContextMenu();
        return;
    }

    if (e.mouseWasClicked() && toggleArea.contains (e.getPosition()) && cfg.set)
    {
        const bool turnOn = ! (lastValue > 0.5);
        if (cfg.begin) cfg.begin();
        cfg.set (turnOn ? cfg.max : cfg.min);
        if (cfg.end) cfg.end();
        lastValue = std::numeric_limits<double>::quiet_NaN();   // force a re-read on the next refresh
        refresh();
    }
}

void KnobComponent::showContextMenu()
{
    PopupMenu m;
    m.addItem (1, "Reset to default");
    if (cfg.onRemove)
        m.addItem (2, "Remove from card");

    m.showMenuAsync (PopupMenu::Options(), [safe = SafePointer<KnobComponent> (this)] (int result)
    {
        if (safe == nullptr)
            return;

        if (result == 1)
        {
            if (safe->cfg.begin) safe->cfg.begin();
            if (safe->cfg.set) safe->cfg.set (safe->cfg.defaultValue);
            if (safe->cfg.end) safe->cfg.end();
            safe->lastValue = std::numeric_limits<double>::quiet_NaN();
            safe->refresh();
        }
        else if (result == 2 && safe->cfg.onRemove)
        {
            safe->cfg.onRemove();   // may delete this knob
        }
    });
}
