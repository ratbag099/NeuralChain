#pragma once
#include "Common.h"

/** The tempo the hosted plugins see (tempo-synced delays, modulation).

    Sources, newest wins: MIDI clock from a controller (e.g. the Live Logic's internal clock, which has its own tap
    switch), TAP in the metronome panel, a preset that stores the metronome, or the DAW (plugin version). Every module gets the same play head
    (see SlotProcessor::processBlock), so all plugins share one tempo. */
class Tempo final : public AudioPlayHead
{
public:
    static Tempo& get()
    {
        static Tempo t;
        return t;
    }

    double getBpm() const noexcept              { return bpm.load(); }
    /** Position on the shared beat grid (quarter notes since start). */
    double getPpq() const noexcept              { return ppq.load(); }
    void setBpm (double b)                      { bpm = jlimit (30.0, 300.0, b); }
    bool isFromMidiClock() const noexcept       { return Time::getMillisecondCounter() - lastClockMs.load() < 1500; }

    /** Tap tempo (message thread). Returns true when the tempo changed. */
    bool tap()
    {
        const auto now = Time::getMillisecondCounterHiRes();
        if (now - lastTap > 2000.0)
            taps.clear();

        lastTap = now;
        taps.push_back (now);
        if (taps.size() > 5)
            taps.erase (taps.begin());

        if (taps.size() < 2)
            return false;

        const double avg = (taps.back() - taps.front()) / (double) (taps.size() - 1);
        setBpm (60000.0 / avg);
        return true;
    }

    /** MIDI clock tick (24 per quarter note). Any thread. */
    void clockTick (double timeMs)
    {
        const double prev = lastTickMs.exchange (timeMs);
        lastClockMs = Time::getMillisecondCounter();

        const double dt = timeMs - prev;
        if (dt <= 0.0 || dt > 250.0)
            return;

        // smooth over ~one beat
        const double instant = 60000.0 / (dt * 24.0);
        double cur = clockBpm.load();
        cur = cur <= 0.0 ? instant : cur + (instant - cur) * 0.08;
        clockBpm = cur;

        if (++tickCount % 24 == 0)
            setBpm (std::round (cur * 10.0) / 10.0);
    }

    /** Called once per audio block by the master stage. */
    void advance (int numSamples, double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 48000.0;
        const double beats = (double) numSamples / sr * bpm.load() / 60.0;
        ppq = ppq.load() + beats;
        samples += numSamples;
    }

    Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setBpm (bpm.load());
        info.setTimeSignature (TimeSignature { 4, 4 });
        info.setIsPlaying (true);
        info.setTimeInSamples (samples.load());
        info.setTimeInSeconds ((double) samples.load() / sr);
        const double p = ppq.load();
        info.setPpqPosition (p);
        info.setPpqPositionOfLastBarStart (std::floor (p / 4.0) * 4.0);
        return info;
    }

private:
    Tempo() = default;

    std::atomic<double> bpm { 120.0 }, ppq { 0.0 }, lastTickMs { 0.0 }, clockBpm { 0.0 };
    std::atomic<int64> samples { 0 };
    std::atomic<uint32> lastClockMs { 0 };
    std::atomic<int> tickCount { 0 };
    double sr = 48000.0;
    double lastTap = 0.0;
    std::vector<double> taps;
};
