#include "Audio/Looper.h"
#include "Audio/Metronome.h"
#include "Audio/Tempo.h"
#include "Settings/AppSettings.h"

Looper::Looper()
{
    stack.reserve (numLayers + 1);
    jobs.reserve (numLayers * 2);
}

void Looper::setLockedToTempo (bool on)
{
    lockToTempo = on;   // saved by the UI (message thread)
}

void Looper::pressMain (double atMs)
{
    // sync to click with the click off: REC starts it, and the loop starts after one bar of count-in
    if (syncToClick.load() && getState() == State::empty && waiting.load() == 0 && ! Metronome::get().isRunning())
    {
        countInRequested = true;
        Metronome::get().setRunning (true);
    }
    post (cmdMain, atMs);
}

void Looper::arm (Arm what)
{
    armed = what;
    armPpq = jmax (0.0, blockPpq);
    armTarget = -1.0;
    armCountIn = what == Arm::record && countInRequested.exchange (false);
    waiting = (int) what;
    beatsToStart = 0;
}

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

namespace
{
    /** (bars, beats per bar) from an ACID chunk, (0, 0) without one. */
    std::pair<int, int> barsFromMetadata (const StringPairArray& meta)
    {
        const int beats = meta.getValue (WavAudioFormat::acidBeats, "0").getIntValue();
        const int perBar = jmax (1, meta.getValue (WavAudioFormat::acidNumerator, "4").getIntValue());
        if (beats <= 0 || beats % perBar != 0)
            return { 0, 0 };
        return { beats / perBar, perBar };
    }
}

Looper::LoopInfo Looper::describe (const File& file)
{
    LoopInfo info;
    info.file = file;
    info.saved = file.getLastModificationTime();

    AudioFormatManager formats;
    formats.registerBasicFormats();
    if (std::unique_ptr<AudioFormatReader> reader (formats.createReaderFor (file)); reader != nullptr && reader->sampleRate > 0.0)
    {
        info.seconds = (double) reader->lengthInSamples / reader->sampleRate;
        const auto [numBars, perBar] = barsFromMetadata (reader->metadataValues);
        info.bars = numBars;
        info.beatsPerBar = perBar;
        const double tempo = reader->metadataValues.getValue (WavAudioFormat::acidTempo, "0").getDoubleValue();
        if (tempo > 0.0)
            info.bpm = tempo;
        else if (numBars > 0 && info.seconds > 0.0)
            info.bpm = (double) (numBars * perBar) * 60.0 / info.seconds;
    }
    return info;
}

std::vector<Looper::LoopInfo> Looper::listLoops()
{
    std::vector<LoopInfo> out;
    for (auto& f : savedLoops (10000))
        out.push_back (describe (f));
    return out;
}

String Looper::jam (const File& file, bool setTempo)
{
    const auto info = describe (file);
    if (setTempo && info.bpm > 0.0)
    {
        Tempo::get().setBpm (std::round (info.bpm * 100.0) / 100.0);
        if (info.beatsPerBar >= 2 && info.beatsPerBar <= 7 && info.beatsPerBar != Metronome::get().getBeats())
            Metronome::get().setBeats (info.beatsPerBar);
    }

    if (auto error = load (file); error.isNotEmpty())
        return error;

    // like TAP: the tempo is the global one from now on (every preset change goes back to the saved one), unless this
    // preset has its own
    if (setTempo && info.bpm > 0.0 && ! Metronome::get().isFromPreset())
        Metronome::get().saveToSettings();

    pressMain();   // stopped -> play (waits for the bar when synced to the click)
    return {};
}

Array<File> Looper::savedLoops (int maxCount)
{
    Array<File> files;
    for (const auto& entry : RangedDirectoryIterator (getFolder(), false, "*.wav;*.aif;*.aiff;*.flac", File::findFiles))
        files.add (entry.getFile());

    std::sort (files.begin(), files.end(), [] (const File& a, const File& b)
    {
        return a.getLastModificationTime() > b.getLastModificationTime();
    });
    files.removeRange (maxCount, files.size());
    return files;
}

//==============================================================================
double Looper::getLengthSeconds() const noexcept      { return sr > 0.0 ? loopLength.load() / sr : 0.0; }
double Looper::getPositionSeconds() const noexcept    { return sr > 0.0 ? playPos.load() / sr : 0.0; }
double Looper::getRecordedSeconds() const noexcept    { return sr > 0.0 ? recPos.load() / sr : 0.0; }

void Looper::post (int command, double atMs)
{
    const SpinLock::ScopedLockType sl (postLock);
    const auto scope = fifo.write (1);
    if (scope.blockSize1 > 0)
    {
        commands[(size_t) scope.startIndex1] = command;
        commandTimes[(size_t) scope.startIndex1] = atMs > 0.0 ? atMs : Time::getMillisecondCounterHiRes();
    }
    else if (scope.blockSize2 > 0)
    {
        commands[(size_t) scope.startIndex2] = command;
        commandTimes[(size_t) scope.startIndex2] = atMs > 0.0 ? atMs : Time::getMillisecondCounterHiRes();
    }
}

void Looper::resetLayers()
{
    use.fill (LayerUse::free);
    layerOn.fill (false);
    stack.clear();
    jobs.clear();
    top = 0;
    writeLayer = -1;
    publishUndo();
}

void Looper::publishUndo()
{
    undoable = top;
    redoable = (int) stack.size() - top;
}

void Looper::prepare (double sampleRate, int)
{
    const ScopedLock al (allocLock);
    const SpinLock::ScopedLockType sl (bufferLock);
    if (sampleRate <= 0.0 || (sampleRate == sr && capacity > 0))
        return;

    allocate (sampleRate, maxSecs.load());
}

void Looper::setMaxSeconds (double seconds)
{
    seconds = jlimit (30.0, 600.0, seconds);
    if (seconds == maxSecs.load())
        return;

    maxSecs = seconds;
    const ScopedLock al (allocLock);
    const SpinLock::ScopedLockType sl (bufferLock);
    if (sr > 0.0)
        allocate (sr, seconds);   // the audio thread skips blocks while this runs
}

void Looper::allocate (double newRate, double seconds)
{
    // the loop as you hear it (base + overdubs that are on), unless it is still being recorded (no loop yet)
    AudioBuffer<float> kept;
    const auto s = (State) state.load();
    const int oldLen = loopLength.load();
    if (oldLen > 0 && sr > 0.0 && s != State::recording && s != State::empty)
    {
        kept.setSize (2, oldLen);
        for (int c = 0; c < 2; ++c)
        {
            kept.copyFrom (c, 0, base, c, 0, oldLen);
            for (int k = 0; k < numLayers; ++k)
                if (layerOn[(size_t) k])
                    kept.addFrom (c, 0, layers[(size_t) k], c, 0, oldLen);
        }

        if (const double ratio = sr / newRate; std::abs (ratio - 1.0) > 1.0e-6)
        {
            AudioBuffer<float> resampled (2, jmax (1, (int) (oldLen / ratio)));
            for (int c = 0; c < 2; ++c)
            {
                LagrangeInterpolator interp;
                interp.process (ratio, kept.getReadPointer (c), resampled.getWritePointer (c),
                                resampled.getNumSamples(), oldLen, 0);
            }
            kept = std::move (resampled);
        }
    }

    sr = newRate;
    capacity = (int) (seconds * sr) + 1;
    base.setSize (2, capacity, false, true, false);
    for (auto& l : layers)
        l.setSize (2, capacity, false, true, false);
    base.clear();
    for (auto& l : layers)
        l.clear();

    const int newLen = jmin (kept.getNumSamples(), capacity);
    if (newLen >= (int) (0.1 * sr))
    {
        for (int c = 0; c < 2; ++c)
            base.copyFrom (c, 0, kept, c, 0, newLen);
        loopLength = newLen;
        if (newLen < kept.getNumSamples())
            bars = 0;   // cut: no longer whole bars
        state = (int) State::stopped;
    }
    else
    {
        state = (int) State::empty;
        loopLength = 0;
        bars = 0;
    }

    playPos = recPos = 0;
    armed = Arm::none;
    waiting = beatsToStart = 0;
    resetLayers();
    blendRemaining = 0;
    playGain = 0.0f;
    stopping = false;
    closeAt = -1;
    stopWhenClosed = false;
}

//==============================================================================
// Audio thread

int Looper::lockedLength (int recorded) const
{
    const double bpm = Tempo::get().getBpm();
    const double barSamples = sr * 60.0 / jmax (20.0, bpm) * Metronome::get().getBeats();
    if (barSamples <= 0.0)
        return recorded;

    // whole bars: round up, unless you pressed just after a bar line (then a few ms are cut)
    int whole = jmax (1, (int) std::floor (recorded / barSamples));
    if (recorded - whole * barSamples > barSamples * 0.15)
        ++whole;
    while (whole > 1 && whole * barSamples > capacity - 2)
        --whole;
    return (int) std::round (whole * barSamples);
}

bool Looper::closeFree (int lateSamples)
{
    if (closeAt > 0)
        return false;   // already recording on to a trimmed end

    const int recorded = recPos.load();
    const int trim = (int) std::round (endTrimMs.load() * 0.001 * sr);
    int at = jmax (0, recorded - jmax (0, lateSamples)) + trim;

    if (at > recorded)
    {
        if (at < capacity)
        {
            closeAt = at;   // record on a little; the audio loop closes it there
            return false;
        }
        at = recorded;
    }

    closeLoop (at, recorded);
    return true;
}

void Looper::closeLoop (int length, int recorded)
{
    if (length < (int) (0.1 * sr))   // a stray double tap: nothing worth looping
    {
        handle (cmdClear);
        return;
    }

    loopLength = length;
    // what was recorded past the end is already the start of the next pass: play on from there, in time
    playPos = jlimit (0, length - 1, recorded - length);
    state = (int) State::playing;

    // the join: the end of the loop flows into its start. What was recorded past the end (a press that came late,
    // a negative trim, a bar line just passed) is crossfaded in now; the rest blends with what is played live
    // while the loop plays its first ms.
    blendLength = jmin ((int) (joinMs.load() * 0.001 * sr), length / 4);
    const int pre = jlimit (0, blendLength, recorded - length);
    for (int c = 0; c < 2; ++c)
    {
        auto* d = base.getWritePointer (c);
        for (int i = 0; i < pre; ++i)
        {
            const float g = (float) i / (float) blendLength;
            d[i] = d[i] * g + d[length + i] * (1.0f - g);
        }
    }
    blendFrom = pre;
    blendRemaining = blendLength - pre;
    playGain = 1.0f;
    stopping = false;
    closeAt = -1;
    resetLayers();

    if (locked())
    {
        const double barSamples = sr * 60.0 / jmax (20.0, Tempo::get().getBpm()) * Metronome::get().getBeats();
        bars = jmax (1, (int) std::round (length / barSamples));
    }
    else
    {
        bars = 0;
    }
}

void Looper::doCleaning (int maxSamples)
{
    const int len = loopLength.load();

    while (! jobs.empty() && maxSamples > 0)
    {
        auto& job = jobs.front();
        const int count = jmin (maxSamples, len - job.pos);
        auto& layer = layers[(size_t) job.layer];

        for (int c = 0; c < 2 && count > 0; ++c)
        {
            auto* l = layer.getWritePointer (c, job.pos);
            if (job.merge)
                FloatVectorOperations::add (base.getWritePointer (c, job.pos), l, count);
            FloatVectorOperations::clear (l, count);
        }

        job.pos += jmax (0, count);
        maxSamples -= jmax (0, count);

        if (job.pos >= len)
        {
            layerOn[(size_t) job.layer] = false;
            use[(size_t) job.layer] = LayerUse::free;
            jobs.erase (jobs.begin());
        }
    }
}

void Looper::startOverdub()
{
    // undone overdubs are thrown away (cleared bit by bit)
    for (int i = top; i < (int) stack.size(); ++i)
    {
        use[(size_t) stack[(size_t) i]] = LayerUse::cleaning;
        jobs.push_back ({ stack[(size_t) i], false, 0 });
    }
    stack.resize ((size_t) top);

    // more overdubs than undo levels: the oldest is folded into the loop (it keeps playing until it is)
    if ((int) stack.size() >= undoLevels)
    {
        use[(size_t) stack.front()] = LayerUse::cleaning;
        jobs.push_back ({ stack.front(), true, 0 });
        stack.erase (stack.begin());
    }

    int free = -1;
    for (int k = 0; k < numLayers && free < 0; ++k)
        if (use[(size_t) k] == LayerUse::free)
            free = k;

    if (free < 0)   // only after very quick overdubs: finish the cleaning now
    {
        doCleaning (std::numeric_limits<int>::max());
        for (int k = 0; k < numLayers && free < 0; ++k)
            if (use[(size_t) k] == LayerUse::free)
                free = k;
    }

    if (free < 0)
        return;

    use[(size_t) free] = LayerUse::kept;
    layerOn[(size_t) free] = true;
    stack.push_back (free);
    top = (int) stack.size();
    writeLayer = free;
    state = (int) State::overdubbing;
    undoable = 0;   // not while overdubbing
    redoable = 0;
}

void Looper::endOverdub()
{
    state = (int) State::playing;
    writeLayer = -1;
    publishUndo();
}

void Looper::handle (int command, int lateSamples)
{
    const auto s = (State) state.load();

    // waiting for the bar line: REC / PLAY / STOP again cancels, CLEAR clears
    if (armed != Arm::none && (command == cmdMain || command == cmdStop || command == cmdClear))
    {
        armed = Arm::none;
        waiting = 0;
        beatsToStart = 0;
        countInRequested = false;
        if (command != cmdClear)
            return;
    }

    switch (command)
    {
        case cmdMain:
            if (s == State::empty && syncToClick.load())       arm (Arm::record);
            else if (s == State::empty)                        { recPos = 0; closeAt = -1; stopWhenClosed = false; state = (int) State::recording; }
            else if (s == State::stopped && syncToClick.load()) arm (Arm::play);
            else if (s == State::recording)
            {
                if (locked())
                {
                    stopWhenClosed = false;   // PLAY after a pending STOP: play on at the bar line instead
                    closeAt = lockedLength (recPos.load());
                    if (closeAt <= recPos.load())
                        closeLoop (closeAt, recPos.load());   // just past a bar line: close now (the extra ms blend into the start)
                }
                else
                {
                    closeFree (lateSamples);   // where it was pressed, plus the end trim
                }
            }
            else if (s == State::playing)        startOverdub();
            else if (s == State::overdubbing)    endOverdub();
            else if (s == State::stopped)        { playPos = 0; stopping = false; state = (int) State::playing; }
            break;

        case cmdStop:
            if (s == State::recording)
            {
                if (locked())
                {
                    // locked to the tempo: keep recording to the bar line (whole bars), then stop there
                    closeAt = lockedLength (recPos.load());
                    if (closeAt > recPos.load())
                    {
                        stopWhenClosed = true;
                        break;
                    }
                    closeLoop (closeAt, recPos.load());   // just past a bar line: close now (the extra ms blend into the start)
                }
                else
                {
                    if (! closeFree (lateSamples))
                    {
                        stopWhenClosed = true;   // trimmed past now: stop once it closes
                        break;
                    }
                }

                if ((State) state.load() == State::playing) { state = (int) State::stopped; stopping = true; }
            }
            else if (s == State::playing || s == State::overdubbing)
            {
                if (s == State::overdubbing) endOverdub();
                state = (int) State::stopped;
                stopping = true;   // fades out, then goes back to the top
            }
            else if (s == State::stopped && syncToClick.load())
            {
                arm (Arm::play);
            }
            else if (s == State::stopped)
            {
                playPos = 0;
                stopping = false;
                state = (int) State::playing;
            }
            break;

        case cmdClear:
            muted = false;
            state = (int) State::empty;
            loopLength = playPos = recPos = bars = 0;
            resetLayers();
            blendRemaining = 0;
            playGain = 0.0f;
            stopping = false;
            closeAt = -1;
            stopWhenClosed = false;
            break;

        case cmdUndo:
            if (s == State::overdubbing)
                endOverdub();
            if (top > 0)
            {
                --top;
                layerOn[(size_t) stack[(size_t) top]] = false;
                publishUndo();
            }
            break;

        case cmdRedo:
            if ((State) state.load() != State::overdubbing && top < (int) stack.size())
            {
                layerOn[(size_t) stack[(size_t) top]] = true;
                ++top;
                publishUndo();
            }
            break;

        default:
            break;
    }
}

void Looper::process (AudioBuffer<float>& buffer, bool audible, double ppqStart)
{
    const SpinLock::ScopedTryLockType tl (bufferLock);
    if (! tl.isLocked() || capacity == 0)
        return;

    blockPpq = ppqStart;
    const int n = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();

    // Command timing: a command pressed during the previous block happens at the same point of this one (one block
    // later, but sample-exact - the start and end of a loop are no longer rounded to a block each). One pressed
    // before that (a switch that fires on release, a busy message thread) is late: closing the first recording
    // then goes back to where it was pressed. Synced to the click, the bar line does the timing.
    const double nowMs = Time::getMillisecondCounterHiRes();
    const double sinceMs = nowMs - lastBlockMs;
    const bool timed = lastBlockMs > 0.0 && n > 0 && sr > 0.0 && sinceMs > 0.0 && sinceMs < 3000.0 * n / sr
                       && ! syncToClick.load();
    const double prevMs = lastBlockMs;
    lastBlockMs = nowMs;

    struct Timed { int command = 0, offset = 0; };
    std::array<Timed, 64> due;
    int numDue = 0;
    {
        const auto scope = fifo.read (fifo.getNumReady());
        auto take = [&] (int start, int count)
        {
            for (int k = 0; k < count; ++k)
            {
                const int command = commands[(size_t) (start + k)];
                const double at = timed ? (commandTimes[(size_t) (start + k)] - prevMs) / sinceMs * n : 0.0;
                const int offset = (int) std::floor (at);
                if (offset <= 0 || n <= 0)
                    handle (command, jlimit (0, (int) (2.0 * sr), -offset));   // now (late by -offset samples)
                else
                    due[(size_t) numDue++] = { command, jmin (offset, n - 1) };
            }
        };
        take (scope.startIndex1, scope.blockSize1);
        take (scope.startIndex2, scope.blockSize2);
    }

    if (! saving.load())
        doCleaning (16384);

    if (n <= 0 || numCh <= 0)
        return;

    float* outL = buffer.getWritePointer (0);
    float* outR = numCh > 1 ? buffer.getWritePointer (1) : nullptr;

    float* bL = base.getWritePointer (0);
    float* bR = base.getWritePointer (1);
    std::array<float*, numLayers> lL {}, lR {};
    for (int k = 0; k < numLayers; ++k)
    {
        lL[(size_t) k] = layers[(size_t) k].getWritePointer (0);
        lR[(size_t) k] = layers[(size_t) k].getWritePointer (1);
    }

    const float level = Decibels::decibelsToGain (levelDb.load(), -60.0f);
    const float gainCoef = 1.0f - std::exp (-1.0f / (float) (0.005 * sr));
    int pos = playPos.load(), rp = recPos.load();

    // sync to click: the sample of this block where the waited-for bar line falls (-1: not in this block)
    int startAt = -1;
    if (armed != Arm::none)
    {
        const double perSample = Tempo::get().getBpm() / 60.0 / sr;
        if (ppqStart < 0.0 || perSample <= 0.0)
        {
            startAt = 0;
        }
        else
        {
            const auto& met = Metronome::get();
            const int perBar = jmax (1, met.getBeats());

            if (armTarget < 0.0)
            {
                // bar lines of the click (or of the plain tempo grid when the click is off)
                const int64 anchor = met.isRunning() ? met.getBarAnchor() : 0;
                if (anchor >= 0)
                {
                    const double from = armPpq + (armCountIn ? 1.0 : 0.0);   // count-in: not the bar the click starts on
                    const double k = std::ceil (((from - (double) anchor) / perBar) - 1.0e-9);
                    armTarget = (double) anchor + k * perBar;
                }
            }

            if (armTarget >= 0.0)
            {
                const double offset = (armTarget - ppqStart) / perSample;
                if (offset < (double) n)
                    startAt = jlimit (0, n - 1, (int) std::floor (offset));
                beatsToStart = jmax (0, (int) std::ceil (armTarget - ppqStart - 1.0e-9));
            }
        }
    }

    int nextDue = 0;

    for (int i = 0; i < n; ++i)
    {
        // a command pressed at this point of the previous block
        while (nextDue < numDue && due[(size_t) nextDue].offset <= i)
        {
            playPos = pos;
            recPos = rp;
            handle (due[(size_t) nextDue++].command);
            pos = playPos.load();
            rp = recPos.load();   // cleared when it was too short
            rp = recPos.load();
        }

        if (i == startAt)
        {
            // the bar line: the waited-for recording / playback starts on beat 1
            if (armed == Arm::record)
            {
                rp = 0;
                closeAt = -1;
                stopWhenClosed = false;
                state = (int) State::recording;
            }
            else if (armed == Arm::play && loopLength.load() > 0)
            {
                pos = 0;
                stopping = false;
                state = (int) State::playing;
            }
            armed = Arm::none;
            waiting = 0;
            beatsToStart = 0;
        }

        const float inL = outL[i];
        const float inR = outR != nullptr ? outR[i] : inL;
        const auto s = (State) state.load (std::memory_order_relaxed);

        if (s == State::recording)
        {
            const int limit = closeAt > 0 ? jmin (closeAt, capacity) : capacity;
            if (rp < limit)
            {
                bL[rp] = inL;
                bR[rp] = inR;
                for (int k = 0; k < numLayers; ++k)
                    lL[(size_t) k][rp] = lR[(size_t) k][rp] = 0.0f;   // layers start clean over the loop
                ++rp;
                continue;
            }

            recPos = rp;
            closeLoop (rp, rp);   // the bar ended (locked), the trimmed end came or the buffer is full: it closes by itself
            pos = playPos.load();
            rp = recPos.load();   // cleared when it was too short
            if (stopWhenClosed && (State) state.load() == State::playing)
            {
                state = (int) State::stopped;   // STOP was pressed before the bar line
                stopping = true;
            }
            stopWhenClosed = false;
            continue;
        }

        const int len = loopLength.load (std::memory_order_relaxed);
        const bool running = s == State::playing || s == State::overdubbing;
        playGain += ((running ? 1.0f : 0.0f) - playGain) * gainCoef;
        muteGain += ((muted.load (std::memory_order_relaxed) ? 0.0f : 1.0f) - muteGain) * gainCoef;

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
        if (blendRemaining > 0 && pos >= blendFrom && pos < blendLength)
        {
            const float g = (float) pos / (float) blendLength;
            bL[pos] = bL[pos] * g + inL * (1.0f - g);
            bR[pos] = bR[pos] * g + inR * (1.0f - g);
            --blendRemaining;
        }

        float pl = bL[pos], pr = bR[pos];
        for (int k = 0; k < numLayers; ++k)
            if (layerOn[(size_t) k])
            {
                pl += lL[(size_t) k][pos];
                pr += lR[(size_t) k][pos];
            }

        if (s == State::overdubbing && writeLayer >= 0)
        {
            lL[(size_t) writeLayer][pos] += inL;
            lR[(size_t) writeLayer][pos] += inR;
        }

        if (audible)
        {
            outL[i] += pl * level * playGain * muteGain;
            if (outR != nullptr)
                outR[i] += pr * level * playGain * muteGain;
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
        // the loop keeps playing: bufferLock is held only for a moment, which also waits for the running block to
        // end - after it, no layer is folded or cleared until 'saving' is off again
        const ScopedLock al (allocLock);
        saving = true;
        int len = 0;
        std::array<bool, numLayers> on {};
        {
            const SpinLock::ScopedLockType sl (bufferLock);
            len = loopLength.load();
            on = layerOn;
        }
        if (len <= 0)
        {
            saving = false;
            return "There is no loop to save.";
        }

        rate = sr;
        copy.setSize (2, len);
        for (int c = 0; c < 2; ++c)
        {
            copy.copyFrom (c, 0, base, c, 0, len);
            for (int k = 0; k < numLayers; ++k)
                if (on[(size_t) k])   // a layer being folded in is still on: the loop as you hear it
                    copy.addFrom (c, 0, layers[(size_t) k], c, 0, len);
        }
        saving = false;
    }

    // a whole-bar loop carries its tempo: bars x beats per bar over its exact length
    StringPairArray meta;
    if (const int numBars = bars.load(); numBars > 0 && copy.getNumSamples() > 0)
    {
        const int perBar = Metronome::get().getBeats();
        const double seconds = copy.getNumSamples() / rate;
        meta.set (WavAudioFormat::acidOneShot, "0");
        meta.set (WavAudioFormat::acidRootSet, "0");
        meta.set (WavAudioFormat::acidStretch, "1");
        meta.set (WavAudioFormat::acidDiskBased, "0");
        meta.set (WavAudioFormat::acidizerFlag, "0");
        meta.set (WavAudioFormat::acidRootNote, "60");
        meta.set (WavAudioFormat::acidBeats, String (numBars * perBar));
        meta.set (WavAudioFormat::acidNumerator, String (perBar));
        meta.set (WavAudioFormat::acidDenominator, "4");
        meta.set (WavAudioFormat::acidTempo, String ((double) (numBars * perBar) * 60.0 / seconds, 4));
    }

    // written to a temporary file and checked: a full disk gives an error, and never costs an older file
    const auto failed = "Could not write " + file.getFullPathName() + " - is the disk full?";
    file.getParentDirectory().createDirectory();
    TemporaryFile temp (file);
    {
        auto stream = std::make_unique<FileOutputStream> (temp.getFile());
        if (! stream->openedOk())
            return failed;

        WavAudioFormat wav;
        std::unique_ptr<AudioFormatWriter> writer (wav.createWriterFor (stream.get(), rate, 2, 24, meta, 0));
        if (writer == nullptr)
            return failed;

        auto* out = stream.release();   // the writer owns it now
        if (! writer->writeFromAudioSampleBuffer (copy, 0, copy.getNumSamples()) || ! writer->flush())
            return failed;
        out->flush();
        if (out->getStatus().failed())
            return failed;
    }

    if (temp.getFile().getSize() < (int64) copy.getNumSamples() * 6 || ! temp.overwriteTargetFileWithTemporary())   // 2 x 24 bit
        return failed;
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

    const int fileBars = barsFromMetadata (reader->metadataValues).first;
    const auto fileLen = (int) jmin<int64> (reader->lengthInSamples, (int64) (maxSecs.load() * reader->sampleRate));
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
    bars = fileBars;   // a loop saved with its bars stays a whole-bar loop
    armed = Arm::none;
    waiting = beatsToStart = 0;
    state = (int) State::stopped;
    resetLayers();
    blendRemaining = 0;
    playGain = 0.0f;
    stopping = false;
    closeAt = -1;
    stopWhenClosed = false;
    return {};
}
