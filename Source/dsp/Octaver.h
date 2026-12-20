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
//   octave source = square wave at f/2 (f/4), edges rounded by a pitch-tracking one-pole,
//                   x  envelope of the input                              ("sub")
//                   blended towards  square x filtered input             ("ring", the old sound)
//   |filtered| -> DC block                                              (octave up, rectifier)
//   (octaves) -> tone low-pass with soft saturation in the middle -> mixed with the dry signal
//
// Why "sub" and not "ring": multiplying the f/2 square by the input sine (a ring modulator) puts
// the 3f/2 partial at roughly the same level as the f/2 fundamental, i.e. a loud perfect fifth above
// the octave. That is the organ / synth sound. A plain square has its 3rd harmonic (3f/2) at only
// 1/3 of the fundamental (-10 dB), which is what analog octavers sound like. The envelope makes the
// octave follow the string (swell, decay) instead of sitting at constant level.
//
// It is monophonic by nature: play single notes, ideally on the neck pickup.
struct OctaverParams
{
    float dry     = 1.0f;      // linear gain of the untouched signal
    float down1   = 0.7f;      // linear gain, one octave down
    float down2   = 0.0f;      // linear gain, two octaves down
    float up      = 0.0f;      // linear gain, one octave up
    float toneHz  = 1000.0f;   // low-pass on the generated octaves (plugin range 200..8000 Hz)
    float trackHz = 400.0f;    // low-pass used for pitch tracking (lower = steadier on low strings)

    // Added in v2
    float grit    = 0.25f;     // 0..1: soft saturation inside the tone filter. Adds odd harmonics and
                               // squashes dynamics a little. Level is held constant at nominal playing level.
    float fizz    = 0.15f;      // 0..1: 0 = smooth, rounded analog-style sub, 1 = ring-modulator buzz (the old,
                               // synth-like sound). Two things happen as it goes up: the sub's rounding filter
                               // opens (more edge), and the ring-mod blend fades in. Both follow fizz^2, so the
                               // low half of the knob is a gentle amount of edge.
};

class Octaver
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        envAtk = 1.0f - std::exp (-1.0f / (0.002f * (float) fs));
        envRel = 1.0f - std::exp (-1.0f / (0.090f * (float) fs));     // follows the string's decay
        flipSmooth = 1.0f - std::exp (-2.0f * (float) kPi * 1800.0f / (float) fs);
        dcR = 1.0f - 2.0f * (float) kPi * 40.0f / (float) fs;
        minPeriod = std::max (4, (int) (fs / 2400.0));
        maxPeriod = (int) (fs / 40.0);

        for (auto* s : { &drySm, &down1Sm, &down2Sm, &upSm, &gritSm, &fizzSm })
            s->prepare (fs, 10.0f);

        setParams (params);
        initialised = false;          // so the first real setParams() snaps instead of ramping from the defaults
        reset();
    }

    void reset()
    {
        trackA.reset(); trackB.reset(); toneA.reset(); toneB.reset(); wetHP.reset();
        env = 0.0f;
        schmittHigh = false;
        flip1 = 1.0f; flip2 = 1.0f; sm1 = 1.0f; sm2 = 1.0f;
        upPrevIn = upPrevOut = 0.0f;
        sub1LP.reset(); sub2LP.reset();
        fEst = 110.0f;
        sinceEdge = 0;
        updateShaper (fizzTarget);
    }

    void setParams (const OctaverParams& p)
    {
        params = p;
        if (fs <= 0.0) return;

        trackA.setLowpass (fs, p.trackHz);
        trackB.setLowpass (fs, p.trackHz);
        toneA.setLowpass (fs, p.toneHz);
        toneB.setLowpass (fs, p.toneHz);
        wetHP.setHighpass (fs, kWetHpHz);

        dryTarget   = p.dry;
        down1Target = p.down1;
        down2Target = p.down2;
        upTarget    = p.up;
        gritTarget  = clampT (p.grit, 0.0f, 1.0f);
        fizzTarget  = clampT (p.fizz, 0.0f, 1.0f);

        drySm.set (dryTarget);   down1Sm.set (down1Target); down2Sm.set (down2Target);
        upSm.set (upTarget);     gritSm.set (gritTarget);   fizzSm.set (fizzTarget);

        if (! initialised)
        {
            drySm.snap (dryTarget);   down1Sm.snap (down1Target); down2Sm.snap (down2Target);
            upSm.snap (upTarget);     gritSm.snap (gritTarget);   fizzSm.snap (fizzTarget);
            initialised = true;
        }
    }

    inline float process (float x)
    {
        const float dry   = drySm.next();
        const float g1    = down1Sm.next();
        const float g2    = down2Sm.next();
        const float gUp   = upSm.next();
        const float grit  = gritSm.next();
        const float fizz  = fizzSm.next();

        // 24 dB/oct tracking filter
        const float f = trackB.process (trackA.process (x));

        const float a = std::fabs (f);
        env += (a - env) * (a > env ? envAtk : envRel);

        // Schmitt trigger: rising edge toggles flip-flop 1; every second toggle flips flip-flop 2.
        const float thr = std::max (0.0035f, 0.10f * env);

        ++sinceEdge;

        if (! schmittHigh && f > thr)
        {
            schmittHigh = true;
            flip1 = -flip1;
            if (flip1 > 0.0f) flip2 = -flip2;

            // One rising edge per cycle of the input: use the period to track the pitch, so the
            // rounding filter on the sub follows the note being played.
            if (sinceEdge >= minPeriod && sinceEdge <= maxPeriod)
                fEst += 0.5f * ((float) fs / (float) sinceEdge - fEst);
            sinceEdge = 0;
            updateShaper (fizz);
        }
        else if (schmittHigh && f < -thr)
        {
            schmittHigh = false;
        }

        // Soften the flip-flop edges so the hand-over happens close to a zero crossing.
        sm1 += (flip1 - sm1) * flipSmooth;
        sm2 += (flip2 - sm2) * flipSmooth;

        // Octave sources. 'sub' = square x envelope, 'ring' = square x signal (the old sound).
        const float subAmp = env * kEnvToSquare;
        const float w      = fizz * fizz;
        const float s1     = sub1LP.lowpass (sm1);
        const float s2     = sub2LP.lowpass (sm2);
        const float d1     = s1 * subAmp + w * (sm1 * 1.5f * f - s1 * subAmp);
        const float d2     = s2 * subAmp + w * (sm2 * 1.5f * f - s2 * subAmp);

        // Octave up: full-wave rectifier + DC blocker.
        const float up = a - upPrevIn + dcR * upPrevOut;
        upPrevIn = a;
        upPrevOut = up;

        const float gen = g1 * d1 + g2 * d2 + gUp * up * 2.0f;

        // Tone filter, with a soft saturator between its two 12 dB/oct halves: the first half rounds the
        // square into something closer to a sine + 3rd harmonic, the saturator adds odd harmonics,
        // the second half takes the fizz off them again. Gain is normalised so the nominal signal
        // level (ref) passes at unity whatever the grit amount.
        float wet = toneA.process (wetHP.process (gen));
        if (grit > 1.0e-4f)
        {
            const float drive = 1.0f + 3.0f * grit;
            const float ref   = kNominalOctave * std::max (g1 + g2 + gUp, 0.05f);
            wet = ref * std::tanh (drive * wet / ref) / std::tanh (drive);
        }
        wet = toneB.process (wet);

        return dry * x + wet;
    }

private:
    // Cutoff of the sub's rounding filter, relative to the detected input frequency f:
    // 0.7 f (smooth) at fizz = 0 up to 3.7 f (nearly the raw square) at fizz = 1, following the same
    // squared curve as the ring-mod blend so the low half of the knob stays smooth.
    void updateShaper (float fizz)
    {
        const double fc = (double) fEst * (0.7 + 3.0 * (double) (fizz * fizz));
        sub1LP.setCutoff (fs, fc);
        sub2LP.setCutoff (fs, fc * 0.5);   // the f/4 square has half the frequency
    }

    // Scales the envelope follower (mean-rectified, attack 2 ms / release 90 ms) so the sub's fundamental
    // is about as loud as the ring-modulator version. Calibrated in tests/dsp_test.cpp.
    static constexpr float kEnvToSquare = 1.07f;
    // Typical amplitude of one generated octave for a normal level input.
    static constexpr float kNominalOctave = 0.45f;

    double fs = 0.0;
    OctaverParams params;
    bool initialised = false;

    // The generated octaves have nothing useful below ~80 Hz (and a sub of a low E is felt, not heard):
    // measured on a real octaver the octave signal rolls off below roughly 80 Hz.
    static constexpr double kWetHpHz = 80.0;
    Biquad trackA, trackB, toneA, toneB, wetHP;

    Smoother drySm, down1Sm, down2Sm, upSm, gritSm, fizzSm;
    float dryTarget = 1.0f, down1Target = 0.7f, down2Target = 0.0f, upTarget = 0.0f, gritTarget = 0.25f, fizzTarget = 0.15f;

    float env = 0.0f, envAtk = 0.0f, envRel = 0.0f;
    bool  schmittHigh = false;
    float flip1 = 1.0f, flip2 = 1.0f, sm1 = 1.0f, sm2 = 1.0f, flipSmooth = 0.1f;
    float upPrevIn = 0.0f, upPrevOut = 0.0f, dcR = 0.999f;

    // pitch tracking for the sub's rounding filter
    OnePole sub1LP, sub2LP;
    float fEst = 110.0f;
    int   sinceEdge = 0;
    int   minPeriod = 20, maxPeriod = 1200;      // set in prepare(): ~2.4 kHz .. ~40 Hz
};

} // namespace chaospedals
