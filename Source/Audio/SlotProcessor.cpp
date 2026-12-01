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
    return xml;
}
