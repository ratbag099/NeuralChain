#pragma once

/** The computer does not sleep and the screen stays on while NeuralChain runs: a foot controller and a guitar do not
    count as activity. (Steam Deck in Game Mode: SteamOS decides by itself - see tools/linux/README-linux.txt.) */
namespace KeepAwake
{
    /** Message thread. */
    void set (bool on);
}
