#pragma once
#include "Common.h"

/** A labelled rotary knob (or a toggle pill for on/off parameters) that can drive any value:
    a hosted plugin's parameter, a gain, ... The owner supplies the callbacks.

    The knob never registers listeners on the plugin (those fire on the audio thread). Instead the owner calls
    refresh() from a timer on the message thread, which pulls the current value. */
class KnobComponent final : public Component
{
public:
    struct Config
    {
        String name;
        double min = 0.0, max = 1.0, defaultValue = 0.0, interval = 0.0;
        bool isToggle = false;

        std::function<double()> get;                 // current value, in [min, max]
        std::function<void (double)> set;
        std::function<String (double)> textFor;      // display text for a value
        std::function<void()> begin, end;            // optional: change gesture start / end
        std::function<void()> onRemove;              // optional: adds "Remove from card" to the right-click menu
    };

    explicit KnobComponent (Config);
    ~KnobComponent() override;

    /** Pulls the current value; cheap when nothing changed. Message thread. */
    void refresh();

    void resized() override;
    void paint (Graphics&) override;
    void mouseUp (const MouseEvent&) override;

private:
    class KnobSlider;

    void showContextMenu();

    Config cfg;
    std::unique_ptr<KnobSlider> slider;
    String valueText;
    double lastValue = std::numeric_limits<double>::quiet_NaN();
    Rectangle<int> nameArea, valueArea, toggleArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KnobComponent)
};
