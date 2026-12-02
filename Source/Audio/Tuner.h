#pragma once
#include "Common.h"

/** Chromatic tuner. The input stage pushes the (pre-gate) guitar signal into a lock-free FIFO while the tuner is
    open; the message thread analyses it with the YIN pitch detector at the UI rate. */
class Tuner final
{
public:
    static Tuner& get()
    {
        static Tuner t;
        return t;
    }

    void setActive (bool a)                     { active = a; }
    bool isActive() const noexcept              { return active.load(); }

    float getReferenceHz() const noexcept       { return referenceHz; }
    void setReferenceHz (float hz)              { referenceHz = jlimit (415.0f, 466.0f, hz); }

    /** Audio thread. Decimates to ~12 kHz with a boxcar average and queues the result. */
    void push (const float* samples, int n, double sampleRate)
    {
        if (! active.load())
            return;

        const int factor = jmax (1, roundToInt (sampleRate / 12000.0));
        rate = sampleRate / factor;

        for (int i = 0; i < n; ++i)
        {
            acc += samples[i];
            if (++accCount >= factor)
            {
                const float v = acc / (float) factor;
                acc = 0.0f;
                accCount = 0;

                int s1, n1, s2, n2;
                fifo.prepareToWrite (1, s1, n1, s2, n2);
                if (n1 > 0)       ring[(size_t) s1] = v;
                else if (n2 > 0)  ring[(size_t) s2] = v;
                fifo.finishedWrite (n1 + n2);
            }
        }
    }

    struct Reading
    {
        bool valid = false;
        float hz = 0.0f;
        int midiNote = 0;
        float cents = 0.0f;     // -50 .. +50
        String noteName;        // "E", "F#"
        int octave = 0;
        float levelDb = -100.0f;
    };

    /** Message thread, ~20-30 times a second. */
    Reading analyse()
    {
        // drain the FIFO into the analysis window
        int s1, n1, s2, n2;
        const int ready = fifo.getNumReady();
        fifo.prepareToRead (ready, s1, n1, s2, n2);
        auto append = [this] (int start, int count)
        {
            for (int i = 0; i < count; ++i)
            {
                window[(size_t) windowPos] = ring[(size_t) (start + i)];
                windowPos = (windowPos + 1) % windowSize;
                ++filled;
            }
        };
        append (s1, n1);
        append (s2, n2);
        fifo.finishedRead (n1 + n2);

        Reading r;
        if (filled < windowSize)
            return r;

        // linearise the circular window
        std::array<float, windowSize> x;
        for (int i = 0; i < windowSize; ++i)
            x[(size_t) i] = window[(size_t) ((windowPos + i) % windowSize)];

        float sum = 0.0f;
        for (auto v : x) sum += v * v;
        r.levelDb = Decibels::gainToDecibels (std::sqrt (sum / windowSize), -100.0f);
        if (r.levelDb < -52.0f)
            return r;

        const double sr = rate.load();
        const int maxTau = jmin (windowSize / 2 - 2, (int) (sr / 25.0));
        const int minTau = jmax (2, (int) (sr / 1400.0));
        const int w = windowSize - maxTau - 1;

        // YIN: cumulative mean normalised difference
        std::vector<float> d ((size_t) maxTau + 2, 1.0f);
        double running = 0.0;
        for (int tau = 1; tau <= maxTau; ++tau)
        {
            double diff = 0.0;
            for (int i = 0; i < w; ++i)
            {
                const float delta = x[(size_t) i] - x[(size_t) (i + tau)];
                diff += delta * delta;
            }
            running += diff;
            d[(size_t) tau] = running > 0.0 ? (float) (diff * tau / running) : 1.0f;
        }

        int best = -1;
        for (int tau = minTau; tau < maxTau; ++tau)
            if (d[(size_t) tau] < 0.12f)
            {
                while (tau + 1 < maxTau && d[(size_t) tau + 1] < d[(size_t) tau])
                    ++tau;
                best = tau;
                break;
            }

        if (best < 0)
            return r;

        // parabolic interpolation
        double t = best;
        const float a = d[(size_t) best - 1], b = d[(size_t) best], c = d[(size_t) best + 1];
        const float denom = a - 2.0f * b + c;
        if (std::abs (denom) > 1.0e-6f)
            t += 0.5 * (a - c) / denom;

        const float hz = (float) (sr / t);
        const float smoothed = lastHz > 0.0f && std::abs (hz - lastHz) / lastHz < 0.03f ? lastHz + (hz - lastHz) * 0.35f : hz;
        lastHz = smoothed;

        const float noteF = 69.0f + 12.0f * std::log2 (smoothed / referenceHz);
        r.midiNote = roundToInt (noteF);
        r.cents = (noteF - (float) r.midiNote) * 100.0f;
        r.hz = smoothed;
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        r.noteName = names[((r.midiNote % 12) + 12) % 12];
        r.octave = r.midiNote / 12 - 1;
        r.valid = true;
        return r;
    }

    void reset()
    {
        fifo.reset();
        filled = 0;
        lastHz = 0.0f;
    }

private:
    Tuner() = default;

    static constexpr int fifoSize = 16384, windowSize = 2048;
    std::atomic<bool> active { false };
    std::atomic<double> rate { 12000.0 };
    float referenceHz = 440.0f;

    AbstractFifo fifo { fifoSize };
    std::array<float, fifoSize> ring {};
    float acc = 0.0f;
    int accCount = 0;

    std::array<float, windowSize> window {};
    int windowPos = 0, filled = 0;
    float lastHz = 0.0f;
};
