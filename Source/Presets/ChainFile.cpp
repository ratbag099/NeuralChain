#include "Presets/ChainFile.h"
#include "Settings/AppSettings.h"

namespace ChainFile
{
    bool writeXml (const XmlElement& xml, const File& file)
    {
        // not File::replaceWithText: it does not check the write, so a full disk would replace a good file with a cut one
        const auto text = xml.toString();
        const auto numBytes = text.getNumBytesAsUTF8();

        TemporaryFile temp (file, TemporaryFile::useHiddenFile);
        {
            FileOutputStream out (temp.getFile());
            if (! out.openedOk() || ! out.write (text.toRawUTF8(), numBytes))
                return false;
        }

        return temp.getFile().getSize() == (int64) numBytes && temp.overwriteTargetFileWithTemporary();
    }

    bool save (const ChainEngine& engine, const File& file)
    {
        if (engine.isLoading())
            return false;   // a half-loaded chain would overwrite the file with missing slots

        if (auto xml = engine.createXml())
            return writeXml (*xml, file);

        return false;
    }

    String load (ChainEngine& engine, const File& file)
    {
        if (! file.existsAsFile())
            return "File not found: " + file.getFullPathName();

        auto xml = parseXML (file);
        if (xml == nullptr || xml->getTagName() != "NeuralChain")
            return "Not a valid NeuralChain file: " + file.getFileName();

        return engine.loadFromXml (*xml);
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
