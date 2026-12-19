#pragma once

// Fuzz pedal with three selectable styles. Plain C++, no JUCE.
// Intended to run at an oversampled rate (the plugin runs it 4x).
//
//   style 0  Swollen Pickle MkII (Way Huge, Big Muff style "Jumbo Fuzz")
//   style 1  Cathedral (Spline Laboratories), 3-way voice switch + Glare octave/gate + Blend
//   style 2  Boss HM-2 (Swedish chainsaw), Low / High "Color Mix" EQ and an HM-2W style Custom mode

#include "Common.h"

namespace chaospedals
{
struct FuzzParams
{
    int   style = 0;                                // 0 Swollen Pickle, 1 Cathedral, 2 HM-2
    float level = 0.5f, tone = 0.5f, dist = 0.5f;   // all 0..1 (tone is ignored by the HM-2)

    // Swollen Pickle
    float crunch = 0.5f, scoop = 0.5f;

    // Cathedral. blend: 0 = all fuzz, 1 = dry only.
    // voice: 0 Upper-Mid fuzz, 1 Glare OD, 2 Lower-Mid fuzz
    float glare = 0.0f, blend = 0.0f;
    int   voice = 0;

    // HM-2
    float low = 0.5f, high = 0.5f;
    bool  custom = false;
};

namespace fuzz_detail
{
    constexpr int kCtl = 64;          // control-rate interval, in samples

    // Rational tanh, accurate to a couple of percent and exactly +-1 beyond |x| = 3.
    inline float tanhA (float x)
    {
        if (x >=  3.0f) return  1.0f;
        if (x <= -3.0f) return -1.0f;
        const float x2 = x * x;
        return x * (27.0f + x2) / (27.0f + 9.0f * x2);
    }

    // x / (1 + |x|^n)^(1/n): n = 2 is a soft knee, n = 4 a hard one. Both saturate at +-1.
    inline float clip2 (float x) { return x / std::sqrt (1.0f + x * x); }
    inline float clip4 (float x) { const float x2 = x * x; return x / std::sqrt (std::sqrt (1.0f + x2 * x2)); }
    inline float kneeClip (float x, float soft) { return soft * clip2 (x) + (1.0f - soft) * clip4 (x); }

    // Identity up to +-2, then rolls off smoothly to a maximum of +-4.
    inline float softLimit (float y)
    {
        const float a = std::fabs (y);
        if (a <= 2.0f) return y;
        const float l = 2.0f + 2.0f * tanhA ((a - 2.0f) * 0.5f);
        return y < 0.0f ? -l : l;
    }

    // 0 -> -40 dB, 0.5 -> 0 dB, 1 -> +12 dB
    inline float levelToGain (float l)
    {
        l = clampT (l, 0.0f, 1.0f);
        const float db = l < 0.5f ? -40.0f + 80.0f * l : 24.0f * (l - 0.5f);
        return dbToLin (db);
    }

    inline void glide (float& v, float target, float k) { v += (target - v) * k; }

    inline float sane (float v, float def, float lo, float hi)
    {
        if (! std::isfinite (v)) v = def;
        return clampT (v, lo, hi);
    }

    //==========================================================================
    // Way Huge Swollen Pickle MkII (Big Muff style).
    //   input boost -> clipping stage 1 -> clipping stage 2 -> passive tone stack -> scoop -> output
    //   dist   = Sustain (gain into both stages)
    //   tone   = Filter  (low-pass <-> high-pass blend, corners ~408 Hz like the 39k/10n and 100k/3.9n stack)
    //   crunch = compression intensity: gain into stage 2 and how soft the clipping knee is
    //   scoop  = 0 flat mids .. 1 deep mid scoop around 820 Hz
    struct Pickle
    {
        double fs = 192000.0;
        OnePole inHP, s1HP, s2HP, s1LP, s2LP, toneLP, toneHP, outLP;
        Biquad scoopEq, girth;
        float dist = 0.5f, crunch = 0.5f, tone = 0.5f, scoop = 0.5f, level = 0.5f;
        float g1 = 10.0f, g2 = 10.0f, knee = 0.5f, outGain = 1.0f;

        static constexpr float kTrim = 0.52f;

        void prepare (double f)
        {
            fs = f;
            inHP.setCutoff (fs, 25.0);
            s1HP.setCutoff (fs, 70.0);
            s2HP.setCutoff (fs, 90.0);
            s1LP.setCutoff (fs, 7000.0);
            s2LP.setCutoff (fs, 6000.0);
            toneLP.setCutoff (fs, 408.0);
            toneHP.setCutoff (fs, 408.0);
            outLP.setCutoff (fs, 9500.0);
            reset();
        }

        void reset()
        {
            inHP.reset(); s1HP.reset(); s2HP.reset(); s1LP.reset(); s2LP.reset();
            toneLP.reset(); toneHP.reset(); outLP.reset(); scoopEq.reset(); girth.reset();
        }

        void control (const FuzzParams& p, float k)
        {
            glide (dist, p.dist, k);     glide (crunch, p.crunch, k);
            glide (tone, p.tone, k);     glide (scoop, p.scoop, k);
            glide (level, p.level, k);

            g1 = 2.0f + 60.0f * std::pow (dist, 1.5f);
            g2 = (2.0f + 25.0f * std::pow (dist, 1.2f)) * (0.5f + crunch);
            knee = crunch;

            scoopEq.setPeaking (fs, 820.0, 0.5, -16.0 * (double) scoop);
            girth.setLowShelf (fs, 110.0, 3.0);
            outGain = levelToGain (level) * kTrim;
        }

        inline float process (float x)
        {
            float v = x - inHP.lowpass (x);
            v = tanhA (v * 3.0f);                                   // input boost stage

            float a = g1 * v;
            a -= s1HP.lowpass (a);                                  // coupling cap
            const float c1 = s1LP.lowpass (kneeClip (a, knee));     // diode pair + stage bandwidth

            float b = g2 * c1;
            b -= s2HP.lowpass (b);
            const float c2 = s2LP.lowpass (kneeClip (b, knee));

            const float lp = toneLP.lowpass (c2);
            const float hp = c2 - toneHP.lowpass (c2);
            float y = 1.4f * ((1.0f - tone) * lp + tone * hp);      // Big Muff tone stack blend

            y = scoopEq.process (y);
            y = girth.process (y);
            y = outLP.lowpass (y);
            return y * outGain;
        }
    };

    //==========================================================================
    // Spline Laboratories Cathedral.
    //   pre-voicing -> glare octave-up -> asymmetric "germanium" clipper with sag -> Shape EQ
    //   -> glare gate -> level -> blend
    //   dist  = Gain, tone = Shape, glare = Glare, blend = Blend, voice = 3-way MODE switch
    // All voice-dependent values glide, so flipping the switch never clicks.
    struct Cathedral
    {
        double fs = 192000.0;
        OnePole preHP, rectDC, dcBlock, finalLP;
        Biquad prePk, lowSh, highSh, midPk;
        float env = 0.0f, outEnv = 0.0f;
        float envAtk = 0.0f, envRel = 0.0f, outAtk = 0.0f, outRel = 0.0f;

        // smoothed
        float dist = 0.5f, shape = 0.5f, glare = 0.0f, blend = 0.0f, level = 0.5f;
        float gainScale = 1.0f, soft = 0.3f, asym = 0.2f, sag = 0.5f, octBoost = 1.0f;
        float preHz = 150.0f, prePkHz = 1800.0f, prePkDb = 7.0f, midHz = 2200.0f, lpHz = 8000.0f;
        float lowBase = -2.0f, midBase = 6.0f, highBase = 2.0f;     // per-voice post-EQ offsets (dB)

        // derived
        float gain = 10.0f, negK = 0.8f, gateThr = 0.0003f, outGain = 1.0f;

        static constexpr float kTrim = 0.36f;

        void prepare (double f)
        {
            fs = f;
            rectDC.setCutoff (fs, 30.0);
            dcBlock.setCutoff (fs, 12.0);
            envAtk = 1.0f - std::exp (-1.0f / (0.001f * (float) fs));
            envRel = 1.0f - std::exp (-1.0f / (0.060f * (float) fs));
            outAtk = 1.0f - std::exp (-1.0f / (0.002f * (float) fs));
            outRel = 1.0f - std::exp (-1.0f / (0.040f * (float) fs));
            reset();
        }

        void reset()
        {
            preHP.reset(); rectDC.reset(); dcBlock.reset(); finalLP.reset();
            prePk.reset(); lowSh.reset(); highSh.reset(); midPk.reset();
            env = outEnv = 0.0f;
        }

        void control (const FuzzParams& p, float k)
        {
            static const float kPreHz[3]    = { 150.0f, 90.0f, 55.0f };
            static const float kPrePkHz[3]  = { 1800.0f, 900.0f, 350.0f };
            static const float kPrePkDb[3]  = { 7.0f, 4.0f, 7.0f };
            static const float kGain[3]     = { 1.0f, 0.10f, 0.85f };
            static const float kSoft[3]     = { 0.30f, 1.0f, 0.65f };
            static const float kAsym[3]     = { 0.22f, 0.05f, 0.32f };
            static const float kSag[3]      = { 0.5f, 0.15f, 0.9f };
            static const float kMidHz[3]    = { 2200.0f, 1000.0f, 480.0f };
            static const float kLpHz[3]     = { 8000.0f, 6500.0f, 3800.0f };
            static const float kOct[3]      = { 1.0f, 1.4f, 0.8f };
            static const float kLowBase[3]  = { -2.0f, 0.0f, 4.0f };     // voicing applied after the clipper, so the
            static const float kMidBase[3]  = { 6.0f, 3.0f, 6.0f };      // three voices stay different even when the
            static const float kHighBase[3] = { 2.0f, -2.0f, -5.0f };    // fuzz is flat-out square

            const int v = clampT (p.voice, 0, 2);

            glide (dist, p.dist, k);   glide (shape, p.tone, k);   glide (glare, p.glare, k);
            glide (blend, p.blend, k); glide (level, p.level, k);
            glide (gainScale, kGain[v], k); glide (soft, kSoft[v], k); glide (asym, kAsym[v], k);
            glide (sag, kSag[v], k);   glide (octBoost, kOct[v], k);
            glide (preHz, kPreHz[v], k); glide (prePkHz, kPrePkHz[v], k); glide (prePkDb, kPrePkDb[v], k);
            glide (midHz, kMidHz[v], k); glide (lpHz, kLpHz[v], k);
            glide (lowBase, kLowBase[v], k); glide (midBase, kMidBase[v], k); glide (highBase, kHighBase[v], k);

            preHP.setCutoff (fs, preHz);
            prePk.setPeaking (fs, prePkHz, 0.9, prePkDb);
            finalLP.setCutoff (fs, lpHz);

            // Shape: low = tight (bass and treble pulled back, mids forward), high = scooped and extreme
            lowSh.setLowShelf  (fs, 110.0,  -9.0 + 16.0 * (double) shape + (double) lowBase);
            highSh.setHighShelf (fs, 3200.0, -10.0 + 17.0 * (double) shape + (double) highBase);
            midPk.setPeaking   (fs, midHz, 0.7, 3.0 - 11.0 * (double) shape + (double) midBase);

            gain   = gainScale * (3.0f + 350.0f * std::pow (dist, 1.7f));
            negK   = 1.0f - asym;
            gateThr = 0.0003f + 0.06f * glare * glare;
            outGain = levelToGain (level) * kTrim;
        }

        inline float process (float x)
        {
            float v = x - preHP.lowpass (x);
            v = prePk.process (v);

            // Glare: full-wave rectifier gives the octave up; the fundamental is eased back as it rises
            const float rect = std::fabs (v);
            const float r = 2.0f * (rect - rectDC.lowpass (rect));
            const float sig = v * (1.0f - 0.35f * glare) + glare * octBoost * r;

            // envelope for the glare gate (on the pre-fuzz signal)
            env += (rect - env) * (rect > env ? envAtk : envRel);

            // clipper with sag (compression) and asymmetry
            const float u = gain * sig / (1.0f + sag * outEnv);
            float c;
            if (u >= 0.0f) c = kneeClip (u, soft);
            else           c = negK * kneeClip (u / negK, soft);

            const float ac = std::fabs (c);
            outEnv += (ac - outEnv) * (ac > outEnv ? outAtk : outRel);
            c -= dcBlock.lowpass (c);

            float y = lowSh.process (c);
            y = highSh.process (y);
            y = midPk.process (y);
            y = finalLP.lowpass (y);

            // starved-fuzz gate: more Glare, higher gate threshold
            float gg = std::min (1.0f, env / gateThr);
            gg = gg * gg * (3.0f - 2.0f * gg);

            const float wet = y * gg * outGain;
            return wet + (x - wet) * blend;                         // blend = 1 -> exactly the dry input
        }
    };

    //==========================================================================
    // Boss HM-2 (DS-1 derived). Op-amp gain stage into hard silicon-diode clipping, then the two
    // "Color Mix" band EQs (~+-20 dB at 120 Hz and 2.6 kHz) and the fixed post low-pass.
    // Custom mode (HM-2W): more gain, keeps some of the unclipped fundamental, fuller low end and
    // more defined high mids.
    struct HM2
    {
        double fs = 192000.0;
        OnePole inHP, preLP, lpA;
        Biquad boost, lowPk, highPk, lp2;
        float dist = 0.5f, low = 0.5f, high = 0.5f, level = 0.5f, custom = 0.0f;
        float gain = 80.0f, outGain = 1.0f;

        static constexpr float kTrim = 0.55f;

        void prepare (double f)
        {
            fs = f;
            inHP.setCutoff (fs, 110.0);
            lpA.setCutoff (fs, 12000.0);
            boost.setPeaking (fs, 950.0, 0.7, 5.0);
            lp2.setLowpass (fs, 7000.0, 0.7071);
            reset();
        }

        void reset()
        {
            inHP.reset(); preLP.reset(); lpA.reset();
            boost.reset(); lowPk.reset(); highPk.reset(); lp2.reset();
        }

        void control (const FuzzParams& p, float k)
        {
            glide (dist, p.dist, k); glide (low, p.low, k); glide (high, p.high, k);
            glide (level, p.level, k); glide (custom, p.custom ? 1.0f : 0.0f, k);

            gain = 8.0f * std::pow (10.0f, 2.0f * dist) * (1.0f + 0.8f * custom);
            preLP.setCutoff (fs, 12000.0 * (1.0 - 0.55 * (double) dist));
            lowPk.setPeaking  (fs, 120.0,  0.7, (double) (low  - 0.5f) * 40.0 + 3.0 * (double) custom);
            highPk.setPeaking (fs, 2600.0, 0.8, (double) (high - 0.5f) * 40.0 + 3.0 * (double) custom);
            outGain = levelToGain (level) * kTrim;
        }

        inline float process (float x)
        {
            float v = x - inHP.lowpass (x);
            v = boost.process (v);

            float a = preLP.lowpass (gain * v);
            float c = clip4 (a);                                    // hard silicon diodes

            // Custom: let some of the lightly-clipped fundamental through for attack and definition
            const float cu = custom;
            if (cu > 1.0e-4f)
                c = c * (1.0f - 0.3f * cu) + 0.3f * cu * clip2 (4.0f * v);

            float y = lowPk.process (c);
            y = highPk.process (y);
            y = lp2.process (y);
            y = lpA.lowpass (y);
            return y * outGain;
        }
    };
} // namespace fuzz_detail

//==============================================================================
class Fuzz
{
public:
    // sampleRate = the rate this object actually runs at (the oversampled rate in the plugin)
    void prepare (double sampleRate)
    {
        fs = sampleRate > 8000.0 ? sampleRate : 176400.0;
        ctlK     = 1.0f - std::exp (-(float) fuzz_detail::kCtl / (0.020f * (float) fs));
        fadeLen  = std::max (16, (int) (0.012 * fs));
        pickle.prepare (fs);
        cathedral.prepare (fs);
        hm2.prepare (fs);
        reset();
    }

    void reset()
    {
        pickle.reset(); cathedral.reset(); hm2.reset();
        params = FuzzParams {};
        prevParams = params;
        active = 0;
        fading = false;
        fadePos = 0;
        ctlCounter = 0;
        control (active, params, 1.0f);
        snapNext = true;
    }

    void setParams (const FuzzParams& in)
    {
        FuzzParams q = in;
        q.style  = clampT (q.style, 0, 2);
        q.voice  = clampT (q.voice, 0, 2);
        q.level  = fuzz_detail::sane (q.level,  0.5f, 0.0f, 1.0f);
        q.tone   = fuzz_detail::sane (q.tone,   0.5f, 0.0f, 1.0f);
        q.dist   = fuzz_detail::sane (q.dist,   0.5f, 0.0f, 1.0f);
        q.crunch = fuzz_detail::sane (q.crunch, 0.5f, 0.0f, 1.0f);
        q.scoop  = fuzz_detail::sane (q.scoop,  0.5f, 0.0f, 1.0f);
        q.glare  = fuzz_detail::sane (q.glare,  0.0f, 0.0f, 1.0f);
        q.blend  = fuzz_detail::sane (q.blend,  0.0f, 0.0f, 1.0f);
        q.low    = fuzz_detail::sane (q.low,    0.5f, 0.0f, 1.0f);
        q.high   = fuzz_detail::sane (q.high,   0.5f, 0.0f, 1.0f);

        if (snapNext)
        {
            snapNext = false;
            active = q.style;
            resetEngine (active);
            params = q;
            control (active, params, 1.0f);
            return;
        }

        if (q.style != active)
        {
            // crossfade from the engine that has been playing to a freshly started one
            prevParams = params;
            prevStyle = active;
            active = q.style;
            resetEngine (active);
            params = q;
            control (active, params, 1.0f);
            fading = true;
            fadePos = 0;
            return;
        }

        params = q;
    }

    inline float process (float x)
    {
        if (--ctlCounter <= 0)
        {
            ctlCounter = fuzz_detail::kCtl;
            control (active, params, ctlK);
            if (fading) control (prevStyle, prevParams, ctlK);
        }

        float y = run (active, x);

        if (fading)
        {
            const float w = (float) fadePos / (float) fadeLen;
            const float a = std::sin (0.5f * (float) kPi * w);
            const float b = std::cos (0.5f * (float) kPi * w);
            y = y * a + run (prevStyle, x) * b;
            if (++fadePos >= fadeLen) fading = false;
        }

        y = fuzz_detail::softLimit (y);

        if (! std::isfinite (y))
        {
            const FuzzParams keep = params;
            reset();
            snapNext = false;
            params = keep;
            active = keep.style;
            control (active, params, 1.0f);
            return 0.0f;
        }
        return y;
    }

private:
    void control (int style, const FuzzParams& p, float k)
    {
        switch (style)
        {
            case 0:  pickle.control (p, k);    break;
            case 1:  cathedral.control (p, k); break;
            default: hm2.control (p, k);       break;
        }
    }

    inline float run (int style, float x)
    {
        switch (style)
        {
            case 0:  return pickle.process (x);
            case 1:  return cathedral.process (x);
            default: return hm2.process (x);
        }
    }

    void resetEngine (int style)
    {
        switch (style)
        {
            case 0:  pickle.reset();    break;
            case 1:  cathedral.reset(); break;
            default: hm2.reset();       break;
        }
    }

    double fs = 176400.0;
    float  ctlK = 0.01f;
    int    ctlCounter = 0;

    fuzz_detail::Pickle    pickle;
    fuzz_detail::Cathedral cathedral;
    fuzz_detail::HM2       hm2;

    FuzzParams params, prevParams;
    int  active = 0, prevStyle = 0;
    bool fading = false, snapNext = true;
    int  fadePos = 0, fadeLen = 2048;
};

} // namespace chaospedals
