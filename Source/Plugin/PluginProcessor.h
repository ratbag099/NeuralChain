#pragma once
#include "Common.h"
#include "UI/MainComponent.h"

/** NeuralChain as a VST3 plugin for DAWs.

    The whole app (engine, presets, foot controller, screens) lives in a MainComponent in plugin mode, owned by the
    processor so it survives closing the editor. The DAW's audio runs through the engine's graph; MIDI from the track
    goes to the foot controller (Live Logic switches, program changes, expression pedals, MIDI clock is replaced by the
    DAW's tempo). The chain is saved in the DAW project.

    Limits: the plugin list comes from the NeuralChain app (it scans; a DAW plugin cannot), and the metronome, looper,
    recorder and tuner are shared by all NeuralChain instances in one DAW (one per project works best). */
class NeuralChainPlugin final : public AudioProcessor,
                                private Timer
{
public:
    NeuralChainPlugin();
    ~NeuralChainPlugin() override;

    const String getName() const override                 { return "NeuralChain"; }
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (AudioBuffer<float>&, MidiBuffer&) override;
    using AudioProcessor::processBlock;

    double getTailLengthSeconds() const override          { return 2.0; }
    bool acceptsMidi() const override                     { return true; }
    bool producesMidi() const override                    { return false; }
    bool hasEditor() const override                       { return true; }
    AudioProcessorEditor* createEditor() override;

    int getNumPrograms() override                         { return 1; }
    int getCurrentProgram() override                      { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override            { return {}; }
    void changeProgramName (int, const String&) override {}

    void getStateInformation (MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    MainComponent& getApp()                               { return *app; }

private:
    void timerCallback() override;   // keeps a copy of the state for hosts that ask from another thread

    std::unique_ptr<MainComponent> app;
    CriticalSection stateLock;
    MemoryBlock cachedState;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NeuralChainPlugin)
};
