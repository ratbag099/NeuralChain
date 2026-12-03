#pragma once
#include "Common.h"
#include <juce_dsp/juce_dsp.h>
#include "Native/StreamResampler.h"

namespace nam { class DSP; }

/** Blocks that run inside NeuralChain itself instead of a plugin: a NAM capture player and an IR cab.

    They are served to the engine as plugins of the built-in "NeuralChain" format (see NativeFormat), so loading,
    saving, scenes, reuse and the CPU meter work exactly as for Neural DSP blocks. Each plays one file (a .nam
    capture, a .wav IR) that is part of its state. */
class NativeBlock : public AudioPluginInstance
{
public:
    enum class Kind { nam, ir };

    explicit NativeBlock (Kind);
    ~NativeBlock() override;

    Kind getKind() const noexcept                           { return kind; }

    /** Loads the file in the background; the block keeps playing the old one until the new one is ready. */
    virtual void loadFile (const File&) = 0;
    File getFile() const                                     { return file; }
    /** "Loading ...", "No capture loaded", "Mesa Rectifier - 48 kHz", an error ... */
    String getStatus() const;
    /** File types this block plays ("*.nam", "*.wav;*.aif;*.aiff"). */
    String getWildcard() const                               { return kind == Kind::nam ? "*.nam" : "*.wav;*.aif;*.aiff;*.flac"; }

    static PluginDescription describe (Kind);
    static String identifierFor (Kind k)                     { return k == Kind::nam ? "native:nam" : "native:ir"; }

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

    const Kind kind;
    File file;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    int loadGeneration = 0;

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

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override                         { convolution.reset(); }
    void processBlock (AudioBuffer<float>&, MidiBuffer&) override;

private:
    AudioParameterFloat *level, *lowCut, *highCut;
    dsp::Convolution convolution;
    std::array<IIRFilter, 4> filters;   // low cut L/R, high cut L/R
    float lastLow = -1.0f, lastHigh = -1.0f, lastLevel = 1.0f;
    double sr = 48000.0;
    bool hasIr = false;
};

//==============================================================================
/** The built-in "plugin format" that creates NAM and IR blocks. Never scans: its two plugins always exist. */
class NativeFormat final : public AudioPluginFormat
{
public:
    String getName() const override                                         { return "NeuralChain"; }
    void findAllTypesForFile (OwnedArray<PluginDescription>&, const String&) override;
    bool fileMightContainThisPluginType (const String& f) override          { return f.startsWith ("native:"); }
    String getNameOfPluginFromIdentifier (const String& f) override         { return f == "native:ir" ? "IR Loader" : "NAM"; }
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
