#include "Plugin/PluginProcessor.h"
#include "Audio/Tempo.h"

namespace
{
    /** Shows the processor's app component; closing the editor keeps the app (and its state) alive. */
    class Editor final : public AudioProcessorEditor
    {
    public:
        explicit Editor (NeuralChainPlugin& p) : AudioProcessorEditor (p), plugin (p)
        {
            addAndMakeVisible (plugin.getApp());
            setResizable (true, true);
            setResizeLimits (600, 400, 3840, 2560);
            getConstrainer()->setFixedAspectRatio (1200.0 / 800.0);
            setSize (1200, 800);
        }

        ~Editor() override
        {
            removeChildComponent (&plugin.getApp());
        }

        void resized() override
        {
            plugin.getApp().setBounds (getLocalBounds());
        }

        void paint (Graphics& g) override
        {
            g.fillAll (Colours::black);
        }

    private:
        NeuralChainPlugin& plugin;
    };
}

NeuralChainPlugin::NeuralChainPlugin()
    : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", AudioChannelSet::stereo(), true))
{
    app = std::make_unique<MainComponent> (true);
    startTimer (2000);
}

NeuralChainPlugin::~NeuralChainPlugin()
{
    stopTimer();
    app = nullptr;
}

void NeuralChainPlugin::timerCallback()
{
    MemoryBlock block;
    if (auto state = app->createPluginState())
        copyXmlToBinary (*state, block);

    const ScopedLock sl (stateLock);
    cachedState = std::move (block);
}

bool NeuralChainPlugin::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    return out == AudioChannelSet::stereo() && (in == AudioChannelSet::stereo() || in == AudioChannelSet::mono());
}

void NeuralChainPlugin::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    auto& graph = app->getEngine().getGraph();
    graph.setPlayConfigDetails (2, 2, sampleRate, samplesPerBlock);
    graph.prepareToPlay (sampleRate, samplesPerBlock);
}

void NeuralChainPlugin::releaseResources()
{
    app->getEngine().getGraph().releaseResources();
}

void NeuralChainPlugin::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;

    // the DAW's tempo drives the plugins' tempo and the metronome
    if (auto* head = getPlayHead())
        if (auto pos = head->getPosition())
            if (auto bpm = pos->getBpm(); bpm && *bpm > 0.0)
                Tempo::get().setBpm (*bpm);

    // MIDI from the track: footswitches, program changes, expression pedals
    for (const auto meta : midi)
        app->getFoot().handleHostMidi (meta.getMessage());

    // a mono track: the guitar on both channels
    if (getTotalNumInputChannels() == 1 && buffer.getNumChannels() > 1)
        buffer.copyFrom (1, 0, buffer, 0, 0, buffer.getNumSamples());

    MidiBuffer none;
    app->getEngine().getGraph().processBlock (buffer, none);
    midi.clear();
}

AudioProcessorEditor* NeuralChainPlugin::createEditor()
{
    return new Editor (*this);
}

void NeuralChainPlugin::getStateInformation (MemoryBlock& dest)
{
    // most hosts ask on the message thread: fresh state; otherwise the copy from at most 2 s ago
    if (MessageManager::getInstance()->isThisTheMessageThread())
    {
        timerCallback();
    }

    const ScopedLock sl (stateLock);
    dest = cachedState;
}

void NeuralChainPlugin::setStateInformation (const void* data, int size)
{
    std::shared_ptr<XmlElement> state (getXmlFromBinary (data, size).release());
    if (state == nullptr)
        return;

    auto restore = [this, state] { app->restorePluginState (*state); };
    if (MessageManager::getInstance()->isThisTheMessageThread())
        restore();
    else
        MessageManager::callAsync (restore);
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NeuralChainPlugin();
}
