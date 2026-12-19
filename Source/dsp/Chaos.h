#pragma once

#include "Common.h"

namespace chaospedals
{
//==============================================================================
// "Chaos" - the experimental heart of the plugin. Inspired by the idea behind
// Tallon Electric's Noise pedal: unpredictable noise, glitch, instability and
// destructive textures.
//
// Signal flow (per channel):
//   input -> glitch (random stutter / reverse / half & double speed repeats)
//         -> pitch instability (randomly modulated short delay = wow & flutter)
//         -> bit + sample-rate crusher
//         -> random dropouts
//         -> + generated noise (coloured hiss + crackle bursts)
//         -> destruction saturator (only past noon on Intensity)
//         -> dry/wet mix
//
// The random modulation comes from logistic maps (x' = r x (1 - x)). The Chaos
// knob sweeps r from 3.5 (repeating pattern) to 3.99 (true deterministic chaos),
// and also sets how deeply the modulation reaches into the effects.
//
// Knob meanings
//   Intensity  master amount of destruction. Noon = knobs act at face value,
//              beyond noon every stage is pushed harder and the saturator joins in.
//   Chaos      how unpredictable it gets (modulation depth, event variety, dropouts, pitch drift).
//   Crush      bit depth + sample-rate reduction.
//   Glitch     how often random stutters / repeats happen.
//   Noise      generated hiss + crackle level.
//   Stability  high = slow, smooth, regular (events arrive on a steady pulse with similar
//              lengths); low = fast, jumpy, erratic.
struct ChaosParams
{
    float intensity = 0.5f;
    float chaos     = 0.5f;
    float crush     = 0.3f;
    float glitch    = 0.3f;
    float noise     = 0.2f;
    float stability = 0.5f;
    float mix       = 1.0f;
};

class Chaos
{
public:
    void prepare (double sampleRate, uint32_t seed)
    {
        fs = sampleRate;
        rng.seed (seed);
        noiseRng.seed (seed * 2654435761u + 12345u);

        histSize = nextPow2 ((size_t) std::ceil (0.40 * fs) + 8);
        histMask = histSize - 1;
        hist.assign (histSize, 0.0f);
        freeze.assign (histSize, 0.0f);

        wobSize = nextPow2 ((size_t) std::ceil (0.03 * fs) + 8);
        wobMask = wobSize - 1;
        wob.assign (wobSize, 0.0f);

        tickSmooth   = 1.0f - std::exp (-(float) kTick / (0.030f * (float) fs));
        mixSm.prepare (fs, 20.0f);
        xfadeCoef    = 1.0f - std::exp (-1.0f / (0.002f * (float) fs));
        delayCoef    = 1.0f - std::exp (-1.0f / (0.004f * (float) fs));
        dropCoef     = 1.0f - std::exp (-1.0f / (0.0015f * (float) fs));
        crackleDecay = std::exp (-1.0f / (0.0004f * (float) fs));

        const double seeds[4] = { 0.3141, 0.5926, 0.2718, 0.7071 };
        const float  mults[4] = { 1.0f, 1.7f, 1.0f, 3.1f };
        for (int i = 0; i < 4; ++i)
        {
            mods[i].x = seeds[i] + 0.001 * (double) (seed % 97);
            mods[i].rateMul = mults[i];
        }

        paramsInitialised = false;
        reset();
    }

    void reset()
    {
        std::fill (hist.begin(), hist.end(), 0.0f);
        std::fill (freeze.begin(), freeze.end(), 0.0f);
        std::fill (wob.begin(), wob.end(), 0.0f);
        histWrite = wobWrite = 0;

        glitchActive = false; glitchXfade = 0.0f; glitchRemaining = 0; glitchPos = 0.0; loopLen = 0;
        glitchWait = (int) (0.1 * fs);
        dropWait   = (int) (0.2 * fs);
        dropRemaining = 0; dropGain = 1.0f; dropFloor = 0.0f;

        holdPhase = 0.0f; held = 0.0f;
        noiseLP.reset(); crackleEnv = 0.0f;
        delaySm = delayTarget = 0.0f;
        for (auto& m : mods) { m.held = m.value = 0.0f; m.timer = 0.0f; }
        tickCounter = 0;
    }

    void setParams (const ChaosParams& p)
    {
        pIntensity.t = clampT (p.intensity, 0.0f, 1.0f);
        pChaos.t     = clampT (p.chaos, 0.0f, 1.0f);
        pCrush.t     = clampT (p.crush, 0.0f, 1.0f);
        pGlitch.t    = clampT (p.glitch, 0.0f, 1.0f);
        pNoise.t     = clampT (p.noise, 0.0f, 1.0f);
        pStability.t = clampT (p.stability, 0.0f, 1.0f);
        mixSm.set (clampT (p.mix, 0.0f, 1.0f));

        if (! paramsInitialised)
        {
            for (auto* s : { &pIntensity, &pChaos, &pCrush, &pGlitch, &pNoise, &pStability }) s->v = s->t;
            mixSm.snap (mixSm.target);
            paramsInitialised = true;
        }
    }

    inline float process (float x)
    {
        if (tickCounter <= 0)
        {
            updateTick();
            tickCounter = kTick;
        }
        --tickCounter;

        float s = glitchProcess (x);

        delaySm += (delayTarget - delaySm) * delayCoef;
        s = wobbleProcess (s, delaySm);

        s = crushProcess (s);
        s *= dropoutGain();
        s += noiseProcess();

        if (satMix > 0.0f)
            s = lerpf (s, std::tanh (satDrive * s) * satNorm, satMix);

        s = clampT (s, -4.0f, 4.0f);

        const float out = x + (s - x) * mixSm.next();

        if (! std::isfinite (out))
        {
            reset();
            return 0.0f;
        }
        return out;
    }

private:
    static constexpr int kTick = 32;

    struct TickSmoothed { float v = 0.0f, t = 0.0f; void step (float k) { v += (t - v) * k; } };

    struct Modulator
    {
        double x = 0.3;
        float held = 0.0f, value = 0.0f, timer = 0.0f, rateMul = 1.0f;
    };

    //--------------------------------------------------------------------------
    void stepModulator (Modulator& m, float rateHz, float slewMs, float r)
    {
        m.timer += (float) kTick;
        const float period = (float) fs / (rateHz * m.rateMul);

        if (m.timer >= period)
        {
            m.timer = std::fmod (m.timer, period);
            m.x = (double) r * m.x * (1.0 - m.x);
            if (! (m.x > 0.002 && m.x < 0.998))            // keep the map from collapsing onto a fixed point
                m.x = 0.15 + 0.7 * (double) rng.uni();
            m.held = (float) (2.0 * m.x - 1.0);
        }

        const float k = 1.0f - std::exp (-(float) kTick / (0.001f * slewMs * (float) fs));
        m.value += (m.held - m.value) * k;
    }

    static float nextWait (Rng& r, float ratePerSec, float stability, double fs)
    {
        // Poisson-like when unstable, nearly metronomic when stable.
        const float u = 1.0f - r.uni();                      // (0, 1]
        const float factor = clampT (stability + (1.0f - stability) * (-std::log (u)), 0.15f, 4.0f);
        return (float) fs * factor / ratePerSec;
    }

    //--------------------------------------------------------------------------
    void updateTick()
    {
        for (auto* s : { &pIntensity, &pChaos, &pCrush, &pGlitch, &pNoise, &pStability }) s->step (tickSmooth);

        const float I = pIntensity.v, C = pChaos.v, stab = pStability.v;
        const float g  = clampT (2.0f * I, 0.0f, 2.0f);                // 1.0 = knobs at face value
        const float cd = C * std::min (1.0f, g);                       // modulation depth
        auto eff = [g] (float knob) { return clampT (knob * g, 0.0f, 1.0f); };

        // --- random modulators -------------------------------------------------
        const float modRate = lerpf (14.0f, 0.5f, stab);
        const float slewMs  = lerpf (8.0f, 300.0f, stab);
        const float r       = 3.5f + 0.49f * C;
        stepModulator (mods[0], modRate, slewMs, r);                           // crush
        stepModulator (mods[1], modRate, slewMs, r);                           // noise
        stepModulator (mods[2], modRate, std::max (25.0f, slewMs), r);         // pitch (slow)
        stepModulator (mods[3], modRate, std::max (12.0f, slewMs * 0.5f), r);  // pitch (flutter)

        // --- pitch instability -------------------------------------------------
        const float depthMs = 5.0f * cd;
        const float delayMs = std::max (0.0f, depthMs * (1.0f + 0.7f * mods[2].value + 0.3f * mods[3].value));
        delayTarget = delayMs * 0.001f * (float) fs;

        // --- crush -------------------------------------------------------------
        const float c = clampT (eff (pCrush.v) * (1.0f + 0.6f * cd * mods[0].value), 0.0f, 1.0f);
        crushOff = c < 0.002f;
        const float bits = 16.0f - 13.0f * std::pow (c, 0.7f);
        crushLevels = std::pow (2.0f, bits - 1.0f);
        crushInv    = 1.0f / crushLevels;
        holdRatio   = 1.0f + 63.0f * std::pow (c, 2.5f);

        // --- noise -------------------------------------------------------------
        const float nEff = eff (pNoise.v);
        noiseAmp = 0.5f * std::pow (nEff, 1.5f) * std::max (0.0f, 1.0f + cd * mods[1].value);
        const float fc = expLerp (800.0f, 16000.0f, clampT (0.65f + 0.35f * cd * mods[1].value, 0.0f, 1.0f));
        noiseLP.setCutoff (fs, fc);
        noiseMakeup = std::min (4.0f, std::sqrt (0.45f * (float) fs / fc));
        crackleProb = 120.0f * nEff * nEff / (float) fs;
        crackleLevel = nEff * 1.2f;

        // --- saturation ("destruction") ---------------------------------------------
        const float over = clampT ((I - 0.5f) * 2.0f, 0.0f, 1.0f);
        satDrive = 1.0f + 6.0f * over * over;
        satNorm  = 1.0f / std::tanh (satDrive);
        satMix   = clampT ((satDrive - 1.0f) / 2.0f, 0.0f, 1.0f);

        // --- event scheduling ---------------------------------------------------
        const float glitchRate = eff (pGlitch.v) * lerpf (6.0f, 2.5f, stab);
        glitchWait -= kTick;
        if (glitchWait <= 0)
        {
            if (glitchRate > 0.001f && ! glitchActive)
            {
                startGlitch (C, stab);
                glitchWait = (int) nextWait (rng, glitchRate, stab, fs);
            }
            else
            {
                glitchWait = (int) (0.02 * fs);              // check again shortly
            }
        }

        const float dropRate = cd * lerpf (2.5f, 0.5f, stab);
        dropWait -= kTick;
        if (dropWait <= 0)
        {
            if (dropRate > 0.001f && dropRemaining <= 0)
            {
                const float u = rng.uni();
                dropRemaining = (int) (0.001f * lerpf (8.0f, 140.0f, u * u) * lerpf (1.0f, 0.5f, stab) * (float) fs);
                dropFloor = rng.uni() < 0.65f ? 0.0f : 0.35f * rng.uni();
                dropWait = (int) nextWait (rng, dropRate, stab, fs);
            }
            else
            {
                dropWait = (int) (0.02 * fs);
            }
        }
    }

    //--------------------------------------------------------------------------
    void startGlitch (float chaosKnob, float stab)
    {
        enum { Repeat, Reverse, Half, Double, Tiny };
        int type = Repeat;
        if (rng.uni() < chaosKnob)
        {
            const float u = rng.uni();
            type = u < 0.25f ? Reverse : u < 0.5f ? Half : u < 0.75f ? Double : Tiny;
        }

        const float lnRandom = lerpf (std::log (0.02f), std::log (0.35f), rng.uni());
        float lenSec = std::exp (lerpf (lnRandom, std::log (0.12f), stab));
        if (type == Tiny) lenSec = lerpf (0.004f, 0.025f, rng.uni());

        loopLen = clampT ((int) (lenSec * (float) fs), 64, (int) histSize - 8);

        for (int i = 0; i < loopLen; ++i)
            freeze[(size_t) i] = hist[(histWrite - (size_t) loopLen + (size_t) i) & histMask];

        glitchSpeed = type == Reverse ? -1.0 : type == Half ? 0.5 : type == Double ? 2.0 : 1.0;
        glitchPos   = glitchSpeed < 0.0 ? (double) (loopLen - 1) : 0.0;

        const int repeats = 2 + (int) (rng.uni() * 6.0f);
        const double dur  = (double) loopLen * (double) repeats / std::fabs (glitchSpeed);
        glitchRemaining   = (int) std::min (dur, 0.8 * fs);
        glitchActive      = true;
    }

    inline float glitchProcess (float x)
    {
        hist[histWrite & histMask] = x;
        ++histWrite;

        if (! glitchActive && glitchXfade < 0.001f)
        {
            glitchXfade = 0.0f;
            return x;
        }

        glitchXfade += ((glitchActive ? 1.0f : 0.0f) - glitchXfade) * xfadeCoef;

        const int    i0 = clampT ((int) glitchPos, 0, loopLen - 1);
        const int    i1 = i0 + 1 >= loopLen ? 0 : i0 + 1;
        const float  fr = (float) (glitchPos - (double) i0);
        float s = freeze[(size_t) i0] * (1.0f - fr) + freeze[(size_t) i1] * fr;

        // short fade at both loop ends hides the seam
        const float fade = std::max (1.0f, std::min (0.0015f * (float) fs, 0.2f * (float) loopLen));
        const float edge = (float) std::min (glitchPos, (double) loopLen - glitchPos);
        s *= std::min (1.0f, edge / fade);

        glitchPos += glitchSpeed;
        while (glitchPos >= (double) loopLen) glitchPos -= (double) loopLen;
        while (glitchPos < 0.0)               glitchPos += (double) loopLen;

        if (glitchActive && --glitchRemaining <= 0)
            glitchActive = false;

        return x + (s - x) * glitchXfade;
    }

    //--------------------------------------------------------------------------
    inline float wobbleProcess (float x, float delaySamples)
    {
        wob[wobWrite & wobMask] = x;
        const double rp = (double) wobWrite - (double) delaySamples;
        ++wobWrite;

        if (delaySamples < 1.0e-4f)
            return x;

        const double fl = std::floor (rp);
        const float  fr = (float) (rp - fl);
        const size_t i0 = (size_t) (long long) fl;
        return wob[i0 & wobMask] * (1.0f - fr) + wob[(i0 + 1) & wobMask] * fr;
    }

    inline float crushProcess (float x)
    {
        if (crushOff)
        {
            held = x;
            holdPhase = 0.0f;
            return x;
        }

        holdPhase += 1.0f;
        if (holdPhase >= holdRatio)
        {
            holdPhase -= holdRatio;
            if (holdPhase >= holdRatio) holdPhase = 0.0f;
            held = std::floor (x * crushLevels + 0.5f) * crushInv;
        }
        return held;
    }

    inline float dropoutGain()
    {
        float target = 1.0f;
        if (dropRemaining > 0)
        {
            --dropRemaining;
            target = dropFloor;
        }
        dropGain += (target - dropGain) * dropCoef;
        return dropGain;
    }

    inline float noiseProcess()
    {
        if (noiseAmp <= 1.0e-6f && crackleLevel <= 1.0e-6f)
            return 0.0f;

        const float hiss = noiseLP.lowpass (noiseRng.bi()) * noiseMakeup * noiseAmp;

        if (noiseRng.uni() < crackleProb)
            crackleEnv = (0.3f + 0.7f * noiseRng.uni()) * crackleLevel;

        const float crackle = crackleEnv * noiseRng.bi();
        crackleEnv *= crackleDecay;

        return hiss + crackle;
    }

    //--------------------------------------------------------------------------
    double fs = 44100.0;
    Rng rng, noiseRng;

    // parameters
    TickSmoothed pIntensity, pChaos, pCrush, pGlitch, pNoise, pStability;
    Smoother mixSm;
    float tickSmooth = 0.1f;
    bool  paramsInitialised = false;
    int   tickCounter = 0;

    // modulators
    Modulator mods[4];

    // glitch
    std::vector<float> hist, freeze;
    size_t histSize = 0, histMask = 0, histWrite = 0;
    bool   glitchActive = false;
    float  glitchXfade = 0.0f, xfadeCoef = 0.01f;
    int    glitchRemaining = 0, loopLen = 0, glitchWait = 0;
    double glitchPos = 0.0, glitchSpeed = 1.0;

    // pitch instability
    std::vector<float> wob;
    size_t wobSize = 0, wobMask = 0, wobWrite = 0;
    float  delaySm = 0.0f, delayTarget = 0.0f, delayCoef = 0.01f;

    // crush
    bool  crushOff = true;
    float crushLevels = 32768.0f, crushInv = 1.0f / 32768.0f, holdRatio = 1.0f, holdPhase = 0.0f, held = 0.0f;

    // dropout
    int   dropRemaining = 0, dropWait = 0;
    float dropGain = 1.0f, dropFloor = 0.0f, dropCoef = 0.05f;

    // noise
    OnePole noiseLP;
    float noiseAmp = 0.0f, noiseMakeup = 1.0f, crackleProb = 0.0f, crackleLevel = 0.0f, crackleEnv = 0.0f, crackleDecay = 0.99f;

    // saturation
    float satDrive = 1.0f, satNorm = 1.0f, satMix = 0.0f;
};

} // namespace chaospedals
