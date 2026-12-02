#pragma once
#include "Common.h"
#include "UI/Theme.h"

/** A labelled flat ring knob (or an on/off switch) that can drive any value: a plugin parameter, a gain ...
    The owner supplies callbacks and calls refresh() from a timer to pull the current value - the knob never
    registers listeners on the plugin (those fire on the audio thread).

    Touch: drag up/down to turn, double-tap resets, long-press (or right-click) opens the menu (reset, MIDI learn). */
class KnobComponent final : public Component
{
public:
    struct Config
    {
        String name;
        double min = 0.0, max = 1.0, defaultValue = 0.0, interval = 0.0;
        bool isToggle = false;

        std::function<double()> get;                 // current value, in [min, max]
        std::function<void (double)> set;            // continuous changes while dragging
        std::function<void (double)> commit;         // final value: drag released, switch flipped, reset
        std::function<String (double)> textFor;      // display text for a value
        std::function<void()> begin, end;            // change gesture start / end
        std::function<void()> onRemove;              // optional menu entry
        std::function<void()> onLearn;               // optional: "MIDI learn (expression pedal)"

        Colour ringColour = Theme::accent;
        Colour labelColour = Theme::dim2, valueColour = Theme::text;
        float labelSize = 14.0f;                     // name
        float valueSize = 0.0f;                      // value (0 = same as name)
        bool labelBelow = false;                     // name under the knob; value shown while turning
        bool valueBelow = false;                     // with labelBelow: value always shown under the name
        bool labelRight = false;                     // knob on the left, name and value to the right
    };

    explicit KnobComponent (Config);
    ~KnobComponent() override;

    /** Pulls the current value; cheap when nothing changed. Message thread. */
    void refresh();

    void resized() override;
    void paint (Graphics&) override;
    void mouseDown (const MouseEvent&) override;
    void mouseUp (const MouseEvent&) override;

private:
    class KnobSlider;

    void showContextMenu();
    void applyFinal (double);
    bool isTurning() const;

    Config cfg;
    std::unique_ptr<KnobSlider> slider;
    String valueText;
    double lastValue = std::numeric_limits<double>::quiet_NaN();
    Rectangle<int> nameArea, valueArea, toggleArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KnobComponent)
};
