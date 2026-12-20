// Standalone tests for the Fuzz and NoiseGate DSP (no JUCE needed).
//   g++ -std=c++17 -O2 -Wall -Wextra -I../Source/dsp fuzz_gate_test.cpp -o fuzz_gate_test && ./fuzz_gate_test

#include "Fuzz.h"
#include "NoiseGate.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>

using namespace chaospedals;

static int failures = 0;

#define CHECK(cond, ...)                                                              \
    do {                                                                              \
        const bool ok_ = (cond);                                                      \
        std::printf ("  [%s] ", ok_ ? "PASS" : "FAIL");                               \
        std::printf (__VA_ARGS__);                                                    \
        std::printf ("\n");                                                           \
        if (! ok_) ++failures;                                                        \
    } while (0)

static const char* kStyleNames[4] = { "SwollenPickle", "Cathedral", "HM-2", "BigBoy" };
static const char* kVoiceNames[3] = { "UpperMid", "GlareOD", "LowerMid" };

//------------------------------------------------------------------------------ helpers
static double binMag (const std::vector<float>& x, size_t start, double f, double fs)
{
    const size_t n = x.size() - start;
    double re = 0.0, im = 0.0, wsum = 0.0;
    for (size_t i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (2.0 * kPi * (double) i / (double) (n - 1));
        const double ph = 2.0 * kPi * f * (double) i / fs;
        re += w * x[start + i] * std::cos (ph);
        im += w * x[start + i] * std::sin (ph);
        wsum += w;
    }
    return 2.0 * std::sqrt (re * re + im * im) / wsum;
}

static std::vector<float> sine (double f, double amp, double fs, double seconds)
{
    std::vector<float> v ((size_t) (fs * seconds));
    for (size_t i = 0; i < v.size(); ++i) v[i] = (float) (amp * std::sin (2.0 * kPi * f * (double) i / fs));
    return v;
}

static std::vector<float> whiteNoise (double amp, double fs, double seconds, uint32_t seed)
{
    Rng r; r.seed (seed);
    std::vector<float> v ((size_t) (fs * seconds));
    for (auto& s : v) s = (float) amp * r.bi();
    return v;
}

static double rms (const std::vector<float>& v, size_t a, size_t b)
{
    double s = 0.0;
    for (size_t i = a; i < b && i < v.size(); ++i) s += (double) v[i] * v[i];
    return std::sqrt (s / (double) std::max<size_t> (1, b - a));
}

static float peakOf (const std::vector<float>& v, size_t start = 0)
{
    float m = 0.0f;
    for (size_t i = start; i < v.size(); ++i) m = std::max (m, std::fabs (v[i]));
    return m;
}

static bool allFinite (const std::vector<float>& v, float limit)
{
    for (float s : v) if (! std::isfinite (s) || std::fabs (s) > limit) return false;
    return true;
}

static double toDb (double lin) { return 20.0 * std::log10 (std::max (lin, 1.0e-12)); }

static std::vector<float> runFuzz (const FuzzParams& p, const std::vector<float>& in, double fs, int paramBlock = 0)
{
    Fuzz f;
    f.prepare (fs);
    f.setParams (p);
    std::vector<float> out (in.size());
    for (size_t i = 0; i < in.size(); ++i)
    {
        if (paramBlock > 0 && i % (size_t) paramBlock == 0) f.setParams (p);
        out[i] = f.process (in[i]);
    }
    return out;
}

static double thd (const std::vector<float>& o, double f, double fs)
{
    const size_t skip = o.size() / 3;
    const double h1 = binMag (o, skip, f, fs);
    double hs = 0.0;
    for (int k = 2; k <= 7; ++k) hs += std::pow (binMag (o, skip, f * k, fs), 2.0);
    return std::sqrt (hs) / std::max (h1, 1.0e-12);
}

static double bandRms (const std::vector<float>& x, double fs, double fc, double q, size_t skip)
{
    Biquad bp;
    bp.setBandpass (fs, fc, q);
    double s = 0.0;
    size_t n = 0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const float y = bp.process (x[i]);
        if (i >= skip) { s += (double) y * y; ++n; }
    }
    return std::sqrt (s / (double) std::max<size_t> (1, n));
}

//------------------------------------------------------------------------------ fuzz tests
static void testExtremes()
{
    std::printf ("Fuzz: finite and bounded at extremes (all style x voice x custom x knob extremes x rates)\n");
    int runs = 0, bad = 0;
    float worst = 0.0f;

    for (double fs : { 176400.0, 192000.0 })
    {
        // full-scale sine, then full-scale white noise, then silence
        std::vector<float> in = sine (110.0, 1.0, fs, 0.12);
        auto n = whiteNoise (1.0, fs, 0.06, 3);
        in.insert (in.end(), n.begin(), n.end());
        in.resize (in.size() + (size_t) (0.02 * fs), 0.0f);

        for (int style = 0; style < 4; ++style)
        for (int voice = 0; voice < 3; ++voice)
        for (int custom = 0; custom < 2; ++custom)
        for (int ext = 0; ext < 3; ++ext)
        {
            FuzzParams p;
            p.style = style; p.voice = voice; p.custom = custom != 0;
            const float v = ext == 0 ? 0.0f : 1.0f;
            p.level = p.tone = p.dist = p.crunch = p.scoop = p.glare = p.low = p.high = p.bass = p.squash = v;
            p.blend = 0.0f;
            if (ext == 2) { p.level = 1.0f; p.dist = 1.0f; p.low = 1.0f; p.high = 1.0f; p.tone = 0.0f; p.blend = 0.5f; }

            const auto o = runFuzz (p, in, fs);
            ++runs;
            if (! allFinite (o, 4.0001f)) ++bad;
            worst = std::max (worst, peakOf (o));
        }
    }
    CHECK (bad == 0, "%d runs, %d unbounded/non-finite, worst peak %.3f (limit 4.0)", runs, bad, worst);
}

static void testCalibration()
{
    std::printf ("Fuzz: level calibration, 220 Hz sine at -12 dBFS (peak 0.25), default params\n");
    const double fs = 176400.0;
    const auto in = sine (220.0, 0.25, fs, 0.5);
    const size_t skip = (size_t) (0.2 * fs);

    struct Case { int style, voice; };
    const Case cases[] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 1, 2 }, { 2, 0 }, { 3, 0 } };

    for (auto c : cases)
    {
        FuzzParams p; p.style = c.style; p.voice = c.voice;
        const auto o0 = runFuzz (p, in, fs);
        const float pk = peakOf (o0, skip);

        FuzzParams lo = p; lo.level = 0.0f;
        FuzzParams hi = p; hi.level = 1.0f;
        const float pkLo = peakOf (runFuzz (lo, in, fs), skip);
        const float pkHi = peakOf (runFuzz (hi, in, fs), skip);

        char name[64];
        std::snprintf (name, sizeof name, "%s%s%s", kStyleNames[c.style], c.style == 1 ? "/" : "", c.style == 1 ? kVoiceNames[c.voice] : "");
        std::printf ("    %-22s default peak %.3f   level 0: %.1f dB   level 1: %+.1f dB\n", name, pk,
                     toDb (pkLo / pk), toDb (pkHi / pk));

        // default levels were matched to recordings of real units, which sit close to unity gain for a guitar DI
        CHECK (pk >= 0.05f && pk <= 1.0f, "%s default peak within 0.05..1.0", name);
        CHECK (toDb (pkLo / pk) <= -30.0, "%s level 0 at least 30 dB below default", name);
        if (c.style >= 2)   // the HM-2 and Big Boy Level only add about 4 dB above noon, like the recorded units
            CHECK (toDb (pkHi / pk) >= 2.5 && toDb (pkHi / pk) <= 5.5, "%s level 1 about +4 dB hotter", name);
        else
            CHECK (toDb (pkHi / pk) >= 8.0 && toDb (pkHi / pk) <= 14.0, "%s level 1 about +12 dB hotter", name);
    }
}

static void testDistortionAmount()
{
    std::printf ("Fuzz: more Distortion gives more harmonic distortion (330 Hz sine, peak 0.01)\n");
    const double fs = 176400.0;
    const auto in = sine (330.0, 0.01, fs, 0.4);

    for (int style = 0; style < 4; ++style)
    {
        FuzzParams a, b;
        a.style = b.style = style;
        a.dist = 0.05f; b.dist = 0.9f;
        const double ta = thd (runFuzz (a, in, fs), 330.0, fs);
        const double tb = thd (runFuzz (b, in, fs), 330.0, fs);
        std::printf ("    %-14s THD at dist 0.05 = %.3f, at 0.9 = %.3f\n", kStyleNames[style], ta, tb);
        CHECK (tb > ta, "%s: THD rises with Distortion", kStyleNames[style]);
    }
}

static void testPickle()
{
    std::printf ("Swollen Pickle: Scoop and Crunch\n");
    const double fs = 176400.0;

    // Nearly linear small-signal gain at 60 Hz, 400 Hz and 4 kHz (dist 0 keeps the clippers in their linear range)
    auto gainAt = [&] (const FuzzParams& p, double f)
    {
        const auto in = sine (f, 0.0005, fs, 0.35);
        const auto o = runFuzz (p, in, fs);
        return binMag (o, o.size() / 2, f, fs) / 0.0005;
    };

    FuzzParams flat, deep;
    flat.dist = deep.dist = 0.0f;
    flat.scoop = 0.0f; deep.scoop = 1.0f;

    const double lf = 60.0, mf = 400.0, hf = 4000.0;
    const double mFlat = toDb (gainAt (flat, mf)) - 0.5 * (toDb (gainAt (flat, lf)) + toDb (gainAt (flat, hf)));
    const double mDeep = toDb (gainAt (deep, mf)) - 0.5 * (toDb (gainAt (deep, lf)) + toDb (gainAt (deep, hf)));
    std::printf ("    mid (400 Hz) relative to the average of 60 Hz and 4 kHz: scoop 0 = %+.1f dB, scoop 1 = %+.1f dB\n", mFlat, mDeep);
    CHECK (mFlat - mDeep > 8.0 && mFlat - mDeep < 12.0, "Scoop 0 -> 1 pulls the mids down by %.1f dB (recorded unit: about 10)", mFlat - mDeep);

    // Filter sweeps dark -> bright
    FuzzParams dark, bright;
    dark.dist = bright.dist = 0.0f; dark.scoop = bright.scoop = 0.0f;
    dark.tone = 0.0f; bright.tone = 1.0f;
    const double tilt0 = toDb (gainAt (dark, 4000.0)) - toDb (gainAt (dark, 150.0));
    const double tilt1 = toDb (gainAt (bright, 4000.0)) - toDb (gainAt (bright, 150.0));
    std::printf ("    4 kHz relative to 150 Hz: Filter 0 = %+.1f dB, Filter 1 = %+.1f dB\n", tilt0, tilt1);
    CHECK (tilt1 - tilt0 > 20.0, "Tone/Filter sweeps dark to bright (%.1f dB tilt change)", tilt1 - tilt0);

    // Crunch = compression intensity: with more Crunch the output level depends less on how hard you play
    FuzzParams c0, c1;
    c0.dist = c1.dist = 0.3f;
    c0.crunch = 0.0f; c1.crunch = 1.0f;
    auto level = [&] (const FuzzParams& p, double amp)
    {
        const auto in = sine (220.0, amp, fs, 0.4);
        const auto o = runFuzz (p, in, fs);
        return rms (o, o.size() / 2, o.size());
    };
    const double dyn0 = toDb (level (c0, 0.25) / level (c0, 0.005));
    const double dyn1 = toDb (level (c1, 0.25) / level (c1, 0.005));
    const auto inH = sine (220.0, 0.05, fs, 0.4);
    const double th0 = thd (runFuzz (c0, inH, fs), 220.0, fs), th1 = thd (runFuzz (c1, inH, fs), 220.0, fs);
    std::printf ("    output level change for a 34 dB louder input: Crunch 0 = %.1f dB, Crunch 1 = %.1f dB (less = more compression)\n", dyn0, dyn1);
    std::printf ("    THD at input 0.05: Crunch 0 = %.3f, Crunch 1 = %.3f\n", th0, th1);
    CHECK (dyn0 - dyn1 > 3.0, "Crunch adds compression (%.1f dB less level change)", dyn0 - dyn1);
}

static void testHM2()
{
    std::printf ("HM-2: Low / High colour EQ (small signal, Dist 0)\n");
    const double fs = 176400.0;

    auto gainAt = [&] (const FuzzParams& p, double f)
    {
        const auto in = sine (f, 0.0001, fs, 0.35);
        const auto o = runFuzz (p, in, fs);
        return binMag (o, o.size() / 2, f, fs) / 0.0001;
    };

    FuzzParams base; base.style = 2; base.dist = 0.0f;
    const double refLow = gainAt (base, 80.0), refHigh = gainAt (base, 1076.0);

    for (float v : { 0.0f, 1.0f })
    {
        FuzzParams p = base; p.low = v;
        FuzzParams q = base; q.high = v;
        const double dl = toDb (gainAt (p, 80.0) / refLow);
        const double dh = toDb (gainAt (q, 1076.0) / refHigh);
        std::printf ("    Low = %.0f: %+.1f dB at 80 Hz     High = %.0f: %+.1f dB at 1.08 kHz\n", v, dl, v, dh);
        // measured on a real unit: Low max = +7 dB at 80 Hz, High max = +5.4 dB at 1.08 kHz
        CHECK (std::fabs (dl) > 5.5 && std::fabs (dl) < 8.5, "Low %.0f moves 80 Hz by %+.1f dB (about +-7)", v, dl);
        CHECK (std::fabs (dh) > 4.0 && std::fabs (dh) < 7.0, "High %.0f moves 1.08 kHz by %+.1f dB (about +-5.4)", v, dh);
        CHECK ((v > 0.5f) == (dl > 0.0) && (v > 0.5f) == (dh > 0.0), "Low/High %.0f direction is boost for up, cut for down", v);
    }

    // Low and High are independent
    FuzzParams lowOnly = base; lowOnly.low = 1.0f;
    const double crossHigh = toDb (gainAt (lowOnly, 1076.0) / refHigh);
    CHECK (std::fabs (crossHigh) < 1.5, "Low does not move 1.08 kHz (%.1f dB)", crossHigh);

    // Custom mode: more gain, more fundamental kept, fuller low end
    const auto in = sine (110.0, 0.2, fs, 0.4);
    FuzzParams std_, cus; std_.style = cus.style = 2; cus.custom = true;
    const auto os = runFuzz (std_, in, fs), oc = runFuzz (cus, in, fs);
    const double fundS = binMag (os, os.size() / 2, 110.0, fs), fundC = binMag (oc, oc.size() / 2, 110.0, fs);
    std::printf ("    Custom mode: 110 Hz fundamental %.3f vs %.3f standard (%+.1f dB)\n", fundC, fundS, toDb (fundC / fundS));
    CHECK (toDb (fundC / fundS) > 0.3, "Custom mode keeps/gives a fuller low end");
}

static void testBigBoy()
{
    std::printf ("Big Boy: Bass, Squash, Distortion, Tone\n");
    const double fs = 176400.0;
    const size_t skip = (size_t) (0.3 * fs);

    // Bass: low end weight
    {
        FuzzParams lo, hi; lo.style = hi.style = 3; lo.bass = 0.0f; hi.bass = 1.0f; lo.dist = hi.dist = 0.2f;
        const auto in = sine (110.0, 0.05, fs, 0.8);
        const double a = binMag (runFuzz (lo, in, fs), skip, 110.0, fs), b = binMag (runFuzz (hi, in, fs), skip, 110.0, fs);
        std::printf ("    110 Hz: Bass 0 = %.3f, Bass 1 = %.3f (%+.1f dB)\n", a, b, toDb (b / a));
        CHECK (toDb (b / a) > 6.0, "Bass 0 -> 1 adds low end (%+.1f dB at 110 Hz)", toDb (b / a));
    }

    // the recorded unit's big low-end bump: a 55 Hz note comes out well above the same note an octave+ up, relative to the input
    {
        FuzzParams p; p.style = 3;
        auto gainAt = [&] (double f) { const auto in = sine (f, 0.004, fs, 0.8); return binMag (runFuzz (p, in, fs), skip, f, fs) / 0.004; };
        const double g55 = gainAt (55.0), g400 = gainAt (400.0);
        std::printf ("    small-signal gain at 55 Hz vs 400 Hz: %+.1f dB\n", toDb (g55 / g400));
        CHECK (toDb (g55 / g400) > 8.0, "big low-end bump (55 Hz is %+.1f dB over 400 Hz)", toDb (g55 / g400));
    }

    // Squash: dynamic range of the output for a decaying note
    {
        auto dyn = [&] (float squash)
        {
            FuzzParams p; p.style = 3; p.squash = squash;
            const auto soft = sine (110.0, 0.01, fs, 0.5), loud = sine (110.0, 0.3, fs, 0.5);
            const auto os = runFuzz (p, soft, fs), ol = runFuzz (p, loud, fs);
            return toDb (rms (ol, os.size() / 2, os.size()) / rms (os, os.size() / 2, os.size()));
        };
        const double d0 = dyn (0.0f), d1 = dyn (1.0f);
        std::printf ("    output level difference for a 30 dB louder input: Squash 0 = %.1f dB, Squash 1 = %.1f dB\n", d0, d1);
        CHECK (d1 < d0 - 2.0, "Squash 1 compresses more than Squash 0 (%.1f vs %.1f dB)", d1, d0);
        CHECK (d0 < 30.0, "even at Squash 0 the fuzz compresses (%.1f dB for 30 dB)", d0);
    }

    // Tone: dark -> bright
    {
        FuzzParams dk, br; dk.style = br.style = 3; dk.tone = 0.0f; br.tone = 1.0f; dk.dist = br.dist = 0.2f;
        auto hf = [&] (const FuzzParams& p) { const auto in = sine (440.0, 0.1, fs, 0.6); const auto o = runFuzz (p, in, fs);
                                              double e = 0.0; for (int k = 5; k <= 12; ++k) e += std::pow (binMag (o, skip, 440.0 * k, fs), 2.0);
                                              return std::sqrt (e) / binMag (o, skip, 440.0, fs); };
        const double a = hf (dk), b = hf (br);
        CHECK (b > 2.0 * a, "Tone opens up the top (upper harmonics %.4f -> %.4f)", a, b);
    }
}

static void testCathedral()
{
    std::printf ("Cathedral: Glare, Blend, voices\n");
    const double fs = 176400.0;

    // Glare adds octave-up energy
    const auto in = sine (220.0, 0.25, fs, 0.5);
    FuzzParams g0, g1;
    g0.style = g1.style = 1; g0.glare = 0.0f; g1.glare = 0.8f;
    const auto o0 = runFuzz (g0, in, fs), o1 = runFuzz (g1, in, fs);
    const size_t half = in.size() / 2;
    const double oct0 = binMag (o0, half, 440.0, fs) / binMag (o0, half, 220.0, fs);
    const double oct1 = binMag (o1, half, 440.0, fs) / binMag (o1, half, 220.0, fs);
    std::printf ("    440 Hz / 220 Hz ratio: Glare 0 = %.3f, Glare 0.8 = %.3f (%+.1f dB)\n", oct0, oct1, toDb (oct1 / oct0));
    CHECK (oct1 > 1.5 * oct0, "Glare raises the octave-up component");

    // Glare gates the tail of a decaying note
    const size_t n = (size_t) (2.5 * fs);
    std::vector<float> note (n);
    for (size_t i = 0; i < n; ++i)
    {
        const double t = (double) i / fs;
        note[i] = (float) (0.25 * std::exp (-t / 0.4) * std::sin (2.0 * kPi * 220.0 * t));
    }
    FuzzParams t0, t1;
    t0.style = t1.style = 1; t0.glare = 0.0f; t1.glare = 1.0f;
    const auto n0 = runFuzz (t0, note, fs), n1 = runFuzz (t1, note, fs);
    const size_t a = (size_t) (1.6 * fs), b = (size_t) (2.0 * fs);
    const double r0 = rms (n0, a, b), r1 = rms (n1, a, b);
    std::printf ("    note tail (input ~ -46 dBFS): output rms Glare 0 = %.4f, Glare 1 = %.5f (%.1f dB lower)\n", r0, r1, toDb (r0 / r1));
    CHECK (toDb (r0 / r1) > 20.0, "Glare gates the decaying tail by %.1f dB", toDb (r0 / r1));

    // Blend = 1 returns the dry signal exactly
    FuzzParams bl; bl.style = 1; bl.blend = 1.0f; bl.dist = 1.0f; bl.glare = 1.0f;
    const auto dry = whiteNoise (0.5, fs, 0.1, 9);
    const auto ob = runFuzz (bl, dry, fs);
    double maxErr = 0.0;
    for (size_t i = 0; i < dry.size(); ++i) maxErr = std::max (maxErr, (double) std::fabs (ob[i] - dry[i]));
    CHECK (maxErr < 1.0e-6, "Blend = 1 is the dry signal (max error %.2e)", maxErr);

    FuzzParams bh = bl; bh.blend = 0.5f;
    FuzzParams bw = bl; bw.blend = 0.0f;
    const auto oh = runFuzz (bh, dry, fs), ow = runFuzz (bw, dry, fs);
    double mixErr = 0.0;
    for (size_t i = 0; i < dry.size(); ++i) mixErr = std::max (mixErr, (double) std::fabs (oh[i] - 0.5f * (ow[i] + dry[i])));
    CHECK (mixErr < 1.0e-5, "Blend 0.5 is the average of wet and dry (max error %.2e)", mixErr);

    // Voices differ in spectral balance (white noise in, band levels out)
    const auto noise = whiteNoise (0.05, fs, 0.6, 21);
    const double centres[4] = { 170.0, 520.0, 1500.0, 4200.0 };
    double bands[3][4];
    for (int v = 0; v < 3; ++v)
    {
        FuzzParams p; p.style = 1; p.voice = v;
        const auto o = runFuzz (p, noise, fs);
        double tot = 0.0;
        for (int k = 0; k < 4; ++k) { bands[v][k] = bandRms (o, fs, centres[k], 1.2, o.size() / 3); tot += bands[v][k] * bands[v][k]; }
        tot = std::sqrt (tot);
        for (int k = 0; k < 4; ++k) bands[v][k] = toDb (bands[v][k] / tot);
        std::printf ("    %-9s band levels (170 / 520 / 1500 / 4200 Hz) rel. total: %+.1f %+.1f %+.1f %+.1f dB\n",
                     kVoiceNames[v], bands[v][0], bands[v][1], bands[v][2], bands[v][3]);
    }
    for (int a2 = 0; a2 < 3; ++a2)
        for (int b2 = a2 + 1; b2 < 3; ++b2)
        {
            double maxd = 0.0;
            for (int k = 0; k < 4; ++k) maxd = std::max (maxd, std::fabs (bands[a2][k] - bands[b2][k]));
            CHECK (maxd > 3.0, "voices %s vs %s differ by up to %.1f dB in some band", kVoiceNames[a2], kVoiceNames[b2], maxd);
        }
}

static void testSwitching()
{
    std::printf ("Fuzz: no clicks when switching style / voice / custom while playing\n");
    const double fs = 176400.0;
    const auto in = sine (220.0, 0.25, fs, 0.6);
    const size_t block = 2048;                       // one plugin block at 4x (512 samples)
    const size_t switchAt = (size_t) (0.3 * fs) / block * block;

    struct Sw { FuzzParams a, b; const char* name; };
    std::vector<Sw> cases;
    auto mk = [] (int style, int voice, bool custom) { FuzzParams p; p.style = style; p.voice = voice; p.custom = custom; return p; };
    cases.push_back ({ mk (0, 0, false), mk (1, 0, false), "style Pickle -> Cathedral" });
    cases.push_back ({ mk (1, 0, false), mk (2, 0, false), "style Cathedral -> HM-2" });
    cases.push_back ({ mk (2, 0, false), mk (0, 0, false), "style HM-2 -> Pickle" });
    cases.push_back ({ mk (0, 0, false), mk (2, 0, false), "style Pickle -> HM-2" });
    cases.push_back ({ mk (2, 0, false), mk (3, 0, false), "style HM-2 -> Big Boy" });
    cases.push_back ({ mk (3, 0, false), mk (1, 0, false), "style Big Boy -> Cathedral" });
    cases.push_back ({ mk (1, 0, false), mk (1, 1, false), "voice Upper -> Glare OD" });
    cases.push_back ({ mk (1, 1, false), mk (1, 2, false), "voice Glare OD -> Lower" });
    cases.push_back ({ mk (1, 2, false), mk (1, 0, false), "voice Lower -> Upper" });
    cases.push_back ({ mk (2, 0, false), mk (2, 0, true),  "HM-2 custom off -> on" });

    for (auto& c : cases)
    {
        Fuzz f;
        f.prepare (fs);
        std::vector<float> out (in.size());
        for (size_t i = 0; i < in.size(); ++i)
        {
            if (i % block == 0) f.setParams (i < switchAt ? c.a : c.b);
            out[i] = f.process (in[i]);
        }
        auto maxJump = [&] (size_t lo, size_t hi)
        {
            float m = 0.0f;
            for (size_t i = lo + 1; i < hi; ++i) m = std::max (m, std::fabs (out[i] - out[i - 1]));
            return m;
        };
        const float before = maxJump ((size_t) (0.2 * fs), switchAt);
        const float after  = maxJump ((size_t) (0.5 * fs), in.size());
        const float during = maxJump (switchAt, switchAt + (size_t) (0.12 * fs));
        const float steady = std::max (before, after);
        std::printf ("    %-26s max jump steady %.4f, during switch %.4f (x%.2f)\n", c.name, steady, during, during / std::max (steady, 1.0e-6f));
        CHECK (during <= 1.5f * steady + 0.01f, "%s: no click", c.name);
    }
}

//------------------------------------------------------------------------------ gate tests
static void testGate()
{
    std::printf ("NoiseGate\n");
    const double fs = 48000.0;

    auto run = [&] (NoiseGate& g, std::vector<float>& x, int block = 256)
    {
        for (size_t i = 0; i < x.size(); i += (size_t) block)
        {
            float* ch[1] = { x.data() + i };
            g.processBlock (ch, 1, (int) std::min<size_t> ((size_t) block, x.size() - i));
        }
    };

    // 1. closes on noise below the threshold by about |range|
    {
        NoiseGate g; g.prepare (fs);
        NoiseGateParams p; p.thresholdDb = -55.0f; p.rangeDb = -60.0f; p.releaseMs = 100.0f;
        g.setParams (p);
        auto in = whiteNoise (0.0008, fs, 1.5, 5);      // about -62 dBFS peak
        auto out = in;
        run (g, out);
        const size_t a = (size_t) (1.0 * fs);
        const double att = toDb (rms (out, a, in.size()) / rms (in, a, in.size()));
        std::printf ("    noise below threshold: attenuation %.1f dB (range -60)\n", att);
        CHECK (att < -54.0 && att > -66.0, "closes by about the range (%.1f dB)", att);
    }

    // 2. passes a signal above the threshold untouched after the attack
    {
        NoiseGate g; g.prepare (fs);
        NoiseGateParams p; g.setParams (p);
        auto in = sine (220.0, 0.1, fs, 0.5);
        auto out = in;
        run (g, out);
        double maxErr = 0.0;
        for (size_t i = (size_t) (0.03 * fs); i < in.size(); ++i) maxErr = std::max (maxErr, (double) std::fabs (out[i] - in[i]));
        std::printf ("    signal above threshold: max deviation after 30 ms = %.2e\n", maxErr);
        CHECK (maxErr < 1.0e-5, "passes a signal above the threshold untouched");
    }

    // 3. the pick is not cut: silence then a sudden 0.3 note
    {
        NoiseGate g; g.prepare (fs);
        NoiseGateParams p; g.setParams (p);
        std::vector<float> in ((size_t) (0.8 * fs), 0.0f);
        const size_t onset = (size_t) (0.5 * fs);
        for (size_t i = onset; i < in.size(); ++i) in[i] = 0.3f * (float) std::sin (2.0 * kPi * 220.0 * (double) (i - onset) / fs);
        auto out = in;
        run (g, out, 1);
        const size_t w = (size_t) (0.005 * fs);
        float pk = 0.0f;
        for (size_t i = onset; i < onset + w; ++i) pk = std::max (pk, std::fabs (out[i]));
        float jumpIn = 0.0f, jumpOut = 0.0f;
        for (size_t i = onset + 1; i < in.size(); ++i)
        {
            jumpIn  = std::max (jumpIn,  std::fabs (in[i] - in[i - 1]));
            jumpOut = std::max (jumpOut, std::fabs (out[i] - out[i - 1]));
        }
        std::printf ("    pick onset: peak in first 5 ms = %.3f (input 0.3), max step %.4f vs %.4f in\n", pk, jumpOut, jumpIn);
        CHECK (pk > 0.27f, "pick attack reaches full level within 5 ms");
        CHECK (jumpOut <= 1.2f * jumpIn + 1.0e-4f, "gate opening adds no click");
    }

    // 4. release time ~ releaseMs: gain falls from -1 dB to 90 % of the range in about releaseMs
    for (float rel : { 50.0f, 200.0f, 600.0f })
    {
        NoiseGate g; g.prepare (fs);
        NoiseGateParams p; p.releaseMs = rel; p.rangeDb = -60.0f; g.setParams (p);

        std::vector<float> loud = sine (220.0, 0.1, fs, 0.5);
        run (g, loud);

        std::vector<float> silence (1, 0.0f);
        size_t t1 = 0, t2 = 0;
        for (size_t i = 0; i < (size_t) (4.0 * fs); ++i)
        {
            silence[0] = 0.0f;
            float* ch[1] = { silence.data() };
            g.processBlock (ch, 1, 1);
            const double db = toDb (g.getGain());
            if (t1 == 0 && db < -1.0) t1 = i;
            if (t2 == 0 && db < -54.0) { t2 = i; break; }
        }
        const double ms = 1000.0 * (double) (t2 - t1) / fs;
        std::printf ("    releaseMs %.0f: gain takes %.1f ms to fall from -1 dB to -54 dB\n", rel, ms);
        CHECK (ms > 0.8 * rel && ms < 1.2 * rel, "release %.0f ms measured %.1f ms", rel, ms);
    }

    // 5. no chatter on a decaying 110 Hz note (also with a noise floor)
    for (int withNoise = 0; withNoise < 2; ++withNoise)
    {
        NoiseGate g; g.prepare (fs);
        NoiseGateParams p; g.setParams (p);
        Rng r; r.seed (12);
        int transitions = 0;
        bool wasOpen = false;
        bool first = true;
        for (size_t i = 0; i < (size_t) (6.0 * fs); i += 64)
        {
            float blk[64];
            for (int k = 0; k < 64; ++k)
            {
                const double t = (double) (i + (size_t) k) / fs;
                blk[k] = (float) (0.5 * std::exp (-t / 0.8) * std::sin (2.0 * kPi * 110.0 * t));
                if (withNoise) blk[k] += 0.0007f * r.bi();
            }
            float* ch[1] = { blk };
            g.processBlock (ch, 1, 64);
            const bool open = g.getGain() > 0.5f;
            if (! first && open != wasOpen) ++transitions;
            wasOpen = open; first = false;
        }
        std::printf ("    decaying 110 Hz note%s: %d open/close transitions\n", withNoise ? " + noise floor" : "", transitions);
        CHECK (transitions <= (withNoise ? 4 : 2), "no chatter (%d transitions)", transitions);
    }

    // 6. linked stereo: both channels get exactly the same gain
    {
        NoiseGate g; g.prepare (fs);
        NoiseGateParams p; p.rangeDb = -40.0f; g.setParams (p);
        Rng r; r.seed (3);
        double worst = 0.0;
        int compared = 0;
        for (size_t i = 0; i < (size_t) (1.5 * fs); ++i)
        {
            const double t = (double) i / fs;
            const float l = t < 0.5 ? 0.1f * (float) std::sin (2.0 * kPi * 220.0 * t) : 0.0001f * r.bi();   // loud, then quiet
            const float rr = 0.0002f * r.bi() + 0.0005f;                                                      // always quiet
            float L = l, R = rr;
            float* ch[2] = { &L, &R };
            g.processBlock (ch, 2, 1);
            const float gn = g.getGain();
            if (std::fabs (l) > 5.0e-5f && std::fabs (rr) > 5.0e-5f)
            {
                worst = std::max (worst, (double) std::fabs (L / l - gn));
                worst = std::max (worst, (double) std::fabs (R / rr - gn));
                ++compared;
            }
        }
        std::printf ("    linked stereo: %d samples compared, worst gain mismatch %.2e\n", compared, worst);
        CHECK (compared > 1000 && worst < 1.0e-4, "both channels use the same gain");
    }

    // 7. edge values are safe
    {
        const float thr[] = { -200.0f, -80.0f, -20.0f, 20.0f, NAN };
        const float rel[] = { 0.0f, 10.0f, 1000.0f, 1.0e6f, NAN };
        const float rng[] = { -300.0f, -80.0f, 0.0f, 10.0f, NAN };
        bool ok = true;
        float zeroRangeErr = 0.0f;
        for (float t : thr) for (float re : rel) for (float ra : rng)
        {
            NoiseGate g; g.prepare (fs);
            NoiseGateParams p; p.thresholdDb = t; p.releaseMs = re; p.rangeDb = ra;
            g.setParams (p);
            auto x = whiteNoise (0.5, fs, 0.3, 8);
            auto y = x;
            run (g, y);
            ok = ok && allFinite (y, 1.0001f) && std::isfinite (g.getGain()) && g.getGain() >= 0.0f && g.getGain() <= 1.0001f;
            if (ra == 0.0f || ra == 10.0f)
                for (size_t i = 0; i < x.size(); ++i) zeroRangeErr = std::max (zeroRangeErr, std::fabs (x[i] - y[i]));
        }
        CHECK (ok, "extreme / NaN threshold, release and range values stay finite and bounded");
        CHECK (zeroRangeErr == 0.0f, "range 0 dB (or above) leaves the signal untouched (max error %.1e)", zeroRangeErr);

        // zero-length and zero-channel calls
        NoiseGate g; g.prepare (fs);
        float x = 0.3f; float* ch[1] = { &x };
        g.processBlock (ch, 1, 0);
        g.processBlock (ch, 0, 1);
        CHECK (x == 0.3f, "empty calls are harmless");
    }
}

//------------------------------------------------------------------------------ CPU
static void testSpeed()
{
    const double fs = 176400.0;
    const auto in = whiteNoise (0.2, fs, 2.0, 4);
    for (int style = 0; style < 4; ++style)
    {
        FuzzParams p; p.style = style;
        Fuzz f; f.prepare (fs); f.setParams (p);
        float sink = 0.0f;
        const auto t0 = std::chrono::steady_clock::now();
        for (float s : in) sink += f.process (s);
        const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("    %-14s %.0fx realtime at %.1f kHz (sink %.1f)\n", kStyleNames[style], (double) in.size() / fs / secs, fs / 1000.0, sink);
    }
}

int main()
{
    testExtremes();
    testCalibration();
    testDistortionAmount();
    testPickle();
    testHM2();
    testBigBoy();
    testCathedral();
    testSwitching();
    testGate();
    std::printf ("Fuzz CPU\n");
    testSpeed();

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "SOME FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
