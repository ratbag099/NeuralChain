#pragma once
#include "Common.h"

/** Finds installed VST3 plugins on a background thread, then "profiles" the Neural DSP ones (records how each one
    is divided into pre FX / amp / cab / EQ / post FX) so the module catalog can be built.

    - "Neural DSP only" (default): other vendors' plugins are never loaded when their vendor can be told in advance
      (folder name or Contents/moduleinfo.json); otherwise they are loaded once and remembered in an ignore list.
    - Every plugin is loaded in a separate worker process (see ScanWorker). If it crashes or hangs, only the worker
      dies: the file is skipped with the reason recorded, and the scan carries on.
    - The cache is saved after every plugin, so a scan that is interrupted does not have to start over. */
class PluginScanner : private Thread,
                      private AsyncUpdater
{
public:
    PluginScanner (AudioPluginFormatManager& fm, KnownPluginList& kl);
    ~PluginScanner() override;

    void loadCache();
    void saveCache() const;

    /** forceFullRescan = clear the cache, the ignore list, the skipped list and the profiles first. */
    void startScan (bool forceFullRescan);
    bool isScanning() const                 { return isThreadRunning(); }
    float getProgress() const noexcept      { return progress.load(); }
    String getStatusText() const;           // "Scanning: X" / "Analysing: X"
    String getBottlesSummary() const;       // Linux: what the last scan did with plugins in Bottles (yabridge)

    struct SkippedPlugin { String path, reason; };
    std::vector<SkippedPlugin> getSkipped() const;
    /** Message thread, scanner idle: forget the skipped files and scan them again. */
    void retrySkipped();

    void pruneNonNeural();
    void clearIgnored();

    FileSearchPath buildSearchPath() const;
    File getProfileFileFor (const String& pluginFileOrIdentifier) const;

    static bool isNeuralDSP (const PluginDescription&);
    static bool looksLikeNeuralDSPPath (const String& path);
    static String categoryOf (const PluginDescription&);

    /** Both are called on the message thread. */
    std::function<void()> onProgress;
    std::function<void()> onFinished;

private:
    enum class VendorHint { yes, no, unknown };
    enum class ScanResult { ok, failed, crashed, retry };   // retry: our side failed - not blacklisted or ignored

    void run() override;
    void handleAsyncUpdate() override;

    ScanResult scanInChildProcess (const String& pluginPath, OwnedArray<PluginDescription>& found);
    /** Runs a worker; returns its exit code, or -1 if it could not start / the scan is being stopped. */
    int runWorker (const char* mode, const String& pluginPath, const File& resultFile, int timeoutMs, bool& timedOut);
    void profilePlugins();
    bool isProfileUpToDate (const String& pluginPath) const;

    static VendorHint vendorHint (const String& pluginPath);

    void loadIgnored();
    void saveIgnored() const;
    bool isIgnored (const File&) const;
    void addIgnored (const File&);

    void loadSkipped();
    void saveSkipped() const;
    void addSkipped (const String& path, const String& reason);
    void resetLegacyBlacklist();
    void setStatus (const String&);

    AudioPluginFormatManager& formatManager;
    KnownPluginList& knownList;

    std::atomic<float> progress { 0.0f };
    std::atomic<bool> finishedFlag { false };
    std::atomic<bool> neuralOnly { true };
    CriticalSection statusLock;
    String statusText, bottlesSummary;

    mutable CriticalSection ignoredLock;
    std::map<String, int64> ignored;          // full path -> modification time (ms)

    mutable CriticalSection skippedLock;
    std::map<String, String> skipped;         // full path -> reason

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginScanner)
};
