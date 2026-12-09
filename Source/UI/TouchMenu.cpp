#include "UI/TouchMenu.h"
#include "UI/Widgets.h"

namespace TouchMenu
{
namespace
{
    constexpr int itemH = Theme::menuItemHeight, headerH = 40, separatorH = 13, backH = 56, pad = 8;

    struct Item
    {
        String text;
        int id = 0;
        bool enabled = true, ticked = false, header = false, separator = false;
        std::shared_ptr<PopupMenu> sub;
        std::function<void()> action;
        Colour colour;
    };

    std::vector<Item> itemsOf (const PopupMenu& menu)
    {
        std::vector<Item> out;
        PopupMenu::MenuItemIterator it (menu, false);
        while (it.next())
        {
            auto& m = it.getItem();
            Item i;
            i.text = m.text;
            i.id = m.itemID;
            i.enabled = m.isEnabled;
            i.ticked = m.isTicked;
            i.header = m.isSectionHeader;
            i.separator = m.isSeparator;
            i.action = m.action;
            i.colour = m.colour;
            if (m.subMenu != nullptr)
                i.sub = std::make_shared<PopupMenu> (*m.subMenu);
            out.push_back (std::move (i));
        }
        return out;
    }

    int heightOf (const Item& i)   { return i.separator ? separatorH : (i.header ? headerH : itemH); }

    class Overlay;
    Array<Component::SafePointer<Component>>& live()
    {
        static Array<Component::SafePointer<Component>> list;
        return list;
    }

    //==========================================================================
    class Row final : public Component
    {
    public:
        Row (Item i, std::function<void (const Item&)> tap) : item (std::move (i)), onTap (std::move (tap)) {}

        void paint (Graphics& g) override
        {
            auto r = getLocalBounds().toFloat();
            if (item.separator)
            {
                g.setColour (Theme::divider);
                g.fillRect (r.withSizeKeepingCentre (r.getWidth() - 24.0f, 1.0f));
                return;
            }
            if (item.header)
            {
                drawFittedLine (g, item.text.toUpperCase(), r.reduced (18.0f, 0.0f).withTrimmedTop (10.0f), Justification::centredLeft,
                                Theme::font (14.0f, true).withExtraKerningFactor (0.1f), Theme::dim);
                return;
            }

            if (isMouseButtonDown() && item.enabled)
            {
                g.setColour (Theme::accent.withAlpha (0.16f));
                g.fillRoundedRectangle (r.reduced (4.0f, 2.0f), 10.0f);
            }

            auto text = r.reduced (18.0f, 0.0f);
            if (item.ticked || item.sub != nullptr)
            {
                auto mark = text.removeFromRight (30.0f).withSizeKeepingCentre (22.0f, 22.0f);
                Path p;
                if (item.sub != nullptr)
                {
                    p.startNewSubPath (mark.getX() + 6.0f, mark.getY() + 2.0f);
                    p.lineTo (mark.getRight() - 4.0f, mark.getCentreY());
                    p.lineTo (mark.getX() + 6.0f, mark.getBottom() - 2.0f);
                }
                else
                {
                    p.startNewSubPath (mark.getX() + 1.0f, mark.getCentreY());
                    p.lineTo (mark.getX() + 8.0f, mark.getBottom() - 3.0f);
                    p.lineTo (mark.getRight() - 1.0f, mark.getY() + 3.0f);
                }
                g.setColour (item.ticked ? Theme::accent : Theme::dim);
                g.strokePath (p, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));
                text.removeFromRight (8.0f);
            }

            const auto colour = ! item.enabled ? Theme::faint
                              : (item.colour != Colour() ? item.colour : (item.ticked ? Theme::accent : Theme::text));
            drawFittedLine (g, item.text, text, Justification::centredLeft, Theme::font (20.0f, item.ticked), colour);
        }

        void mouseDown (const MouseEvent&) override  { repaint(); }
        void mouseUp (const MouseEvent& e) override
        {
            repaint();
            if (e.mouseWasClicked() && item.enabled && ! item.header && ! item.separator && onTap)
                onTap (item);
        }

        const Item item;

    private:
        std::function<void (const Item&)> onTap;
    };

    //==========================================================================
    class Panel final : public Component
    {
    public:
        Panel()
        {
            view.setViewedComponent (&list, false);
            view.setScrollBarsShown (true, false);
            view.setScrollOnDragMode (Viewport::ScrollOnDragMode::all);
            addAndMakeVisible (view);

            backButton.setIcon (Icons::back);
            backButton.setFontSize (17.0f);
            addChildComponent (backButton);
        }

        void setItems (const std::vector<Item>& items, const String& title, bool canGoBack, std::function<void (const Item&)> tap)
        {
            rows.clear();
            int y = pad;
            int scrollTo = -1;
            for (auto& i : items)
            {
                auto* row = rows.add (new Row (i, tap));
                row->setBounds (0, y, 10, heightOf (i));
                if (i.ticked && scrollTo < 0)
                    scrollTo = y;
                y += heightOf (i);
                list.addAndMakeVisible (row);
            }
            contentH = y + pad;
            backButton.setVisible (canGoBack);
            backButton.setButtonText (canGoBack ? "BACK" : String());
            titleText = title;
            pendingScroll = scrollTo;   // the ticked item, centred once the panel has its size
            view.setViewPosition (0, 0);
            resized();
            repaint();
        }

        int preferredHeight() const     { return contentH + (backButton.isVisible() ? backH : 0); }

        void resized() override
        {
            auto r = getLocalBounds();
            if (backButton.isVisible())
            {
                auto top = r.removeFromTop (backH);
                backButton.setBounds (top.removeFromLeft (150).reduced (8));
                titleArea = top;
            }
            view.setBounds (r);
            const bool scrolls = contentH > r.getHeight();
            const int w = r.getWidth() - (scrolls ? view.getScrollBarThickness() : 0);
            for (auto* row : rows)
                row->setSize (w, row->getHeight());
            list.setSize (w, contentH);

            if (pendingScroll >= 0 && view.getHeight() > itemH)
            {
                view.setViewPosition (0, jmax (0, pendingScroll - view.getHeight() / 2 + itemH / 2));
                pendingScroll = -1;
            }
        }

        void paint (Graphics& g) override
        {
            auto r = getLocalBounds().toFloat();
            g.setColour (Theme::panel);
            g.fillRoundedRectangle (r, 16.0f);
            g.setColour (Theme::outline);
            g.drawRoundedRectangle (r.reduced (0.5f), 16.0f, 1.0f);
            if (backButton.isVisible())
                drawFittedLine (g, titleText, titleArea.toFloat().reduced (8.0f, 0.0f), Justification::centredLeft,
                                Theme::font (18.0f, true), Theme::text2);
        }

        BarButton backButton { "BACK" };

    private:
        Viewport view;
        Component list;
        OwnedArray<Row> rows;
        int contentH = 0, pendingScroll = -1;
        String titleText;
        Rectangle<int> titleArea;
    };

    //==========================================================================
    class Overlay final : public Component
    {
    public:
        Overlay (const PopupMenu& menu, Component& top, Rectangle<int> anchorArea, float panelScale, int wantedWidth,
                 std::function<void (int)> cb)
            : callback (std::move (cb)), anchor (anchorArea), scale (panelScale), width (wantedWidth)
        {
            setWantsKeyboardFocus (true);
            setAlwaysOnTop (true);
            panel.backButton.onClick = [this] { goBack(); };
            addAndMakeVisible (panel);

            top.addAndMakeVisible (this);
            setBounds (top.getLocalBounds());
            stack.push_back ({ std::make_shared<PopupMenu> (menu), String() });
            showLevel();
            toFront (true);
            grabKeyboardFocus();
        }

        void finish (int result, std::function<void()> action = nullptr)
        {
            if (done)
                return;
            done = true;
            setVisible (false);

            auto cb = std::move (callback);
            MessageManager::callAsync ([safe = SafePointer<Component> (this)]
            {
                live().removeAllInstancesOf (safe);
                delete safe.getComponent();
            });
            if (action)
                action();
            if (cb)
                cb (result);
        }

        void mouseDown (const MouseEvent& e) override
        {
            if (! panel.getBoundsInParent().contains (e.getEventRelativeTo (this).getPosition()))
                finish (0);   // tap outside
        }

        bool keyPressed (const KeyPress& k) override
        {
            if (k == KeyPress::escapeKey)
            {
                if (stack.size() > 1) goBack();
                else finish (0);
                return true;
            }
            return false;
        }

        void resized() override   { placePanel(); }

        void paint (Graphics& g) override   { g.fillAll (Colours::black.withAlpha (0.35f)); }

    private:
        void showLevel()
        {
            auto& level = stack.back();
            panel.setItems (itemsOf (*level.menu), level.title, stack.size() > 1, [this] (const Item& i) { tapped (i); });
            placePanel();
        }

        void tapped (const Item& i)
        {
            if (i.sub != nullptr)
            {
                stack.push_back ({ i.sub, i.text });
                showLevel();
                return;
            }
            finish (i.id, i.action);
        }

        void goBack()
        {
            if (stack.size() > 1)
            {
                stack.pop_back();
                showLevel();
            }
        }

        void placePanel()
        {
            const auto area = getLocalBounds().reduced (12);
            if (area.isEmpty())
                return;

            // sizes in design units (the app's own scale), positions in this overlay's pixels
            const int w = jlimit (360, 680, width);
            const int maxH = jmax (itemH * 3, roundToInt ((float) area.getHeight() / scale));
            const int h = jmin (panel.preferredHeight(), maxH);
            const float pw = (float) w * scale, ph = (float) h * scale;

            float x = (float) anchor.getCentreX() - pw * 0.5f;
            float y;
            if ((float) anchor.getBottom() + ph <= (float) area.getBottom())     y = (float) anchor.getBottom() + 4.0f;    // below
            else if ((float) anchor.getY() - ph >= (float) area.getY())          y = (float) anchor.getY() - ph - 4.0f;    // above
            else                                                                 y = (float) area.getCentreY() - ph * 0.5f; // centred
            x = jlimit ((float) area.getX(), jmax ((float) area.getX(), (float) area.getRight() - pw), x);
            y = jlimit ((float) area.getY(), jmax ((float) area.getY(), (float) area.getBottom() - ph), y);

            panel.setTransform (AffineTransform::scale (scale));
            panel.setBounds (roundToInt (x / scale), roundToInt (y / scale), w, h);
        }

        struct Level { std::shared_ptr<PopupMenu> menu; String title; };
        std::vector<Level> stack;
        Panel panel;
        std::function<void (int)> callback;
        Rectangle<int> anchor;
        float scale = 1.0f;
        int width = 520;
        bool done = false;
    };
}

//==============================================================================
void show (const PopupMenu& menu, Component* anchorComp, std::function<void (int)> callback, bool atMouse)
{
    Component* top = anchorComp != nullptr ? anchorComp->getTopLevelComponent() : nullptr;
    if (top == nullptr)
        if (auto* under = Desktop::getInstance().getMainMouseSource().getComponentUnderMouse())
            top = under->getTopLevelComponent();
    if (top == nullptr)
    {
        if (callback) callback (0);
        return;
    }

    const float scale = anchorComp != nullptr
                          ? Component::getApproximateScaleFactorForComponent (anchorComp) / jmax (0.01f, Component::getApproximateScaleFactorForComponent (top))
                          : 1.0f;

    Rectangle<int> area;
    if (atMouse || anchorComp == nullptr)
    {
        const auto p = top->getLocalPoint (nullptr, Desktop::getInstance().getMainMouseSource().getScreenPosition()).roundToInt();
        area = { p.x - 1, p.y - 1, 2, 2 };
    }
    else
    {
        area = top->getLocalArea (anchorComp, anchorComp->getLocalBounds());
    }

    int width = 520;
    if (auto* box = dynamic_cast<ComboBox*> (anchorComp))
        width = jmax (380, roundToInt ((float) box->getWidth()));

    auto* o = new Overlay (menu, *top, area, jmax (0.2f, scale), width, std::move (callback));
    live().add (o);
}

void showForComboBox (ComboBox& box)
{
    PopupMenu menu;
    if (auto* root = box.getRootMenu())
        menu = *root;

    // tick the current item (like ComboBox does for its own popup)
    const int selected = box.getSelectedId();
    for (PopupMenu::MenuItemIterator it (menu, true); it.next();)
    {
        auto& item = it.getItem();
        if (item.itemID != 0)
            item.isTicked = item.itemID == selected;
    }

    show (menu, &box, [safe = Component::SafePointer<ComboBox> (&box)] (int id)
    {
        if (safe != nullptr && id != 0)
            safe->setSelectedId (id);
    });
}

void dismissAll()
{
    auto list = live();
    live().clear();
    for (auto& c : list)
        delete c.getComponent();
}

bool isShowing()
{
    for (auto& c : live())
        if (c != nullptr && c->isVisible())
            return true;
    return false;
}
}
