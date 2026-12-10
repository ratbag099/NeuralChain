#include "Plugins/ScanWorker.h"
#include "Modules/NdspModel.h"
#include "Modules/ParamBinding.h"

namespace ScanWorker
{
    bool isWorkerCommandLine (const String& commandLine)
    {
        return commandLine.contains (flag) || commandLine.contains (profileFlag);
    }

    String describeExitCode (uint32 code)
    {
        switch (code)
        {
            case 0xC0DE0001u: return "the plugin crashed while loading";
            case 0xC0000005u: return "access violation while loading";
            case 0xC0000409u: return "the plugin aborted (fast-fail / stack buffer overrun)";
            case 0xC0000135u: return "a DLL the plugin needs is missing";
            case 0xC0000142u: return "a DLL the plugin needs failed to initialise";
            case 0xC000007Bu: return "wrong architecture (32-bit plugin or DLL)";
            case 0xC00000FDu: return "stack overflow while loading";
            case 0xC0000374u: return "heap corruption while loading";
            case 3u:          return "the plugin called abort()";
            case (uint32) resultWriteFailed: return "the scanner could not write its result file";
            default:          return "the scanner process ended with code 0x" + String::toHexString ((int) code);
        }
    }

    static int scanPlugin (const String& pluginPath, const File& resultFile)
    {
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

        return root.writeTo (resultFile) ? 0 : resultWriteFailed;
    }

    static void collectAttributes (XmlElement& e, StringArray& out)
    {
        for (int i = 0; i < e.getNumAttributes(); ++i)
            out.addIfNotAlreadyThere (e.getAttributeName (i));

        for (auto* c : e.getChildIterator())
            collectAttributes (*c, out);
    }

    static int profilePlugin (const String& pluginPath, const File& resultFile)
    {
        AudioPluginFormatManager formats;
        formats.addFormat (new VST3PluginFormat());

        OwnedArray<PluginDescription> types;
        for (int f = 0; f < formats.getNumFormats(); ++f)
            formats.getFormat (f)->findAllTypesForFile (types, pluginPath);

        if (types.isEmpty())
            return 1;

        XmlElement root ("PROFILES");
        root.setAttribute ("version", profileVersion);
        root.setAttribute ("fileTime", String (File (pluginPath).getLastModificationTime().toMilliseconds()));

        for (auto* type : types)
        {
            auto* profile = root.createNewChildElement ("PROFILE");
            profile->addChildElement (type->createXml().release());

            String error;
            auto instance = formats.createPluginInstance (*type, 48000.0, 512, error);

            if (instance == nullptr)
            {
                profile->setAttribute ("error", error.isNotEmpty() ? error : String ("could not create the plugin"));
                continue;
            }

            MemoryBlock state;
            instance->getStateInformation (state);
            profile->createNewChildElement ("STATE")->setAttribute ("data", state.toBase64Encoding());

            // Host parameters: kept for diagnostics and to tune the state <-> parameter matching
            auto* params = profile->createNewChildElement ("PARAMS");
            const auto& all = instance->getParameters();

            for (int i = 0; i < all.size(); ++i)
            {
                auto* p = all[i];
                auto* e = params->createNewChildElement ("P");
                e->setAttribute ("i", i);

                if (auto* hosted = dynamic_cast<HostedAudioProcessorParameter*> (p))
                    e->setAttribute ("id", hosted->getParameterID());

                e->setAttribute ("name", p->getName (256));
                e->setAttribute ("label", p->getLabel());
                e->setAttribute ("steps", p->getNumSteps());
                e->setAttribute ("discrete", p->isDiscrete());
                e->setAttribute ("bool", p->isBoolean());
                e->setAttribute ("automatable", p->isAutomatable());
                e->setAttribute ("default", (double) p->getDefaultValue());
                e->setAttribute ("value", (double) p->getValue());
                e->setAttribute ("text", p->getText (p->getValue(), 64));

                const int steps = p->getNumSteps();
                if (p->isDiscrete() && steps > 1 && steps <= 64)
                {
                    StringArray choices;
                    for (int k = 0; k < steps; ++k)
                        choices.add (p->getText ((float) k / (float) (steps - 1), 64));
                    e->setAttribute ("choices", choices.joinIntoString ("|"));
                }
            }

            if (auto decoded = NdspModel::decode (state))
            {
                StringArray attrs;
                if (auto* p = NdspModel::parametersOf (*decoded->model))
                    collectAttributes (*p, attrs);

                ParamBinding binding (*instance);
                const auto stats = binding.statsFor (attrs);

                StringArray unbound;
                for (auto& a : attrs)
                    if (binding.find (a) == nullptr)
                        unbound.add (a);

                auto* b = profile->createNewChildElement ("BINDING");
                b->setAttribute ("byId", stats.byId);
                b->setAttribute ("byName", stats.byName);
                b->setAttribute ("unbound", stats.unbound);
                b->addTextElement (unbound.joinIntoString (" "));
                profile->setAttribute ("model", "appModel");
            }
            else
            {
                profile->setAttribute ("model", "unsupported");
            }
        }

        return root.writeTo (resultFile) ? 0 : resultWriteFailed;
    }

    int run (const String& commandLine)
    {
        const auto tokens = StringArray::fromTokens (commandLine, " ", "\"");
        const bool profile = tokens.contains (profileFlag);
        const int i = tokens.indexOf (profile ? profileFlag : flag);

        if (i < 0 || i + 2 >= tokens.size())
            return 2;

        const auto pluginPath = tokens[i + 1].unquoted().trim();
        const File resultFile (tokens[i + 2].unquoted().trim());

        return profile ? profilePlugin (pluginPath, resultFile)
                       : scanPlugin (pluginPath, resultFile);
    }
}
