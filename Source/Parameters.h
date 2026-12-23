// T8ME - parameter IDs, layout, factory presets
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/TimeVolumeEngine.h"

namespace t8me::params
{
// IDs are part of saved projects: never rename them.
#define T8ME_PARAM(name) inline constexpr const char* name = #name;
T8ME_PARAM (inGain) T8ME_PARAM (mix) T8ME_PARAM (outGain) T8ME_PARAM (bypass)
T8ME_PARAM (timeOn) T8ME_PARAM (timeSlot) T8ME_PARAM (timeLen) T8ME_PARAM (timeAmt) T8ME_PARAM (timeFade)
T8ME_PARAM (volOn) T8ME_PARAM (volSlot) T8ME_PARAM (volLen) T8ME_PARAM (volAmt) T8ME_PARAM (volAtk) T8ME_PARAM (volRel)
T8ME_PARAM (padStop) T8ME_PARAM (padRev) T8ME_PARAM (padHalf) T8ME_PARAM (padStut) T8ME_PARAM (padGate) T8ME_PARAM (padMute)
T8ME_PARAM (snap) T8ME_PARAM (stopTime) T8ME_PARAM (stutLen) T8ME_PARAM (gateLen)
T8ME_PARAM (timeCustom)
#undef T8ME_PARAM

inline constexpr const char* padIds[6] = { padStop, padRev, padHalf, padStut, padGate, padMute };

inline const std::array<double, 5>& cycleBeats() { static const std::array<double, 5> b { 1.0, 2.0, 4.0, 8.0, 16.0 }; return b; }
inline juce::StringArray cycleNames() { return { "1 beat", "2 beats", "4 beats", "8 beats", "16 beats" }; }
inline const std::array<double, 8>& sliceBeats() { static const std::array<double, 8> b { 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125, 1.0 / 12.0, 0.0625 }; return b; }
inline juce::StringArray sliceNames() { return { "1/4", "1/8", "1/8 T", "1/16", "1/16 T", "1/32", "1/32 T", "1/64" }; }
inline const std::array<double, 4>& snapBeats() { static const std::array<double, 4> b { 0.0, 0.25, 1.0, 4.0 }; return b; }
inline juce::StringArray snapNames() { return { "Off", "1/16", "1 beat", "4 beats" }; }

inline juce::StringArray slotNames (int deck)
{
    juce::StringArray a;
    for (const auto& c : factoryCurves (deck))
        a.add (juce::String (a.size() + 1) + " " + c.name);
    return a;
}

inline juce::NormalisableRange<float> skewed (float lo, float hi, float centre)
{
    juce::NormalisableRange<float> r (lo, hi, 0.0f);
    r.setSkewForCentre (centre);
    return r;
}

inline juce::String fmt (float v, int decimals, const juce::String& unit)
{
    const auto number = decimals <= 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, decimals);
    return number + (unit.isEmpty() ? "" : " " + unit);
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    auto addFloat = [&] (const char* id, const String& name, NormalisableRange<float> range, float def,
                         std::function<String (float, int)> toText, const String& label)
    {
        auto fromText = [] (const String& t) { return t.retainCharacters ("0123456789.-+").getFloatValue(); };
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, def,
                        AudioParameterFloatAttributes().withLabel (label).withStringFromValueFunction (std::move (toText))
                                                       .withValueFromStringFunction (fromText)));
    };
    auto addBool = [&] (const char* id, const String& name, bool def) { layout.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };
    auto addChoice = [&] (const char* id, const String& name, const StringArray& items, int def)
    { layout.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, items, def)); };
    auto dB  = [] (float v, int) { return fmt (v, 1, "dB"); };
    auto pct = [] (float v, int) { return fmt (v, 0, "%"); };
    auto ms  = [] (float v, int) { return v < 9.95f ? fmt (v, 1, "ms") : fmt (v, 0, "ms"); };

    addFloat  (inGain,   "Input Gain", { -24.0f, 24.0f, 0.01f }, 0.0f, dB, "dB");
    addFloat  (mix,      "Mix", { 0.0f, 100.0f, 0.1f }, 100.0f, pct, "%");
    addFloat  (outGain,  "Output Trim", { -24.0f, 12.0f, 0.01f }, 0.0f, dB, "dB");
    addBool   (bypass,   "Bypass", false);

    addBool   (timeOn,   "Time On", true);
    addChoice (timeSlot, "Time Curve", slotNames (deckTime), 0);
    addChoice (timeLen,  "Time Length", cycleNames(), 2);
    addFloat  (timeAmt,  "Time Amount", { 0.0f, 100.0f, 0.1f }, 100.0f, pct, "%");
    addFloat  (timeFade, "Time Crossfade", skewed (1.0f, 50.0f, 10.0f), 5.0f, ms, "ms");

    addBool   (volOn,    "Volume On", true);
    addChoice (volSlot,  "Volume Curve", slotNames (deckVolume), 0);
    addChoice (volLen,   "Volume Length", cycleNames(), 2);
    addFloat  (volAmt,   "Volume Amount", { 0.0f, 100.0f, 0.1f }, 100.0f, pct, "%");
    addFloat  (volAtk,   "Volume Attack", skewed (0.5f, 100.0f, 10.0f), 2.0f, ms, "ms");
    addFloat  (volRel,   "Volume Release", skewed (0.5f, 100.0f, 10.0f), 4.0f, ms, "ms");

    addBool   (padStop,  "Pad Tape Stop", false);
    addBool   (padRev,   "Pad Reverse", false);
    addBool   (padHalf,  "Pad Half Speed", false);
    addBool   (padStut,  "Pad Stutter", false);
    addBool   (padGate,  "Pad Gate", false);
    addBool   (padMute,  "Pad Mute", false);
    addChoice (snap,     "Snap", snapNames(), 0);
    addFloat  (stopTime, "Stop Time", skewed (50.0f, 4000.0f, 600.0f), 500.0f, ms, "ms");
    addChoice (stutLen,  "Stutter Size", sliceNames(), 3);
    addChoice (gateLen,  "Gate Size", sliceNames(), 3);
    addBool   (timeCustom, "Custom Time Curve", false);
    return layout;
}

// Reads the current parameter values into engine settings (audio-thread safe: atomic loads only)
class ParameterReader
{
public:
    explicit ParameterReader (juce::AudioProcessorValueTreeState& s)
    {
        auto get = [&s] (const char* id) { auto* p = s.getRawParameterValue (id); jassert (p != nullptr); return p; };
        pIn = get (inGain); pMix = get (mix); pOut = get (outGain); pBypass = get (bypass);
        pTOn = get (timeOn); pTSlot = get (timeSlot); pTLen = get (timeLen); pTAmt = get (timeAmt); pTFade = get (timeFade);
        pVOn = get (volOn); pVSlot = get (volSlot); pVLen = get (volLen); pVAmt = get (volAmt); pVAtk = get (volAtk); pVRel = get (volRel);
        for (size_t i = 0; i < 6; ++i) pPads[i] = get (padIds[i]);
        pSnap = get (snap); pStop = get (stopTime); pStut = get (stutLen); pGate = get (gateLen); pCustom = get (timeCustom);
    }

    EngineSettings read() const
    {
        EngineSettings s;
        s.inGainDb = pIn->load(); s.mix = pMix->load() * 0.01f; s.outGainDb = pOut->load(); s.bypass = on (pBypass);
        s.timeOn = on (pTOn); s.timeSlot = index (pTSlot, kSlots); s.timeCustom = on (pCustom); s.timeBeats = cycleBeats()[(size_t) index (pTLen, 5)];
        s.timeAmount = pTAmt->load() * 0.01f; s.timeFadeMs = pTFade->load();
        s.volOn = on (pVOn); s.volSlot = index (pVSlot, kSlots); s.volBeats = cycleBeats()[(size_t) index (pVLen, 5)];
        s.volAmount = pVAmt->load() * 0.01f; s.volAttackMs = pVAtk->load(); s.volReleaseMs = pVRel->load();
        s.padStop = on (pPads[0]); s.padReverse = on (pPads[1]); s.padHalf = on (pPads[2]);
        s.padStutter = on (pPads[3]); s.padGate = on (pPads[4]); s.padMute = on (pPads[5]);
        s.snapBeats = snapBeats()[(size_t) index (pSnap, 4)];
        s.stopMs = pStop->load();
        s.stutterBeats = sliceBeats()[(size_t) index (pStut, 8)];
        s.gateBeats = sliceBeats()[(size_t) index (pGate, 8)];
        return s;
    }

private:
    using P = std::atomic<float>*;
    static bool on (P p) { return p->load() >= 0.5f; }
    static int index (P p, int count) { return juce::jlimit (0, count - 1, juce::roundToInt (p->load())); }
    P pIn, pMix, pOut, pBypass, pTOn, pTSlot, pTLen, pTAmt, pTFade, pVOn, pVSlot, pVLen, pVAmt, pVAtk, pVRel, pSnap, pStop, pStut, pGate, pCustom;
    std::array<P, 6> pPads {};
};

//==============================================================================
enum PresetGroup { gStart, gPump, gGates, gSpeed, gReverse, gRepeats, gTrap, gTransitions, kPresetGroups };
inline constexpr const char* presetGroupNames[kPresetGroups] = { "Start", "Pump", "Gates", "Speed", "Reverse", "Repeats", "Dark trap", "Transitions" };

struct Preset { const char* name; PresetGroup group; std::vector<std::pair<const char*, float>> values; };

// Slots are named by number as shown in the plugin (1-16); lengths in beats.
// Projects save the preset's position in this list: add new ones at the end only. The menu sorts them by group.
inline const std::vector<Preset>& factoryPresets()
{
    using Values = std::vector<std::pair<const char*, float>>;
    auto len = [] (int beats) { return beats >= 16 ? 4.0f : beats >= 8 ? 3.0f : beats >= 4 ? 2.0f : beats >= 2 ? 1.0f : 0.0f; };
    auto make = [len] (PresetGroup group, const char* name, int tSlot, int tBeats, int vSlot, int vBeats, Values more = {})
    {
        Values v { { timeSlot, (float) (tSlot - 1) }, { timeLen, len (tBeats) }, { volSlot, (float) (vSlot - 1) }, { volLen, len (vBeats) } };
        v.insert (v.end(), more.begin(), more.end());
        return Preset { name, group, v };
    };
    static const std::vector<Preset> presets {
        { "Init (transparent)", gStart, {} },
        // ---- Pump
        make (gPump, "Sidechain Classic", 1, 4, 2, 4),
        make (gPump, "Sidechain Gentle",  1, 4, 2, 4,  { { volAmt, 45.0f } }),
        make (gPump, "Deep Pump",         1, 4, 3, 4),
        make (gPump, "Half-Time Pump",    1, 4, 3, 8,  { { volAmt, 85.0f } }),
        make (gPump, "Offbeat Bass",      1, 4, 9, 4,  { { volAtk, 4.0f }, { volRel, 8.0f } }),
        // ---- Gates
        make (gGates, "Gate 1/8",          1, 4, 4, 4),
        make (gGates, "Gate 1/16",         1, 4, 5, 4),
        make (gGates, "Gate 1/32",         1, 4, 5, 2),
        make (gGates, "Trance Gate",       1, 4, 6, 4),
        make (gGates, "Soft Trance Gate",  1, 4, 6, 4,  { { volAmt, 70.0f }, { volAtk, 12.0f }, { volRel, 25.0f } }),
        make (gGates, "Pluck Maker",       1, 4, 15, 4),
        make (gGates, "Tresillo Chop",     1, 4, 11, 4),
        make (gGates, "Slow Tremolo",      1, 4, 10, 8, { { volAmt, 80.0f } }),
        // ---- Speed
        make (gSpeed, "Half Speed",        2, 4, 1, 4),
        make (gSpeed, "Half Speed 2 Bars", 2, 8, 1, 4),
        make (gSpeed, "Half Speed Blend",  2, 4, 1, 4,  { { mix, 50.0f } }),
        make (gSpeed, "Double Time",       15, 4, 1, 4),
        make (gSpeed, "Tape Stop",         11, 4, 1, 4),
        make (gSpeed, "Slow Tape Stop",    11, 16, 1, 4),
        make (gSpeed, "Tape Spin-Up",      12, 4, 1, 4),
        // ---- Reverse
        make (gReverse, "Reverse 2 Beats",   8, 4, 1, 4),
        make (gReverse, "Reverse Every Beat",9, 4, 1, 4),
        make (gReverse, "Reverse Fill",      10, 8, 1, 4),
        make (gReverse, "Reverse Swells",    9, 4, 13, 4, { { timeFade, 12.0f } }),
        // ---- Repeats
        make (gRepeats, "Beat Repeat",       5, 4, 1, 4),
        make (gRepeats, "Repeat the Bar",    4, 8, 1, 4),
        make (gRepeats, "End Roll",          6, 4, 1, 4),
        make (gRepeats, "Speeding Roll",     7, 4, 1, 4),
        make (gRepeats, "Stutter Intro",     14, 4, 1, 4),
        make (gRepeats, "DJ Scratch",        13, 4, 1, 4, { { timeFade, 2.0f } }),
        // ---- Dark trap
        make (gTrap, "Trap Hat Chop",     1, 4, 16, 4),
        make (gTrap, "Dark Half-Time",    2, 8, 3, 8,  { { volAmt, 60.0f } }),
        make (gTrap, "Phonk Drag",        3, 4, 2, 4,  { { volAmt, 70.0f } }),
        make (gTrap, "Broken Tape",       16, 4, 12, 4),
        make (gTrap, "808 Stop",          11, 8, 14, 8, { { volRel, 60.0f } }),
        // ---- Builds and transitions
        make (gTransitions, "Riser Fade",        7, 8, 7, 8),
        make (gTransitions, "Drop Out",          6, 8, 14, 8),
        make (gTransitions, "Outro Slow Down",   11, 16, 8, 16),
        make (gTransitions, "Glitch Machine",    16, 2, 6, 4),
        // ==== 1.1.0
        // ---- Pump
        make (gPump, "Eighth-Note Pump",      1, 4, 2, 2,   { { volAmt, 75.0f } }),
        make (gPump, "Breathing Pad",         1, 4, 13, 8,  { { volAmt, 60.0f }, { volAtk, 20.0f }, { volRel, 60.0f } }),
        make (gPump, "Triplet Pump",          1, 4, 3, 4,   { { padGate, 1.0f }, { gateLen, 4.0f }, { volAmt, 80.0f } }),
        // ---- Gates (the triplets come from the Gate pad, left on)
        make (gGates, "Triplet Gate 1/8",     1, 4, 1, 4,   { { padGate, 1.0f }, { gateLen, 2.0f } }),
        make (gGates, "Triplet Gate 1/16",    1, 4, 1, 4,   { { padGate, 1.0f }, { gateLen, 4.0f } }),
        make (gGates, "Fast Trance Gate",     1, 4, 6, 2),
        make (gGates, "Eighth-Note Plucks",   1, 4, 15, 8),
        make (gGates, "Slow Tresillo",        1, 4, 11, 8,  { { volAmt, 90.0f }, { volRel, 10.0f } }),
        make (gGates, "Fast Tremolo",         1, 4, 10, 2,  { { volAmt, 65.0f } }),
        // ---- Speed: Amount scales the slope, so these land on real intervals
        make (gSpeed, "Down a Semitone",      2, 4, 1, 4,   { { timeAmt, 11.2f } }),   // speed 0.944
        make (gSpeed, "Down a Fourth",        2, 4, 1, 4,   { { timeAmt, 50.0f } }),   // speed 0.75
        make (gSpeed, "Up a Fifth",           15, 4, 1, 4,  { { timeAmt, 50.0f } }),   // speed 1.5
        make (gSpeed, "Stop Every Beat",      11, 1, 1, 4),
        make (gSpeed, "Quick Spin-Ups",       12, 2, 1, 4),
        // ---- Reverse
        make (gReverse, "Reverse a Bar",      8, 8, 1, 4),
        make (gReverse, "Reverse Eighths",    9, 2, 1, 4),
        make (gReverse, "Half-Speed Reverse", 8, 4, 1, 4,   { { timeAmt, 75.0f } }),   // speed -0.5
        make (gReverse, "Reverse Shadow",     9, 4, 1, 4,   { { mix, 40.0f }, { timeFade, 15.0f } }),
        // ---- Repeats
        make (gRepeats, "Eighth Repeats",     5, 2, 1, 4),
        make (gRepeats, "Sixteenth Repeats",  5, 1, 1, 4,   { { timeFade, 2.0f } }),
        make (gRepeats, "Gated Repeat",       5, 4, 5, 4),
        make (gRepeats, "Fast Scratch",       13, 2, 1, 4,  { { timeFade, 2.0f } }),
        // ---- Dark trap
        make (gTrap, "Hat Rolls 1/32",        1, 4, 16, 2,  { { volAtk, 1.0f }, { volRel, 2.0f } }),
        make (gTrap, "Slowed and Chopped",    2, 8, 16, 4),
        make (gTrap, "Haunted Fourth",        2, 8, 3, 8,   { { timeAmt, 50.0f }, { volAmt, 55.0f } }),
        make (gTrap, "Memphis Rewind",        10, 4, 12, 4),
        make (gTrap, "Bar-End Choke",         1, 4, 14, 4,  { { volRel, 30.0f } }),
        // ---- Transitions
        make (gTransitions, "Long Rewind",    10, 16, 1, 4),
        make (gTransitions, "Vanishing Roll", 7, 8, 8, 8),
        make (gTransitions, "Fade Up 4 Bars", 1, 4, 7, 16),
    };
    return presets;
}
} // namespace t8me::params
