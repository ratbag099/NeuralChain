#include "Plugins/WineBridge.h"
#include "Settings/AppSettings.h"

namespace WineBridge
{
    namespace
    {
        File home()  { return File::getSpecialLocation (File::userHomeDirectory); }

        /** Bottles' data folders (each has bottles/ and runners/): Flatpak first, then a native install. */
        Array<File> bottlesDataRoots()
        {
            Array<File> roots;
            for (auto& f : { home().getChildFile (".var/app/com.usebottles.bottles/data/bottles"),
                             home().getChildFile (".local/share/bottles") })
                if (f.getChildFile ("bottles").isDirectory())
                    roots.add (f);
            return roots;
        }

        String runnerOf (const File& prefix)
        {
            StringArray lines;
            lines.addLines (prefix.getChildFile ("bottle.yml").loadFileAsString());
            for (auto& l : lines)
                if (l.startsWith ("Runner:"))
                    return l.fromFirstOccurrenceOf ("Runner:", false, false).trim().unquoted().trim();
            return {};
        }

        File wineOfRunner (const File& dataRoot, const String& runner)
        {
            if (runner.isEmpty() || runner.startsWith ("sys-"))
                return {};   // the system's wine
            for (auto name : { "bin/wine", "bin/wine64" })
                if (auto f = dataRoot.getChildFile ("runners").getChildFile (runner).getChildFile (name); f.existsAsFile())
                    return f;
            return {};
        }

        void collectPlugins (const File& folder, StringArray& out)
        {
            for (const auto& entry : RangedDirectoryIterator (folder, true, "*.vst3", File::findFilesAndDirectories))
            {
                const auto path = entry.getFile().getFullPathName();
                // a bundle's inner binary (X.vst3/Contents/x86_64-win/X.vst3) is not a plugin of its own
                bool inner = false;
                for (auto p = entry.getFile().getParentDirectory(); p != folder && p != p.getParentDirectory(); p = p.getParentDirectory())
                    if (p.hasFileExtension ("vst3")) { inner = true; break; }
                if (! inner)
                    out.addIfNotAlreadyThere (path);
            }
        }

        Bottle makeBottle (const String& name, const File& prefix, const File& dataRoot)
        {
            Bottle b;
            b.name = name;
            b.prefix = prefix;
            b.runner = runnerOf (prefix);
            b.wine = dataRoot != File() ? wineOfRunner (dataRoot, b.runner) : File();
            for (auto sub : { "drive_c/Program Files/Common Files/VST3", "drive_c/Program Files (x86)/Common Files/VST3" })
                if (auto f = prefix.getChildFile (sub); f.isDirectory())
                {
                    b.vst3Folders.add (f);
                    collectPlugins (f, b.plugins);
                }
            for (auto& p : b.plugins)
                if (p.containsIgnoreCase ("Neural DSP") || p.containsIgnoreCase ("NeuralDSP") || p.containsIgnoreCase ("Archetype"))
                    ++b.numNeuralDsp;
            return b;
        }

        /** Runs a command, returns its exit code (-1: could not start / timed out) and output. */
        int run (const StringArray& args, String& output, int timeoutMs, const std::function<bool()>& shouldStop)
        {
            ChildProcess p;
            if (! p.start (args, ChildProcess::wantStdOut | ChildProcess::wantStdErr))
                return -1;

            const auto deadline = Time::getMillisecondCounter() + (uint32) timeoutMs;
            while (! p.waitForProcessToFinish (100))
            {
                if ((shouldStop && shouldStop()) || Time::getMillisecondCounter() > deadline)
                {
                    p.kill();
                    output = p.readAllProcessOutput();
                    return -1;
                }
            }
            output = p.readAllProcessOutput();
            return (int) p.getExitCode();
        }

        String lastLines (const String& text, int n)
        {
            StringArray lines;
            lines.addLines (text.trim());
            lines.removeEmptyStrings();
            while (lines.size() > n)
                lines.remove (0);
            return lines.joinIntoString (" / ");
        }

        const char* loaderScript = R"(#!/bin/sh
# Written by NeuralChain. yabridge runs Windows plugins with "$WINELOADER" and passes the Wine prefix the plugin is
# in as WINEPREFIX. For a prefix made by Bottles, this runs the Wine of that bottle's runner, so no system Wine is
# needed. NEURALCHAIN_WINE=/path/to/wine overrides it for every plugin.
if [ -n "$NEURALCHAIN_WINE" ]; then exec "$NEURALCHAIN_WINE" "$@"; fi
prefix="${WINEPREFIX:-$HOME/.wine}"
runner=""
if [ -f "$prefix/bottle.yml" ]; then
    runner=$(sed -n 's/^Runner:[[:space:]]*//p' "$prefix/bottle.yml" | head -n 1 | tr -d "'\"" | tr -d '[:space:]')
fi
case "$runner" in
    ""|sys-*) ;;
    *)
        for root in "$HOME/.var/app/com.usebottles.bottles/data/bottles" "$HOME/.local/share/bottles"; do
            for bin in wine wine64; do
                if [ -x "$root/runners/$runner/bin/$bin" ]; then exec "$root/runners/$runner/bin/$bin" "$@"; fi
            done
        done
        ;;
esac
exec wine "$@"
)";
    }

    //==============================================================================
    bool isSupported()
    {
       #if JUCE_LINUX
        return true;
       #else
        return false;
       #endif
    }

    std::vector<Bottle> findBottles()
    {
        std::vector<Bottle> out;
        if (! isSupported())
            return out;

        Array<File> seen;
        auto add = [&] (const String& name, const File& prefix, const File& dataRoot)
        {
            if (seen.contains (prefix) || ! prefix.getChildFile ("drive_c").isDirectory())
                return;
            seen.add (prefix);
            auto b = makeBottle (name, prefix, dataRoot);
            if (! b.vst3Folders.isEmpty())
                out.push_back (std::move (b));
        };

        for (auto& root : bottlesDataRoots())
            for (const auto& entry : RangedDirectoryIterator (root.getChildFile ("bottles"), false, "*", File::findDirectories))
                add (entry.getFile().getFileName(), entry.getFile(), root);

        const auto envPrefix = SystemStats::getEnvironmentVariable ("WINEPREFIX", {});
        if (envPrefix.isNotEmpty() && File::isAbsolutePath (envPrefix))
            add ("WINEPREFIX", File (envPrefix), {});
        add ("~/.wine", home().getChildFile (".wine"), {});

        return out;
    }

    File findYabridgectl()
    {
        if (! isSupported())
            return {};

        StringArray dirs;
        dirs.addTokens (SystemStats::getEnvironmentVariable ("PATH", {}), ":", {});
        dirs.add (home().getChildFile (".local/share/yabridge").getFullPathName());
        dirs.add (home().getChildFile (".local/bin").getFullPathName());

        for (auto& d : dirs)
            if (d.isNotEmpty())
                if (auto f = File (d).getChildFile ("yabridgectl"); f.existsAsFile())
                    return f;
        return {};
    }

    StringArray yabridgeFolders (const File& yabridgectl)
    {
        StringArray out;
        if (yabridgectl == File())
            return out;

        String text;
        if (run ({ yabridgectl.getFullPathName(), "list" }, text, 20000, nullptr) != 0)
            return out;

        StringArray lines;
        lines.addLines (text);
        for (auto& l : lines)
            if (l.trim().startsWithChar ('/'))
                out.add (File (l.trim()).getFullPathName());
        return out;
    }

    String linkBottles (std::function<bool()> shouldStop)
    {
        if (! isSupported())
            return {};

        const auto bottles = findBottles();
        int numPlugins = 0;
        for (auto& b : bottles)
            numPlugins += b.plugins.size();

        if (bottles.empty() || numPlugins == 0)
            return "Bottles: no Windows VST3 plugins found in any bottle";

        const auto ctl = findYabridgectl();
        if (ctl == File())
        {
            const auto msg = "Bottles: " + String (numPlugins) + " Windows plugins found, but yabridge is not installed - "
                             "they cannot be loaded until it is (see PLUGINS)";
            Logger::writeToLog (msg);
            return msg;
        }

        // add every bottle VST3 folder yabridge does not manage yet
        const auto known = yabridgeFolders (ctl);
        int added = 0;
        for (auto& b : bottles)
            for (auto& folder : b.vst3Folders)
            {
                if (known.contains (folder.getFullPathName()))
                    continue;
                String out;
                const int code = run ({ ctl.getFullPathName(), "add", folder.getFullPathName() }, out, 20000, shouldStop);
                Logger::writeToLog ("yabridgectl add " + folder.getFullPathName() + " -> " + String (code) + "  " + lastLines (out, 3));
                if (code == 0)
                    ++added;
            }

        // create / update the Linux VST3s in ~/.vst3/yabridge
        String out;
        int code = run ({ ctl.getFullPathName(), "sync" }, out, 180000, shouldStop);
        Logger::writeToLog ("yabridgectl sync -> " + String (code) + "\n" + out.trim());
        if (code != 0 && ! (shouldStop && shouldStop()))
        {
            // the post-sync check needs a working Wine on the PATH, which SteamOS does not have; the plugins
            // themselves use the bottle's Wine (WINELOADER), so sync without the check
            String out2;
            const int code2 = run ({ ctl.getFullPathName(), "sync", "--no-verify" }, out2, 180000, shouldStop);
            Logger::writeToLog ("yabridgectl sync --no-verify -> " + String (code2) + "\n" + out2.trim());
            if (code2 == 0)
                code = 0;
            else
                out = out2;
        }

        String names;
        for (auto& b : bottles)
            names << (names.isEmpty() ? "" : ", ") << b.name;

        if (code != 0)
            return "Bottles: yabridge could not set up the plugins (" + lastLines (out, 2) + ")";

        return "Bottles: " + String (numPlugins) + " Windows plugins in " + names + " linked through yabridge"
               + (added > 0 ? " (" + String (added) + " new folders)" : String());
    }

    void installWineLoader()
    {
        if (! isSupported())
            return;

        if (SystemStats::getEnvironmentVariable ("WINELOADER", {}).isNotEmpty())
        {
            Logger::writeToLog ("WINELOADER is set (" + SystemStats::getEnvironmentVariable ("WINELOADER", {}) + ") - plugins in Wine use it");
            return;
        }

        if (bottlesDataRoots().isEmpty())
            return;   // no Bottles: yabridge uses the system's wine as usual

        const auto script = AppSettings::get().getDataDir().getChildFile ("bottles-wineloader.sh");
        if (script.loadFileAsString() != String (loaderScript))
            script.replaceWithText (loaderScript, false, false, "\n");
        script.setExecutePermission (true);

       #if JUCE_LINUX
        ::setenv ("WINELOADER", script.getFullPathName().toRawUTF8(), 1);
       #endif
        Logger::writeToLog ("Bottles found: Windows plugins run with the Wine of their bottle (WINELOADER=" + script.getFullPathName() + ")");
    }

    bool isInsideWinePrefix (const String& path)
    {
        return isSupported() && path.contains ("/drive_c/");
    }

    File findInBottles (const String& programDataSub)
    {
        if (! isSupported())
            return {};

        Array<File> prefixes;
        for (auto& root : bottlesDataRoots())
            for (const auto& entry : RangedDirectoryIterator (root.getChildFile ("bottles"), false, "*", File::findDirectories))
                prefixes.add (entry.getFile());
        if (const auto env = SystemStats::getEnvironmentVariable ("WINEPREFIX", {}); env.isNotEmpty() && File::isAbsolutePath (env))
            prefixes.add (File (env));
        prefixes.add (home().getChildFile (".wine"));

        for (auto& p : prefixes)
            if (auto f = p.getChildFile ("drive_c/ProgramData").getChildFile (programDataSub); f.isDirectory())
                return f;
        return {};
    }

    String describeStatus()
    {
        if (! isSupported())
            return {};

        String s;
        const auto bottles = findBottles();
        const auto ctl = findYabridgectl();

        if (bottles.empty())
        {
            s << "Bottles: no bottle with Windows VST3 plugins found.\n"
              << "  Install the plugins into a bottle (Bottles > a bottle > Run Executable > the installer), then RESCAN.\n";
        }
        else
        {
            for (auto& b : bottles)
                s << "Bottle " << b.name << (b.runner.isNotEmpty() ? " (" + b.runner + ")" : String()) << ": "
                  << b.plugins.size() << " Windows plugins" << (b.numNeuralDsp > 0 ? ", " + String (b.numNeuralDsp) + " Neural DSP" : String())
                  << (b.runner.isNotEmpty() && ! b.runner.startsWith ("sys-") && b.wine == File() ? "  - runner not found" : String()) << "\n";
        }

        if (ctl == File())
        {
            s << "yabridge: NOT installed - needed to load Windows plugins. Download yabridge from\n"
              << "  github.com/robbert-vdh/yabridge/releases and unpack it into ~/.local/share (no root needed), then RESCAN.\n";
        }
        else
        {
            const auto linked = yabridgeFolders (ctl);
            int bottleFolders = 0, linkedFolders = 0;
            for (auto& b : bottles)
                for (auto& f : b.vst3Folders)
                {
                    ++bottleFolders;
                    if (linked.contains (f.getFullPathName()))
                        ++linkedFolders;
                }
            s << "yabridge: " << ctl.getFullPathName() << "\n";
            if (bottleFolders > 0)
                s << "  " << linkedFolders << " of " << bottleFolders << " bottle plugin folders linked"
                  << (linkedFolders < bottleFolders ? " - RESCAN links the rest" : String()) << "\n";
        }

        const auto loader = SystemStats::getEnvironmentVariable ("WINELOADER", {});
        if (loader.isNotEmpty())
            s << "Wine for plugins: " << (loader.endsWith ("bottles-wineloader.sh") ? String ("each bottle's own runner") : loader) << "\n";

        return s;
    }
}
