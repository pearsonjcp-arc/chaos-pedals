#pragma once

#include "Common.h"

namespace chaospedals
{
//==============================================================================
// Tube Screamer style overdrive.
//
// The classic circuit is a non-inverting op-amp stage whose gain network is
//     gain(s) = 1 + Zf / Zg,   Zg = 4.7k + 47nF (series),   Zf = Rf || 51pF || diodes
// which can be rewritten as   out = in + clip( G * LP(HP(in)) ),
// i.e. the diodes limit only the *added* signal while the clean signal always passes
// at unity gain. That is where the mid-hump and the "clean underneath" feel come from,
// and it is what this class models directly:
//
//   pre-EQ (low cut, mid peak, high cut)  ->  HP(hump) -> x G -> LP(51pF) -> diode clip
//   -> x humpLevel -> add to input -> tone low-pass -> level -> dry/wet mix
//
// Run it at an oversampled rate (the plugin runs it at 4x) to keep aliasing down.
struct TubescreamerParams
{
    float drive      = 0.5f;      // 0..1 (audio-taper pot: Rf = 51k .. 551k)
    float tone       = 0.5f;      // 0..1 (0.7 kHz .. ~10 kHz low-pass)
    float levelDb    = 0.0f;      // output level

    // Adjustable pre-EQ (applied before the clipping stage)
    float lowCutHz   = 40.0f;     // high-pass: tightens the low end going into the clipper
    float humpHz     = 720.0f;    // corner of the gain-stage high-pass (the "mid hump" position)
    float midGainDb  = 0.0f;      // extra peaking boost / cut before the clipper
    float midFreqHz  = 1000.0f;   // centre frequency of that peak
    float highCutHz  = 12000.0f;  // low-pass before the clipper (tames fizz)

    // Added in v2
    float humpLevelDb = 0.0f;     // -12..+12 dB: level of the mid hump. It scales the clipped, band-limited
                                  // "added" signal against the clean signal that always passes underneath.
                                  // + = hump pushes out of the mix, - = more clean signal, hump tucked in.
    float mix         = 1.0f;     // 0 = dry only (exactly the input), 1 = fully processed
};

class Tubescreamer
{
public:
    // sampleRate = the rate this object actually runs at (i.e. the oversampled rate).
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        dcBlock.setCutoff (fs, 10.0);
        mixSm.prepare (fs, 10.0f);
        humpSm.prepare (fs, 10.0f);
        outSm.prepare (fs, 10.0f);
        setParams (params);
        initialised = false;          // so the first real setParams() snaps instead of ramping from the defaults
        reset();
    }

    void reset()
    {
        lowCut.reset(); midPeak.reset();
        highCutLP.reset(); humpLP.reset(); feedbackLP.reset(); toneLP.reset(); dcBlock.reset();
    }

    void setParams (const TubescreamerParams& p)
    {
        params = p;
        if (fs <= 0.0) return;

        lowCut.setHighpass (fs, p.lowCutHz);
        midPeak.setPeaking (fs, p.midFreqHz, 0.8, p.midGainDb);
        highCutLP.setCutoff (fs, p.highCutHz);
        humpLP.setCutoff (fs, p.humpHz);

        const float taper = std::pow (clampT (p.drive, 0.0f, 1.0f), 1.8f);
        const double rf   = 51000.0 + 500000.0 * (double) taper;
        gain = (float) (rf / 4700.0);
        feedbackLP.setCutoff (fs, 1.0 / (2.0 * kPi * rf * 51e-12));

        toneLP.setCutoff (fs, 700.0 * std::pow (10.0, 1.15 * (double) clampT (p.tone, 0.0f, 1.0f)));

        const float mixT  = clampT (p.mix, 0.0f, 1.0f);
        const float humpT = dbToLin (clampT (p.humpLevelDb, -24.0f, 24.0f));
        const float outT  = 0.6f * dbToLin (p.levelDb);

        mixSm.set (mixT);
        humpSm.set (humpT);
        outSm.set (outT);

        if (! initialised)   // first call after prepare(): no ramp from the defaults
        {
            mixSm.snap (mixT);
            humpSm.snap (humpT);
            outSm.snap (outT);
            initialised = true;
        }
    }

    inline float process (float x)
    {
        const float mixV  = mixSm.next();
        const float humpV = humpSm.next();
        const float outV  = outSm.next();

        // --- adjustable pre-EQ ---
        float v = lowCut.process (x);
        v = midPeak.process (v);
        v = highCutLP.lowpass (v);

        // --- gain stage: out = in + humpLevel * clip (G * LP (HP (in))) ---
        const float hp = v - humpLP.lowpass (v);
        const float w  = gain * feedbackLP.lowpass (hp);
        const float clipped = kDiodeVoltage * std::tanh (w * (1.0f / kDiodeVoltage));

        float y = v + humpV * clipped;

        // --- tone + level ---
        y = toneLP.lowpass (y);
        y -= dcBlock.lowpass (y);
        y *= outV;

        // --- parallel dry blend (mix = 0 returns x exactly, mix = 1 returns y exactly) ---
        return x * (1.0f - mixV) + y * mixV;
    }

private:
    static constexpr float kDiodeVoltage = 0.6f;   // ~ two silicon diodes' knee in the feedback loop

    double fs = 0.0;
    TubescreamerParams params;
    bool initialised = false;

    Biquad lowCut, midPeak;
    OnePole highCutLP, humpLP, feedbackLP, toneLP, dcBlock;
    float gain = 10.0f;
    Smoother mixSm, humpSm, outSm;
};

} // namespace chaospedals
