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
    };

    /** Message thread. Only plugins that are still in the known-plugin list are used. */
    void rebuild (const KnownPluginList&, std::function<File (const String&)> profileFileFor);

    std::vector<Entry> forRole (ModuleRole) const;
    /** Every module of one plugin (matched by its name, e.g. "Archetype Petrucci X"). */
    std::vector<ModuleSpec> forPlugin (const String& pluginName) const;
    /** Names of the plugins that have modules, sorted. */
    StringArray pluginNames() const;
    bool isEmpty() const noexcept                   { return entries.empty(); }
    int getNumPlugins() const noexcept              { return numPlugins; }
    const StringArray& getUnsupported() const       { return unsupported; }

    /** Amp, cab and EQ from the first plugin that has all three (the default chain). */
    std::optional<std::array<ModuleSpec, 3>> defaultCore() const;

private:
    std::vector<Entry> entries;
    StringArray unsupported;
    int numPlugins = 0;
};
