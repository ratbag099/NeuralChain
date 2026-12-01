#include "Audio/ChainEngine.h"
#include "Settings/CrashHandler.h"

using UpdateKind = AudioProcessorGraph::UpdateKind;

ChainEngine::ChainEngine (AudioPluginFormatManager& fm, AudioDeviceManager& dm)
    : formatManager (fm), deviceManager (dm)
{
    ioInNode  = graph.addNode (std::make_unique<AudioProcessorGraph::AudioGraphIOProcessor> (AudioProcessorGraph::AudioGraphIOProcessor::audioInputNode));
    ioOutNode = graph.addNode (std::make_unique<AudioProcessorGraph::AudioGraphIOProcessor> (AudioProcessorGraph::AudioGraphIOProcessor::audioOutputNode));

    auto in = std::make_unique<StageProcessor> (StageProcessor::Kind::input);
    auto master = std::make_unique<StageProcessor> (StageProcessor::Kind::master);
    inputProc = in.get();
    masterProc = master.get();
    inputNode = graph.addNode (std::move (in));
    masterNode = graph.addNode (std::move (master));

    rebuildConnections();

    player.setProcessor (&graph);
    deviceManager.addAudioCallback (&player);
}

ChainEngine::~ChainEngine()
{
    ++generation;
    deviceManager.removeAudioCallback (&player);
    player.setProcessor (nullptr);
    slotNodes.clear();
    graph.clear();
}

SlotProcessor* ChainEngine::getSlot (int index) const
{
    if (! isPositiveAndBelow (index, (int) slotNodes.size()))
        return nullptr;

    return dynamic_cast<SlotProcessor*> (slotNodes[(size_t) index]->getProcessor());
}

int ChainEngine::indexOfSlot (const SlotProcessor* s) const
{
    for (int i = 0; i < getNumSlots(); ++i)
        if (getSlot (i) == s)
            return i;

    return -1;
}

double ChainEngine::getSampleRate() const
{
    if (auto* dev = deviceManager.getCurrentAudioDevice())
        return dev->getCurrentSampleRate();
    return 48000.0;
}

int ChainEngine::getTotalLatencySamples() const
{
    int total = 0;
    for (int i = 0; i < getNumSlots(); ++i)
        if (auto* s = getSlot (i))
            total += s->getLatencySamples();
    return total;
}

float ChainEngine::getTotalPluginCpu() const
{
    float total = 0.0f;
    for (int i = 0; i < getNumSlots(); ++i)
        if (auto* s = getSlot (i))
            total += s->getCpuLoad();
    return total;
}

void ChainEngine::notify (const String& message)
{
    Logger::writeToLog (message);
    if (onMessage)
        onMessage (message);
}

// ---------------------------------------------------------------------------------------------
// Graph wiring

void ChainEngine::rebuildConnections()
{
    for (auto& c : graph.getConnections())
        graph.removeConnection (c, UpdateKind::async);

    std::vector<Node::Ptr> order;
    order.push_back (ioInNode);
    order.push_back (inputNode);
    for (auto& s : slotNodes)
        order.push_back (s);
    order.push_back (masterNode);
    order.push_back (ioOutNode);

    for (size_t i = 0; i + 1 < order.size(); ++i)
        for (int ch = 0; ch < 2; ++ch)
            graph.addConnection ({ { order[i]->nodeID, ch }, { order[i + 1]->nodeID, ch } }, UpdateKind::async);
}

void ChainEngine::insertSlot (std::unique_ptr<SlotProcessor> proc, int index)
{
    if (index < 0 || index > (int) slotNodes.size())
        index = (int) slotNodes.size();

    auto node = graph.addNode (std::move (proc), {}, UpdateKind::async);
    slotNodes.insert (slotNodes.begin() + index, node);
    lastInsertedIndex = index;

    rebuildConnections();
    sendChangeMessage();
}

// ---------------------------------------------------------------------------------------------
// Plugin creation

bool ChainEngine::looksLikeLicenseProblem (const String& text)
{
    return text.containsIgnoreCase ("licen") || text.containsIgnoreCase ("authori")
        || text.containsIgnoreCase ("activat") || text.containsIgnoreCase ("serial");
}

void ChainEngine::createInstance (const PluginDescription& d, CreationCallback cb)
{
    double sr = 48000.0;
    int bs = 512;

    if (auto* dev = deviceManager.getCurrentAudioDevice())
    {
        sr = dev->getCurrentSampleRate();
        bs = dev->getCurrentBufferSizeSamples();
    }

    WeakReference<ChainEngine> weakThis (this);

    formatManager.createPluginInstanceAsync (d, sr, bs,
        [weakThis, cb = std::move (cb)] (std::unique_ptr<AudioPluginInstance> instance, const String& err) mutable
        {
            if (weakThis != nullptr)
                cb (std::move (instance), err);
            // else: the engine is gone; 'instance' is simply destroyed here
        });
}

void ChainEngine::instantiateSlot (SlotSpec spec, int insertIndex, std::function<void()> done)
{
    const int gen = generation;
    const auto desc = spec.desc;

    auto finish = [this, gen, spec, insertIndex, done = std::move (done)]
                  (std::unique_ptr<AudioPluginInstance> instance, const String& err) mutable
    {
        if (gen != generation)
            return;   // the chain was cleared / replaced while this plugin was loading

        std::unique_ptr<SlotProcessor> proc;

        if (instance != nullptr)
        {
            if (spec.state.getSize() > 0)
                instance->setStateInformation (spec.state.getData(), (int) spec.state.getSize());

            proc = std::make_unique<SlotProcessor> (spec.desc, std::move (instance), String(), MemoryBlock());

            if (spec.hasKnobs)
                proc->restoreCardParams (spec.knobs);
            else
                proc->autoPickCardParams();

            // Some plugins install their own process-wide crash filter while loading: take it back.
            if (CrashHandler::reassert())
                Logger::writeToLog (spec.desc.name + " replaced the crash filter while loading - restored ours");

            Logger::writeToLog ("Loaded plugin: " + spec.desc.name + " (" + spec.desc.manufacturerName + ") "
                                + spec.desc.fileOrIdentifier);
        }
        else
        {
            String text = err.isNotEmpty() ? err : String ("Plugin could not be loaded");
            if (looksLikeLicenseProblem (text))
                text = "License / authorization problem: " + text;

            notify (spec.desc.name + ": " + text);
            proc = std::make_unique<SlotProcessor> (spec.desc, nullptr, text, spec.state);
            proc->setPendingKnobs (spec.knobs);
        }

        proc->setBypassed (spec.bypass);
        proc->setInputGainDb (spec.inDb);
        proc->setOutputGainDb (spec.outDb);
        insertSlot (std::move (proc), insertIndex);

        if (done)
            done();
    };

    // A saved chain can reference a plugin that has since been uninstalled: keep a placeholder.
    if (File::isAbsolutePath (desc.fileOrIdentifier) && ! File (desc.fileOrIdentifier).exists())
    {
        finish (nullptr, "Plugin not found: " + desc.fileOrIdentifier);
        return;
    }

    createInstance (desc, std::move (finish));
}

void ChainEngine::addPlugin (const PluginDescription& d, int insertIndex)
{
    SlotSpec spec;
    spec.desc = d;
    instantiateSlot (std::move (spec), insertIndex, {});
}

// ---------------------------------------------------------------------------------------------
// Editing

void ChainEngine::removeSlot (int index)
{
    if (! isPositiveAndBelow (index, (int) slotNodes.size()))
        return;

    if (onSlotAboutToBeRemoved)
        onSlotAboutToBeRemoved (getSlot (index));

    graph.removeNode (slotNodes[(size_t) index]->nodeID, UpdateKind::async);
    slotNodes.erase (slotNodes.begin() + index);

    rebuildConnections();
    sendChangeMessage();
}

void ChainEngine::moveSlot (int from, int to)
{
    const int n = (int) slotNodes.size();
    if (from == to || ! isPositiveAndBelow (from, n) || ! isPositiveAndBelow (to, n))
        return;

    auto node = slotNodes[(size_t) from];
    slotNodes.erase (slotNodes.begin() + from);
    slotNodes.insert (slotNodes.begin() + to, node);
    lastInsertedIndex = to;

    rebuildConnections();
    sendChangeMessage();
}

void ChainEngine::duplicateSlot (int index)
{
    auto* s = getSlot (index);
    if (s == nullptr)
        return;

    if (auto xml = s->createXml())
        if (auto spec = parseSlot (*xml))
            instantiateSlot (*spec, index + 1, {});
}

void ChainEngine::clearChain()
{
    ++generation;
    loading = false;

    while (! slotNodes.empty())
        removeSlot ((int) slotNodes.size() - 1);

    sendChangeMessage();
}

// ---------------------------------------------------------------------------------------------
// Persistence

std::optional<ChainEngine::SlotSpec> ChainEngine::parseSlot (const XmlElement& e)
{
    SlotSpec spec;

    auto* descXml = e.getChildByName ("PLUGIN");
    if (descXml == nullptr || ! spec.desc.loadFromXml (*descXml))
        return std::nullopt;

    spec.bypass = e.getBoolAttribute ("bypass", false);
    spec.inDb = (float) e.getDoubleAttribute ("inGainDb", 0.0);
    spec.outDb = (float) e.getDoubleAttribute ("outGainDb", 0.0);
    spec.state.fromBase64Encoding (e.getStringAttribute ("state"));

    if (auto* knobs = e.getChildByName ("Knobs"))
    {
        spec.hasKnobs = true;
        for (auto* k : knobs->getChildWithTagNameIterator ("Knob"))
            spec.knobs.emplace_back (k->getIntAttribute ("index", -1), k->getStringAttribute ("name"));
    }

    return spec;
}

std::unique_ptr<XmlElement> ChainEngine::createXml() const
{
    auto xml = std::make_unique<XmlElement> ("NeuralChain");
    xml->setAttribute ("version", 1);
    xml->setAttribute ("inputGainDb", (double) inputProc->getGainDb());
    xml->setAttribute ("inputMode", inputProc->getInputMode());
    xml->setAttribute ("masterGainDb", (double) masterProc->getGainDb());

    for (int i = 0; i < getNumSlots(); ++i)
        if (auto* s = getSlot (i))
            xml->addChildElement (s->createXml().release());

    return xml;
}

void ChainEngine::loadFromXml (const XmlElement& xml)
{
    clearChain();

    inputProc->setGainDb ((float) xml.getDoubleAttribute ("inputGainDb", 0.0));
    inputProc->setInputMode (xml.getIntAttribute ("inputMode", StageProcessor::stereo));
    masterProc->setGainDb ((float) xml.getDoubleAttribute ("masterGainDb", 0.0));

    auto job = std::make_shared<LoadJob>();
    for (auto* e : xml.getChildWithTagNameIterator ("Slot"))
        if (auto spec = parseSlot (*e))
            job->specs.push_back (std::move (*spec));

    loading = ! job->specs.empty();
    sendChangeMessage();
    loadNext (job);
}

// Plugins are created one after another so the saved order is preserved.
void ChainEngine::loadNext (std::shared_ptr<LoadJob> job)
{
    if (job->next >= job->specs.size())
    {
        loading = false;
        sendChangeMessage();
        return;
    }

    auto spec = job->specs[job->next++];
    instantiateSlot (std::move (spec), -1, [this, job] { loadNext (job); });
}
