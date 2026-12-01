#pragma once
#include "Common.h"
#include "Plugins/PluginScanner.h"

/** Lists every known plugin (Neural DSP first), with vendor / category / text filters and a Rescan button. */
class PluginBrowser final : public Component,
                            private TableListBoxModel,
                            private ChangeListener
{
public:
    PluginBrowser (KnownPluginList& list, PluginScanner& scanner);
    ~PluginBrowser() override;

    /** Called when the user double-clicks a row, presses Enter, or clicks "Add to chain". */
    std::function<void (const PluginDescription&)> onAddPlugin;

    void focusSearch()      { searchBox.grabKeyboardFocus(); }

    void resized() override;

private:
    // TableListBoxModel
    int getNumRows() override;
    void paintRowBackground (Graphics&, int row, int width, int height, bool selected) override;
    void paintCell (Graphics&, int row, int columnId, int width, int height, bool selected) override;
    void cellDoubleClicked (int row, int columnId, const MouseEvent&) override;
    void returnKeyPressed (int lastRow) override;
    void selectedRowsChanged (int lastRow) override;

    void changeListenerCallback (ChangeBroadcaster*) override;

    void refresh();
    void rebuildFilterBoxes();
    void addSelected();
    void updateScanUi();

    KnownPluginList& knownList;
    PluginScanner& scanner;

    TextEditor searchBox;
    ComboBox vendorBox, categoryBox;
    TextButton rescanButton { "Rescan" }, addButton { "Add to chain" };
    TableListBox table { "plugins", this };
    Label summaryLabel;
    double progressValue = 0.0;
    ProgressBar progressBar { progressValue };

    std::vector<PluginDescription> rows;
    bool rebuildingBoxes = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginBrowser)
};
