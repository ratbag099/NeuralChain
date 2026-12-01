#pragma once
#include "Common.h"

/** Colours shared by the custom-painted parts of the UI (chain cards, knobs, meters). */
namespace Theme
{
    inline const Colour bg      { 0xff050507 };   // window background
    inline const Colour panel   { 0xff0b0b0f };   // lists and side panels
    inline const Colour card    { 0xff111116 };   // chain cards
    inline const Colour cardTop { 0xff181820 };
    inline const Colour outline { 0xff22222a };
    inline const Colour text    { 0xffdcdee3 };
    inline const Colour dim     { 0xff878a94 };
    inline const Colour accent  { 0xff2ec4b6 };
    inline const Colour warn    { 0xffffa94d };
    inline const Colour danger  { 0xffff5d5d };

    inline Colour categoryColour (const String& category)
    {
        if (category == "Amp/Cab")     return Colour (0xffe76f51);
        if (category == "Instrument")  return Colour (0xff9b7bff);
        return accent;
    }
}

/** Near-black dark theme (default) and the stock light theme, plus a custom rotary-knob look. */
class NeuralLookAndFeel final : public LookAndFeel_V4
{
public:
    NeuralLookAndFeel() { setTheme (true); }

    void setTheme (bool dark);

    void drawRotarySlider (Graphics&, int x, int y, int width, int height, float sliderPos,
                           float rotaryStartAngle, float rotaryEndAngle, Slider&) override;
};
