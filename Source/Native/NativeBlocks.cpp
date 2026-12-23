#include "Native/NativeBlocks.h"

#if NEURALCHAIN_WITH_NAM
 #include "NAM/dsp.h"
 #include "NAM/get_dsp.h"
#endif

namespace
{
    String formatDb (float v)        { return (v > 0.0f ? "+" : "") + String (v, 1) + " dB"; }
    String formatTone (float v)      { return String (v, 1); }
    String formatHz (float v)        { return v >= 1000.0f ? String (v / 1000.0f, 1) + " kHz" : String (roundToInt (v)) + " Hz"; }

    /** Normalised captures play at this loudness (NAM's own reference level). */
    constexpr double targetLoudnessDb = -18.0;
}

//==============================================================================
NativeBlock::NativeBlock (Kind k)
    : AudioPluginInstance (BusesProperties().withInput ("In", AudioChannelSet::stereo(), true)
                                            .withOutput ("Out", AudioChannelSet::stereo(), true)),
      kind (k)
{
    setStatus (k == Kind::nam ? "No capture loaded" : "No IR loaded");
}

NativeBlock::~NativeBlock()
{
    *alive = false;   // background loads that finish later drop their result
}

String NativeBlock::identifierFor (Kind k)
{
    switch (k)
    {
        case Kind::ir:      return "native:ir";
        case Kind::volume:  return "native:volume";
        case Kind::utility: return "native:utility";
        case Kind::eq:      return "native:eq";
        case Kind::nam:     break;
    }
    return "native:nam";
}

std::optional<NativeBlock::Kind> NativeBlock::kindFor (const String& id)
{
    for (auto k : { Kind::nam, Kind::ir, Kind::volume, Kind::utility, Kind::eq })
        if (id == identifierFor (k))
            return k;
    return std::nullopt;
}

PluginDescription NativeBlock::describe (Kind k)
{
    PluginDescription d;
    switch (k)
    {
        case Kind::nam:     d.name = "NAM";            d.descriptiveName = "Neural Amp Modeler capture player"; break;
        case Kind::ir:      d.name = "IR Loader";      d.descriptiveName = "Cabinet impulse response"; break;
        case Kind::volume:  d.name = "Volume";         d.descriptiveName = "Volume pedal"; break;
        case Kind::utility: d.name = "Utility";        d.descriptiveName = "Gain, balance, width, mono, phase"; break;
        case Kind::eq:      d.name = "NeuralChain EQ"; d.descriptiveName = "Low cut, bass, two mids, treble, high cut"; break;
    }
    d.pluginFormatName = "NeuralChain";
    d.category = "Effect";
    d.manufacturerName = "NeuralChain";
    d.version = "1.0";
    d.fileOrIdentifier = identifierFor (k);
    d.uniqueId = d.deprecatedUid = d.fileOrIdentifier.hashCode();
    d.isInstrument = false;
    d.numInputChannels = d.numOutputChannels = 2;
    return d;
}

bool NativeBlock::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainInputChannelSet() == AudioChannelSet::stereo() && l.getMainOutputChannelSet() == AudioChannelSet::stereo();
}

String NativeBlock::getStatus() const
{
    const ScopedLock sl (statusLock);
    return status;
}

void NativeBlock::setStatus (const String& s)
{
    const ScopedLock sl (statusLock);
    status = s;
}

AudioParameterFloat* NativeBlock::addFloat (const String& id, const String& name, float min, float max, float step, float def,
                                           std::function<String (float)> text)
{
    auto p = std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, NormalisableRange<float> (min, max, step), def,
                                                    AudioParameterFloatAttributes().withStringFromValueFunction ([text] (float v, int) { return text (v); }));
    auto* raw = p.get();
    addHostedParameter (std::unique_ptr<HostedParameter> (p.release()));
    return raw;
}

AudioParameterBool* NativeBlock::addBool (const String& id, const String& name, bool def)
{
    auto p = std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def);
    auto* raw = p.get();
    addHostedParameter (std::unique_ptr<HostedParameter> (p.release()));
    return raw;
}

AudioParameterFloat* NativeBlock::addDb (const String& id, const String& name, float min, float max, float def)
{
    auto p = std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, NormalisableRange<float> (min, max, 0.1f), def,
                                                    AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return formatDb (v); }));
    auto* raw = p.get();
    addHostedParameter (std::unique_ptr<HostedParameter> (p.release()));
    return raw;
}

void NativeBlock::getStateInformation (MemoryBlock& dest)
{
    XmlElement xml ("NeuralChainBlock");
    xml.setAttribute ("kind", identifierFor (kind).fromFirstOccurrenceOf (":", false, false));
    if (usesFile())
        xml.setAttribute ("file", file.getFullPathName());

    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<RangedAudioParameter*> (p))
            xml.setAttribute (r->getParameterID(), (double) r->convertFrom0to1 (r->getValue()));

    copyXmlToBinary (xml, dest);
}

void NativeBlock::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName ("NeuralChainBlock"))
        return;

    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<RangedAudioParameter*> (p))
            if (xml->hasAttribute (r->getParameterID()))
                r->setValueNotifyingHost (r->convertTo0to1 ((float) xml->getDoubleAttribute (r->getParameterID())));

    if (! usesFile())
        return;

    // another preset's block: never play on with the file of the block this instance was before
    const auto path = xml->getStringAttribute ("file");
    if (path.isEmpty())
    {
        unloadFile();
    }
    else if (const File f (path); f != file)
    {
        unloadFile();
        loadFile (f);
    }
}

//==============================================================================
NamBlock::NamBlock() : NativeBlock (Kind::nam)
{
    input  = addDb ("input", "Input", -24.0f, 24.0f, 0.0f);
    output = addDb ("output", "Output", -24.0f, 24.0f, 0.0f);

    auto toneParam = [this] (const String& id, const String& name)
    {
        auto p = std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, NormalisableRange<float> (0.0f, 10.0f, 0.1f), 5.0f,
                                                        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return formatTone (v); }));
        auto* raw = p.get();
        addHostedParameter (std::unique_ptr<HostedParameter> (p.release()));
        return raw;
    };

    bass   = toneParam ("bass", "Bass");
    mid    = toneParam ("mid", "Mid");
    treble = toneParam ("treble", "Treble");

    auto n = std::make_unique<AudioParameterBool> (ParameterID { "normalise", 1 }, "Normalize", true);
    normalise = n.get();
    addHostedParameter (std::unique_ptr<HostedParameter> (n.release()));

    mono.resize (4096);
   #if ! NEURALCHAIN_WITH_NAM
    setStatus ("NAM support is not part of this build");
   #endif
}

NamBlock::~NamBlock()
{
    *alive = false;
    const SpinLock::ScopedLockType sl (modelLock);
    model.reset();
}

void NamBlock::unloadFile()
{
    NativeBlock::unloadFile();
    ++loadGeneration;   // a load that is still running is dropped
    loading = false;

    std::unique_ptr<nam::DSP> old;
    {
        const SpinLock::ScopedLockType sl (modelLock);
        old = std::move (model);
    }
    setLatencySamples (0);
    setStatus ("No capture loaded");
    old.reset();   // freed here, not on the audio thread
}

void NamBlock::loadFile (const File& f)
{
    file = f;

   #if NEURALCHAIN_WITH_NAM
    if (! f.existsAsFile())
    {
        unloadFile();
        file = f;   // kept: the preset still names its capture
        setStatus ("Capture not found: " + f.getFileName());
        return;
    }

    setStatus ("Loading " + f.getFileNameWithoutExtension() + " ...");
    loading = true;
    const int gen = ++loadGeneration;
    const int block = maxBlock;
    const double deviceRate = sr;
    auto token = alive;
    auto* self = this;

    // parsing the file and settling the network take a moment: never on the audio or message thread
    Thread::launch ([f, gen, block, deviceRate, token, self]
    {
        std::unique_ptr<nam::DSP> dsp;
        String error;
        double rate = 48000.0, loud = 0.0;

        try
        {
           #if JUCE_WINDOWS
            const std::filesystem::path path (f.getFullPathName().toWideCharPointer());
           #else
            const std::filesystem::path path (f.getFullPathName().toStdString());
           #endif
            dsp = nam::get_dsp (path);

            if (dsp != nullptr)
            {
                rate = dsp->GetExpectedSampleRate() > 0.0 ? dsp->GetExpectedSampleRate() : 48000.0;
                const int processBlock = (int) std::ceil ((block + 16) * rate / jmax (1.0, deviceRate)) + 16;
                dsp->Reset (rate, processBlock);
                loud = dsp->HasLoudness() ? dsp->GetLoudness() : 1000.0;
            }
        }
        catch (const std::exception& e)
        {
            error = e.what();
        }

        auto shared = std::make_shared<std::unique_ptr<nam::DSP>> (std::move (dsp));
        MessageManager::callAsync ([token, self, gen, f, shared, rate, loud, error]
        {
            if (! *token || gen != self->loadGeneration)
                return;   // block gone, or another file was chosen meanwhile

            if (*shared == nullptr)
            {
                self->loading = false;
                self->setStatus ("Could not load " + f.getFileName() + (error.isNotEmpty() ? ": " + error : String()));
                Logger::writeToLog ("NAM: could not load " + f.getFullPathName() + " " + error);
                return;
            }

            self->install (std::move (*shared), f, rate, loud);
            self->loading = false;
        });
    });
   #else
    setStatus ("NAM support is not part of this build");
   #endif
}

void NamBlock::install (std::unique_ptr<nam::DSP> dsp, const File& f, double rate, double loud)
{
    std::unique_ptr<nam::DSP> old;
    {
        const SpinLock::ScopedLockType sl (modelLock);
        old = std::move (model);
        model = std::move (dsp);
        modelRate = rate;
        hasLoudness = loud < 999.0;
        loudness = hasLoudness ? loud : 0.0;
        resampler.prepare (sr, modelRate, maxBlock);
        namOut.assign ((size_t) resampler.getMaxProcessBlock() + 16, 0.0f);
    }

    setLatencySamples (resampler.getLatencySamples());
    setStatus (f.getFileNameWithoutExtension() + String (CharPointer_UTF8 (" \xc2\xb7 ")) + String (modelRate / 1000.0, 1) + " kHz"
               + (std::abs (modelRate - sr) > 1.0 ? " (resampled)" : ""));
    Logger::writeToLog ("NAM: loaded " + f.getFullPathName() + " (" + String (modelRate) + " Hz"
                        + (hasLoudness ? ", loudness " + String (loudness, 1) + " dB" : String()) + ")");
    old.reset();   // freed here, not on the audio thread
}

void NamBlock::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    maxBlock = jmax (16, samplesPerBlock);
    mono.assign ((size_t) jmax (4096, maxBlock), 0.0f);
    lastIn = lastOut = 1.0f;
    lastTone.fill (-1.0f);
    for (auto& f : tone)
        f.reset();

    const SpinLock::ScopedLockType sl (modelLock);
    resampler.prepare (sr, modelRate, maxBlock);
    namOut.assign ((size_t) resampler.getMaxProcessBlock() + 16, 0.0f);

   #if NEURALCHAIN_WITH_NAM
    if (model != nullptr)
        model->Reset (modelRate, resampler.getMaxProcessBlock());
   #endif

    setLatencySamples (model != nullptr ? resampler.getLatencySamples() : 0);
}

void NamBlock::updateTone()
{
    // a simple tone stack after the capture: 5 = flat, 0 / 10 = -12 / +12 dB
    const std::array<float, 3> v { bass->get(), mid->get(), treble->get() };
    if (v == lastTone)
        return;

    auto gain = [] (float knob) { return Decibels::decibelsToGain ((knob - 5.0f) * 2.4f); };
    tone[0].setCoefficients (IIRCoefficients::makeLowShelf (sr, 120.0, 0.7, gain (v[0])));
    tone[1].setCoefficients (IIRCoefficients::makePeakFilter (sr, 650.0, 0.8, gain (v[1])));
    tone[2].setCoefficients (IIRCoefficients::makeHighShelf (sr, 3200.0, 0.7, gain (v[2])));
    lastTone = v;
}

void NamBlock::processBlock (AudioBuffer<float>& buffer, MidiBuffer&)
{
    ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    if (total == 0 || numCh == 0)
        return;

    updateTone();
    const float gIn = Decibels::decibelsToGain (input->get());
    float gOut = Decibels::decibelsToGain (output->get());

    for (int start = 0; start < total; start += (int) mono.size())
    {
        const int n = jmin ((int) mono.size(), total - start);
        auto* left = buffer.getWritePointer (0, start);

        // mono: the guitar is on the left side (the input stage copies it to both)
        for (int i = 0; i < n; ++i)
            mono[(size_t) i] = left[i] * (lastIn + (gIn - lastIn) * (float) i / (float) n);
        lastIn = gIn;

       #if NEURALCHAIN_WITH_NAM
        const SpinLock::ScopedTryLockType sl (modelLock);
        if (sl.isLocked() && model != nullptr)
        {
            resampler.process (mono.data(), n, [this] (float* data, int m)
            {
                m = jmin (m, (int) namOut.size());
                float* in[] = { data };
                float* out[] = { namOut.data() };
                model->process (in, out, m);
                std::copy (namOut.begin(), namOut.begin() + m, data);
            });

            if (normalise->get() && hasLoudness)
                gOut *= (float) Decibels::decibelsToGain (targetLoudnessDb - loudness);
        }
        else if (loading.load())
        {
            std::fill (mono.begin(), mono.begin() + n, 0.0f);   // silent, not the bare guitar, until the amp is there
        }
       #endif

        for (auto& f : tone)
            f.processSamples (mono.data(), n);

        for (int c = 0; c < numCh; ++c)
        {
            auto* d = buffer.getWritePointer (c, start);
            for (int i = 0; i < n; ++i)
                d[i] = mono[(size_t) i] * (lastOut + (gOut - lastOut) * (float) i / (float) n);
        }
        lastOut = gOut;
    }
}

//==============================================================================
IrBlock::IrBlock() : NativeBlock (Kind::ir)
{
    level = addDb ("level", "Level", -24.0f, 12.0f, 0.0f);

    auto hzParam = [this] (const String& id, const String& name, float min, float max, float def)
    {
        NormalisableRange<float> range (min, max);
        range.setSkewForCentre (std::sqrt (min * max));
        auto p = std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, def,
                                                        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return formatHz (v); }));
        auto* raw = p.get();
        addHostedParameter (std::unique_ptr<HostedParameter> (p.release()));
        return raw;
    };

    lowCut  = hzParam ("lowCut", "Low Cut", 20.0f, 400.0f, 70.0f);
    highCut = hzParam ("highCut", "High Cut", 2000.0f, 20000.0f, 12000.0f);
}

void IrBlock::unloadFile()
{
    NativeBlock::unloadFile();
    hasIr = false;
    setStatus ("No IR loaded");
}

void IrBlock::loadFile (const File& f)
{
    file = f;

    if (! f.existsAsFile())
    {
        hasIr = false;
        setStatus ("IR not found: " + f.getFileName());
        return;
    }

    // the convolution loads and resamples the IR on its own background thread
    convolution.loadImpulseResponse (f, dsp::Convolution::Stereo::no, dsp::Convolution::Trim::yes, 0,
                                     dsp::Convolution::Normalise::yes);
    hasIr = true;
    setStatus (f.getFileNameWithoutExtension());
    Logger::writeToLog ("IR: loaded " + f.getFullPathName());
}

void IrBlock::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    convolution.prepare ({ sr, (uint32) jmax (16, samplesPerBlock), 2 });
    for (auto& f : filters)
        f.reset();
    lastLow = lastHigh = -1.0f;
    lastLevel = 1.0f;
}

void IrBlock::processBlock (AudioBuffer<float>& buffer, MidiBuffer&)
{
    ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int numCh = jmin (2, buffer.getNumChannels());

    if (hasIr.load())
    {
        dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), (size_t) numCh, (size_t) n);
        convolution.process (dsp::ProcessContextReplacing<float> (block));
    }

    if (lowCut->get() != lastLow || highCut->get() != lastHigh)
    {
        lastLow = lowCut->get();
        lastHigh = highCut->get();
        for (int c = 0; c < 2; ++c)
        {
            filters[(size_t) c].setCoefficients (IIRCoefficients::makeHighPass (sr, lastLow, 0.707));
            filters[(size_t) c + 2].setCoefficients (IIRCoefficients::makeLowPass (sr, jmin ((double) lastHigh, sr * 0.45), 0.707));
        }
    }

    const float g = Decibels::decibelsToGain (level->get());
    for (int c = 0; c < numCh; ++c)
    {
        filters[(size_t) c].processSamples (buffer.getWritePointer (c), n);
        filters[(size_t) c + 2].processSamples (buffer.getWritePointer (c), n);
        buffer.applyGainRamp (c, 0, n, lastLevel, g);
    }
    lastLevel = g;
}

//==============================================================================
VolumeBlock::VolumeBlock() : NativeBlock (Kind::volume)
{
    auto pct = [] (float v) { return String (roundToInt (v)) + " %"; };
    volume  = addFloat ("volume", "Volume", 0.0f, 100.0f, 0.1f, 100.0f, pct);
    minimum = addFloat ("minimum", "Minimum", 0.0f, 100.0f, 1.0f, 0.0f, pct);
    audioTaper = addBool ("taper", "Audio taper", true);
    setStatus ("Volume pedal - MIDI-learn VOLUME to your expression pedal");
}

float VolumeBlock::gainFor (float position, float minimumLevel, bool taper)
{
    const float p = jlimit (0.0f, 1.0f, position);
    const float curve = taper ? p * p : p;
    const float m = jlimit (0.0f, 1.0f, minimumLevel);
    return m + (1.0f - m) * curve;
}

void VolumeBlock::prepareToPlay (double sampleRate, int)
{
    gain.reset (sampleRate, 0.02);
    gain.setCurrentAndTargetValue (gainFor (volume->get() / 100.0f, minimum->get() / 100.0f, audioTaper->get()));
}

void VolumeBlock::processBlock (AudioBuffer<float>& buffer, MidiBuffer&)
{
    gain.setTargetValue (gainFor (volume->get() / 100.0f, minimum->get() / 100.0f, audioTaper->get()));
    const int n = buffer.getNumSamples(), numCh = jmin (2, buffer.getNumChannels());

    if (! gain.isSmoothing())
    {
        buffer.applyGain (gain.getTargetValue());
        return;
    }

    for (int i = 0; i < n; ++i)
    {
        const float g = gain.getNextValue();
        for (int c = 0; c < numCh; ++c)
            buffer.setSample (c, i, buffer.getSample (c, i) * g);
    }
}

//==============================================================================
UtilityBlock::UtilityBlock() : NativeBlock (Kind::utility)
{
    gainDb = addDb ("gain", "Gain", -24.0f, 24.0f, 0.0f);
    pan = addFloat ("pan", "Balance", -100.0f, 100.0f, 1.0f, 0.0f,
                    [] (float v) { const int p = roundToInt (v); return p == 0 ? String ("Centre") : (p < 0 ? "L " : "R ") + String (std::abs (p)); });
    width = addFloat ("width", "Width", 0.0f, 200.0f, 1.0f, 100.0f, [] (float v) { return String (roundToInt (v)) + " %"; });
    mono = addBool ("mono", "Mono", false);
    invert = addBool ("invert", "Invert phase", false);
    setStatus ("Gain, balance, stereo width, mono, phase");
}

void UtilityBlock::prepareToPlay (double sampleRate, int)
{
    for (auto* v : { &gainL, &gainR, &side })
        v->reset (sampleRate, 0.02);
    gainL.setCurrentAndTargetValue (1.0f);
    gainR.setCurrentAndTargetValue (1.0f);
    side.setCurrentAndTargetValue (1.0f);
}

void UtilityBlock::processBlock (AudioBuffer<float>& buffer, MidiBuffer&)
{
    if (buffer.getNumChannels() < 2)
        return;

    const float g = Decibels::decibelsToGain (gainDb->get()) * (invert->get() ? -1.0f : 1.0f);
    const float p = pan->get() / 100.0f;
    gainL.setTargetValue (g * (p > 0.0f ? 1.0f - p : 1.0f));
    gainR.setTargetValue (g * (p < 0.0f ? 1.0f + p : 1.0f));
    side.setTargetValue (mono->get() ? 0.0f : width->get() / 100.0f);

    auto* l = buffer.getWritePointer (0);
    auto* r = buffer.getWritePointer (1);
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        const float m = 0.5f * (l[i] + r[i]);
        const float s = 0.5f * (l[i] - r[i]) * side.getNextValue();
        l[i] = (m + s) * gainL.getNextValue();
        r[i] = (m - s) * gainR.getNextValue();
    }
}

//==============================================================================
EqBlock::EqBlock() : NativeBlock (Kind::eq)
{
    lowCut    = addFreq ("lowCut", "Low Cut", 20.0f, 400.0f, 20.0f, "Off");
    bass      = addDb ("bass", "Bass", -12.0f, 12.0f, 0.0f);
    lowMid    = addDb ("lowMid", "Low Mid", -12.0f, 12.0f, 0.0f);
    lowMidHz  = addFreq ("lowMidFreq", "Low Mid Freq", 100.0f, 1000.0f, 400.0f, {});
    highMid   = addDb ("highMid", "High Mid", -12.0f, 12.0f, 0.0f);
    highMidHz = addFreq ("highMidFreq", "High Mid Freq", 800.0f, 8000.0f, 2500.0f, {});
    treble    = addDb ("treble", "Treble", -12.0f, 12.0f, 0.0f);
    highCut   = addFreq ("highCut", "High Cut", 2000.0f, 20000.0f, 20000.0f, "Off");
    level     = addDb ("level", "Level", -12.0f, 12.0f, 0.0f);
    setStatus ("Low cut, bass, low / high mid, treble, high cut");
}

AudioParameterFloat* EqBlock::addFreq (const String& id, const String& name, float min, float max, float def, const String& offText)
{
    NormalisableRange<float> range (min, max, 1.0f);
    range.setSkewForCentre (std::sqrt (min * max));   // even steps per octave on the knob

    auto text = [offText, min, max] (float v, int)
    {
        if (offText.isNotEmpty() && ((min < 100.0f && v <= min + 0.5f) || (min >= 100.0f && v >= max - 0.5f)))
            return offText;
        return formatHz (v);
    };

    auto p = std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, def,
                                                    AudioParameterFloatAttributes().withStringFromValueFunction (text));
    auto* raw = p.get();
    addHostedParameter (std::unique_ptr<HostedParameter> (p.release()));
    return raw;
}

EqBlock::Values EqBlock::current() const
{
    Values v;
    v.lowCut = lowCut->get();       v.bass = bass->get();
    v.lowMid = lowMid->get();       v.lowMidHz = lowMidHz->get();
    v.highMid = highMid->get();     v.highMidHz = highMidHz->get();
    v.treble = treble->get();       v.highCut = highCut->get();
    return v;
}

std::array<std::pair<IIRCoefficients, bool>, EqBlock::numBands> EqBlock::coefficientsFor (const Values& v, double rate)
{
    const double nyq = rate * 0.45;
    auto gain = [] (float db) { return Decibels::decibelsToGain (db); };
    auto flat = [] (float db) { return std::abs (db) > 0.05f; };

    return { std::make_pair (IIRCoefficients::makeHighPass (rate, jlimit (10.0, nyq, (double) v.lowCut), 0.707), v.lowCut > 20.5f),
             std::make_pair (IIRCoefficients::makeLowShelf (rate, 100.0, 0.7, gain (v.bass)), flat (v.bass)),
             std::make_pair (IIRCoefficients::makePeakFilter (rate, jlimit (20.0, nyq, (double) v.lowMidHz), 0.9, gain (v.lowMid)), flat (v.lowMid)),
             std::make_pair (IIRCoefficients::makePeakFilter (rate, jlimit (20.0, nyq, (double) v.highMidHz), 0.9, gain (v.highMid)), flat (v.highMid)),
             std::make_pair (IIRCoefficients::makeHighShelf (rate, jmin (5000.0, nyq), 0.7, gain (v.treble)), flat (v.treble)),
             std::make_pair (IIRCoefficients::makeLowPass (rate, jlimit (100.0, nyq, (double) v.highCut), 0.707),
                             v.highCut < 19999.5f && v.highCut < nyq) };
}

void EqBlock::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    hasApplied = false;
    for (auto& band : filters)
        for (auto& f : band)
            f.reset();
    lastLevel = Decibels::decibelsToGain (level->get());
}

void EqBlock::processBlock (AudioBuffer<float>& buffer, MidiBuffer&)
{
    const auto v = current();
    if (! hasApplied || ! (v == applied))
    {
        const auto coefs = coefficientsFor (v, sr);
        for (int b = 0; b < numBands; ++b)
        {
            const bool was = active[(size_t) b];
            active[(size_t) b] = coefs[(size_t) b].second;
            for (auto& f : filters[(size_t) b])
            {
                f.setCoefficients (coefs[(size_t) b].first);
                if (! was)
                    f.reset();      // a band that was flat starts from silence, not from old state
            }
        }
        applied = v;
        hasApplied = true;
    }

    const int numCh = jmin (2, buffer.getNumChannels()), n = buffer.getNumSamples();
    for (int b = 0; b < numBands; ++b)
        if (active[(size_t) b])
            for (int c = 0; c < numCh; ++c)
                filters[(size_t) b][(size_t) c].processSamples (buffer.getWritePointer (c), n);

    const float g = Decibels::decibelsToGain (level->get());
    for (int c = 0; c < numCh; ++c)
        buffer.applyGainRamp (c, 0, n, lastLevel, g);
    lastLevel = g;
}

//==============================================================================
void NativeFormat::findAllTypesForFile (OwnedArray<PluginDescription>& results, const String& id)
{
    if (auto k = NativeBlock::kindFor (id))
        results.add (new PluginDescription (NativeBlock::describe (*k)));
}

void NativeFormat::createPluginInstance (const PluginDescription& d, double, int, PluginCreationCallback callback)
{
    const auto k = NativeBlock::kindFor (d.fileOrIdentifier);
    if (k == NativeBlock::Kind::nam)          callback (std::make_unique<NamBlock>(), {});
    else if (k == NativeBlock::Kind::ir)      callback (std::make_unique<IrBlock>(), {});
    else if (k == NativeBlock::Kind::volume)  callback (std::make_unique<VolumeBlock>(), {});
    else if (k == NativeBlock::Kind::utility) callback (std::make_unique<UtilityBlock>(), {});
    else if (k == NativeBlock::Kind::eq)      callback (std::make_unique<EqBlock>(), {});
    else
        callback (nullptr, "Unknown built-in block: " + d.fileOrIdentifier);
}
