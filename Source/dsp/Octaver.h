#pragma once

#include "Common.h"

namespace chaospedals
{
//==============================================================================
// Analog-style monophonic octaver (Boss OC-2 / Foxx-style signal flow):
//
//   input -> tracking low-pass (isolates the fundamental)
//         -> Schmitt trigger (hysteresis scales with the signal envelope)
//         -> flip-flop #1 (f/2) -> flip-flop #2 (f/4)
//         -> multiply with the filtered signal (octave down 1 and 2)
//   |filtered| -> DC block                                  (octave up, rectifier)
//   (octaves) -> tone low-pass -> mixed with the dry signal
//
// It is monophonic by nature: play single notes, ideally on the neck pickup.
struct OctaverParams
{
    float dry     = 1.0f;      // linear gain of the untouched signal
    float down1   = 0.7f;      // linear gain, one octave down
    float down2   = 0.0f;      // linear gain, two octaves down
    float up      = 0.0f;      // linear gain, one octave up
    float toneHz  = 2000.0f;   // low-pass on the generated octaves
    float trackHz = 400.0f;    // low-pass used for pitch tracking (lower = steadier on low strings)
};

class Octaver
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        envAtk = 1.0f - std::exp (-1.0f / (0.002f * (float) fs));
        envRel = 1.0f - std::exp (-1.0f / (0.060f * (float) fs));
        flipSmooth = 1.0f - std::exp (-2.0f * (float) kPi * 1800.0f / (float) fs);
        dcR = 1.0f - 2.0f * (float) kPi * 40.0f / (float) fs;
        setParams (params);
        reset();
    }

    void reset()
    {
        trackA.reset(); trackB.reset(); toneA.reset(); toneB.reset();
        env = 0.0f;
        schmittHigh = false;
        flip1 = 1.0f; flip2 = 1.0f; sm1 = 1.0f; sm2 = 1.0f;
        upPrevIn = upPrevOut = 0.0f;
    }

    void setParams (const OctaverParams& p)
    {
        params = p;
        if (fs <= 0.0) return;
        trackA.setLowpass (fs, p.trackHz);
        trackB.setLowpass (fs, p.trackHz);
        toneA.setLowpass (fs, p.toneHz);
        toneB.setLowpass (fs, p.toneHz);
    }

    inline float process (float x)
    {
        // 24 dB/oct tracking filter
        const float f = trackB.process (trackA.process (x));

        const float a = std::fabs (f);
        env += (a - env) * (a > env ? envAtk : envRel);

        // Schmitt trigger: rising edge toggles flip-flop 1; every second toggle flips flip-flop 2.
        const float thr = std::max (0.0035f, 0.10f * env);

        if (! schmittHigh && f > thr)
        {
            schmittHigh = true;
            flip1 = -flip1;
            if (flip1 > 0.0f) flip2 = -flip2;
        }
        else if (schmittHigh && f < -thr)
        {
            schmittHigh = false;
        }

        // Soften the flip-flop edges so the hand-over happens close to a zero crossing.
        sm1 += (flip1 - sm1) * flipSmooth;
        sm2 += (flip2 - sm2) * flipSmooth;

        const float d1 = sm1 * f * 1.5f;
        const float d2 = sm2 * f * 1.5f;

        // Octave up: full-wave rectifier + DC blocker.
        const float up = a - upPrevIn + dcR * upPrevOut;
        upPrevIn = a;
        upPrevOut = up;

        const float gen = params.down1 * d1 + params.down2 * d2 + params.up * up * 2.0f;
        const float wet = toneB.process (toneA.process (gen));

        return params.dry * x + wet;
    }

private:
    double fs = 0.0;
    OctaverParams params;

    Biquad trackA, trackB, toneA, toneB;

    float env = 0.0f, envAtk = 0.0f, envRel = 0.0f;
    bool  schmittHigh = false;
    float flip1 = 1.0f, flip2 = 1.0f, sm1 = 1.0f, sm2 = 1.0f, flipSmooth = 0.1f;
    float upPrevIn = 0.0f, upPrevOut = 0.0f, dcR = 0.999f;
};

} // namespace chaospedals
