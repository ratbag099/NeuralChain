#pragma once
#include "Common.h"
#include "Audio/SlotProcessor.h"
#include "Audio/StageProcessor.h"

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

    float getLaneGainDb (int path, int branch) const             { return laneGain[(size_t) path][(size_t) branch]->getGainDb(); }
    void setLaneGainDb (int path, int branch, float db)          { laneGain[(size_t) path][(size_t) branch]->setGainDb (db); markDirty(); }
    float getPathGainDb (int path) const                         { return pathOut[(size_t) path]->getGainDb(); }
    void setPathGainDb (int path, float db)                      { pathOut[(size_t) path]->setGainDb (db); markDirty(); }

    /** Empty string if the module may go there, otherwise why not. */
    String canPlace (const ModuleSpec&, CellPos, const SlotProcessor* replacing = nullptr) const;
    /** The block that placing this module would replace because of "one of each" (other than the one in the cell). */
    SlotProcessor* wouldReplace (const ModuleSpec&, CellPos) const;
    /** Where a module of this kind fits best in a row: first free column that obeys the rules (-1 if none). */
    int suggestColumn (const ModuleSpec&, int path, int row) const;

    void placeModule (const ModuleSpec&, CellPos);
    void removeModule (SlotProcessor*);
    /** Moves a block to another cell (swaps with the block there). Returns an error text if a rule forbids it. */
    String moveModule (SlotProcessor*, CellPos to);
    void clearChain();

    bool isLoading() const noexcept                              { return pendingLoads > 0; }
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

    bool isDirty() const noexcept                                { return dirty; }
    void markDirty()                                             { dirty = true; }
    void clearDirty()                                            { dirty = false; sendChangeMessage(); }

    //==============================================================================
    std::unique_ptr<XmlElement> createXml() const;
    /** Returns an empty string on success, otherwise a message for the user. Reads v2 (0.3) chains too. */
    String loadFromXml (const XmlElement&);

    std::function<void (SlotProcessor*)> onSlotAboutToBeRemoved;
    std::function<void (const String&)> onMessage;

private:
    using Node = AudioProcessorGraph::Node;

    struct Block
    {
        int id = 0;
        CellPos pos;
        Node::Ptr node;
        SlotProcessor* proc = nullptr;
    };

    struct LoadItem
    {
        ModuleSpec spec;
        MemoryBlock state;
        float inDb = 0.0f, outDb = 0.0f;
        int id = 0;
        CellPos pos;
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

    void loadNext (std::shared_ptr<std::vector<LoadItem>>, size_t index, int gen);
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
    std::array<std::array<Node::Ptr, 2>, numPaths> laneGainNodes;
    std::array<StageProcessor*, numPaths> inputs {}, pathOut {};
    std::array<std::array<StageProcessor*, 2>, numPaths> laneGain {};
    StageProcessor* masterProc = nullptr;

    std::vector<Block> blocks;
    std::vector<Block> reusePool;        // previous preset's instances while a preset loads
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
