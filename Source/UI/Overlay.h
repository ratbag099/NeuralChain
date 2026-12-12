#pragma once
#include "Common.h"
#include "UI/Widgets.h"

/** Pop-ups that live inside the app window.

    JUCE's CallOutBox and AlertWindow are separate top-level windows. On the Steam Deck in Game Mode such a window can
    open behind the app (or without keyboard focus), so you cannot see it or type into it. Everything here is a
    component of the app itself: a dimmed backdrop over the whole design surface and a card in the middle. */
namespace AppOverlay
{
    /** Shows 'content' (sized by the caller) in a card over the app: the window that holds 'anchor'. 'title' (if any)
        is drawn above it with a CLOSE button. Tap outside or Esc closes it. Takes the content. */
    void show (Component& anchor, std::unique_ptr<Component> content, const String& title = {});

    /** Closes the overlay that 'insideContent' is shown in (call from the content). */
    void dismiss (Component* insideContent);

    /** Asks for a line of text: title, optional message, a text box holding 'initial' (all selected), OK / CANCEL.
        Enter = OK, Esc = cancel. 'onOk' gets the trimmed text (never empty unless 'allowEmpty'). The Steam Deck's own
        on-screen keyboard (Steam + X) types into the box. */
    void askText (Component& anchor, const String& title, const String& message, const String& initial,
                  std::function<void (const String&)> onOk, int maxLength = 60, bool allowEmpty = false);
}
