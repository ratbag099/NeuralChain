#pragma once
#include "Common.h"

/** Linux (Steam Deck): Windows plugins installed in Bottles.

    Neural DSP plugins only exist for Windows / macOS. On Linux they run through Wine: install them into a bottle
    (Bottles, https://usebottles.com), and yabridge (https://github.com/robbert-vdh/yabridge) makes Linux VST3s of
    them in ~/.vst3/yabridge that NeuralChain scans and loads like any other plugin.

    What NeuralChain does for that:
    - finds the bottles (Flatpak Bottles: ~/.var/app/com.usebottles.bottles/data/bottles/bottles, native Bottles:
      ~/.local/share/bottles/bottles, plus ~/.wine) and the Windows VST3 folders in them;
    - before each plugin scan, adds those folders to yabridge (yabridgectl add) and runs yabridgectl sync, so new
      plugins in a bottle show up after a rescan;
    - makes yabridge start each plugin with the Wine of the bottle it lives in (the bottle's runner), through a small
      WINELOADER script - so no system Wine is needed (SteamOS has none);
    - reads Neural DSP's preset folder (C:\ProgramData\Neural DSP) from the bottle;
    - never tries to load the Windows .vst3 files in a bottle directly (a Linux host cannot).

    On Windows / macOS everything here does nothing. */
namespace WineBridge
{
    struct Bottle
    {
        String name;                // the bottle's folder name
        File prefix;                // the Wine prefix (has drive_c)
        String runner;              // Bottles runner ("soda-9.0-1", "sys-wine-9.0" ...), empty if unknown
        File wine;                  // the runner's wine binary, File() = system wine
        Array<File> vst3Folders;    // drive_c/Program Files/Common Files/VST3 ... that exist
        StringArray plugins;        // Windows .vst3 files / bundles found in them
        int numNeuralDsp = 0;
    };

    /** True on Linux. */
    bool isSupported();

    /** All bottles / Wine prefixes with Windows VST3 folders. */
    std::vector<Bottle> findBottles();

    /** yabridgectl, or File() when yabridge is not installed. */
    File findYabridgectl();

    /** The folders yabridge already manages (yabridgectl list). */
    StringArray yabridgeFolders (const File& yabridgectl);

    /** Adds the bottles' VST3 folders to yabridge and syncs. Returns a one-line summary for the UI / log.
        Blocking (runs yabridgectl), call it from a background thread. */
    String linkBottles (std::function<bool()> shouldStop = nullptr);

    /** At start-up: unless WINELOADER is already set, points it at a script that runs the Wine of the bottle a plugin
        lives in (yabridge passes the bottle as WINEPREFIX). Inherited by the scanner and plugin host processes. */
    void installWineLoader();

    /** A file inside a Wine prefix (a Windows binary - not loadable by the Linux VST3 host). */
    bool isInsideWinePrefix (const String& path);

    /** "C:\ProgramData\<sub>" inside the first bottle that has it, File() if none. */
    File findInBottles (const String& programDataSub);

    /** For the PLUGINS drawer: bottles, Windows plugins, yabridge status, what to do next. */
    String describeStatus();
}
