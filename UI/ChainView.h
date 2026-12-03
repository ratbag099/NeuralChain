#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"

/** The chain list: one row per slot with bypass, in/out gain, duplicate, remove, CPU and latency.
    Rows can be dragged onto each other to reorder. Double-click a row to open the plugin's own editor. */
class ChainView final : public Component,
                        private ListBoxModel,
                        private ChangeListener,
                        private Timer
{
public:
    explicit ChainView (ChainEngine& e);
    ~ChainView() override;

    int getSelectedSlot() const         { return listBox.getSelectedRow(); }
    void selectSlot (int index)         { listBox.selectRow (index); }
    void selectNext (int delta);

    std::function<void (int)> onSelectionChanged;   // -1 when nothing is selected
    std::function<void (int)> onOpenEditor;

    void resized() override;
    void paint (Graphics&) override;

private:
    class SlotRow;

    // ListBoxModel
    int getNumRows() override;
    void paintListBoxItem (int row, Graphics&, int width, int height, bool selected) override;
    Component* refreshComponentForRow (int row, bool selected, Component* existing) override;
    void selectedRowsChanged (int lastRow) override;
    void deleteKeyPressed (int lastRow) override;

    void changeListenerCallback (ChangeBroadcaster*) override;
    void timerCallback() override;

    ChainEngine& engine;
    ListBox listBox;
    Label header;
    int lastNumSlots = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChainView)
};
