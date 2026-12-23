#include "Presets/SessionFile.h"
#include "Settings/AppSettings.h"

namespace SessionFile
{
    namespace
    {
        constexpr int formatVersion = 1;
        const String manifestName = "session.xml";

        /** Settings that travel: how you play, not where things are on this computer. Left out on purpose: the
            audio device, every folder, window state, plugin scan / process settings, MIDI input names, the click's
            output channel, touch mode (a property of the screen) and the TONE3000 sign-in. */
        const StringArray& portableKeys()
        {
            static const StringArray keys {
                "addRigWithAmp", "autoArrange", "autoSaveOnSwitch", "cabsOff", "currentPreset", "currentPresetName",
                "darkTheme", "footMode", "gapless", "gearView", "jamTakesTempo", "keepOneOfEach", "levelTarget",
                "loopEndTrimMs", "loopJoinMs", "loopLock", "loopMaxSeconds", "loopSync",
                "metAccent", "metBeats", "metBpm", "metSound", "metVolume",
                "midiChannel", "midiClockTempo", "midiHoldMs", "midiPcLoadsPreset", "midiSwitchCCsSet",
                "midiSwitchCC1", "midiSwitchCC2", "midiSwitchCC3", "midiSwitchCC4", "midiSwitchCC5", "midiSwitchCC6",
                "midiToggleSwitches", "outputEq", "shareInstances", "spareInstances", "spillover",
                "tunerRef", "tunerStrings", "tunerTuning",
                "gateGlobal", "globalGateOn", "globalGateDb", "transposeGlobal", "globalTranspose" };
            return keys;
        }

        File dataDir()          { return AppSettings::get().getDataDir(); }
        File presetsDir()       { return AppSettings::get().getPresetsDir(); }
        File setlistsFile()     { return presetsDir().getSiblingFile ("setlists.xml"); }
        File autosaveFile()     { return AppSettings::get().getAutosaveFile(); }
        File pendingDir()       { return dataDir().getChildFile ("pending-session"); }

        Array<File> presetFiles (const File& dir)
        {
            auto files = dir.findChildFiles (File::findFiles, false, "*.nchain");
            files.sort();
            return files;
        }

        bool isNamFile (const File& f)  { return f.hasFileExtension ("nam"); }

        /** NAM / IR folder of this computer, as the captures panel picks it. */
        File captureFolder (bool nam)
        {
            const auto saved = AppSettings::get().getValue (nam ? "namFolder" : "irFolder", String()).toString();
            if (saved.isNotEmpty() && File (saved).isDirectory())
                return File (saved);
            return File::getSpecialLocation (File::userDocumentsDirectory).getChildFile (nam ? "NAM" : "IRs");
        }

        /** Calls 'fn' with the decoded block state (<NeuralChainBlock file=...>) of every built-in block in a chain
            file's XML; if 'fn' returns true, the changed state is written back. Returns true if anything changed. */
        bool forEachNativeState (XmlElement& xml, const std::function<bool (XmlElement&)>& fn)
        {
            bool changed = false;

            for (auto* e : xml.getChildIterator())
            {
                if (e->hasAttribute ("state"))
                {
                    MemoryBlock state;
                    if (state.fromBase64Encoding (e->getStringAttribute ("state")) && state.getSize() > 8)
                    {
                        if (auto block = AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
                            block != nullptr && block->hasTagName ("NeuralChainBlock") && fn (*block))
                        {
                            MemoryBlock out;
                            AudioProcessor::copyXmlToBinary (*block, out);
                            e->setAttribute ("state", out.toBase64Encoding());
                            changed = true;
                        }
                    }
                }

                changed = forEachNativeState (*e, fn) || changed;
            }

            return changed;
        }

        /** The capture / IR files the chain files use (that exist on this computer). */
        Array<File> referencedCaptures (const Array<File>& chainFiles)
        {
            Array<File> out;
            for (auto& f : chainFiles)
                if (auto xml = parseXML (f))
                    forEachNativeState (*xml, [&out] (XmlElement& block)
                    {
                        const auto path = block.getStringAttribute ("file");
                        if (path.isNotEmpty() && File::isAbsolutePath (path) && File (path).existsAsFile())
                            out.addIfNotAlreadyThere (File (path));
                        return false;
                    });
            return out;
        }

        String plural (int n, const String& word)    { return String (n) + " " + word + (n == 1 ? "" : "s"); }

        /** Copies and compares: a full disk can leave a short copy without an error. */
        bool copyChecked (const File& from, const File& to)
        {
            return from.copyFileTo (to) && from.hasIdenticalContentTo (to);
        }

        String& importProblem()
        {
            static String text;
            return text;
        }

        bool copyDirFiles (const File& from, const File& to, const String& pattern)
        {
            if (! from.isDirectory())
                return true;
            to.createDirectory();
            bool ok = true;
            for (auto& f : from.findChildFiles (File::findFiles, false, pattern))
                ok = copyChecked (f, to.getChildFile (f.getFileName())) && ok;
            return ok;
        }
    }

    //==============================================================================
    Result exportTo (const File& destination)
    {
        AppSettings::get().save();

        auto chains = presetFiles (presetsDir());
        const int numPresets = chains.size();
        if (autosaveFile().existsAsFile())
            chains.add (autosaveFile());

        const auto captures = referencedCaptures (chains);

        // manifest: what this is, the settings, and where each capture came from (so imported presets can be
        // pointed at the copies)
        XmlElement manifest ("NeuralChainSession");
        manifest.setAttribute ("version", formatVersion);
        manifest.setAttribute ("app", JUCE_APPLICATION_VERSION_STRING);
        manifest.setAttribute ("platform", SystemStats::getOperatingSystemName());
        manifest.setAttribute ("created", Time::getCurrentTime().toISO8601 (true));

        auto* settings = manifest.createNewChildElement ("Settings");
        for (auto& key : portableKeys())
        {
            const auto v = AppSettings::get().getValue (key, var());
            if (! v.isVoid())
            {
                auto* e = settings->createNewChildElement ("Value");
                e->setAttribute ("key", key);
                e->setAttribute ("value", v.toString());
            }
        }

        ZipFile::Builder zip;
        auto* capturesXml = manifest.createNewChildElement ("Captures");
        StringArray used;
        for (auto& f : captures)
        {
            const String kind = isNamFile (f) ? "nam" : "ir";
            auto entry = "captures/" + kind + "/" + f.getFileName();
            for (int n = 2; used.contains (entry, true); ++n)
                entry = "captures/" + kind + "/" + String (n) + "/" + f.getFileName();   // same name, another file
            used.add (entry);

            auto* c = capturesXml->createNewChildElement ("Capture");
            c->setAttribute ("kind", kind);
            c->setAttribute ("path", f.getFullPathName());
            c->setAttribute ("entry", entry);
            zip.addFile (f, 6, entry);
        }

        for (auto& f : presetFiles (presetsDir()))
            zip.addFile (f, 9, "presets/" + f.getFileName());
        if (setlistsFile().existsAsFile())
            zip.addFile (setlistsFile(), 9, "setlists.xml");
        if (autosaveFile().existsAsFile())
            zip.addFile (autosaveFile(), 9, "autosave.nchain");

        const auto text = manifest.toString();
        zip.addEntry (new MemoryInputStream (text.toRawUTF8(), text.getNumBytesAsUTF8(), true), 9, manifestName, Time::getCurrentTime());

        // written to a temporary file first: a half-written session never replaces a good one
        TemporaryFile temp (destination);
        {
            FileOutputStream out (temp.getFile());
            if (! out.openedOk() || ! zip.writeToStream (out, nullptr))
                return { "Could not write " + destination.getFullPathName(), {} };
        }
        if (! temp.overwriteTargetFileWithTemporary())
            return { "Could not write " + destination.getFullPathName(), {} };

        return { {}, plural (numPresets, "preset") + ", setlists, " + plural (settings->getNumChildElements(), "setting") + ", "
                     + plural (captures.size(), "capture / IR") };
    }

    //==============================================================================
    Result inspect (const File& source)
    {
        ZipFile zip (source);
        const int index = zip.getIndexOfFileName (manifestName);
        if (index < 0)
            return { source.getFileName() + " is not a NeuralChain session", {} };

        std::unique_ptr<InputStream> in (zip.createStreamForEntry (index));
        const auto manifest = in != nullptr ? parseXML (in->readEntireStreamAsString()) : nullptr;
        if (manifest == nullptr || ! manifest->hasTagName ("NeuralChainSession"))
            return { source.getFileName() + " is not a NeuralChain session", {} };
        if (manifest->getIntAttribute ("version") > formatVersion)
            return { "This session was made by a newer NeuralChain (" + manifest->getStringAttribute ("app") + ") - update first", {} };

        int presets = 0;
        for (int i = 0; i < zip.getNumEntries(); ++i)
            if (auto* e = zip.getEntry (i); e != nullptr && e->filename.startsWith ("presets/") && e->filename.endsWith (".nchain"))
                ++presets;

        int captures = 0;
        if (auto* c = manifest->getChildByName ("Captures"))
            captures = c->getNumChildElements();

        const auto from = manifest->getStringAttribute ("platform");
        return { {}, plural (presets, "preset") + ", setlists, settings and " + plural (captures, "capture / IR")
                     + (from.isNotEmpty() ? " from " + from : String()) };
    }

    Result stageImport (const File& source)
    {
        auto checked = inspect (source);
        if (checked.error.isNotEmpty())
            return checked;

        ZipFile zip (source);
        auto pending = pendingDir();
        pending.deleteRecursively();
        if (! pending.createDirectory())
            return { "Could not create " + pending.getFullPathName(), {} };

        // uncompressTo refuses entries that would land outside the folder
        if (const auto r = zip.uncompressTo (pending, true); r.failed())
        {
            pending.deleteRecursively();
            return { "Could not unpack the session: " + r.getErrorMessage(), {} };
        }

        return checked;
    }

    bool isImportPending()
    {
        return pendingDir().getChildFile (manifestName).existsAsFile();
    }

    //==============================================================================
    String getImportProblem()    { return importProblem(); }

    String applyPending()
    {
        const auto pending = pendingDir();
        if (! pending.isDirectory())
            return {};

        const auto manifest = parseXML (pending.getChildFile (manifestName));
        if (manifest == nullptr || ! manifest->hasTagName ("NeuralChainSession"))
        {
            pending.deleteRecursively();
            return "Session import: the unpacked session was not valid - nothing was changed";
        }

        // until everything is written and checked, nothing that is here is touched
        auto callOff = [&pending] (const String& why)
        {
            pending.deleteRecursively();
            importProblem() = "The session was not imported: " + why + ". Your presets and settings were kept. "
                              "Check the free disk space, then import it again.";
            return importProblem();
        };

        // 1) keep what is here now
        AppSettings::get().save();
        const auto backup = dataDir().getChildFile ("backups")
                                     .getChildFile ("before-session-" + Time::getCurrentTime().formatted ("%Y-%m-%d_%H-%M-%S"));
        bool backedUp = backup.createDirectory().wasOk()
                        && copyDirFiles (presetsDir(), backup.getChildFile ("presets"), "*.nchain");
        for (auto f : { setlistsFile(), autosaveFile(), AppSettings::get().getSettingsFile() })
            if (f.existsAsFile())
                backedUp = copyChecked (f, backup.getChildFile (f.getFileName())) && backedUp;
        if (! backedUp)
            return callOff ("the backup of your current setup could not be written to " + backup.getFullPathName());

        // 2) captures into this computer's NAM / IR folders, remembering where each one was on the other computer
        std::map<String, String> moved;   // old full path -> new full path
        int numCaptures = 0;
        if (auto* captures = manifest->getChildByName ("Captures"))
            for (auto* c : captures->getChildWithTagNameIterator ("Capture"))
            {
                const auto src = pending.getChildFile (c->getStringAttribute ("entry"));
                if (! src.existsAsFile() || ! src.isAChildOf (pending))
                    continue;

                const auto folder = captureFolder (c->getStringAttribute ("kind") == "nam").getChildFile ("From session");
                folder.createDirectory();

                // a file with this name may be another capture (IRs often have the same size too): compare what is in it
                auto dest = folder.getChildFile (src.getFileName());
                for (int n = 2; dest.existsAsFile() && ! dest.hasIdenticalContentTo (src); ++n)
                    dest = folder.getChildFile (src.getFileNameWithoutExtension() + " (" + String (n) + ")" + src.getFileExtension());

                if (! dest.existsAsFile() && ! copyChecked (src, dest))
                {
                    dest.deleteFile();
                    return callOff (src.getFileName() + " could not be written to " + folder.getFullPathName());
                }

                moved[c->getStringAttribute ("path")] = dest.getFullPathName();
                ++numCaptures;
            }

        auto repoint = [&moved] (const File& src, const File& dest)
        {
            auto xml = parseXML (src);
            if (xml == nullptr)
                return copyChecked (src, dest);

            forEachNativeState (*xml, [&moved] (XmlElement& block)
            {
                const auto it = moved.find (block.getStringAttribute ("file"));
                if (it == moved.end())
                    return false;
                block.setAttribute ("file", it->second);
                return true;
            });
            return dest.replaceWithText (xml->toString()) && parseXML (dest) != nullptr;   // read back: is it complete?
        };

        // 3) the session's presets, setlists and chain: first all written next to the old ones ...
        const auto ready = pending.getChildFile ("ready");
        ready.deleteRecursively();
        const auto readyPresets = ready.getChildFile ("presets");
        bool written = readyPresets.createDirectory().wasOk();

        const auto sessionPresets = pending.getChildFile ("presets");
        for (auto& f : presetFiles (sessionPresets))
            written = written && repoint (f, readyPresets.getChildFile (f.getFileName()));
        if (const auto f = pending.getChildFile ("setlists.xml"); f.existsAsFile())
            written = written && copyChecked (f, ready.getChildFile (f.getFileName()));
        if (const auto f = pending.getChildFile ("autosave.nchain"); f.existsAsFile())
            written = written && repoint (f, ready.getChildFile (f.getFileName()));
        if (! written)
            return callOff ("its presets could not be written");

        // ... then moved into place (the old ones are in the backup)
        int numPresets = 0;
        bool replaced = true;
        if (sessionPresets.isDirectory())
        {
            replaced = presetsDir().createDirectory().wasOk();
            for (auto& f : presetFiles (presetsDir()))
                replaced = replaced && f.deleteFile();
            for (auto& f : presetFiles (readyPresets))
            {
                replaced = replaced && f.moveFileTo (presetsDir().getChildFile (f.getFileName()));
                ++numPresets;
            }
        }
        if (const auto f = ready.getChildFile ("setlists.xml"); f.existsAsFile())
            replaced = replaced && f.moveFileTo (setlistsFile());
        if (const auto f = ready.getChildFile ("autosave.nchain"); f.existsAsFile())
            replaced = replaced && f.moveFileTo (autosaveFile());

        if (! replaced)
        {
            // half way: put everything back as it was
            for (auto& f : presetFiles (presetsDir()))
                f.deleteFile();
            bool restored = copyDirFiles (backup.getChildFile ("presets"), presetsDir(), "*.nchain");
            for (auto f : { setlistsFile(), autosaveFile() })
                if (const auto old = backup.getChildFile (f.getFileName()); old.existsAsFile())
                    restored = copyChecked (old, f) && restored;

            const auto text = callOff ("its files could not be moved into place");
            if (restored)
                return text;

            importProblem() = "The session import failed half way and your presets could not all be put back. "
                              "They are safe in " + backup.getFullPathName();
            return importProblem();
        }

        // 4) settings
        int numSettings = 0;
        if (auto* settings = manifest->getChildByName ("Settings"))
        {
            // sessions from the first version carried "the footswitch CCs were set" without the CCs themselves: that
            // flag alone would pin the switches to CC 0-5 (one off on a controller that sends CC 1-6)
            bool hasSwitchCCs = false;
            for (auto* v : settings->getChildWithTagNameIterator ("Value"))
                hasSwitchCCs = hasSwitchCCs || v->getStringAttribute ("key") == "midiSwitchCC1";

            for (auto* v : settings->getChildWithTagNameIterator ("Value"))
            {
                const auto key = v->getStringAttribute ("key");
                if (key == "midiSwitchCCsSet" && ! hasSwitchCCs)
                    continue;
                if (portableKeys().contains (key))
                {
                    AppSettings::get().setValue (key, v->getStringAttribute ("value"));
                    ++numSettings;
                }
            }
        }
        AppSettings::get().save();

        pending.deleteRecursively();

        return "Session imported (" + manifest->getStringAttribute ("platform") + ", " + manifest->getStringAttribute ("created") + "): "
             + plural (numPresets, "preset") + ", " + plural (numSettings, "setting") + ", " + plural (numCaptures, "capture / IR")
             + ". The previous setup is in " + backup.getFullPathName();
    }
}
