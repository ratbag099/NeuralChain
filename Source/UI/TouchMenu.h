#pragma once
#include "Common.h"

/** Menus for a touch screen. JUCE's PopupMenu scrolls a long list only with a mouse wheel or by resting on its
    scroll arrows; this shows the same PopupMenu as a panel of big rows that scrolls by swiping, with ticks, section
    headers, separators, disabled items and submenus (tap to open, BACK to return). Tap outside or Esc closes it.

    Used for every menu of the app, and - through the look and feel - for every combo box (device lists, MIDI
    channels ...): their list opens here instead of in a PopupMenu. */
namespace TouchMenu
{
    /** Shows 'menu' over the window of 'anchor' (next to it, or at the mouse when 'atMouse'). 'callback' gets the
        item ID, 0 when closed without a choice. Items with their own action run it. */
    void show (const PopupMenu& menu, Component* anchor, std::function<void (int)> callback, bool atMouse = false);

    inline void showAtMouse (const PopupMenu& menu, Component* anchor, std::function<void (int)> callback)
    {
        show (menu, anchor, std::move (callback), true);
    }

    /** The combo box's items as a touch list (the current one ticked and in view); picks the chosen one. */
    void showForComboBox (ComboBox&);

    /** Closes every open touch menu without a choice (app shutdown). */
    void dismissAll();

    /** True while one is open. */
    bool isShowing();
}
