#pragma once
#include "Common.h"
#include "Modules/ModuleTypes.h"

/** Every module available across the installed Neural DSP plugins, built from the plugin profiles. */
class ModuleCatalog : public ChangeBroadcaster
{
public:
    struct Entry
    {
        ModuleSpec spec;
        StringArray variants;    // amp: amp variants ("Clean", "Rhythm" ...)
        bool hidden = false;     // still loads in old presets, but not offered in the block picker (Utility)
    };

    /** Message thread. Only plugins that are still in the known-plugin list are used. */
    void rebuild (const KnownPluginList&, std::function<File (const String&)> profileFileFor);

    std::vector<Entry> forRole (ModuleRole) const;
    /** Every module of one plugin (matched by its name, e.g. "Archetype Petrucci X"). */
    std::vector<ModuleSpec> forPlugin (const String& pluginName) const;
    /** Names of the plugins that have modules, sorted. */
    StringArray pluginNames() const;
    /** True if no Neural DSP plugin has been found (the built-in blocks are always there). */
    bool isEmpty() const noexcept                   { return numPlugins == 0; }
    int getNumPlugins() const noexcept              { return numPlugins; }
    const StringArray& getUnsupported() const       { return unsupported; }

    /** Amp, cab and EQ from the first plugin that has all three (the default chain); without Neural DSP plugins:
        a NAM amp and an IR cab. */
    std::vector<ModuleSpec> defaultCore() const;

    /** The built-in blocks: NAM capture (as an amp or a pedal) and IR cab. Always available. */
    static std::vector<Entry> nativeEntries();

private:
    std::vector<Entry> entries;
    StringArray unsupported;
    int numPlugins = 0;
};
