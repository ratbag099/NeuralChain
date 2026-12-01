#pragma once
#include "Common.h"
#include "Audio/SlotProcessor.h"

/** Searchable list of every parameter of a plugin; ticked ones appear as knobs on the slot's chain card. */
class KnobPicker final : public Component,
                         private ListBoxModel
{
public:
    KnobPicker (SlotProcessor& slotToEdit, std::function<void()> onSelectionChanged);
    ~KnobPicker() override;

    void resized() override;
    void paint (Graphics&) override;

private:
    int getNumRows() override                              { return (int) shown.size(); }
    void paintListBoxItem (int row, Graphics&, int width, int height, bool selected) override;
    void listBoxItemClicked (int row, const MouseEvent&) override;

    void rebuildList();
    void toggle (int parameterIndex);
    void updateInfo();

    SlotProcessor& slot;
    std::function<void()> changed;

    TextEditor searchBox;
    TextButton autoButton { "Auto-pick" }, clearButton { "Clear" };
    Label infoLabel;
    ListBox list { "params", this };
    std::vector<int> shown;   // parameter indices matching the search text

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KnobPicker)
};

/** Floating window that owns a KnobPicker. */
class KnobPickerWindow final : public DocumentWindow
{
public:
    KnobPickerWindow (SlotProcessor& slot, std::function<void()> onSelectionChanged, std::function<void()> onCloseRequested);
    void closeButtonPressed() override      { if (onClose) onClose(); }

private:
    std::function<void()> onClose;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KnobPickerWindow)
};
