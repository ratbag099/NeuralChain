#pragma once
#include "Common.h"
#include "Audio/SlotProcessor.h"
#include "Audio/StageProcessor.h"
#include <set>

/** Grid position of a block. Path 0 = INPUT 1, path 1 = INPUT 2 (optional). Row 0 = main row, row 1 = parallel lane. */
struct CellPos
{
    int path = 0, row = 0, col = 0;
    bool operator== (const CellPos& o) const noexcept   { return path == o.path && row == o.row && col == o.col; }
    bool operator!= (const CellPos& o) const noexcept   { return ! operator== (o); }
};

/** Owns the audio graph of one preset:

        INPUT 1 -> row 1 blocks ... [split] -> branch A (row 1) -+-> [mix] -> row 1 blocks ... -> PATH OUT 1 -+
                                            \\-> branch B (lane) -/                                            +-> MASTER -> out
        INPUT 2 -> (same, optional)  ................................................................ PATH OUT 2 -+

    The lane (row 2 of a path) runs in parallel to the main row between the first and the last column that holds a
    lane block. Every block is its own plugin instance in which all other sections of the plugin are switched off.

    Rules per row: one amp, one cab, one EQ, in that order from left to right; pre-FX pedals left of the row's amp,
    post-FX pedals right of it; one pedal of each type per section ("drive" = "overdrive").

    Scenes (A-E) store which blocks are on and - for knobs edited in "this scene" mode - their own values.
    Stomp switches 1-5 point at blocks. MIDI CCs (expression pedals) can be mapped to any knob.

    Threading: message thread only. Plugins are created asynchronously and handed to the graph, which swaps its
    render sequence without blocking audio. When a preset is loaded, instances of the same plugin module are reused
    (new state applied) instead of being created again, which makes preset changes much faster. */
class ChainEngine : public ChangeBroadcaster
{
public:
    static constexpr int numCols = 8, numPaths = 2, numRows = 2, numScenes = 5, numStomps = 5;

    ChainEngine (AudioPluginFormatManager& fm, AudioDeviceManager& dm);
    ~ChainEngine() override;

    //==============================================================================
    // Layout
    SlotProcessor* getAt (CellPos) const;
    std::optional<CellPos> positionOf (const SlotProcessor*) const;
    int idOf (const SlotProcessor*) const;
    SlotProcessor* byId (int id) const;
    std::vector<SlotProcessor*> getAllInOrder() const;            // path, row, column order
    int getNumSlots() const                                      { return (int) blocks.size(); }
    bool contains (const SlotProcessor* p) const                 { return idOf (p) >= 0; }

    struct Lane { bool active = false; int from = 0, to = 0; };
    Lane getLane (int path) const;

    bool isPathEnabled (int path) const                          { return path == 0 || path2Enabled; }
    void setPath2Enabled (bool);

    float getLaneGainDb (int path, int branch) const             { return liveLane (path, branch)->getGainDb(); }
    void setLaneGainDb (int path, int branch, float db)          { liveLane (path, branch)->setGainDb (db); markDirty(); }
    float getPathGainDb (int path) const                         { return pathOut[(size_t) path]->getGainDb(); }
    void setPathGainDb (int path, float db)                      { pathOut[(size_t) path]->setGainDb (db); markDirty(); }
    /** Stereo balance of a path's output, -1 (left) .. +1 (right): e.g. INPUT 1 left, INPUT 2 right. */
    float getPathPan (int path) const                            { return pathOut[(size_t) path]->getPan(); }
    void setPathPan (int path, float pan)                        { pathOut[(size_t) path]->setPan (pan); markDirty(); sendChangeMessage(); }

    /** Empty string if the module may go there, otherwise why not. */
    String canPlace (const ModuleSpec&, CellPos, const SlotProcessor* replacing = nullptr) const;
    /** The block that placing this module would replace because of "one of each" (other than the one in the cell). */
    SlotProcessor* wouldReplace (const ModuleSpec&, CellPos) const;
    /** Where a module of this kind fits best in a row: first free column that obeys the rules (-1 if none). */
    int suggestColumn (const ModuleSpec&, int path, int row) const;

    /** 'then' runs once the block is in place (not if the load failed or another preset was loaded meanwhile). */
    void placeModule (const ModuleSpec&, CellPos, std::function<void (SlotProcessor*)> then = {});
    /** Amp + its cab and EQ from the same plugin, placed after the amp in the same row (one tap in the picker). */
    void placeRig (const ModuleSpec& amp, const std::optional<ModuleSpec>& cab, const std::optional<ModuleSpec>& eq, CellPos,
                   std::function<void (SlotProcessor*)> thenAmp = {});
    /** Built-in blocks: the NAM capture / IR the block plays (it is renamed after the file). */
    void setNativeFile (SlotProcessor*, const File&);
    void removeModule (SlotProcessor*);
    /** Moves a block to another cell (swaps with the block there). Returns an error text if a rule forbids it. */
    String moveModule (SlotProcessor*, CellPos to);
    void clearChain();

    bool isLoading() const noexcept                              { return pendingLoads > 0 || loadingPreset; }
    /** While a preset loads: blocks placed so far / blocks in the preset. */
    std::pair<int, int> getLoadProgress() const noexcept         { return { loadDone, loadTotal }; }
    /** "0.84 s - 6 reused, 2 new" for the last preset load. */
    String getLastLoadReport() const                             { return lastLoadReport; }

    /** Plugin instances kept loaded (asleep, no CPU) after a preset change, so that the next preset that needs them
        loads quickly. Costs memory only. */
    void setMaxSpareInstances (int n);
    int getMaxSpareInstances() const noexcept                    { return maxSpares; }
    int getNumSpareInstances() const noexcept                    { return (int) spares.size(); }

    /** Shared instances: neighbouring blocks of one plugin (in the plugin's own order, no gain set between them)
        run in ONE instance - fewer instances to load, less CPU, the same sound. Groups form and split by themselves
        as blocks are added, moved or removed. */
    bool isSharingInstances() const noexcept                     { return shareInstances; }
    void setShareInstances (bool);
    /** Plugin instances the chain runs in (blocks minus shared ones). */
    int getNumInstances() const;
    /** Block gains go through here: a gain between shared blocks splits their group (and 0 dB joins it again). */
    void setBlockGainDb (SlotProcessor*, bool input, float db);

    /** Gapless preset changes: the old preset keeps playing while the new one is built, then they crossfade. */
    bool isGapless() const noexcept                              { return gapless; }
    void setGapless (bool on)                                    { gapless = on; }
    /** Loads instances in the background (as spares) for presets that may come next, so changing to them is
        quick. 'chains' = saved presets (XML). Runs one instance at a time while nothing else loads. */
    void prepareInstancesFor (const std::vector<std::unique_ptr<XmlElement>>& chains);

    /** Amp / cab / EQ link: the cab and EQ blocks of the same plugin in the amp's row follow its channel. */
    bool isRigLinked() const noexcept                            { return rigLinked; }
    void setRigLinked (bool);
    /** The amp block whose channel this cab / EQ follows (nullptr if not linked). */
    SlotProcessor* linkedAmpOf (const SlotProcessor*) const;
    SlotProcessor* getLastAdded() const noexcept                 { return lastAdded; }

    //==============================================================================
    // Scenes, stomps, expression
    int getCurrentScene() const noexcept                         { return currentScene; }
    void selectScene (int index);
    String getSceneName (int i) const                            { return scenes[(size_t) i].name; }
    void setSceneName (int i, const String& n)                   { scenes[(size_t) i].name = n; markDirty(); sendChangeMessage(); }
    void copyScene (int from, int to);

    enum class EditScope { thisScene, allScenes };
    EditScope getEditScope() const noexcept                      { return editScope; }
    void setEditScope (EditScope s)                              { editScope = s; sendChangeMessage(); }
    /** Number of values that differ per scene for this block (shown as a badge). */
    int countSceneValues (const SlotProcessor*) const;

    void setEngaged (SlotProcessor*, bool on);                   // footswitch / power: stored in the current scene
    bool isEngaged (const SlotProcessor* p) const                { return p != nullptr && p->isEngaged(); }

    /** UI changed a control: applies it and stores it according to the edit scope. */
    void setControl (SlotProcessor*, const ModuleControls::Control&, float normalised, bool isFinal);
    void selectVariant (SlotProcessor*, int index);
    void selectCab (SlotProcessor*, int index);

    SlotProcessor* getStomp (int sw) const                       { return byId (stomps[(size_t) sw]); }
    void setStomp (int sw, SlotProcessor*);
    int stompIndexOf (const SlotProcessor*) const;

    struct ExprMap { int cc = -1; int blockId = -1; String key; float lo = 0.0f, hi = 1.0f; };
    const std::vector<ExprMap>& getExpressionMaps() const        { return exprMaps; }
    void startMidiLearn (SlotProcessor*, const String& controlKey);
    bool isLearning() const noexcept                             { return learn.blockId >= 0; }
    void cancelMidiLearn()                                       { learn = {}; sendChangeMessage(); }
    void removeExpressionMap (int index);
    /** Returns true if the CC was used (mapping or learn). */
    bool handleExpressionCC (int cc, int value);

    //==============================================================================
    // Globals
    StageProcessor& getInput() noexcept                          { return *inputs[0]; }
    StageProcessor& getMaster() noexcept                         { return *masterProc; }
    void setTranspose (int semitones);
    int getTranspose() const noexcept                            { return transpose; }

    int getTotalLatencySamples() const;
    float getTotalPluginCpu() const;
    /** CPU of the whole audio callback (0..1), as the device manager measures it. */
    float getAudioCpu() const                                    { return (float) deviceManager.getCpuUsage(); }
    /** Blocks whose plugin is processing audio right now (not bypassed or asleep). */
    int getNumProcessingBlocks() const;

    //==============================================================================
    /** Replaces the chain with the modules a Neural DSP preset file uses (one block per active pedal, amp, cab, EQ),
        in one row. 'modules' = every module of that plugin (from the catalog). Returns an error text or {}. */
    String importPluginPreset (const File& presetFile, const std::vector<ModuleSpec>& modules);

    bool isDirty() const noexcept                                { return dirty; }
    void markDirty()                                             { dirty = true; }
    void clearDirty()                                            { dirty = false; sendChangeMessage(); }

    //==============================================================================
    std::unique_ptr<XmlElement> createXml() const;
    /** Returns an empty string on success, otherwise a message for the user. Reads v2 (0.3) chains too. */
    String loadFromXml (const XmlElement&);

    std::function<void (SlotProcessor*)> onSlotAboutToBeRemoved;
    /** A block got a new processor (it joined / left a shared instance): views showing 'old' should show 'now'. */
    std::function<void (SlotProcessor* old, SlotProcessor* now)> onSlotReplaced;
    std::function<void (const String&)> onMessage;

private:
    using Node = AudioProcessorGraph::Node;

    struct Block
    {
        int id = 0;
        CellPos pos;
        Node::Ptr node;
        SlotProcessor* proc = nullptr;

        const ModuleSpec& spec() const          { return proc->getSpec(); }
    };

    struct LoadItem
    {
        ModuleSpec spec;
        MemoryBlock state;
        float inDb = 0.0f, outDb = 0.0f;
        int id = 0;
        CellPos pos;

        std::optional<Block> reuse;       // instance picked for this item when the load started
        ValueTree preset;                 // plugin preset to apply (importPluginPreset)
        bool presetOn = true;
        bool guest = false;               // shares the instance of a neighbouring item (no instance of its own)
    };

    /** One block (or load item) as the sharing rules see it. */
    struct ShareEntry
    {
        CellPos pos;
        const ModuleSpec* spec = nullptr;
        float inDb = 0.0f, outDb = 0.0f;
        XmlElement* model = nullptr;      // any state of this plugin (for the plugin's internal order)
        bool usable = false;
    };

    struct Scene
    {
        String name;
        std::map<int, bool> engaged;                           // block id -> on
        std::map<std::pair<int, String>, float> values;        // (block id, key) -> value
    };

    Block* find (const SlotProcessor*);
    const Block* find (const SlotProcessor*) const;
    const Block* blockAt (CellPos) const;
    int ampColumn (int path, int row, const SlotProcessor* ignore = nullptr) const;

    void createModule (const LoadItem&, std::function<void (Block)> place);
    void placeBlock (Block);
    void destroyBlock (Block&);
    void structureChanged();
    void rebuildConnections();
    void applyGlobals();
    void notify (const String&);

    // shared instances
    std::vector<ShareEntry> shareEntries (const std::vector<Block>&, std::optional<CellPos> skip) const;
    std::vector<std::vector<size_t>> shareGroups (const std::vector<ShareEntry>&) const;
    bool joinsGroup (const ModuleSpec&, CellPos) const;
    void markGuests (std::vector<LoadItem>&);
    void regroup();
    void scheduleRegroup();
    void promote (int blockId);
    void replaceProc (Block&, Block replacement);
    static void unlink (SlotProcessor*);

    // gapless
    void connectChain (const std::vector<Block>&, int side);
    void startCrossfade();
    void releaseOutgoing();
    void prepareNext();
    std::vector<LoadItem> itemsFromXml (const XmlElement&, bool forPreparing);

    void loadNext (std::shared_ptr<std::vector<LoadItem>>, size_t index, int gen);
    void beginLoad();                                   // current blocks -> reuse pool
    void startLoad (std::shared_ptr<std::vector<LoadItem>>);
    void assignReuse (std::vector<LoadItem>&);
    void reclaimPending();                              // unplaced reuse instances of an interrupted load -> pool
    void finishLoad();
    void parkSpare (Block);
    int spareCap() const;
    void trimSpares();
    void syncLinked (SlotProcessor* amp);
    void syncAllLinked();
    void rememberEngagedStates();
    void applyScene (int index);
    void storeValue (int blockId, const String& key, float v, float previous);
    float currentValueOf (SlotProcessor*, const String& key) const;
    void forgetBlock (int id);
    void resetScenes();

    AudioPluginFormatManager& formatManager;
    AudioDeviceManager& deviceManager;

    AudioProcessorGraph graph;
    AudioProcessorPlayer player;

    Node::Ptr ioInNode, ioOutNode, masterNode;
    std::array<Node::Ptr, numPaths> inputNodes, pathOutNodes;
    // per side (live preset / outgoing preset of a gapless change): lane levels and the crossfade stage
    std::array<std::array<std::array<Node::Ptr, 2>, numPaths>, 2> laneGainNodes;
    std::array<std::array<Node::Ptr, numPaths>, 2> fadeNodes;
    std::array<StageProcessor*, numPaths> inputs {}, pathOut {};
    std::array<std::array<std::array<StageProcessor*, 2>, numPaths>, 2> laneGainSides {};
    std::array<std::array<StageProcessor*, numPaths>, 2> fades {};
    int liveSide = 0;
    StageProcessor* liveLane (int path, int branch) const        { return laneGainSides[(size_t) liveSide][(size_t) path][(size_t) branch]; }
    StageProcessor* masterProc = nullptr;

    std::vector<Block> blocks;
    std::vector<Block> reusePool;        // previous preset's instances while a preset loads
    std::vector<Block> spares;           // instances kept for later presets (bypassed, unconnected)
    std::vector<Block> outgoing;         // gapless change: the previous preset, playing until the new one is ready
    bool outgoingPath2 = false;
    std::set<int> promoting;             // guests that are getting an instance of their own
    bool shareInstances = true, regroupPending = false, gapless = true;
    std::vector<std::vector<LoadItem>> toPrepare;   // presets whose instances are being loaded in the background
    bool preparing = false;
    std::map<String, MemoryBlock> defaultStates;   // plugin id -> state of a fresh instance
    std::shared_ptr<std::vector<LoadItem>> pendingItems;
    int maxSpares = 3;
    bool rigLinked = true, loadingPreset = false, dirtyAfterLoad = false;
    int loadDone = 0, loadTotal = 0, loadNew = 0, loadReused = 0, loadShared = 0;
    double loadStartMs = 0.0;
    String lastLoadReport;
    int nextId = 1;
    bool path2Enabled = false;

    std::array<Scene, numScenes> scenes;
    std::map<std::pair<int, String>, float> baseValues;
    int currentScene = 0;
    EditScope editScope = EditScope::thisScene;
    std::array<int, numStomps> stomps {};
    std::vector<ExprMap> exprMaps;
    ExprMap learn;

    SlotProcessor* lastAdded = nullptr;
    int transpose = 0;
    int generation = 0;
    int pendingLoads = 0;
    bool dirty = false;

    JUCE_DECLARE_WEAK_REFERENCEABLE (ChainEngine)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChainEngine)
};
