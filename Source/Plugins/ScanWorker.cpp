#include "Plugins/ScanWorker.h"

namespace ScanWorker
{
    bool isWorkerCommandLine (const String& commandLine)
    {
        return commandLine.contains (flag);
    }

    int run (const String& commandLine)
    {
        const auto tokens = StringArray::fromTokens (commandLine, " ", "\"");
        const int i = tokens.indexOf (flag);

        if (i < 0 || i + 2 >= tokens.size())
            return 2;

        const auto pluginPath = tokens[i + 1].unquoted().trim();
        const File resultFile (tokens[i + 2].unquoted().trim());

        AudioPluginFormatManager formats;
        formats.addFormat (new VST3PluginFormat());

        OwnedArray<PluginDescription> found;

        for (int f = 0; f < formats.getNumFormats(); ++f)
            formats.getFormat (f)->findAllTypesForFile (found, pluginPath);

        if (found.isEmpty())
            return 1;

        XmlElement root ("PLUGINS");
        for (auto* d : found)
            root.addChildElement (d->createXml().release());

        return root.writeTo (resultFile) ? 0 : 3;
    }
}
