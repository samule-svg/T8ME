// T8ME - the whole effect: Input -> Time -> Volume -> Mix -> Output, locked to the song position
#pragma once

#include "FactoryCurves.h"
#include "TimeReader.h"
#include <atomic>

namespace t8me
{
struct EngineSettings
{
    float inGainDb = 0.0f, mix = 1.0f, outGainDb = 0.0f;
    bool bypass = false;

    bool timeOn = true;
    int timeSlot = 0;
    bool timeCustom = false; // play the hand-drawn curve instead of the slot
    double timeBeats = 4.0;
    float timeAmount = 1.0f, timeFadeMs = 5.0f;

    bool volOn = true;
    int volSlot = 0;
    double volBeats = 4.0;
    float volAmount = 1.0f, volAttackMs = 2.0f, volReleaseMs = 4.0f;

    double snapBeats = 0.0; // 0 = slots and pads act at once, otherwise at the next multiple of this
    bool padStop = false, padReverse = false, padHalf = false, padStutter = false, padGate = false, padMute = false;
    float stopMs = 500.0f;
    double stutterBeats = 0.25, gateBeats = 0.25;
};

struct Transport
{
    bool playing = false, hasPosition = false;
    double beat = 0.0, bpm = 120.0;
};

struct EngineMeters
{
    static constexpr int kBins = 256;
    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f };          // since last read
    std::atomic<float> speed { 1.0f }, delayBeats { 0.0f }, gain { 1.0f }, bpm { 120.0f };
    std::atomic<float> phase[2] { 0.0f, 0.0f };                    // place in each deck's cycle, 0..1
    std::atomic<double> beat { 0.0 };
    std::atomic<int> activeSlot[2] { 0, 0 }, activePad { 0 };
    std::atomic<float> scope[2][kBins] {};                         // output level around each cycle

    static float consume (std::atomic<float>& a) noexcept { return a.exchange (0.0f); }
    static void raise (std::atomic<float>& a, float v) noexcept { if (v > a.load()) a.store (v); }
};

class TimeVolumeEngine
{
public:
    enum Pad { padNone = 0, padTapeStop, padReversed, padHalfSpeed, padStuttering };

    static constexpr int getLatency() noexcept { return TimeReader::kLatency; }

    void prepare (double sampleRate)
    {
        fs = clampT (sampleRate, 8000.0, 768000.0);
        reader.prepare (fs);
        for (auto* sm : { &inGain, &outGain, &mix, &bypass, &amount })
            sm->reset (fs, 0.02, 0.0f);
        reset();
    }

    // Starts at the current settings: nothing fades in from the defaults
    void reset()
    {
        reader.reset();
        for (auto& d : rawDelay)
            d.fill (0.0f);
        rawPos = 0;
        updateTargets();
        for (auto* sm : { &inGain, &outGain, &mix, &bypass, &amount })
            sm->snapToTarget();
        slot = { wantedSlot (deckTime), wantedSlot (deckVolume) };
        for (auto& r : curveReader)
            r.invalidate();
        activePad = padNone;
        gateOn = false;
        samplesPerBeatSmooth = 0.0;
        volA = volB = 1.0f;
        volStarted = false;
        wasPlaying = false;
    }

    void setSettings (const EngineSettings& n) noexcept
    {
        s = n;
        s.timeBeats = clampT (s.timeBeats, 0.0625, 64.0);
        s.volBeats = clampT (s.volBeats, 0.0625, 64.0);
        s.stutterBeats = clampT (s.stutterBeats, 0.015625, 16.0);
        s.gateBeats = clampT (s.gateBeats, 0.015625, 16.0);
    }

    // Called on the audio thread, only when a curve changed
    void setCurves (const CurveBank& b) noexcept
    {
        bank = b;
        for (auto& r : curveReader)
            r.invalidate();
    }

    EngineMeters& getMeters() noexcept { return meters; }

    void process (float* L, float* R, int n, const Transport& tr) noexcept
    {
        if (n <= 0)
            return;
        ScopedFlushDenormals ftz;
        updateTargets();

        // ---- song position: the host's while it plays, our own clock carrying on when it's stopped
        const double bpm = std::isfinite (tr.bpm) ? clampT (tr.bpm, 10.0, 999.0) : 120.0;
        const double samplesPerBeat = fs * 60.0 / bpm, step = 1.0 / samplesPerBeat;
        double nudge = 0.0;
        int nudgeLeft = 0;
        if (tr.playing && ! wasPlaying)
            reader.forgetPast();
        wasPlaying = tr.playing;
        if (tr.playing && tr.hasPosition && std::isfinite (tr.beat))
        {
            const double error = tr.beat - beat;
            if (std::abs (error) * samplesPerBeat > 64.0)
                beat = tr.beat;                    // started, looped or moved
            else
            {
                nudgeLeft = std::max (n, 256);     // rounding in the host's position: ease it in, inaudibly
                nudge = error / nudgeLeft;
            }
        }
        if (samplesPerBeatSmooth <= 0.0)
            samplesPerBeatSmooth = samplesPerBeat;
        const double tempoCoeff = 1.0 - std::exp (-1.0 / (0.02 * fs));

        const int fadeLen = (int) std::lround (clampT (s.timeFadeMs, 0.5f, 100.0f) * 0.001 * fs);
        // Two one-pole stages: an edge is ~90 % done after the time on the knob
        auto coeff = [this] (float ms) { return (float) (1.0 - std::exp (-3.9 / (std::max (0.2, (double) ms) * 0.001 * fs))); };
        const float up = coeff (s.volAttackMs), down = coeff (s.volReleaseMs);
        float peakIn = 0.0f, peakOut = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            // The output comes out kLatency samples late and the host shifts it back, so read the
            // curves at the place in the song where this sample will be heard
            const double b = beat - kLatencyD * step;

            const float rawL = std::isfinite (L[i]) ? L[i] : 0.0f, rawR = std::isfinite (R[i]) ? R[i] : 0.0f;
            const float gIn = inGain.next();
            const float inL = rawL * gIn, inR = rawR * gIn;
            peakIn = std::max (peakIn, std::max (std::abs (inL), std::abs (inR)));
            reader.write (inL, inR);
            const float bypL = rawDelay[0][(size_t) rawPos], bypR = rawDelay[1][(size_t) rawPos];
            rawDelay[0][(size_t) rawPos] = rawL;
            rawDelay[1][(size_t) rawPos] = rawR;
            rawPos = rawPos + 1 == getLatency() ? 0 : rawPos + 1;
            const float dryL = reader.latestDry (0), dryR = reader.latestDry (1);

            if (! sameValue (samplesPerBeatSmooth, samplesPerBeat))
            {
                samplesPerBeatSmooth += tempoCoeff * (samplesPerBeat - samplesPerBeatSmooth);
                if (std::abs (samplesPerBeatSmooth - samplesPerBeat) < 1.0e-6 * samplesPerBeat)
                    samplesPerBeatSmooth = samplesPerBeat;
            }

            // ---- slot and pad changes, at once or on the grid
            const bool onGrid = s.snapBeats <= 0.0 || ! sameValue (std::floor (b / s.snapBeats + 1.0e-9), lastGrid);
            if (s.snapBeats > 0.0)
                lastGrid = std::floor (b / s.snapBeats + 1.0e-9);
            if (onGrid)
                for (int d = 0; d < 2; ++d)
                    if (slot[(size_t) d] != wantedSlot (d))
                    {
                        slot[(size_t) d] = wantedSlot (d);
                        curveReader[(size_t) d].invalidate();
                    }
            updatePads (onGrid);

            // ---- time
            const double phT = phaseOf (b, s.timeBeats);
            const double amt = amount.next();
            double target = 0.0;
            if (activePad != padNone)
                target = padDelay (samplesPerBeat);
            else if (s.timeOn)
                target = curveReader[0].eval (bank.decks[0][(size_t) slot[0]], phT) * amt * s.timeBeats * samplesPerBeatSmooth;
            float wetL, wetR;
            reader.read (target, fadeLen, wetL, wetR);

            // ---- volume
            const double phV = phaseOf (b, s.volBeats);
            float g = 1.0f;
            if (s.volOn)
                g = 1.0f - s.volAmount * (1.0f - (float) curveReader[1].eval (bank.decks[1][(size_t) slot[1]], phV));
            if (gateOn && phaseOf (b, s.gateBeats) >= 0.5)
                g = 0.0f;
            if (s.padMute)
                g = 0.0f;
            if (! volStarted)
            {
                volA = volB = g;
                volStarted = true;
            }
            const float c = g > volB ? up : down;
            volA += c * (g - volA);
            volB += c * (volA - volB);
            if (std::abs (g - volA) < 1.0e-6f && std::abs (g - volB) < 1.0e-6f)
                volA = volB = g;
            wetL *= volB;
            wetR *= volB;

            // ---- mix, output, bypass
            const float m = mix.next(), gOut = outGain.next(), byp = bypass.next();
            float oL = (m >= 1.0f ? wetL : dryL + m * (wetL - dryL)) * gOut;
            float oR = (m >= 1.0f ? wetR : dryR + m * (wetR - dryR)) * gOut;
            if (byp >= 1.0f)      { oL = bypL; oR = bypR; }
            else if (byp > 0.0f)  { oL += byp * (bypL - oL); oR += byp * (bypR - oR); }
            L[i] = oL;
            R[i] = oR;

            const float level = std::max (std::abs (oL), std::abs (oR));
            peakOut = std::max (peakOut, level);
            pushScope (0, phT, level);
            pushScope (1, phV, level);

            beat += step;
            if (nudgeLeft > 0) { beat += nudge; --nudgeLeft; }
            ++padAge;
        }

        EngineMeters::raise (meters.inPeak, peakIn);
        EngineMeters::raise (meters.outPeak, peakOut);
        meters.speed.store ((float) reader.getSpeed());
        meters.delayBeats.store ((float) (reader.getDelay() / samplesPerBeat));
        meters.gain.store (volB);
        meters.bpm.store ((float) bpm);
        meters.beat.store (beat);
        meters.phase[0].store ((float) phaseOf (beat, s.timeBeats));
        meters.phase[1].store ((float) phaseOf (beat, s.volBeats));
        for (size_t d = 0; d < 2; ++d)
            meters.activeSlot[d].store (slot[d]);
        meters.activePad.store (activePad);
    }

private:
    static constexpr double kLatencyD = TimeReader::kLatency;

    static double phaseOf (double b, double length) noexcept
    {
        // The tiny offset makes a sample that is meant to be on the grid land on it, whatever the rounding
        const double x = (b + 1.0e-9) / length, f = x - std::floor (x);
        return f < 1.0 ? f : 0.0;
    }

    int wantedSlot (int deck) const noexcept
    {
        if (deck == deckTime && s.timeCustom)
            return kCustomSlot;
        return clampT (deck == deckTime ? s.timeSlot : s.volSlot, 0, kSlots - 1);
    }

    void updateTargets() noexcept
    {
        inGain.setTarget (dbToGain (s.inGainDb));
        outGain.setTarget (dbToGain (s.outGainDb));
        mix.setTarget (s.mix > 0.9999f ? 1.0f : clampT (s.mix, 0.0f, 1.0f)); // same for a Mix knob at 100 %
        bypass.setTarget (s.bypass ? 1.0f : 0.0f);
        amount.setTarget (clampT (s.timeAmount, 0.0f, 1.0f));
    }

    // Pads start on the grid (Snap) and let go at once. If several are held the first in this order wins.
    void updatePads (bool onGrid) noexcept
    {
        const int wanted = s.padStop ? padTapeStop : s.padReverse ? padReversed : s.padHalf ? padHalfSpeed : s.padStutter ? padStuttering : padNone;
        if (wanted != activePad && (onGrid || wanted == padNone))
        {
            activePad = wanted;
            padAge = 0;
            padFrom = reader.getDelay(); // carry on from what is being heard now
        }
        if (! s.padGate)  gateOn = false;
        else if (onGrid)  gateOn = true;
    }

    double padDelay (double samplesPerBeat) const noexcept
    {
        const double e = (double) padAge;
        switch (activePad)
        {
            case padTapeStop:
            {
                const double T = std::max (1.0, (double) s.stopMs * 0.001 * fs);
                return padFrom + (e < T ? e * e / (2.0 * T) : T * 0.5 + (e - T));
            }
            case padReversed:   return padFrom + 2.0 * e;
            case padHalfSpeed:  return padFrom + 0.5 * e;
            case padStuttering:
            {
                const double slice = std::max (16.0, std::round (s.stutterBeats * samplesPerBeat));
                return padFrom + slice * std::floor (e / slice);
            }
            default: return 0.0;
        }
    }

    void pushScope (int d, double ph, float level) noexcept
    {
        const int bin = std::min ((int) (ph * EngineMeters::kBins), EngineMeters::kBins - 1);
        auto& sb = scopeBin[(size_t) d];
        auto& sp = scopePeak[(size_t) d];
        if (bin != sb)
        {
            meters.scope[d][sb].store (sp);
            sb = bin;
            sp = 0.0f;
        }
        sp = std::max (sp, level);
    }

    EngineSettings s;
    CurveBank bank;
    TimeReader reader;
    EngineMeters meters;
    std::array<CurveReader, 2> curveReader;
    std::array<int, 2> slot { 0, 0 }, scopeBin { 0, 0 };
    std::array<float, 2> scopePeak { 0.0f, 0.0f };
    std::array<std::array<float, (size_t) TimeReader::kLatency>, 2> rawDelay {};
    LinearSmoother inGain, outGain, mix, bypass, amount;
    double fs = 48000.0, beat = 0.0, samplesPerBeatSmooth = 0.0, lastGrid = -1.0e30, padFrom = 0.0;
    int64_t padAge = 0;
    int rawPos = 0, activePad = padNone;
    float volA = 1.0f, volB = 1.0f;
    bool gateOn = false, volStarted = false, wasPlaying = false;
};
} // namespace t8me
