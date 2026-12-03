#pragma once
#include "Common.h"
#include <complex>

/** Global EQ on the main output (after the master level, before the looper and the recorder): low cut, bass shelf,
    mid peak, treble shelf, high cut. For the room / PA, so it is not part of any preset - kept in the app settings. */
class OutputEq final
{
public:
    static OutputEq& get()
    {
        static OutputEq e;
        return e;
    }

    struct Settings
    {
        bool on = false;
        float lowCutHz = 0.0f;       // 0 = off, else 20 .. 300
        float bassDb = 0.0f;         // shelf at 100 Hz
        float midDb = 0.0f, midHz = 800.0f;
        float trebleDb = 0.0f;       // shelf at 5 kHz
        float highCutHz = 0.0f;      // 0 = off, else 2 .. 20 kHz
    };

    Settings getSettings() const
    {
        const SpinLock::ScopedLockType sl (lock);
        return settings;
    }

    void setSettings (const Settings& s)
    {
        {
            const SpinLock::ScopedLockType sl (lock);
            settings = s;
        }
        ++version;
    }

    /** Settings as text for the app settings file ("on lowCut bass mid midHz treble highCut"). */
    static String toText (const Settings& s)
    {
        return String (s.on ? 1 : 0) + " " + String (s.lowCutHz) + " " + String (s.bassDb) + " " + String (s.midDb) + " "
               + String (s.midHz) + " " + String (s.trebleDb) + " " + String (s.highCutHz);
    }

    static Settings fromText (const String& t)
    {
        Settings s;
        auto v = StringArray::fromTokens (t, " ", "");
        if (v.size() >= 7)
        {
            s.on = v[0].getIntValue() != 0;
            s.lowCutHz = jlimit (0.0f, 300.0f, v[1].getFloatValue());
            s.bassDb = jlimit (-12.0f, 12.0f, v[2].getFloatValue());
            s.midDb = jlimit (-12.0f, 12.0f, v[3].getFloatValue());
            s.midHz = jlimit (200.0f, 5000.0f, v[4].getFloatValue());
            s.trebleDb = jlimit (-12.0f, 12.0f, v[5].getFloatValue());
            s.highCutHz = jlimit (0.0f, 20000.0f, v[6].getFloatValue());
        }
        return s;
    }

    // Audio thread
    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 48000.0;
        seen = -1;
    }

    void process (AudioBuffer<float>& buffer)
    {
        const int v = version.load();
        if (v != seen)
        {
            Settings s;
            {
                const SpinLock::ScopedTryLockType sl (lock);
                if (! sl.isLocked())
                    return;         // being changed right now: next block
                s = settings;
            }
            seen = v;
            update (s);
        }

        if (! enabled)
            return;

        const int numCh = jmin (2, buffer.getNumChannels()), n = buffer.getNumSamples();
        for (int b = 0; b < numBands; ++b)
            if (active[(size_t) b])
                for (int c = 0; c < numCh; ++c)
                    filters[(size_t) b][(size_t) c].processSamples (buffer.getWritePointer (c), n);
    }

    /** The response (dB) at a frequency, for the curve in the panel (message thread). */
    static float responseDb (const Settings& s, double hz, double sampleRate = 48000.0)
    {
        if (! s.on)
            return 0.0f;
        double mag = 1.0;
        for (auto& c : coefficientsFor (s, sampleRate))
            if (c.second)
                mag *= magnitude (c.first, hz, sampleRate);
        return (float) Decibels::gainToDecibels (mag, -60.0);
    }

private:
    static constexpr int numBands = 5;

    static std::array<std::pair<IIRCoefficients, bool>, numBands> coefficientsFor (const Settings& s, double rate)
    {
        const double nyq = rate * 0.45;
        auto gain = [] (float db) { return Decibels::decibelsToGain (db); };
        return { std::make_pair (IIRCoefficients::makeHighPass (rate, jlimit (10.0, nyq, (double) jmax (20.0f, s.lowCutHz)), 0.707), s.lowCutHz >= 20.0f),
                 std::make_pair (IIRCoefficients::makeLowShelf (rate, 100.0, 0.7, gain (s.bassDb)), std::abs (s.bassDb) > 0.05f),
                 std::make_pair (IIRCoefficients::makePeakFilter (rate, jlimit (20.0, nyq, (double) s.midHz), 0.8, gain (s.midDb)), std::abs (s.midDb) > 0.05f),
                 std::make_pair (IIRCoefficients::makeHighShelf (rate, jmin (5000.0, nyq), 0.7, gain (s.trebleDb)), std::abs (s.trebleDb) > 0.05f),
                 std::make_pair (IIRCoefficients::makeLowPass (rate, jlimit (100.0, nyq, (double) jmax (2000.0f, s.highCutHz)), 0.707),
                                 s.highCutHz >= 2000.0f && s.highCutHz < 19999.0f) };
    }

    static double magnitude (const IIRCoefficients& c, double hz, double rate)
    {
        const std::complex<double> z = std::polar (1.0, -MathConstants<double>::twoPi * hz / rate);
        const auto* k = c.coefficients;    // b0 b1 b2 a1 a2 (normalised)
        const auto num = (double) k[0] + (double) k[1] * z + (double) k[2] * z * z;
        const auto den = 1.0 + (double) k[3] * z + (double) k[4] * z * z;
        return std::abs (num / den);
    }

    void update (const Settings& s)
    {
        const bool wasOn = enabled;
        enabled = s.on;
        const auto coefs = coefficientsFor (s, sr);
        for (int b = 0; b < numBands; ++b)
        {
            const bool was = active[(size_t) b];
            active[(size_t) b] = coefs[(size_t) b].second;
            for (auto& f : filters[(size_t) b])
            {
                f.setCoefficients (coefs[(size_t) b].first);
                if (! was || ! wasOn)
                    f.reset();
            }
        }
    }

    mutable SpinLock lock;
    Settings settings;
    std::atomic<int> version { 0 };

    // audio thread
    int seen = -1;
    double sr = 48000.0;
    bool enabled = false;
    std::array<bool, numBands> active {};
    std::array<std::array<IIRFilter, 2>, numBands> filters;
};

/** Measures how loud the output plays while you play (gated RMS: quiet moments do not count), to match the level of
    presets. Message thread: start(), read(), stop(). Audio thread: process(). */
class LevelMatch final
{
public:
    static LevelMatch& get()
    {
        static LevelMatch m;
        return m;
    }

    void start()
    {
        measuring = false;
        sum = 0.0;
        playedSamples = 0;
        measuring = true;
    }
    void stop()                         { measuring = false; }
    bool isMeasuring() const            { return measuring.load(); }

    void prepare (double sampleRate)    { rate = sampleRate > 0.0 ? sampleRate : 48000.0; }

    /** Seconds of playing measured so far and their RMS level (dBFS). */
    std::pair<double, float> read() const
    {
        const auto n = playedSamples.load();
        const double sampleRate = rate.load();
        if (n <= 0 || sampleRate <= 0.0)
            return { 0.0, -100.0f };
        return { (double) n / sampleRate, Decibels::gainToDecibels ((float) std::sqrt (sum.load() / (double) n), -100.0f) };
    }

    void process (const AudioBuffer<float>& buffer)
    {
        if (! measuring.load())
            return;
        const int n = buffer.getNumSamples(), numCh = jmin (2, buffer.getNumChannels());
        if (n <= 0 || numCh <= 0)
            return;
        double ms = 0.0;
        for (int c = 0; c < numCh; ++c)
        {
            const float r = buffer.getRMSLevel (c, 0, n);
            ms += (double) r * r;
        }
        ms /= numCh;
        if (ms < 1.0e-5)                // below -50 dBFS: not playing
            return;
        sum.store (sum.load() + ms * n);
        playedSamples.store (playedSamples.load() + n);
    }

private:
    std::atomic<bool> measuring { false };
    std::atomic<double> sum { 0.0 };
    std::atomic<int64> playedSamples { 0 };
    std::atomic<double> rate { 48000.0 };
};
