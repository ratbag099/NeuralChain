#pragma once
#include "Common.h"

/** Out-of-process plugin work. NeuralChain starts a copy of itself as

        NeuralChain.exe --scan-plugin    <plugin file> <result xml>   reads the plugin descriptions
        NeuralChain.exe --profile-plugin <plugin file> <result xml>   creates the plugin and records its state model
                                                                       and host parameters (builds the module catalog)

    The copy works on its own main thread (VST3 plugins expect that). If the plugin crashes, hangs or calls
    abort(), only the worker dies; the main app sees the exit code / timeout and carries on. */
namespace ScanWorker
{
    inline constexpr const char* flag = "--scan-plugin";
    inline constexpr const char* profileFlag = "--profile-plugin";
    inline constexpr int profileVersion = 1;

    /** Exit code for "the result file could not be written". Not 3: that is what abort() exits with, which counts as
        a crash and gets the plugin skipped. */
    inline constexpr int resultWriteFailed = 4;

    bool isWorkerCommandLine (const String& commandLine);

    /** Entry point of the worker process. Exit code: 0 = ok (xml written), 1 = nothing loadable in that file,
        2 = bad arguments, 4 = could not write the result (resultWriteFailed). */
    int run (const String& commandLine);

    /** Human readable meaning of a worker exit code (for the "skipped plugins" list and the log). */
    String describeExitCode (uint32 code);
}
