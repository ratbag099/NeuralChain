#include "Modules/ModuleCatalog.h"
#include "Modules/NdspModel.h"
#include "Native/NativeBlocks.h"

std::vector<ModuleCatalog::Entry> ModuleCatalog::nativeEntries()
{
    std::vector<Entry> out;

    auto add = [&out] (NativeBlock::Kind kind, ModuleRole role, const String& section, const String& effectTag,
                       const String& effectType, const String& label, bool hidden = false)
    {
        Entry e;
        e.spec.plugin = NativeBlock::describe (kind);
        e.spec.role = role;
        e.spec.sectionTag = section;
        e.spec.effectTag = effectTag;
        e.spec.effectType = effectType;
        e.spec.label = label;
        e.hidden = hidden;
        out.push_back (e);
    };

    add (NativeBlock::Kind::nam, ModuleRole::amp, "nam", {}, {}, "NAM Amp");
    add (NativeBlock::Kind::nam, ModuleRole::pre, "nam", "namPedal", "drive", "NAM Pedal");
    add (NativeBlock::Kind::ir, ModuleRole::cab, "ir", {}, {}, "IR Cab");
    add (NativeBlock::Kind::volume, ModuleRole::post, "volume", "nativeVolume", "volume", "Volume Pedal");
    add (NativeBlock::Kind::eq, ModuleRole::pre, "nativeEq", "nativeEqPre", "eq", "EQ");
    add (NativeBlock::Kind::eq, ModuleRole::post, "nativeEq", "nativeEqPost", "eq", "EQ");
    // replaced by the EQ block: old presets keep their Utility blocks, new ones do not get it offered
    add (NativeBlock::Kind::utility, ModuleRole::pre, "utility", "nativeUtility", "utility", "Utility", true);
    return out;
}

void ModuleCatalog::rebuild (const KnownPluginList& known, std::function<File (const String&)> profileFileFor)
{
    entries.clear();
    unsupported.clear();
    numPlugins = 0;

    StringArray files;
    for (auto& d : known.getTypes())
        files.addIfNotAlreadyThere (d.fileOrIdentifier);

    for (auto& file : files)
    {
        auto xml = parseXML (profileFileFor (file));
        if (xml == nullptr)
            continue;

        for (auto* profile : xml->getChildWithTagNameIterator ("PROFILE"))
        {
            PluginDescription desc;
            auto* d = profile->getChildByName ("PLUGIN");
            auto* stateXml = profile->getChildByName ("STATE");

            if (d == nullptr || ! desc.loadFromXml (*d) || stateXml == nullptr)
                continue;

            MemoryBlock state;
            state.fromBase64Encoding (stateXml->getStringAttribute ("data"));
            auto decoded = NdspModel::decode (state);

            if (! decoded)
            {
                unsupported.addIfNotAlreadyThere (desc.name);
                continue;
            }

            const auto info = NdspModel::analyse (*decoded->model);
            if (! info.supported)
            {
                unsupported.addIfNotAlreadyThere (desc.name);
                continue;
            }

            ++numPlugins;

            for (auto& section : info.sections)
            {
                if (! section.role)
                    continue;

                const auto role = *section.role;

                if (ModuleTypes::isCore (role))
                {
                    Entry e;
                    e.spec.plugin = desc;
                    e.spec.role = role;
                    e.spec.sectionTag = section.tag;

                    if (role == ModuleRole::amp)
                        for (auto& v : NdspModel::ampVariants (*decoded->model))
                            e.variants.add (NdspModel::variantTitle (v));

                    entries.push_back (e);
                    continue;
                }

                if (section.whole)
                {
                    Entry e;
                    e.spec.plugin = desc;
                    e.spec.role = role;
                    e.spec.sectionTag = section.tag;
                    e.spec.effectType = section.type;
                    entries.push_back (e);
                    continue;
                }

                for (auto& child : section.children)
                {
                    Entry e;
                    e.spec.plugin = desc;
                    e.spec.role = role;
                    e.spec.sectionTag = section.tag;
                    e.spec.effectTag = child.tag;
                    e.spec.effectType = child.type;
                    entries.push_back (e);
                }
            }
        }
    }

    for (auto& e : nativeEntries())
        entries.push_back (e);

    std::stable_sort (entries.begin(), entries.end(), [] (const Entry& a, const Entry& b)
    {
        if (a.spec.effectType != b.spec.effectType)
            return a.spec.effectType < b.spec.effectType;
        return a.spec.plugin.name.compareNatural (b.spec.plugin.name) < 0;
    });

    sendChangeMessage();
}

std::vector<ModuleCatalog::Entry> ModuleCatalog::forRole (ModuleRole role) const
{
    std::vector<Entry> out;
    for (auto& e : entries)
        if (e.spec.role == role)
            out.push_back (e);
    return out;
}

std::vector<ModuleSpec> ModuleCatalog::defaultCore() const
{
    StringArray plugins;
    for (auto& e : entries)
        if (! e.spec.isNative())
            plugins.addIfNotAlreadyThere (e.spec.plugin.fileOrIdentifier);
    plugins.sortNatural();

    for (auto& p : plugins)
    {
        std::optional<ModuleSpec> amp, cab, eq;

        for (auto& e : entries)
            if (e.spec.plugin.fileOrIdentifier == p)
            {
                if (e.spec.role == ModuleRole::amp && ! amp) amp = e.spec;
                if (e.spec.role == ModuleRole::cab && ! cab) cab = e.spec;
                if (e.spec.role == ModuleRole::eq && ! eq)   eq = e.spec;
            }

        if (amp && cab && eq)
            return { *amp, *cab, *eq };
    }

    // no Neural DSP plugins (e.g. Linux): a NAM amp into an IR cab
    std::vector<ModuleSpec> natives;
    for (auto& e : nativeEntries())
        if (e.spec.role == ModuleRole::amp || e.spec.role == ModuleRole::cab)
            natives.push_back (e.spec);
    return natives;
}

std::vector<ModuleSpec> ModuleCatalog::forPlugin (const String& pluginName) const
{
    std::vector<ModuleSpec> out;
    for (auto& e : entries)
        if (e.spec.plugin.name.equalsIgnoreCase (pluginName))
            out.push_back (e.spec);
    return out;
}

StringArray ModuleCatalog::pluginNames() const
{
    StringArray names;
    for (auto& e : entries)
        if (! e.spec.isNative())
            names.addIfNotAlreadyThere (e.spec.plugin.name);
    names.sortNatural();
    return names;
}
