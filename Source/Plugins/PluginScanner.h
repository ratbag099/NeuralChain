#pragma once
#include "Common.h"

/** Finds installed VST3 plugins on a background thread.

    By default (setting "Neural DSP only") only Neural DSP plugins end up in the list, and other vendors'
    plugins are never loaded when we can tell their vendor beforehand:
      1. the file path contains "Neural DSP"              -> scan it
      2. the bundle has Contents/moduleinfo.json (VST3 3.7+) -> its Vendor decides, no load needed
      3. otherwise the plugin is loaded once; if the vendor is not Neural DSP it is remembered in an
         "ignored" list (path + modification time) and never loaded again until the file changes.

    Crash protection: before each plugin is loaded its path is written to a "dead man's pedal" file. If the
    process dies during the load, the next scan blacklists that file and carries on. */
class PluginScanner : private Thread,
                      private AsyncUpdater
{
public:
    PluginScanner (AudioPluginFormatManager& fm, KnownPluginList& kl);
    ~PluginScanner() override;

    void loadCache();
    void saveCache() const;

    /** forceFullRescan = clear the cache, the ignore list and the crash blacklist first. */
    void startScan (bool forceFullRescan);
    bool isScanning() const                 { return isThreadRunning(); }
    float getProgress() const noexcept      { return progress.load(); }
    String getCurrentPluginName() const;

    /** Message thread, scanner idle. Drops every non-Neural DSP plugin from the list. */
    void pruneNonNeural();
    /** Message thread, scanner idle. Forget which files were ignored (used when "Neural DSP only" is switched off). */
    void clearIgnored();

    FileSearchPath buildSearchPath() const;

    static bool isNeuralDSP (const PluginDescription&);
    static bool looksLikeNeuralDSPPath (const String& path);
    static String categoryOf (const PluginDescription&);

    /** Both are called on the message thread. */
    std::function<void()> onProgress;
    std::function<void()> onFinished;

private:
    enum class VendorHint { yes, no, unknown };
    enum class ScanResult { ok, failed, crashed };

    /** Loads one plugin file in a separate worker process (see ScanWorker). Scanner thread only. */
    ScanResult scanInChildProcess (const String& pluginPath, OwnedArray<PluginDescription>& found);

    void run() override;
    void handleAsyncUpdate() override;

    static VendorHint vendorHint (const String& pluginPath);
    static String ignoreKey (const File&);

    void loadIgnored();
    void saveIgnored() const;
    bool isIgnored (const File&) const;
    void addIgnored (const File&);
    void applyDeadMansFile();

    AudioPluginFormatManager& formatManager;
    KnownPluginList& knownList;

    std::atomic<float> progress { 0.0f };
    std::atomic<bool> finishedFlag { false };
    std::atomic<bool> neuralOnly { true };
    CriticalSection nameLock;
    String currentName;

    mutable CriticalSection ignoredLock;
    std::map<String, int64> ignored;   // key = full path, value = modification time (ms)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginScanner)
};
