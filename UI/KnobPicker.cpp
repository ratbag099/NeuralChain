#include "UI/KnobPicker.h"
#include "UI/Theme.h"

KnobPicker::KnobPicker (SlotProcessor& s, std::function<void()> cb) : slot (s), changed (std::move (cb))
{
    searchBox.setTextToShowWhenEmpty ("Search parameters...", Theme::dim);
    searchBox.onTextChange = [this] { rebuildList(); };
    addAndMakeVisible (searchBox);

    autoButton.setTooltip ("Pick the most useful-looking parameters automatically");
    autoButton.onClick = [this]
    {
        slot.autoPickCardParams();
        if (changed) changed();
        list.repaint();
        updateInfo();
    };
    addAndMakeVisible (autoButton);

    clearButton.onClick = [this]
    {
        slot.setCardParams ({});
        if (changed) changed();
        list.repaint();
        updateInfo();
    };
    addAndMakeVisible (clearButton);

    infoLabel.setFont (FontOptions (12.5f));
    infoLabel.setColour (Label::textColourId, Theme::dim);
    addAndMakeVisible (infoLabel);

    list.setRowHeight (24);
    addAndMakeVisible (list);

    rebuildList();
    updateInfo();
    setSize (420, 540);
}

KnobPicker::~KnobPicker()
{
    list.setModel (nullptr);
}

void KnobPicker::resized()
{
    auto r = getLocalBounds().reduced (10);

    auto top = r.removeFromTop (26);
    clearButton.setBounds (top.removeFromRight (64));
    top.removeFromRight (4);
    autoButton.setBounds (top.removeFromRight (84));
    top.removeFromRight (6);
    searchBox.setBounds (top);

    r.removeFromTop (6);
    infoLabel.setBounds (r.removeFromTop (20));
    r.removeFromTop (4);
    list.setBounds (r);
}

void KnobPicker::paint (Graphics& g)
{
    g.fillAll (findColour (ResizableWindow::backgroundColourId));
}

void KnobPicker::rebuildList()
{
    shown.clear();

    if (auto* inner = slot.getInner())
    {
        const auto filter = searchBox.getText().trim();
        const auto& params = inner->getParameters();

        for (int i = 0; i < params.size(); ++i)
            if (filter.isEmpty() || params[i]->getName (64).containsIgnoreCase (filter))
                shown.push_back (i);
    }

    list.updateContent();
    list.repaint();
}

void KnobPicker::updateInfo()
{
    infoLabel.setText ("Tick up to " + String (SlotProcessor::maxCardParams) + " parameters  -  "
                           + String ((int) slot.getCardParams().size()) + " on the card",
                       dontSendNotification);
    infoLabel.setColour (Label::textColourId, Theme::dim);
}

void KnobPicker::paintListBoxItem (int row, Graphics& g, int width, int height, bool)
{
    if (! isPositiveAndBelow (row, (int) shown.size()) || slot.getInner() == nullptr)
        return;

    const int index = shown[(size_t) row];
    const auto& params = slot.getInner()->getParameters();
    if (! isPositiveAndBelow (index, params.size()))
        return;

    const auto& cards = slot.getCardParams();
    const bool ticked = std::find (cards.begin(), cards.end(), index) != cards.end();

    if (row % 2 == 1)
        g.fillAll (Colours::white.withAlpha (0.025f));

    auto box = Rectangle<float> (8.0f, (height - 14.0f) * 0.5f, 14.0f, 14.0f);
    g.setColour (ticked ? Theme::accent : Theme::outline);
    g.drawRoundedRectangle (box, 3.0f, 1.2f);

    if (ticked)
    {
        g.setColour (Theme::accent);
        g.fillRoundedRectangle (box.reduced (3.0f), 2.0f);
    }

    g.setColour (ticked ? Theme::text : Theme::dim);
    g.setFont (FontOptions (13.0f));
    g.drawText (params[index]->getName (64), 30, 0, width - 36, height, Justification::centredLeft, true);
}

void KnobPicker::listBoxItemClicked (int row, const MouseEvent&)
{
    if (isPositiveAndBelow (row, (int) shown.size()))
        toggle (shown[(size_t) row]);
}

void KnobPicker::toggle (int parameterIndex)
{
    auto cards = slot.getCardParams();
    auto it = std::find (cards.begin(), cards.end(), parameterIndex);

    if (it != cards.end())
    {
        cards.erase (it);
    }
    else
    {
        if ((int) cards.size() >= SlotProcessor::maxCardParams)
        {
            infoLabel.setText ("Maximum of " + String (SlotProcessor::maxCardParams) + " knobs per card - untick one first",
                               dontSendNotification);
            infoLabel.setColour (Label::textColourId, Theme::warn);
            return;
        }

        cards.push_back (parameterIndex);
    }

    slot.setCardParams (std::move (cards));
    if (changed) changed();
    list.repaint();
    updateInfo();
}

//==============================================================================
KnobPickerWindow::KnobPickerWindow (SlotProcessor& slot, std::function<void()> onSelectionChanged,
                                    std::function<void()> onCloseRequested)
    : DocumentWindow (slot.getDescription().name + " - choose knobs",
                      LookAndFeel::getDefaultLookAndFeel().findColour (ResizableWindow::backgroundColourId),
                      DocumentWindow::closeButton),
      onClose (std::move (onCloseRequested))
{
    setUsingNativeTitleBar (true);
    setContentOwned (new KnobPicker (slot, std::move (onSelectionChanged)), true);
    setResizable (true, false);
    centreWithSize (getWidth(), getHeight());
    setVisible (true);
    toFront (true);
}
