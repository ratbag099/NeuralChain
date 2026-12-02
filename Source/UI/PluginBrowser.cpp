#include "UI/PluginBrowser.h"
#include "Settings/AppSettings.h"
#include "UI/Theme.h"

namespace
{
    const String allCategories = "All categories";
}

PluginBrowser::PluginBrowser (KnownPluginList& list, PluginScanner& s)
    : knownList (list), scanner (s)
{
    searchBox.setTextToShowWhenEmpty ("Search plugins...", Theme::dim);
    searchBox.onTextChange = [this] { refresh(); };
    searchBox.setFont (FontOptions (17.0f));
    searchBox.setIndents (10, 10);
    searchBox.setJustification (Justification::centredLeft);
    addAndMakeVisible (searchBox);

    categoryBox.addItem (allCategories, 1);
    categoryBox.addItem ("Effect", 2);
    categoryBox.addItem ("Amp/Cab", 3);
    categoryBox.addItem ("Instrument", 4);
    categoryBox.setSelectedId (1, dontSendNotification);
    categoryBox.onChange = [this] { refresh(); };
    addAndMakeVisible (categoryBox);

    neuralOnlyButton.setToggleState (AppSettings::get().isNeuralDspOnly(), dontSendNotification);
    neuralOnlyButton.setTooltip ("On: only Neural DSP plugins are scanned and listed (other vendors' plugins are not even loaded).\n"
                                 "Off: scan and list every VST3 plugin.");
    neuralOnlyButton.onClick = [this]
    {
        const bool only = neuralOnlyButton.getToggleState();
        AppSettings::get().setNeuralDspOnly (only);

        if (only)
        {
            scanner.pruneNonNeural();
            refresh();
        }
        else
        {
            scanner.clearIgnored();
            scanner.startScan (false);
            updateScanUi();
        }
    };
    addAndMakeVisible (neuralOnlyButton);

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
    header.addColumn ("Name",     1, 300, 100, 600, TableHeaderComponent::defaultFlags);
    header.addColumn ("Vendor",   2, 140, 60, 300, TableHeaderComponent::defaultFlags);
    header.addColumn ("Category", 3, 110, 50, 200, TableHeaderComponent::defaultFlags);
    header.addColumn ("Format",   4, 70, 40, 100, TableHeaderComponent::notResizable);
    table.setRowHeight (Theme::menuItemHeight);
    table.getHeader().setSize (table.getHeader().getWidth(), 40);
    table.setMultipleSelectionEnabled (false);
    if (auto* vp = table.getViewport())
        vp->setScrollOnDragMode (Viewport::ScrollOnDragMode::all);
    addAndMakeVisible (table);

    summaryLabel.setJustificationType (Justification::centredLeft);
    summaryLabel.setFont (FontOptions (14.0f));
    summaryLabel.setColour (Label::textColourId, Theme::dim);
    addAndMakeVisible (summaryLabel);

    progressBar.setPercentageDisplay (false);
    addChildComponent (progressBar);

    startTimerHz (2);   // scan progress (the scanner callbacks belong to the main window)

    knownList.addChangeListener (this);
    refresh();
}

PluginBrowser::~PluginBrowser()
{
    stopTimer();
    knownList.removeChangeListener (this);
}

void PluginBrowser::resized()
{
    auto r = getLocalBounds();

    auto top = r.removeFromTop (42);
    categoryBox.setBounds (top.removeFromRight (160).reduced (0, 1));
    top.removeFromRight (4);
    searchBox.setBounds (top.reduced (0, 1));

    r.removeFromTop (6);
    auto buttons = r.removeFromTop (42);
    rescanButton.setBounds (buttons.removeFromLeft (110));
    buttons.removeFromLeft (4);
    addButton.setVisible (false);
    buttons.removeFromLeft (8);
    neuralOnlyButton.setBounds (buttons);

    r.removeFromTop (4);
    summaryLabel.setBounds (r.removeFromBottom (24));
    progressBar.setBounds (r.removeFromBottom (16));
    r.removeFromBottom (2);
    table.setBounds (r);
}

void PluginBrowser::changeListenerCallback (ChangeBroadcaster*)
{
    refresh();
}

void PluginBrowser::refresh()
{
    rows.clear();

    const auto text = searchBox.getText().trim();
    const auto category = categoryBox.getSelectedId() <= 1 ? String() : categoryBox.getText();
    const bool onlyNeural = AppSettings::get().isNeuralDspOnly();

    for (auto& d : knownList.getTypes())
    {
        if (onlyNeural && ! PluginScanner::isNeuralDSP (d))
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

    if (! scanner.isScanning())
    {
        String summary = String ((int) rows.size()) + (onlyNeural ? " Neural DSP plugins" : " plugins");

        if (! knownList.getBlacklistedFiles().isEmpty())
            summary << "   -   " << knownList.getBlacklistedFiles().size() << " skipped (crashed a scan)";

        summaryLabel.setText (summary, dontSendNotification);
    }
}

void PluginBrowser::updateScanUi()
{
    const bool scanning = scanner.isScanning();
    progressValue = (double) scanner.getProgress();
    progressBar.setVisible (scanning);
    rescanButton.setEnabled (! scanning);
    neuralOnlyButton.setEnabled (! scanning);

    if (scanning)
        summaryLabel.setText (scanner.getStatusText(), dontSendNotification);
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
        g.fillAll (Theme::accent.withAlpha (0.22f));
    else if (row % 2 == 1)
        g.fillAll (Colours::white.withAlpha (0.025f));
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

    g.setColour (columnId == 1 ? Theme::text : Theme::dim);
    g.setFont (FontOptions (16.0f));
    g.drawText (text, 6, 0, width - 10, height, Justification::centredLeft, true);
}

void PluginBrowser::cellDoubleClicked (int row, int, const MouseEvent&)
{
    table.selectRow (row);
    addSelected();
}

void PluginBrowser::returnKeyPressed (int)           { addSelected(); }
void PluginBrowser::selectedRowsChanged (int last)   { addButton.setEnabled (last >= 0); }

void PluginBrowser::timerCallback()
{
    const bool scanning = scanner.isScanning();
    if (scanning || wasScanning)
        updateScanUi();
    if (wasScanning && ! scanning)
        refresh();
    wasScanning = scanning;
}
