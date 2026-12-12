#pragma once
#include "Common.h"

/** Flat colours and fonts (no gradients, no glows). All sizes are logical pixels of the 1200 x 800 design surface;
    the whole UI is scaled uniformly. */
namespace Theme
{
    inline const Colour bg        { 0xff000000 };   // window: true black (OLED pixels off)
    inline const Colour panel     { 0xff0c0d11 };   // header, footer, drawers
    inline const Colour card      { 0xff14161c };   // blocks, gear
    inline const Colour control   { 0xff121419 };   // buttons, pills
    inline const Colour sunken    { 0xff000000 };   // empty cells, list wells (true black; outlined)
    inline const Colour outline   { 0xff262932 };
    inline const Colour outline2  { 0xff2a2d36 };
    inline const Colour divider   { 0xff1d1f26 };
    inline const Colour track     { 0xff262932 };   // knob / fader tracks
    inline const Colour text      { 0xffe6e8ec };
    inline const Colour text2     { 0xffd3d6dc };
    inline const Colour dim       { 0xff9a9ea8 };
    inline const Colour dim2      { 0xffa4a8b2 };
    inline const Colour faint     { 0xff5a5e69 };
    inline const Colour accent    { 0xff2ec4b6 };
    inline const Colour accentInk { 0xff7fe3d9 };   // accent text on dark
    inline const Colour onAccent  { 0xff062925 };   // dark text on accent
    inline const Colour led       { 0xffff4d42 };
    inline const Colour ledOff    { 0xff3a3d47 };
    inline const Colour warn      { 0xfff2a65a };
    inline const Colour danger    { 0xffff5d5d };
    inline const Colour laneLine  { 0xff3a3f4b };
    inline const Colour shared    { 0xffa5b4fc };   // blocks that run in one shared plugin instance

    // legacy names used by the drawers
    inline const Colour cardTop   { 0xff181a21 };

    /** Touch sizes: popup menu rows and the smallest tap target. */
    constexpr int menuItemHeight = 58;
    constexpr int minTouch = 48;

    inline Font font (float size, bool bold = false)
    {
        return Font (FontOptions (size, bold ? Font::bold : Font::plain));
    }

    /** Big display font for the preset name / tuner note. */
    inline Font display (float size)
    {
        return Font (FontOptions (size, Font::bold)).withExtraKerningFactor (-0.015f);
    }

    inline Colour categoryColour (const String& category)
    {
        if (category == "Amp/Cab")     return Colour (0xfff2a65a);
        if (category == "Instrument")  return Colour (0xffa77be8);
        return accent;
    }

    inline Colour inkFor (Colour background)
    {
        return background.getPerceivedBrightness() > 0.55f ? Colour (0xff0b0c0f) : Colour (0xfff4f4f4);
    }

    /** Flat ring knob: grey track, coloured value arc, white pointer line. */
    void drawRingKnob (Graphics&, Rectangle<float>, float pos01, Colour arc, bool enabled = true);
}

/** Dark flat look: ring knobs, flat EQ faders, flat popup menus and scroll bars. Slider property "ringColour"
    (int ARGB) sets the arc colour of a knob; vertical sliders with property "eqFader" are drawn as EQ faders
    (property "faderColour" for the fill). */
class NeuralLookAndFeel final : public LookAndFeel_V4
{
public:
    NeuralLookAndFeel() { setTheme (true); }

    void setTheme (bool dark);

    void drawRotarySlider (Graphics&, int x, int y, int width, int height, float sliderPos,
                           float rotaryStartAngle, float rotaryEndAngle, Slider&) override;

    void drawLinearSlider (Graphics&, int x, int y, int width, int height, float sliderPos, float minSliderPos,
                           float maxSliderPos, Slider::SliderStyle, Slider&) override;

    int getSliderThumbRadius (Slider&) override;

    Font getPopupMenuFont() override                     { return Theme::font (22.0f); }

    // touch: a combo box list opens as a TouchMenu (big rows, swipe to scroll); JUCE's own popup for it is parked
    // in an invisible holder and closed straight away. Big buttons and text in dialogs.
    PopupMenu::Options getOptionsForComboBoxPopupMenu (ComboBox& box, Label& label) override;
    int getAlertWindowButtonHeight() override            { return 58; }
    Font getAlertWindowTitleFont() override              { return Theme::font (26.0f, true); }
    Font getAlertWindowMessageFont() override            { return Theme::font (20.0f); }
    Font getAlertWindowFont() override                   { return Theme::font (20.0f); }
    Font getTextButtonFont (TextButton&, int buttonHeight) override { return Theme::font (jmin (22.0f, (float) buttonHeight * 0.42f), true); }
    void drawPopupMenuBackground (Graphics&, int width, int height) override;
    void drawScrollbar (Graphics&, ScrollBar&, int x, int y, int width, int height, bool isScrollbarVertical,
                        int thumbStartPosition, int thumbSize, bool isMouseOver, bool isMouseDown) override;
    int getDefaultScrollbarWidth() override              { return 16; }
    Font getComboBoxFont (ComboBox&) override            { return Theme::font (18.0f, true); }
    void drawComboBox (Graphics&, int width, int height, bool isButtonDown, int buttonX, int buttonY,
                       int buttonW, int buttonH, ComboBox&) override;

private:
    Component hiddenHolder;   // parks the PopupMenu of a combo box (see getOptionsForComboBoxPopupMenu)
};
