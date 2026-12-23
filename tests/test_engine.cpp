// Offline test-suite for the T8ME engine (no JUCE needed).
// Build: g++ -std=c++17 -O2 -g -fsanitize=address,undefined -Wall -Wextra -Werror -ISource tests/test_engine.cpp
#include "dsp/TimeVolumeEngine.h"

#include <chrono>
#include <cstdio>
#include <functional>
#include <memory>
#include <random>
#include <string>

using namespace t8me;

#if defined(__SANITIZE_ADDRESS__)
 #define T8ME_UNDER_SANITIZER 1
#elif defined(__has_feature)
 #if __has_feature(address_sanitizer)
  #define T8ME_UNDER_SANITIZER 1
 #endif
#endif
#ifndef T8ME_UNDER_SANITIZER
 #define T8ME_UNDER_SANITIZER 0
#endif

static int failures = 0, passes = 0;
#define CHECK(cond, ...) do { if (cond) { ++passes; } else { ++failures; std::printf ("  FAIL %s:%d: ", __FILE__, __LINE__); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)
static void section (const char* name) { std::printf ("== %s\n", name); }

using Signal = std::function<double (int64_t)>;
constexpr int kLat = TimeVolumeEngine::getLatency();

struct Rig
{
    std::unique_ptr<TimeVolumeEngine> e = std::make_unique<TimeVolumeEngine>();
    EngineSettings s;
    double fs, bpm = 120.0;
    int64_t pos = 0;
    int block = 512;
    bool playing = true;

    explicit Rig (double rate = 48000.0) : fs (rate) {}
    void start() { e->setSettings (s); e->prepare (fs); }
    std::vector<float> run (double seconds, const Signal& sig)
    {
        const auto total = (int64_t) (seconds * fs);
        std::vector<float> out;
        out.reserve ((size_t) total);
        std::vector<float> l ((size_t) block), r ((size_t) block);
        for (int64_t done = 0; done < total;)
        {
            const int n = (int) std::min<int64_t> (block, total - done);
            for (int i = 0; i < n; ++i)
                l[(size_t) i] = r[(size_t) i] = (float) sig (pos + i);
            e->setSettings (s);
            Transport t;
            t.playing = t.hasPosition = playing;
            t.bpm = bpm;
            t.beat = (double) pos * bpm / 60.0 / fs;
            e->process (l.data(), r.data(), n, t);
            out.insert (out.end(), l.begin(), l.begin() + n);
            pos += n;
            done += n;
        }
        return out;
    }
};

static double sineAt (double f, double fs, double n, double a = 0.5) { return a * std::sin (2.0 * kPi * f * n / fs); }

static double amplitude (const std::vector<float>& x, size_t from, size_t len, double f, double fs)
{
    double re = 0, im = 0, w = 0;
    for (size_t i = 0; i < len; ++i)
    {
        const double win = 0.5 - 0.5 * std::cos (2.0 * kPi * ((double) i + 0.5) / (double) len);
        re += win * x[from + i] * std::cos (2.0 * kPi * f * (double) i / fs);
        im += win * x[from + i] * std::sin (2.0 * kPi * f * (double) i / fs);
        w += win;
    }
    return 2.0 * std::sqrt (re * re + im * im) / w;
}

static double rms (const std::vector<float>& x, size_t from, size_t len)
{
    double e = 0;
    for (size_t i = 0; i < len; ++i) e += (double) x[from + i] * x[from + i];
    return std::sqrt (e / (double) len);
}

static float maxStep (const std::vector<float>& x, size_t from = 1)
{
    float m = 0.0f;
    for (size_t i = std::max<size_t> (1, from); i < x.size(); ++i) m = std::max (m, std::abs (x[i] - x[i - 1]));
    return m;
}

// ------------------------------------------------------------------------------------------
static void testCurves()
{
    section ("Curves: evaluation, steps, bends, repair, editing");
    const CurvePoint raw[] = { { 0.0f, 0.2f, 0.0f }, { 0.5f, 0.6f, 0.0f }, { 0.5f, 0.1f, 0.0f }, { 1.0f, 0.1f, 0.0f } };
    const Curve c = Curve::from (raw, 4);
    CHECK (std::abs (c.eval (0.25) - 0.4) < 1e-6, "straight segment");
    CHECK (std::abs (c.eval (0.5) - 0.1) < 1e-6, "at a step the right side counts");
    CHECK (std::abs (c.evalBefore (0.5) - 0.6) < 1e-6, "and evalBefore gives the left side");
    const CurvePoint bent[] = { { 0, 0, 1.0f / 3.0f }, { 1, 1, 0 } };
    CHECK (std::abs (Curve::from (bent, 2).eval (0.5) - 0.25) < 1e-6, "bend 1/3 is a parabola");
    CHECK (Curve::from (nullptr, 0).n == 2, "an empty curve is repaired");

    std::mt19937 rng (1);
    std::uniform_real_distribution<float> u (0.0f, 1.0f);
    bool valid = true, unchanged = true, painted = true;
    for (int round = 0; round < 3000; ++round)
    {
        std::vector<CurvePoint> pts ((size_t) (rng() % 20));
        for (auto& q : pts) q = { u (rng) * 1.4f - 0.2f, u (rng) * 1.4f - 0.2f, u (rng) * 2.4f - 1.2f };
        if (! pts.empty() && round % 7 == 0) pts[0].y = std::nanf ("");
        Curve k = Curve::from (pts.data(), (int) pts.size());
        for (int edit = 0; edit < 12; ++edit)
        {
            const Curve before = k;
            switch (rng() % 4)
            {
                case 0: k.addPoint (u (rng), u (rng)); break;
                case 1: k.removePoint ((int) (rng() % 24)); break;
                case 2: k.movePoint ((int) (rng() % 24), u (rng), u (rng)); break;
                default:
                {
                    const int cells = 16, cell = (int) (rng() % cells);
                    const float x0 = (float) cell / cells, x1 = (float) (cell + 1) / cells, y = u (rng);
                    if (k.paintStep (x0, x1, y))
                    {
                        painted = painted && std::abs (k.eval (x0 + 0.01) - y) < 1e-6 && std::abs (k.eval (x1 - 0.01) - y) < 1e-6;
                        // away from the painted cell's own segments nothing moves
                        for (int i = 0; i + 1 < before.n; ++i)
                        {
                            const auto a = before.p[(size_t) i], b = before.p[(size_t) i + 1];
                            if (b.x - a.x > 0.001f && (b.x < x0 || a.x > x1))
                            {
                                const double x = ((double) a.x + (double) b.x) * 0.5;
                                unchanged = unchanged && std::abs (k.eval (x) - before.eval (x)) < 1e-5;
                            }
                        }
                    }
                }
            }
            valid = valid && k.n >= 2 && k.n <= Curve::kMaxPoints && sameValue (k.p[0].x, 0.0f) && sameValue (k.p[(size_t) k.n - 1].x, 1.0f);
            for (int i = 1; i < k.n; ++i) valid = valid && k.p[(size_t) i].x >= k.p[(size_t) i - 1].x;
            for (int i = 0; i <= 20; ++i) { const double y = k.eval (i / 20.0); valid = valid && y >= -1e-6 && y <= 1.0 + 1e-6; }
        }
    }
    CHECK (valid, "random curves and edits always leave a valid curve");
    CHECK (painted, "a painted step has the painted value");
    CHECK (unchanged, "painting leaves the rest of the curve alone");
    for (int d = 0; d < 2; ++d)
    {
        CHECK ((int) factoryCurves (d).size() == kSlots, "deck %d has %d factory curves", d, kSlots);
        for (const auto& f : factoryCurves (d))
            for (size_t o = 0; o < factoryCurves (d).size(); ++o)
                if (&factoryCurves (d)[o] != &f)
                    CHECK (factoryCurves (d)[o].curve != f.curve && std::string (factoryCurves (d)[o].name) != f.name, "%s is unique", f.name);
    }
}

// A stroke as the editor makes it: one height per column
static std::vector<float> columns (const std::function<double (double)>& f)
{
    std::vector<float> v ((size_t) Curve::kColumns);
    for (size_t i = 0; i < v.size(); ++i) v[i] = (float) f ((double) i / (double) (v.size() - 1));
    return v;
}

static void testFreehand()
{
    section ("Freehand drawing: straight stays straight, a shaky hand is steadied, cuts are cuts, the rest is left alone");
    constexpr int last = Curve::kColumns - 1;
    std::mt19937 rng (4);
    std::uniform_real_distribution<double> u (-1.0, 1.0);

    Curve c;
    auto ys = columns ([] (double x) { return 0.5 * x; });
    CHECK (c.paintStroke (ys.data(), Curve::kColumns, 0, last) && c.n == 2 && std::abs (c.eval (0.5) - 0.25) < 1e-6, "a straight stroke is one line (%d points)", c.n);

    // +-1.5 pixels of wobble on a 300 pixel high plot: the speed must hardly move
    ys = columns ([&] (double x) { return 0.1 + 0.5 * x + 0.005 * u (rng); });
    c = Curve();
    c.paintStroke (ys.data(), Curve::kColumns, 0, last);
    double err = 0;
    for (int i = 0; i <= 200; ++i) err = std::max (err, std::abs (c.eval (i / 200.0) - (0.1 + 0.5 * i / 200.0)));
    CHECK (err < 0.008 && c.n <= 6, "a shaky line comes out straight: %d points, %.4f off", c.n, err);

    // held level by hand, before and after a hill: exactly normal speed, not nearly
    ys = columns ([&] (double x) { return x < 0.4 ? 0.3 + 0.004 * u (rng) : x < 0.6 ? 0.3 + 0.2 * (1.0 - std::cos (10.0 * kPi * (x - 0.4))) : 0.3 + 0.004 * u (rng); });
    c = Curve();
    c.paintStroke (ys.data(), Curve::kColumns, 0, last);
    CHECK (std::abs (c.eval (0.05) - c.eval (0.3)) < 1e-9 && std::abs (c.eval (0.7) - c.eval (0.95)) < 1e-9 && std::abs (c.eval (0.2) - 0.3) < 0.006,
           "a line held level by hand is level (%.5f, %.5f)", c.eval (0.3) - c.eval (0.05), c.eval (0.95) - c.eval (0.7));

    // a hill keeps its shape
    ys = columns ([] (double x) { return 0.4 - 0.4 * std::cos (2.0 * kPi * x); });
    c = Curve();
    c.paintStroke (ys.data(), Curve::kColumns, 0, last);
    err = 0;
    for (int i = 0; i <= 200; ++i) err = std::max (err, std::abs (c.eval (i / 200.0) - (0.4 - 0.4 * std::cos (2.0 * kPi * i / 200.0))));
    CHECK (err < 0.006 && c.n < 40, "a hill keeps its shape: %d points, %.4f off", c.n, err);

    // a near-vertical stroke, a few columns wide, is one clean jump
    ys = columns ([] (double x) { return x < 0.5 ? 0.0 : x > 0.506 ? 0.5 : (x - 0.5) / 0.006 * 0.5; });
    c = Curve();
    c.paintStroke (ys.data(), Curve::kColumns, 0, last);
    CHECK (c.n == 4 && sameValue (c.p[1].x, c.p[2].x) && std::abs (c.p[1].x - 0.503f) < 0.004f && c.p[1].y < 1e-6f && std::abs (c.p[2].y - 0.5f) < 1e-6f,
           "a near-vertical stroke is a jump (%d points)", c.n);

    bool valid = true, outside = true, drawn = true;
    for (int round = 0; round < (T8ME_UNDER_SANITIZER ? 400 : 2000); ++round)
    {
        Curve before = factoryTimeCurves()[(size_t) (rng() % kSlots)].curve, k = before;
        for (int e = 0; e < 6; ++e)
        {
            int a = (int) (rng() % (unsigned) Curve::kColumns), b = (int) (rng() % (unsigned) Curve::kColumns);
            if (a > b) std::swap (a, b);
            double y = 0.5 + 0.5 * u (rng);
            const double shake = std::pow (10.0, -3.0 + 1.5 * (u (rng) + 1.0));   // from steady to scribbling
            for (auto& v : ys) { y = clampT (y + shake * u (rng), 0.0, 1.0); v = (float) y; }
            if (rng() % 50 == 0) ys[(size_t) a] = std::nanf ("");
            before = k;
            const bool ok = k.paintStroke (ys.data(), Curve::kColumns, a, b);
            drawn = drawn && (ok || b == a) && (ok || k == before);
            valid = valid && k.n >= 2 && k.n <= Curve::kMaxPoints && sameValue (k.p[0].x, 0.0f) && sameValue (k.p[(size_t) k.n - 1].x, 1.0f);
            for (int i = 1; i < k.n; ++i) valid = valid && k.p[(size_t) i].x >= k.p[(size_t) i - 1].x;
            const float x0 = (float) a / (float) last, x1 = (float) b / (float) last;
            for (int i = 0; i + 1 < before.n; ++i)
            {
                const auto p = before.p[(size_t) i], q = before.p[(size_t) i + 1];
                const double x = ((double) p.x + (double) q.x) * 0.5;
                if (e == 0 && shake < 0.02 && q.x - p.x > 0.001f && (q.x < x0 || p.x > x1))
                    outside = outside && std::abs (k.eval (x) - before.eval (x)) < 1e-5;
            }
        }
    }
    CHECK (valid, "whatever is scribbled, the curve is valid and has at most %d points", Curve::kMaxPoints);
    CHECK (drawn, "every stroke is taken, however busy the curve already is");
    CHECK (outside, "a stroke leaves the rest of the curve alone");

    // ---- played: the custom curve replaces the slot, in tune, and waits for Snap
    const double fs = 48000.0;
    const Signal tone = [fs] (int64_t n) { return sineAt (1000.0, fs, (double) n); };
    auto bank = std::make_unique<CurveBank>();
    ys = columns ([&] (double x) { return 0.02 + 0.5 * x + 0.002 * u (rng); });
    bank->decks[0][(size_t) kCustomSlot].paintStroke (ys.data(), Curve::kColumns, 0, last);
    Rig r (fs);
    r.s.timeSlot = 7;
    r.s.timeCustom = true;
    r.e->setCurves (*bank);
    r.start();
    r.run (2.0, tone);
    const auto half = r.run (2.0, tone);
    double level = 0;
    for (double f = 485.0; f <= 515.0; f += 0.5) level = std::max (level, amplitude (half, 9600, 48000, f, fs));
    CHECK (level > 0.4, "half speed drawn by a shaky hand plays 1 kHz as one steady tone near 500 Hz (level %.2f)", level);

    Rig w (fs);
    w.s.timeSlot = 0;
    w.s.snapBeats = 4.0;
    w.e->setCurves (*bank);
    w.start();
    w.run (0.5, tone);
    w.s.timeCustom = true;
    w.run (1.0, tone);
    CHECK (w.e->getMeters().activeSlot[0].load() == 0, "with Snap the custom curve waits for the line");
    w.run (1.0, tone);
    CHECK (w.e->getMeters().activeSlot[0].load() == kCustomSlot, "and comes in on it");

    // ---- no clicks: hills, wobbles and cuts
    const Signal low = [fs] (int64_t n) { return sineAt (100.0, fs, (double) n); };
    const float natural = (float) (0.5 * 2.0 * kPi * 100.0 / fs);
    const std::pair<const char*, std::function<double (double)>> shapes[] = {
        { "hill", [] (double x) { return 0.3 - 0.3 * std::cos (2.0 * kPi * x); } },
        { "waves", [] (double x) { return 0.2 + 0.1 * std::sin (8.0 * kPi * x); } },
        { "cuts", [] (double x) { return x < 0.3 ? 0.0 : x < 0.6 ? 0.4 : 0.1; } } };
    for (const auto& s : shapes)
    {
        auto b = std::make_unique<CurveBank>();
        ys = columns (s.second);
        b->decks[0][(size_t) kCustomSlot].paintStroke (ys.data(), Curve::kColumns, 0, last);
        Rig q (fs);
        q.s.timeCustom = true;
        q.e->setCurves (*b);
        q.start();
        q.run (4.0, low);
        const auto out = q.run (4.0, low);
        CHECK (maxStep (out) < natural * 3.6f + 1.0f * 1.5f / 240.0f, "drawn %s: no clicks (biggest step %.4f)", s.first, maxStep (out));
    }
}

static void testTransparency()
{
    section ("Transparent at the start: bit-identical to the input, at the reported latency");
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        std::mt19937 rng (2);
        std::vector<float> in ((size_t) fs);
        for (auto& v : in) v = std::uniform_real_distribution<float> (-0.9f, 0.9f) (rng);
        for (int mode = 0; mode < 4; ++mode)   // straight curves, both decks off, bypassed, knobs a rounding error off
        {
            Rig r (fs);
            if (mode == 1) { r.s.timeOn = r.s.volOn = false; r.s.timeSlot = 7; r.s.volSlot = 4; }
            if (mode == 2) { r.s.bypass = true; r.s.inGainDb = 9.0f; r.s.timeSlot = 7; r.s.volSlot = 4; }
            if (mode == 3) { r.s.inGainDb = -5.4e-7f; r.s.outGainDb = 5.4e-7f; r.s.mix = 0.9999999f; }
            r.start();
            const auto out = r.run (0.9, [&in] (int64_t n) { return (double) in[(size_t) n]; });
            size_t wrong = 0;
            for (size_t i = (size_t) kLat; i < out.size(); ++i)
                wrong += sameValue (out[i], in[i - (size_t) kLat]) ? 0u : 1u;
            CHECK (wrong == 0, "%.0f Hz, mode %d: %zu samples differ", fs, mode, wrong);
        }
    }
}

static void testSpeeds()
{
    section ("Time curves play at the speed they are drawn (1 kHz tone, spectrum of the result)");
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        struct Case { int slot; double freq, from; const char* name; };
        for (const auto& c : { Case { 1, 500.0, 0.3, "half speed" }, Case { 14, 2000.0, 0.1, "double time" }, Case { 7, 1000.0, 0.1, "reverse" } })
        {
            Rig r (fs);
            r.s.timeSlot = c.slot;
            r.start();
            r.run (4.0, [fs] (int64_t n) { return sineAt (1000.0, fs, (double) n); });
            const auto out = r.run (2.0, [fs] (int64_t n) { return sineAt (1000.0, fs, (double) n); });
            const double a = amplitude (out, (size_t) (c.from * fs), (size_t) (0.5 * fs), c.freq, fs);
            CHECK (std::abs (20.0 * std::log10 (a / 0.5)) < 0.05, "%s at %.0f Hz: level %.3f", c.name, fs, a);
        }
    }
    // Reverse really is backwards: the output is the mirror image of the input
    Rig r;
    r.s.timeSlot = 7;
    r.start();
    std::mt19937 rng (5);
    std::vector<float> in (48000 * 4);
    for (auto& v : in) v = std::uniform_real_distribution<float> (-0.5f, 0.5f) (rng);
    const auto out = r.run (4.0, [&in] (int64_t n) { return (double) in[(size_t) n]; });
    double err = 0;
    const int64_t start = 48000 * 2; // a new cycle: plays from here backwards
    for (int64_t k = 1000; k < 40000; ++k)
        err = std::max (err, (double) std::abs (out[(size_t) (start + k + kLat)] - in[(size_t) (start - k)]));
    CHECK (err < 1e-3, "reverse is the exact mirror image (difference %.5f)", err);
}

static void testRepeat()
{
    section ("Repeats land on the beat, sample for sample, in the same place as the host's song position");
    for (double bpm : { 90.0, 120.0, 140.0, 174.0 })
    {
        Rig r;
        r.bpm = bpm;
        r.s.timeSlot = 4; // the first beat, four times
        r.start();
        std::mt19937 rng (6);
        std::vector<float> in (48000 * 8);
        for (auto& v : in) v = std::uniform_real_distribution<float> (-0.5f, 0.5f) (rng);
        const auto out = r.run (7.0, [&in] (int64_t n) { return (double) in[(size_t) n]; });
        const double beat = 48000.0 * 60.0 / bpm;
        if (! sameValue (beat, std::floor (beat))) continue;
        double err = 0;
        for (int b = 0; b < 4; ++b)
            for (int64_t k = 400; k < (int64_t) beat - 400; ++k)
                err = std::max (err, (double) std::abs (out[(size_t) ((int64_t) (beat * (4 + b)) + k + kLat)] - in[(size_t) ((int64_t) (beat * 4) + k)]));
        CHECK (err < 1e-3, "%.0f BPM: every repeat equals the first beat (difference %.5f)", bpm, err);
    }
}

static void testClicks()
{
    section ("No clicks: a 100 Hz tone through every curve, switch and pad");
    const double fs = 48000.0;
    const Signal tone = [fs] (int64_t n) { return sineAt (100.0, fs, (double) n); };
    const float natural = (float) (0.5 * 2.0 * kPi * 100.0 / fs);
    for (int slot = 0; slot < kSlots; ++slot)
        for (int len = 0; len < 2; ++len)
        {
            Rig r;
            r.s.timeSlot = slot;
            r.s.timeBeats = len == 0 ? 4.0 : 2.0;
            r.start();
            r.run (4.0, tone);
            const auto out = r.run (4.0, tone);
            // up to 3x speed is natural in these curves; the 5 ms cross-fade adds at most 1.5/240 per sample
            CHECK (maxStep (out) < natural * 3.2f + 1.0f * 1.5f / 240.0f, "time '%s': biggest step %.4f", factoryTimeCurves()[(size_t) slot].name, maxStep (out));
            Rig v;
            v.s.volSlot = slot;
            v.s.volBeats = len == 0 ? 4.0 : 2.0;
            v.start();
            v.run (1.0, tone);
            const auto o2 = v.run (4.0, tone);
            CHECK (maxStep (o2) < natural + 0.5f * 0.045f, "volume '%s': biggest step %.4f", factoryVolumeCurves()[(size_t) slot].name, maxStep (o2));
        }
    // every switch, thrown at awkward moments
    std::vector<std::pair<const char*, std::function<void (EngineSettings&, bool)>>> switches {
        { "time on",  [] (EngineSettings& s, bool b) { s.timeOn = b; } },
        { "volume on",[] (EngineSettings& s, bool b) { s.volOn = b; } },
        { "bypass",   [] (EngineSettings& s, bool b) { s.bypass = b; } },
        { "tape stop",[] (EngineSettings& s, bool b) { s.padStop = b; } },
        { "reverse",  [] (EngineSettings& s, bool b) { s.padReverse = b; } },
        { "half",     [] (EngineSettings& s, bool b) { s.padHalf = b; } },
        { "stutter",  [] (EngineSettings& s, bool b) { s.padStutter = b; } },
        { "gate",     [] (EngineSettings& s, bool b) { s.padGate = b; } },
        { "mute",     [] (EngineSettings& s, bool b) { s.padMute = b; } },
        { "slots",    [] (EngineSettings& s, bool b) { s.timeSlot = b ? 4 : 1; s.volSlot = b ? 3 : 1; } },
        { "custom",   [] (EngineSettings& s, bool b) { s.timeCustom = b; } },
        { "lengths",  [] (EngineSettings& s, bool b) { s.timeBeats = b ? 1.0 : 4.0; s.volBeats = b ? 2.0 : 4.0; } },
        { "mix",      [] (EngineSettings& s, bool b) { s.mix = b ? 0.0f : 1.0f; } },
    };
    for (auto& sw : switches)
    {
        Rig r;
        r.s.timeSlot = 1;
        r.s.volSlot = 1;
        r.start();
        r.run (3.0, tone);
        std::vector<float> all;
        for (int k = 0; k < 20; ++k)
        {
            sw.second (r.s, k % 2 == 0);
            const auto o = r.run (0.137, tone);
            all.insert (all.end(), o.begin(), o.end());
        }
        CHECK (maxStep (all) < natural * 2.1f + 0.5f * 0.045f, "switching %s: biggest step %.4f", sw.first, maxStep (all));
    }
}

static void testVolume()
{
    section ("Volume curves: level, depth, timing on the grid");
    const Signal dc = [] (int64_t) { return 0.5; };
    Rig r;
    r.s.volSlot = 3; // gate 1/8: open for the first half of every eighth
    r.start();
    r.run (2.0, dc);
    const auto out = r.run (2.0, dc);
    CHECK (std::abs (out[(size_t) (kLat + 4000)] - 0.5f) < 1e-4f, "open: full level");
    CHECK (std::abs (out[(size_t) (kLat + 10000)]) < 1e-4f, "closed: silent");
    size_t edge = 11900;
    while (edge < 13000 && out[edge] < 0.25f) ++edge;
    CHECK (edge >= (size_t) (12000 + kLat) && edge < (size_t) (12000 + kLat + 96), "opens on the grid (sample %zu, expected 12016)", edge);
    r.s.volAmount = 0.5f;
    r.run (2.0, dc);
    const auto half = r.run (2.0, dc);
    CHECK (std::abs (half[(size_t) (kLat + 10000)] - 0.25f) < 1e-3f, "amount 50 %% closes to half level");
}

static void testPads()
{
    section ("Pads: tape stop ends in silence, half speed is half speed, stutter repeats, snap waits for the grid");
    const double fs = 48000.0;
    const Signal tone = [fs] (int64_t n) { return sineAt (1000.0, fs, (double) n); };
    {
        Rig r; r.start(); r.run (1.0, tone);
        r.s.padStop = true;
        const auto out = r.run (1.5, tone);
        CHECK (rms (out, (size_t) (0.6 * fs), 9600) < 1e-4, "tape stop is silent after its stop time (%.6f)", rms (out, (size_t) (0.6 * fs), 9600));
        CHECK (rms (out, 0, 4800) > 0.3, "and still sounding at the start");
        r.s.padStop = false;
        r.run (0.1, tone);
        CHECK (std::abs (rms (r.run (0.5, tone), 0, 24000) - 0.3536) < 0.002, "letting go brings the music back");
        // a stopped tape must not hold a DC level
        Rig d; d.start(); d.run (1.0, [] (int64_t) { return 0.5; });
        d.s.padStop = true;
        const auto o = d.run (1.0, [] (int64_t) { return 0.5; });
        CHECK (std::abs (o.back()) < 1e-4f, "a stopped tape holds no DC (%.5f)", o.back());
    }
    {
        Rig r; r.start(); r.run (1.0, tone);
        r.s.padHalf = true;
        const auto out = r.run (1.0, tone);
        CHECK (std::abs (amplitude (out, 9600, 24000, 500.0, fs) - 0.5) < 0.005, "half speed: 1 kHz becomes 500 Hz");
    }
    {
        Rig r; r.start();
        std::mt19937 rng (8);
        std::vector<float> in (48000 * 4);
        for (auto& v : in) v = std::uniform_real_distribution<float> (-0.5f, 0.5f) (rng);
        const Signal noise = [&in] (int64_t n) { return (double) in[(size_t) n]; };
        r.s.snapBeats = 1.0;
        r.run (0.9, noise);
        r.s.padStutter = true;              // pressed at beat 1.8: starts on beat 2, repeats a 1/16
        const auto out = r.run (1.0, noise); // starts at sample 43200; beat 2 is 48000
        double early = 0, rep = 0;
        for (int k = 0; k < 4700; ++k)
            early = std::max (early, (double) std::abs (out[(size_t) (k + kLat)] - in[(size_t) (43200 + k)]));
        for (int k = 400; k < 5600; ++k)
            for (int c = 1; c < 5; ++c)
                rep = std::max (rep, (double) std::abs (out[(size_t) (4800 + c * 6000 + k + kLat)] - in[(size_t) (48000 + k)]));
        CHECK (early < 1e-6, "nothing changes before the grid line");
        CHECK (rep < 1e-3, "then the 1/16 after it repeats exactly (%.5f)", rep);
    }
}

static void testQuality()
{
    section ("Interpolation: flat response and low distortion between samples");
    for (double fs : { 44100.0, 48000.0, 96000.0 })
        for (double f : { 100.0, 1000.0, 5000.0, 10000.0, 16000.0 })
        {
            // 0.37 samples late: every output sample is interpolated
            auto t = std::make_unique<TimeReader>();
            t->prepare (fs);
            std::vector<float> out;
            for (int64_t n = 0; n < (int64_t) fs; ++n)
            {
                const float x = (float) sineAt (f, fs, (double) n);
                t->write (x, x);
                float l, r;
                t->read (100.37, 64, l, r);
                out.push_back (l);
            }
            const size_t from = (size_t) (0.2 * fs), len = (size_t) (0.5 * fs);
            const double a = amplitude (out, from, len, f, fs);
            CHECK (std::abs (20.0 * std::log10 (a / 0.5)) < 0.1, "%.0f Hz at %.0f: %.3f dB", f, fs, 20.0 * std::log10 (a / 0.5));
        }
    // Double speed must not alias: 15 kHz would become 30 kHz, which can't exist at 48 kHz
    auto t = std::make_unique<TimeReader>();
    const double fs = 48000.0;
    t->prepare (fs);
    std::vector<float> out;
    for (int64_t n = 0; n < 96000; ++n)
    {
        const float x = (float) sineAt (18000.0, fs, (double) n);
        t->write (x, x);
        float l, r;
        t->read (n < 48000 ? 0.0 : std::max (0.0, 40000.0 - (double) (n - 48000)), 240, l, r);
        out.push_back (l);
    }
    const double alias = rms (out, 48000 + 2000, 30000);
    CHECK (20.0 * std::log10 (alias / 0.3536) < -60.0, "double speed: aliasing %.1f dB", 20.0 * std::log10 (alias / 0.3536));
}

static void testHostOddities()
{
    section ("Hosts: loops, stopped transport, tempo changes, jittery positions, negative positions");
    const double fs = 48000.0;
    const Signal tone = [fs] (int64_t n) { return sineAt (100.0, fs, (double) n); };
    const float limit = (float) (0.5 * 2.0 * kPi * 100.0 / fs) * 2.1f + 0.5f * 0.045f;
    {
        // Rounded positions (to 1/960 beat, like a MIDI-clock host) must not wobble the pitch into clicks
        Rig r; r.s.timeSlot = 1; r.s.volSlot = 1; r.start();
        std::vector<float> out, l (441), rr (441);
        int64_t pos = 0;
        for (int b = 0; b < 800; ++b)
        {
            for (size_t i = 0; i < l.size(); ++i) l[i] = rr[i] = (float) tone (pos + (int64_t) i);
            Transport t; t.playing = t.hasPosition = true;
            t.beat = std::floor ((double) pos * 2.0 / fs * 960.0 * 4.0) / (960.0 * 4.0);
            r.e->setSettings (r.s);
            r.e->process (l.data(), rr.data(), 441, t);
            out.insert (out.end(), l.begin(), l.end());
            pos += 441;
        }
        CHECK (maxStep (out, 48000) < limit, "rounded song positions: biggest step %.4f", maxStep (out, 48000));
    }
    {
        Rig r; r.s.timeSlot = 1; r.start(); r.run (3.0, tone);
        std::vector<float> all;
        for (int k = 0; k < 40; ++k)
        {
            r.bpm = 100.0 + 3.0 * k;      // tempo automation (the song position jumps with it here, the worst case)
            const auto o = r.run (0.05, tone);
            all.insert (all.end(), o.begin(), o.end());
        }
        CHECK (maxStep (all) < limit, "tempo automation: biggest step %.4f", maxStep (all));
    }
    {
        Rig r; r.playing = false; r.s.volSlot = 3; r.start();
        const auto out = r.run (4.0, [] (int64_t) { return 0.5; });
        CHECK (rms (out, 48000, 96000) > 0.3 && rms (out, 48000, 96000) < 0.4, "stopped: the pattern keeps running on its own clock");
    }
    {
        Rig r; r.pos = -48000 * 3; r.s.timeSlot = 7; r.s.volSlot = 1; r.start();
        const auto out = r.run (4.0, tone);
        bool ok = true;
        for (float v : out) ok = ok && std::isfinite (v) && std::abs (v) < 1.0f;
        CHECK (ok, "positions before the song start are fine");
    }
    {
        // Starting playback forgets what was playing before
        Rig r; r.playing = false; r.s.timeSlot = 3; r.start();
        r.run (2.0, [] (int64_t) { return 0.5; });
        r.playing = true; r.pos = 48000; // starts at beat 2: this curve reads two beats back
        const auto out = r.run (0.9, [] (int64_t) { return 0.0; });
        CHECK (rms (out, 2000, 40000) < 1e-6, "old sound doesn't leak into a new start");
    }
}

static void testFuzz()
{
    section ("Random everything: settings, curves, block sizes, rates and tempos stay finite and in range");
    std::mt19937 rng (11);
    auto u = [&rng] { return std::uniform_real_distribution<float> (0.0f, 1.0f) (rng); };
    for (double fs : { 22050.0, 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        Rig r (fs);
        r.start();
        bool ok = true;
        float peak = 0.0f;
        auto bank = std::make_unique<CurveBank>();
        for (int k = 0; k < (T8ME_UNDER_SANITIZER ? 150 : 400); ++k)
        {
            auto& s = r.s;
            s.timeOn = u() < 0.8f; s.volOn = u() < 0.8f; s.bypass = u() < 0.1f;
            s.timeSlot = (int) (rng() % 18) - 1; s.volSlot = (int) (rng() % 18) - 1; s.timeCustom = u() < 0.2f;
            s.timeBeats = (double) (1 << (rng() % 5)); s.volBeats = (double) (1 << (rng() % 5));
            s.timeAmount = u(); s.volAmount = u(); s.mix = u();
            s.timeFadeMs = 1.0f + 49.0f * u(); s.volAttackMs = 100.0f * u(); s.volReleaseMs = 100.0f * u();
            s.snapBeats = u() < 0.5f ? 0.0 : 1.0;
            s.padStop = u() < 0.1f; s.padReverse = u() < 0.1f; s.padHalf = u() < 0.1f; s.padStutter = u() < 0.1f;
            s.padGate = u() < 0.1f; s.padMute = u() < 0.05f;
            r.bpm = u() < 0.05f ? 0.0 : 20.0 + 280.0 * u();
            if (u() < 0.1f) r.pos = (int64_t) (rng() % 10000000) - 1000000;
            r.playing = u() < 0.9f;
            r.block = u() < 0.1f ? 1 : 1 + (int) (rng() % 4097);
            for (int e = 0; e < 4; ++e)
            {
                auto& c = bank->decks[rng() % 2][rng() % (kSlots + 1)];
                c.addPoint (u(), u());
                c.paintStep (u(), u(), u());
                c.p[(size_t) (rng() % (unsigned) c.n)].bend = 2.0f * u() - 1.0f;
            }
            r.e->setCurves (*bank);
            for (float v : r.run (0.05, [&] (int64_t) { return 0.8 * (2.0 * (double) u() - 1.0); }))
            {
                ok = ok && std::isfinite (v);
                peak = std::max (peak, std::abs (v));
            }
        }
        CHECK (ok, "%.0f Hz: finite", fs);
        CHECK (peak < 1.6f, "%.0f Hz: no runaway level (peak %.2f from 0.8 noise)", fs, peak);
        r.e->process (nullptr, nullptr, 0, {});
        // broken input is ignored, and doesn't stay in the history
        float l[3] = { std::nanf (""), INFINITY, 0.1f }, rr[3] = { 0.1f, -INFINITY, std::nanf ("") };
        r.e->process (l, rr, 3, {});
        ok = true;
        for (float v : r.run (1.0, [] (int64_t) { return 0.1; })) ok = ok && std::isfinite (v);
        CHECK (ok, "NaN and infinity from another plugin don't get stuck");
    }
    Rig q; q.s.timeSlot = 12; q.s.volSlot = 1; q.start();
    float worst = 0;
    for (float v : q.run (3.0, [] (int64_t) { return 0.0; })) worst = std::max (worst, std::abs (v));
    CHECK (sameValue (worst, 0.0f), "silence in, silence out");
}

static void testBlockSizeIndependence()
{
    section ("The block size doesn't change the result");
    auto render = [] (int block)
    {
        Rig r; r.block = block; r.s.timeSlot = 12; r.s.volSlot = 1; r.start();
        return r.run (4.0, [] (int64_t n) { return sineAt (220.0, 48000.0, (double) n); });
    };
    const auto a = render (512);
    for (int block : { 1, 64, 777, 4096 })
    {
        const auto b = render (block);
        double worst = 0;
        for (size_t i = 0; i < a.size(); ++i) worst = std::max (worst, (double) std::abs (a[i] - b[i]));
        CHECK (worst < 1e-3, "block %d differs by %.6f", block, worst);
    }
}

static void testCpu()
{
    if (T8ME_UNDER_SANITIZER) return;
    section ("CPU");
    Rig r; r.s.timeSlot = 1; r.s.volSlot = 1; r.start();
    const auto t0 = std::chrono::steady_clock::now();
    r.run (20.0, [] (int64_t n) { return (n & 64) != 0 ? 0.3 : -0.3; });
    const double sec = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    std::printf ("  %.2f %% of one core at 48 kHz\n", sec / 20.0 * 100.0);
    CHECK (sec < 4.0, "real time with plenty to spare (%.2f s for 20 s)", sec);
}

int main()
{
    testCurves();
    testFreehand();
    testTransparency();
    testSpeeds();
    testRepeat();
    testClicks();
    testVolume();
    testPads();
    testQuality();
    testHostOddities();
    testBlockSizeIndependence();
    testFuzz();
    testCpu();
    std::printf ("\n%d checks, %d failed\n", passes + failures, failures);
    return failures == 0 ? 0 : 1;
}
