#include "Presets/ChainFile.h"
#include "Settings/AppSettings.h"

namespace ChainFile
{
    bool save (const ChainEngine& engine, const File& file)
    {
        if (engine.isLoading())
            return false;   // a half-loaded chain would overwrite the file with missing slots

        if (auto xml = engine.createXml())
            return file.replaceWithText (xml->toString());   // written via a temp file, so it is atomic

        return false;
    }

    String load (ChainEngine& engine, const File& file)
    {
        if (! file.existsAsFile())
            return "File not found: " + file.getFullPathName();

        auto xml = parseXML (file);
        if (xml == nullptr || xml->getTagName() != "NeuralChain")
            return "Not a valid NeuralChain file: " + file.getFileName();

        engine.loadFromXml (*xml);
        return {};
    }

    bool autosave (const ChainEngine& engine)
    {
        return save (engine, AppSettings::get().getAutosaveFile());
    }

    bool restoreAutosave (ChainEngine& engine)
    {
        const auto f = AppSettings::get().getAutosaveFile();
        return f.existsAsFile() && load (engine, f).isEmpty();
    }
}
