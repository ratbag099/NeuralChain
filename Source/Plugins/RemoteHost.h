#pragma once
#include "Common.h"

/** Out-of-process plugin hosting (off by default; menu: "Run plugins in separate processes").

    Each hosted plugin runs in its own helper process (a second copy of NeuralChain started with --nc-remote-host).
    NeuralChain talks to it over a pipe: audio blocks, parameter changes, state, the editor window. If the plugin
    crashes, only its helper dies: NeuralChain keeps running and rebuilds the chain with a new helper (see
    MainComponent: once per plugin in 30 s). A dead instance is never reused (isDeadInstance).

    RemotePluginInstance is an AudioPluginInstance like any other, so the engine and the blocks do not change.
    RemoteFormat wraps the real format (VST3) and creates RemotePluginInstances instead of in-process instances.

    Costs: one process per plugin instance, and every audio block makes a round trip to it (a little CPU and the
    risk of a dropout if the system is busy). The plugin window opens as its own window, owned by the helper. */
namespace RemoteHost
{
    /** Called (message thread) when a helper process died: the plugin's name. */
    extern std::function<void (const String&)> onCrashed;

    /** Worker side: true if the command line asks for a helper; run() then serves one plugin until the pipe closes.
        'formats' adds the plugin formats the helper may load. */
    bool isWorkerCommandLine (const String& commandLine);
    void startWorker (const String& commandLine, std::function<void (AudioPluginFormatManager&)> formats);
    void stopWorker();

    /** True if this instance runs in a helper process that has died (crashed): it must not be reused. */
    bool isDeadInstance (const AudioPluginInstance*);
}

class RemoteFormat final : public AudioPluginFormat
{
public:
    explicit RemoteFormat (std::unique_ptr<AudioPluginFormat> realFormat);

    String getName() const override                                         { return inner->getName(); }
    void findAllTypesForFile (OwnedArray<PluginDescription>& r, const String& f) override { inner->findAllTypesForFile (r, f); }
    bool fileMightContainThisPluginType (const String& f) override          { return inner->fileMightContainThisPluginType (f); }
    String getNameOfPluginFromIdentifier (const String& f) override         { return inner->getNameOfPluginFromIdentifier (f); }
    bool pluginNeedsRescanning (const PluginDescription& d) override        { return inner->pluginNeedsRescanning (d); }
    bool doesPluginStillExist (const PluginDescription& d) override         { return inner->doesPluginStillExist (d); }
    bool canScanForPlugins() const override                                 { return inner->canScanForPlugins(); }
    bool isTrivialToScan() const override                                   { return inner->isTrivialToScan(); }
    StringArray searchPathsForPlugins (const FileSearchPath& p, bool recursive, bool allowAsync) override
                                                                            { return inner->searchPathsForPlugins (p, recursive, allowAsync); }
    FileSearchPath getDefaultLocationsToSearch() override                   { return inner->getDefaultLocationsToSearch(); }

private:
    void createPluginInstance (const PluginDescription&, double sampleRate, int blockSize, PluginCreationCallback) override;
    bool requiresUnblockedMessageThreadDuringCreation (const PluginDescription&) const override { return true; }

    std::unique_ptr<AudioPluginFormat> inner;
};
