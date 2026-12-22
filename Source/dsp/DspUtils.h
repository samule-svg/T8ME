// T8ME - DSP utilities (dependency-free)
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

#if defined(__SSE__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
 #include <xmmintrin.h>
 #define T8ME_X86_FTZ 1
#endif

namespace t8me
{
// Exact equality for floats, where exact is what's meant (a value unchanged, a switch fully off).
template <typename T>
inline bool sameValue (T a, T b) noexcept { return std::equal_to<T>() (a, b); }

// Flush-to-zero / denormals-are-zero for the scope (restores on exit).
class ScopedFlushDenormals
{
public:
    ScopedFlushDenormals() noexcept
    {
       #if T8ME_X86_FTZ
        prev = _mm_getcsr();
        _mm_setcsr ((unsigned int) (prev | 0x8040u));
       #elif defined(__aarch64__)
        uint64_t v;
        asm volatile ("mrs %0, fpcr" : "=r"(v));
        prev = v;
        v |= (1ull << 24);
        asm volatile ("msr fpcr, %0" : : "r"(v));
       #endif
    }
    ~ScopedFlushDenormals() noexcept
    {
       #if T8ME_X86_FTZ
        _mm_setcsr ((unsigned int) prev);
       #elif defined(__aarch64__)
        asm volatile ("msr fpcr, %0" : : "r"(prev));
       #endif
    }
    ScopedFlushDenormals (const ScopedFlushDenormals&) = delete;
    ScopedFlushDenormals& operator= (const ScopedFlushDenormals&) = delete;

private:
    uint64_t prev = 0;
};

constexpr double kPi = 3.14159265358979323846;

// 0 dB is exactly 1. A knob at 0 can read -0.0000005 dB, depending on how the compiler and CPU round, so
// anything closer to 0 than half a knob step (0.01 dB) counts as 0.
inline float dbToGain (float db) noexcept { return std::abs (db) < 0.005f ? 1.0f : std::exp (db * 0.11512925464970229f); }
inline float gainToDb (float g, float floorDb = -150.0f) noexcept
{
    return g > 0.0f ? std::max (floorDb, 20.0f * std::log10 (g)) : floorDb;
}

template <typename T>
inline T clampT (T v, T lo, T hi) noexcept { return v < lo ? lo : (v > hi ? hi : v); }

// Linear ramp smoother for gains / mix amounts (avoids zipper noise). Lands exactly on its target.
class LinearSmoother
{
public:
    void reset (double sampleRate, double rampSeconds, float initial) noexcept
    {
        rampLen = std::max (1, (int) std::lround (sampleRate * rampSeconds));
        current = target = initial;
        stepsLeft = 0;
        step = 0.0f;
    }
    void setTarget (float t) noexcept
    {
        if (sameValue (t, target))
            return;
        target = t;
        stepsLeft = rampLen;
        step = (target - current) / (float) rampLen;
    }
    void snapToTarget() noexcept { current = target; stepsLeft = 0; }
    float next() noexcept
    {
        if (stepsLeft > 0)
        {
            current += step;
            if (--stepsLeft == 0)
                current = target;
        }
        return current;
    }

private:
    float current = 0.0f, target = 0.0f, step = 0.0f;
    int rampLen = 1, stepsLeft = 0;
};
} // namespace t8me
