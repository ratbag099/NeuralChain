#pragma once
#include "Common.h"
#include "Modules/ModuleCatalog.h"
#include "Presets/PluginPresets.h"
#include "UI/Widgets.h"

/** The presets of the installed Neural DSP plugins (their own factory, artist and user presets). Pick a plugin on
    the left, tap a preset: NeuralChain builds the chain from it - one block per pedal that is on, amp, cab and EQ -
    with the preset's settings, gate, transpose and doubler. The search field above the presets filters them. */
class PluginPresetsPanel final : public Component
{
public:
    explicit PluginPresetsPanel (ModuleCatalog&);
    ~PluginPresetsPanel() override;

    /** Rescans the folder (called when the drawer opens). */
    void refresh();

    std::function<void (const PluginPresets::Entry&, const String& pluginName)> onPick;

    void resized() override;
    void paint (Graphics&) override;

private:
    class Row;
    void selectPlugin (const String&);
    void layoutRows();

    ModuleCatalog& catalog;
    StringArray plugins;
    String selected;
    std::vector<PluginPresets::Entry> entries;

    OwnedArray<BarButton> pluginButtons;
    BarButton folderButton { "CHANGE FOLDER" };
    TextEditor search;                      // filters the selected plugin's presets (name and folder, every word)
    int shownCount = 0;
    Viewport view;
    Component holder;
    OwnedArray<Row> rows;
    std::unique_ptr<FileChooser> chooser;
    Rectangle<int> infoArea, pathArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginPresetsPanel)
};
