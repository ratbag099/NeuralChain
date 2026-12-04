#pragma once
#include "Common.h"
#include "Audio/Looper.h"
#include "Audio/Metronome.h"
#include "Audio/OutputEq.h"
#include "Audio/Recorder.h"
#include "Audio/Tempo.h"
#include "Audio/Tuner.h"

/** Input stage (channel select, noise gate, gain) and master stage (gain + mute). Both meter their output peak.

    The gate is NeuralChain's single global gate: every hosted plugin's own gate is switched off, so the signal is
    gated once, right at the input. */
class StageProcessor final : public AudioProcessor
{
public:
    enum class Kind { input, master, gain };   // gain: lane / path level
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
    /** Gain changes glide over this time instead of one audio block (crossfade stage of a gapless preset change). */
    void setRampSeconds (float s)   { rampSeconds = s; }
    /** True once a muted stage has faded all the way out. */
    bool isSilent() const           { return muted.load() && lastGainOut.load() <= 0.0f; }
    /** Balance of a path output: -1 = hard left, 0 = centre (both sides at unity), +1 = hard right. */
    void setPan (float p)           { pan = jlimit (-1.0f, 1.0f, p); }
    float getPan() const            { return pan.load(); }
    bool isMuted() const            { return muted.load(); }

    void setGateEnabled (bool b)            { gateEnabled = b; }
    bool isGateEnabled() const              { return gateEnabled.load(); }
    void setGateThresholdDb (float db)      { gateThresholdDb = db; }
    float getGateThresholdDb() const        { return gateThresholdDb.load(); }
    bool isGateOpen() const                 { return gateOpen.load(); }

    /** Input stage of path 1 feeds the tuner. */
    void setFeedsTuner (bool b)             { feedsTuner = b; }

    /** Returns the peak since the last call (linear) and resets it. */
    float takePeak (int channel)    { return peaks[(size_t) jlimit (0, 1, channel)].exchange (0.0f); }

    // AudioProcessor
    const String getName() const override                  { return kind == Kind::input ? "Input" : (kind == Kind::master ? "Master" : "Level"); }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override
    {
        if (kind == Kind::master)
        {
            Metronome::get().prepare (samplesPerBlock);
            Looper::get().prepare (sampleRate, samplesPerBlock);
            Recorder::get().prepare (sampleRate);
            OutputEq::get().prepare (sampleRate);
            LevelMatch::get().prepare (sampleRate);
        }

        lastGain = muted.load() ? 0.0f : 1.0f;
        envelope = 0.0f;
        gateGain = 1.0f;
        holdSamples = 0;
        sr = sampleRate > 0.0 ? sampleRate : 48000.0;

        auto coef = [this] (double ms) { return (float) std::exp (-1.0 / (0.001 * ms * sr)); };
        envRelease  = coef (15.0);     // envelope decay
        gainAttack  = coef (0.8);      // gate opening
        gainRelease = coef (70.0);     // gate closing
        holdLength  = (int) (0.040 * sr);
    }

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

        if (kind == Kind::input && feedsTuner && numCh > 0)
            Tuner::get().push (buffer.getReadPointer (0), n, sr);

        double ppqStart = 0.0, ppqEnd = 0.0;
        if (kind == Kind::master)
        {
            ppqStart = Tempo::get().getPpq();
            Tempo::get().advance (n, sr);
            ppqEnd = Tempo::get().getPpq();
        }

        if (kind == Kind::input && gateEnabled.load())
            applyGate (buffer);

        float target = muted.load() ? 0.0f : Decibels::decibelsToGain (gainDb.load());

        if (const float ramp = rampSeconds.load(); ramp > 0.0f)
        {
            const float step = (float) n / (float) (ramp * sr);
            target = target > lastGain ? jmin (target, lastGain + step) : jmax (target, lastGain - step);
        }

        if (numCh >= 2)
        {
            // balance: the far side fades out, the near side stays at unity (equal-power curve on the far side)
            const float p = pan.load();
            const float gl = p > 0.0f ? std::cos (p * MathConstants<float>::halfPi) : 1.0f;
            const float gr = p < 0.0f ? std::cos (-p * MathConstants<float>::halfPi) : 1.0f;
            buffer.applyGainRamp (0, 0, n, lastGain * lastPanL, target * gl);
            buffer.applyGainRamp (1, 0, n, lastGain * lastPanR, target * gr);
            for (int c = 2; c < numCh; ++c)
                buffer.applyGainRamp (c, 0, n, lastGain, target);
            lastPanL = gl;
            lastPanR = gr;
        }
        else
        {
            buffer.applyGainRamp (0, n, lastGain, target);
        }
        lastGain = target;
        lastGainOut = target;

        // after the master level: the level-match meter, the global output EQ, the looper (records the output, adds
        // the loop), the recorder (output + loop), then the metronome click (its own level; not recorded).
        if (kind == Kind::master)
        {
            const bool audible = ! muted.load();
            LevelMatch::get().process (buffer);
            OutputEq::get().process (buffer);
            Looper::get().process (buffer, audible, ppqStart);
            Recorder::get().process (buffer);
            Metronome::get().process (buffer, ppqStart, ppqEnd, sr, audible);
        }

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
    /** Peak-envelope gate with hysteresis (closes 6 dB below the threshold) and a 40 ms hold. */
    void applyGate (AudioBuffer<float>& buffer)
    {
        const int n = buffer.getNumSamples();
        const int numCh = jmin (2, buffer.getNumChannels());
        const float openLevel  = Decibels::decibelsToGain (gateThresholdDb.load());
        const float closeLevel = openLevel * 0.5f;
        bool open = gateOpen.load();

        for (int i = 0; i < n; ++i)
        {
            float peak = 0.0f;
            for (int c = 0; c < numCh; ++c)
                peak = jmax (peak, std::abs (buffer.getSample (c, i)));

            envelope = peak > envelope ? peak : envelope * envRelease;

            if (envelope >= openLevel)
            {
                open = true;
                holdSamples = holdLength;
            }
            else if (envelope < closeLevel)
            {
                if (holdSamples > 0)
                    --holdSamples;
                else
                    open = false;
            }

            const float target = open ? 1.0f : 0.0f;
            const float coef = target > gateGain ? gainAttack : gainRelease;
            gateGain = target + (gateGain - target) * coef;

            for (int c = 0; c < numCh; ++c)
                buffer.setSample (c, i, buffer.getSample (c, i) * gateGain);
        }

        gateOpen.store (open);
    }

    const Kind kind;
    bool feedsTuner = false;
    std::atomic<float> gainDb { 0.0f };
    std::atomic<int> inputMode { stereo };
    std::atomic<bool> muted { false };
    std::atomic<float> rampSeconds { 0.0f }, lastGainOut { 1.0f };
    std::atomic<float> pan { 0.0f };
    float lastPanL = 1.0f, lastPanR = 1.0f;
    std::array<std::atomic<float>, 2> peaks {};
    float lastGain = 1.0f;

    std::atomic<bool> gateEnabled { true };
    std::atomic<float> gateThresholdDb { -60.0f };
    std::atomic<bool> gateOpen { false };
    double sr = 48000.0;
    float envelope = 0.0f, gateGain = 1.0f;
    float envRelease = 0.999f, gainAttack = 0.9f, gainRelease = 0.999f;
    int holdSamples = 0, holdLength = 1920;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StageProcessor)
};
