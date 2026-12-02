#include "Audio/ChainEngine.h"
#include "Audio/Tempo.h"
#include "Settings/CrashHandler.h"
#include "Modules/NdspModel.h"

using UpdateKind = AudioProcessorGraph::UpdateKind;

namespace
{
    String reuseKey (const ModuleSpec& s)
    {
        return s.plugin.fileOrIdentifier + "|" + ModuleTypes::roleName (s.role) + "|" + s.sectionTag + "|" + s.effectTag;
    }

    /** Any instance of the same plugin can become any of its modules (every block is the whole plugin with all
        other sections switched off), so instances are reused per plugin. */
    String pluginKey (const ModuleSpec& s)
    {
        return s.plugin.fileOrIdentifier;
    }

    /** Signal order of pedals inside a Neural DSP plugin (for presets imported from the plugin). */
    int pedalOrder (const ModuleSpec& s)
    {
        static const StringArray pre  { "compressor", "wah", "pitch", "octaver", "boost", "drive", "distortion", "fuzz",
                                        "chorus", "flanger", "phaser", "tremolo", "delay", "reverb" };
        static const StringArray post { "eq", "compressor", "chorus", "flanger", "phaser", "tremolo", "pitch", "octaver",
                                        "delay", "reverb" };
        const auto& order = s.role == ModuleRole::pre ? pre : post;
        const int i = order.indexOf (s.effectType);
        return (s.sectionTag.containsIgnoreCase ("wah") || s.sectionTag.containsIgnoreCase ("comp") ? 0 : 100)
               + (i >= 0 ? i : 50);
    }

    /** Checks one row of a (possibly hypothetical) layout against the rules. */
    String validateRow (const std::vector<std::pair<const ModuleSpec*, int>>& row)
    {
        int ampCol = -1, cabCol = -1, eqCol = -1;
        int amps = 0, cabs = 0, eqs = 0;

        for (auto& [spec, col] : row)
        {
            if (spec->role == ModuleRole::amp) { ++amps; ampCol = col; }
            if (spec->role == ModuleRole::cab) { ++cabs; cabCol = col; }
            if (spec->role == ModuleRole::eq)  { ++eqs;  eqCol = col; }
        }

        if (amps > 1) return "Only one amp per row";
        if (cabs > 1) return "Only one cab per row";
        if (eqs > 1)  return "Only one EQ per row";
        if (ampCol >= 0 && cabCol >= 0 && cabCol < ampCol) return "The cab goes after the amp";
        if (ampCol >= 0 && eqCol >= 0 && eqCol < ampCol)   return "The EQ goes after the amp";
        if (cabCol >= 0 && eqCol >= 0 && eqCol < cabCol)   return "The EQ goes after the cab";

        for (size_t i = 0; i < row.size(); ++i)
        {
            auto& [spec, col] = row[i];

            if (ampCol >= 0 && spec->role == ModuleRole::pre && col > ampCol)
                return "Pre-FX pedals go before the amp";
            if (ampCol >= 0 && spec->role == ModuleRole::post && col < ampCol)
                return "Post-FX pedals go after the amp";

            if (ModuleTypes::isPedal (spec->role))
                for (size_t j = i + 1; j < row.size(); ++j)
                    if (row[j].first->role == spec->role && row[j].first->effectType == spec->effectType)
                        return "Only one " + ModuleTypes::effectTypeTitle (spec->effectType).toLowerCase()
                               + " per " + ModuleTypes::roleTitle (spec->role) + " section";
        }

        return {};
    }
}

ChainEngine::ChainEngine (AudioPluginFormatManager& fm, AudioDeviceManager& dm)
    : formatManager (fm), deviceManager (dm)
{
    ioInNode  = graph.addNode (std::make_unique<AudioProcessorGraph::AudioGraphIOProcessor> (AudioProcessorGraph::AudioGraphIOProcessor::audioInputNode));
    ioOutNode = graph.addNode (std::make_unique<AudioProcessorGraph::AudioGraphIOProcessor> (AudioProcessorGraph::AudioGraphIOProcessor::audioOutputNode));

    auto addStage = [this] (StageProcessor::Kind kind, StageProcessor*& ptr) -> Node::Ptr
    {
        auto p = std::make_unique<StageProcessor> (kind);
        ptr = p.get();
        return graph.addNode (std::move (p));
    };

    for (int p = 0; p < numPaths; ++p)
    {
        inputNodes[(size_t) p] = addStage (StageProcessor::Kind::input, inputs[(size_t) p]);
        pathOutNodes[(size_t) p] = addStage (StageProcessor::Kind::gain, pathOut[(size_t) p]);
        for (int b = 0; b < 2; ++b)
        {
            laneGainNodes[(size_t) p][(size_t) b] = addStage (StageProcessor::Kind::gain, laneGain[(size_t) p][(size_t) b]);
            laneGain[(size_t) p][(size_t) b]->setGainDb (-3.0f);
        }
    }

    masterNode = addStage (StageProcessor::Kind::master, masterProc);

    inputs[0]->setFeedsTuner (true);
    inputs[1]->setInputMode (StageProcessor::right);   // INPUT 2 = second input of the interface
    inputs[1]->setGateEnabled (false);                 // the one gate belongs to the guitar on INPUT 1

    resetScenes();
    rebuildConnections();

    player.setProcessor (&graph);
    deviceManager.addAudioCallback (&player);
}

ChainEngine::~ChainEngine()
{
    ++generation;
    deviceManager.removeAudioCallback (&player);
    player.setProcessor (nullptr);
    blocks.clear();
    reusePool.clear();
    spares.clear();
    pendingItems.reset();
    graph.clear();
}

//==============================================================================
ChainEngine::Block* ChainEngine::find (const SlotProcessor* p)
{
    for (auto& b : blocks)
        if (b.proc == p)
            return &b;
    return nullptr;
}

const ChainEngine::Block* ChainEngine::find (const SlotProcessor* p) const
{
    for (auto& b : blocks)
        if (b.proc == p)
            return &b;
    return nullptr;
}

const ChainEngine::Block* ChainEngine::blockAt (CellPos pos) const
{
    for (auto& b : blocks)
        if (b.pos == pos)
            return &b;
    return nullptr;
}

SlotProcessor* ChainEngine::getAt (CellPos pos) const
{
    auto* b = blockAt (pos);
    return b != nullptr ? b->proc : nullptr;
}

std::optional<CellPos> ChainEngine::positionOf (const SlotProcessor* p) const
{
    if (auto* b = find (p))
        return b->pos;
    return std::nullopt;
}

int ChainEngine::idOf (const SlotProcessor* p) const
{
    auto* b = find (p);
    return b != nullptr ? b->id : -1;
}

SlotProcessor* ChainEngine::byId (int id) const
{
    if (id <= 0)
        return nullptr;

    for (auto& b : blocks)
        if (b.id == id)
            return b.proc;
    return nullptr;
}

std::vector<SlotProcessor*> ChainEngine::getAllInOrder() const
{
    std::vector<SlotProcessor*> out;
    for (int p = 0; p < numPaths; ++p)
        for (int r = 0; r < numRows; ++r)
            for (int c = 0; c < numCols; ++c)
                if (auto* s = getAt ({ p, r, c }))
                    out.push_back (s);
    return out;
}

ChainEngine::Lane ChainEngine::getLane (int path) const
{
    Lane lane;
    for (auto& b : blocks)
        if (b.pos.path == path && b.pos.row == 1)
        {
            lane.from = lane.active ? jmin (lane.from, b.pos.col) : b.pos.col;
            lane.to   = lane.active ? jmax (lane.to, b.pos.col) : b.pos.col;
            lane.active = true;
        }
    return lane;
}

int ChainEngine::ampColumn (int path, int row, const SlotProcessor* ignore) const
{
    for (auto& b : blocks)
        if (b.pos.path == path && b.pos.row == row && b.proc != ignore && b.proc->getSpec().role == ModuleRole::amp)
            return b.pos.col;
    return -1;
}

void ChainEngine::setPath2Enabled (bool on)
{
    if (on == path2Enabled)
        return;

    if (! on)
    {
        std::vector<SlotProcessor*> gone;
        for (auto& b : blocks)
            if (b.pos.path == 1)
                gone.push_back (b.proc);
        for (auto* p : gone)
            removeModule (p);
    }

    path2Enabled = on;
    markDirty();
    structureChanged();
}

int ChainEngine::getTotalLatencySamples() const
{
    int total = 0;
    for (auto& b : blocks)
        if (b.pos.path == 0 && b.pos.row == 0)
            total += b.proc->getLatencySamples();
    return total;
}

float ChainEngine::getTotalPluginCpu() const
{
    float total = 0.0f;
    for (auto& b : blocks)
        total += b.proc->getCpuLoad();
    return total;
}

int ChainEngine::getNumProcessingBlocks() const
{
    int n = 0;
    for (auto& b : blocks)
        if (b.proc->isProcessing())
            ++n;
    return n;
}

void ChainEngine::notify (const String& message)
{
    Logger::writeToLog (message);
    if (onMessage)
        onMessage (message);
}

//==============================================================================
// Rules

SlotProcessor* ChainEngine::wouldReplace (const ModuleSpec& spec, CellPos pos) const
{
    for (auto& b : blocks)
    {
        if (b.pos.path != pos.path || b.pos.row != pos.row || b.pos == pos)
            continue;

        const auto& s = b.proc->getSpec();
        if (ModuleTypes::isCore (spec.role) && s.role == spec.role)
            return b.proc;
        if (ModuleTypes::isPedal (spec.role) && s.role == spec.role && s.effectType == spec.effectType)
            return b.proc;
    }
    return nullptr;
}

String ChainEngine::canPlace (const ModuleSpec& spec, CellPos pos, const SlotProcessor* replacing) const
{
    if (! isPositiveAndBelow (pos.col, numCols) || ! isPositiveAndBelow (pos.row, numRows) || ! isPathEnabled (pos.path))
        return "No such slot";

    auto* replaced = wouldReplace (spec, pos);
    std::vector<std::pair<const ModuleSpec*, int>> row;

    for (auto& b : blocks)
        if (b.pos.path == pos.path && b.pos.row == pos.row && b.pos != pos && b.proc != replaced && b.proc != replacing)
            row.push_back ({ &b.proc->getSpec(), b.pos.col });

    row.push_back ({ &spec, pos.col });
    return validateRow (row);
}

int ChainEngine::suggestColumn (const ModuleSpec& spec, int path, int row) const
{
    for (int c = 0; c < numCols; ++c)
        if (getAt ({ path, row, c }) == nullptr && canPlace (spec, { path, row, c }).isEmpty())
            return c;
    return -1;
}

//==============================================================================
// Graph

void ChainEngine::rebuildConnections()
{
    for (auto& c : graph.getConnections())
        graph.removeConnection (c, UpdateKind::async);

    auto connect = [this] (const std::vector<Node::Ptr>& from, Node::Ptr to)
    {
        for (auto& f : from)
            for (int ch = 0; ch < 2; ++ch)
                graph.addConnection ({ { f->nodeID, ch }, { to->nodeID, ch } }, UpdateKind::async);
    };

    connect ({ ioInNode }, inputNodes[0]);
    connect ({ ioInNode }, inputNodes[1]);

    for (int p = 0; p < numPaths; ++p)
    {
        if (! isPathEnabled (p))
            continue;

        const auto lane = getLane (p);
        std::vector<Node::Ptr> prev { inputNodes[(size_t) p] };

        for (int col = 0; col < numCols; ++col)
        {
            if (lane.active && col == lane.from)
            {
                for (int branch = 0; branch < 2; ++branch)
                {
                    auto chain = prev;
                    for (int c = lane.from; c <= lane.to; ++c)
                        if (auto* b = blockAt ({ p, branch, c }))
                        {
                            connect (chain, b->node);
                            chain = { b->node };
                        }
                    connect (chain, laneGainNodes[(size_t) p][(size_t) branch]);
                }

                prev = { laneGainNodes[(size_t) p][0], laneGainNodes[(size_t) p][1] };
                col = lane.to;
                continue;
            }

            if (auto* b = blockAt ({ p, 0, col }))
            {
                connect (prev, b->node);
                prev = { b->node };
            }
        }

        connect (prev, pathOutNodes[(size_t) p]);
        connect ({ pathOutNodes[(size_t) p] }, masterNode);
    }

    connect ({ masterNode }, ioOutNode);
}

void ChainEngine::applyGlobals()
{
    // Transpose: applied once, by the first block(s) the guitar reaches on INPUT 1 - both branches if the lane
    // starts before any main-row block.
    std::vector<SlotProcessor*> entries;
    const auto lane = getLane (0);

    for (int c = 0; c < numCols && entries.empty(); ++c)
    {
        if (lane.active && c == lane.from)
        {
            for (int r = 0; r < 2; ++r)
                for (int cc = lane.from; cc <= lane.to; ++cc)
                    if (auto* s = getAt ({ 0, r, cc }); s != nullptr && ! s->isPlaceholder())
                    {
                        entries.push_back (s);
                        break;
                    }
            break;
        }

        if (auto* s = getAt ({ 0, 0, c }); s != nullptr && ! s->isPlaceholder())
            entries.push_back (s);
    }

    for (auto& b : blocks)
        b.proc->setTranspose (std::find (entries.begin(), entries.end(), b.proc) != entries.end() ? transpose : 0);
}

void ChainEngine::structureChanged()
{
    rebuildConnections();
    applyGlobals();
    sendChangeMessage();
}

void ChainEngine::setTranspose (int semitones)
{
    transpose = jlimit (-24, 24, semitones);
    applyGlobals();
    markDirty();
    sendChangeMessage();
}

void ChainEngine::destroyBlock (Block& b)
{
    if (b.proc == nullptr)
        return;

    if (onSlotAboutToBeRemoved)
        onSlotAboutToBeRemoved (b.proc);

    if (lastAdded == b.proc)
        lastAdded = nullptr;

    graph.removeNode (b.node->nodeID, UpdateKind::async);
    b = {};
}

//==============================================================================
// Creating blocks

void ChainEngine::createModule (const LoadItem& item, std::function<void (Block)> place)
{
    auto finishReuse = [this, &item] (Block b)
    {
        auto* proc = b.proc;
        const bool fresh = item.state.getSize() == 0;
        const auto it = defaultStates.find (pluginKey (item.spec));

        // a block added from the picker starts from the plugin's defaults, a preset block from its saved state
        if (fresh && it != defaultStates.end())
        {
            proc->adoptModule (item.spec, it->second);
            if (proc->getModel() != nullptr)
                proc->isolateModule (true);
        }
        else
        {
            proc->adoptModule (item.spec, item.state);
        }

        if (item.preset.isValid())
            proc->applyPreset (item.preset, item.presetOn);

        proc->setInputGainDb (item.inDb);
        proc->setOutputGainDb (item.outDb);
        b.id = item.id;
        b.pos = item.pos;
        ++loadReused;
        return b;
    };

    // 1) an instance picked for this item when the preset load started
    if (item.reuse && item.reuse->proc != nullptr)
    {
        place (finishReuse (*item.reuse));
        return;
    }

    // 2) a spare instance of the same plugin (kept from an earlier preset)
    for (auto it = spares.begin(); it != spares.end(); ++it)
        if (! it->proc->isPlaceholder() && pluginKey (it->proc->getSpec()) == pluginKey (item.spec))
        {
            Block b = *it;
            spares.erase (it);
            place (finishReuse (b));
            return;
        }

    // 3) a new instance
    double sr = 48000.0;
    int bs = 512;

    if (auto* dev = deviceManager.getCurrentAudioDevice())
    {
        sr = dev->getCurrentSampleRate();
        bs = dev->getCurrentBufferSizeSamples();
    }

    auto adopt = [this, item] (std::unique_ptr<SlotProcessor> proc)
    {
        proc->setInputGainDb (item.inDb);
        proc->setOutputGainDb (item.outDb);

        Block b;
        b.id = item.id;
        b.pos = item.pos;
        b.proc = proc.get();
        b.node = graph.addNode (std::move (proc), {}, UpdateKind::async);
        return b;
    };

    // A saved preset can reference a plugin that has since been uninstalled: keep a placeholder.
    if (File::isAbsolutePath (item.spec.plugin.fileOrIdentifier) && ! File (item.spec.plugin.fileOrIdentifier).exists())
    {
        notify (item.spec.plugin.name + " is not installed - keeping its block as a placeholder");
        place (adopt (std::make_unique<SlotProcessor> (item.spec, nullptr, "Plugin not found: " + item.spec.plugin.fileOrIdentifier, item.state)));
        return;
    }

    ++pendingLoads;
    ++loadNew;
    sendChangeMessage();

    const int gen = generation;
    WeakReference<ChainEngine> weakThis (this);
    const auto t0 = Time::getMillisecondCounterHiRes();

    formatManager.createPluginInstanceAsync (item.spec.plugin, sr, bs,
        [weakThis, gen, item, adopt, t0, place = std::move (place)]
        (std::unique_ptr<AudioPluginInstance> instance, const String& err) mutable
    {
        auto* self = weakThis.get();
        if (self == nullptr || gen != self->generation)
            return;   // engine gone, or another preset was loaded meanwhile

        --self->pendingLoads;
        std::unique_ptr<SlotProcessor> proc;

        if (instance != nullptr)
        {
            // remember what a fresh instance looks like: reused instances start from it for new blocks
            if (self->defaultStates.find (pluginKey (item.spec)) == self->defaultStates.end())
            {
                MemoryBlock fresh;
                instance->getStateInformation (fresh);
                self->defaultStates[pluginKey (item.spec)] = fresh;
            }

            const bool restoring = item.state.getSize() > 0;
            if (restoring)
                instance->setStateInformation (item.state.getData(), (int) item.state.getSize());

            if (CrashHandler::reassert())
                Logger::writeToLog (item.spec.plugin.name + " replaced the crash filter while loading - restored ours");

            proc = std::make_unique<SlotProcessor> (item.spec, std::move (instance), String(), MemoryBlock());

            if (proc->getModel() == nullptr)
                self->notify (item.spec.plugin.name + " uses a state format NeuralChain cannot split - the whole plugin runs in this block");
            else if (item.preset.isValid())
                proc->applyPreset (item.preset, item.presetOn);
            else
                proc->isolateModule (restoring ? proc->isModuleOn() : true);

            Logger::writeToLog ("Loaded module: " + item.spec.title() + " from " + item.spec.plugin.name + " in "
                                + String (roundToInt (Time::getMillisecondCounterHiRes() - t0)) + " ms");
        }
        else
        {
            auto text = err.isNotEmpty() ? err : String ("Plugin could not be loaded");
            if (text.containsIgnoreCase ("licen") || text.containsIgnoreCase ("authori") || text.containsIgnoreCase ("activat"))
                text = "License / authorization problem: " + text;

            self->notify (item.spec.plugin.name + ": " + text);
            proc = std::make_unique<SlotProcessor> (item.spec, nullptr, text, item.state);
        }

        place (adopt (std::move (proc)));
    });
}

void ChainEngine::parkSpare (Block b)
{
    if (b.proc == nullptr)
        return;

    if (b.proc->isPlaceholder() || (int) spares.size() >= maxSpares)
    {
        destroyBlock (b);
        return;
    }

    b.proc->setBypassed (true);    // stays in the graph, unconnected and asleep: no CPU, only memory
    b.id = 0;
    spares.push_back (b);
}

void ChainEngine::setMaxSpareInstances (int n)
{
    maxSpares = jlimit (0, 12, n);
    while ((int) spares.size() > maxSpares)
    {
        destroyBlock (spares.front());
        spares.erase (spares.begin());
    }
}

void ChainEngine::placeBlock (Block b)
{
    // whatever sits in the cell goes
    for (auto it = blocks.begin(); it != blocks.end(); ++it)
        if (it->pos == b.pos)
        {
            forgetBlock (it->id);
            destroyBlock (*it);
            blocks.erase (it);
            break;
        }

    blocks.push_back (b);
    lastAdded = b.proc;
    structureChanged();
}

void ChainEngine::placeModule (const ModuleSpec& spec, CellPos pos, std::function<void (SlotProcessor*)> then)
{
    const auto error = canPlace (spec, pos);
    if (error.isNotEmpty())
    {
        notify (error);
        return;
    }

    // "one of each": the block this one replaces hands over its stomp switch
    int inheritStomp = -1;
    if (auto* old = getAt (pos))
        inheritStomp = stompIndexOf (old);

    if (auto* other = wouldReplace (spec, pos))
    {
        if (inheritStomp < 0)
            inheritStomp = stompIndexOf (other);
        removeModule (other);
    }

    LoadItem item;
    item.spec = spec;
    item.pos = pos;
    item.id = nextId++;

    const int gen = generation;
    createModule (item, [this, gen, inheritStomp, then] (Block b)
    {
        if (gen != generation)
            return;

        const bool isPedal = ModuleTypes::isPedal (b.proc->getSpec().role);
        placeBlock (b);

        int sw = inheritStomp;
        if (sw < 0 && isPedal)
            for (int i = 0; i < numStomps; ++i)
                if (getStomp (i) == nullptr) { sw = i; break; }

        if (sw >= 0)
            stomps[(size_t) sw] = b.id;

        rememberEngagedStates();
        if (b.proc->getSpec().role == ModuleRole::amp)
            syncLinked (b.proc);
        else if (auto* amp = linkedAmpOf (b.proc))
            syncLinked (amp);
        markDirty();
        sendChangeMessage();

        if (then)
            then (b.proc);
    });
}

void ChainEngine::placeRig (const ModuleSpec& amp, const std::optional<ModuleSpec>& cab, const std::optional<ModuleSpec>& eq, CellPos pos)
{
    // cab and EQ go right of the amp: into the row's existing cab / EQ cell (replacing it) or the next free cell
    auto placeAfter = [this] (const ModuleSpec& spec, CellPos after, std::function<void (SlotProcessor*)> then)
    {
        int col = -1;
        for (auto& b : blocks)
            if (b.pos.path == after.path && b.pos.row == after.row && b.pos.col > after.col && b.proc->getSpec().role == spec.role)
                col = b.pos.col;

        for (int c = after.col + 1; c < numCols && col < 0; ++c)
            if (getAt ({ after.path, after.row, c }) == nullptr && canPlace (spec, { after.path, after.row, c }).isEmpty())
                col = c;

        if (col < 0 || canPlace (spec, { after.path, after.row, col }).isNotEmpty())
        {
            notify ("No room for the " + spec.title().toLowerCase() + " after the amp in this row");
            if (then) then (nullptr);
            return;
        }

        placeModule (spec, { after.path, after.row, col }, then);
    };

    WeakReference<ChainEngine> weak (this);
    placeModule (amp, pos, [weak, cab, eq, placeAfter] (SlotProcessor* a)
    {
        auto* self = weak.get();
        if (self == nullptr || a == nullptr)
            return;

        const auto ampPos = self->positionOf (a);
        if (! ampPos)
            return;

        auto afterCab = [weak, eq, placeAfter, ampPos] (SlotProcessor* c)
        {
            auto* self2 = weak.get();
            if (self2 == nullptr || ! eq)
                return;
            auto from = c != nullptr ? self2->positionOf (c) : std::nullopt;
            placeAfter (*eq, from ? *from : *ampPos, {});
        };

        if (cab)
            placeAfter (*cab, *ampPos, afterCab);
        else
        {
            afterCab (a);
        }
    });
}

void ChainEngine::forgetBlock (int id)
{
    for (auto& s : scenes)
    {
        s.engaged.erase (id);
        for (auto it = s.values.begin(); it != s.values.end();)
            it = it->first.first == id ? s.values.erase (it) : std::next (it);
    }

    for (auto it = baseValues.begin(); it != baseValues.end();)
        it = it->first.first == id ? baseValues.erase (it) : std::next (it);

    for (auto& s : stomps)
        if (s == id)
            s = 0;

    exprMaps.erase (std::remove_if (exprMaps.begin(), exprMaps.end(), [id] (auto& m) { return m.blockId == id; }), exprMaps.end());
}

void ChainEngine::removeModule (SlotProcessor* p)
{
    for (auto it = blocks.begin(); it != blocks.end(); ++it)
        if (it->proc == p)
        {
            forgetBlock (it->id);
            destroyBlock (*it);
            blocks.erase (it);
            markDirty();
            structureChanged();
            return;
        }
}

String ChainEngine::moveModule (SlotProcessor* p, CellPos to)
{
    auto* moving = find (p);
    if (moving == nullptr || moving->pos == to || ! isPathEnabled (to.path))
        return {};

    const CellPos from = moving->pos;
    auto* other = const_cast<Block*> (blockAt (to));

    // check every affected row in the layout after the move / swap
    auto rowAfter = [&] (int path, int row)
    {
        std::vector<std::pair<const ModuleSpec*, int>> r;
        for (auto& b : blocks)
        {
            CellPos pos = b.pos;
            if (&b == moving)                     pos = to;
            else if (other != nullptr && &b == other) pos = from;

            if (pos.path == path && pos.row == row)
                r.push_back ({ &b.proc->getSpec(), pos.col });
        }
        return validateRow (r);
    };

    auto error = rowAfter (to.path, to.row);
    if (error.isEmpty() && (from.path != to.path || from.row != to.row))
        error = rowAfter (from.path, from.row);

    if (error.isNotEmpty())
        return error;

    moving->pos = to;
    if (other != nullptr)
        other->pos = from;

    markDirty();
    structureChanged();
    return {};
}

void ChainEngine::clearChain()
{
    ++generation;
    pendingLoads = 0;
    reclaimPending();
    loadingPreset = false;

    for (auto& b : blocks)
    {
        if (onSlotAboutToBeRemoved)
            onSlotAboutToBeRemoved (b.proc);
        parkSpare (b);
    }
    blocks.clear();

    for (auto& b : reusePool)
        parkSpare (b);
    reusePool.clear();

    path2Enabled = false;
    resetScenes();
    dirty = false;
    structureChanged();
}

//==============================================================================
// Scenes

void ChainEngine::resetScenes()
{
    for (int i = 0; i < numScenes; ++i)
    {
        scenes[(size_t) i] = {};
        scenes[(size_t) i].name = "SCENE " + String::charToString ((juce_wchar) ('A' + i));
    }

    baseValues.clear();
    currentScene = 0;
    stomps.fill (0);
    exprMaps.clear();
    learn = {};
}

float ChainEngine::currentValueOf (SlotProcessor* p, const String& key) const
{
    if (key == "@variant") return (float) p->getSelectedVariant();
    if (key == "@cab")     return (float) p->getSelectedCab();

    if (auto c = p->findControl (key))
        return p->getControlValue (*c).normalised;
    return 0.0f;
}

void ChainEngine::storeValue (int blockId, const String& key, float v, float previous)
{
    const auto k = std::make_pair (blockId, key);

    if (editScope == EditScope::thisScene)
    {
        if (baseValues.find (k) == baseValues.end())
            baseValues[k] = previous;
        scenes[(size_t) currentScene].values[k] = v;
    }
    else
    {
        // the same value everywhere: stop tracking it per scene
        baseValues.erase (k);
        for (auto& s : scenes)
            s.values.erase (k);
    }

    markDirty();
}

void ChainEngine::setControl (SlotProcessor* p, const ModuleControls::Control& c, float v, bool isFinal)
{
    const int id = idOf (p);
    if (id < 0)
        return;

    static std::map<std::pair<int, String>, float> gestureStart;
    const auto k = std::make_pair (id, SlotProcessor::keyOf (c));

    if (gestureStart.find (k) == gestureStart.end())
        gestureStart[k] = p->getControlValue (c).normalised;

    p->setControlValue (c, v, isFinal);

    if (isFinal)
    {
        storeValue (id, k.second, v, gestureStart[k]);
        gestureStart.erase (k);
    }
}

void ChainEngine::selectVariant (SlotProcessor* p, int index)
{
    const int id = idOf (p);
    if (id < 0 || ! isPositiveAndBelow (index, p->getVariants().size()) || index == p->getSelectedVariant())
        return;

    const float prev = (float) p->getSelectedVariant();
    p->selectVariant (index);
    storeValue (id, "@variant", (float) index, prev);

    if (p->getSpec().role == ModuleRole::amp)
        syncLinked (p);

    sendChangeMessage();
}

//==============================================================================
// Amp / cab / EQ link

SlotProcessor* ChainEngine::linkedAmpOf (const SlotProcessor* p) const
{
    auto* b = find (p);
    if (! rigLinked || b == nullptr || ! (p->getSpec().role == ModuleRole::cab || p->getSpec().role == ModuleRole::eq))
        return nullptr;

    for (auto& o : blocks)
        if (o.pos.path == b->pos.path && o.pos.row == b->pos.row && o.proc->getSpec().role == ModuleRole::amp
            && o.proc->getSpec().plugin.fileOrIdentifier == p->getSpec().plugin.fileOrIdentifier)
            return o.proc;

    return nullptr;
}

void ChainEngine::syncLinked (SlotProcessor* amp)
{
    // Inside a Neural DSP plugin one "selectedAmp" drives the amp, the EQ curve and (on some plugins) the cab
    // voicing. Split into blocks, each instance has its own copy - the link keeps them on the same channel.
    if (! rigLinked || amp == nullptr || amp->isPlaceholder())
        return;

    const int channel = amp->getSelectedVariant();
    for (auto& b : blocks)
        if (b.proc != amp && linkedAmpOf (b.proc) == amp && b.proc->getSelectedVariant() != channel && ! b.proc->isPlaceholder())
            b.proc->selectVariant (channel);
}

void ChainEngine::syncAllLinked()
{
    for (auto& b : blocks)
        if (b.proc->getSpec().role == ModuleRole::amp)
            syncLinked (b.proc);
}

void ChainEngine::setRigLinked (bool on)
{
    rigLinked = on;
    if (on)
        syncAllLinked();
    markDirty();
    sendChangeMessage();
}

void ChainEngine::selectCab (SlotProcessor* p, int index)
{
    const int id = idOf (p);
    if (id < 0 || ! isPositiveAndBelow (index, p->getCabCount()) || index == p->getSelectedCab())
        return;

    const float prev = (float) p->getSelectedCab();
    p->selectCab (index);
    storeValue (id, "@cab", (float) index, prev);
    sendChangeMessage();
}

void ChainEngine::setEngaged (SlotProcessor* p, bool on)
{
    const int id = idOf (p);
    if (id < 0)
        return;

    p->setEngaged (on);

    if (editScope == EditScope::thisScene)
        scenes[(size_t) currentScene].engaged[id] = on;
    else
        for (auto& s : scenes)
            s.engaged[id] = on;

    markDirty();
    sendChangeMessage();
}

int ChainEngine::countSceneValues (const SlotProcessor* p) const
{
    const int id = idOf (p);
    int n = 0;
    for (auto& [k, v] : baseValues)
        if (k.first == id)
            ++n;
    return n;
}

void ChainEngine::applyScene (int index)
{
    auto& scene = scenes[(size_t) index];

    for (auto& b : blocks)
    {
        auto it = scene.engaged.find (b.id);
        if (it != scene.engaged.end() && it->second != b.proc->isEngaged())
            b.proc->setEngaged (it->second);
    }

    // per block: channel / cab first (they decide which knobs exist), then all values in one go
    std::map<int, std::vector<std::pair<String, float>>> perBlock;
    for (auto& [k, base] : baseValues)
    {
        auto it = scene.values.find (k);
        perBlock[k.first].push_back ({ k.second, it != scene.values.end() ? it->second : base });
    }

    for (auto& [id, values] : perBlock)
    {
        auto* p = byId (id);
        if (p == nullptr)
            continue;

        std::vector<std::pair<ModuleControls::Control, float>> batch;

        for (auto& [key, v] : values)
        {
            if (key == "@variant" && isPositiveAndBelow (roundToInt (v), p->getVariants().size()))
                p->selectVariant (roundToInt (v));
            else if (key == "@cab" && isPositiveAndBelow (roundToInt (v), p->getCabCount()))
                p->selectCab (roundToInt (v));
        }

        for (auto& [key, v] : values)
            if (! key.startsWith ("@"))
                if (auto c = p->findControl (key))
                    batch.push_back ({ *c, v });

        p->setControlValues (batch);
    }

    syncAllLinked();
}

void ChainEngine::selectScene (int index)
{
    index = jlimit (0, numScenes - 1, index);
    currentScene = index;
    applyScene (index);
    sendChangeMessage();
}

void ChainEngine::copyScene (int from, int to)
{
    if (from == to)
        return;

    const auto name = scenes[(size_t) to].name;
    scenes[(size_t) to] = scenes[(size_t) from];
    scenes[(size_t) to].name = name;

    if (to == currentScene)
        applyScene (to);

    markDirty();
    sendChangeMessage();
}

//==============================================================================
// Stomps / expression

void ChainEngine::setStomp (int sw, SlotProcessor* p)
{
    if (! isPositiveAndBelow (sw, numStomps))
        return;

    const int id = idOf (p);
    for (auto& s : stomps)
        if (s == id)
            s = 0;

    stomps[(size_t) sw] = jmax (0, id);
    markDirty();
    sendChangeMessage();
}

int ChainEngine::stompIndexOf (const SlotProcessor* p) const
{
    const int id = idOf (p);
    for (int i = 0; i < numStomps; ++i)
        if (id > 0 && stomps[(size_t) i] == id)
            return i;
    return -1;
}

void ChainEngine::startMidiLearn (SlotProcessor* p, const String& key)
{
    learn = {};
    learn.blockId = idOf (p);
    learn.key = key;
    sendChangeMessage();
}

void ChainEngine::removeExpressionMap (int index)
{
    if (isPositiveAndBelow (index, (int) exprMaps.size()))
    {
        exprMaps.erase (exprMaps.begin() + index);
        markDirty();
        sendChangeMessage();
    }
}

bool ChainEngine::handleExpressionCC (int cc, int value)
{
    if (learn.blockId >= 0)
    {
        exprMaps.erase (std::remove_if (exprMaps.begin(), exprMaps.end(), [cc] (auto& m) { return m.cc == cc; }), exprMaps.end());
        learn.cc = cc;
        exprMaps.push_back (learn);

        String what = "a knob";
        if (auto* p = byId (learn.blockId))
            if (auto c = p->findControl (learn.key))
                what = p->getSpec().title() + " " + c->label;

        notify ("CC " + String (cc) + " now controls " + what);
        learn = {};
        markDirty();
        sendChangeMessage();
        return true;
    }

    bool used = false;
    static std::map<int, uint32> lastStateEdit;

    for (auto& m : exprMaps)
    {
        if (m.cc != cc)
            continue;

        auto* p = byId (m.blockId);
        auto c = p != nullptr ? p->findControl (m.key) : std::nullopt;
        if (! c)
            continue;

        const float v = m.lo + (m.hi - m.lo) * (float) value / 127.0f;
        const auto now = Time::getMillisecondCounter();
        const bool final = value == 0 || value == 127 || now - lastStateEdit[m.blockId] > 120;   // state edits are slow
        if (final)
            lastStateEdit[m.blockId] = now;

        p->setControlValue (*c, v, final);
        used = true;
    }

    return used;
}

//==============================================================================
// Files

std::unique_ptr<XmlElement> ChainEngine::createXml() const
{
    auto xml = std::make_unique<XmlElement> ("NeuralChain");
    xml->setAttribute ("version", 3);
    xml->setAttribute ("inputGainDb", (double) inputs[0]->getGainDb());
    xml->setAttribute ("inputMode", inputs[0]->getInputMode());
    xml->setAttribute ("input2GainDb", (double) inputs[1]->getGainDb());
    xml->setAttribute ("masterGainDb", (double) masterProc->getGainDb());
    xml->setAttribute ("gateOn", inputs[0]->isGateEnabled());
    xml->setAttribute ("gateThresholdDb", (double) inputs[0]->getGateThresholdDb());
    xml->setAttribute ("transpose", transpose);
    xml->setAttribute ("bpm", Tempo::get().getBpm());
    xml->setAttribute ("path2", path2Enabled);
    xml->setAttribute ("scene", currentScene);
    xml->setAttribute ("editScope", editScope == EditScope::thisScene ? "scene" : "all");
    xml->setAttribute ("rigLinked", rigLinked);

    for (int p = 0; p < numPaths; ++p)
    {
        auto* e = xml->createNewChildElement ("Path");
        e->setAttribute ("index", p);
        e->setAttribute ("gainDb", (double) pathOut[(size_t) p]->getGainDb());
        e->setAttribute ("laneA", (double) laneGain[(size_t) p][0]->getGainDb());
        e->setAttribute ("laneB", (double) laneGain[(size_t) p][1]->getGainDb());
        e->setAttribute ("pan", (double) pathOut[(size_t) p]->getPan());
    }

    for (auto& b : blocks)
    {
        auto e = b.proc->createXml();
        e->setAttribute ("id", b.id);
        e->setAttribute ("path", b.pos.path);
        e->setAttribute ("row", b.pos.row);
        e->setAttribute ("col", b.pos.col);
        xml->addChildElement (e.release());
    }

    for (int i = 0; i < numScenes; ++i)
    {
        auto& s = scenes[(size_t) i];
        auto* e = xml->createNewChildElement ("Scene");
        e->setAttribute ("index", i);
        e->setAttribute ("name", s.name);

        for (auto& [id, on] : s.engaged)
        {
            auto* en = e->createNewChildElement ("Engaged");
            en->setAttribute ("block", id);
            en->setAttribute ("on", on);
        }

        for (auto& [k, v] : s.values)
        {
            auto* val = e->createNewChildElement ("Value");
            val->setAttribute ("block", k.first);
            val->setAttribute ("key", k.second);
            val->setAttribute ("v", (double) v);
        }
    }

    for (auto& [k, v] : baseValues)
    {
        auto* e = xml->createNewChildElement ("Base");
        e->setAttribute ("block", k.first);
        e->setAttribute ("key", k.second);
        e->setAttribute ("v", (double) v);
    }

    for (int i = 0; i < numStomps; ++i)
        if (stomps[(size_t) i] > 0)
        {
            auto* e = xml->createNewChildElement ("Stomp");
            e->setAttribute ("switch", i);
            e->setAttribute ("block", stomps[(size_t) i]);
        }

    for (auto& m : exprMaps)
    {
        auto* e = xml->createNewChildElement ("Expression");
        e->setAttribute ("cc", m.cc);
        e->setAttribute ("block", m.blockId);
        e->setAttribute ("key", m.key);
        e->setAttribute ("lo", (double) m.lo);
        e->setAttribute ("hi", (double) m.hi);
    }

    return xml;
}

String ChainEngine::loadFromXml (const XmlElement& xml)
{
    const int version = xml.getIntAttribute ("version", 1);
    if (version < 2)
        return "This chain was saved by NeuralChain 0.1 (whole-plugin slots) and cannot be opened.";

    beginLoad();

    inputs[0]->setGainDb ((float) xml.getDoubleAttribute ("inputGainDb", 0.0));
    inputs[0]->setInputMode (xml.getIntAttribute ("inputMode", StageProcessor::stereo));
    inputs[1]->setGainDb ((float) xml.getDoubleAttribute ("input2GainDb", 0.0));
    inputs[0]->setGateEnabled (xml.getBoolAttribute ("gateOn", true));
    inputs[0]->setGateThresholdDb ((float) xml.getDoubleAttribute ("gateThresholdDb", -60.0));
    masterProc->setGainDb ((float) xml.getDoubleAttribute ("masterGainDb", 0.0));
    transpose = xml.getIntAttribute ("transpose", 0);
    path2Enabled = xml.getBoolAttribute ("path2", false);
    editScope = xml.getStringAttribute ("editScope", "scene") == "all" ? EditScope::allScenes : EditScope::thisScene;
    rigLinked = xml.getBoolAttribute ("rigLinked", true);
    if (xml.hasAttribute ("bpm") && ! Tempo::get().isFromMidiClock())
        Tempo::get().setBpm (xml.getDoubleAttribute ("bpm", 120.0));

    for (auto* e : xml.getChildWithTagNameIterator ("Path"))
    {
        const int p = e->getIntAttribute ("index");
        if (isPositiveAndBelow (p, numPaths))
        {
            pathOut[(size_t) p]->setGainDb ((float) e->getDoubleAttribute ("gainDb", 0.0));
            laneGain[(size_t) p][0]->setGainDb ((float) e->getDoubleAttribute ("laneA", -3.0));
            laneGain[(size_t) p][1]->setGainDb ((float) e->getDoubleAttribute ("laneB", -3.0));
            pathOut[(size_t) p]->setPan ((float) e->getDoubleAttribute ("pan", 0.0));
        }
    }

    auto items = std::make_shared<std::vector<LoadItem>>();
    int col = 0;
    nextId = 1;

    for (auto* e : xml.getChildWithTagNameIterator ("Module"))
    {
        auto spec = ModuleSpec::fromXml (*e);
        if (! spec)
            continue;

        LoadItem item;
        item.spec = *spec;
        item.state.fromBase64Encoding (e->getStringAttribute ("state"));
        item.inDb = (float) e->getDoubleAttribute ("inGainDb", 0.0);
        item.outDb = (float) e->getDoubleAttribute ("outGainDb", 0.0);

        if (version >= 3)
        {
            item.id = e->getIntAttribute ("id", nextId);
            item.pos = { jlimit (0, numPaths - 1, e->getIntAttribute ("path")), jlimit (0, numRows - 1, e->getIntAttribute ("row")),
                         jlimit (0, numCols - 1, e->getIntAttribute ("col")) };
        }
        else
        {
            // 0.3 chains: one row in chain order
            if (col >= numCols)
            {
                notify ("This chain has more than " + String (numCols) + " modules - the last ones were left out");
                break;
            }
            item.id = nextId;
            item.pos = { 0, 0, col++ };
        }

        nextId = jmax (nextId, item.id + 1);
        items->push_back (std::move (item));
    }

    for (auto* e : xml.getChildWithTagNameIterator ("Scene"))
    {
        const int i = e->getIntAttribute ("index", -1);
        if (! isPositiveAndBelow (i, numScenes))
            continue;

        auto& s = scenes[(size_t) i];
        s.name = e->getStringAttribute ("name", s.name);
        for (auto* en : e->getChildWithTagNameIterator ("Engaged"))
            s.engaged[en->getIntAttribute ("block")] = en->getBoolAttribute ("on", true);
        for (auto* v : e->getChildWithTagNameIterator ("Value"))
            s.values[{ v->getIntAttribute ("block"), v->getStringAttribute ("key") }] = (float) v->getDoubleAttribute ("v");
    }

    for (auto* e : xml.getChildWithTagNameIterator ("Base"))
        baseValues[{ e->getIntAttribute ("block"), e->getStringAttribute ("key") }] = (float) e->getDoubleAttribute ("v");

    for (auto* e : xml.getChildWithTagNameIterator ("Stomp"))
        if (isPositiveAndBelow (e->getIntAttribute ("switch", -1), numStomps))
            stomps[(size_t) e->getIntAttribute ("switch")] = e->getIntAttribute ("block");

    for (auto* e : xml.getChildWithTagNameIterator ("Expression"))
        exprMaps.push_back ({ e->getIntAttribute ("cc"), e->getIntAttribute ("block"), e->getStringAttribute ("key"),
                              (float) e->getDoubleAttribute ("lo", 0.0), (float) e->getDoubleAttribute ("hi", 1.0) });

    currentScene = jlimit (0, numScenes - 1, xml.getIntAttribute ("scene", 0));

    // 0.3 chains: pedals go on the stomp switches in chain order
    if (version < 3)
    {
        int sw = 0;
        for (auto& item : *items)
            if (ModuleTypes::isPedal (item.spec.role) && sw < numStomps)
                stomps[(size_t) sw++] = item.id;
    }

    startLoad (items);
    return {};
}

String ChainEngine::importPluginPreset (const File& file, const std::vector<ModuleSpec>& modules)
{
    auto preset = NdspModel::readPresetFile (file);
    if (! preset)
        return "Could not read the preset " + file.getFileName();

    const auto& app = preset->appModel;
    std::vector<ModuleSpec> pre, core, post;

    for (auto& m : modules)
    {
        if (! NdspModel::isActiveInPreset (app, m.sectionTag, ModuleTypes::isPedal (m.role) ? m.effectTag : String()))
            continue;

        if (m.role == ModuleRole::pre)       pre.push_back (m);
        else if (m.role == ModuleRole::post) post.push_back (m);
        else                                 core.push_back (m);
    }

    if (pre.empty() && core.empty() && post.empty())
        return "The preset " + preset->name + " has nothing switched on that NeuralChain can split into blocks";

    auto byPedalOrder = [] (const ModuleSpec& a, const ModuleSpec& b) { return pedalOrder (a) < pedalOrder (b); };
    std::stable_sort (pre.begin(), pre.end(), byPedalOrder);
    std::stable_sort (post.begin(), post.end(), byPedalOrder);
    std::stable_sort (core.begin(), core.end(), [] (const ModuleSpec& a, const ModuleSpec& b) { return (int) a.role < (int) b.role; });

    std::vector<ModuleSpec> row;
    for (auto* list : { &pre, &core, &post })
        row.insert (row.end(), list->begin(), list->end());

    StringArray left;
    while ((int) row.size() > numCols)
    {
        // drop pre pedals from the front first, then post pedals from the end (the amp, cab and EQ stay)
        auto it = std::find_if (row.begin(), row.end(), [] (auto& m) { return m.role == ModuleRole::pre; });
        if (it == row.end())
            it = std::prev (row.end());
        left.add (it->title());
        row.erase (it);
    }

    beginLoad();
    path2Enabled = false;

    // globals of the preset: gate, transpose (the doubler stays on the amp block)
    inputs[0]->setGateEnabled ((bool) NdspModel::presetGlobal (app, "gateActive", true));
    inputs[0]->setGateThresholdDb ((float) (double) NdspModel::presetGlobal (app, "gateThreshold", -60.0));
    transpose = jlimit (-24, 24, (int) NdspModel::presetGlobal (app, "transpose", 0));

    auto items = std::make_shared<std::vector<LoadItem>>();
    nextId = 1;
    for (size_t i = 0; i < row.size(); ++i)
    {
        LoadItem item;
        item.spec = row[i];
        item.id = nextId++;
        item.pos = { 0, 0, (int) i };
        item.preset = app;
        item.presetOn = true;
        items->push_back (std::move (item));
    }

    items->front().inDb = (float) (double) NdspModel::presetGlobal (app, "inputGain", 0.0);
    items->back().outDb = (float) (double) NdspModel::presetGlobal (app, "outputGain", 0.0);

    int sw = 0;
    for (auto& item : *items)
        if (ModuleTypes::isPedal (item.spec.role) && sw < numStomps)
            stomps[(size_t) sw++] = item.id;

    if (! left.isEmpty())
        notify ("Only " + String (numCols) + " blocks fit in a row - left out: " + left.joinIntoString (", "));

    dirtyAfterLoad = true;   // an imported preset is not saved yet
    startLoad (items);
    return {};
}

void ChainEngine::beginLoad()
{
    // keep the current instances for reuse instead of destroying them
    ++generation;
    pendingLoads = 0;
    reclaimPending();

    for (auto& b : blocks)
    {
        if (onSlotAboutToBeRemoved)
            onSlotAboutToBeRemoved (b.proc);
        reusePool.push_back (b);
    }
    blocks.clear();
    lastAdded = nullptr;
    resetScenes();

    loadingPreset = true;
    loadStartMs = Time::getMillisecondCounterHiRes();
    loadNew = loadReused = loadDone = loadTotal = 0;
}

void ChainEngine::assignReuse (std::vector<LoadItem>& items)
{
    // pass 1: the same module of the same plugin (only its state changes)
    for (auto& item : items)
        for (auto it = reusePool.begin(); it != reusePool.end(); ++it)
            if (! it->proc->isPlaceholder() && reuseKey (it->proc->getSpec()) == reuseKey (item.spec))
            {
                item.reuse = *it;
                reusePool.erase (it);
                break;
            }

    // pass 2: any instance of the same plugin, then spares of the same plugin
    for (auto* pool : { &reusePool, &spares })
        for (auto& item : items)
        {
            if (item.reuse)
                continue;

            for (auto it = pool->begin(); it != pool->end(); ++it)
                if (! it->proc->isPlaceholder() && pluginKey (it->proc->getSpec()) == pluginKey (item.spec))
                {
                    item.reuse = *it;
                    pool->erase (it);
                    break;
                }
        }
}

void ChainEngine::reclaimPending()
{
    if (pendingItems == nullptr)
        return;

    for (auto& item : *pendingItems)
        if (item.reuse && item.reuse->proc != nullptr)
            reusePool.push_back (*item.reuse);

    pendingItems.reset();
}

void ChainEngine::startLoad (std::shared_ptr<std::vector<LoadItem>> items)
{
    assignReuse (*items);
    pendingItems = items;
    loadTotal = (int) items->size();
    sendChangeMessage();

    // One after another: VST3 plugins must be created on the message thread, so creating them "in parallel" would
    // not be faster. What makes a preset change fast is reuse - see assignReuse.
    loadNext (items, 0, generation);
}

void ChainEngine::finishLoad()
{
    pendingItems.reset();

    for (auto& b : reusePool)
        parkSpare (b);
    reusePool.clear();

    rememberEngagedStates();
    applyScene (currentScene);
    lastAdded = nullptr;
    structureChanged();
    dirty = dirtyAfterLoad;
    dirtyAfterLoad = false;
    loadingPreset = false;

    const double secs = (Time::getMillisecondCounterHiRes() - loadStartMs) / 1000.0;
    lastLoadReport = String (secs, 2) + " s - " + String (loadReused) + " reused, " + String (loadNew) + " new"
                   + (spares.empty() ? String() : ", " + String ((int) spares.size()) + " spare");
    Logger::writeToLog ("Preset loaded in " + lastLoadReport);
    sendChangeMessage();
}

void ChainEngine::loadNext (std::shared_ptr<std::vector<LoadItem>> items, size_t index, int gen)
{
    if (gen != generation)
        return;

    if (index >= items->size())
    {
        finishLoad();
        return;
    }

    auto item = (*items)[index];
    (*items)[index].reuse.reset();   // handed over (an interrupted load must not reclaim it twice)

    createModule (item, [this, items, index, gen] (Block b)
    {
        if (gen != generation)
        {
            parkSpare (b);
            return;
        }

        blocks.push_back (b);
        ++loadDone;
        structureChanged();

        WeakReference<ChainEngine> weak (this);
        MessageManager::callAsync ([weak, items, index, gen]
        {
            if (auto* self = weak.get())
                self->loadNext (items, index + 1, gen);
        });
    });
}

void ChainEngine::rememberEngagedStates()
{
    for (auto& b : blocks)
        for (auto& s : scenes)
            if (s.engaged.find (b.id) == s.engaged.end())
                s.engaged[b.id] = b.proc->isEngaged();
}
