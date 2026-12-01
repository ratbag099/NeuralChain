#pragma once
#include "Common.h"
#include "Audio/SlotProcessor.h"
#include "Audio/StageProcessor.h"

/** Owns the audio graph:  device in -> Input stage -> slot 1 .. slot N -> Master stage -> device out.

    Threading: every method here is for the message thread. Plugin instances are created asynchronously
    on the message thread and only then handed to the graph, which swaps its render sequence without
    blocking the audio thread. Nothing is ever loaded or destroyed on the audio thread. */
class ChainEngine : public ChangeBroadcaster
{
public:
    ChainEngine (AudioPluginFormatManager& fm, AudioDeviceManager& dm);
    ~ChainEngine() override;

    // Chain access
    int getNumSlots() const noexcept                { return (int) slotNodes.size(); }
    SlotProcessor* getSlot (int index) const;
    int indexOfSlot (const SlotProcessor*) const;
    int getLastInsertedIndex() const noexcept       { return lastInsertedIndex; }
    bool isLoading() const noexcept                 { return loading; }

    // Chain editing
    void addPlugin (const PluginDescription&, int insertIndex = -1);
    void removeSlot (int index);
    void moveSlot (int from, int to);
    void duplicateSlot (int index);
    void clearChain();

    // Stages
    StageProcessor& getInput() noexcept             { return *inputProc; }
    StageProcessor& getMaster() noexcept            { return *masterProc; }

    // Metrics
    int getTotalLatencySamples() const;
    float getTotalPluginCpu() const;
    double getSampleRate() const;

    // Persistence
    std::unique_ptr<XmlElement> createXml() const;
    void loadFromXml (const XmlElement&);

    /** Called just before a slot is destroyed, so the UI can close its editor / parameter panel. */
    std::function<void (SlotProcessor*)> onSlotAboutToBeRemoved;
    /** User-facing notices (load failures, license problems...). */
    std::function<void (const String&)> onMessage;

private:
    using Node = AudioProcessorGraph::Node;
    using CreationCallback = std::function<void (std::unique_ptr<AudioPluginInstance>, const String&)>;

    struct SlotSpec
    {
        PluginDescription desc;
        bool bypass = false;
        float inDb = 0.0f, outDb = 0.0f;
        MemoryBlock state;
        bool hasKnobs = false;                       // false: no selection saved yet -> auto-pick
        std::vector<SlotProcessor::KnobRef> knobs;
    };

    struct LoadJob
    {
        std::vector<SlotSpec> specs;
        size_t next = 0;
    };

    static std::optional<SlotSpec> parseSlot (const XmlElement&);
    static bool looksLikeLicenseProblem (const String& text);

    void createInstance (const PluginDescription&, CreationCallback);
    void instantiateSlot (SlotSpec spec, int insertIndex, std::function<void()> done);
    void insertSlot (std::unique_ptr<SlotProcessor>, int index);
    void loadNext (std::shared_ptr<LoadJob>);
    void rebuildConnections();
    void notify (const String& message);

    AudioPluginFormatManager& formatManager;
    AudioDeviceManager& deviceManager;

    AudioProcessorGraph graph;
    AudioProcessorPlayer player;

    Node::Ptr ioInNode, ioOutNode, inputNode, masterNode;
    StageProcessor* inputProc = nullptr;
    StageProcessor* masterProc = nullptr;
    std::vector<Node::Ptr> slotNodes;

    int lastInsertedIndex = -1;
    int generation = 0;     // bumped by clearChain(): stale async loads are discarded
    bool loading = false;

    JUCE_DECLARE_WEAK_REFERENCEABLE (ChainEngine)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChainEngine)
};
