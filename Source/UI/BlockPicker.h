#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"
#include "Modules/ModuleCatalog.h"
#include "UI/Widgets.h"

/** Full-screen chooser for a grid slot: categories on the left (amp, cab, EQ, every pedal type found in the
    installed Neural DSP plugins), models as cards on the right, search on top. Cards that break a rule for this slot
    are dimmed with the reason; cards that would replace a block of the same type say so. */
class BlockPicker final : public Component
{
public:
    BlockPicker (ChainEngine&, ModuleCatalog&);
    ~BlockPicker() override;

    /** current = the block in the cell (swap), or nullptr (add). */
    void show (CellPos cell, SlotProcessor* current);

    std::function<void()> onClose;
    /** A built-in block (NAM / IR) was placed: it needs a file. */
    std::function<void (SlotProcessor*)> onNativePlaced;
    /** Copied block (name for the button, "" = none) and pasting it into the cell. */
    std::function<String()> getPasteName;
    std::function<void (CellPos)> onPaste;

    void resized() override;
    void paint (Graphics&) override;

private:
    struct Category { String key, title; Colour colour; int count = 0; };
    class Card;
    class CategoryButton;

    void selectCategory (const String& key);
    void rebuildCards();
    String defaultCategory() const;

    ChainEngine& engine;
    ModuleCatalog& catalog;
    CellPos cell;
    SlotProcessor* current = nullptr;

    std::vector<ModuleCatalog::Entry> all;
    std::vector<Category> categories;
    String selectedKey;

    TextEditor search;
    BarButton closeButton { {} };
    BarButton rigButton { "+ MATCHING CAB & EQ", true, Theme::warn };
    BarButton pasteButton { "PASTE" };
    OwnedArray<CategoryButton> categoryButtons;
    OwnedArray<Card> cards;
    Viewport cardView;
    Component cardHolder;
    Rectangle<int> headerArea, sectionArea, noticeArea;
    String notice;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BlockPicker)
};
