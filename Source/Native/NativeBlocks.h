#pragma once
#include "Common.h"
#include <juce_dsp/juce_dsp.h>
#include "Native/StreamResampler.h"

namespace nam { class DSP; }

/** Blocks that run inside NeuralChain itself instead of a plugin: a NAM capture player, an IR cab, a volume pedal and
    a utility block (gain, pan, width, mono, phase).

    They are served to the engine as plugins of the built-in "NeuralChain" format (see NativeFormat), so loading,
    saving, scenes, reuse and the CPU meter work exactly as for Neural DSP blocks. Each plays one file (a .nam
    capture, a .wav IR) that is part of its state. */
class NativeBlock : public AudioPluginInstance
{
public:
    enum class Kind { nam, ir, volume, utility, eq };

    explicit NativeBlock (Kind);
    ~NativeBlock() override;

    Kind getKind() const noexcept                           { return kind; }

    /** NAM and IR blocks play a file; volume and utility blocks have none. */
    static bool usesFile (Kind k)                            { return k == Kind::nam || k == Kind::ir; }
    bool usesFile() const                                    { return usesFile (kind); }

    /** Loads the file in the background; the block keeps playing the old one until the new one is ready. */
    virtual void loadFile (const File&) {}
    /** Lets the file go: the block passes its signal through until another one is loaded. */
    virtual void unloadFile()                                { file = File(); }
    /** True while a capture is being read in the background. */
    bool isLoadingFile() const noexcept                      { return loading.load(); }
    File getFile() const                                     { return file; }
    /** "Loading ...", "No capture loaded", "Mesa Rectifier - 48 kHz", an error ... */
    String getStatus() const;
    /** File types this block plays ("*.nam", "*.wav;*.aif;*.aiff"). */
    String getWildcard() const                               { return kind == Kind::nam ? "*.nam" : "*.wav;*.aif;*.aiff;*.flac"; }

    static PluginDescription describe (Kind);
    static String identifierFor (Kind k);
    static std::optional<Kind> kindFor (const String& identifier);

    // AudioPluginInstance
    void fillInPluginDescription (PluginDescription& d) const override { d = describe (kind); }
    const String getName() const override                   { return describe (kind).name; }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    double getTailLengthSeconds() const override             { return kind == Kind::ir ? 1.0 : 0.0; }
    bool acceptsMidi() const override                        { return false; }
    bool producesMidi() const override                       { return false; }
    AudioProcessorEditor* createEditor() override            { return nullptr; }
    bool hasEditor() const override                          { return false; }
    int getNumPrograms() override                            { return 1; }
    int getCurrentProgram() override                         { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override               { return {}; }
    void changeProgramName (int, const String&) override {}
    void getStateInformation (MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

protected:
    void setStatus (const String&);
    AudioParameterFloat* addDb (const String& id, const String& name, float min, float max, float def);
    AudioParameterFloat* addFloat (const String& id, const String& name, float min, float max, float step, float def,
                                   std::function<String (float)> text);
    AudioParameterBool* addBool (const String& id, const String& name, bool def);

    const Kind kind;
    File file;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    int loadGeneration = 0;
    std::atomic<bool> loading { false };

private:
    mutable CriticalSection statusLock;
    String status;
};

//==============================================================================
/** Plays a Neural Amp Modeler capture (amp, pedal or full rig) from a .nam file. Mono in, mono out (copied to both
    sides), resampled to the capture's own rate if the interface runs at another one. */
class NamBlock final : public NativeBlock
{
public:
    NamBlock();
    ~NamBlock() override;

    void loadFile (const File&) override;
    void unloadFile() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void processBlock (AudioBuffer<float>&, MidiBuffer&) override;

private:
    void install (std::unique_ptr<nam::DSP>, const File&, double modelRate, double loudnessDb);
    void updateTone();

    AudioParameterFloat *input, *output, *bass, *mid, *treble;
    AudioParameterBool* normalise;

    SpinLock modelLock;
    std::unique_ptr<nam::DSP> model;
    double modelRate = 48000.0, loudness = 0.0;
    bool hasLoudness = false;

    double sr = 48000.0;
    int maxBlock = 512;
    StreamResampler resampler;
    std::vector<float> mono, namOut;
    std::array<IIRFilter, 3> tone;
    std::array<float, 3> lastTone { -1.0f, -1.0f, -1.0f };
    float lastIn = 1.0f, lastOut = 1.0f;
};

//==============================================================================
/** Cabinet impulse response (.wav) with a low cut and a high cut. */
class IrBlock final : public NativeBlock
{
public:
    IrBlock();

    void loadFile (const File&) override;
    void unloadFile() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override                         { convolution.reset(); }
    void processBlock (AudioBuffer<float>&, MidiBuffer&) override;

private:
    AudioParameterFloat *level, *lowCut, *highCut;
    dsp::Convolution convolution;
    std::array<IIRFilter, 4> filters;   // low cut L/R, high cut L/R
    float lastLow = -1.0f, lastHigh = -1.0f, lastLevel = 1.0f;
    double sr = 48000.0;
    std::atomic<bool> hasIr { false };
};

//==============================================================================
/** Volume pedal without a plugin: level 0 .. 100 % (MIDI-learn it to the expression pedal), a minimum level at the
    heel, audio (squared) or linear taper. Glides between values so a pedal sweep does not zipper. */
class VolumeBlock final : public NativeBlock
{
public:
    VolumeBlock();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void processBlock (AudioBuffer<float>&, MidiBuffer&) override;

    /** 0 .. 1 gain for the pedal position (0 .. 1), the minimum (0 .. 1) and the taper. */
    static float gainFor (float position, float minimum, bool audioTaper);

private:
    AudioParameterFloat *volume, *minimum;
    AudioParameterBool* audioTaper;
    LinearSmoothedValue<float> gain;
};

//==============================================================================
/** Utility: gain, balance, stereo width, mono sum and phase invert. */
class UtilityBlock final : public NativeBlock
{
public:
    UtilityBlock();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void processBlock (AudioBuffer<float>&, MidiBuffer&) override;

private:
    AudioParameterFloat *gainDb, *pan, *width;
    AudioParameterBool *mono, *invert;
    LinearSmoothedValue<float> gainL, gainR, side;
};

//==============================================================================
/** EQ without a plugin: low cut, bass shelf (100 Hz), low-mid and high-mid peaks (sweepable), treble shelf (5 kHz),
    high cut and a level. Usable as a pre-FX or a post-FX block. */
class EqBlock final : public NativeBlock
{
public:
    EqBlock();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void processBlock (AudioBuffer<float>&, MidiBuffer&) override;

    struct Values
    {
        float lowCut = 20.0f, bass = 0.0f, lowMid = 0.0f, lowMidHz = 400.0f, highMid = 0.0f, highMidHz = 2500.0f,
              treble = 0.0f, highCut = 20000.0f;
        bool operator== (const Values& o) const
        {
            return lowCut == o.lowCut && bass == o.bass && lowMid == o.lowMid && lowMidHz == o.lowMidHz && highMid == o.highMid
                && highMidHz == o.highMidHz && treble == o.treble && highCut == o.highCut;
        }
    };

    static constexpr int numBands = 6;
    /** Coefficients of the six bands and whether each one does anything (a flat band is skipped). */
    static std::array<std::pair<IIRCoefficients, bool>, numBands> coefficientsFor (const Values&, double sampleRate);

private:
    Values current() const;
    AudioParameterFloat* addFreq (const String& id, const String& name, float min, float max, float def, const String& offText);

    AudioParameterFloat *lowCut, *bass, *lowMid, *lowMidHz, *highMid, *highMidHz, *treble, *highCut, *level;
    std::array<std::array<IIRFilter, 2>, numBands> filters;
    std::array<bool, numBands> active {};
    Values applied;
    bool hasApplied = false;
    double sr = 48000.0;
    float lastLevel = 1.0f;
};

//==============================================================================
/** The built-in "plugin format" that creates the native blocks. Never scans: its plugins always exist. */
class NativeFormat final : public AudioPluginFormat
{
public:
    String getName() const override                                         { return "NeuralChain"; }
    void findAllTypesForFile (OwnedArray<PluginDescription>&, const String&) override;
    bool fileMightContainThisPluginType (const String& f) override          { return f.startsWith ("native:"); }
    String getNameOfPluginFromIdentifier (const String& f) override         { auto k = NativeBlock::kindFor (f); return k ? NativeBlock::describe (*k).name : String ("NAM"); }
    bool pluginNeedsRescanning (const PluginDescription&) override          { return false; }
    bool doesPluginStillExist (const PluginDescription&) override           { return true; }
    bool canScanForPlugins() const override                                 { return false; }
    bool isTrivialToScan() const override                                   { return true; }
    StringArray searchPathsForPlugins (const FileSearchPath&, bool, bool) override { return {}; }
    FileSearchPath getDefaultLocationsToSearch() override                   { return {}; }
    bool requiresUnblockedMessageThreadDuringCreation (const PluginDescription&) const override { return false; }

private:
    void createPluginInstance (const PluginDescription&, double, int, PluginCreationCallback) override;
};
