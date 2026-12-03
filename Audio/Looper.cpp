#include "Audio/Looper.h"
#include "Settings/AppSettings.h"

//==============================================================================
// Folder

File Looper::getFolder()
{
    const auto saved = AppSettings::get().getValue ("loopFolder", String()).toString();
    if (saved.isNotEmpty() && File (saved).isDirectory())
        return File (saved);
    return File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("NeuralChain Loops");
}

void Looper::setFolder (const File& f)
{
    AppSettings::get().setValue ("loopFolder", f.getFullPathName());
}

File Looper::newLoopFile()
{
    auto folder = getFolder();
    folder.createDirectory();
    return folder.getNonexistentChildFile ("Loop " + Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S"), ".wav", false);
}

//==============================================================================
double Looper::getLengthSeconds() const noexcept      { return sr > 0.0 ? loopLength.load() / sr : 0.0; }
double Looper::getPositionSeconds() const noexcept    { return sr > 0.0 ? playPos.load() / sr : 0.0; }
double Looper::getRecordedSeconds() const noexcept    { return sr > 0.0 ? recPos.load() / sr : 0.0; }

void Looper::post (int command)
{
    const SpinLock::ScopedLockType sl (postLock);
    const auto scope = fifo.write (1);
    if (scope.blockSize1 > 0)
        commands[(size_t) scope.startIndex1] = command;
    else if (scope.blockSize2 > 0)
        commands[(size_t) scope.startIndex2] = command;
}

void Looper::prepare (double sampleRate, int)
{
    const SpinLock::ScopedLockType sl (bufferLock);
    if (sampleRate <= 0.0 || (sampleRate == sr && capacity > 0))
        return;

    sr = sampleRate;
    capacity = (int) (maxSeconds * sr) + 1;
    base.setSize (2, capacity, false, true, false);
    for (auto& l : layers)
        l.setSize (2, capacity, false, true, false);

    // a loop recorded at another rate is gone
    state = (int) State::empty;
    loopLength = playPos = recPos = 0;
    writeLayer = lastLayer = mergeLayer = -1;
    layerOn = { false, false };
    undoable = redoable = false;
    blendRemaining = 0;
    playGain = 0.0f;
    stopping = false;
}

//==============================================================================
// Audio thread

void Looper::closeLoop()
{
    const int len = recPos.load();
    if (len < (int) (0.1 * sr))   // a stray double tap: nothing worth looping
    {
        handle (cmdClear);
        return;
    }

    loopLength = len;
    playPos = 0;
    state = (int) State::playing;
    blendLength = jmin ((int) (0.004 * sr), len / 4);   // 4 ms: the end of the loop flows into its start
    blendRemaining = blendLength;
    playGain = 1.0f;
    stopping = false;
    writeLayer = lastLayer = mergeLayer = -1;
    layerOn = { false, false };
    undoable = redoable = false;
}

void Looper::finishMerge (int maxSamples)
{
    if (mergeLayer < 0)
        return;

    const int len = loopLength.load();
    const int count = jmin (maxSamples, len - mergePos);
    auto& layer = layers[(size_t) mergeLayer];

    for (int c = 0; c < 2; ++c)
    {
        auto* l = layer.getWritePointer (c, mergePos);
        if (! mergeDiscard)
            FloatVectorOperations::add (base.getWritePointer (c, mergePos), l, count);
        FloatVectorOperations::clear (l, count);
    }

    mergePos += count;
    if (mergePos >= len)
    {
        layerOn[(size_t) mergeLayer] = false;
        mergeLayer = -1;
    }
}

void Looper::startOverdub()
{
    finishMerge (std::numeric_limits<int>::max());   // a layer must be free (rare: only after very quick overdubs)

    if (lastLayer >= 0)
    {
        // the previous overdub is kept (folded into the loop) or, if it was undone, thrown away - bit by bit
        mergeLayer = lastLayer;
        mergeDiscard = ! layerOn[(size_t) lastLayer];
        mergePos = 0;
    }

    writeLayer = lastLayer >= 0 ? 1 - lastLayer : 0;
    layerOn[(size_t) writeLayer] = true;
    lastLayer = writeLayer;
    state = (int) State::overdubbing;
    undoable = redoable = false;
}

void Looper::handle (int command)
{
    const auto s = (State) state.load();

    auto endOverdub = [this]
    {
        state = (int) State::playing;
        writeLayer = -1;
        undoable = true;
        redoable = false;
    };

    switch (command)
    {
        case cmdMain:
            if (s == State::empty)               { recPos = 0; state = (int) State::recording; }
            else if (s == State::recording)      closeLoop();
            else if (s == State::playing)        startOverdub();
            else if (s == State::overdubbing)    endOverdub();
            else if (s == State::stopped)        { playPos = 0; stopping = false; state = (int) State::playing; }
            break;

        case cmdStop:
            if (s == State::recording)
            {
                closeLoop();
                if ((State) state.load() == State::playing) { state = (int) State::stopped; stopping = true; }
            }
            else if (s == State::playing || s == State::overdubbing)
            {
                if (s == State::overdubbing) endOverdub();
                state = (int) State::stopped;
                stopping = true;   // fades out, then goes back to the top
            }
            else if (s == State::stopped)
            {
                playPos = 0;
                stopping = false;
                state = (int) State::playing;
            }
            break;

        case cmdClear:
            state = (int) State::empty;
            loopLength = playPos = recPos = 0;
            writeLayer = lastLayer = mergeLayer = -1;
            layerOn = { false, false };
            undoable = redoable = false;
            blendRemaining = 0;
            playGain = 0.0f;
            stopping = false;
            break;

        case cmdUndo:
            if (s == State::overdubbing)
                endOverdub();
            if (lastLayer >= 0 && layerOn[(size_t) lastLayer])
            {
                layerOn[(size_t) lastLayer] = false;
                undoable = false;
                redoable = true;
            }
            break;

        case cmdRedo:
            if (lastLayer >= 0 && ! layerOn[(size_t) lastLayer] && mergeLayer != lastLayer && (State) state.load() != State::overdubbing)
            {
                layerOn[(size_t) lastLayer] = true;
                undoable = true;
                redoable = false;
            }
            break;

        default:
            break;
    }
}

void Looper::process (AudioBuffer<float>& buffer, bool audible)
{
    const SpinLock::ScopedTryLockType tl (bufferLock);
    if (! tl.isLocked() || capacity == 0)
        return;

    {
        const auto scope = fifo.read (fifo.getNumReady());
        for (int i = 0; i < scope.blockSize1; ++i) handle (commands[(size_t) (scope.startIndex1 + i)]);
        for (int i = 0; i < scope.blockSize2; ++i) handle (commands[(size_t) (scope.startIndex2 + i)]);
    }

    finishMerge (16384);   // fold the previous overdub into the loop, a little per block

    const int n = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    if (n <= 0 || numCh <= 0)
        return;

    float* outL = buffer.getWritePointer (0);
    float* outR = numCh > 1 ? buffer.getWritePointer (1) : nullptr;

    float* bL = base.getWritePointer (0);
    float* bR = base.getWritePointer (1);
    float* lL[2] = { layers[0].getWritePointer (0), layers[1].getWritePointer (0) };
    float* lR[2] = { layers[0].getWritePointer (1), layers[1].getWritePointer (1) };

    const float level = Decibels::decibelsToGain (levelDb.load(), -60.0f);
    const float gainCoef = 1.0f - std::exp (-1.0f / (float) (0.005 * sr));
    int pos = playPos.load(), rp = recPos.load();

    for (int i = 0; i < n; ++i)
    {
        const float inL = outL[i];
        const float inR = outR != nullptr ? outR[i] : inL;
        const auto s = (State) state.load (std::memory_order_relaxed);

        if (s == State::recording)
        {
            if (rp < capacity)
            {
                bL[rp] = inL;
                bR[rp] = inR;
                lL[0][rp] = lR[0][rp] = lL[1][rp] = lR[1][rp] = 0.0f;   // layers start clean over the loop
                ++rp;
                continue;
            }

            recPos = rp;
            closeLoop();     // the buffer is full: the loop closes by itself
            pos = 0;
            continue;
        }

        const int len = loopLength.load (std::memory_order_relaxed);
        const bool running = s == State::playing || s == State::overdubbing;
        playGain += ((running ? 1.0f : 0.0f) - playGain) * gainCoef;

        if (len <= 0)
            continue;

        if (! running && playGain < 1.0e-4f)
        {
            playGain = 0.0f;
            if (stopping)
            {
                pos = 0;
                stopping = false;
            }
            continue;
        }

        if (pos >= len)
            pos = 0;

        // the loop junction: the first few ms blend with what was played right after the loop end
        if (blendRemaining > 0 && pos < blendLength)
        {
            const float g = (float) pos / (float) blendLength;
            bL[pos] = bL[pos] * g + inL * (1.0f - g);
            bR[pos] = bR[pos] * g + inR * (1.0f - g);
            --blendRemaining;
        }

        float pl = bL[pos], pr = bR[pos];
        for (int k = 0; k < 2; ++k)
            if (layerOn[(size_t) k])
            {
                pl += lL[k][pos];
                pr += lR[k][pos];
            }

        if (s == State::overdubbing && writeLayer >= 0)
        {
            lL[writeLayer][pos] += inL;
            lR[writeLayer][pos] += inR;
        }

        if (audible)
        {
            outL[i] += pl * level * playGain;
            if (outR != nullptr)
                outR[i] += pr * level * playGain;
        }

        if (++pos >= len)
            pos = 0;
    }

    playPos = pos;
    recPos = rp;
}

//==============================================================================
// Files (message thread)

String Looper::save (const File& file)
{
    AudioBuffer<float> copy;
    double rate = 0.0;
    {
        const SpinLock::ScopedLockType sl (bufferLock);
        const int len = loopLength.load();
        if (len <= 0)
            return "There is no loop to save.";

        rate = sr;
        copy.setSize (2, len);
        for (int c = 0; c < 2; ++c)
        {
            copy.copyFrom (c, 0, base, c, 0, len);
            for (int k = 0; k < 2; ++k)
                if (layerOn[(size_t) k] && ! (k == mergeLayer && mergeDiscard))
                    copy.addFrom (c, 0, layers[(size_t) k], c, 0, len);
        }
    }

    file.getParentDirectory().createDirectory();
    file.deleteFile();
    WavAudioFormat wav;
    std::unique_ptr<AudioFormatWriter> writer (wav.createWriterFor (new FileOutputStream (file), rate, 2, 24, {}, 0));
    if (writer == nullptr)
        return "Could not write " + file.getFullPathName();

    writer->writeFromAudioSampleBuffer (copy, 0, copy.getNumSamples());
    return {};
}

String Looper::load (const File& file)
{
    if (sr <= 0.0 || capacity == 0)
        return "The audio device is not running.";

    AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr)
        return "Could not read " + file.getFileName();

    const auto fileLen = (int) jmin<int64> (reader->lengthInSamples, (int64) (maxSeconds * reader->sampleRate));
    AudioBuffer<float> raw (2, jmax (1, fileLen));
    raw.clear();
    reader->read (&raw, 0, fileLen, 0, true, reader->numChannels > 1);
    if (reader->numChannels == 1)
        raw.copyFrom (1, 0, raw, 0, 0, fileLen);

    // resample to the running rate
    AudioBuffer<float> loop;
    const double ratio = reader->sampleRate / sr;
    if (std::abs (ratio - 1.0) < 1.0e-6)
    {
        loop.makeCopyOf (raw);
    }
    else
    {
        const int outLen = jmax (1, (int) (fileLen / ratio));
        loop.setSize (2, outLen);
        for (int c = 0; c < 2; ++c)
        {
            LagrangeInterpolator interp;
            interp.process (ratio, raw.getReadPointer (c), loop.getWritePointer (c), outLen, fileLen, 0);
        }
    }

    const int len = jmin (loop.getNumSamples(), capacity);
    if (len < (int) (0.1 * sr))
        return "That file is too short for a loop.";

    const SpinLock::ScopedLockType sl (bufferLock);
    for (int c = 0; c < 2; ++c)
    {
        base.copyFrom (c, 0, loop, c, 0, len);
        for (auto& l : layers)
            l.clear (c, 0, len);
    }

    loopLength = len;
    playPos = recPos = 0;
    state = (int) State::stopped;
    writeLayer = lastLayer = mergeLayer = -1;
    layerOn = { false, false };
    undoable = redoable = false;
    blendRemaining = 0;
    playGain = 0.0f;
    stopping = false;
    return {};
}
