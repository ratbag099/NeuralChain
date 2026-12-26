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
class ChainEngine : public ChangeBroadcaster,
                    private ChangeListener
{
public:
    static constexpr int numCols = 8, numPaths = 2, numRows = 2, numScenes = 6, numStomps = 6;   // switch 6 = scene F / stomp 6 (its hold changes mode)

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
    /** state: a block's saved state (paste), else the plugin's defaults. */
    void placeModule (const ModuleSpec&, CellPos, std::function<void (SlotProcessor*)> then = {},
                      const MemoryBlock* state = nullptr, float inDb = 0.0f, float outDb = 0.0f);
    /** Amp + its cab and EQ from the same plugin, placed after the amp in the same row (one tap in the picker). */
    void placeRig (const ModuleSpec& amp, const std::optional<ModuleSpec>& cab, const std::optional<ModuleSpec>& eq, CellPos,
                   std::function<void (SlotProcessor*)> thenAmp = {});
    /** Built-in blocks: the NAM capture / IR the block plays (it is renamed after the file). */
    void setNativeFile (SlotProcessor*, const File&);
    void removeModule (SlotProcessor*);
    /** Moves a block to another cell (swaps with the block there). Returns an error text if a rule forbids it. */
    String moveModule (SlotProcessor*, CellPos to);
    /** Amp, cab and EQ of one plugin grouped: dragging one moves all three (saved with the preset). */
    bool isRigGrouped() const noexcept                           { return rigGrouped; }
    void setRigGrouped (bool g)                                  { rigGrouped = g; markDirty(); sendChangeMessage(); }
    /** The amp / cab / EQ blocks of one plugin in the row of p (amp first, by column) - p's rig, even if not grouped. */
    std::vector<SlotProcessor*> rigOf (const SlotProcessor* p) const;
    /** Moves a grouped rig: the grabbed block goes to 'to', the others keep their distance to it; blocks in the way
        take the cells the rig leaves. */
    String moveRig (SlotProcessor* grabbed, CellPos to);
    void clearChain();

    bool isLoading() const noexcept                              { return pendingLoads > 0 || loadingPreset; }
    /** True while the previous preset is still playing (gapless change / spillover tails). */
    bool hasOutgoing() const noexcept                            { return ! outgoing.empty() || ! tails.empty(); }
    /** The audio graph (tests and the plugin version drive it without an audio device). */
    AudioProcessorGraph& getGraph() noexcept                     { return graph; }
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
    /** Auto-arrange (needs shared instances): when a block is placed next to blocks of the same plugin in an order the
        plugin cannot share, they are put into the plugin's own order (sharing wins over the exact placement). */
    bool isAutoArrange() const noexcept                          { return autoArrange; }
    void setAutoArrange (bool on)                                { autoArrange = on; }
    /** Puts neighbouring blocks of one plugin on this path into the plugin's order where that lets them share one
        instance. Returns true if blocks moved. */
    bool arrangeForSharing (int path);

    /** Spillover (needs gapless): on a preset change the old preset stops getting the guitar but keeps playing until
        its delay / reverb tails have died away (at most 10 s), instead of being cut. */
    bool isSpillover() const noexcept                            { return spillover; }
    /** Separate-process mode: the new instances of a preset start loading at the same time (each in its own
        helper process) instead of one after another. */
    void setParallelLoading (bool on)                            { parallelLoading = on; }
    void setSpillover (bool on)                                  { spillover = on; SlotProcessor::tailSpillEnabled = on; }

    /** Spillover of this preset (saved in it), used when changing away from it: -1 = the app setting (tails ring out
        up to maxSpillSeconds), 0 = its tails are cut, n = they ring out for at most n seconds. */
    static constexpr int maxSpillSeconds = 10;
    int getPresetSpillSeconds() const noexcept                   { return presetSpill; }
    void setPresetSpillSeconds (int seconds)                     { presetSpill = jlimit (-1, maxSpillSeconds, seconds); markDirty(); }

    /** Metronome click on its own outputs: 0 = main output, 1 = 3/4, 2 = 5/6, 3 = 7/8. Falls back to the main output
        when the interface has no such outputs (or they are not enabled in the audio settings). */
    void setClickOutput (int pair);
    /** Output channels the audio device has enabled. */
    int getNumOutputChannels() const;
    /** Loads instances in the background (as spares) for presets that may come next, so changing to them is
        quick. 'chains' = saved presets (XML). Runs one instance at a time while nothing else loads. The spare pool
        grows to hold all of them at once (per plugin, the most any of them uses). */
    void prepareInstancesFor (const std::vector<std::unique_ptr<XmlElement>>& chains);

    /** GET READY: loads - and keeps - enough instances to change between any two of these presets without loading a
        plugin. (Plugins load on the message thread: while one does, footswitches wait.) Empty = nothing is kept. */
    void prepareGig (const std::vector<std::unique_ptr<XmlElement>>& chains);
    struct GigStatus
    {
        int loaded = 0, needed = 0;       // plugin instances
        bool busy = false;                // still loading
        StringArray failed;               // plugins that did not load
    };
    GigStatus getGigStatus() const;
    /** What a saved preset needs that is not on this computer: plugins, captures, IRs. */
    StringArray findMissing (const XmlElement& chain);
    /** Keep one spare instance of each of these plugins loaded (loaded in the background, kept by the spare trimming),
        so a preset never waits for the first instance of a plugin. Empty = off. */
    void setWarmPlugins (std::vector<ModuleSpec>);

    /** Amp / cab / EQ link: the cab and EQ blocks of the same plugin in the amp's row follow its channel. */
    bool isRigLinked() const noexcept                            { return rigLinked; }
    void setRigLinked (bool);

    /** Cabs off (app-wide, for playing through a real cab): every cab block - plugin cab, IR Cab, any block with the
        cab role - is switched off, in every preset and scene. Presets are not changed: their scenes keep the cab on, and
        turning this off brings it back. Saved by the app. */
    void setCabsOff (bool);
    bool areCabsOff() const noexcept                             { return cabsOff; }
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

    /** An expression pedal (CC) on a knob. heel / toe: the CC values the pedal really sends at its two ends (many
        stop short of 0 / 127); lo / hi: the knob range it sweeps (hi < lo turns it around); curve: 0 linear,
        1 slow start (more travel for the low end), 2 fast start. */
    struct ExprMap
    {
        int cc = -1; int blockId = -1; String key; float lo = 0.0f, hi = 1.0f;
        int heel = 0, toe = 127, curve = 0;
    };
    static constexpr int numExprCurves = 3;
    const std::vector<ExprMap>& getExpressionMaps() const        { return exprMaps; }
    /** Changes the setup of mapping 'index' (heel, toe, range, curve - not its CC or knob). */
    void setExpressionMap (int index, const ExprMap&);
    /** Pedal position 0..1 for a raw CC value under that mapping's heel / toe and curve. */
    static float expressionPosition (const ExprMap&, int value);
    /** The last value each CC sent (-1 = none yet) - for the live view of the pedal setup. */
    int getLastCCValue (int cc) const noexcept                   { return isPositiveAndBelow (cc, 128) ? lastCC[(size_t) cc] : -1; }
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

    /** Gate / transpose the same in every preset: loading a preset leaves them as they are, and their values are kept
        in the app's settings instead of the preset. Off = each preset has its own (as saved). */
    bool isGateGlobal() const noexcept                           { return gateGlobal; }
    bool isTransposeGlobal() const noexcept                      { return transposeGlobal; }
    void setGateGlobal (bool);
    void setTransposeGlobal (bool);
    /** The gate was changed (on / off, threshold): stored in the settings when it is global, else the preset is edited. */
    void gateChanged();

    int getTotalLatencySamples() const;
    float getTotalPluginCpu() const;
    /** CPU of the whole audio callback (0..1), as the device manager measures it. */
    float getAudioCpu() const                                    { return (float) deviceManager.getCpuUsage(); }
    /** The open audio device (nullptr when there is none, e.g. inside a DAW). */
    AudioIODevice* getAudioDevice() const                        { return deviceManager.getCurrentAudioDevice(); }
    /** Blocks whose plugin is processing audio right now (not bypassed or asleep). */
    int getNumProcessingBlocks() const;

    //==============================================================================
    /** Replaces the chain with the modules a Neural DSP preset file uses (one block per active pedal, amp, cab, EQ),
        in one row. 'modules' = every module of that plugin (from the catalog). Returns an error text or {}. */
    String importPluginPreset (const File& presetFile, const std::vector<ModuleSpec>& modules);

    bool isDirty() const noexcept                                { return dirty; }
    void markDirty()                                             { dirty = true; }
    void clearDirty()                                            { dirty = false; sendChangeMessage(); }
    /** The next load (loadFromXml) ends as edited (A/B compare: the edits come back). Call before loading. */
    void markDirtyAfterLoad()                                    { dirtyAfterLoad = true; }

    /** The metronome keeps its global settings unless this preset stores its own copy (tempo, beats, accent, level,
        sound). A preset that stores them applies them when it loads. */
    bool isMetronomeInPreset() const noexcept                    { return metInPreset; }
    void setMetronomeInPreset (bool);
    /** Applies the settings this preset was loaded or saved with. False when it stores none. */
    bool loadMetronomeFromPreset();

    //==============================================================================
    std::unique_ptr<XmlElement> createXml() const;
    /** Returns an empty string on success, otherwise a message for the user. Reads v2 (0.3) chains too. */
    String loadFromXml (const XmlElement&);

    std::function<void (SlotProcessor*)> onSlotAboutToBeRemoved;
    /** A block got a new processor (it joined / left a shared instance): views showing 'old' should show 'now'. */
    std::function<void (SlotProcessor* old, SlotProcessor* now)> onSlotReplaced;
    std::function<void (const String&)> onMessage;

    /** A preset's plugin is not where the preset says (made on another computer, e.g. Windows -> Steam Deck): returns
        the installed plugin to use instead (found by name), or nothing. Any thread. */
    std::function<std::optional<PluginDescription> (const PluginDescription&)> relocatePlugin;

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
    void connectChain (const std::vector<Block>&, int side, bool path2);
    void startCrossfade();
    void watchSpillover (int gen, int ticks, int quietTicks);
    void releaseOutgoing();
    void changeListenerCallback (ChangeBroadcaster*) override;   // audio device changed: rewire the click output
    void prepareNext();
    std::vector<LoadItem> itemsFromXml (const XmlElement&, bool forPreparing);

    void loadNext (std::shared_ptr<std::vector<LoadItem>>, size_t index, int gen);
    void beginLoad();                                   // current blocks -> reuse pool
    /** Input, gate, path and master levels belong to both presets of a gapless change: set at once if nothing plays,
        else when the new preset takes over (finishLoad), so the old one does not jump in level. */
    void setLevels (std::function<void()> apply);
    std::function<void()> pendingLevels;
    bool isWaitingForCaptures();                        // NAM files still loading in the new preset (2 s at most)
    double captureWaitStart = 0.0;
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
    void applyScene (int index, bool ringOut = false);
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
    // three sides: the live preset, the previous one (crossfading / spilling) and an older one whose tails still ring
    static constexpr int numSides = 3;
    std::array<std::array<std::array<Node::Ptr, 2>, numPaths>, numSides> laneGainNodes;
    std::array<std::array<Node::Ptr, numPaths>, numSides> fadeNodes;
    // per side: the guitar feeding that side's chain (shut for the old preset while its tails spill over)
    std::array<std::array<Node::Ptr, numPaths>, numSides> feedNodes;
    std::array<std::array<StageProcessor*, numPaths>, numSides> feeds {};
    Node::Ptr clickNode;
    std::array<StageProcessor*, numPaths> inputs {}, pathOut {};
    std::array<std::array<std::array<StageProcessor*, 2>, numPaths>, numSides> laneGainSides {};
    std::array<std::array<StageProcessor*, numPaths>, numSides> fades {};
    int outSide = 1;                     // side of 'outgoing'
    bool spilling = false;               // 'outgoing' no longer gets the guitar, its tails ring out
    struct Tail { std::vector<Block> blocks; int side = 0; bool path2 = false; int id = 0; };
    std::vector<Tail> tails;             // older presets whose tails still ring (a quick second change)
    int nextTailId = 1;
    void watchIsolation (SlotProcessor*, int step, bool force);
    void watchTail (int id, int ticks, int quietTicks);
    void releaseTail (int id);
    int liveSide = 0;
    StageProcessor* liveLane (int path, int branch) const        { return laneGainSides[(size_t) liveSide][(size_t) path][(size_t) branch]; }
    StageProcessor* masterProc = nullptr;

    std::vector<Block> blocks;
    std::vector<Block> reusePool;        // previous preset's instances while a preset loads
    std::vector<Block> spares;           // instances kept for later presets (bypassed, unconnected)
    std::vector<Block> outgoing;         // gapless change: the previous preset, playing until the new one is ready
    bool outgoingPath2 = false;
    std::set<int> promoting;             // guests that are getting an instance of their own
    bool shareInstances = true, regroupPending = false, gapless = true, spillover = true, autoArrange = true;
    bool parallelLoading = false;
    int presetSpill = -1;                // this preset's tail length (see getPresetSpillSeconds)
    int outgoingSpill = -1;              // ... of the preset being changed away from
    int spillMaxTicks = maxSpillSeconds * 10;   // the running spillover's limit (100 ms ticks)

    /** An instance started early for a load item (parallel loading). */
    struct Prefetch
    {
        std::unique_ptr<AudioPluginInstance> instance;
        String error;
        bool done = false, cancelled = false;
        std::function<void (std::unique_ptr<AudioPluginInstance>, const String&)> waiter;
    };
    std::map<int, std::shared_ptr<Prefetch>> prefetches;      // by load item id
    void startPrefetches (const std::vector<LoadItem>&);
    void cancelPrefetches();
    std::vector<std::vector<LoadItem>> toPrepare;   // presets whose instances are being loaded in the background
    std::vector<ModuleSpec> warmPlugins;            // one spare of each of these is kept loaded
    bool isLastWarmSpare (const Block&) const;
    struct GigNeed { ModuleSpec spec; int count = 0; };
    std::map<String, GigNeed> gig;                  // plugin -> instances to keep (GET READY)
    std::set<String> prepareFailed;                 // plugins that did not load in the background: not tried again and again
    int countInstances (const String& key) const;   // everywhere: playing, ringing out, spare
    bool isShortForGig (const String& key) const;
    bool preparing = false;
    std::map<String, MemoryBlock> defaultStates;   // plugin id -> state of a fresh instance
    std::shared_ptr<std::vector<LoadItem>> pendingItems;
    int maxSpares = 3;
    int preparedNeed = 0;                           // spares the prepared presets need together (see spareCap)
    bool rigLinked = true, rigGrouped = false, loadingPreset = false, dirtyAfterLoad = false;
    bool cabsOff = false;
    void applyCabsOff();   // switches every cab block off while cabsOff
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
    std::map<std::pair<int, String>, float> exprPending;   // pedal values skipped by the 120 ms limit: block, knob -> value
    bool exprFlushWaiting = false;
    std::map<int, uint32> lastStateEdit;                   // block -> when the pedal last edited its state (ms)
    void flushExpression();
    std::array<int, 128> lastCC = makeLastCC();
    static std::array<int, 128> makeLastCC()                     { std::array<int, 128> a; a.fill (-1); return a; }

    SlotProcessor* lastAdded = nullptr;
    int transpose = 0;
    bool gateGlobal = false, transposeGlobal = false;
    void storeGlobalGate();
    int generation = 0;
    int pendingLoads = 0;
    bool dirty = false;
    bool metInPreset = false;
    mutable bool hasPresetMet = false;
    mutable Metronome::Settings presetMet;   // what the preset was loaded / last saved with

    JUCE_DECLARE_WEAK_REFERENCEABLE (ChainEngine)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChainEngine)
};
