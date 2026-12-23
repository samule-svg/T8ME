// T8ME - the 16 factory time curves and 16 factory volume curves
#pragma once

#include "Curve.h"
#include <initializer_list>

namespace t8me
{
constexpr int kSlots = 16;
constexpr int kCustomSlot = kSlots;   // the time deck's extra curve, drawn by hand and played by the CUSTOM CURVE button
enum Deck { deckTime = 0, deckVolume = 1 };
constexpr int slotCount (int deck) noexcept { return deck == deckTime ? kSlots + 1 : kSlots; }

struct NamedCurve { const char* name; Curve curve; };

namespace detail
{
inline Curve pts (std::initializer_list<CurvePoint> l) { return Curve::from (l.begin(), (int) l.size()); }

// Flat steps of equal width
inline Curve steps (std::initializer_list<float> ys)
{
    std::vector<CurvePoint> v;
    const float w = 1.0f / (float) ys.size();
    float x = 0.0f;
    for (float y : ys)
    {
        v.push_back ({ x, y, 0.0f });
        v.push_back ({ x + w, y, 0.0f });
        x += w;
    }
    return Curve::from (v.data(), (int) v.size());
}

// The same ramp a -> b, 'count' times over the cycle
inline Curve saws (int count, float a, float b, float bend)
{
    std::vector<CurvePoint> v;
    for (int i = 0; i < count; ++i)
    {
        v.push_back ({ (float) i / (float) count, a, bend });
        v.push_back ({ (float) (i + 1) / (float) count, b, 0.0f });
    }
    return Curve::from (v.data(), (int) v.size());
}

// On/off gate: 'open' is the part of each division that lets sound through
inline Curve gate (std::initializer_list<int> pattern, float open)
{
    std::vector<CurvePoint> v;
    const float w = 1.0f / (float) pattern.size();
    float x = 0.0f;
    for (int on : pattern)
    {
        const float y = on != 0 ? 1.0f : 0.0f;
        v.push_back ({ x, y, 0.0f });
        v.push_back ({ x + w * open, y, 0.0f });
        v.push_back ({ x + w * open, 0.0f, 0.0f });
        v.push_back ({ x + w, 0.0f, 0.0f });
        x += w;
    }
    return Curve::from (v.data(), (int) v.size());
}
} // namespace detail

// Time: y is how far back the sound is read, in cycles. Speed = 1 - slope: flat = normal,
// slope 0.5 = half speed, slope 1 = frozen, slope 2 = reverse, slope -1 = double speed.
inline const std::vector<NamedCurve>& factoryTimeCurves()
{
    using namespace detail;
    constexpr float parabola = 1.0f / 3.0f;
    static const std::vector<NamedCurve> c {
        { "Straight",      Curve::flat (0.0f) },
        { "Half Speed",    saws (1, 0.0f, 0.5f, 0.0f) },
        { "Half x2",       saws (2, 0.0f, 0.25f, 0.0f) },
        { "Repeat Half",   steps ({ 0.0f, 0.5f }) },
        { "Repeat 1/4",    steps ({ 0.0f, 0.25f, 0.5f, 0.75f }) },
        { "End Roll",      pts ({ { 0, 0, 0 }, { 0.8125f, 0, 0 }, { 0.8125f, 0.0625f, 0 }, { 0.875f, 0.0625f, 0 }, { 0.875f, 0.125f, 0 },
                                  { 0.9375f, 0.125f, 0 }, { 0.9375f, 0.1875f, 0 }, { 1, 0.1875f, 0 } }) },
        { "Speeding Roll", pts ({ { 0, 0, 0 }, { 0.625f, 0, 0 }, { 0.625f, 0.125f, 0 }, { 0.75f, 0.125f, 0 }, { 0.75f, 0.25f, 0 }, { 0.8125f, 0.25f, 0 },
                                  { 0.8125f, 0.3125f, 0 }, { 0.875f, 0.3125f, 0 }, { 0.875f, 0.375f, 0 }, { 0.90625f, 0.375f, 0 },
                                  { 0.90625f, 0.40625f, 0 }, { 0.9375f, 0.40625f, 0 }, { 0.9375f, 0.4375f, 0 }, { 0.96875f, 0.4375f, 0 },
                                  { 0.96875f, 0.46875f, 0 }, { 1, 0.46875f, 0 } }) },
        { "Reverse",       saws (2, 0.0f, 1.0f, 0.0f) },
        { "Reverse 1/4",   saws (4, 0.0f, 0.5f, 0.0f) },
        { "Reverse End",   pts ({ { 0, 0, 0 }, { 0.75f, 0, 0 }, { 1, 0.5f, 0 } }) },
        { "Tape Stop",     pts ({ { 0, 0, 0 }, { 0.5f, 0, parabola }, { 1, 0.25f, 0 } }) },
        { "Tape Start",    pts ({ { 0, 0, -parabola }, { 0.5f, 0.25f, 0 }, { 0.5f, 0, 0 }, { 1, 0, 0 } }) },
        { "Scratch",       pts ({ { 0, 0, 0 }, { 0.5f, 0, 0 }, { 0.5625f, 0.125f, 0 }, { 0.625f, 0, 0 }, { 0.6875f, 0.125f, 0 }, { 0.75f, 0, 0 },
                                  { 0.8125f, 0.125f, 0 }, { 0.875f, 0, 0 }, { 0.9375f, 0.125f, 0 }, { 1, 0, 0 } }) },
        { "Stutter Start", steps ({ 0.0f, 0.0625f, 0.125f, 0.1875f, 0.25f, 0.3125f, 0.375f, 0.4375f, 0, 0, 0, 0, 0, 0, 0, 0 }) },
        { "Double Time",   saws (2, 0.5f, 0.0f, 0.0f) },
        { "Broken",        steps ({ 0.0f, 0.125f, 0.0f, 0.25f, 0.125f, 0.375f, 0.25f, 0.5f }) },
    };
    return c;
}

// Volume: y is the gain, 0 to 1
inline const std::vector<NamedCurve>& factoryVolumeCurves()
{
    using namespace detail;
    static const std::vector<NamedCurve> c {
        { "Open",          Curve::flat (1.0f) },
        { "Sidechain",     saws (4, 0.15f, 1.0f, -0.35f) },
        { "Deep Pump",     saws (4, 0.0f, 1.0f, 0.2f) },
        { "Gate 1/8",      gate ({ 1, 1, 1, 1, 1, 1, 1, 1 }, 0.5f) },
        { "Gate 1/16",     gate ({ 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 }, 0.5f) },
        { "Trance Gate",   gate ({ 1, 0, 1, 1, 0, 1, 1, 0, 1, 1, 0, 1, 1, 0, 1, 1 }, 0.75f) },
        { "Fade In",       saws (1, 0.0f, 1.0f, 0.33f) },
        { "Fade Out",      saws (1, 1.0f, 0.0f, -0.33f) },
        { "Offbeat",       steps ({ 0, 1, 0, 1, 0, 1, 0, 1 }) },
        { "Tremolo",       pts ({ { 0, 1, 0 }, { 0.125f, 0.3f, 0 }, { 0.25f, 1, 0 }, { 0.375f, 0.3f, 0 }, { 0.5f, 1, 0 },
                                  { 0.625f, 0.3f, 0 }, { 0.75f, 1, 0 }, { 0.875f, 0.3f, 0 }, { 1, 1, 0 } }) },
        { "Tresillo",      pts ({ { 0, 1, -0.2f }, { 0.375f, 0, 0 }, { 0.375f, 1, -0.2f }, { 0.75f, 0, 0 }, { 0.75f, 1, -0.2f }, { 1, 0, 0 } }) },
        { "Chop End",      pts ({ { 0, 1, 0 }, { 0.75f, 1, 0 }, { 0.75f, 0, 0 }, { 0.8125f, 0, 0 }, { 0.8125f, 1, 0 }, { 0.875f, 1, 0 },
                                  { 0.875f, 0, 0 }, { 0.9375f, 0, 0 }, { 0.9375f, 1, 0 }, { 1, 1, 0 } }) },
        { "Swells",        saws (4, 0.0f, 1.0f, 0.55f) },
        { "Drop Out",      pts ({ { 0, 1, 0 }, { 0.75f, 1, 0 }, { 0.75f, 0, 0 }, { 1, 0, 0 } }) },
        { "Plucks 1/16",   saws (16, 1.0f, 0.0f, -0.25f) },
        { "Trap Chop",     gate ({ 1, 0, 0, 1, 0, 0, 1, 0, 1, 0, 1, 1, 1, 1, 1, 1 }, 0.8f) },
    };
    return c;
}

inline const std::vector<NamedCurve>& factoryCurves (int deck)
{
    return deck == deckTime ? factoryTimeCurves() : factoryVolumeCurves();
}

// What a slot holds before anyone draws in it (the custom curve starts as normal playback)
inline const Curve& factoryCurve (int deck, int slot)
{
    static const Curve blank = Curve::flat (0.0f);
    return slot < kSlots ? factoryCurves (deck)[(size_t) slot].curve : blank;
}

struct CurveBank
{
    std::array<std::array<Curve, (size_t) kSlots + 1>, 2> decks;
    CurveBank()
    {
        for (int d = 0; d < 2; ++d)
            for (int s = 0; s < slotCount (d); ++s)
                decks[(size_t) d][(size_t) s] = factoryCurve (d, s);
    }
};
} // namespace t8me
