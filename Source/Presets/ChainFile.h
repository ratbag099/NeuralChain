#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"

/** Reading and writing .nchain files (plain XML: plugin descriptions, plugin states, bypass, gains, stage settings). */
namespace ChainFile
{
    inline const String extension = ".nchain";

    bool save (const ChainEngine&, const File&);
    /** Returns an empty string on success, otherwise an error message. */
    String load (ChainEngine&, const File&);

    bool autosave (const ChainEngine&);
    bool restoreAutosave (ChainEngine&);
}
