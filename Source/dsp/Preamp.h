#pragma once

// Four-mode guitar preamp. Plain C++, no JUCE. Intended to run at an oversampled rate (the plugin runs it 4x).
//
// The four modes were fitted to recordings of a real preamp, one per mode, played from the same DI:
//   1 Clean    +1.8 dB, essentially transparent, only the very top of the signal rounds off
//   2 Warm     +5 dB, a little compression and even harmonics
//   3 Crunch   +9 dB, obvious compression and edge on hard picking
//   4 Cranked  +16 dB, heavy, asymmetric clipping with plenty of top
//
// Signal flow:   input HP -> gain (mode x drive) -> asymmetric soft clipper -> DC block -> top LP
//                -> tone tilt -> level -> dry/wet mix
// The clipper limits the positive and negative halves at different levels, which is where the even
// harmonics (and the "tube" feel of the lower modes) come from.

#include "Common.h"

namespace chaospedals
{
struct PreampParams
{
    int   mode  = 0;       // 0..3
    float drive = 0.5f;    // 0..1, 0.5 = the recorded gain of the mode, +-12 dB around it
    float tone  = 0.5f;    // 0..1, 0.5 = flat, tilts the balance of low against high
    float level = 0.5f;    // 0..1, 0.5 = 0 dB, 0 = -24 dB, 1 = +12 dB (before mix)
    float mix   = 1.0f;    // 0 = dry, 1 = wet
};

namespace preamp_detail
{
    constexpr int kCtl = 64;       // control-rate interval, in samples

    inline float tanhA (float x)
    {
        if (x >=  3.0f) return  1.0f;
        if (x <= -3.0f) return -1.0f;
        const float x2 = x * x;
        return x * (27.0f + x2) / (27.0f + 9.0f * x2);
    }

    // Per-mode constants (fitted).
    struct Mode
    {
        float gainDb;     // small-signal gain of the stage
        float limPos;     // where the positive half saturates
        float limNeg;     // where the negative half saturates
        float hpHz;       // input high-pass
        float lpHz;       // top roll-off after the clipper
    };

    inline const Mode& modeTable (int i)
    {
        static const Mode m[4] = {
            //  gain dB   +lim   -lim   HP Hz   LP Hz
            {  1.8f,     1.30f, 0.80f,  30.0f,  18000.0f },     // 1 Clean
            {  5.4f,     0.44f, 0.26f,  40.0f,  12000.0f },     // 2 Warm
            {  8.7f,     0.294f, 0.233f, 40.0f,  10000.0f },    // 3 Crunch
            { 15.9f,     0.170f, 0.109f, 40.0f,   9000.0f },    // 4 Cranked
        };
        return m[clampT (i, 0, 3)];
    }

    inline void glide (float& v, float target, float k) { v += (target - v) * k; }

    inline float sane (float v, float def, float lo, float hi)
    {
        if (! std::isfinite (v)) v = def;
        return clampT (v, lo, hi);
    }
} // namespace preamp_detail

//==============================================================================
class Preamp
{
public:
    // sampleRate = the rate this object actually runs at (the oversampled rate in the plugin)
    void prepare (double sampleRate)
    {
        fs = sampleRate > 8000.0 ? sampleRate : 176400.0;
        ctlK = 1.0f - std::exp (-(float) preamp_detail::kCtl / (0.020f * (float) fs));
        reset();
    }

    void reset()
    {
        hp.reset(); dcBlock.reset(); lpA.reset(); lpB.reset(); tiltLo.reset(); tiltHi.reset();
        params = PreampParams {};
        const auto& m = preamp_detail::modeTable (params.mode);
        gainDb = m.gainDb; limPos = m.limPos; limNeg = m.limNeg; hpHz = m.hpHz; lpHz = m.lpHz;
        drive = params.drive; tone = params.tone; level = params.level; mix = params.mix;
        ctlCounter = 0;
        snapNext = true;
        control (1.0f);
    }

    void setParams (const PreampParams& in)
    {
        PreampParams q = in;
        q.mode  = clampT (q.mode, 0, 3);
        q.drive = preamp_detail::sane (q.drive, 0.5f, 0.0f, 1.0f);
        q.tone  = preamp_detail::sane (q.tone,  0.5f, 0.0f, 1.0f);
        q.level = preamp_detail::sane (q.level, 0.5f, 0.0f, 1.0f);
        q.mix   = preamp_detail::sane (q.mix,   1.0f, 0.0f, 1.0f);
        params = q;

        if (snapNext)
        {
            snapNext = false;
            const auto& m = preamp_detail::modeTable (q.mode);
            gainDb = m.gainDb; limPos = m.limPos; limNeg = m.limNeg; hpHz = m.hpHz; lpHz = m.lpHz;
            drive = q.drive; tone = q.tone; level = q.level; mix = q.mix;
            control (1.0f);
        }
    }

    inline float process (float x)
    {
        if (--ctlCounter <= 0)
        {
            ctlCounter = preamp_detail::kCtl;
            control (ctlK);
        }

        float v = x - hp.lowpass (x);
        float u = v * gain;

        // asymmetric soft clipper, each half saturating at its own level
        float c = u >= 0.0f ? limPos * preamp_detail::tanhA (u / limPos)
                            : limNeg * preamp_detail::tanhA (u / limNeg);

        c -= dcBlock.lowpass (c);
        float y = lpB.process (lpA.process (c));
        y = tiltHi.process (tiltLo.process (y));
        y *= outGain;

        if (! std::isfinite (y)) { reset(); snapNext = false; return 0.0f; }

        return x + (y - x) * mixNow;
    }

private:
    void control (float k)
    {
        using namespace preamp_detail;
        const auto& m = modeTable (params.mode);
        glide (gainDb, m.gainDb, k); glide (limPos, m.limPos, k); glide (limNeg, m.limNeg, k);
        glide (hpHz, m.hpHz, k);     glide (lpHz, m.lpHz, k);
        glide (drive, params.drive, k); glide (tone, params.tone, k);
        glide (level, params.level, k); glide (mix, params.mix, k);

        // Drive moves the gain only; the clip levels stay put, so more drive = harder clipping.
        gain = dbToLin (gainDb + (drive - 0.5f) * 24.0f);
        hp.setCutoff (fs, (double) hpHz);
        const double lp = std::min ((double) lpHz, 0.45 * fs);
        lpA.setLowpass (fs, lp, 0.5412);        // 4th-order Butterworth
        lpB.setLowpass (fs, lp, 1.3066);

        // Tone: tilt around ~700 Hz built from a low and a high shelf moving in opposite directions
        const double t = (double) (tone - 0.5f) * 2.0;          // -1..1
        tiltLo.setLowShelf  (fs, 300.0,  -5.0 * t);
        tiltHi.setHighShelf (fs, 1800.0,  6.0 * t);

        const float db = level < 0.5f ? -24.0f + 48.0f * level : 24.0f * (level - 0.5f);
        outGain = dbToLin (db);
        mixNow  = mix;
    }

    double fs = 176400.0;
    float  ctlK = 0.01f;
    int    ctlCounter = 0;
    bool   snapNext = true;

    PreampParams params;
    OnePole hp, dcBlock;
    Biquad  lpA, lpB, tiltLo, tiltHi;

    float gainDb = 1.8f, limPos = 1.3f, limNeg = 0.8f, hpHz = 30.0f, lpHz = 18000.0f;
    float drive = 0.5f, tone = 0.5f, level = 0.5f, mix = 1.0f;
    float gain = 1.0f, outGain = 1.0f, mixNow = 1.0f;
};

} // namespace chaospedals
