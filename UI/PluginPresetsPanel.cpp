#include "UI/PluginPresetsPanel.h"

namespace
{
    constexpr int headerH = 40, rowH = 62, gap = 8;
}

/** A folder title ("Neural DSP", "User" ...) or a preset card. */
class PluginPresetsPanel::Row final : public Component
{
public:
    Row (String t, bool header) : text (std::move (t)), isHeader (header) {}

    std::function<void()> onTap;

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        if (isHeader)
        {
            drawFittedLine (g, text.toUpperCase(), r.withTrimmedTop (10.0f), Justification::centredLeft,
                            Theme::font (15.0f, true).withExtraKerningFactor (0.1f), Theme::dim);
            return;
        }

        r = r.reduced (0.5f);
        g.setColour (isMouseButtonDown() ? Theme::accent.withAlpha (0.14f) : Theme::control);
        g.fillRoundedRectangle (r, 14.0f);
        g.setColour (isMouseButtonDown() ? Theme::accent : Theme::outline);
        g.drawRoundedRectangle (r, 14.0f, 1.0f);
        drawFittedLine (g, text, r.reduced (18.0f, 0.0f), Justification::centredLeft, Theme::font (19.0f, true), Theme::text);
    }

    void mouseDown (const MouseEvent&) override    { repaint(); }
    void mouseUp (const MouseEvent& e) override
    {
        repaint();
        if (! isHeader && e.mouseWasClicked() && onTap)
            onTap();
    }

    const String text;
    const bool isHeader;
};

PluginPresetsPanel::PluginPresetsPanel (ModuleCatalog& c) : catalog (c)
{
    view.setViewedComponent (&holder, false);
    view.setScrollBarsShown (true, false);
    view.setScrollOnDragMode (Viewport::ScrollOnDragMode::all);
    addAndMakeVisible (view);

    folderButton.setFontSize (15.0f);
    folderButton.onClick = [this]
    {
        chooser = std::make_unique<FileChooser> ("The \"Neural DSP\" presets folder", PluginPresets::rootFolder());
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                              [safe = SafePointer<PluginPresetsPanel> (this)] (const FileChooser& fc)
        {
            if (safe == nullptr || fc.getResult() == File())
                return;
            PluginPresets::setRootFolder (fc.getResult());
            safe->refresh();
        });
    };
    addAndMakeVisible (folderButton);
}

PluginPresetsPanel::~PluginPresetsPanel() = default;

void PluginPresetsPanel::refresh()
{
    plugins.clear();
    for (auto& name : catalog.pluginNames())
        if (! PluginPresets::list (name).empty())
            plugins.add (name);

    pluginButtons.clear();
    for (auto& name : plugins)
    {
        auto* b = pluginButtons.add (new BarButton (ModuleTypes::shortPluginName (name), true));
        b->setFontSize (18.0f);
        b->onClick = [this, name] { selectPlugin (name); };
        addAndMakeVisible (b);
    }

    selectPlugin (plugins.contains (selected) ? selected : plugins[0]);
}

void PluginPresetsPanel::selectPlugin (const String& name)
{
    selected = name;
    for (int i = 0; i < pluginButtons.size(); ++i)
        pluginButtons[i]->setToggleState (plugins[i] == name, dontSendNotification);

    entries = name.isEmpty() ? std::vector<PluginPresets::Entry>() : PluginPresets::list (name);
    rows.clear();

    String folder = "-";
    for (auto& e : entries)
    {
        if (e.folder != folder)
        {
            folder = e.folder;
            holder.addAndMakeVisible (rows.add (new Row (folder.isEmpty() ? String ("Default") : folder, true)));
        }

        auto* row = rows.add (new Row (e.name, false));
        row->onTap = [this, e, name] { if (onPick) onPick (e, name); };
        holder.addAndMakeVisible (row);
    }

    resized();
    repaint();
}

void PluginPresetsPanel::resized()
{
    auto r = getLocalBounds();
    auto left = r.removeFromLeft (260);
    r.removeFromLeft (18);

    infoArea = r.removeFromTop (48);
    folderButton.setBounds (infoArea.removeFromRight (190).withSizeKeepingCentre (190, 48));
    r.removeFromTop (8);

    for (auto* b : pluginButtons)
    {
        b->setBounds (left.removeFromTop (58));
        left.removeFromTop (8);
    }

    view.setBounds (r);
    layoutRows();
}

void PluginPresetsPanel::layoutRows()
{
    const int w = view.getWidth() - 16;
    const int colW = (w - gap) / 2;
    int y = 0, col = 0;

    for (auto* row : rows)
    {
        if (row->isHeader)
        {
            if (col != 0) { y += rowH + gap; col = 0; }
            row->setBounds (0, y, w, headerH);
            y += headerH + 4;
            continue;
        }

        row->setBounds (col * (colW + gap), y, colW, rowH);
        if (++col == 2) { col = 0; y += rowH + gap; }
    }

    if (col != 0)
        y += rowH + gap;

    holder.setSize (jmax (1, w), jmax (1, y));
}

void PluginPresetsPanel::paint (Graphics& g)
{
    auto info = infoArea.toFloat().withTrimmedRight (200.0f);
    drawFittedLine (g, PluginPresets::rootFolder().getFullPathName(), info, Justification::centredLeft, Theme::font (16.0f, true), Theme::dim);

    if (plugins.isEmpty())
        drawFittedLine (g, catalog.isEmpty() ? "The plugin scan has not found any Neural DSP plugins yet (PLUGINS)"
                                             : "No preset files found in this folder - CHANGE FOLDER points NeuralChain to \"Neural DSP\"",
                        view.getBounds().toFloat().withHeight (80.0f), Justification::centredLeft, Theme::font (19.0f, true), Theme::dim);
}
