#pragma once
#include "Common.h"

/** Input stage (channel select + gain) and master stage (gain + mute). Both meter their output peak. */
class StageProcessor final : public AudioProcessor
{
public:
    enum class Kind { input, master };
    enum InputMode { left = 0, right = 1, stereo = 2 };

    explicit StageProcessor (Kind k)
        : AudioProcessor (BusesProperties().withInput ("In", AudioChannelSet::stereo(), true)
                                           .withOutput ("Out", AudioChannelSet::stereo(), true)),
          kind (k)
    {
    }

    // Controls (message thread)
    void setGainDb (float db)       { gainDb = db; }
    float getGainDb() const         { return gainDb.load(); }
    void setInputMode (int m)       { inputMode = m; }
    int getInputMode() const        { return inputMode.load(); }
    void setMuted (bool m)          { muted = m; }
    bool isMuted() const            { return muted.load(); }

    /** Returns the peak since the last call (linear) and resets it. */
    float takePeak (int channel)    { return peaks[(size_t) jlimit (0, 1, channel)].exchange (0.0f); }

    // AudioProcessor
    const String getName() const override                  { return kind == Kind::input ? "Input" : "Master"; }
    void prepareToPlay (double, int) override              { lastGain = 1.0f; }
    void releaseResources() override {}

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        return l.getMainInputChannelSet() == AudioChannelSet::stereo()
            && l.getMainOutputChannelSet() == AudioChannelSet::stereo();
    }

    void processBlock (AudioBuffer<float>& buffer, MidiBuffer&) override
    {
        ScopedNoDenormals noDenormals;
        const int n = buffer.getNumSamples();
        const int numCh = buffer.getNumChannels();

        if (kind == Kind::input && numCh >= 2)
        {
            switch (inputMode.load())
            {
                case left:  buffer.copyFrom (1, 0, buffer, 0, 0, n); break;   // mono guitar on input 1
                case right: buffer.copyFrom (0, 0, buffer, 1, 0, n); break;   // mono guitar on input 2
                default: break;
            }
        }

        const float target = muted.load() ? 0.0f : Decibels::decibelsToGain (gainDb.load());
        buffer.applyGainRamp (0, n, lastGain, target);
        lastGain = target;

        for (int c = 0; c < jmin (2, numCh); ++c)
        {
            const float m = buffer.getMagnitude (c, 0, n);
            if (m > peaks[(size_t) c].load())
                peaks[(size_t) c].store (m);
        }
    }

    double getTailLengthSeconds() const override           { return 0.0; }
    bool acceptsMidi() const override                      { return false; }
    bool producesMidi() const override                     { return false; }
    AudioProcessorEditor* createEditor() override          { return nullptr; }
    bool hasEditor() const override                        { return false; }
    int getNumPrograms() override                          { return 1; }
    int getCurrentProgram() override                       { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override             { return {}; }
    void changeProgramName (int, const String&) override {}
    void getStateInformation (MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

private:
    const Kind kind;
    std::atomic<float> gainDb { 0.0f };
    std::atomic<int> inputMode { stereo };
    std::atomic<bool> muted { false };
    std::array<std::atomic<float>, 2> peaks {};
    float lastGain = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StageProcessor)
};
