#include "UI/ParameterPanel.h"
#include "UI/ParamText.h"
#include "UI/Theme.h"

//==============================================================================
class ParameterPanel::ParamRow final : public Component
{
public:
    explicit ParamRow (AudioProcessorParameter& p) : param (p), paramName (p.getName (64))
    {
        nameLabel.setText (paramName, dontSendNotification);
        nameLabel.setMinimumHorizontalScale (0.8f);
        addAndMakeVisible (nameLabel);

        slider.setSliderStyle (Slider::LinearHorizontal);
        slider.setTextBoxStyle (Slider::NoTextBox, true, 0, 0);

        const int steps = p.getNumSteps();
        const bool discrete = p.isDiscrete() && steps > 1 && steps < 1000;
        slider.setRange (0.0, 1.0, discrete ? 1.0 / (steps - 1) : 0.0);
        slider.setValue (p.getValue(), dontSendNotification);

        slider.onDragStart = [this] { param.beginChangeGesture(); };
        slider.onDragEnd   = [this] { param.endChangeGesture(); };
        slider.onValueChange = [this]
        {
            param.setValueNotifyingHost ((float) slider.getValue());
            updateText();
        };
        addAndMakeVisible (slider);

        valueLabel.setJustificationType (Justification::centredRight);
        valueLabel.setMinimumHorizontalScale (0.7f);
        addAndMakeVisible (valueLabel);

        updateText();
    }

    const String& getParamName() const     { return paramName; }

    /** Polled from the panel's timer. We deliberately do not use AudioProcessorParameter::Listener: plugins call it
        from the audio thread, and posting UI messages from there causes dropouts. */
    void refresh()
    {
        if (slider.isMouseButtonDown())
            return;

        const double v = (double) param.getValue();
        if (v != slider.getValue())
        {
            slider.setValue (v, dontSendNotification);
            updateText();
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (4, 2);
        nameLabel.setBounds (r.removeFromLeft (proportionOfWidth (0.36f)));
        valueLabel.setBounds (r.removeFromRight (proportionOfWidth (0.22f)));
        slider.setBounds (r);
    }

private:
    void updateText()
    {
        valueLabel.setText (ParamText::format (param, (float) slider.getValue()), dontSendNotification);
    }

    AudioProcessorParameter& param;
    String paramName;
    Label nameLabel, valueLabel;
    Slider slider;
};

//==============================================================================
class ParameterPanel::Content final : public Component
{
public:
    struct Group
    {
        String name;
        std::vector<AudioProcessorParameter*> params;
    };

    void build (const std::vector<Group>& groups)
    {
        items.clear();
        rows.clear();

        for (auto& g : groups)
        {
            items.push_back ({ true, g.name, nullptr, true });

            for (auto* p : g.params)
            {
                auto* row = rows.add (new ParamRow (*p));
                addAndMakeVisible (row);
                items.push_back ({ false, {}, row, true });
            }
        }
    }

    void applyFilter (const String& text)
    {
        int headerIndex = -1;
        bool anyVisible = false;

        for (size_t i = 0; i < items.size(); ++i)
        {
            auto& it = items[i];

            if (it.isHeader)
            {
                if (headerIndex >= 0)
                    items[(size_t) headerIndex].visible = anyVisible;

                headerIndex = (int) i;
                anyVisible = false;
            }
            else
            {
                it.visible = text.isEmpty()
                          || it.row->getParamName().containsIgnoreCase (text)
                          || items[(size_t) headerIndex].text.containsIgnoreCase (text);
                it.row->setVisible (it.visible);
                anyVisible = anyVisible || it.visible;
            }
        }

        if (headerIndex >= 0)
            items[(size_t) headerIndex].visible = anyVisible;

        layoutRows (getWidth());
    }

    /** Refreshes only the rows that are currently scrolled into view. */
    void refreshVisible (Rectangle<int> viewArea)
    {
        for (auto& it : items)
            if (! it.isHeader && it.visible && it.row->getBounds().intersects (viewArea))
                it.row->refresh();
    }

    void layoutRows (int width)
    {
        int y = 0;

        for (auto& it : items)
        {
            if (! it.visible)
                continue;

            if (it.isHeader)
            {
                it.headerBounds = { 0, y, width, 24 };
                y += 24;
            }
            else
            {
                it.row->setBounds (0, y, width, 26);
                y += 26;
            }
        }

        setSize (width, jmax (y, 1));
        repaint();
    }

    /** Groups come from the plugin's own parameter tree (VST3 units). A big flat group is split by name prefix. */
    static std::vector<Group> collectGroups (AudioProcessor& processor)
    {
        std::vector<Group> groups;
        collect (processor.getParameterTree(), {}, groups);
        splitFlatGroups (groups);
        return groups;
    }

    void paint (Graphics& g) override
    {
        for (auto& it : items)
        {
            if (! it.isHeader || ! it.visible)
                continue;

            g.setColour (findColour (ResizableWindow::backgroundColourId).brighter (0.15f));
            g.fillRect (it.headerBounds);
            g.setColour (findColour (Label::textColourId));
            g.setFont (FontOptions (13.0f, Font::bold));
            g.drawText (it.text, it.headerBounds.reduced (6, 0), Justification::centredLeft, true);
        }
    }

private:
    struct Item
    {
        bool isHeader;
        String text;
        ParamRow* row;
        bool visible;
        Rectangle<int> headerBounds;
    };

    static void collect (const AudioProcessorParameterGroup& g, const String& path, std::vector<Group>& out)
    {
        const size_t index = out.size();
        out.push_back ({ path.isEmpty() ? String ("Parameters") : path, {} });

        std::vector<const AudioProcessorParameterGroup*> subGroups;

        for (const auto& entry : g)
        {
            const auto* node = std::addressof (*entry);   // works whether children are raw or owning pointers

            if (auto* p = node->getParameter())
                out[index].params.push_back (p);
            else if (auto* sub = node->getGroup())
                subGroups.push_back (sub);
        }

        for (auto* sub : subGroups)
            collect (*sub, path.isEmpty() ? sub->getName() : path + " / " + sub->getName(), out);

        if (out[index].params.empty())
            out.erase (out.begin() + (std::ptrdiff_t) index);
    }

    static String prefixOf (const String& name)
    {
        const int idx = name.indexOfAnyOf (" :_-./", 2);
        return idx > 1 ? name.substring (0, idx) : String();
    }

    static void splitFlatGroups (std::vector<Group>& groups)
    {
        std::vector<Group> result;

        for (auto& g : groups)
        {
            if (g.params.size() <= 16)
            {
                result.push_back (std::move (g));
                continue;
            }

            std::map<String, int> counts;
            for (auto* p : g.params)
                ++counts[prefixOf (p->getName (64))];

            std::vector<Group> subs;
            std::map<String, size_t> subIndex;
            Group other { g.name + " / Other", {} };

            for (auto* p : g.params)
            {
                const auto prefix = prefixOf (p->getName (64));

                if (prefix.isEmpty() || counts[prefix] < 2)
                {
                    other.params.push_back (p);
                    continue;
                }

                auto it = subIndex.find (prefix);
                if (it == subIndex.end())
                {
                    it = subIndex.emplace (prefix, subs.size()).first;
                    subs.push_back ({ g.name + " / " + prefix, {} });
                }

                subs[it->second].params.push_back (p);
            }

            for (auto& s : subs)
                result.push_back (std::move (s));

            if (! other.params.empty())
                result.push_back (std::move (other));
        }

        groups = std::move (result);
    }

    std::vector<Item> items;
    OwnedArray<ParamRow> rows;
};

//==============================================================================
ParameterPanel::ParameterPanel()
{
    titleLabel.setFont (FontOptions (15.0f, Font::bold));
    titleLabel.setText ("Parameters", dontSendNotification);
    addAndMakeVisible (titleLabel);

    statusLabel.setColour (Label::textColourId, Colours::orange);
    addAndMakeVisible (statusLabel);

    guiButton.setEnabled (false);
    guiButton.onClick = [this] { if (onToggleGui) onToggleGui(); };
    addAndMakeVisible (guiButton);

    searchBox.setTextToShowWhenEmpty ("Search parameters...", Colours::grey);
    searchBox.onTextChange = [this]
    {
        if (content != nullptr)
            content->applyFilter (searchBox.getText().trim());
    };
    addAndMakeVisible (searchBox);

    viewport.setScrollBarsShown (true, false);
    viewport.setScrollOnDragMode (Viewport::ScrollOnDragMode::all);
    addAndMakeVisible (viewport);
}

ParameterPanel::~ParameterPanel()
{
    stopTimer();
    viewport.setViewedComponent (nullptr, false);
}

void ParameterPanel::timerCallback()
{
    if (content != nullptr && isShowing())
        content->refreshVisible (viewport.getViewArea());
}

void ParameterPanel::setSlot (SlotProcessor* newSlot)
{
    stopTimer();
    viewport.setViewedComponent (nullptr, false);
    content.reset();
    slot = newSlot;
    searchBox.clear();
    statusLabel.setText ({}, dontSendNotification);

    if (slot == nullptr)
    {
        titleLabel.setText ("Parameters", dontSendNotification);
        guiButton.setEnabled (false);
        resized();
        return;
    }

    titleLabel.setText (slot->getDescription().name + " - parameters", dontSendNotification);
    guiButton.setEnabled (slot->getInner() != nullptr);

    if (slot->isPlaceholder())
    {
        statusLabel.setText (slot->getErrorText(), dontSendNotification);
        resized();
        return;
    }

    content = std::make_unique<Content>();
    content->build (Content::collectGroups (*slot->getInner()));
    viewport.setViewedComponent (content.get(), false);
    resized();
    startTimerHz (12);
}

void ParameterPanel::resized()
{
    auto r = getLocalBounds();

    auto top = r.removeFromTop (28);
    guiButton.setBounds (top.removeFromRight (100));
    titleLabel.setBounds (top);

    statusLabel.setBounds (r.removeFromTop (statusLabel.getText().isEmpty() ? 0 : 38));
    searchBox.setBounds (r.removeFromTop (26).reduced (0, 1));
    r.removeFromTop (4);
    viewport.setBounds (r);

    if (content != nullptr)
        content->layoutRows (viewport.getMaximumVisibleWidth());
}

void ParameterPanel::paint (Graphics& g)
{
    if (slot == nullptr)
    {
        g.setColour (findColour (Label::textColourId).withAlpha (0.5f));
        g.setFont (FontOptions (15.0f));
        g.drawFittedText ("Select a slot in the chain to see its parameters.",
                          getLocalBounds().withTrimmedTop (60), Justification::centredTop, 2);
    }
}
