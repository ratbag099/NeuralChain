#pragma once
#include "Common.h"
#include "Modules/ModuleTypes.h"
#include "UI/Theme.h"

/** Line icons (24 x 24 view box, stroked) and the small flat controls shared by all screens. */
namespace Icons
{
    enum Kind { menu, left, right, plus, power, fullscreen, search, close, tuner, back, mute };
    const Path& get (Kind);
    /** Icon of a block type: "amp", "cab", "eq" or a canonical effect type ("drive", "delay" ...). */
    const Path& forType (const String& type);
    void draw (Graphics&, const Path&, Rectangle<float> area, Colour, float strokeWidth = 2.2f);
}

namespace Blocks
{
    /** "amp" / "cab" / "eq" for the core, otherwise the effect type. */
    String typeKey (const ModuleSpec&);
    inline Colour colour (const ModuleSpec& s)  { return ModuleTypes::effectColour (typeKey (s)); }

    /** Coloured rounded tile with the type icon in dark ink (grid tiles, editor title, picker). */
    void drawTypeTile (Graphics&, Rectangle<float>, const ModuleSpec&, float corner, float alpha = 1.0f);
}

/** Flat pill / rounded button. Toggle buttons light up in the accent colour (or the given one). */
class BarButton : public Button
{
public:
    explicit BarButton (const String& text, bool isToggle = false, Colour onColour = Theme::accent);

    void setFontSize (float s)               { fontSize = s; repaint(); }
    void setCornerRadius (float r)           { corner = r; repaint(); }
    void setIcon (Icons::Kind k)             { icon = (int) k; repaint(); }
    void setDashed (bool d)                  { dashed = d; repaint(); }
    /** Solid accent fill with dark text (selected segment, primary action). */
    void setFilled (bool f)                  { filled = f; repaint(); }
    void setTextColour (Colour c)            { textColour = c; repaint(); }

    void paintButton (Graphics&, bool over, bool down) override;

private:
    Colour onColour;
    std::optional<Colour> textColour;
    float fontSize = 17.0f, corner = 13.0f;
    int icon = -1;
    bool dashed = false, filled = false;
};

/** Small round on/off button (gate power). */
class RoundToggle final : public Button
{
public:
    explicit RoundToggle (const String& name, Colour onColour = Theme::accent);
    void paintButton (Graphics&, bool over, bool down) override;

private:
    Colour onColour;
};

/** Row of mutually exclusive options in a sunken track; the selected one is filled. */
class SegmentedControl final : public Component
{
public:
    explicit SegmentedControl (StringArray items, Colour selectedColour = Theme::accent);

    void setSelected (int index, NotificationType = dontSendNotification);
    int getSelected() const noexcept        { return selected; }
    void setItems (const StringArray&);
    void setFontSize (float s)              { fontSize = s; repaint(); }

    std::function<void (int)> onChange;

    void paint (Graphics&) override;
    void mouseUp (const MouseEvent&) override;

private:
    Rectangle<float> itemArea (int index) const;

    StringArray items;
    Colour colour;
    int selected = 0;
    float fontSize = 17.0f;
};

/** Draws text that shrinks horizontally (down to 70 %) before it is cut with an ellipsis. */
void drawFittedLine (Graphics&, const String&, Rectangle<float>, Justification, Font, Colour);

/** Breaks text into at most maxLines lines at the font's own size (never squeezed or shrunk): at spaces, inside a
    word only when the word alone is too wide; text that still does not fit ends in an ellipsis. */
StringArray wrapLines (const String&, const Font&, float width, int maxLines);

/** Draws wrapLines() in r: the lines are placed by the vertical part of j (top / centre / bottom), each line by its
    horizontal part. lineHeight 0 = 1.15 x the font height. Returns the height used. */
float drawWrappedLines (Graphics&, const String&, Rectangle<float> r, Justification j, Font, Colour, int maxLines,
                        float lineHeight = 0.0f);

/** Full-screen confirmation for touch: dimmed backdrop, a card with the question, two big buttons.
    Tap outside or CANCEL = no. */
class ConfirmBox final : public Component
{
public:
    ConfirmBox (const String& title, const String& message, const String& okText, bool danger, std::function<void()> onOk);

    std::function<void()> onDismiss;    // called after either choice (the owner deletes the box)

    void resized() override;
    void paint (Graphics&) override;
    void mouseUp (const MouseEvent&) override;

private:
    void finish (bool ok);
    Rectangle<int> cardArea() const;

    String title, message;
    std::function<void()> onOk;
    BarButton okButton, cancelButton { "CANCEL" };
};
