#pragma once
#include "Common.h"

/** A whole NeuralChain setup in one file (.ncsession, a zip), to move it to another computer (desktop -> Steam Deck):
    every preset, the setlists, the current chain, the settings that are not about this computer (no audio device,
    folders, window, plugin scan or TONE3000 sign-in) and the NAM captures / IRs the presets use.

    Importing is staged: the file is checked and unpacked to <data>/pending-session, and applied at the next start
    before anything is loaded, so nothing that is running can save over it. What was there before is first copied to
    <data>/backups/before-session-<date>. Captures go to the NAM / IR folders ("From session"), and the presets are
    pointed at them. Plugins are found by name on the new computer (ChainEngine::relocatePlugin). */
namespace SessionFile
{
    inline const String extension = ".ncsession";

    struct Result
    {
        String error;     // empty on success
        String summary;   // "128 presets, 3 setlists, 12 captures ..."
    };

    /** Writes the session file. Message thread. */
    Result exportTo (const File& destination);

    /** Checks the file and says what is in it (nothing is changed). */
    Result inspect (const File& source);

    /** Checks the file and unpacks it for the next start. */
    Result stageImport (const File& source);

    /** True if an import waits for the next start. */
    bool isImportPending();

    /** At start-up, before the window opens: applies a staged import. Returns a line for the log ({} if none). */
    String applyPending();

    /** Why the import at this start was called off, for the user ({} if it was not). */
    String getImportProblem();
}
