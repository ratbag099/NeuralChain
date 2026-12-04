#include "Audio/Metronome.h"
#include "Audio/Tempo.h"
#include "Settings/AppSettings.h"

Metronome::Settings Metronome::getSettings() const
{
    Settings s;
    s.bpm = Tempo::get().getBpm();
    s.beats = beats.load();
    s.accent = accent.load();
    s.volume = volume.load();
    s.sound = sound.load();
    return s;
}

void Metronome::applySettings (const Settings& s)
{
    setBeats (s.beats);
    setAccent (s.accent);
    setVolume (s.volume);
    setSound (s.sound);
    if (! Tempo::get().isFromMidiClock())
        Tempo::get().setBpm (s.bpm);
}

void Metronome::loadFromSettings()
{
    auto& a = AppSettings::get();
    Settings s;
    s.bpm = (double) a.getValue ("metBpm", 120.0);
    s.beats = (int) a.getValue ("metBeats", 4);
    s.accent = (bool) a.getValue ("metAccent", true);
    s.volume = (float) (double) a.getValue ("metVolume", 0.6);
    s.sound = (int) a.getValue ("metSound", 0);
    applySettings (s);
    setOutputPair ((int) a.getValue ("metOutput", 0));
}

void Metronome::saveToSettings() const
{
    auto& a = AppSettings::get();
    if (! Tempo::get().isFromMidiClock())
        a.setValue ("metBpm", Tempo::get().getBpm());
    a.setValue ("metBeats", beats.load());
    a.setValue ("metAccent", accent.load());
    a.setValue ("metVolume", (double) volume.load());
    a.setValue ("metSound", sound.load());
    a.setValue ("metOutput", outputPair.load());
    a.save();
}

void Metronome::copyClickTo (AudioBuffer<float>& out)
{
    out.clear();
    if (! routedSeparately.load())
        return;

    const int n = jmin (out.getNumSamples(), clickSamples, clickBuffer.getNumSamples());
    for (int c = 0; c < jmin (2, out.getNumChannels()); ++c)
        out.copyFrom (c, 0, clickBuffer, c, 0, n);
}

//==============================================================================
void Metronome::startVoice (Voice& v, int beatInBar, double sr) const
{
    const bool high = accent.load() && beatInBar == 0;
    const double twoPi = MathConstants<double>::twoPi;

    // Level: 0 = silent, 1 = near full scale; the lower half of the range is spread over about 34 dB.
    const float vol = volume.load();
    const float level = vol <= 0.0f ? 0.0f : 0.9f * Decibels::decibelsToGain (-34.0f * (1.0f - vol));

    double f1 = 1000.0, f2 = 0.0;
    float tau = 0.012f, p2 = 0.0f;
    int ms = 80;

    switch (sound.load())
    {
        case 1:   // wood: a short knock with an inharmonic overtone
            f1 = high ? 1800.0 : 1300.0;
            f2 = f1 * 2.76;
            p2 = 0.5f;
            tau = 0.006f;
            ms = 50;
            break;

        case 2:   // bright: a sharp tick
            f1 = high ? 3000.0 : 2000.0;
            f2 = f1 * 2.0;
            p2 = 0.3f;
            tau = 0.004f;
            ms = 40;
            break;

        default:  // soft: a round beep
            f1 = high ? 1500.0 : 1000.0;
            tau = 0.012f;
            ms = 80;
            break;
    }

    v.active = true;
    v.age = 0;
    v.phase1 = v.phase2 = 0.0;
    v.inc1 = twoPi * f1 / sr;
    v.inc2 = twoPi * f2 / sr;
    v.amp = level * (accent.load() && ! high ? 0.7f : 1.0f);
    v.tau = tau;
    v.partial2 = p2;
    v.length = (int) (sr * ms * 0.001);
}

void Metronome::process (AudioBuffer<float>& buffer, double ppqStart, double ppqEnd, double sr, bool audible)
{
    const int n = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    if (n <= 0 || numCh <= 0)
        return;

    const bool on = running.load();
    if (on && ! wasRunning)
        anchorPending = true;
    wasRunning = on;
    if (restartBar.exchange (false))
        anchorPending = true;
    if (! on || anchorPending)
        anchorBeat = -1;

    // beats that start inside this block (one boundary belongs to exactly one block: [ppqStart, ppqEnd))
    int triggerAt[8];
    int triggerBeat[8];
    int numTriggers = 0;

    if (on && ppqEnd > ppqStart)
    {
        const double perSample = (ppqEnd - ppqStart) / (double) n;
        double b = std::ceil (ppqStart);

        if (anchorPending)
        {
            startBeat = (int64) b;
            anchorPending = false;
            anchorBeat = startBeat;
        }

        const int perBar = beats.load();
        for (; b < ppqEnd && numTriggers < 8; b += 1.0)
        {
            const int64 index = (int64) b - startBeat;
            triggerAt[numTriggers] = jlimit (0, n - 1, (int) ((b - ppqStart) / perSample));
            triggerBeat[numTriggers] = (int) (((index % perBar) + perBar) % perBar);
            ++numTriggers;
        }
    }

    // own outputs: the click goes into its own buffer, which the click node plays after the master
    const bool separate = routedSeparately.load() && clickBuffer.getNumSamples() >= n;
    if (separate)
    {
        clickBuffer.clear (0, n);
        clickSamples = n;
    }

    if (numTriggers == 0 && ! voice.active)
        return;

    int next = 0;
    float* left = separate ? clickBuffer.getWritePointer (0) : buffer.getWritePointer (0);
    float* right = separate ? clickBuffer.getWritePointer (1) : (numCh > 1 ? buffer.getWritePointer (1) : nullptr);

    for (int i = 0; i < n; ++i)
    {
        while (next < numTriggers && triggerAt[next] == i)
        {
            startVoice (voice, triggerBeat[next], sr);
            lastBeatInBar = triggerBeat[next];
            lastBeatMs = Time::getMillisecondCounter();
            ++next;
        }

        if (! voice.active)
            continue;

        const double t = (double) voice.age / sr;
        const float attack = jmin (1.0f, (float) (t / 0.0005));
        const float env = attack * std::exp (-(float) t / voice.tau);

        float s = (float) std::sin (voice.phase1);
        if (voice.partial2 > 0.0f)
            s = (s + voice.partial2 * (float) std::sin (voice.phase2)) / (1.0f + voice.partial2);

        voice.phase1 += voice.inc1;
        voice.phase2 += voice.inc2;
        if (++voice.age >= voice.length)
            voice.active = false;

        if (audible)
        {
            const float out = s * env * voice.amp;
            left[i] += out;
            if (right != nullptr)
                right[i] += out;
        }
    }
}
