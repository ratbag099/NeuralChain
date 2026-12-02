#pragma once
#include "Common.h"

/** Out-of-process plugin scanning.

    NeuralChain starts a copy of itself as   NeuralChain.exe --scan-plugin <plugin file> <result xml>
    That copy loads the single plugin file on its own main thread (VST3 plugins expect that), writes the plugin
    descriptions to the xml file and exits. If the plugin crashes, hangs or calls abort(), only the worker dies:
    the main app notices the exit code / timeout, blacklists the file and carries on. */
namespace ScanWorker
{
    inline constexpr const char* flag = "--scan-plugin";

    bool isWorkerCommandLine (const String& commandLine);

    /** Entry point of the worker process. Returns the process exit code:
        0 = ok (xml written), 1 = the file contains no loadable plugin, 2 = bad arguments. */
    int run (const String& commandLine);
}
