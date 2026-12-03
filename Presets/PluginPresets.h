#pragma once
#include "Common.h"

/** The presets that come with (or were saved in) each Neural DSP plugin. The plugins keep them as files:

        C:\ProgramData\Neural DSP\<plugin name>\Default.xml
        C:\ProgramData\Neural DSP\<plugin name>\<folder>\<preset>.xml      (Neural DSP, User, Artists\<name> ...)

    ChainEngine::importPluginPreset turns one into a chain of blocks. */
namespace PluginPresets
{
    struct Entry
    {
        File file;
        String folder;     // "Neural DSP", "User", "Artists / Kiko Loureiro", "" for Default.xml
        String name;       // file name without extension
    };

    /** The "Neural DSP" folder (setting "pluginPresetsFolder" overrides C:\ProgramData\Neural DSP). */
    File rootFolder();
    void setRootFolder (const File&);

    /** Presets of one plugin: Default first, then by folder and name. */
    std::vector<Entry> list (const String& pluginName);
}
