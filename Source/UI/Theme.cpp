#include "UI/Theme.h"

void NeuralLookAndFeel::setTheme (bool dark)
{
    if (! dark)
    {
        setColourScheme (getLightColourScheme());
        return;
    }

    //                                  window        widget        menu          outline       text          fill          hi-text        hi-fill       menu text
    setColourScheme (ColourScheme (Theme::bg, Colour (0xff13131a), Colour (0xff0e0e13), Theme::outline, Theme::text,
                                   Colour (0xff2a2a33), Colours::white, Theme::accent.darker (0.25f), Theme::text));

    setColour (ListBox::backgroundColourId,            Theme::panel);
    setColour (ListBox::outlineColourId,               Theme::outline);
    setColour (TextEditor::backgroundColourId,         Colour (0xff0a0a0e));
    setColour (TextEditor::outlineColourId,            Theme::outline);
    setColour (TextEditor::focusedOutlineColourId,     Theme::accent.withAlpha (0.7f));
    setColour (TextEditor::highlightColourId,          Theme::accent.withAlpha (0.35f));
    setColour (ComboBox::backgroundColourId,           Colour (0xff0e0e13));
    setColour (ComboBox::outlineColourId,              Theme::outline);
    setColour (PopupMenu::backgroundColourId,          Colour (0xff0b0b0f));
    setColour (PopupMenu::highlightedBackgroundColourId, Theme::accent.darker (0.3f));
    setColour (ScrollBar::thumbColourId,               Colour (0xff2c2c36));
    setColour (TextButton::buttonColourId,             Colour (0xff17171e));
    setColour (TextButton::buttonOnColourId,           Theme::accent.darker (0.3f));
    setColour (TextButton::textColourOffId,            Theme::text);
    setColour (Slider::backgroundColourId,             Colour (0xff1b1b22));
    setColour (Slider::trackColourId,                  Theme::accent.withAlpha (0.85f));
    setColour (Slider::thumbColourId,                  Theme::accent);
    setColour (Slider::rotarySliderFillColourId,       Theme::accent);
    setColour (Slider::rotarySliderOutlineColourId,    Colour (0xff24242d));
    setColour (ToggleButton::tickColourId,             Theme::accent);
    setColour (TableHeaderComponent::backgroundColourId, Colour (0xff0e0e13));
    setColour (TableHeaderComponent::textColourId,     Theme::dim);
    setColour (ProgressBar::foregroundColourId,        Theme::accent);
    setColour (ProgressBar::backgroundColourId,        Colour (0xff15151b));
}

void NeuralLookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int width, int height, float sliderPos,
                                          float startAngle, float endAngle, Slider& slider)
{
    auto bounds = Rectangle<int> (x, y, width, height).toFloat().reduced (3.0f);
    const float radius = jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float angle = startAngle + sliderPos * (endAngle - startAngle);
    const bool enabled = slider.isEnabled();

    const float arcWidth = jmax (2.5f, radius * 0.11f);
    const float arcRadius = radius - arcWidth * 0.5f;
    const PathStrokeType stroke (arcWidth, PathStrokeType::curved, PathStrokeType::rounded);

    Path track;
    track.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
    g.setColour (slider.findColour (Slider::rotarySliderOutlineColourId));
    g.strokePath (track, stroke);

    if (sliderPos > 0.001f)
    {
        Path value;
        value.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, angle, true);

        const auto fill = slider.findColour (Slider::rotarySliderFillColourId);
        g.setColour (fill.withAlpha (enabled ? 0.22f : 0.08f));
        g.strokePath (value, PathStrokeType (arcWidth + 3.0f, PathStrokeType::curved, PathStrokeType::rounded));   // soft glow
        g.setColour (enabled ? fill : fill.withAlpha (0.4f));
        g.strokePath (value, stroke);
    }

    // Knob body
    const float bodyRadius = radius - arcWidth - 3.0f;
    if (bodyRadius > 4.0f)
    {
        g.setGradientFill (ColourGradient (Colour (0xff30303a), centre.x, centre.y - bodyRadius,
                                           Colour (0xff0e0e12), centre.x, centre.y + bodyRadius, false));
        g.fillEllipse (centre.x - bodyRadius, centre.y - bodyRadius, bodyRadius * 2.0f, bodyRadius * 2.0f);

        g.setColour (Colour (0xff3a3a46));
        g.drawEllipse (centre.x - bodyRadius, centre.y - bodyRadius, bodyRadius * 2.0f, bodyRadius * 2.0f, 1.0f);

        Path pointer;
        const float pw = jmax (2.0f, bodyRadius * 0.12f);
        pointer.addRoundedRectangle (-pw * 0.5f, -bodyRadius + 2.5f, pw, bodyRadius * 0.46f, pw * 0.5f);
        pointer.applyTransform (AffineTransform::rotation (angle).translated (centre.x, centre.y));

        g.setColour (enabled ? slider.findColour (Slider::rotarySliderFillColourId).brighter (0.3f) : Colour (0xff555560));
        g.fillPath (pointer);
    }
}
