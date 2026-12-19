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
//   -> add to input -> tone low-pass -> level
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
};

class Tubescreamer
{
public:
    // sampleRate = the rate this object actually runs at (i.e. the oversampled rate).
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        dcBlock.setCutoff (fs, 10.0);
        setParams (params);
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
        outGain = 0.6f * dbToLin (p.levelDb);
    }

    inline float process (float x)
    {
        // --- adjustable pre-EQ ---
        float v = lowCut.process (x);
        v = midPeak.process (v);
        v = highCutLP.lowpass (v);

        // --- gain stage: out = in + clip (G * LP (HP (in))) ---
        const float hp = v - humpLP.lowpass (v);
        const float w  = gain * feedbackLP.lowpass (hp);
        const float clipped = kDiodeVoltage * std::tanh (w * (1.0f / kDiodeVoltage));

        float y = v + clipped;

        // --- tone + level ---
        y = toneLP.lowpass (y);
        y -= dcBlock.lowpass (y);
        return y * outGain;
    }

private:
    static constexpr float kDiodeVoltage = 0.6f;   // ~ two silicon diodes' knee in the feedback loop

    double fs = 0.0;
    TubescreamerParams params;

    Biquad lowCut, midPeak;
    OnePole highCutLP, humpLP, feedbackLP, toneLP, dcBlock;
    float gain = 10.0f, outGain = 0.6f;
};

} // namespace chaospedals
