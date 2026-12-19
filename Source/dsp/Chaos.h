#pragma once

#include "Common.h"

namespace chaospedals
{
//==============================================================================
// "Chaos" - the experimental heart of the plugin, inspired by Tallon Electric's THE NOISE:
// a destructive, up-only pitch shifter with detune (Panic), random pitch movement (Chaos),
// all-pass feedback + amplitude modulation (Speed) and a glide time (Rise), wrapped in the
// glitch / crush / dropout / noise destruction section.
//
// Signal flow (per channel):
//   input -> glitch (random stutter / reverse / half & double speed repeats)
//         -> pitch section: +1 / +2 octave shifter (Rise glide, Panic detuned 2nd voice,
//            Chaos random pitch walk)  [or, when the shifter is off, a small wow/flutter wobble]
//         -> Speed (4 all-pass stages with feedback + amplitude / ring modulation)
//         -> bit + sample-rate crusher
//         -> random dropouts
//         -> + noise texture (follows the signal, coloured, stepped "digital" noise, crackle)
//         -> destruction saturator (only past noon on Intensity)
//         -> dry/wet mix
//
// Random modulation comes from logistic maps (x' = r x (1 - x)); the Chaos knob sweeps r from
// 3.5 (repeating pattern) to 3.99 (deterministic chaos) and sets how deep the modulation reaches.
//
// Knobs (all 0..1)
//   Intensity  master amount of destruction for crush / glitch / noise / dropouts / saturation.
//              Noon = knobs act at face value; beyond noon everything is pushed harder and the
//              saturator joins in. It does NOT scale the pitch shifter or Speed.
//   Chaos      how unpredictable it gets: random pitch movement (up to about +-3 semitones when the
//              shifter is on, a small wobble when it is off), glitch variety, dropouts, noise colour.
//   Crush      bit depth + sample-rate reduction.
//   Glitch     how often random stutters / repeats happen.
//   Noise      signal-following noise texture. Silent when the input is silent.
//   Stability  high = slow, smooth, regular; low = fast, jumpy, erratic.
//   Mix        dry/wet around the whole module.
//   Panic      (needs a shift switch engaged) adds a second voice detuned from the first, from 0 up
//              to a tritone (+6 semitones) at max, with its level rising with the knob, so it beats
//              and gets dissonant.
//   Speed      all-pass feedback (phasey, resonant) plus amplitude modulation whose rate sweeps
//              2 Hz .. 150 Hz; past noon it crossfades into ring modulation. 0 = off (always, with
//              or without the shifter).
//   Rise       glide time of the pitch shift: 3 ms .. 1.5 s, both on engage and on release.
//   shift1/2   +1 octave / +2 octaves (shift2 wins when both are on). The host or UI decides if the
//              switches are momentary or latched.
struct ChaosParams
{
    float intensity = 0.5f;
    float chaos     = 0.5f;
    float crush     = 0.3f;
    float glitch    = 0.3f;
    float noise     = 0.15f;
    float stability = 0.5f;
    float mix       = 1.0f;

    float panic     = 0.0f;
    float speed     = 0.0f;
    float rise      = 0.3f;
    bool  shift1    = false;
    bool  shift2    = false;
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

        shGrain = kGrainSec * fs;
        minPeriod = std::max (8, (int) (fs / 1100.0));
        maxPeriod = (int) (fs / 55.0);
        shSize  = nextPow2 ((size_t) std::ceil (shGrain) + (size_t) maxPeriod + 16);
        shMask  = shSize - 1;
        shBuf.assign (shSize, 0.0f);

        tickSmooth   = 1.0f - std::exp (-(float) kTick / (0.030f * (float) fs));
        mixSm.prepare (fs, 20.0f);
        xfadeCoef    = 1.0f - std::exp (-1.0f / (0.002f * (float) fs));
        delayCoef    = 1.0f - std::exp (-1.0f / (0.004f * (float) fs));
        dropCoef     = 1.0f - std::exp (-1.0f / (0.0015f * (float) fs));
        crackleDecay = std::exp (-1.0f / (0.0004f * (float) fs));
        fadeStep     = 1.0f / (0.003f * (float) fs);
        octCoef      = 1.0f - std::exp (-1.0f / (0.002f * (float) fs));
        offCoef      = 1.0f - std::exp (-1.0f / (0.001f * (float) fs));
        envAtk       = 1.0f - std::exp (-1.0f / (0.002f * (float) fs));
        envRel       = 1.0f - std::exp (-1.0f / (0.080f * (float) fs));

        noiseHP.setCutoff (fs, 140.0);

        const double seeds[4] = { 0.3141, 0.5926, 0.2718, 0.7071 };
        const float  mults[4] = { 1.0f, 1.7f, 1.0f, 3.1f };
        for (int i = 0; i < 4; ++i)
        {
            mods[i].x = seeds[i] + 0.001 * (double) (seed % 97);
            mods[i].rateMul = mults[i];
        }

        aaCut = 0.45 * fs;
        aaA.setLowpass (fs, aaCut);
        aaB.setLowpass (fs, aaCut);

        trkA.setLowpass (fs, 600.0);
        trkB.setLowpass (fs, 600.0);
        trkAtk = 1.0f - std::exp (-1.0f / (0.001f * (float) fs));
        trkRel = 1.0f - std::exp (-1.0f / (0.050f * (float) fs));

        paramsInitialised = false;
        reset();
    }

    void reset()
    {
        std::fill (hist.begin(), hist.end(), 0.0f);
        std::fill (freeze.begin(), freeze.end(), 0.0f);
        std::fill (wob.begin(), wob.end(), 0.0f);
        std::fill (shBuf.begin(), shBuf.end(), 0.0f);
        histWrite = wobWrite = shWrite = 0;

        glitchActive = false; glitchXfade = 0.0f; glitchRemaining = 0; glitchPos = 0.0; loopLen = 0;
        glitchWait = (int) (0.1 * fs);
        dropWait   = (int) (0.2 * fs);
        dropRemaining = 0; dropGain = 1.0f; dropFloor = 0.0f;

        holdPhase = 0.0f; held = 0.0f;
        noiseLP.reset(); noiseHP.reset(); crackleEnv = 0.0f; env = 0.0f;
        shCount = 0; shHeld = 0.0f; shSm = 0.0f;
        delaySm = delayTarget = 0.0f;
        for (auto& m : mods) { m.held = m.value = 0.0f; m.timer = 0.0f; }
        tickCounter = 0;

        // pitch shifter
        shActive = false; shiftMix = 0.0f;
        curOct = octSm = offSm = offTarget = 0.0f;
        vA.start(); vB.start();
        aaA.reset(); aaB.reset();
        trkA.reset(); trkB.reset(); trkEnv = 0.0f; trkHigh = false;
        sinceEdge = 0; lastPer = 0; period = 0.0;

        // speed
        for (auto& a : ap) a.reset();
        apLast = 0.0f; apActive = false; lfoPh = lfo2Ph = 0.0f;
    }

    void setParams (const ChaosParams& p)
    {
        pIntensity.t = clampT (p.intensity, 0.0f, 1.0f);
        pChaos.t     = clampT (p.chaos, 0.0f, 1.0f);
        pCrush.t     = clampT (p.crush, 0.0f, 1.0f);
        pGlitch.t    = clampT (p.glitch, 0.0f, 1.0f);
        pNoise.t     = clampT (p.noise, 0.0f, 1.0f);
        pStability.t = clampT (p.stability, 0.0f, 1.0f);
        pPanic.t     = clampT (p.panic, 0.0f, 1.0f);
        pSpeed.t     = clampT (p.speed, 0.0f, 1.0f);
        mixSm.set (clampT (p.mix, 0.0f, 1.0f));

        // glide target. The rate is only recomputed when the target or the Rise time changes, so
        // calling setParams every block does not keep restarting a glide in progress.
        const float riseSec = std::max (0.003f, 1.5f * clampT (p.rise, 0.0f, 1.0f));
        const float tgt = p.shift2 ? 2.0f : (p.shift1 ? 1.0f : 0.0f);
        if (tgt != tgtOct || std::fabs (riseSec - lastRiseSec) > 1.0e-4f)
        {
            tgtOct = tgt;
            lastRiseSec = riseSec;
            glideRate = std::max (std::fabs (tgt - curOct), 1.0e-6f) / (riseSec * (float) fs);
        }

        if (! paramsInitialised)
        {
            for (auto* s : { &pIntensity, &pChaos, &pCrush, &pGlitch, &pNoise, &pStability, &pPanic, &pSpeed }) s->v = s->t;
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
        s = pitchSection (s);
        s = speedProcess (s);

        s = crushProcess (s);
        s *= dropoutGain();
        s += noiseProcess (s);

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
    static constexpr int    kTick     = 32;
    static constexpr double kGrainSec = 0.032;     // pitch shifter grain length

    struct TickSmoothed { float v = 0.0f, t = 0.0f; void step (float k) { v += (t - v) * k; } };

    struct Modulator
    {
        double x = 0.3;
        float held = 0.0f, value = 0.0f, timer = 0.0f, rateMul = 1.0f;
    };

    // first-order all-pass: y = -a x + x1 + a y1
    struct AP1
    {
        float x1 = 0.0f, y1 = 0.0f;
        void reset() { x1 = y1 = 0.0f; }
        inline float process (float x, float a)
        {
            const float y = -a * x + x1 + a * y1;
            x1 = x; y1 = y;
            return y;
        }
    };

    // One shifter voice = two taps half a grain apart. Each tap has its own phase p (0..1, the position inside
    // the grain) and its own delay offset o (samples), which is re-chosen whenever the tap wraps (while its
    // window is zero) so the two taps stay a whole number of input periods apart: then they add in phase
    // instead of cancelling, and the output is a clean sine at exactly ratio x f for a periodic input.
    struct Voice
    {
        double p[2] = { 0.5, 0.0 };
        double o[2] = { 0.0, 0.0 };
        void start() { p[0] = 0.5; p[1] = 0.0; o[0] = o[1] = 0.0; }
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
        for (auto* s : { &pIntensity, &pChaos, &pCrush, &pGlitch, &pNoise, &pStability, &pPanic, &pSpeed }) s->step (tickSmooth);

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

        // --- pitch section -----------------------------------------------------
        // wobble when the shifter is off (fades out as the shifter takes over)
        const float depthMs = 5.0f * cd;
        const float delayMs = std::max (0.0f, depthMs * (1.0f + 0.7f * mods[2].value + 0.3f * mods[3].value));
        delayTarget = delayMs * 0.001f * (float) fs * (1.0f - shiftMix);

        // random pitch walk for the shifter: up to +-3 semitones (0.25 oct) at full depth
        offTarget = clampT (cd * 0.25f * (0.8f * mods[2].value + 0.35f * mods[3].value), -0.25f, 0.25f);

        // panic: second voice up to a tritone (0.5 octave) above the first
        panicRatio = std::exp2 (0.5f * pPanic.v);
        panicGain  = 0.9f * pPanic.v;

        // anti-alias low-pass in front of the shifter follows the highest ratio in use
        if (shActive)
        {
            const double rmax = std::exp2 ((double) (std::max (tgtOct, octSm) + 0.25f + 0.5f * pPanic.v));
            const double cut  = clampT (0.5 * fs / rmax, 3000.0, 0.45 * fs);
            if (std::fabs (cut - aaCut) > 20.0)
            {
                aaA.setLowpass (fs, cut);
                aaB.setLowpass (fs, cut);
                aaCut = cut;
            }
        }

        // --- speed -------------------------------------------------------------
        const float sp = pSpeed.v;
        speedAmt = sp;
        if (sp > 1.0e-4f)
        {
            const float rateHz = 2.0f * std::pow (75.0f, sp);                  // 2 .. 150 Hz
            lfoInc  = rateHz / (float) fs;
            lfo2Inc = (0.2f + 4.0f * sp) / (float) fs;
            amDepth = std::pow (clampT (sp * 1.6f, 0.0f, 1.0f), 1.2f);
            ringAmt = clampT ((sp - 0.5f) * 2.0f, 0.0f, 1.0f);
            apFb    = 0.7f * sp;
            apWet   = 0.85f * std::min (1.0f, 2.0f * sp);
            apNorm  = 1.0f / (1.0f + 0.6f * apFb);
        }

        // --- crush -------------------------------------------------------------
        const float c = clampT (eff (pCrush.v) * (1.0f + 0.6f * cd * mods[0].value), 0.0f, 1.0f);
        crushOff = c < 0.002f;
        const float bits = 16.0f - 13.0f * std::pow (c, 0.7f);
        crushLevels = std::pow (2.0f, bits - 1.0f);
        crushInv    = 1.0f / crushLevels;
        holdRatio   = 1.0f + 63.0f * std::pow (c, 2.5f);

        // --- noise texture -------------------------------------------------------
        const float nEff = eff (pNoise.v);
        noiseAmp = 0.10f * std::pow (nEff, 1.4f) * std::max (0.0f, 1.0f + 0.6f * cd * mods[1].value);
        const float fc = expLerp (700.0f, 3500.0f, clampT (0.5f + 0.5f * cd * mods[1].value, 0.0f, 1.0f));
        noiseLP.setCutoff (fs, fc);
        noiseMakeup = std::min (6.0f, 1.0f / (0.577f * std::sqrt (3.14f * fc / (float) fs)));
        shHoldPeriod = (float) fs / expLerp (1500.0f, 9000.0f, clampT (0.5f + 0.5f * mods[1].value, 0.0f, 1.0f));
        crackleProb  = 80.0f * nEff * nEff / (float) fs;
        crackleLevel = nEff * 0.9f;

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
    // Pitch section: wobble delay (shifter off) crossfaded with the two-tap shifter.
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

    static inline float hermite (float xm1, float x0, float x1, float x2, float t)
    {
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }

    // Read the shifter history `delay` samples behind the newest sample (delay >= 2).
    inline float shRead (double delay) const
    {
        const double p  = (double) (shWrite - 1) - delay;
        const double fl = std::floor (p);
        const float  t  = (float) (p - fl);
        const long long i = (long long) fl;
        return hermite (shBuf[(size_t) (i - 1) & shMask], shBuf[(size_t) i & shMask],
                        shBuf[(size_t) (i + 1) & shMask], shBuf[(size_t) (i + 2) & shMask], t);
    }

    // Two taps half a grain apart, each read position sliding at `ratio` samples per sample,
    // cross-faded with complementary smoothstep windows (they always sum to 1).
    inline float voiceProcess (Voice& v, double ratio)
    {
        const double inc = (1.0 - ratio) / shGrain;
        float acc = 0.0f;

        for (int i = 0; i < 2; ++i)
        {
            v.p[i] += inc;
            if (v.p[i] >= 1.0)      { v.p[i] -= 1.0; realign (v, i, inc); }
            else if (v.p[i] < 0.0)  { v.p[i] += 1.0; realign (v, i, inc); }

            const float t = (float) (1.0 - std::fabs (2.0 * v.p[i] - 1.0));
            const float w = t * t * (3.0f - 2.0f * t);                       // smoothstep: the two taps sum to 1
            acc += w * shRead (2.0 + v.p[i] * shGrain + v.o[i]);
        }
        return acc;
    }

    // Tap i just wrapped (its window is zero, the other tap is at full weight): pick its new delay offset so
    // that it sits a whole number of input periods away from the other tap. The offset stays in [0, T).
    inline void realign (Voice& v, int i, double inc) const
    {
        if (period < 8.0)
        {
            v.o[i] = 0.0;
            return;
        }
        const double x = v.o[1 - i] + (inc > 0.0 ? 0.5 : -0.5) * shGrain;
        v.o[i] = x - std::floor (x / period) * period;
    }

    // Estimate the input period (in samples) from zero crossings of a low-passed copy. Only trusted when two
    // successive periods agree; falls back to 0 (no alignment) for silence or messy / polyphonic input.
    inline void trackPeriod (float x)
    {
        const float f = trkB.process (trkA.process (x));
        const float a = std::fabs (f);
        trkEnv += (a - trkEnv) * (a > trkEnv ? trkAtk : trkRel);
        const float thr = std::max (1.0e-4f, 0.15f * trkEnv);

        ++sinceEdge;
        if (! trkHigh && f > thr)
        {
            trkHigh = true;
            const int per = sinceEdge;
            sinceEdge = 0;
            if (per >= minPeriod && per <= maxPeriod)
            {
                if (lastPer > 0 && std::fabs ((double) (per - lastPer)) < 0.10 * (double) lastPer)
                    period = period > 0.0 ? period + 0.35 * ((double) per - period) : (double) per;
                lastPer = per;
            }
            else
            {
                lastPer = 0;
                period = 0.0;
            }
        }
        else if (trkHigh && f < -thr)
        {
            trkHigh = false;
        }

        if (sinceEdge > 2 * maxPeriod)         // silence or no pitch
        {
            period = 0.0;
            lastPer = 0;
            sinceEdge = 2 * maxPeriod;
        }
    }

    inline float pitchSection (float x)
    {
        const float wobOut = wobbleProcess (x, delaySm += (delayTarget - delaySm) * delayCoef);

        // the shifter's history is always written (anti-alias filtered), so it is warm when engaged
        shBuf[shWrite & shMask] = aaB.process (aaA.process (x));
        ++shWrite;
        if (shActive || tgtOct > 0.0f)
            trackPeriod (x);

        const bool engaged = tgtOct > 0.0f;

        if (! shActive)
        {
            if (! engaged)
                return wobOut;

            shActive = true;                    // start: ratio 1, tap A fully open (no comb filtering)
            shiftMix = 0.0f;
            vA.start(); vB.start();
        }

        // glide in the log-frequency domain, smoothed so the corners do not click
        if (curOct < tgtOct)      curOct = std::min (tgtOct, curOct + glideRate);
        else if (curOct > tgtOct) curOct = std::max (tgtOct, curOct - glideRate);
        octSm += (curOct - octSm) * octCoef;
        offSm += (offTarget - offSm) * offCoef;

        const float mixTarget = (engaged || curOct > 1.0e-3f || octSm > 1.0e-3f) ? 1.0f : 0.0f;
        shiftMix += clampT (mixTarget - shiftMix, -fadeStep, fadeStep);

        if (shiftMix <= 0.0f && mixTarget == 0.0f)
        {
            shActive = false;
            offSm = 0.0f;
            return wobOut;
        }

        const double ratio = std::exp2 ((double) (octSm + offSm));
        float v = voiceProcess (vA, ratio);

        if (panicGain > 0.001f)
            v = (v + panicGain * voiceProcess (vB, ratio * (double) panicRatio)) / (1.0f + 0.5f * panicGain);

        return wobOut + (v - wobOut) * shiftMix;
    }

    //--------------------------------------------------------------------------
    // Speed: all-pass feedback network + amplitude modulation (crossfading into ring modulation).
    inline float speedProcess (float x)
    {
        if (speedAmt < 1.0e-4f)
        {
            if (apActive)
            {
                for (auto& a : ap) a.reset();
                apLast = 0.0f;
                apActive = false;
            }
            return x;
        }
        apActive = true;

        lfoPh  += lfoInc;   if (lfoPh  >= 1.0f) lfoPh  -= 1.0f;
        lfo2Ph += lfo2Inc;  if (lfo2Ph >= 1.0f) lfo2Ph -= 1.0f;
        const float l  = std::sin (2.0f * (float) kPi * lfoPh);
        const float l2 = std::sin (2.0f * (float) kPi * lfo2Ph);

        const float a = 0.15f + 0.35f * (1.0f + l2);                 // 0.15 .. 0.85
        float v = x + apFb * apLast;
        v = ap[0].process (v, a);
        v = ap[1].process (v, a * 0.85f);
        v = ap[2].process (v, a * 0.70f);
        v = ap[3].process (v, a * 0.55f);
        v *= apNorm;
        apLast = clampT (v, -2.0f, 2.0f);

        const float y = x + (v - x) * apWet;
        const float amGain = 1.0f - amDepth * (0.5f - 0.5f * l);
        return y * lerpf (amGain, l, ringAmt);
    }

    //--------------------------------------------------------------------------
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

    // Noise belongs to the signal: it only exists while there is input (envelope gate), it is
    // band-limited (not flat white), and part of it is multiplied with the signal itself.
    //   - coloured hiss (low-passed 0.7..3.5 kHz, high-passed 140 Hz)
    //   - stepped sample-and-hold "digital" noise (zero-order hold = low-passed spectrum)
    //   - gritty noise * signal (a ring-modulated rasp centred on the played notes)
    //   - sparse crackle bursts (coloured)
    inline float noiseProcess (float s)
    {
        const float a = std::fabs (s);
        env += (a - env) * (a > env ? envAtk : envRel);

        if (noiseAmp <= 1.0e-6f && crackleLevel <= 1.0e-6f)
            return 0.0f;

        const float gate = clampT ((env - 0.003f) * 8.0f, 0.0f, 1.0f);
        if (gate < 1.0e-4f)
            return 0.0f;

        const float lp  = noiseLP.lowpass (noiseRng.bi());
        const float col = (lp - noiseHP.lowpass (lp)) * noiseMakeup;       // roughly unit RMS

        if (--shCount <= 0)
        {
            shHeld  = noiseRng.bi() * 1.7f;
            shCount = std::max (1, (int) shHoldPeriod);
        }
        shSm += (shHeld - shSm) * 0.45f;

        if (noiseRng.uni() < crackleProb)
            crackleEnv = (0.3f + 0.7f * noiseRng.uni()) * crackleLevel;

        const float crackle = crackleEnv * col;
        crackleEnv *= crackleDecay;

        return noiseAmp * (0.30f * col * gate + 0.35f * shSm * gate + 0.9f * col * s) + 0.35f * crackle * gate;
    }

    //--------------------------------------------------------------------------
    double fs = 44100.0;
    Rng rng, noiseRng;

    // parameters
    TickSmoothed pIntensity, pChaos, pCrush, pGlitch, pNoise, pStability, pPanic, pSpeed;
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

    // wobble (shifter off)
    std::vector<float> wob;
    size_t wobSize = 0, wobMask = 0, wobWrite = 0;
    float  delaySm = 0.0f, delayTarget = 0.0f, delayCoef = 0.01f;

    // pitch shifter
    std::vector<float> shBuf;
    size_t shSize = 0, shMask = 0, shWrite = 0;
    double shGrain = 1536.0;
    Voice  vA, vB;
    Biquad aaA, aaB;
    Biquad trkA, trkB;                       // period tracker
    float  trkEnv = 0.0f, trkAtk = 0.01f, trkRel = 0.001f;
    bool   trkHigh = false;
    int    sinceEdge = 0, lastPer = 0, minPeriod = 40, maxPeriod = 800;
    double period = 0.0;                     // estimated input period in samples (0 = unknown)
    double aaCut = 20000.0;
    bool   shActive = false;
    float  shiftMix = 0.0f, fadeStep = 0.01f;
    float  tgtOct = 0.0f, curOct = 0.0f, octSm = 0.0f, glideRate = 0.001f, lastRiseSec = -1.0f, octCoef = 0.01f;
    float  offTarget = 0.0f, offSm = 0.0f, offCoef = 0.02f;
    float  panicRatio = 1.0f, panicGain = 0.0f;

    // speed
    AP1   ap[4];
    float apLast = 0.0f, apFb = 0.0f, apWet = 0.0f, apNorm = 1.0f;
    float speedAmt = 0.0f, amDepth = 0.0f, ringAmt = 0.0f;
    float lfoPh = 0.0f, lfoInc = 0.0f, lfo2Ph = 0.0f, lfo2Inc = 0.0f;
    bool  apActive = false;

    // crush
    bool  crushOff = true;
    float crushLevels = 32768.0f, crushInv = 1.0f / 32768.0f, holdRatio = 1.0f, holdPhase = 0.0f, held = 0.0f;

    // dropout
    int   dropRemaining = 0, dropWait = 0;
    float dropGain = 1.0f, dropFloor = 0.0f, dropCoef = 0.05f;

    // noise
    OnePole noiseLP, noiseHP;
    float env = 0.0f, envAtk = 0.01f, envRel = 0.001f;
    float noiseAmp = 0.0f, noiseMakeup = 1.0f, crackleProb = 0.0f, crackleLevel = 0.0f, crackleEnv = 0.0f, crackleDecay = 0.99f;
    float shHoldPeriod = 8.0f, shHeld = 0.0f, shSm = 0.0f;
    int   shCount = 0;

    // saturation
    float satDrive = 1.0f, satNorm = 1.0f, satMix = 0.0f;
};

} // namespace chaospedals
