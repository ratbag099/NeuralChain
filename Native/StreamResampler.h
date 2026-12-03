#pragma once
#include "Common.h"

/** Runs a mono process at another sample rate than the audio device (a NAM capture trained at 48 kHz on a 44.1 kHz
    interface): device rate -> process rate -> device rate, streaming, with a small fixed latency.

    process() takes a function that is handed blocks at the process rate. Real-time safe after prepare(). */
class StreamResampler
{
public:
    void prepare (double deviceRate, double processRate, int maxDeviceBlock)
    {
        ratio = processRate / jmax (1.0, deviceRate);
        same = std::abs (ratio - 1.0) < 1.0e-9;

        const int maxProcess = (int) std::ceil ((maxDeviceBlock + 16) * ratio) + 16;
        upIn.assign ((size_t) maxDeviceBlock + 32, 0.0f);
        processBuf.assign ((size_t) maxProcess, 0.0f);
        downIn.assign ((size_t) maxProcess * 2 + 32, 0.0f);
        outFifo.assign ((size_t) maxDeviceBlock * 2 + prefill + 64, 0.0f);

        reset();
    }

    void reset()
    {
        up.reset();
        down.reset();
        upCount = downCount = 0;
        std::fill (outFifo.begin(), outFifo.end(), 0.0f);
        outCount = same ? 0 : prefill;   // a little audio in hand, so the output never runs dry
    }

    int getLatencySamples() const noexcept    { return same ? 0 : prefill + 4; }
    int getMaxProcessBlock() const noexcept   { return (int) processBuf.size(); }

    /** 'fn (float* data, int n)' processes n samples in place at the process rate. */
    template <typename Fn>
    void process (float* io, int n, Fn&& fn)
    {
        if (same)
        {
            fn (io, n);
            return;
        }

        // device -> process rate
        std::copy (io, io + n, upIn.begin() + upCount);
        upCount += n;

        const double upSpeed = 1.0 / ratio;   // input samples per output sample
        int m = (int) std::floor ((double) (upCount - 2) / upSpeed) - 1;
        m = jlimit (0, (int) processBuf.size(), m);

        const int usedUp = m > 0 ? up.process (upSpeed, upIn.data(), processBuf.data(), m) : 0;
        shift (upIn, upCount, usedUp);

        if (m > 0)
            fn (processBuf.data(), m);

        // process rate -> device
        const int room = (int) downIn.size() - downCount;
        std::copy (processBuf.begin(), processBuf.begin() + jmin (m, room), downIn.begin() + downCount);
        downCount += jmin (m, room);

        int k = (int) std::floor ((double) (downCount - 2) / ratio) - 1;
        k = jlimit (0, (int) outFifo.size() - outCount, k);

        const int usedDown = k > 0 ? down.process (ratio, downIn.data(), outFifo.data() + outCount, k) : 0;
        shift (downIn, downCount, usedDown);
        outCount += k;

        const int take = jmin (n, outCount);
        std::copy (outFifo.begin(), outFifo.begin() + take, io);
        std::fill (io + take, io + n, 0.0f);
        shift (outFifo, outCount, take);
    }

private:
    static void shift (std::vector<float>& v, int& count, int used)
    {
        used = jlimit (0, count, used);
        std::copy (v.begin() + used, v.begin() + count, v.begin());
        count -= used;
    }

    static constexpr int prefill = 32;
    double ratio = 1.0;
    bool same = true;
    LagrangeInterpolator up, down;
    std::vector<float> upIn, processBuf, downIn, outFifo;
    int upCount = 0, downCount = 0, outCount = 0;
};
