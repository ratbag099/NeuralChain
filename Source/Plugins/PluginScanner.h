#pragma once
#include "Common.h"

/** Finds installed VST3 plugins on a background thread.
    - Searches the standard VST3 folders, the per-user folder, user-added folders and %VST3_PATH%.
    - Uses a "dead man's pedal" file so a plugin that crashes the scan is blacklisted on the next run.
    - Re-scans only plugins whose file timestamp changed; results are cached on disk. */
class PluginScanner : private Thread,
                      private AsyncUpdater
{
public:
    PluginScanner (AudioPluginFormatManager& fm, KnownPluginList& kl);
    ~PluginScanner() override;

    void loadCache();
    void saveCache() const;

    /** forceFullRescan = clear the cache and the crash blacklist first. */
    void startScan (bool forceFullRescan);
    bool isScanning() const                 { return isThreadRunning(); }
    float getProgress() const noexcept      { return progress.load(); }
    String getCurrentPluginName() const;

    FileSearchPath buildSearchPath() const;

    static bool isNeuralDSP (const PluginDescription&);
    static String categoryOf (const PluginDescription&);

    /** Both are called on the message thread. */
    std::function<void()> onProgress;
    std::function<void()> onFinished;

private:
    void run() override;
    void handleAsyncUpdate() override;

    AudioPluginFormatManager& formatManager;
    KnownPluginList& knownList;

    std::atomic<float> progress { 0.0f };
    std::atomic<bool> finishedFlag { false };
    CriticalSection nameLock;
    String currentName;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginScanner)
};
