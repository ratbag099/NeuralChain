#include "UI/ChainView.h"

//==============================================================================
class ChainView::SlotRow final : public Component,
                                 public DragAndDropTarget
{
public:
    explicit SlotRow (ChainView& o) : owner (o)
    {
        addAndMakeVisible (bypassButton);
        addAndMakeVisible (dupButton);
        addAndMakeVisible (removeButton);
        addAndMakeVisible (inSlider);
        addAndMakeVisible (outSlider);

        bypassButton.setTooltip ("Bypass this slot");
        dupButton.setTooltip ("Duplicate this slot (including its settings)");
        removeButton.setTooltip ("Remove this slot");

        bypassButton.onClick = [this]
        {
            if (auto* s = slot()) s->setBypassed (bypassButton.getToggleState());
        };
        dupButton.onClick    = [this] { owner.engine.duplicateSlot (row); };
        removeButton.onClick = [this] { owner.engine.removeSlot (row); };

        for (auto* s : { &inSlider, &outSlider })
        {
            s->setSliderStyle (Slider::LinearHorizontal);
            s->setTextBoxStyle (Slider::TextBoxRight, false, 58, 18);
            s->setRange (-24.0, 24.0, 0.1);
            s->setDoubleClickReturnValue (true, 0.0);
            s->setTextValueSuffix (" dB");
        }

        inSlider.setTooltip ("Input gain (double-click to reset)");
        outSlider.setTooltip ("Output gain (double-click to reset)");
        inSlider.onValueChange  = [this] { if (auto* s = slot()) s->setInputGainDb ((float) inSlider.getValue()); };
        outSlider.onValueChange = [this] { if (auto* s = slot()) s->setOutputGainDb ((float) outSlider.getValue()); };
    }

    void setRow (int r)
    {
        row = r;

        if (auto* s = slot())
        {
            bypassButton.setToggleState (s->isBypassed(), dontSendNotification);
            inSlider.setValue (s->getInputGainDb(), dontSendNotification);
            outSlider.setValue (s->getOutputGainDb(), dontSendNotification);
        }

        refreshStatus();
        repaint();
    }

    void refreshStatus()
    {
        String text;
        isError = false;

        if (auto* s = slot())
        {
            if (s->isPlaceholder())
            {
                text = s->getErrorText();
                isError = true;
            }
            else
            {
                const double sr = jmax (1.0, owner.engine.getSampleRate());
                const int lat = s->getLatencySamples();
                text = String::formatted ("CPU %.1f%%   Latency %d smp (%.1f ms)",
                                          s->getCpuLoad() * 100.0f, lat, 1000.0 * lat / sr);
            }
        }

        if (text != statusText)
        {
            statusText = text;
            repaint();
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (6, 4);

        auto top = r.removeFromTop (26);
        removeButton.setBounds (top.removeFromRight (28));
        top.removeFromRight (4);
        dupButton.setBounds (top.removeFromRight (42));
        top.removeFromRight (4);
        bypassButton.setBounds (top.removeFromRight (74));
        nameArea = top.withTrimmedLeft (22);

        r.removeFromTop (2);
        auto sliders = r.removeFromTop (24);
        sliders.removeFromLeft (22);
        auto left = sliders.removeFromLeft (sliders.getWidth() / 2);
        inLabelArea = left.removeFromLeft (24);
        inSlider.setBounds (left);
        outLabelArea = sliders.removeFromLeft (30);
        outSlider.setBounds (sliders);

        statusArea = r.withTrimmedLeft (22);
    }

    void paint (Graphics& g) override
    {
        auto text = findColour (ListBox::textColourId);

        g.setColour (text.withAlpha (0.5f));
        g.setFont (FontOptions (13.0f));
        g.drawText (String (row + 1), 0, 4, 22, 26, Justification::centred);

        if (auto* s = slot())
        {
            g.setColour (isError ? Colours::orange : text);
            g.setFont (FontOptions (15.0f, Font::bold));
            auto name = s->getDescription().name;
            if (s->isPlaceholder())
                name = "[Not loaded] " + name;
            g.drawText (name + "   " + s->getDescription().manufacturerName, nameArea, Justification::centredLeft, true);

            g.setColour (text.withAlpha (0.6f));
            g.setFont (FontOptions (12.0f));
            g.drawText ("In", inLabelArea, Justification::centredLeft);
            g.drawText ("Out", outLabelArea, Justification::centredLeft);

            g.setColour (isError ? Colours::orangered : text.withAlpha (0.6f));
            g.setFont (FontOptions (12.0f));
            g.drawText (statusText, statusArea, Justification::centredLeft, true);
        }
    }

    void mouseDown (const MouseEvent&) override         { owner.listBox.selectRow (row); }
    void mouseDoubleClick (const MouseEvent&) override  { if (owner.onOpenEditor) owner.onOpenEditor (row); }

    void mouseDrag (const MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() < 8)
            return;

        if (auto* c = DragAndDropContainer::findParentDragContainerFor (this))
            if (! c->isDragAndDropActive())
                c->startDragging ("slot:" + String (row), this);
    }

    // DragAndDropTarget
    bool isInterestedInDragSource (const SourceDetails& d) override
    {
        return d.description.toString().startsWith ("slot:");
    }

    void itemDragEnter (const SourceDetails&) override  { dropHighlight = true; repaint(); }
    void itemDragExit (const SourceDetails&) override   { dropHighlight = false; repaint(); }

    void itemDropped (const SourceDetails& d) override
    {
        dropHighlight = false;
        const int from = d.description.toString().fromFirstOccurrenceOf ("slot:", false, false).getIntValue();
        const int to = row;
        MessageManager::callAsync ([safe = SafePointer<ChainView> (&owner), from, to]
        {
            if (safe != nullptr)
            {
                safe->engine.moveSlot (from, to);
                safe->listBox.selectRow (to);
            }
        });
    }

    void paintOverChildren (Graphics& g) override
    {
        if (dropHighlight)
        {
            g.setColour (Colours::white.withAlpha (0.6f));
            g.drawRect (getLocalBounds(), 2);
        }
    }

private:
    SlotProcessor* slot() const    { return owner.engine.getSlot (row); }

    ChainView& owner;
    int row = -1;
    String statusText;
    bool isError = false, dropHighlight = false;

    ToggleButton bypassButton { "Bypass" };
    TextButton dupButton { "Dup" }, removeButton { "X" };
    Slider inSlider, outSlider;
    Rectangle<int> nameArea, inLabelArea, outLabelArea, statusArea;
};

//==============================================================================
ChainView::ChainView (ChainEngine& e) : engine (e)
{
    header.setFont (FontOptions (14.0f, Font::bold));
    addAndMakeVisible (header);

    listBox.setModel (this);
    listBox.setColour (ListBox::backgroundColourId, Colours::transparentBlack);   // lets the empty-state hint show through
    listBox.setRowHeight (82);
    listBox.setMultipleSelectionEnabled (false);
    addAndMakeVisible (listBox);

    engine.addChangeListener (this);
    startTimerHz (8);
}

ChainView::~ChainView()
{
    stopTimer();
    engine.removeChangeListener (this);
    listBox.setModel (nullptr);
}

void ChainView::resized()
{
    auto r = getLocalBounds();
    header.setBounds (r.removeFromTop (24));
    listBox.setBounds (r);
}

void ChainView::paint (Graphics& g)
{
    if (engine.getNumSlots() == 0)
    {
        g.setColour (findColour (ListBox::textColourId).withAlpha (0.5f));
        g.setFont (FontOptions (15.0f));
        g.drawFittedText (engine.isLoading() ? "Loading plugins..."
                                             : "The chain is empty.\nDouble-click a plugin in the list to add it.",
                          getLocalBounds().withTrimmedTop (24), Justification::centred, 3);
    }
}

void ChainView::selectNext (int delta)
{
    const int n = engine.getNumSlots();
    if (n > 0)
        listBox.selectRow (jlimit (0, n - 1, jmax (0, listBox.getSelectedRow()) + delta));
}

int ChainView::getNumRows()    { return engine.getNumSlots(); }

void ChainView::paintListBoxItem (int row, Graphics& g, int w, int h, bool selected)
{
    if (row >= engine.getNumSlots())
        return;

    auto r = Rectangle<float> (0.0f, 0.0f, (float) w, (float) h).reduced (2.0f);
    g.setColour (selected ? findColour (TextEditor::highlightColourId).withAlpha (0.45f)
                          : findColour (ResizableWindow::backgroundColourId).brighter (0.08f));
    g.fillRoundedRectangle (r, 5.0f);

    if (auto* s = engine.getSlot (row); s != nullptr && s->isBypassed())
    {
        g.setColour (Colours::black.withAlpha (0.25f));
        g.fillRoundedRectangle (r, 5.0f);
    }
}

Component* ChainView::refreshComponentForRow (int row, bool, Component* existing)
{
    if (row >= engine.getNumSlots())
    {
        delete existing;
        return nullptr;
    }

    auto* r = dynamic_cast<SlotRow*> (existing);
    if (r == nullptr)
    {
        delete existing;
        r = new SlotRow (*this);
    }

    r->setRow (row);
    return r;
}

void ChainView::selectedRowsChanged (int lastRow)
{
    if (onSelectionChanged)
        onSelectionChanged (lastRow);
}

void ChainView::deleteKeyPressed (int lastRow)
{
    engine.removeSlot (lastRow);
}

void ChainView::changeListenerCallback (ChangeBroadcaster*)
{
    const int n = engine.getNumSlots();
    const bool added = n > lastNumSlots;
    lastNumSlots = n;

    listBox.updateContent();

    if (added && ! engine.isLoading())
        listBox.selectRow (engine.getLastInsertedIndex());
    else if (n == 0)
        listBox.deselectAllRows();
    else if (listBox.getSelectedRow() >= n)
        listBox.selectRow (n - 1);

    listBox.repaint();
    repaint();
}

void ChainView::timerCallback()
{
    const double sr = jmax (1.0, engine.getSampleRate());
    header.setText (String::formatted ("Chain   -   latency %.1f ms   -   plugin CPU %.0f%%",
                                       1000.0 * engine.getTotalLatencySamples() / sr,
                                       engine.getTotalPluginCpu() * 100.0f),
                    dontSendNotification);

    for (int i = 0; i < engine.getNumSlots(); ++i)
        if (auto* row = dynamic_cast<SlotRow*> (listBox.getComponentForRowNumber (i)))
            row->refreshStatus();
}
