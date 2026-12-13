#pragma once
#include "Common.h"
#include "UI/Widgets.h"

/** The main menu as a full panel inside the app: three columns of big rows (and half-width tiles), switches for the
    on / off options. Tapping a row closes the panel and reports the item's id; a switch flips in place and the panel
    stays open. */
class MainMenuPanel final : public Component
{
public:
    struct Item
    {
        int id = 0;
        String text, hint;
        bool enabled = true;
        bool half = false;                 // two of these share a row (tiles)
        bool isHeader = false;             // a small caption inside a column
        std::function<bool()> isOn;        // set = a switch
        bool accentOutline = false;
    };

    struct Column
    {
        String header;
        std::vector<Item> items;
    };

    MainMenuPanel();

    void setColumns (std::vector<Column>);

    std::function<void (int id)> onPick;   // called after the panel closed (not for switches)
    std::function<void (int id)> onToggle; // a switch was flipped
    std::function<void()> onClose;

    void resized() override;
    void paint (Graphics&) override;
    void mouseDown (const MouseEvent&) override;
    void mouseUp (const MouseEvent&) override;

    static constexpr int rowHeight = 54, rowGap = 6, captionGap = 12;

private:
    struct Placed { Rectangle<int> area; const Item* item = nullptr; };
    std::vector<Placed> layout() const;
    const Placed* hit (Point<int>, const std::vector<Placed>&) const;

    std::vector<Column> columns;
    BarButton closeButton { "CLOSE" };
    int pressedId = -1;
};
