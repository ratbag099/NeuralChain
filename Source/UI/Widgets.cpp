#include "UI/Widgets.h"

namespace
{
    Path svg (const char* d)
    {
        return Drawable::parseSVGPath (d);
    }
}

const Path& Icons::get (Kind k)
{
    static const std::array<Path, 11> paths {
        svg ("M4 7h16M4 12h16M4 17h16"),                         // menu
        svg ("M15 5l-7 7 7 7"),                                   // left
        svg ("M9 5l7 7-7 7"),                                     // right
        svg ("M12 5v14M5 12h14"),                                 // plus
        svg ("M12 3v8M7 6.5a7 7 0 1 0 10 0"),                     // power
        svg ("M4 9V4h5M15 4h5v5M20 15v5h-5M9 20H4v-5"),           // fullscreen
        svg ("M10 17a7 7 0 1 0 0-14a7 7 0 0 0 0 14zM15 15l5 5"),  // search
        svg ("M6 6l12 12M18 6L6 18"),                             // close
        svg ("M12 3v4M4.5 8.5l2.8 2.8M19.5 8.5l-2.8 2.8M12 21a6 6 0 1 0 0-12a6 6 0 0 0 0 12zM12 15l3-3"),   // tuner
        svg ("M15 5l-7 7 7 7"),                                   // back
        svg ("M3 9h4l5-4v14l-5-4H3zM16 9l5 6M21 9l-5 6")          // mute (speaker with a cross)
    };
    return paths[(size_t) k];
}

const Path& Icons::forType (const String& type)
{
    static const std::map<String, Path> paths {
        { "compressor", svg ("M3 12h4l2-6 3 12 3-12 2 6h4") },
        { "drive",      svg ("M13 3L5 14h6l-1 7 8-11h-6z") },
        { "distortion", svg ("M3 15l4-8 4 10 4-10 4 8 2-3") },
        { "fuzz",       svg ("M4 12c2-6 4 6 6 0s4 6 6 0 3 4 4 2M4 18h16") },
        { "boost",      svg ("M12 20V4M5 11l7-7 7 7M5 20h14") },
        { "amp",        svg ("M3 6h18v12H3zM3 13h18M7 9.5h.01M11 9.5h.01M15 9.5h.01") },
        { "cab",        svg ("M4 3h16v18H4zM9 8.5a3 3 0 1 0 6 0a3 3 0 1 0 -6 0M9 16a3 3 0 1 0 6 0a3 3 0 1 0 -6 0") },
        { "eq",         svg ("M6 4v16M12 4v16M18 4v16M4 9h4M10 15h4M16 7h4") },
        { "delay",      svg ("M3 9h5v6H3zM11 10h4v4h-4zM18 11h3v2h-3z") },
        { "reverb",     svg ("M4 18c3-9 13-9 16 0M7 18c2-5 8-5 10 0M10 18c1-2 3-2 4 0") },
        { "chorus",     svg ("M3 12c3-6 6 6 9 0s6 6 9 0") },
        { "flanger",    svg ("M3 9c3-4 6 4 9 0s6 4 9 0M3 15c3-4 6 4 9 0s6 4 9 0") },
        { "phaser",     svg ("M3 12c2-7 5-7 7 0s5 7 7 0M19 6v12") },
        { "tremolo",    svg ("M3 12h3l2-5 2 10 2-10 2 10 2-10 2 5h3") },
        { "wah",        svg ("M4 18l8-12 8 12zM9 14h6") },
        { "octaver",    svg ("M12 20V4M6 10l6-6 6 6M6 20h12") },
        { "pitch",      svg ("M12 20V4M6 10l6-6 6 6") },
        { "volume",     svg ("M4 9h4l5-4v14l-5-4H4zM16 9a4 4 0 0 1 0 6M18.5 6.5a8 8 0 0 1 0 11") },
        { "utility",    svg ("M4 7h9M17 7h3M4 17h3M11 17h9M15 5v4M9 15v4") },
    };
    static const Path fallback = svg ("M5 5h14v14H5zM9 12h6");

    auto it = paths.find (type);
    return it != paths.end() ? it->second : fallback;
}

void Icons::draw (Graphics& g, const Path& p, Rectangle<float> area, Colour c, float strokeWidth)
{
    auto copy = p;
    const float s = jmin (area.getWidth(), area.getHeight()) / 24.0f;
    copy.applyTransform (AffineTransform::scale (s).translated (area.getCentreX() - 12.0f * s, area.getCentreY() - 12.0f * s));
    g.setColour (c);
    g.strokePath (copy, PathStrokeType (strokeWidth * s, PathStrokeType::curved, PathStrokeType::rounded));
}

//==============================================================================
String Blocks::typeKey (const ModuleSpec& s)
{
    if (ModuleTypes::isCore (s.role))
        return ModuleTypes::roleName (s.role);
    return s.effectType;
}

void Blocks::drawTypeTile (Graphics& g, Rectangle<float> r, const ModuleSpec& s, float corner, float alpha)
{
    g.setColour (colour (s).withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (r, corner);
    Icons::draw (g, Icons::forType (typeKey (s)), r.reduced (r.getWidth() * 0.2f), Colour (0xff0b0c0f).withMultipliedAlpha (alpha), 2.1f);
}

//==============================================================================
BarButton::BarButton (const String& text, bool isToggle, Colour c)
    : Button (text), onColour (c)
{
    setClickingTogglesState (isToggle);
}

void BarButton::paintButton (Graphics& g, bool over, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    const bool on = getToggleState();
    const float rad = jmin (corner, r.getHeight() * 0.5f);

    Colour fill = Theme::control, border = Theme::outline, ink = Theme::text2;

    if (filled)
    {
        fill = onColour;
        border = onColour;
        ink = Theme::inkFor (onColour);
    }
    else if (on)
    {
        fill = onColour.withAlpha (0.14f);
        border = onColour;
        ink = onColour.brighter (0.5f);
    }

    if (dashed)
        fill = Colours::transparentBlack;

    if (! isEnabled())
        ink = Theme::faint;
    else if (down)
        fill = fill.brighter (0.12f);
    else if (over)
        fill = fill.brighter (0.05f);

    if (textColour && ! filled && ! on)
        ink = *textColour;

    g.setColour (fill);
    g.fillRoundedRectangle (r, rad);

    if (dashed)
    {
        Path outline;
        outline.addRoundedRectangle (r.reduced (1.0f), rad);
        Path dashedPath;
        const float lengths[] = { 6.0f, 5.0f };
        PathStrokeType (2.0f).createDashedStroke (dashedPath, outline, lengths, 2);
        g.setColour (Theme::laneLine);
        g.fillPath (dashedPath);
    }
    else
    {
        g.setColour (border);
        g.drawRoundedRectangle (r, rad, (on || filled) ? 2.0f : 1.0f);
    }

    auto content = r.reduced (10.0f, 0.0f);
    const auto text = getButtonText();
    const auto f = Theme::font (fontSize, true).withExtraKerningFactor (0.04f);

    if (icon >= 0)
    {
        const float is = jmin (fontSize * 1.35f, r.getHeight() - 12.0f);
        if (text.isEmpty())
        {
            Icons::draw (g, Icons::get ((Icons::Kind) icon), r.withSizeKeepingCentre (is, is), ink, 2.3f);
            return;
        }

        const float tw = GlyphArrangement::getStringWidth (f, text);
        const float total = is + 8.0f + tw;
        auto row = content.withSizeKeepingCentre (jmin (total, content.getWidth()), r.getHeight());
        Icons::draw (g, Icons::get ((Icons::Kind) icon), row.removeFromLeft (is).withSizeKeepingCentre (is, is), ink, 2.5f);
        row.removeFromLeft (8.0f);
        drawFittedLine (g, text, row, Justification::centredLeft, f, ink);
        return;
    }

    drawFittedLine (g, text, content, Justification::centred, f, ink);
}

//==============================================================================
RoundToggle::RoundToggle (const String& name, Colour c) : Button (name), onColour (c)
{
    setClickingTogglesState (true);
}

void RoundToggle::paintButton (Graphics& g, bool over, bool)
{
    auto r = getLocalBounds().toFloat();
    const float d = jmin (r.getWidth(), r.getHeight()) - 4.0f;
    auto c = r.withSizeKeepingCentre (d, d);
    const bool on = getToggleState();

    g.setColour (on ? onColour : Theme::ledOff);
    g.drawEllipse (c.reduced (1.5f), 3.0f);
    g.fillEllipse (c.reduced (d * 0.3f));

    if (over)
    {
        g.setColour (Colours::white.withAlpha (0.06f));
        g.fillEllipse (c);
    }
}

//==============================================================================
SegmentedControl::SegmentedControl (StringArray i, Colour c) : items (std::move (i)), colour (c) {}

void SegmentedControl::setItems (const StringArray& i)
{
    items = i;
    selected = jlimit (0, jmax (0, items.size() - 1), selected);
    repaint();
}

void SegmentedControl::setSelected (int index, NotificationType n)
{
    if (index == selected)
        return;

    selected = index;
    repaint();

    if (n != dontSendNotification && onChange)
        onChange (selected);
}

Rectangle<float> SegmentedControl::itemArea (int index) const
{
    auto r = getLocalBounds().toFloat().reduced (4.0f);
    const float w = r.getWidth() / (float) jmax (1, items.size());
    return { r.getX() + w * (float) index, r.getY(), w, r.getHeight() };
}

void SegmentedControl::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Theme::control);
    g.fillRoundedRectangle (r, 14.0f);
    g.setColour (Theme::outline);
    g.drawRoundedRectangle (r, 14.0f, 1.0f);

    for (int i = 0; i < items.size(); ++i)
    {
        auto a = itemArea (i);
        const bool sel = i == selected;
        if (sel)
        {
            g.setColour (colour);
            g.fillRoundedRectangle (a, 11.0f);
        }

        drawFittedLine (g, items[i], a.reduced (6.0f, 0.0f), Justification::centred,
                        Theme::font (fontSize, true).withExtraKerningFactor (0.05f), sel ? Theme::inkFor (colour) : Theme::dim2);
    }
}

void SegmentedControl::mouseUp (const MouseEvent& e)
{
    if (! e.mouseWasClicked())
        return;

    for (int i = 0; i < items.size(); ++i)
        if (itemArea (i).contains (e.position))
            setSelected (i, sendNotificationSync);
}

//==============================================================================
void drawFittedLine (Graphics& g, const String& text, Rectangle<float> r, Justification j, Font f, Colour c)
{
    g.setColour (c);
    float w = GlyphArrangement::getStringWidth (f, text);
    if (w > r.getWidth() && w > 0.0f)
        f = f.withHorizontalScale (jmax (0.7f, r.getWidth() / w));

    g.setFont (f);
    g.drawText (text, r, j, true);
}

StringArray wrapLines (const String& text, const Font& f, float width, int maxLines)
{
    StringArray lines;
    if (maxLines < 1 || width <= 0.0f || text.trim().isEmpty())
        return lines;

    auto fits = [&f, width] (const String& s) { return GlyphArrangement::getStringWidth (f, s) <= width; };

    auto words = StringArray::fromTokens (text.trim(), " ", "");
    words.removeEmptyStrings();
    String current;
    int i = 0;

    while (i < words.size() && lines.size() < maxLines)
    {
        const auto word = words[i];
        const auto next = current.isEmpty() ? word : current + " " + word;
        if (fits (next))
        {
            current = next;
            ++i;
        }
        else if (current.isNotEmpty())
        {
            lines.add (current);
            current.clear();
        }
        else
        {
            // one word wider than the line: break it
            int n = word.length() - 1;
            while (n > 1 && ! fits (word.substring (0, n)))
                --n;
            lines.add (word.substring (0, n));
            words.set (i, word.substring (n));
        }
    }

    if (current.isNotEmpty())
        lines.add (current);   // (only reached with a free line left)

    if (i < words.size() && ! lines.isEmpty())
    {
        // more text than lines: the last line ends in an ellipsis
        const String dots = String::fromUTF8 ("\xe2\x80\xa6");
        auto last = lines[lines.size() - 1];
        while (last.isNotEmpty() && ! fits (last + dots))
            last = last.dropLastCharacters (1).trimEnd();
        lines.set (lines.size() - 1, last + dots);
    }

    return lines;
}

float drawWrappedLines (Graphics& g, const String& text, Rectangle<float> r, Justification j, Font f, Colour c, int maxLines,
                        float lineHeight)
{
    if (lineHeight <= 0.0f)
        lineHeight = f.getHeight() * 1.15f;

    const auto lines = wrapLines (text, f, r.getWidth(), maxLines);
    const float total = lineHeight * (float) lines.size();
    float y = j.testFlags (Justification::top)      ? r.getY()
            : j.testFlags (Justification::bottom)   ? r.getBottom() - total
                                                    : r.getCentreY() - total * 0.5f;
    const Justification line (j.getOnlyHorizontalFlags() | Justification::verticallyCentred);

    g.setColour (c);
    g.setFont (f);
    for (const auto& l : lines)
    {
        g.drawText (l, Rectangle<float> (r.getX(), y, r.getWidth(), lineHeight), line, false);
        y += lineHeight;
    }
    return total;
}

//==============================================================================
ConfirmBox::ConfirmBox (const String& t, const String& m, const String& okText, bool danger, std::function<void()> ok)
    : title (t), message (m), onOk (std::move (ok)), okButton (okText, false, danger ? Theme::danger : Theme::accent)
{
    okButton.setFilled (true);
    okButton.setFontSize (20.0f);
    cancelButton.setFontSize (20.0f);
    okButton.onClick = [this] { finish (true); };
    cancelButton.onClick = [this] { finish (false); };
    addAndMakeVisible (okButton);
    addAndMakeVisible (cancelButton);
}

Rectangle<int> ConfirmBox::cardArea() const
{
    return getLocalBounds().withSizeKeepingCentre (jmin (640, getWidth() - 40), 300);
}

void ConfirmBox::resized()
{
    auto r = cardArea().reduced (28, 24).removeFromBottom (68);
    const int w = (r.getWidth() - 16) / 2;
    cancelButton.setBounds (r.removeFromLeft (w));
    r.removeFromLeft (16);
    okButton.setBounds (r);
}

void ConfirmBox::paint (Graphics& g)
{
    g.fillAll (Colours::black.withAlpha (0.6f));
    auto card = cardArea().toFloat();
    g.setColour (Theme::panel);
    g.fillRoundedRectangle (card, 20.0f);
    g.setColour (Theme::outline2);
    g.drawRoundedRectangle (card.reduced (0.5f), 20.0f, 1.0f);

    auto inner = card.reduced (28.0f, 24.0f);
    drawFittedLine (g, title, inner.removeFromTop (40.0f), Justification::centredLeft, Theme::display (30.0f), Theme::text);
    inner.removeFromTop (10.0f);
    inner.removeFromBottom (84.0f);
    g.setColour (Theme::dim2);
    g.setFont (Theme::font (19.0f));
    g.drawFittedText (message, inner.toNearestInt(), Justification::topLeft, 4, 1.0f);
}

void ConfirmBox::mouseUp (const MouseEvent& e)
{
    if (e.mouseWasClicked() && ! cardArea().contains (e.getPosition()))
        finish (false);
}

void ConfirmBox::finish (bool ok)
{
    auto callback = ok ? onOk : std::function<void()>();
    auto dismiss = onDismiss;
    if (dismiss) dismiss();          // may delete this
    if (callback) callback();
}
