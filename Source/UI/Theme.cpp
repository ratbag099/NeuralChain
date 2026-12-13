#include "UI/Theme.h"
#include "UI/TouchMenu.h"

void Theme::drawRingKnob (Graphics& g, Rectangle<float> bounds, float pos, Colour arc, bool enabled)
{
    const float size = jmin (bounds.getWidth(), bounds.getHeight());
    const auto centre = bounds.getCentre();
    const float stroke = jmax (2.5f, size * 0.088f);
    const float r = size * 0.5f - stroke * 0.5f - 1.0f;
    const float start = MathConstants<float>::pi * 1.25f, end = MathConstants<float>::pi * 2.75f;
    const float angle = start + jlimit (0.0f, 1.0f, pos) * (end - start);
    const PathStrokeType st (stroke, PathStrokeType::curved, PathStrokeType::rounded);

    Path track;
    track.addCentredArc (centre.x, centre.y, r, r, 0.0f, start, end, true);
    g.setColour (Theme::track);
    g.strokePath (track, st);

    if (pos > 0.002f)
    {
        Path value;
        value.addCentredArc (centre.x, centre.y, r, r, 0.0f, start, angle, true);
        g.setColour (enabled ? arc : arc.withAlpha (0.35f));
        g.strokePath (value, st);
    }

    // pointer from near the centre to just inside the ring
    const float inner = r * 0.2f, outer = r - stroke * 1.4f;
    const Point<float> dir (std::sin (angle), -std::cos (angle));
    g.setColour (enabled ? Theme::text : Theme::faint);
    g.drawLine (Line<float> (centre + dir * inner, centre + dir * outer), jmax (2.0f, stroke * 0.75f));
}

void NeuralLookAndFeel::setTheme (bool)
{
    //                                  window     widget          menu           outline          text
    setColourScheme (ColourScheme (Theme::bg, Theme::control, Theme::panel, Theme::outline, Theme::text,
                                   Theme::outline, Colours::white, Theme::accent.darker (0.3f), Theme::text));

    setColour (ResizableWindow::backgroundColourId,    Theme::bg);
    setColour (ListBox::backgroundColourId,            Theme::panel);
    setColour (ListBox::outlineColourId,               Theme::outline);
    setColour (TextEditor::backgroundColourId,         Theme::control);
    setColour (TextEditor::outlineColourId,            Theme::outline);
    setColour (TextEditor::focusedOutlineColourId,     Theme::accent);
    setColour (TextEditor::highlightColourId,          Theme::accent.withAlpha (0.35f));
    setColour (TextEditor::textColourId,               Theme::text);
    setColour (CaretComponent::caretColourId,          Theme::accent);
    setColour (ComboBox::backgroundColourId,           Theme::control);
    setColour (ComboBox::outlineColourId,              Theme::outline);
    setColour (ComboBox::textColourId,                 Theme::text);
    setColour (ComboBox::arrowColourId,                Theme::dim);
    setColour (PopupMenu::backgroundColourId,          Theme::panel);
    setColour (PopupMenu::textColourId,                Theme::text);
    setColour (PopupMenu::highlightedBackgroundColourId, Theme::accent.withAlpha (0.25f));
    setColour (PopupMenu::highlightedTextColourId,     Colours::white);
    setColour (ScrollBar::thumbColourId,               Theme::outline);
    setColour (TextButton::buttonColourId,             Theme::control);
    setColour (TextButton::buttonOnColourId,           Theme::accent.withAlpha (0.3f));
    setColour (TextButton::textColourOffId,            Theme::text);
    setColour (Label::textColourId,                    Theme::text);
    setColour (Slider::backgroundColourId,             Theme::track);
    setColour (Slider::trackColourId,                  Theme::accent);
    setColour (Slider::thumbColourId,                  Theme::text);
    setColour (Slider::rotarySliderFillColourId,       Theme::accent);
    setColour (Slider::rotarySliderOutlineColourId,    Theme::track);
    setColour (ToggleButton::tickColourId,             Theme::accent);
    setColour (ToggleButton::textColourId,             Theme::text);
    setColour (TableHeaderComponent::backgroundColourId, Theme::panel);
    setColour (TableHeaderComponent::textColourId,     Theme::dim);
    setColour (ProgressBar::foregroundColourId,        Theme::accent);
    setColour (ProgressBar::backgroundColourId,        Theme::control);
    setColour (TreeView::backgroundColourId,           Theme::panel);
    setColour (GroupComponent::outlineColourId,        Theme::outline);
    setColour (GroupComponent::textColourId,           Theme::dim);
}

void NeuralLookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int width, int height, float sliderPos,
                                          float, float, Slider& slider)
{
    auto bounds = Rectangle<int> (x, y, width, height).toFloat().reduced (1.0f);
    const auto prop = slider.getProperties()["ringColour"];
    const Colour arc = prop.isVoid() ? Theme::accent : Colour ((uint32) (int64) prop);
    Theme::drawRingKnob (g, bounds, sliderPos, arc, slider.isEnabled());
}

void NeuralLookAndFeel::drawLinearSlider (Graphics& g, int x, int y, int width, int height, float sliderPos,
                                          float minSliderPos, float maxSliderPos, Slider::SliderStyle style, Slider& slider)
{
    const auto area = Rectangle<int> (x, y, width, height).toFloat();

    if (! (bool) slider.getProperties()["eqFader"] || style != Slider::LinearVertical)
    {
        // flat horizontal / vertical bar
        const bool vertical = style == Slider::LinearVertical;
        auto trackR = vertical ? Rectangle<float> (area.getCentreX() - 3.0f, area.getY(), 6.0f, area.getHeight())
                               : Rectangle<float> (area.getX(), area.getCentreY() - 3.0f, area.getWidth(), 6.0f);
        g.setColour (Theme::track);
        g.fillRoundedRectangle (trackR, 3.0f);

        g.setColour (Theme::accent);
        if (vertical)
            g.fillRoundedRectangle (trackR.withTop (sliderPos), 3.0f);
        else
            g.fillRoundedRectangle (trackR.withRight (sliderPos), 3.0f);

        const float d = 22.0f;
        g.setColour (Theme::text);
        g.fillEllipse (vertical ? Rectangle<float> (area.getCentreX() - d * 0.5f, sliderPos - d * 0.5f, d, d)
                                : Rectangle<float> (sliderPos - d * 0.5f, area.getCentreY() - d * 0.5f, d, d));
        ignoreUnused (minSliderPos, maxSliderPos);
        return;
    }

    const float cx = area.getCentreX();
    const float mid = area.getY() + area.getHeight() * 0.5f;
    const auto fillProp = slider.getProperties()["faderColour"];
    const Colour fill = fillProp.isVoid() ? Colour (0xff9fb1c9) : Colour ((uint32) (int64) fillProp);

    if ((bool) slider.getProperties()["bigFader"])
    {
        // touch size (gear view EQ): 8 px track, 60 x 40 handle
        g.setColour (Theme::track);
        g.fillRoundedRectangle (Rectangle<float> (cx - 4.0f, area.getY(), 8.0f, area.getHeight()), 4.0f);
        g.setColour (fill);
        g.fillRect (Rectangle<float> (cx - 4.0f, jmin (mid, sliderPos), 8.0f, std::abs (sliderPos - mid)));
        auto handle = Rectangle<float> (60.0f, 40.0f).withCentre ({ cx, sliderPos });
        g.setColour (Theme::text);
        g.fillRoundedRectangle (handle, 12.0f);
        g.setColour (fill);
        g.drawRoundedRectangle (handle.reduced (1.5f), 12.0f, 3.0f);
        ignoreUnused (minSliderPos, maxSliderPos);
        return;
    }

    g.setColour (Theme::track);
    g.fillRoundedRectangle (Rectangle<float> (cx - 2.5f, area.getY(), 5.0f, area.getHeight()), 2.5f);
    g.setColour (Theme::laneLine);
    g.fillRect (Rectangle<float> (cx - 10.0f, mid - 1.0f, 20.0f, 2.0f));
    g.setColour (fill);
    g.fillRoundedRectangle (Rectangle<float> (cx - 2.5f, jmin (mid, sliderPos), 5.0f, std::abs (sliderPos - mid)), 2.5f);
    g.setColour (Theme::text);
    g.fillRoundedRectangle (Rectangle<float> (cx - 13.0f, sliderPos - 7.0f, 26.0f, 14.0f), 4.0f);
}

int NeuralLookAndFeel::getSliderThumbRadius (Slider& slider)
{
    if ((bool) slider.getProperties()["bigFader"])
        return 20;
    if ((bool) slider.getProperties()["eqFader"])
        return 8;
    return 11;
}

void NeuralLookAndFeel::drawPopupMenuBackground (Graphics& g, int width, int height)
{
    g.fillAll (Theme::panel);
    g.setColour (Theme::outline);
    g.drawRect (0, 0, width, height, 1);
}

void NeuralLookAndFeel::drawScrollbar (Graphics& g, ScrollBar&, int x, int y, int width, int height, bool vertical,
                                       int thumbStart, int thumbSize, bool, bool)
{
    auto thumb = vertical ? Rectangle<int> (x + 3, thumbStart, width - 6, thumbSize)
                          : Rectangle<int> (thumbStart, y + 3, thumbSize, height - 6);
    g.setColour (Theme::outline);
    g.fillRoundedRectangle (thumb.toFloat(), 3.0f);
}

void NeuralLookAndFeel::drawComboBox (Graphics& g, int width, int height, bool, int, int, int, int, ComboBox& box)
{
    auto r = Rectangle<int> (0, 0, width, height).toFloat().reduced (0.5f);
    g.setColour (Theme::control);
    g.fillRoundedRectangle (r, 10.0f);
    g.setColour (box.hasKeyboardFocus (false) ? Theme::accent : Theme::outline);
    g.drawRoundedRectangle (r, 10.0f, 1.0f);

    Path arrow;
    const float ax = (float) width - 22.0f, ay = (float) height * 0.5f;
    arrow.startNewSubPath (ax - 6.0f, ay - 3.0f);
    arrow.lineTo (ax, ay + 3.0f);
    arrow.lineTo (ax + 6.0f, ay - 3.0f);
    g.setColour (Theme::dim);
    g.strokePath (arrow, PathStrokeType (2.2f, PathStrokeType::curved, PathStrokeType::rounded));
}

//==============================================================================
PopupMenu::Options NeuralLookAndFeel::getOptionsForComboBoxPopupMenu (ComboBox& box, Label& label)
{
    // an invisible parent: the PopupMenu ComboBox is about to open never reaches the screen
    hiddenHolder.setVisible (false);
    hiddenHolder.setSize (2000, 2000);

    MessageManager::callAsync ([safe = Component::SafePointer<ComboBox> (&box)]
    {
        PopupMenu::dismissAllActiveMenus();   // closes the parked one (ComboBox gets "no change")
        if (safe != nullptr)
            TouchMenu::showForComboBox (*safe);
    });

    return LookAndFeel_V4::getOptionsForComboBoxPopupMenu (box, label)
               .withStandardItemHeight (Theme::menuItemHeight)
               .withParentComponent (&hiddenHolder);
}
