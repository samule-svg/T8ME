// T8ME - reads the recent past at any speed, forwards or backwards, without clicks
#pragma once

#include "DspUtils.h"
#include <array>

namespace t8me
{
// Windowed-sinc interpolation. Playing faster than normal needs a lower cutoff to stay free of
// aliasing, so there is one table per speed and the two nearest are blended.
class SincTables
{
public:
    static constexpr int kTaps = 32, kHalf = kTaps / 2, kPhases = 512, kTables = 7;

    SincTables()
    {
        data.resize ((size_t) (kTables * (kPhases + 1) * kTaps));
        for (int t = 0; t < kTables; ++t)
            for (int ph = 0; ph <= kPhases; ++ph)
            {
                const double frac = (double) ph / kPhases, fc = 1.0 / speedOf (t);
                double row[kTaps], sum = 0.0;
                for (int i = 0; i < kTaps; ++i)
                {
                    const double x = (double) (i - (kHalf - 1)) - frac;       // tap kHalf - 1 is the sample at frac = 0
                    const double r = clampT (x / (double) kHalf, -1.0, 1.0);
                    const double win = bessel (8.0 * std::sqrt (1.0 - r * r)) / bessel (8.0);
                    const double a = kPi * x * fc;
                    row[i] = (std::abs (a) < 1.0e-9 ? 1.0 : std::sin (a) / a) * fc * win;
                    sum += row[i];
                }
                for (int i = 0; i < kTaps; ++i)
                    data[index (t, ph) + (size_t) i] = (float) (row[i] / sum);
            }
    }

    // Kernel for a read at 'frac' past a sample, at 'speed' (its sign doesn't matter)
    void kernel (double frac, double speed, float* out) const noexcept
    {
        const double s = std::abs (speed);
        int t = 0;
        while (t < kTables - 2 && s > speedOf (t + 1))
            ++t;
        const float blend = (float) clampT ((s - speedOf (t)) / (speedOf (t + 1) - speedOf (t)), 0.0, 1.0);
        const double phd = clampT (frac, 0.0, 1.0) * kPhases;
        const int ph = std::min ((int) phd, kPhases - 1);
        const float pf = (float) (phd - ph);
        const float* a = data.data() + index (t, ph);
        const float* b = a + kTaps;
        if (blend <= 0.0f)
        {
            for (int i = 0; i < kTaps; ++i)
                out[i] = a[i] + pf * (b[i] - a[i]);
            return;
        }
        const float* c = data.data() + index (t + 1, ph);
        const float* d = c + kTaps;
        for (int i = 0; i < kTaps; ++i)
        {
            const float lo = a[i] + pf * (b[i] - a[i]), hi = c[i] + pf * (d[i] - c[i]);
            out[i] = lo + blend * (hi - lo);
        }
    }

private:
    static double speedOf (int t) noexcept
    {
        constexpr double s[kTables] = { 1.0, 1.5, 2.0, 3.0, 4.0, 6.0, 10.0 };
        return s[t];
    }
    static size_t index (int t, int ph) noexcept { return (size_t) ((t * (kPhases + 1) + ph) * kTaps); }
    static double bessel (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 64; ++k)
        {
            term *= x * x / 4.0 / ((double) k * k);
            sum += term;
        }
        return sum;
    }
    std::vector<float> data;
};

class TimeReader
{
public:
    static constexpr int kLatency = SincTables::kHalf;  // samples the interpolator looks ahead
    static constexpr double kHistorySeconds = 24.0;     // 16 beats down to 40 BPM
    static constexpr double kMaxStep = 9.0;             // a head follows up to 10x speed; more is a jump
    static constexpr double kKink = 2.2;                // a sudden change of speed bigger than this is a jump too

    void prepare (double fs)
    {
        size_t size = 1;
        while ((double) size < fs * kHistorySeconds + 256.0)
            size <<= 1;
        mask = (int64_t) size - 1;
        for (auto& b : buf)
            b.assign (size, 0.0f);
        maxDelay = fs * kHistorySeconds;
        gainCoeff = (float) (1.0 - std::exp (-1.0 / (0.003 * fs)));
        reset();
    }

    void reset()
    {
        for (auto& b : buf)
            std::fill (b.begin(), b.end(), 0.0f);
        written = 0;
        validFrom = 0;
        now = Head();
        old = Head();
        fadeLeft = 0;
    }

    // Forget what was played before (the transport just started): older sound reads as silence
    void forgetPast() noexcept { validFrom = written - kLatency; }

    void write (float l, float r) noexcept
    {
        buf[0][(size_t) (written & mask)] = l;
        buf[1][(size_t) (written & mask)] = r;
        ++written;
    }

    // 'target': how many samples back to read. Continuous changes are followed (that is what changes
    // the speed); jumps cross-fade from the old place to the new one over 'fadeLen' samples.
    void read (double target, int fadeLen, float& l, float& r) noexcept
    {
        target = clampT (target, 0.0, maxDelay);
        const double delta = target - now.delay;
        if (fadeLeft == 0)
        {
            if (std::abs (delta) > kMaxStep || std::abs (delta - now.step) > kKink)
            {
                old = now;
                now = Head();
                now.delay = target;
                fadeLeft = fadeTotal = std::max (1, fadeLen);
            }
            else
                now.moveBy (delta);
        }
        else
            now.moveBy (std::abs (delta) <= kMaxStep ? delta : now.step); // finish this fade first, then jump again

        float nl, nr;
        readHead (now, nl, nr);
        if (fadeLeft > 0)
        {
            old.moveBy (old.step);
            old.delay = clampT (old.delay, 0.0, maxDelay);
            now.delay = clampT (now.delay, 0.0, maxDelay);
            float ol, orr;
            readHead (old, ol, orr);
            const float t = 1.0f - (float) fadeLeft / (float) (fadeTotal + 1);
            const float g = t * t * (3.0f - 2.0f * t);
            nl = ol + g * (nl - ol);
            nr = orr + g * (nr - orr);
            --fadeLeft;
        }
        l = nl;
        r = nr;
    }

    double getDelay() const noexcept { return now.delay; }
    double getSpeed() const noexcept { return 1.0 - now.step; }
    double getMaxDelay() const noexcept { return maxDelay; }
    float latestDry (int ch) const noexcept { return buf[(size_t) ch][(size_t) ((written - 1 - kLatency) & mask)]; }

private:
    struct Head
    {
        double delay = 0.0, step = 0.0;
        float gain = 1.0f; // fades out while the tape stands still, which would otherwise hold a DC level
        void moveBy (double d) noexcept { step = d; delay += d; }
    };

    void readHead (Head& h, float& l, float& r) noexcept
    {
        const double speed = 1.0 - h.step;
        const float want = (float) std::min (1.0, std::abs (speed) / 0.04);
        h.gain += gainCoeff * (want - h.gain);
        if (std::abs (want - h.gain) < 1.0e-4f)
            h.gain = want;

        const double back = std::ceil (h.delay), frac = back - h.delay;
        const int64_t at = written - 1 - kLatency - (int64_t) back;
        if (at < validFrom)
        {
            l = r = 0.0f;
            return;
        }
        if (sameValue (frac, 0.0) && std::abs (speed) <= 1.0)
        {
            l = buf[0][(size_t) (at & mask)] * h.gain; // exactly on a sample: no filtering at all
            r = buf[1][(size_t) (at & mask)] * h.gain;
            return;
        }
        alignas (16) float k[SincTables::kTaps];
        tables.kernel (frac, speed, k);
        float al = 0.0f, ar = 0.0f;
        const int64_t first = at - (SincTables::kHalf - 1);
        for (int i = 0; i < SincTables::kTaps; ++i)
        {
            const auto idx = (size_t) ((first + i) & mask);
            al += k[i] * buf[0][idx];
            ar += k[i] * buf[1][idx];
        }
        l = al * h.gain;
        r = ar * h.gain;
    }

    SincTables tables;
    std::array<std::vector<float>, 2> buf;
    int64_t mask = 0, written = 0, validFrom = 0;
    double maxDelay = 0.0;
    float gainCoeff = 1.0f;
    Head now, old;
    int fadeLeft = 0, fadeTotal = 1;
};
} // namespace t8me
