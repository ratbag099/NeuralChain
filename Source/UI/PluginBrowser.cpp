#include "UI/PluginBrowser.h"

namespace
{
    const String allVendors = "All vendors";
    const String allCategories = "All categories";
}

PluginBrowser::PluginBrowser (KnownPluginList& list, PluginScanner& s)
    : knownList (list), scanner (s)
{
    searchBox.setTextToShowWhenEmpty ("Search plugins...", Colours::grey);
    searchBox.onTextChange = [this] { refresh(); };
    addAndMakeVisible (searchBox);

    for (auto* box : { &vendorBox, &categoryBox })
    {
        box->onChange = [this] { if (! rebuildingBoxes) refresh(); };
        addAndMakeVisible (*box);
    }

    categoryBox.addItem (allCategories, 1);
    categoryBox.addItem ("Effect", 2);
    categoryBox.addItem ("Amp/Cab", 3);
    categoryBox.addItem ("Instrument", 4);
    categoryBox.setSelectedId (1, dontSendNotification);

    rescanButton.onClick = [this]
    {
        scanner.startScan (ModifierKeys::currentModifiers.isShiftDown());   // Shift+click = full rescan
        updateScanUi();
    };
    rescanButton.setTooltip ("Rescan changed plugins. Shift+click: clear the cache and rescan everything.");
    addAndMakeVisible (rescanButton);

    addButton.onClick = [this] { addSelected(); };
    addButton.setEnabled (false);
    addAndMakeVisible (addButton);

    auto& header = table.getHeader();
    header.addColumn ("Name",     1, 230, 100, 500, TableHeaderComponent::defaultFlags);
    header.addColumn ("Vendor",   2, 130, 60, 300, TableHeaderComponent::defaultFlags);
    header.addColumn ("Category", 3, 80, 50, 200, TableHeaderComponent::defaultFlags);
    header.addColumn ("Format",   4, 50, 40, 100, TableHeaderComponent::notResizable);
    table.setRowHeight (22);
    table.setMultipleSelectionEnabled (false);
    addAndMakeVisible (table);

    summaryLabel.setJustificationType (Justification::centredLeft);
    summaryLabel.setFont (FontOptions (13.0f));
    addAndMakeVisible (summaryLabel);

    progressBar.setPercentageDisplay (false);
    addChildComponent (progressBar);

    scanner.onProgress = [this] { updateScanUi(); };
    scanner.onFinished = [this] { updateScanUi(); refresh(); };

    knownList.addChangeListener (this);
    rebuildFilterBoxes();
    refresh();
}

PluginBrowser::~PluginBrowser()
{
    scanner.onProgress = nullptr;
    scanner.onFinished = nullptr;
    knownList.removeChangeListener (this);
}

void PluginBrowser::resized()
{
    auto r = getLocalBounds();

    auto top = r.removeFromTop (28);
    searchBox.setBounds (top.removeFromLeft (top.getWidth() / 2).reduced (0, 1));
    top.removeFromLeft (4);
    vendorBox.setBounds (top.removeFromLeft (top.getWidth() / 2 - 2));
    top.removeFromLeft (4);
    categoryBox.setBounds (top);

    r.removeFromTop (4);
    auto buttons = r.removeFromTop (26);
    rescanButton.setBounds (buttons.removeFromLeft (90));
    buttons.removeFromLeft (4);
    addButton.setBounds (buttons.removeFromLeft (110));
    buttons.removeFromLeft (8);
    summaryLabel.setBounds (buttons);

    r.removeFromTop (4);
    progressBar.setBounds (r.removeFromBottom (18));
    table.setBounds (r);
}

void PluginBrowser::changeListenerCallback (ChangeBroadcaster*)
{
    rebuildFilterBoxes();
    refresh();
}

void PluginBrowser::rebuildFilterBoxes()
{
    const auto previous = vendorBox.getText();
    StringArray vendors;
    bool hasNeural = false;

    for (auto& d : knownList.getTypes())
    {
        if (d.manufacturerName.isEmpty())
            continue;
        if (PluginScanner::isNeuralDSP (d))
            hasNeural = true;
        else
            vendors.addIfNotAlreadyThere (d.manufacturerName);
    }

    vendors.sortNatural();

    const ScopedValueSetter<bool> guard (rebuildingBoxes, true);
    vendorBox.clear (dontSendNotification);
    vendorBox.addItem (allVendors, 1);

    int id = 2;
    int selected = 1;

    if (hasNeural)
    {
        // Use the actual manufacturer string(s) of Neural DSP plugins
        for (auto& d : knownList.getTypes())
            if (PluginScanner::isNeuralDSP (d) && vendorBox.indexOfItemId (id) < 0)
            {
                vendorBox.addItem (d.manufacturerName, id);
                if (d.manufacturerName == previous) selected = id;
                ++id;
                break;
            }
    }

    for (auto& v : vendors)
    {
        vendorBox.addItem (v, id);
        if (v == previous) selected = id;
        ++id;
    }

    vendorBox.setSelectedId (selected, dontSendNotification);
}

void PluginBrowser::refresh()
{
    rows.clear();

    const auto text = searchBox.getText().trim();
    const auto vendor = vendorBox.getSelectedId() <= 1 ? String() : vendorBox.getText();
    const auto category = categoryBox.getSelectedId() <= 1 ? String() : categoryBox.getText();

    int neuralCount = 0;

    for (auto& d : knownList.getTypes())
    {
        if (PluginScanner::isNeuralDSP (d))
            ++neuralCount;

        if (vendor.isNotEmpty() && d.manufacturerName != vendor)
            continue;
        if (category.isNotEmpty() && PluginScanner::categoryOf (d) != category)
            continue;
        if (text.isNotEmpty() && ! (d.name + " " + d.manufacturerName + " " + d.category).containsIgnoreCase (text))
            continue;

        rows.push_back (d);
    }

    // Neural DSP first, then alphabetical
    std::stable_sort (rows.begin(), rows.end(), [] (const PluginDescription& a, const PluginDescription& b)
    {
        const bool na = PluginScanner::isNeuralDSP (a), nb = PluginScanner::isNeuralDSP (b);
        if (na != nb)
            return na;
        return a.name.compareNatural (b.name, false) < 0;
    });

    table.updateContent();
    table.repaint();

    summaryLabel.setText (String (knownList.getNumTypes()) + " plugins, " + String (neuralCount) + " Neural DSP"
                              + (knownList.getBlacklistedFiles().isEmpty() ? String()
                                 : ", " + String (knownList.getBlacklistedFiles().size()) + " skipped (crashed scan)"),
                          dontSendNotification);
}

void PluginBrowser::updateScanUi()
{
    const bool scanning = scanner.isScanning();
    progressValue = (double) scanner.getProgress();
    progressBar.setVisible (scanning);
    rescanButton.setEnabled (! scanning);

    if (scanning)
        summaryLabel.setText ("Scanning: " + scanner.getCurrentPluginName(), dontSendNotification);
}

void PluginBrowser::addSelected()
{
    const int row = table.getSelectedRow();
    if (onAddPlugin && isPositiveAndBelow (row, (int) rows.size()))
        onAddPlugin (rows[(size_t) row]);
}

int PluginBrowser::getNumRows()    { return (int) rows.size(); }

void PluginBrowser::paintRowBackground (Graphics& g, int row, int, int, bool selected)
{
    if (selected)
        g.fillAll (findColour (TextEditor::highlightColourId).withAlpha (0.5f));
    else if (isPositiveAndBelow (row, (int) rows.size()) && PluginScanner::isNeuralDSP (rows[(size_t) row]))
        g.fillAll (Colour (0xff2a9d8f).withAlpha (0.16f));
    else if (row % 2 == 1)
        g.fillAll (Colours::white.withAlpha (0.03f));
}

void PluginBrowser::paintCell (Graphics& g, int row, int columnId, int width, int height, bool)
{
    if (! isPositiveAndBelow (row, (int) rows.size()))
        return;

    auto& d = rows[(size_t) row];
    String text;

    switch (columnId)
    {
        case 1: text = d.name; break;
        case 2: text = d.manufacturerName; break;
        case 3: text = PluginScanner::categoryOf (d); break;
        case 4: text = d.pluginFormatName; break;
        default: break;
    }

    g.setColour (findColour (ListBox::textColourId));
    g.setFont (FontOptions (13.5f));
    g.drawText (text, 4, 0, width - 8, height, Justification::centredLeft, true);
}

void PluginBrowser::cellDoubleClicked (int row, int, const MouseEvent&)
{
    table.selectRow (row);
    addSelected();
}

void PluginBrowser::returnKeyPressed (int)           { addSelected(); }
void PluginBrowser::selectedRowsChanged (int last)   { addButton.setEnabled (last >= 0); }
