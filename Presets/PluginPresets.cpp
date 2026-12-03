#include "Presets/PluginPresets.h"
#include "Settings/AppSettings.h"

namespace PluginPresets
{
    File rootFolder()
    {
        const auto custom = AppSettings::get().getValue ("pluginPresetsFolder", {}).toString();
        if (custom.isNotEmpty() && File::isAbsolutePath (custom) && File (custom).isDirectory())
            return File (custom);

        return File::getSpecialLocation (File::commonApplicationDataDirectory).getChildFile ("Neural DSP");
    }

    void setRootFolder (const File& f)
    {
        AppSettings::get().setValue ("pluginPresetsFolder", f.getFullPathName());
    }

    std::vector<Entry> list (const String& pluginName)
    {
        std::vector<Entry> out;
        const auto dir = rootFolder().getChildFile (pluginName);
        if (! dir.isDirectory())
            return out;

        for (const auto& f : dir.findChildFiles (File::findFiles, true, "*.xml"))
        {
            Entry e;
            e.file = f;
            e.name = f.getFileNameWithoutExtension();
            e.folder = f.getParentDirectory() == dir ? String()
                                                     : f.getParentDirectory().getRelativePathFrom (dir).replaceCharacter ('\\', '/').replace ("/", " / ");
            out.push_back (e);
        }

        std::sort (out.begin(), out.end(), [] (const Entry& a, const Entry& b)
        {
            const bool da = a.folder.isEmpty(), db = b.folder.isEmpty();
            if (da != db)                 return da;
            if (a.folder != b.folder)     return a.folder.compareNatural (b.folder) < 0;
            return a.name.compareNatural (b.name) < 0;
        });
        return out;
    }
}
