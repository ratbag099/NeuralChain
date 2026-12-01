#include "Audio/SlotProcessor.h"

SlotProcessor::SlotProcessor (const PluginDescription& d,
                              std::unique_ptr<AudioPluginInstance> pluginInstance,
                              const String& errorText,
                              MemoryBlock savedState)
    : AudioProcessor (BusesProperties().withInput ("In", AudioChannelSet::stereo(), true)
                                       .withOutput ("Out", AudioChannelSet::stereo(), true)),
      desc (d),
      inner (std::move (pluginInstance)),
      error (errorText),
      pendingState (std::move (savedState))
{
}

bool SlotProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainInputChannelSet() == AudioChannelSet::stereo()
        && l.getMainOutputChannelSet() == AudioChannelSet::stereo();
}

void SlotProcessor::prepareToPlay (double sampleRate, int blockSize)
{
    lastIn = lastOut = 1.0f;

    if (inner != nullptr)
    {
        // Ask the plugin for stereo in/out; if it refuses we keep its native layout and bridge it in processBlock.
        auto layout = inner->getBusesLayout();
        if (inner->getBusCount (true) > 0)   layout.getMainInputChannelSet()  = AudioChannelSet::stereo();
        if (inner->getBusCount (false) > 0)  layout.getMainOutputChannelSet() = AudioChannelSet::stereo();
        if (! inner->setBusesLayout (layout))
            Logger::writeToLog (desc.name + ": plugin does not accept a stereo layout, using its native layout");

        inner->setRateAndBufferSizeDetails (sampleRate, blockSize);
        inner->prepareToPlay (sampleRate, blockSize);

        innerChannels = jmax (1, inner->getTotalNumInputChannels(), inner->getTotalNumOutputChannels());
        setLatencySamples (inner->getLatencySamples());
    }
    else
    {
        innerChannels = 2;
        setLatencySamples (0);
    }

    scratch.setSize (jmax (2, innerChannels), blockSize, false, true, true);
}

void SlotProcessor::releaseResources()
{
    if (inner != nullptr)
        inner->releaseResources();
}

double SlotProcessor::getTailLengthSeconds() const
{
    return inner != nullptr ? inner->getTailLengthSeconds() : 0.0;
}

void SlotProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();

    const float gIn = Decibels::decibelsToGain (inGainDb.load());
    buffer.applyGainRamp (0, n, lastIn, gIn);
    lastIn = gIn;

    if (inner != nullptr && ! bypassed.load())
    {
        const auto t0 = Time::getHighResolutionTicks();

        if (innerChannels == buffer.getNumChannels())
        {
            inner->processBlock (buffer, midi);
        }
        else
        {
            // Bridge a plugin whose layout differs from our stereo bus (e.g. mono in / stereo out).
            const int numIn = buffer.getNumChannels();
            scratch.setSize (jmax (2, innerChannels), n, false, false, true);
            scratch.clear();

            for (int c = 0; c < jmin (numIn, innerChannels); ++c)
                scratch.copyFrom (c, 0, buffer, c, 0, n);

            AudioBuffer<float> view (scratch.getArrayOfWritePointers(), innerChannels, n);
            inner->processBlock (view, midi);

            for (int c = 0; c < numIn; ++c)
                buffer.copyFrom (c, 0, scratch, jmin (c, innerChannels - 1), 0, n);
        }

        const double elapsed = Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - t0);
        const double budget = (double) n / jmax (1.0, getSampleRate());
        const float load = (float) (elapsed / budget);
        cpuLoad.store (cpuLoad.load() * 0.9f + load * 0.1f);
    }
    else
    {
        cpuLoad.store (cpuLoad.load() * 0.9f);
    }

    const float gOut = Decibels::decibelsToGain (outGainDb.load());
    buffer.applyGainRamp (0, n, lastOut, gOut);
    lastOut = gOut;

    for (int c = 0; c < jmin (2, buffer.getNumChannels()); ++c)
    {
        const float m = buffer.getMagnitude (c, 0, n);
        if (m > outPeaks[(size_t) c].load())
            outPeaks[(size_t) c].store (m);
    }
}

//==============================================================================
void SlotProcessor::setCardParams (std::vector<int> indices)
{
    if ((int) indices.size() > maxCardParams)
        indices.resize ((size_t) maxCardParams);

    cardParams = std::move (indices);
}

void SlotProcessor::restoreCardParams (const std::vector<KnobRef>& saved)
{
    cardParams.clear();
    if (inner == nullptr)
        return;

    const auto& params = inner->getParameters();

    for (auto& [index, name] : saved)
    {
        int found = -1;

        if (isPositiveAndBelow (index, params.size()) && params[index]->getName (64) == name)
        {
            found = index;
        }
        else
        {
            for (int i = 0; i < params.size(); ++i)
                if (params[i]->getName (64) == name) { found = i; break; }
        }

        if (found >= 0 && std::find (cardParams.begin(), cardParams.end(), found) == cardParams.end())
            cardParams.push_back (found);
    }

    if ((int) cardParams.size() > maxCardParams)
        cardParams.resize ((size_t) maxCardParams);
}

void SlotProcessor::autoPickCardParams()
{
    cardParams.clear();
    if (inner == nullptr)
        return;

    static const char* const priority[] = {
        "gain", "drive", "volume", "level", "master", "output", "bass", "low", "mid", "treble", "high",
        "presence", "resonance", "depth", "tone", "mix", "reverb", "delay", "feedback", "time", "rate",
        "threshold", "ratio", "attack", "release", "input", "gate", "cab", "mic", "position" };

    struct Candidate { int index; int score; };
    std::vector<Candidate> candidates;

    const auto& params = inner->getParameters();

    for (int i = 0; i < params.size(); ++i)
    {
        auto* p = params[i];
        if (! p->isAutomatable() || p->isMetaParameter())
            continue;

        const auto name = p->getName (64);
        if (name.containsIgnoreCase ("bypass") || name.containsIgnoreCase ("midi") || name.containsIgnoreCase ("program"))
            continue;

        int score = 1000 + i;
        for (int k = 0; k < (int) std::size (priority); ++k)
            if (name.containsIgnoreCase (priority[k])) { score = k; break; }

        candidates.push_back ({ i, score });
    }

    std::stable_sort (candidates.begin(), candidates.end(),
                      [] (const Candidate& a, const Candidate& b) { return a.score < b.score; });

    const size_t count = std::min<size_t> (8, candidates.size());
    for (size_t i = 0; i < count; ++i)
        cardParams.push_back (candidates[i].index);

    std::sort (cardParams.begin(), cardParams.end());   // keep the plugin's own order on the card
}

std::unique_ptr<XmlElement> SlotProcessor::createXml() const
{
    auto xml = std::make_unique<XmlElement> ("Slot");

    if (auto d = desc.createXml())
        xml->addChildElement (d.release());

    xml->setAttribute ("bypass", (int) isBypassed());
    xml->setAttribute ("inGainDb", (double) getInputGainDb());
    xml->setAttribute ("outGainDb", (double) getOutputGainDb());

    MemoryBlock state;
    if (inner != nullptr)
        inner->getStateInformation (state);
    else
        state = pendingState;

    xml->setAttribute ("state", state.toBase64Encoding());

    auto* knobs = xml->createNewChildElement ("Knobs");

    if (inner != nullptr)
    {
        const auto& params = inner->getParameters();

        for (int index : cardParams)
            if (isPositiveAndBelow (index, params.size()))
            {
                auto* k = knobs->createNewChildElement ("Knob");
                k->setAttribute ("index", index);
                k->setAttribute ("name", params[index]->getName (64));
            }
    }
    else
    {
        for (auto& [index, name] : pendingKnobs)
        {
            auto* k = knobs->createNewChildElement ("Knob");
            k->setAttribute ("index", index);
            k->setAttribute ("name", name);
        }
    }

    return xml;
}
