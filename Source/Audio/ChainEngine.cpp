#include "Audio/ChainEngine.h"
#include "Audio/ClickProcessor.h"
#include "Audio/Tempo.h"
#include "Settings/AppSettings.h"
#include "Settings/CrashHandler.h"
#include "Modules/NdspModel.h"
#include "Native/NativeBlocks.h"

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

    /** The plugin's file is not on this computer. A path from another system counts too: "C:\Program Files\..." is not
        even an absolute path on Linux (a session from Windows on the Steam Deck). Built-in blocks have no file. */
    bool pluginFileMissing (const PluginDescription& d)
    {
        const auto& id = d.fileOrIdentifier;
        const bool windowsPath = id.length() > 2 && CharacterFunctions::isLetter (id[0]) && id[1] == ':' && (id[2] == '\\' || id[2] == '/');
        const bool path = windowsPath || id.startsWithChar ('/') || id.startsWithChar ('\\');
        if (! path)
            return false;
        return ! File::isAbsolutePath (id) || ! File (id).exists();
    }

    /** Signal order of pedals inside a Neural DSP plugin (for presets imported from the plugin). */
    int pedalOrder (const ModuleSpec& s)
    {
        static const StringArray pre  { "compressor", "wah", "pitch", "octaver", "boost", "drive", "distortion", "fuzz",
                                        "chorus", "flanger", "phaser", "tremolo", "delay", "reverb" };
        static const StringArray post { "volume", "eq", "compressor", "chorus", "flanger", "phaser", "tremolo", "pitch", "octaver",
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

        // the volume pedal: after the EQ (or the cab / amp if the row has no EQ), before the other post-FX pedals
        int volumeCol = -1;
        for (auto& [spec, col] : row)
            if (ModuleTypes::isPedal (spec->role) && spec->effectType == "volume")
                volumeCol = col;

        if (volumeCol >= 0)
        {
            if (eqCol >= 0 && volumeCol < eqCol)                      return "The volume pedal goes after the EQ";
            if (eqCol < 0 && cabCol >= 0 && volumeCol < cabCol)       return "The volume pedal goes after the cab";
            if (eqCol < 0 && cabCol < 0 && ampCol >= 0 && volumeCol < ampCol) return "The volume pedal goes after the amp";

            for (auto& [spec, col] : row)
                if (spec->role == ModuleRole::post && spec->effectType != "volume" && spec->effectType != "eq" && col < volumeCol)
                    return "The volume pedal goes before the post-FX pedals";
        }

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

        for (size_t side = 0; side < (size_t) numSides; ++side)
        {
            for (size_t b = 0; b < 2; ++b)
            {
                laneGainNodes[side][(size_t) p][b] = addStage (StageProcessor::Kind::gain, laneGainSides[side][(size_t) p][b]);
                laneGainSides[side][(size_t) p][b]->setGainDb (-3.0f);
            }

            // crossfade stage of each side: the live preset's is open, the other one is shut
            fadeNodes[side][(size_t) p] = addStage (StageProcessor::Kind::gain, fades[side][(size_t) p]);
            fades[side][(size_t) p]->setRampSeconds (0.030f);
            fades[side][(size_t) p]->setMuted (side != 0);

            // the guitar into each side (spillover shuts it for the old preset and lets its tails ring out)
            feedNodes[side][(size_t) p] = addStage (StageProcessor::Kind::gain, feeds[side][(size_t) p]);
            feeds[side][(size_t) p]->setRampSeconds (0.030f);
        }
    }

    masterNode = addStage (StageProcessor::Kind::master, masterProc);
    clickNode = graph.addNode (std::make_unique<ClickProcessor>());

    inputs[0]->setFeedsTuner (true);
    inputs[1]->setInputMode (StageProcessor::right);   // INPUT 2 = second input of the interface
    inputs[1]->setGateEnabled (false);                 // the one gate belongs to the guitar on INPUT 1

    // gate / transpose that are the same in every preset (menu: Gate & transpose)
    auto& settings = AppSettings::get();
    gateGlobal = (bool) settings.getValue ("gateGlobal", false);
    transposeGlobal = (bool) settings.getValue ("transposeGlobal", false);
    if (gateGlobal)
    {
        inputs[0]->setGateEnabled ((bool) settings.getValue ("globalGateOn", true));
        inputs[0]->setGateThresholdDb ((float) (double) settings.getValue ("globalGateDb", -60.0));
    }
    if (transposeGlobal)
        transpose = jlimit (-24, 24, (int) settings.getValue ("globalTranspose", 0));

    resetScenes();
    rebuildConnections();

    player.setProcessor (&graph);
    deviceManager.addAudioCallback (&player);
    deviceManager.addChangeListener (this);
}

ChainEngine::~ChainEngine()
{
    deviceManager.removeChangeListener (this);
    ++generation;
    deviceManager.removeAudioCallback (&player);
    player.setProcessor (nullptr);
    for (auto& t : tails)
        for (auto& b : t.blocks)
            if (b.proc != nullptr)
                b.proc->dropGroup();
    for (auto* list : { &blocks, &reusePool, &spares, &outgoing })
        for (auto& b : *list)
            if (b.proc != nullptr)
                b.proc->dropGroup();
    tails.clear();

    blocks.clear();
    reusePool.clear();
    spares.clear();
    outgoing.clear();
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
    // the graph delays the shorter side wherever signals meet (the two branches of a lane, the two paths), so the
    // longer one counts; the blocks before and after a lane add to both of its branches
    int longest = 0;
    for (int path = 0; path < numPaths; ++path)
    {
        if (! isPathEnabled (path))
            continue;

        const auto lane = getLane (path);
        int common = 0, branches[2] = { 0, 0 };
        for (auto& b : blocks)
        {
            if (b.pos.path != path || b.proc == nullptr)
                continue;
            const int latency = b.proc->getLatencySamples();
            if (b.pos.row == 1)
                branches[1] += latency;
            else if (lane.active && b.pos.col >= lane.from && b.pos.col <= lane.to)
                branches[0] += latency;
            else
                common += latency;
        }
        longest = jmax (longest, common + jmax (branches[0], branches[1]));
    }
    return longest;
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

namespace
{
    template <typename BlockList>
    ChainEngine::Lane laneIn (const BlockList& set, int path)
    {
        ChainEngine::Lane lane;
        for (auto& b : set)
            if (b.pos.path == path && b.pos.row == 1)
            {
                lane.from = lane.active ? jmin (lane.from, b.pos.col) : b.pos.col;
                lane.to   = lane.active ? jmax (lane.to, b.pos.col) : b.pos.col;
                lane.active = true;
            }
        return lane;
    }

    template <typename BlockList>
    auto* blockIn (const BlockList& set, CellPos pos)
    {
        for (auto& b : set)
            if (b.pos == pos)
                return &b;
        return static_cast<decltype (&*set.begin())> (nullptr);
    }
}

void ChainEngine::connectChain (const std::vector<Block>& set, int side, bool path2)
{
    auto connect = [this] (const std::vector<Node::Ptr>& from, Node::Ptr to)
    {
        for (auto& f : from)
            for (int ch = 0; ch < 2; ++ch)
                graph.addConnection ({ { f->nodeID, ch }, { to->nodeID, ch } }, UpdateKind::async);
    };

    // a block whose plugin changes its latency while running: rebuild, so latency compensation catches up
    for (auto& b : set)
        if (b.proc != nullptr && ! b.proc->onLatencyChanged)
            b.proc->onLatencyChanged = [this] { rebuildConnections(); };

    for (int p = 0; p < numPaths; ++p)
    {
        if (p == 1 && ! path2)
            continue;

        const auto lane = laneIn (set, p);
        connect ({ inputNodes[(size_t) p] }, feedNodes[(size_t) side][(size_t) p]);
        std::vector<Node::Ptr> prev { feedNodes[(size_t) side][(size_t) p] };

        for (int col = 0; col < numCols; ++col)
        {
            if (lane.active && col == lane.from)
            {
                for (int branch = 0; branch < 2; ++branch)
                {
                    auto chain = prev;
                    for (int c = lane.from; c <= lane.to; ++c)
                        if (auto* b = blockIn (set, { p, branch, c }))
                        {
                            connect (chain, b->node);
                            chain = { b->node };
                        }
                    connect (chain, laneGainNodes[(size_t) side][(size_t) p][(size_t) branch]);
                }

                prev = { laneGainNodes[(size_t) side][(size_t) p][0], laneGainNodes[(size_t) side][(size_t) p][1] };
                col = lane.to;
                continue;
            }

            if (auto* b = blockIn (set, { p, 0, col }))
            {
                connect (prev, b->node);
                prev = { b->node };
            }
        }

        connect (prev, fadeNodes[(size_t) side][(size_t) p]);
    }
}

void ChainEngine::rebuildConnections()
{
    for (auto& c : graph.getConnections())
        graph.removeConnection (c, UpdateKind::async);

    auto connect = [this] (Node::Ptr from, Node::Ptr to)
    {
        for (int ch = 0; ch < 2; ++ch)
            graph.addConnection ({ { from->nodeID, ch }, { to->nodeID, ch } }, UpdateKind::async);
    };

    connect (ioInNode, inputNodes[0]);
    connect (ioInNode, inputNodes[1]);

    connectChain (blocks, liveSide, path2Enabled);
    if (! outgoing.empty())
        connectChain (outgoing, outSide, outgoingPath2);
    for (auto& t : tails)
        connectChain (t.blocks, t.side, t.path2);

    for (int p = 0; p < numPaths; ++p)
    {
        const bool tailOnPath2 = std::any_of (tails.begin(), tails.end(), [] (const Tail& t) { return t.path2; });
        if (! isPathEnabled (p) && ! (p == 1 && ((! outgoing.empty() && outgoingPath2) || tailOnPath2)))
            continue;

        for (size_t side = 0; side < (size_t) numSides; ++side)
            connect (fadeNodes[side][(size_t) p], pathOutNodes[(size_t) p]);

        connect (pathOutNodes[(size_t) p], masterNode);
    }

    connect (masterNode, ioOutNode);

    // metronome click on its own output pair, if the interface has it (otherwise the master mixes it in)
    connect (masterNode, clickNode);
    // (the graph sees only the enabled outputs, packed: its channel index = enabled outputs below that output)
    const int pair = Metronome::get().getOutputPair();
    bool routed = false;
    if (auto* device = deviceManager.getCurrentAudioDevice(); device != nullptr && pair > 0)
    {
        const auto active = device->getActiveOutputChannels();
        if (active[pair * 2] && active[pair * 2 + 1])
        {
            int dense = 0;
            for (int ch = 0; ch < pair * 2; ++ch)
                dense += active[ch] ? 1 : 0;

            routed = graph.addConnection ({ { clickNode->nodeID, 0 }, { ioOutNode->nodeID, dense } }, UpdateKind::async)
                  && graph.addConnection ({ { clickNode->nodeID, 1 }, { ioOutNode->nodeID, dense + 1 } }, UpdateKind::async);
        }
    }
    Metronome::get().setRoutedSeparately (routed);
}

int ChainEngine::getNumOutputChannels() const
{
    if (auto* device = deviceManager.getCurrentAudioDevice())
        return device->getOutputChannelNames().size();
    return 2;
}

void ChainEngine::setClickOutput (int pair)
{
    Metronome::get().setOutputPair (pair);
    AppSettings::get().setValue ("metOutput", Metronome::get().getOutputPair());
    pair = Metronome::get().getOutputPair();

    // switch on that pair of outputs on the interface (the main pair stays on)
    if (auto* device = deviceManager.getCurrentAudioDevice(); device != nullptr && pair > 0
        && pair * 2 + 1 < device->getOutputChannelNames().size())
    {
        auto setup = deviceManager.getAudioDeviceSetup();
        if (! setup.outputChannels[pair * 2] || ! setup.outputChannels[pair * 2 + 1])
        {
            setup.useDefaultOutputChannels = false;
            setup.outputChannels.setBit (pair * 2);
            setup.outputChannels.setBit (pair * 2 + 1);
            const auto error = deviceManager.setAudioDeviceSetup (setup, true);
            if (error.isNotEmpty() && onMessage)
                onMessage ("Could not enable the click outputs: " + error);
        }
    }

    rebuildConnections();
}

void ChainEngine::changeListenerCallback (ChangeBroadcaster* source)
{
    if (source == &deviceManager)
        rebuildConnections();   // the number of outputs may have changed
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

    // a guest has no instance of its own: its host transposes for it
    for (auto& e : entries)
        if (e->isGuest())
            e = e->getHost();

    for (auto& b : blocks)
        if (! b.proc->isGuest())
            b.proc->setTranspose (std::find (entries.begin(), entries.end(), b.proc) != entries.end() ? transpose : 0);
}

void ChainEngine::structureChanged()
{
    regroup();
    rebuildConnections();
    applyGlobals();
    applyCabsOff();
    sendChangeMessage();
}

void ChainEngine::setTranspose (int semitones)
{
    transpose = jlimit (-24, 24, semitones);
    applyGlobals();
    if (transposeGlobal)
        AppSettings::get().setValue ("globalTranspose", transpose);
    else
        markDirty();
    sendChangeMessage();
}

void ChainEngine::storeGlobalGate()
{
    AppSettings::get().setValue ("globalGateOn", inputs[0]->isGateEnabled());
    AppSettings::get().setValue ("globalGateDb", (double) inputs[0]->getGateThresholdDb());
}

void ChainEngine::gateChanged()
{
    if (gateGlobal)
        storeGlobalGate();
    else
        markDirty();
    sendChangeMessage();
}

void ChainEngine::setGateGlobal (bool on)
{
    // switching it on makes the gate of this preset the one for every preset
    gateGlobal = on;
    AppSettings::get().setValue ("gateGlobal", on);
    if (on)
        storeGlobalGate();
    sendChangeMessage();
}

void ChainEngine::setTransposeGlobal (bool on)
{
    transposeGlobal = on;
    AppSettings::get().setValue ("transposeGlobal", on);
    if (on)
        AppSettings::get().setValue ("globalTranspose", transpose);
    sendChangeMessage();
}

void ChainEngine::destroyBlock (Block& b)
{
    if (b.proc == nullptr)
        return;

    unlink (b.proc);

    if (onSlotAboutToBeRemoved)
        onSlotAboutToBeRemoved (b.proc);

    if (lastAdded == b.proc)
        lastAdded = nullptr;

    graph.removeNode (b.node->nodeID, UpdateKind::async);
    b = {};
}

//==============================================================================
// Creating blocks

void ChainEngine::createModule (const LoadItem& item, std::function<void (Block)> placeIt)
{
    // every block that gets a plugin instance (new, a spare, or its own after sharing) has its isolation applied
    // again a moment later: a plugin that has only just started can still switch its own sections back on
    // forced (applied even when the state looks right) for a block added by hand and for an instance that has just
    // been created; reused instances in a preset change only get the cheap check (no extra state loads mid-song)
    auto newInstance = std::make_shared<bool> (false);
    const bool addedByHand = item.state.getSize() == 0 && ! item.preset.isValid();
    auto place = [this, newInstance, addedByHand, placeIt = std::move (placeIt)] (Block b)
    {
        auto* p = b.proc;
        placeIt (b);
        if (p != nullptr && contains (p) && p->getModel() != nullptr && ! p->getSpec().isNative())
            watchIsolation (p, 0, addedByHand || *newInstance);
    };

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
            if (fresh && proc->getModel() != nullptr)
                proc->isolateModule (true);   // no defaults known: at least this module alone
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

    // 0) a block that shares a neighbour's instance: nothing to load
    if (item.guest)
    {
        const auto it = defaultStates.find (pluginKey (item.spec));
        const bool fromPicker = item.state.getSize() == 0 && ! item.preset.isValid();
        auto proc = SlotProcessor::makeGuest (item.spec, fromPicker && it != defaultStates.end() ? it->second : item.state);

        // a block from the picker starts switched on, an imported one as the preset has it, a saved one as saved
        if (item.state.getSize() == 0)
            proc->isolateModule (item.presetOn);
        if (item.preset.isValid())
            proc->setPendingPreset (item.preset);

        proc->setInputGainDb (item.inDb);
        proc->setOutputGainDb (item.outDb);

        Block b;
        b.id = item.id;
        b.pos = item.pos;
        b.proc = proc.get();
        b.node = graph.addNode (std::move (proc), {}, UpdateKind::async);
        ++loadShared;
        place (b);
        return;
    }

    // an instance started early (parallel loading) is not needed if a spare / reused one serves this item
    auto dropPrefetch = [this, &item]
    {
        if (auto it = prefetches.find (item.id); it != prefetches.end())
        {
            it->second->cancelled = true;
            prefetches.erase (it);
        }
    };

    // 1) an instance picked for this item when the preset load started
    if (item.reuse && item.reuse->proc != nullptr)
    {
        dropPrefetch();
        place (finishReuse (*item.reuse));
        return;
    }

    // 2) a spare instance of the same plugin (kept from an earlier preset)
    for (auto it = spares.begin(); it != spares.end(); ++it)
        if (it->proc->hasOwnInstance() && ! it->proc->isInstanceDead() && pluginKey (it->proc->getSpec()) == pluginKey (item.spec))
        {
            Block b = *it;
            spares.erase (it);
            dropPrefetch();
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
    if (pluginFileMissing (item.spec.plugin))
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

    auto created = [weakThis, gen, item, adopt, t0, newInstance, place = std::move (place)]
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

            if (proc->getModel() == nullptr && ! item.spec.isNative())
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

        *newInstance = proc->getInner() != nullptr;   // (the instance itself was moved into proc)
        place (adopt (std::move (proc)));
    };

    // parallel loading: the instance may already be loading (or loaded) for this item
    if (auto it = prefetches.find (item.id); it != prefetches.end())
    {
        auto pf = it->second;
        prefetches.erase (it);
        auto shared = std::make_shared<decltype (created)> (std::move (created));
        if (pf->done)
        {
            auto instance = std::move (pf->instance);
            const auto err = pf->error;
            MessageManager::callAsync ([shared, inst = std::make_shared<std::unique_ptr<AudioPluginInstance>> (std::move (instance)), err]
                                       { (*shared) (std::move (*inst), err); });
        }
        else
        {
            pf->waiter = [shared] (std::unique_ptr<AudioPluginInstance> instance, const String& err) { (*shared) (std::move (instance), err); };
        }
        return;
    }

    formatManager.createPluginInstanceAsync (item.spec.plugin, sr, bs, std::move (created));
}

int ChainEngine::spareCap() const
{
    // gapless changes build the next preset beside the playing one, so the playing preset's instances are kept too
    // enough room for every preset being prepared (a setlist song keeps all of its presets ready)
    int forGig = 0;
    for (auto& [key, need] : gig)
        forGig += need.count;
    return jmax (maxSpares, preparedNeed) + (gapless ? getNumInstances() : 0) + (int) warmPlugins.size() + forGig;
}

int ChainEngine::countInstances (const String& key) const
{
    int n = 0;
    auto add = [&] (const std::vector<Block>& set)
    {
        for (auto& b : set)
            if (b.proc != nullptr && b.proc->hasOwnInstance() && ! b.proc->isInstanceDead() && pluginKey (b.proc->getSpec()) == key)
                ++n;
    };
    add (blocks);
    add (outgoing);
    add (reusePool);
    add (spares);
    for (auto& t : tails)
        add (t.blocks);
    return n;
}

bool ChainEngine::isShortForGig (const String& key) const
{
    const auto it = gig.find (key);
    return it != gig.end() && countInstances (key) < it->second.count;
}

bool ChainEngine::isLastWarmSpare (const Block& b) const
{
    const auto key = pluginKey (b.proc->getSpec());
    if (std::none_of (warmPlugins.begin(), warmPlugins.end(), [&] (auto& w) { return pluginKey (w) == key; }))
        return false;
    return std::count_if (spares.begin(), spares.end(), [&] (const Block& o) { return pluginKey (o.proc->getSpec()) == key; }) <= 1;
}

void ChainEngine::trimSpares()
{
    // the oldest spares go first, but never the last one of a plugin that is kept warm or one the setlist needs
    for (size_t i = 0; i < spares.size() && (int) spares.size() > spareCap();)
    {
        const auto key = pluginKey (spares[i].proc->getSpec());
        const auto need = gig.find (key);
        if (isLastWarmSpare (spares[i]) || (need != gig.end() && countInstances (key) <= need->second.count))
        {
            ++i;
            continue;
        }
        destroyBlock (spares[i]);
        spares.erase (spares.begin() + (long) i);
    }
}

void ChainEngine::setWarmPlugins (std::vector<ModuleSpec> plugins)
{
    warmPlugins = std::move (plugins);
    if (! preparing)
        prepareNext();
}

void ChainEngine::parkSpare (Block b)
{
    if (b.proc == nullptr)
        return;

    unlink (b.proc);

    if (! b.proc->hasOwnInstance() || ((int) spares.size() >= spareCap() && ! isShortForGig (pluginKey (b.proc->getSpec()))))
    {
        destroyBlock (b);
        return;
    }

    b.proc->stopTail();            // its next block must not start as a ringing delay / reverb (dry signal only)
    b.proc->setBypassed (true);    // stays in the graph, unconnected and asleep: no CPU, only memory
    b.id = 0;
    spares.push_back (b);
}

void ChainEngine::setMaxSpareInstances (int n)
{
    maxSpares = jlimit (0, 12, n);
    trimSpares();   // keeps what the next presets, the warm plugins and the setlist need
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

void ChainEngine::placeModule (const ModuleSpec& spec, CellPos pos, std::function<void (SlotProcessor*)> then,
                               const MemoryBlock* state, float inDb, float outDb)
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
    item.guest = joinsGroup (spec, pos);   // next to a block of the same plugin: no instance to load
    if (state != nullptr)
        item.state = *state;
    item.inDb = inDb;
    item.outDb = outDb;

    const int gen = generation;
    createModule (item, [this, gen, inheritStomp, then] (Block placed)
    {
        if (gen != generation)
        {
            parkSpare (placed);
            return;
        }

        const bool isPedal = ModuleTypes::isPedal (placed.spec().role);
        placeBlock (placed);

        // sharing may have turned the new block into a guest (another object): look it up again
        Block b = placed;
        b.proc = byId (placed.id);
        if (b.proc == nullptr)
            return;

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

        // blocks of one plugin placed in an order it cannot share: put them in its order (after the caller is done)
        WeakReference<ChainEngine> weak (this);
        const int path = b.pos.path, gen2 = generation;
        MessageManager::callAsync ([weak, path, gen2]
        {
            if (auto* self = weak.get(); self != nullptr && self->generation == gen2 && ! self->isLoading())
                self->arrangeForSharing (path);
        });
    });
}

bool ChainEngine::arrangeForSharing (int path)
{
    if (! shareInstances || ! autoArrange)
        return false;

    // the same runs the sharing uses: the lane splits a row into before / branch A / branch B / after
    const auto lane = getLane (path);
    struct Run { int row, from, to; };
    std::vector<Run> runs;
    if (lane.active)
        runs = { { 0, 0, lane.from - 1 }, { 0, lane.from, lane.to }, { 1, lane.from, lane.to }, { 0, lane.to + 1, numCols - 1 } };
    else
        runs = { { 0, 0, numCols - 1 } };

    StringArray moved;
    String pluginName;

    for (auto& run : runs)
    {
        std::vector<Block*> order;
        for (int c = run.from; c <= run.to; ++c)
            for (auto& b : blocks)
                if (b.pos == CellPos { path, run.row, c })
                    order.push_back (&b);

        auto pluginOf = [] (const Block* b) { return b->proc->getSpec().plugin.fileOrIdentifier; };

        for (size_t i = 0; i < order.size();)
        {
            const auto& spec = order[i]->proc->getSpec();
            if (spec.isNative())
            {
                ++i;
                continue;
            }

            // a stretch of neighbouring blocks of one plugin with no gain between them
            size_t j = i;
            while (j + 1 < order.size() && pluginOf (order[j + 1]) == pluginOf (order[i])
                   && std::abs (order[j]->proc->getOutputGainDb()) <= 0.01f && std::abs (order[j + 1]->proc->getInputGainDb()) <= 0.01f)
                ++j;

            if (j > i)
            {
                XmlElement* model = nullptr;
                for (size_t k = i; k <= j && model == nullptr; ++k)
                    model = order[k]->proc->getModel();

                std::vector<std::pair<int, Block*>> ranked;
                bool known = model != nullptr;
                for (size_t k = i; k <= j && known; ++k)
                {
                    const int r = NdspModel::signalRank (*model, order[k]->proc->getSpec());
                    known = r >= 0;
                    ranked.push_back ({ r, order[k] });
                }

                auto inOrder = [] (const std::vector<std::pair<int, Block*>>& v)
                {
                    for (size_t k = 1; k < v.size(); ++k)
                    {
                        const auto role = v[k].second->proc->getSpec().role;
                        if (v[k].first < v[k - 1].first || (v[k].first == v[k - 1].first && role != ModuleRole::cab && role != ModuleRole::eq))
                            return false;
                    }
                    return true;
                };

                if (known && ! inOrder (ranked))
                {
                    auto sorted = ranked;
                    std::stable_sort (sorted.begin(), sorted.end(), [] (auto& a, auto& b) { return a.first < b.first; });

                    if (inOrder (sorted))
                    {
                        std::vector<CellPos> cells;
                        for (auto& r : ranked)
                            cells.push_back (r.second->pos);

                        std::vector<CellPos> before = cells;
                        for (size_t k = 0; k < sorted.size(); ++k)
                            sorted[k].second->pos = cells[k];

                        // the result must still obey the row rules (pre-FX before the amp ...)
                        std::vector<std::pair<const ModuleSpec*, int>> rowSpecs;
                        for (auto& b : blocks)
                            if (b.pos.path == path && b.pos.row == run.row)
                                rowSpecs.push_back ({ &b.proc->getSpec(), b.pos.col });

                        if (validateRow (rowSpecs).isNotEmpty())
                        {
                            for (size_t k = 0; k < ranked.size(); ++k)
                                ranked[k].second->pos = before[k];
                        }
                        else
                        {
                            for (auto& r : sorted)
                                moved.add (r.second->proc->getSpec().title());
                            pluginName = order[i]->proc->getSpec().sourceName();
                        }
                    }
                }
            }

            i = j + 1;
        }
    }

    if (moved.isEmpty())
        return false;

    markDirty();
    structureChanged();
    notify ("Rearranged " + moved.joinIntoString (", ") + " into " + pluginName + "'s own order so they share one instance");
    return true;
}

void ChainEngine::setNativeFile (SlotProcessor* p, const File& f)
{
    if (! contains (p))
        return;

    if (auto* n = dynamic_cast<NativeBlock*> (p->getInner()))
    {
        n->loadFile (f);
        p->setLabel (f.getFileNameWithoutExtension());
        markDirty();
        sendChangeMessage();
    }
}

void ChainEngine::placeRig (const ModuleSpec& amp, const std::optional<ModuleSpec>& cab, const std::optional<ModuleSpec>& eq, CellPos pos,
                            std::function<void (SlotProcessor*)> thenAmp)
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
    placeModule (amp, pos, [weak, cab, eq, placeAfter, thenAmp] (SlotProcessor* a)
    {
        auto* self = weak.get();
        if (self == nullptr || a == nullptr)
            return;

        if (thenAmp)
            thenAmp (a);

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

std::vector<SlotProcessor*> ChainEngine::rigOf (const SlotProcessor* p) const
{
    std::vector<SlotProcessor*> out;
    auto* b = find (p);
    if (b == nullptr || ! ModuleTypes::isCore (p->getSpec().role))
        return out;

    std::vector<const Block*> members;
    for (auto& o : blocks)
        if (o.pos.path == b->pos.path && o.pos.row == b->pos.row && ModuleTypes::isCore (o.proc->getSpec().role)
            && o.proc->getSpec().plugin.fileOrIdentifier == p->getSpec().plugin.fileOrIdentifier)
            members.push_back (&o);

    // a rig has an amp
    if (std::none_of (members.begin(), members.end(), [] (auto* m) { return m->proc->getSpec().role == ModuleRole::amp; }) || members.size() < 2)
        return out;

    std::sort (members.begin(), members.end(), [] (auto* x, auto* y) { return x->pos.col < y->pos.col; });
    for (auto* m : members)
        out.push_back (m->proc);
    return out;
}

String ChainEngine::moveRig (SlotProcessor* grabbed, CellPos to)
{
    auto rig = rigOf (grabbed);
    auto* g = find (grabbed);
    if (rig.size() < 2 || g == nullptr)
        return moveModule (grabbed, to);
    if (g->pos == to || ! isPathEnabled (to.path))
        return {};

    const CellPos from = g->pos;
    const int delta = to.col - from.col;

    std::map<Block*, CellPos> target;   // where every block that moves ends up
    std::vector<CellPos> freed;
    for (auto* p : rig)
    {
        auto* b = find (p);
        const CellPos np { to.path, to.row, b->pos.col + delta };
        if (np.col < 0 || np.col >= numCols)
            return "The amp, cab and EQ are grouped - there is no room for all three there";
        target[b] = np;
        freed.push_back (b->pos);
    }

    // the rows as they would be after a set of moves
    auto rowsAfter = [&] (const std::map<Block*, CellPos>& moves)
    {
        auto rowAfter = [&] (int path, int row)
        {
            std::vector<std::pair<const ModuleSpec*, int>> r;
            for (auto& b : blocks)
            {
                auto it = moves.find (&b);
                const CellPos pos = it != moves.end() ? it->second : b.pos;
                if (pos.path == path && pos.row == row)
                    r.push_back ({ &b.proc->getSpec(), pos.col });
            }
            return validateRow (r);
        };

        auto error = rowAfter (to.path, to.row);
        if (error.isEmpty() && (from.path != to.path || from.row != to.row))
            error = rowAfter (from.path, from.row);
        return error;
    };

    auto apply = [this] (const std::map<Block*, CellPos>& moves)
    {
        for (auto& [b, np] : moves)
            b->pos = np;
        markDirty();
        structureChanged();
    };

    // 1. along the row: the group pushes the blocks in its way towards the empty slots on that side, in their order
    //    ([drive][amp][cab][eq][delay][ ] dragged right by one: [drive][ ][amp][cab][eq][delay])
    if (from.path == to.path && from.row == to.row)
    {
        auto pushed = target;
        std::set<int> taken;
        for (auto& [b, np] : target)
            taken.insert (np.col);

        std::vector<Block*> others;
        for (auto& b : blocks)
            if (b.pos.path == to.path && b.pos.row == to.row && target.count (&b) == 0)
                others.push_back (&b);

        bool fits = true;
        if (delta > 0)
        {
            std::sort (others.begin(), others.end(), [] (auto* x, auto* y) { return x->pos.col < y->pos.col; });
            const int first = *taken.begin();
            int cursor = first;
            for (auto* b : others)
            {
                if (b->pos.col < first)
                    continue;
                int c = jmax (b->pos.col, cursor);
                while (taken.count (c) > 0)
                    ++c;
                if (c >= numCols) { fits = false; break; }
                if (c != b->pos.col)
                    pushed[b] = { to.path, to.row, c };
                cursor = c + 1;
            }
        }
        else
        {
            std::sort (others.begin(), others.end(), [] (auto* x, auto* y) { return x->pos.col > y->pos.col; });
            const int last = *taken.rbegin();
            int cursor = last;
            for (auto* b : others)
            {
                if (b->pos.col > last)
                    continue;
                int c = jmin (b->pos.col, cursor);
                while (taken.count (c) > 0)
                    --c;
                if (c < 0) { fits = false; break; }
                if (c != b->pos.col)
                    pushed[b] = { to.path, to.row, c };
                cursor = c - 1;
            }
        }

        if (fits && rowsAfter (pushed).isEmpty())
        {
            apply (pushed);
            return {};
        }
    }

    // 2. otherwise the blocks in the way take the cells the group leaves (in order)
    std::vector<Block*> displaced;
    for (auto& [b, np] : target)
        if (auto* o = const_cast<Block*> (blockAt (np)); o != nullptr && target.count (o) == 0)
            displaced.push_back (o);
    std::sort (displaced.begin(), displaced.end(), [] (auto* x, auto* y) { return x->pos.col < y->pos.col; });

    std::vector<CellPos> open;
    for (auto& f : freed)
        if (std::none_of (target.begin(), target.end(), [&f] (auto& t) { return t.second == f; }))
            open.push_back (f);
    std::sort (open.begin(), open.end(), [] (auto& x, auto& y) { return x.col < y.col; });
    if (displaced.size() > open.size())
        return "No room to move the grouped amp, cab and EQ there";
    for (size_t i = 0; i < displaced.size(); ++i)
        target[displaced[i]] = open[i];

    if (const auto error = rowsAfter (target); error.isNotEmpty())
        return error;

    apply (target);
    return {};
}

void ChainEngine::clearChain()
{
    ++generation;
    cancelPrefetches();
    pendingLoads = 0;
    reclaimPending();
    pendingLevels = nullptr;
    loadingPreset = false;
    promoting.clear();
    toPrepare.clear();
    releaseOutgoing();
    while (! tails.empty())
        releaseTail (tails.front().id);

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
    for (int p = 0; p < numPaths; ++p)
        fades[(size_t) liveSide][(size_t) p]->setMuted (false);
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
    exprPending.clear();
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

    p->setEngaged (on, true);
    applyCabsOff();   // a cab stays off while cabs are off (the scene still remembers it on)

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

void ChainEngine::applyScene (int index, bool ringOut)
{
    auto& scene = scenes[(size_t) index];

    for (auto& b : blocks)
    {
        auto it = scene.engaged.find (b.id);
        if (it != scene.engaged.end() && it->second != b.proc->isEngaged())
            b.proc->setEngaged (it->second, ringOut);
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
    applyCabsOff();
}

void ChainEngine::selectScene (int index)
{
    index = jlimit (0, numScenes - 1, index);
    currentScene = index;
    applyScene (index, true);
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

void ChainEngine::setExpressionMap (int index, const ExprMap& m)
{
    if (! isPositiveAndBelow (index, (int) exprMaps.size()))
        return;

    auto& e = exprMaps[(size_t) index];
    e.lo = jlimit (0.0f, 1.0f, m.lo);
    e.hi = jlimit (0.0f, 1.0f, m.hi);
    e.heel = jlimit (0, 127, m.heel);
    e.toe = jlimit (0, 127, m.toe);
    e.curve = jlimit (0, numExprCurves - 1, m.curve);
    markDirty();
    sendChangeMessage();
}

float ChainEngine::expressionPosition (const ExprMap& m, int value)
{
    // heel / toe may be either way round (a pedal wired backwards): position 0 is always at the heel
    const float span = (float) (m.toe - m.heel);
    float x = std::abs (span) < 1.0f ? (value >= m.toe ? 1.0f : 0.0f) : ((float) value - (float) m.heel) / span;
    x = jlimit (0.0f, 1.0f, x);

    switch (m.curve)
    {
        case 1:  return x * x;              // slow start
        case 2:  return std::sqrt (x);      // fast start
        default: return x;
    }
}

bool ChainEngine::handleExpressionCC (int cc, int value)
{
    if (isPositiveAndBelow (cc, 128))
        lastCC[(size_t) cc] = value;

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

    for (auto& m : exprMaps)
    {
        if (m.cc != cc)
            continue;

        auto* p = byId (m.blockId);
        auto c = p != nullptr ? p->findControl (m.key) : std::nullopt;
        if (! c)
            continue;

        const float pos = expressionPosition (m, value);
        const float v = m.lo + (m.hi - m.lo) * pos;
        const auto now = Time::getMillisecondCounter();
        const bool final = pos <= 0.0f || pos >= 1.0f || now - lastStateEdit[m.blockId] > 120;   // state edits are slow
        if (final)
            lastStateEdit[m.blockId] = now;

        // a value that is skipped now is applied a moment later, unless a newer one is: the knob ends where the pedal stops
        const std::pair<int, String> knob { m.blockId, m.key };
        if (p->setControlValue (*c, v, final))
            exprPending.erase (knob);
        else
            exprPending[knob] = v;
        used = true;
    }

    if (! exprPending.empty() && ! exprFlushWaiting)
    {
        exprFlushWaiting = true;
        WeakReference<ChainEngine> weak (this);
        Timer::callAfterDelay (130, [weak] { if (auto* self = weak.get()) self->flushExpression(); });
    }

    return used;
}

void ChainEngine::flushExpression()
{
    exprFlushWaiting = false;
    const auto pending = std::move (exprPending);
    exprPending.clear();

    for (auto& [knob, v] : pending)
        if (auto* p = byId (knob.first))
            if (auto c = p->findControl (knob.second))
            {
                lastStateEdit[knob.first] = Time::getMillisecondCounter();
                p->setControlValue (*c, v, true);
            }
}

//==============================================================================
// Metronome settings stored in the preset

void ChainEngine::setMetronomeInPreset (bool on)
{
    if (metInPreset == on)
        return;

    metInPreset = on;
    Metronome::get().setFromPreset (on);
    if (on)
    {
        presetMet = Metronome::get().getSettings();
        hasPresetMet = true;
    }
    else
    {
        hasPresetMet = false;
        Metronome::get().loadFromSettings();   // back to the global settings
    }

    markDirty();
    sendChangeMessage();
}

bool ChainEngine::loadMetronomeFromPreset()
{
    if (! metInPreset || ! hasPresetMet)
        return false;

    Metronome::get().applySettings (presetMet);
    return true;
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
    xml->setAttribute ("path2", path2Enabled);

    // the metronome is global; only a preset that asks for it carries its own settings
    if (metInPreset)
    {
        presetMet = Metronome::get().getSettings();
        hasPresetMet = true;
        auto* m = xml->createNewChildElement ("Metronome");
        m->setAttribute ("bpm", presetMet.bpm);
        m->setAttribute ("beats", presetMet.beats);
        m->setAttribute ("accent", presetMet.accent);
        m->setAttribute ("volume", (double) presetMet.volume);
        m->setAttribute ("sound", presetMet.sound);
    }
    xml->setAttribute ("scene", currentScene);
    xml->setAttribute ("editScope", editScope == EditScope::thisScene ? "scene" : "all");
    xml->setAttribute ("rigLinked", rigLinked);
    xml->setAttribute ("rigGrouped", rigGrouped);
    if (presetSpill >= 0)
        xml->setAttribute ("spillSeconds", presetSpill);

    for (int p = 0; p < numPaths; ++p)
    {
        auto* e = xml->createNewChildElement ("Path");
        e->setAttribute ("index", p);
        e->setAttribute ("gainDb", (double) pathOut[(size_t) p]->getGainDb());
        e->setAttribute ("laneA", (double) liveLane (p, 0)->getGainDb());
        e->setAttribute ("laneB", (double) liveLane (p, 1)->getGainDb());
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
        if (m.heel != 0)    e->setAttribute ("heel", m.heel);
        if (m.toe != 127)   e->setAttribute ("toe", m.toe);
        if (m.curve != 0)   e->setAttribute ("curve", m.curve);
    }

    return xml;
}

String ChainEngine::loadFromXml (const XmlElement& xml)
{
    const int version = xml.getIntAttribute ("version", 1);
    if (version < 2)
        return "This chain was saved by NeuralChain 0.1 (whole-plugin slots) and cannot be opened.";

    beginLoad();

    setLevels ([this,
                in1 = (float) xml.getDoubleAttribute ("inputGainDb", 0.0),
                mode = xml.getIntAttribute ("inputMode", StageProcessor::stereo),
                in2 = (float) xml.getDoubleAttribute ("input2GainDb", 0.0),
                gateOn = xml.getBoolAttribute ("gateOn", true),
                gateDb = (float) xml.getDoubleAttribute ("gateThresholdDb", -60.0),
                master = (float) xml.getDoubleAttribute ("masterGainDb", 0.0),
                paths = [&xml]
                {
                    struct Level { int path; float gainDb, pan; };
                    std::vector<Level> out;
                    for (auto* e : xml.getChildWithTagNameIterator ("Path"))
                        if (const int p = e->getIntAttribute ("index"); isPositiveAndBelow (p, (int) numPaths))
                            out.push_back ({ p, (float) e->getDoubleAttribute ("gainDb", 0.0), (float) e->getDoubleAttribute ("pan", 0.0) });
                    return out;
                }()]
    {
        inputs[0]->setGainDb (in1);
        inputs[0]->setInputMode (mode);
        inputs[1]->setGainDb (in2);
        if (! gateGlobal)
        {
            inputs[0]->setGateEnabled (gateOn);
            inputs[0]->setGateThresholdDb (gateDb);
        }
        masterProc->setGainDb (master);
        for (auto& l : paths)
        {
            pathOut[(size_t) l.path]->setGainDb (l.gainDb);
            pathOut[(size_t) l.path]->setPan (l.pan);
        }
    });
    if (! transposeGlobal)
        transpose = xml.getIntAttribute ("transpose", 0);
    path2Enabled = xml.getBoolAttribute ("path2", false);
    editScope = xml.getStringAttribute ("editScope", "scene") == "all" ? EditScope::allScenes : EditScope::thisScene;
    rigLinked = xml.getBoolAttribute ("rigLinked", true);
    rigGrouped = xml.getBoolAttribute ("rigGrouped", false);
    presetSpill = jlimit (-1, maxSpillSeconds, xml.getIntAttribute ("spillSeconds", -1));

    // metronome: this preset's own settings, or back to the global ones (older presets also stored a "bpm", which is
    // ignored now: the tempo is global)
    if (auto* m = xml.getChildByName ("Metronome"))
    {
        presetMet.bpm = m->getDoubleAttribute ("bpm", 120.0);
        presetMet.beats = m->getIntAttribute ("beats", 4);
        presetMet.accent = m->getBoolAttribute ("accent", true);
        presetMet.volume = (float) m->getDoubleAttribute ("volume", 0.6);
        presetMet.sound = m->getIntAttribute ("sound", 0);
        hasPresetMet = true;
        metInPreset = true;
        Metronome::get().setFromPreset (true);
        Metronome::get().applySettings (presetMet);
    }
    else
    {
        hasPresetMet = false;
        metInPreset = false;
        Metronome::get().setFromPreset (false);
        Metronome::get().loadFromSettings();
    }

    for (auto* e : xml.getChildWithTagNameIterator ("Path"))
    {
        const int p = e->getIntAttribute ("index");
        if (isPositiveAndBelow (p, numPaths))
        {
            // the new preset's own side, not heard yet (path level and pan: setLevels above)
            liveLane (p, 0)->setGainDb ((float) e->getDoubleAttribute ("laneA", -3.0));
            liveLane (p, 1)->setGainDb ((float) e->getDoubleAttribute ("laneB", -3.0));
        }
    }

    auto items = std::make_shared<std::vector<LoadItem>> (itemsFromXml (xml, false));
    nextId = 1;
    for (auto& item : *items)
        nextId = jmax (nextId, item.id + 1);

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
    {
        ExprMap m;
        m.cc = e->getIntAttribute ("cc");
        m.blockId = e->getIntAttribute ("block");
        m.key = e->getStringAttribute ("key");
        m.lo = (float) e->getDoubleAttribute ("lo", 0.0);
        m.hi = (float) e->getDoubleAttribute ("hi", 1.0);
        m.heel = jlimit (0, 127, e->getIntAttribute ("heel", 0));
        m.toe = jlimit (0, 127, e->getIntAttribute ("toe", 127));
        m.curve = jlimit (0, numExprCurves - 1, e->getIntAttribute ("curve", 0));
        exprMaps.push_back (m);
    }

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

std::vector<ChainEngine::LoadItem> ChainEngine::itemsFromXml (const XmlElement& xml, bool forPreparing)
{
    const int version = xml.getIntAttribute ("version", 1);
    std::vector<LoadItem> items;
    int col = 0, id = 1;

    for (auto* e : xml.getChildWithTagNameIterator ("Module"))
    {
        auto spec = ModuleSpec::fromXml (*e);
        if (! spec)
            continue;

        LoadItem item;
        item.spec = *spec;

        // made on another computer: the same plugin, installed somewhere else here
        if (relocatePlugin && pluginFileMissing (item.spec.plugin))
            if (auto here = relocatePlugin (item.spec.plugin))
                item.spec.plugin = *here;

        item.state.fromBase64Encoding (e->getStringAttribute ("state"));
        item.inDb = (float) e->getDoubleAttribute ("inGainDb", 0.0);
        item.outDb = (float) e->getDoubleAttribute ("outGainDb", 0.0);

        if (version >= 3)
        {
            item.id = e->getIntAttribute ("id", id);
            item.pos = { jlimit (0, numPaths - 1, e->getIntAttribute ("path")), jlimit (0, numRows - 1, e->getIntAttribute ("row")),
                         jlimit (0, numCols - 1, e->getIntAttribute ("col")) };
        }
        else
        {
            // 0.3 chains: one row in chain order
            if (col >= numCols)
            {
                if (! forPreparing)
                    notify ("This chain has more than " + String (numCols) + " modules - the last ones were left out");
                break;
            }
            item.id = id;
            item.pos = { 0, 0, col++ };
        }

        id = jmax (id, item.id + 1);
        items.push_back (std::move (item));
    }

    return items;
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

    // globals of the preset: gate, transpose (the doubler stays on the amp block). Its own input / output gain becomes
    // the chain's input level and master level (not the first / last block's gain), so the whole chain sits where the
    // plugin puts it - and a preset without them starts at 0 dB
    setLevels ([this,
                gateOn = (bool) NdspModel::presetGlobal (app, "gateActive", true),
                gateDb = (float) (double) NdspModel::presetGlobal (app, "gateThreshold", -60.0),
                in = jlimit (-24.0f, 24.0f, (float) (double) NdspModel::presetGlobal (app, "inputGain", 0.0)),
                master = jlimit (-60.0f, 12.0f, (float) (double) NdspModel::presetGlobal (app, "outputGain", 0.0))]
    {
        if (! gateGlobal)
        {
            inputs[0]->setGateEnabled (gateOn);
            inputs[0]->setGateThresholdDb (gateDb);
        }
        inputs[0]->setGainDb (in);
        masterProc->setGainDb (master);
    });
    if (! transposeGlobal)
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

void ChainEngine::setLevels (std::function<void()> apply)
{
    if (outgoing.empty())
        apply();
    else
        pendingLevels = std::move (apply);
}

bool ChainEngine::isWaitingForCaptures()
{
    const bool loading = std::any_of (blocks.begin(), blocks.end(), [] (const Block& b)
    {
        auto* n = dynamic_cast<NativeBlock*> (b.proc->getInner());
        return n != nullptr && n->isLoadingFile();
    });
    if (! loading)
        return false;

    const double now = Time::getMillisecondCounterHiRes();
    if (captureWaitStart <= 0.0)
        captureWaitStart = now;
    return now - captureWaitStart < 2000.0;
}

void ChainEngine::beginLoad()
{
    ++generation;
    pendingLoads = 0;
    pendingLevels = nullptr;
    captureWaitStart = 0.0;
    reclaimPending();

    const bool wasBuilding = loadingPreset && ! outgoing.empty();   // a gapless change that had not finished
    promoting.clear();

    // the preset that is playing now decides how long its own tails ring out; the new one starts on the app setting
    // until loadFromXml reads its own
    if (! wasBuilding)
        outgoingSpill = presetSpill;
    presetSpill = -1;

    if (gapless && ! wasBuilding && ! blocks.empty())
    {
        // gapless: the playing preset keeps playing (on another crossfade side) until the new one is complete.
        // A previous preset whose tails are still ringing keeps ringing on its own side (spillover survives a quick
        // second change); only a crossfade that had not finished is cut.
        if (! outgoing.empty() && spilling)
        {
            Tail t;
            t.blocks = std::move (outgoing);
            t.side = outSide;
            t.path2 = outgoingPath2;
            t.id = nextTailId++;
            outgoing.clear();
            spilling = false;
            tails.push_back (std::move (t));
            watchTail (tails.back().id, 0, 0);
        }
        else
        {
            releaseOutgoing();
        }

        // three sides at most: the oldest ringing tail makes room
        while ((int) tails.size() > numSides - 2)
            releaseTail (tails.front().id);

        for (auto& b : blocks)
            if (onSlotAboutToBeRemoved)
                onSlotAboutToBeRemoved (b.proc);

        outgoing = std::move (blocks);
        blocks.clear();
        outgoingPath2 = path2Enabled;
        outSide = liveSide;

        // the new preset goes on a side nobody uses
        for (int side = 0; side < numSides; ++side)
            if (side != outSide && std::none_of (tails.begin(), tails.end(), [side] (const Tail& t) { return t.side == side; }))
            {
                liveSide = side;
                break;
            }

        for (int p = 0; p < numPaths; ++p)
        {
            fades[(size_t) liveSide][(size_t) p]->setMuted (true);
            feeds[(size_t) liveSide][(size_t) p]->setMuted (false);
            for (int b = 0; b < 2; ++b)
                liveLane (p, b)->setGainDb (laneGainSides[(size_t) outSide][(size_t) p][(size_t) b]->getGainDb());
        }
    }
    else
    {
        // keep the current instances for reuse instead of destroying them (a half-built gapless preset was never
        // heard, so its instances can be reused too)
        for (auto& b : blocks)
        {
            if (onSlotAboutToBeRemoved)
                onSlotAboutToBeRemoved (b.proc);
            unlink (b.proc);
            reusePool.push_back (b);
        }
        blocks.clear();
    }

    lastAdded = nullptr;
    resetScenes();

    loadingPreset = true;
    loadStartMs = Time::getMillisecondCounterHiRes();
    loadNew = loadReused = loadShared = loadDone = loadTotal = 0;
}

void ChainEngine::assignReuse (std::vector<LoadItem>& items)
{
    // pass 1: the same module of the same plugin (only its state changes)
    for (auto& item : items)
    {
        if (item.guest)
            continue;

        for (auto it = reusePool.begin(); it != reusePool.end(); ++it)
            if (it->proc->hasOwnInstance() && ! it->proc->isInstanceDead() && reuseKey (it->proc->getSpec()) == reuseKey (item.spec))
            {
                item.reuse = *it;
                reusePool.erase (it);
                break;
            }
    }

    // pass 2: any instance of the same plugin, then spares of the same plugin
    for (auto* pool : { &reusePool, &spares })
        for (auto& item : items)
        {
            if (item.reuse || item.guest)
                continue;

            for (auto it = pool->begin(); it != pool->end(); ++it)
                if (it->proc->hasOwnInstance() && ! it->proc->isInstanceDead() && pluginKey (it->proc->getSpec()) == pluginKey (item.spec))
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
    markGuests (*items);
    assignReuse (*items);
    pendingItems = items;
    loadTotal = (int) items->size();
    sendChangeMessage();

    // One after another: VST3 plugins must be created on the message thread, so creating them "in parallel" would
    // not be faster. What makes a preset change fast is reuse - see assignReuse. In separate-process mode each
    // instance loads in its own helper process: those start together (startPrefetches).
    if (parallelLoading)
        startPrefetches (*items);
    loadNext (items, 0, generation);
}

void ChainEngine::startPrefetches (const std::vector<LoadItem>& items)
{
    cancelPrefetches();

    double sr = 48000.0;
    int bs = 512;
    if (auto* dev = deviceManager.getCurrentAudioDevice())
    {
        sr = dev->getCurrentSampleRate();
        bs = dev->getCurrentBufferSizeSamples();
    }

    // the items createModule will need a new instance for (no reuse, no guest, no spare left of that plugin)
    std::map<String, int> sparesLeft;
    for (auto& b : spares)
        if (b.proc->hasOwnInstance())
            ++sparesLeft[pluginKey (b.proc->getSpec())];

    int started = 0;
    for (auto& item : items)
    {
        if (item.guest || (item.reuse && item.reuse->proc != nullptr) || item.spec.isNative())
            continue;
        if (pluginFileMissing (item.spec.plugin))
            continue;
        if (auto& left = sparesLeft[pluginKey (item.spec)]; left > 0)
        {
            --left;
            continue;
        }

        auto pf = std::make_shared<Prefetch>();
        prefetches[item.id] = pf;
        ++started;
        formatManager.createPluginInstanceAsync (item.spec.plugin, sr, bs, [pf] (std::unique_ptr<AudioPluginInstance> instance, const String& err)
        {
            if (pf->cancelled)
                return;     // not needed any more: the instance (and its helper process) goes away
            if (pf->waiter)
            {
                auto w = std::move (pf->waiter);
                pf->waiter = nullptr;
                w (std::move (instance), err);
                return;
            }
            pf->instance = std::move (instance);
            pf->error = err;
            pf->done = true;
        });
    }

    if (started > 1)
        Logger::writeToLog ("Loading " + String (started) + " plugin instances at the same time (separate processes)");
}

void ChainEngine::cancelPrefetches()
{
    for (auto& [id, pf] : prefetches)
    {
        pf->cancelled = true;
        pf->waiter = nullptr;
        pf->instance.reset();
    }
    prefetches.clear();
}

void ChainEngine::finishLoad()
{
    pendingItems.reset();
    loadingPreset = false;

    // shared instances: the guests of this preset join their hosts (with their values) before scenes apply
    regroup();

    for (auto& b : reusePool)
        parkSpare (b);
    reusePool.clear();

    rememberEngagedStates();
    applyScene (currentScene);
    lastAdded = nullptr;
    structureChanged();
    dirty = dirtyAfterLoad;
    dirtyAfterLoad = false;

    if (pendingLevels)
        pendingLevels();
    pendingLevels = nullptr;

    if (! outgoing.empty())
        startCrossfade();
    else
        for (int p = 0; p < numPaths; ++p)
            fades[(size_t) liveSide][(size_t) p]->setMuted (false);

    trimSpares();

    const double secs = (Time::getMillisecondCounterHiRes() - loadStartMs) / 1000.0;
    lastLoadReport = String (secs, 2) + " s - " + String (loadReused) + " reused, " + String (loadNew) + " new"
                   + (loadShared > 0 ? ", " + String (loadShared) + " shared" : String())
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
        // a NAM capture loads in the background: the old preset plays on until it is there
        if (isWaitingForCaptures())
        {
            WeakReference<ChainEngine> weak (this);
            Timer::callAfterDelay (10, [weak, items, index, gen]
            {
                if (auto* self = weak.get())
                    self->loadNext (items, index, gen);
            });
            return;
        }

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
                s.engaged[b.id] = b.proc->isEngaged() || (cabsOff && b.proc->getSpec().role == ModuleRole::cab);   // forced off: on
}

//==============================================================================
// Shared instances

void ChainEngine::unlink (SlotProcessor* p)
{
    if (p == nullptr)
        return;

    if (p->isGuest())
    {
        if (auto* h = p->getHost())
            h->detachGuest (*p);
        return;
    }

    const auto guests = p->getGuests();   // copy: detaching changes the list
    for (auto* g : guests)
        p->detachGuest (*g, false);
}

int ChainEngine::getNumInstances() const
{
    int n = 0;
    for (auto& b : blocks)
        if (b.proc->hasOwnInstance())
            ++n;
    return n;
}

void ChainEngine::setShareInstances (bool on)
{
    if (on == shareInstances)
        return;

    shareInstances = on;
    structureChanged();
}

void ChainEngine::setBlockGainDb (SlotProcessor* p, bool input, float db)
{
    if (! contains (p))
        return;

    if (input) p->setInputGainDb (db);
    else       p->setOutputGainDb (db);

    markDirty();

    // a gain between two shared blocks needs them apart (and back at 0 dB they can share again) - decided once the
    // knob has settled, so a drag does not load instances on the way
    if (shareInstances)
        scheduleRegroup();
}

void ChainEngine::scheduleRegroup()
{
    if (regroupPending)
        return;

    regroupPending = true;
    WeakReference<ChainEngine> weak (this);
    Timer::callAfterDelay (400, [weak]
    {
        if (auto* self = weak.get(); self != nullptr && self->regroupPending)
            self->structureChanged();
    });
}

std::vector<std::vector<size_t>> ChainEngine::shareGroups (const std::vector<ShareEntry>& entries) const
{
    std::vector<std::vector<size_t>> groups;

    auto canFollow = [this, &entries] (size_t a, size_t b, int rankA) -> std::optional<int>
    {
        const auto& x = entries[a];
        const auto& y = entries[b];

        if (! shareInstances || ! x.usable || ! y.usable)
            return std::nullopt;
        if (x.spec->plugin.fileOrIdentifier != y.spec->plugin.fileOrIdentifier || x.spec->isNative())
            return std::nullopt;
        // no gain between them: the plugin's chain has no place for it
        if (std::abs (x.outDb) > 0.01f || std::abs (y.inDb) > 0.01f)
            return std::nullopt;

        // the second one must come later in the plugin's own chain
        auto* model = y.model != nullptr ? y.model : x.model;
        const int rankB = model != nullptr ? NdspModel::signalRank (*model, *y.spec) : -1;
        if (rankA < 0 || rankB < 0 || rankB < rankA)
            return std::nullopt;
        if (rankB == rankA && ! (y.spec->role == ModuleRole::cab || y.spec->role == ModuleRole::eq))
            return std::nullopt;

        return rankB;
    };

    for (int path = 0; path < numPaths; ++path)
    {
        // the lane splits a row: the part before it, the two branches, and the part after it are separate runs
        Lane lane;
        for (auto& e : entries)
            if (e.pos.path == path && e.pos.row == 1)
            {
                lane.from = lane.active ? jmin (lane.from, e.pos.col) : e.pos.col;
                lane.to   = lane.active ? jmax (lane.to, e.pos.col) : e.pos.col;
                lane.active = true;
            }

        struct Run { int row, from, to; };
        std::vector<Run> runs;
        if (lane.active)
            runs = { { 0, 0, lane.from - 1 }, { 0, lane.from, lane.to }, { 1, lane.from, lane.to }, { 0, lane.to + 1, numCols - 1 } };
        else
            runs = { { 0, 0, numCols - 1 } };

        for (auto& run : runs)
        {
            std::vector<size_t> order;
            for (int c = run.from; c <= run.to; ++c)
                for (size_t i = 0; i < entries.size(); ++i)
                    if (entries[i].pos == CellPos { path, run.row, c })
                        order.push_back (i);

            std::vector<size_t> group;
            int lastRank = -1;

            for (auto i : order)
            {
                std::optional<int> rank;
                if (! group.empty())
                    rank = canFollow (group.back(), i, lastRank);

                if (rank)
                {
                    group.push_back (i);
                    lastRank = *rank;
                    continue;
                }

                if (! group.empty())
                    groups.push_back (group);

                group = { i };
                auto* m = entries[i].model;
                lastRank = m != nullptr && entries[i].usable ? NdspModel::signalRank (*m, *entries[i].spec) : -1;
            }

            if (! group.empty())
                groups.push_back (group);
        }
    }

    return groups;
}

bool ChainEngine::joinsGroup (const ModuleSpec& spec, CellPos pos) const
{
    if (! shareInstances || spec.isNative())
        return false;

    auto entries = shareEntries (blocks, pos);   // the block in the cell is replaced by the new one
    XmlElement* model = nullptr;
    bool neighbourHasInstance = false;

    for (auto& e : entries)
        if (e.usable && e.model != nullptr && e.spec->plugin.fileOrIdentifier == spec.plugin.fileOrIdentifier)
            model = e.model;

    if (model == nullptr || defaultStates.find (pluginKey (spec)) == defaultStates.end())
        return false;

    ShareEntry n;
    n.pos = pos;
    n.spec = &spec;
    n.model = model;
    n.usable = true;
    entries.push_back (n);
    const size_t self = entries.size() - 1;

    for (auto& g : shareGroups (entries))
        if (std::find (g.begin(), g.end(), self) != g.end())
        {
            for (auto i : g)
                if (i != self)
                    for (auto& b : blocks)
                        if (b.pos == entries[i].pos && b.proc->hasOwnInstance())
                            neighbourHasInstance = true;
            return g.size() > 1 && neighbourHasInstance;
        }

    return false;
}

std::vector<ChainEngine::ShareEntry> ChainEngine::shareEntries (const std::vector<Block>& set, std::optional<CellPos> skip) const
{
    std::vector<ShareEntry> entries;

    for (auto& b : set)
    {
        if (skip && b.pos == *skip)
            continue;

        ShareEntry e;
        e.pos = b.pos;
        e.spec = &b.proc->getSpec();
        e.inDb = b.proc->getInputGainDb();
        e.outDb = b.proc->getOutputGainDb();
        e.model = b.proc->getModel();
        // a guest from an imported preset has no state of its own until it joins: it still counts
        e.usable = ! b.proc->isPlaceholder() && ! e.spec->isNative() && (e.model != nullptr || b.proc->isGuest());
        entries.push_back (e);
    }

    // any state of the same plugin tells the plugin's order
    for (auto& e : entries)
        if (e.usable && e.model == nullptr)
            for (auto& o : entries)
                if (o.model != nullptr && o.spec->plugin.fileOrIdentifier == e.spec->plugin.fileOrIdentifier)
                    e.model = o.model;

    for (auto& e : entries)
        if (e.model == nullptr)
            e.usable = false;

    return entries;
}

void ChainEngine::markGuests (std::vector<LoadItem>& items)
{
    if (! shareInstances || items.size() < 2)
        return;

    // the items' own states tell the plugin's internal order (imported presets: the plugin's default state)
    std::vector<std::unique_ptr<XmlElement>> models;
    std::vector<ShareEntry> entries;

    for (auto& item : items)
    {
        std::unique_ptr<XmlElement> m;
        if (auto d = NdspModel::decode (item.state))
            m = std::move (d->model);
        else if (auto it = defaultStates.find (pluginKey (item.spec)); it != defaultStates.end())
            if (auto dd = NdspModel::decode (it->second))
                m = std::move (dd->model);

        ShareEntry e;
        e.pos = item.pos;
        e.spec = &item.spec;
        e.inDb = item.inDb;
        e.outDb = item.outDb;
        e.model = m.get();
        e.usable = m != nullptr && ! item.spec.isNative();
        entries.push_back (e);
        models.push_back (std::move (m));
    }

    for (auto& e : entries)
        if (e.model == nullptr && ! e.spec->isNative())
            for (auto& o : entries)
                if (o.model != nullptr && o.spec->plugin.fileOrIdentifier == e.spec->plugin.fileOrIdentifier)
                {
                    e.model = o.model;
                    e.usable = true;
                }

    for (auto& g : shareGroups (entries))
        for (size_t k = 1; k < g.size(); ++k)
            items[g[k]].guest = true;   // the first block of the run loads the instance
}

void ChainEngine::replaceProc (Block& b, Block replacement)
{
    Block old = b;
    b.proc = replacement.proc;
    b.node = replacement.node;

    if (onSlotReplaced)
        onSlotReplaced (old.proc, b.proc);
    else if (onSlotAboutToBeRemoved)
        onSlotAboutToBeRemoved (old.proc);
    if (lastAdded == old.proc)
        lastAdded = b.proc;

    unlink (old.proc);
    old.id = 0;

    if (old.proc->hasOwnInstance())
        parkSpare (old);
    else
        graph.removeNode (old.node->nodeID, UpdateKind::async);
}

void ChainEngine::regroup()
{
    if (loadingPreset)
        return;   // finishLoad groups the whole preset at once

    regroupPending = false;

    const auto entries = shareEntries (blocks, {});

    // 1) who should share with whom, and which member owns the instance
    std::map<int, int> wantHost;     // block id -> host block id (a host maps to itself)
    std::vector<int> needInstance;   // guests that must get an instance of their own

    for (auto& g : shareGroups (entries))
    {
        if (g.size() < 2)
        {
            if (blocks[g[0]].proc->isGuest())
                needInstance.push_back (blocks[g[0]].id);
            continue;
        }

        const Block* host = nullptr;
        for (auto i : g)   // keep a host that already serves this group (no state reshuffle)
            if (! blocks[i].proc->getGuests().empty())
                for (auto j : g)
                    if (blocks[j].proc->getHost() == blocks[i].proc)
                        host = &blocks[i];

        for (auto i : g)
            if (host == nullptr && blocks[i].proc->hasOwnInstance())
                host = &blocks[i];

        if (host == nullptr)
        {
            needInstance.push_back (blocks[g[0]].id);   // the others join it once it has loaded
            continue;
        }

        for (auto i : g)
            wantHost[blocks[i].id] = host->id;
    }

    auto procOf = [this] (int id) -> SlotProcessor* { return byId (id); };

    // 2) links that are no longer wanted
    for (auto& b : blocks)
        if (b.proc->isGuest() && b.proc->getHost() != nullptr)
        {
            auto it = wantHost.find (b.id);
            if (it == wantHost.end() || procOf (it->second) != b.proc->getHost())
                b.proc->getHost()->detachGuest (*b.proc);
        }

    // 3) blocks that should be guests but own an instance: the instance becomes a spare
    for (auto& b : blocks)
    {
        auto it = wantHost.find (b.id);
        if (it == wantHost.end() || it->second == b.id || ! b.proc->hasOwnInstance())
            continue;

        const auto guests = b.proc->getGuests();
        for (auto* g : guests)
            b.proc->detachGuest (*g, false);

        const bool on = b.proc->isEngaged();
        auto guest = SlotProcessor::makeGuest (b.proc->getSpec(), b.proc->getStateSnapshot());
        guest->isolateModule (on);
        guest->setInputGainDb (b.proc->getInputGainDb());
        guest->setOutputGainDb (b.proc->getOutputGainDb());

        Block nb;
        nb.proc = guest.get();
        nb.node = graph.addNode (std::move (guest), {}, UpdateKind::async);
        Logger::writeToLog ("Shared instance: " + b.spec().title() + " joins " + procOf (it->second)->getSpec().title()
                            + " (" + b.spec().sourceName() + ")");
        replaceProc (b, nb);
    }

    // 4) new links
    for (auto& [id, hostId] : wantHost)
        if (id != hostId)
            if (auto* g = procOf (id); g != nullptr && g->isGuest() && g->getHost() == nullptr)
                if (auto* h = procOf (hostId); h != nullptr && h->hasOwnInstance())
                    h->attachGuest (*g);

    // 5) guests left without an instance get one
    for (auto id : needInstance)
        promote (id);
}

void ChainEngine::promote (int id)
{
    auto* p = byId (id);
    if (p == nullptr || ! p->isGuest() || p->getHost() != nullptr || promoting.count (id) > 0)
        return;

    const Block* b = nullptr;
    for (auto& x : blocks)
        if (x.id == id)
            b = &x;

    LoadItem item;
    item.spec = p->getSpec();
    item.state = p->getStateSnapshot();
    item.id = id;
    item.pos = b->pos;
    item.inDb = p->getInputGainDb();
    item.outDb = p->getOutputGainDb();
    const bool on = p->isModuleOn();

    promoting.insert (id);
    Logger::writeToLog ("Shared instance: " + item.spec.title() + " (" + item.spec.sourceName() + ") gets its own instance");

    const int gen = generation;
    createModule (item, [this, gen, id, on] (Block nb)
    {
        promoting.erase (id);

        Block* cur = nullptr;
        for (auto& x : blocks)
            if (x.id == id)
                cur = &x;

        if (gen != generation || cur == nullptr || ! cur->proc->isGuest() || cur->proc->getHost() != nullptr)
        {
            nb.id = 0;
            parkSpare (nb);
            return;
        }

        if (nb.proc->getModel() != nullptr)
            nb.proc->isolateModule (on);

        replaceProc (*cur, nb);
        structureChanged();
    });
}

//==============================================================================
// Gapless preset changes

void ChainEngine::startCrossfade()
{
    const auto oldSide = (size_t) outSide;
    // the outgoing preset's own tail setting wins over the app's: 0 cuts its tails, n lets them ring for at most n s
    const bool spill = spillover && ! outgoing.empty() && outgoingSpill != 0;
    spilling = spill;
    spillMaxTicks = outgoingSpill > 0 ? outgoingSpill * 10 : maxSpillSeconds * 10;

    for (int p = 0; p < numPaths; ++p)
    {
        fades[(size_t) liveSide][(size_t) p]->setMuted (false);
        feeds[(size_t) liveSide][(size_t) p]->setMuted (false);

        if (spill)
            feeds[oldSide][(size_t) p]->setMuted (true);    // the old preset stops hearing the guitar, its tails go on
        else
            fades[oldSide][(size_t) p]->setMuted (true);
    }

    if (spill)
    {
        for (int p = 0; p < numPaths; ++p)
            for (int c = 0; c < 2; ++c)
                fades[oldSide][(size_t) p]->takePeak (c);
        watchSpillover (generation, 0, 0);
        return;
    }

    // once the old preset has faded out (30 ms ramp + a few audio blocks), its instances become spares
    WeakReference<ChainEngine> weak (this);
    const int gen = generation;
    Timer::callAfterDelay (150, [weak, gen]
    {
        if (auto* self = weak.get(); self != nullptr && self->generation == gen)
            self->releaseOutgoing();
    });
}

void ChainEngine::watchSpillover (int gen, int ticks, int quietTicks)
{
    // every 100 ms: once the old preset has been quiet (below -66 dB) for 400 ms, or after 10 s, fade it and let go
    WeakReference<ChainEngine> weak (this);
    Timer::callAfterDelay (100, [weak, gen, ticks, quietTicks]
    {
        auto* self = weak.get();
        if (self == nullptr || self->generation != gen || self->outgoing.empty())
            return;

        const auto oldSide = (size_t) self->outSide;
        float peak = 0.0f;
        for (int p = 0; p < numPaths; ++p)
            for (int c = 0; c < 2; ++c)
                peak = jmax (peak, self->fades[oldSide][(size_t) p]->takePeak (c));

        const int quiet = peak < 0.0005f ? quietTicks + 1 : 0;
        if (quiet < 4 && ticks < self->spillMaxTicks)
        {
            self->watchSpillover (gen, ticks + 1, quiet);
            return;
        }

        for (int p = 0; p < numPaths; ++p)
            self->fades[oldSide][(size_t) p]->setMuted (true);

        Timer::callAfterDelay (150, [weak, gen]
        {
            if (auto* s = weak.get(); s != nullptr && s->generation == gen)
                s->releaseOutgoing();
        });
    });
}

void ChainEngine::watchIsolation (SlotProcessor* p, int step, bool force)
{
    static constexpr int delays[] = { 500, 1000, 2500 };   // 0.5 s, 1.5 s and 4 s after loading
    if (step >= (int) std::size (delays))
        return;

    WeakReference<ChainEngine> weak (this);
    Timer::callAfterDelay (delays[step], [weak, p, step, force]
    {
        auto* self = weak.get();
        if (self == nullptr || ! self->contains (p))
            return;   // engine gone, or the block was removed / another preset loaded

        // applied again even when the state looks right: a plugin that has just started can report the state it
        // was given while still playing its own default preset
        if (p->reisolateIfDrifted())
            Logger::writeToLog (p->getSpec().plugin.name + " switched its own sections on after loading - isolated "
                                + p->getSpec().title() + " again");
        else if (force)
        {
            p->reisolate();
            if (step == 0)
                Logger::writeToLog ("Isolation re-applied to the new " + p->getSpec().title() + " block (" + p->getSpec().sourceName() + ")");
        }

        self->watchIsolation (p, step + 1, force);
    });
}

void ChainEngine::watchTail (int id, int ticks, int quietTicks)
{
    // like the outgoing preset's spillover: released once quiet for 400 ms, or after 10 s
    WeakReference<ChainEngine> weak (this);
    Timer::callAfterDelay (100, [weak, id, ticks, quietTicks]
    {
        auto* self = weak.get();
        if (self == nullptr)
            return;
        auto it = std::find_if (self->tails.begin(), self->tails.end(), [id] (const Tail& t) { return t.id == id; });
        if (it == self->tails.end())
            return;

        float peak = 0.0f;
        for (int p = 0; p < numPaths; ++p)
            for (int c = 0; c < 2; ++c)
                peak = jmax (peak, self->fades[(size_t) it->side][(size_t) p]->takePeak (c));

        const int quiet = peak < 0.0005f ? quietTicks + 1 : 0;
        if (quiet < 4 && ticks < 100)
        {
            self->watchTail (id, ticks + 1, quiet);
            return;
        }

        for (int p = 0; p < numPaths; ++p)
            self->fades[(size_t) it->side][(size_t) p]->setMuted (true);
        Timer::callAfterDelay (150, [weak, id] { if (auto* s = weak.get()) s->releaseTail (id); });
    });
}

void ChainEngine::releaseTail (int id)
{
    auto it = std::find_if (tails.begin(), tails.end(), [id] (const Tail& t) { return t.id == id; });
    if (it == tails.end())
        return;

    auto old = std::move (it->blocks);
    const int side = it->side;
    tails.erase (it);

    for (int p = 0; p < numPaths; ++p)
        fades[(size_t) side][(size_t) p]->setMuted (true);
    for (auto& b : old)
        unlink (b.proc);
    for (auto& b : old)
        parkSpare (b);

    rebuildConnections();
    trimSpares();
}

void ChainEngine::releaseOutgoing()
{
    spilling = false;
    if (outgoing.empty())
        return;

    auto old = std::move (outgoing);
    outgoing.clear();

    // break the groups first: parking a host would otherwise leave its guests pointing at a spare
    for (auto& b : old)
        unlink (b.proc);
    for (auto& b : old)
        parkSpare (b);

    rebuildConnections();
    trimSpares();
}

void ChainEngine::prepareInstancesFor (const std::vector<std::unique_ptr<XmlElement>>& chains)
{
    toPrepare.clear();
    for (auto& xml : chains)
        if (xml != nullptr)
        {
            auto items = itemsFromXml (*xml, true);
            markGuests (items);
            toPrepare.push_back (std::move (items));
        }

    // spares needed to have every one of these presets ready at the same time: per plugin, the most any of them uses
    std::map<String, int> most;
    for (auto& items : toPrepare)
    {
        std::map<String, int> need;
        for (auto& item : items)
            if (! item.guest)
                ++need[pluginKey (item.spec)];
        for (auto& [key, n] : need)
            most[key] = jmax (most[key], n);
    }
    preparedNeed = 0;
    for (auto& [key, n] : most)
        preparedNeed += n;

    if (gig.empty())
        prepareFailed.clear();   // else not on stage: every try holds up the footswitches

    if (! preparing)
        prepareNext();
}

void ChainEngine::prepareGig (const std::vector<std::unique_ptr<XmlElement>>& chains)
{
    gig.clear();
    prepareFailed.clear();

    // per plugin, what the two presets that use most of it need: a gapless change has both loaded at once
    struct Top { int first = 0, second = 0; };
    std::map<String, Top> top;

    for (auto& xml : chains)
    {
        if (xml == nullptr)
            continue;

        auto items = itemsFromXml (*xml, true);
        markGuests (items);

        std::map<String, int> need;
        for (auto& item : items)
            if (! item.guest && ! item.spec.isNative() && ! pluginFileMissing (item.spec.plugin))
            {
                const auto key = pluginKey (item.spec);
                ++need[key];
                gig[key].spec = item.spec;
            }

        for (auto& [key, n] : need)
        {
            auto& t = top[key];
            if (n > t.first)        { t.second = t.first; t.first = n; }
            else if (n > t.second)  { t.second = n; }
        }
    }

    for (auto& [key, need] : gig)
        need.count = top[key].first + (gapless ? top[key].second : 0);

    if (! preparing)
        prepareNext();
}

ChainEngine::GigStatus ChainEngine::getGigStatus() const
{
    GigStatus s;
    bool waiting = false;
    for (auto& [key, need] : gig)
    {
        const int have = jmin (need.count, countInstances (key));
        s.needed += need.count;
        s.loaded += have;
        if (have < need.count)
        {
            if (prepareFailed.count (key) > 0)
                s.failed.addIfNotAlreadyThere (need.spec.plugin.name);
            else
                waiting = true;
        }
    }
    s.busy = waiting && (preparing || isLoading());
    return s;
}

StringArray ChainEngine::findMissing (const XmlElement& chain)
{
    StringArray out;
    for (auto& item : itemsFromXml (chain, true))
    {
        if (pluginFileMissing (item.spec.plugin))
            out.addIfNotAlreadyThere (item.spec.plugin.name + " is not installed");

        if (item.spec.isNative() && item.state.getSize() > 8)
            if (auto block = AudioProcessor::getXmlFromBinary (item.state.getData(), (int) item.state.getSize()))
                if (block->hasAttribute ("file"))
                {
                    const auto path = block->getStringAttribute ("file");
                    if (path.isEmpty())
                        out.addIfNotAlreadyThere (item.spec.title() + " has no file chosen");
                    else if (! File::isAbsolutePath (path) || ! File (path).existsAsFile())
                        out.addIfNotAlreadyThere ("file missing: " + path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false));
                }
    }
    return out;
}

void ChainEngine::prepareNext()
{
    preparing = false;
    if (toPrepare.empty() && warmPlugins.empty() && gig.empty())
        return;

    WeakReference<ChainEngine> weak (this);

    if (isLoading())
    {
        preparing = true;
        Timer::callAfterDelay (700, [weak] { if (auto* self = weak.get()) self->prepareNext(); });
        return;
    }

    // what the next preset needs per plugin vs. what it could get without loading
    std::map<String, int> available;
    for (auto& b : spares)
        ++available[pluginKey (b.proc->getSpec())];
    if (! gapless)   // without gapless, the playing preset's own instances are reused too
        for (auto& b : blocks)
            if (b.proc->hasOwnInstance())
                ++available[pluginKey (b.proc->getSpec())];

    std::optional<ModuleSpec> missing;

    // GET READY first
    for (auto& [key, need] : gig)
        if (prepareFailed.count (key) == 0 && isShortForGig (key))
        {
            missing = need.spec;
            break;
        }
    const bool forGig = missing.has_value();

    for (auto& items : toPrepare)
    {
        if (missing)
            break;
        std::map<String, int> need;
        for (auto& item : items)
            if (! item.guest && ! pluginFileMissing (item.spec.plugin) && prepareFailed.count (pluginKey (item.spec)) == 0)
                if (++need[pluginKey (item.spec)] > available[pluginKey (item.spec)] && ! missing)
                    missing = item.spec;
        if (missing)
            break;
    }

    // plugins kept warm: one spare of each, so no preset waits for a plugin's first instance
    if (! missing)
        for (auto& w : warmPlugins)
            if (available[pluginKey (w)] == 0 && ! pluginFileMissing (w.plugin) && prepareFailed.count (pluginKey (w)) == 0)
            {
                missing = w;
                break;
            }

    if (! missing || (! forGig && (int) spares.size() >= spareCap()))
    {
        toPrepare.clear();
        return;
    }

    double sr = 48000.0;
    int bs = 512;
    if (auto* dev = deviceManager.getCurrentAudioDevice())
    {
        sr = dev->getCurrentSampleRate();
        bs = dev->getCurrentBufferSizeSamples();
    }

    preparing = true;
    const auto spec = *missing;
    const auto t0 = Time::getMillisecondCounterHiRes();

    formatManager.createPluginInstanceAsync (spec.plugin, sr, bs,
        [weak, spec, t0] (std::unique_ptr<AudioPluginInstance> instance, const String& error)
    {
        auto* self = weak.get();
        if (self == nullptr)
            return;

        if (instance == nullptr)
        {
            Logger::writeToLog ("Could not prepare a spare " + spec.plugin.name + " instance: " + error);
            self->prepareFailed.insert (pluginKey (spec));
            self->toPrepare.clear();
            self->preparing = false;
            if (! self->gig.empty())
                self->prepareNext();   // the setlist's other plugins
            return;
        }

        if (self->defaultStates.find (pluginKey (spec)) == self->defaultStates.end())
        {
            MemoryBlock fresh;
            instance->getStateInformation (fresh);
            self->defaultStates[pluginKey (spec)] = fresh;
        }

        CrashHandler::reassert();

        auto proc = std::make_unique<SlotProcessor> (spec, std::move (instance), String(), MemoryBlock());
        Block b;
        b.proc = proc.get();
        b.node = self->graph.addNode (std::move (proc), {}, UpdateKind::async);
        self->parkSpare (b);

        Logger::writeToLog ("Prepared a spare " + spec.plugin.name + " instance for the next preset in "
                            + String (roundToInt (Time::getMillisecondCounterHiRes() - t0)) + " ms");

        Timer::callAfterDelay (200, [weak] { if (auto* s = weak.get()) s->prepareNext(); });
    });
}

//==============================================================================
// Cabs off (app-wide)

void ChainEngine::applyCabsOff()
{
    if (! cabsOff)
        return;

    for (auto& b : blocks)
        if (b.proc != nullptr && b.proc->getSpec().role == ModuleRole::cab && b.proc->isEngaged())
            b.proc->setEngaged (false, false);
}

void ChainEngine::setCabsOff (bool off)
{
    if (off == cabsOff)
        return;

    cabsOff = off;

    if (off)
    {
        applyCabsOff();
    }
    else
    {
        // back to what the current scene has (a cab the scene does not know is on)
        const auto& engaged = scenes[(size_t) currentScene].engaged;
        for (auto& b : blocks)
            if (b.proc != nullptr && b.proc->getSpec().role == ModuleRole::cab)
            {
                const auto it = engaged.find (b.id);
                const bool on = it == engaged.end() || it->second;
                if (on != b.proc->isEngaged())
                    b.proc->setEngaged (on, false);
            }
    }

    sendChangeMessage();
}
