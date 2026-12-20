// Standalone sanity tests for the Octaver and Tubescreamer DSP (no JUCE needed).
//   g++ -std=c++17 -O2 -Wall -Wextra -I../Source/dsp dsp_test.cpp -o dsp_test && ./dsp_test
// (Fuzz / gate tests are in fuzz_gate_test.cpp, Chaos tests in chaos_test.cpp.)

#include "Common.h"
#include "Octaver.h"
#include "Tubescreamer.h"

#include <cstdio>
#include <cstdlib>

using namespace chaospedals;

static int failures = 0;

#define CHECK(cond, msg)                                                         \
    do {                                                                         \
        const bool ok_ = (cond);                                                 \
        std::printf ("  [%s] %s\n", ok_ ? "PASS" : "FAIL", msg);                 \
        if (! ok_) ++failures;                                                   \
    } while (0)

// Amplitude of a single frequency component (single-bin DFT, Hann windowed).
static double binMag (const std::vector<float>& x, size_t start, double f, double fs, size_t end = 0)
{
    const size_t stop = end == 0 ? x.size() : end;
    const size_t n = stop - start;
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

static bool allFinite (const std::vector<float>& v, float limit)
{
    for (float s : v) if (! std::isfinite (s) || std::fabs (s) > limit) return false;
    return true;
}

static float peakOf (const std::vector<float>& v) { float m = 0.0f; for (float s : v) m = std::max (m, std::fabs (s)); return m; }

static double rmsOf (const std::vector<float>& v, size_t start = 0)
{
    double s = 0.0;
    for (size_t i = start; i < v.size(); ++i) s += (double) v[i] * (double) v[i];
    return std::sqrt (s / (double) (v.size() - start));
}

//------------------------------------------------------------------------------
static std::vector<float> runOctaver (const OctaverParams& p, const std::vector<float>& in, double fs)
{
    Octaver o;
    o.prepare (fs);
    o.setParams (p);
    std::vector<float> out (in.size());
    for (size_t i = 0; i < in.size(); ++i) out[i] = o.process (in[i]);
    return out;
}

static OctaverParams wetOnly (float down1, float down2, float up)
{
    OctaverParams p;
    p.dry = 0.0f; p.down1 = down1; p.down2 = down2; p.up = up;
    return p;
}

static void testOctaver()
{
    std::printf ("Octaver\n");
    const double fs = 48000.0;
    const auto in = sine (220.0, 0.5, fs, 2.0);
    const size_t skip = (size_t) (0.5 * fs);

    // --- basic pitch behaviour (default grit / fizz) ----------------------------------------------
    {
        auto p = wetOnly (1.0f, 0.0f, 0.0f);
        const auto out = runOctaver (p, in, fs);
        const double m110 = binMag (out, skip, 110.0, fs), m220 = binMag (out, skip, 220.0, fs);
        std::printf ("    down1: 110 Hz = %.3f, 220 Hz = %.3f\n", m110, m220);
        CHECK (m110 > 0.15 && m110 > 4.0 * m220, "octave down: strong 110 Hz, little 220 Hz");
    }
    {
        auto p = wetOnly (0.0f, 1.0f, 0.0f);
        const auto out = runOctaver (p, in, fs);
        const double m55 = binMag (out, skip, 55.0, fs);
        std::printf ("    down2: 55 Hz = %.3f\n", m55);
        CHECK (m55 > 0.1, "two octaves down: 55 Hz present");
    }
    {
        auto p = wetOnly (0.0f, 0.0f, 1.0f);
        p.trackHz = 700.0f; p.toneHz = 3000.0f;
        const auto out = runOctaver (p, in, fs);
        const double m440 = binMag (out, skip, 440.0, fs), m220u = binMag (out, skip, 220.0, fs);
        std::printf ("    up: 440 Hz = %.3f, 220 Hz = %.3f\n", m440, m220u);
        CHECK (m440 > 0.1 && m440 > 3.0 * m220u, "octave up: strong 440 Hz, little 220 Hz");
    }

    // --- silence in = silence out, exactly ---------------------------------------------------------
    {
        Octaver o;
        o.prepare (fs);
        auto p = wetOnly (1.0f, 1.0f, 1.0f);
        p.grit = 1.0f; p.fizz = 1.0f;
        o.setParams (p);
        float peak = 0.0f;
        for (int i = 0; i < 48000; ++i) peak = std::max (peak, std::fabs (o.process (0.0f)));
        CHECK (peak == 0.0f, "silence stays silent (even at grit 1, fizz 1)");
    }

    // --- the "too synthetic" fix: 3f/2 partial relative to the octave fundamental -------------------------
    {
        auto levelAndRatio = [&] (float fizz, float grit, double& fund, double& ratioDb)
        {
            auto p = wetOnly (1.0f, 0.0f, 0.0f);
            p.fizz = fizz; p.grit = grit;
            const auto out = runOctaver (p, in, fs);
            fund = binMag (out, skip, 110.0, fs);
            ratioDb = 20.0 * std::log10 (binMag (out, skip, 330.0, fs) / fund);
        };

        double fOld, rOld, fDef, rDef, fSub, rSub;
        const OctaverParams defaults;
        levelAndRatio (1.0f, 0.0f, fOld, rOld);                       // the old ring-modulator sound
        levelAndRatio (defaults.fizz, defaults.grit, fDef, rDef);     // new defaults
        levelAndRatio (0.0f, 0.0f, fSub, rSub);                       // pure smooth sub

        std::printf ("    3f/2 (330 Hz) relative to the 110 Hz fundamental:\n");
        std::printf ("      old ring-mod sound (fizz 1, grit 0): %.1f dB\n", rOld);
        std::printf ("      new defaults (fizz %.2f, grit %.2f):  %.1f dB  (%.1f dB lower)\n", defaults.fizz, defaults.grit, rDef, rOld - rDef);
        std::printf ("      smooth sub (fizz 0, grit 0):         %.1f dB  (%.1f dB lower)\n", rSub, rOld - rSub);
        std::printf ("    110 Hz level: ring %.3f, defaults %.3f (%+.1f dB), sub %.3f (%+.1f dB)\n",
                     fOld, fDef, 20.0 * std::log10 (fDef / fOld), fSub, 20.0 * std::log10 (fSub / fOld));

        CHECK (rOld - rDef >= 7.5, "new default has its 3f/2 partial at least 7.5 dB below the old sound");
        CHECK (rSub <= -10.0, "fizz 0: 3f/2 partial at -10 dB or lower relative to the fundamental");
        CHECK (std::fabs (20.0 * std::log10 (fDef / fOld)) < 3.0, "default level within 3 dB of the old sound");
        CHECK (std::fabs (20.0 * std::log10 (fSub / fOld)) < 3.0, "fizz 0 level within 3 dB of fizz 1");
    }

    // --- tracking: decaying low note, and a high note ----------------------------------------------------
    {
        const double secs = 2.0;
        std::vector<float> decay ((size_t) (fs * secs));
        for (size_t i = 0; i < decay.size(); ++i)
        {
            const double t = (double) i / fs;
            decay[i] = (float) (0.5 * std::exp (-t / 0.6) * std::sin (2.0 * kPi * 110.0 * t));
        }
        auto p = wetOnly (1.0f, 0.0f, 0.0f);
        p.trackHz = 250.0f;
        const auto out = runOctaver (p, decay, fs);
        const size_t a = (size_t) (0.2 * fs), b = (size_t) (1.2 * fs);
        const double m55 = binMag (out, a, 55.0, fs, b), m110 = binMag (out, a, 110.0, fs, b);
        std::printf ("    decaying 110 Hz note: 55 Hz = %.3f, 110 Hz = %.3f\n", m55, m110);
        CHECK (m55 > 0.04 && m55 > 3.0 * m110, "decaying low note: sub tracks and stays at f/2");

        // the sub should die away with the note
        const double early = rmsOf (std::vector<float> (out.begin() + (long) (0.1 * fs), out.begin() + (long) (0.3 * fs)));
        const double late  = rmsOf (std::vector<float> (out.begin() + (long) (1.6 * fs), out.begin() + (long) (1.8 * fs)));
        std::printf ("    sub level: early %.3f, late %.4f\n", early, late);
        CHECK (late < 0.25 * early, "octave follows the string's decay");
    }
    {
        const auto hi = sine (330.0, 0.5, fs, 2.0);
        auto p = wetOnly (1.0f, 0.0f, 0.0f);
        p.trackHz = 600.0f;
        const auto out = runOctaver (p, hi, fs);
        const double m165 = binMag (out, skip, 165.0, fs), m330 = binMag (out, skip, 330.0, fs);
        std::printf ("    330 Hz note: 165 Hz = %.3f, 330 Hz = %.3f\n", m165, m330);
        CHECK (m165 > 0.15 && m165 > 4.0 * m330, "330 Hz note: sub at 165 Hz");
    }

    // --- grit: more harmonics, same level -----------------------------------------------------------------
    {
        auto thdOf = [&] (float grit, double& fund)
        {
            auto p = wetOnly (1.0f, 0.0f, 0.0f);
            p.fizz = 0.0f; p.grit = grit;
            // a hot note: the saturator is level-dependent, and the wet path now has a 80 Hz high-pass
            const auto hot = sine (220.0, 0.9, fs, 2.0);
            const auto out = runOctaver (p, hot, fs);
            fund = binMag (out, skip, 110.0, fs);
            double hs = 0.0;
            for (int k = 2; k <= 8; ++k) hs += std::pow (binMag (out, skip, 110.0 * k, fs), 2.0);
            return std::sqrt (hs) / fund;
        };
        double f0, f1;
        const double t0 = thdOf (0.0f, f0), t1 = thdOf (1.0f, f1);
        const double dLevel = 20.0 * std::log10 (f1 / f0);
        std::printf ("    grit 0 -> 1: harmonic content %.3f -> %.3f (%+.1f dB), fundamental level %+.1f dB\n",
                     t0, t1, 20.0 * std::log10 (t1 / t0), dLevel);
        CHECK (t1 > 1.15 * t0, "grit raises the harmonic content of the octave");
        CHECK (std::fabs (dLevel) < 3.0, "grit keeps the octave level within 3 dB");
    }

    // --- parameter changes while running don't blow up -------------------------------------------------
    {
        Octaver o;
        o.prepare (fs);
        Rng r; r.seed (3);
        bool ok = true;
        for (size_t i = 0; i < (size_t) (4.0 * fs) && ok; ++i)
        {
            if (i % 2400 == 0)
            {
                OctaverParams p;
                p.dry = r.uni(); p.down1 = r.uni(); p.down2 = r.uni(); p.up = r.uni();
                p.toneHz = expLerp (200.0f, 8000.0f, r.uni()); p.trackHz = expLerp (120.0f, 1000.0f, r.uni());
                p.grit = r.uni(); p.fizz = r.uni();
                o.setParams (p);
            }
            const float y = o.process (in[i % in.size()]);
            ok = std::isfinite (y) && std::fabs (y) < 8.0f;
        }
        CHECK (ok, "random parameter jumps every 50 ms: finite and bounded");
    }
}

//------------------------------------------------------------------------------
// Bit-for-bit copy of the v1 Tubescreamer (no mix, no hump level), used to check that the
// new version still sounds exactly the same at default settings.
namespace reference
{
class Tubescreamer
{
public:
    void prepare (double sampleRate, const TubescreamerParams& p)
    {
        fs = sampleRate;
        dcBlock.setCutoff (fs, 10.0);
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

    float process (float x)
    {
        float v = lowCut.process (x);
        v = midPeak.process (v);
        v = highCutLP.lowpass (v);
        const float hp = v - humpLP.lowpass (v);
        const float w  = gain * feedbackLP.lowpass (hp);
        const float clipped = 0.6f * std::tanh (w * (1.0f / 0.6f));
        float y = v + clipped;
        y = toneLP.lowpass (y);
        y -= dcBlock.lowpass (y);
        return y * outGain;
    }

private:
    double fs = 0.0;
    Biquad lowCut, midPeak;
    OnePole highCutLP, humpLP, feedbackLP, toneLP, dcBlock;
    float gain = 10.0f, outGain = 0.6f;
};
}

static void testTubescreamer()
{
    std::printf ("Tubescreamer\n");
    const double fs = 44100.0 * 4.0;

    auto runTone = [&] (const TubescreamerParams& p, double f, double amp, double secs = 0.4)
    {
        Tubescreamer ts;
        ts.prepare (fs);
        ts.setParams (p);
        auto in = sine (f, amp, fs, secs);
        std::vector<float> out (in.size());
        for (size_t i = 0; i < in.size(); ++i) out[i] = ts.process (in[i]);
        return out;
    };

    auto thd = [&] (const std::vector<float>& o, double f)
    {
        const size_t skip = (size_t) (0.1 * fs);
        const double h1 = binMag (o, skip, f, fs);
        double hs = 0.0;
        for (int k = 2; k <= 7; ++k) hs += std::pow (binMag (o, skip, f * k, fs), 2.0);
        return std::sqrt (hs) / std::max (h1, 1.0e-9);
    };

    TubescreamerParams lo, hi;
    lo.drive = 0.05f;
    hi.drive = 0.9f;
    const auto oLo = runTone (lo, 440.0, 0.1), oHi = runTone (hi, 440.0, 0.1);
    const double thdLo = thd (oLo, 440.0), thdHi = thd (oHi, 440.0);
    std::printf ("    THD low drive = %.3f, high drive = %.3f\n", thdLo, thdHi);
    CHECK (allFinite (oLo, 2.0f) && allFinite (oHi, 2.0f), "output finite and bounded");
    CHECK (thdHi > thdLo && thdHi > 0.1, "more drive -> more harmonic distortion");

    // pre-EQ: the hump frequency moves where the gain starts. A higher hump freq = less low-mid gain into the clipper.
    TubescreamerParams a, b;
    a.drive = b.drive = 0.7f;
    a.humpHz = 200.0f;
    b.humpHz = 1800.0f;
    const auto oa = runTone (a, 150.0, 0.05), ob = runTone (b, 150.0, 0.05);
    const double thdA = thd (oa, 150.0), thdB = thd (ob, 150.0);
    std::printf ("    150 Hz THD, hump at 200 Hz = %.3f, hump at 1800 Hz = %.3f\n", thdA, thdB);
    CHECK (thdA > thdB, "raising the hump frequency tightens the low end (less distortion at 150 Hz)");

    // mid boost before the clipper should increase drive on a 1 kHz tone
    TubescreamerParams m0, m1;
    m0.drive = m1.drive = 0.4f;
    m1.midGainDb = 9.0f; m1.midFreqHz = 1000.0f;
    const double t0 = thd (runTone (m0, 1000.0, 0.03), 1000.0), t1 = thd (runTone (m1, 1000.0, 0.03), 1000.0);
    std::printf ("    1 kHz THD, mid 0 dB = %.3f, mid +9 dB = %.3f\n", t0, t1);
    CHECK (t1 > t0, "pre-EQ mid boost pushes the clipper harder");

    // full-scale input at max drive stays bounded
    TubescreamerParams mx;
    mx.drive = 1.0f; mx.levelDb = 12.0f;
    const auto oMx = runTone (mx, 220.0, 1.0);
    TubescreamerParams unity;
    unity.drive = 1.0f;
    const auto oUnity = runTone (unity, 220.0, 1.0);
    std::printf ("    peak, full-scale input, max drive: level 0 dB = %.2f, level +12 dB = %.2f\n", peakOf (oUnity), peakOf (oMx));
    CHECK (allFinite (oUnity, 2.0f), "full scale input, max drive, level 0 dB: peak under 2.0");
    CHECK (allFinite (oMx, 8.0f), "full scale input, max drive, level +12 dB: finite and bounded");

    //--------------------------------------------------------------------------
    // v2: unchanged at defaults, mix, hump level
    {
        TubescreamerParams d;
        d.drive = 0.65f; d.tone = 0.4f; d.levelDb = 3.0f; d.humpHz = 600.0f; d.midGainDb = 4.0f;
        const auto in = sine (330.0, 0.2, fs, 0.4);

        reference::Tubescreamer ref;
        ref.prepare (fs, d);
        Tubescreamer now;
        now.prepare (fs);
        now.setParams (d);                       // mix = 1, humpLevelDb = 0 are the defaults

        double maxDiff = 0.0;
        for (float x : in) maxDiff = std::max (maxDiff, (double) std::fabs (ref.process (x) - now.process (x)));
        std::printf ("    max difference to the v1 algorithm at default mix / hump level: %.2e\n", maxDiff);
        CHECK (maxDiff < 1.0e-5, "defaults (mix 1, hump level 0 dB) sound exactly like the old Tubescreamer");
    }
    {
        TubescreamerParams p;
        p.drive = 0.8f; p.mix = 0.0f;
        const auto in = sine (440.0, 0.3, fs, 0.2);
        const auto out = runTone (p, 440.0, 0.3, 0.2);
        double maxDiff = 0.0;
        for (size_t i = 0; i < in.size(); ++i) maxDiff = std::max (maxDiff, (double) std::fabs (out[i] - in[i]));
        std::printf ("    mix 0: max |out - in| = %.2e\n", maxDiff);
        CHECK (maxDiff < 1.0e-6, "mix 0 returns the dry input");
    }
    {
        TubescreamerParams wet, half;
        wet.drive = half.drive = 0.8f;
        half.mix = 0.5f;
        const auto in  = sine (440.0, 0.3, fs, 0.3);
        const auto w   = runTone (wet, 440.0, 0.3, 0.3);
        const auto h   = runTone (half, 440.0, 0.3, 0.3);
        double maxDiff = 0.0;
        for (size_t i = 0; i < in.size(); ++i) maxDiff = std::max (maxDiff, (double) std::fabs (h[i] - 0.5f * (in[i] + w[i])));
        std::printf ("    mix 0.5: max |out - (dry + wet) / 2| = %.2e\n", maxDiff);
        CHECK (maxDiff < 1.0e-5, "mix 0.5 is an equal blend of dry and processed");
    }
    {
        // Small-signal band at the hump frequency: the clipper is linear there, so
        //   out = clean + humpGain * branch, and  (out(+12) - out(0)) / (out(0) - out(-12)) = 10^(12/20).
        TubescreamerParams base;
        base.drive = 0.2f; base.humpHz = 720.0f; base.tone = 1.0f; base.highCutHz = 16000.0f;

        auto at = [&] (float db, double f, double amp)
        {
            auto p = base;
            p.humpLevelDb = db;
            return runTone (p, f, amp, 0.3);
        };
        auto diffRms = [&] (const std::vector<float>& x, const std::vector<float>& y)
        {
            double s = 0.0;
            const size_t from = (size_t) (0.1 * fs);
            for (size_t i = from; i < x.size(); ++i) s += std::pow ((double) x[i] - (double) y[i], 2.0);
            return std::sqrt (s / (double) (x.size() - from));
        };

        const double f0 = 1500.0, amp = 0.002;
        const auto o0 = at (0.0f, f0, amp), oP = at (12.0f, f0, amp), oM = at (-12.0f, f0, amp);
        const double up = diffRms (oP, o0), down = diffRms (o0, oM);
        const double expected = std::pow (10.0, 12.0 / 20.0);
        std::printf ("    hump level +-12 dB, small signal at %.0f Hz: branch change ratio = %.3f (expected %.3f)\n", f0, up / down, expected);
        CHECK (std::fabs (up / down - expected) < 0.05 * expected, "hump level scales the clipped branch by exactly the dB amount");

        const double rP = rmsOf (oP, (size_t) (0.1 * fs)), r0 = rmsOf (o0, (size_t) (0.1 * fs)), rM = rmsOf (oM, (size_t) (0.1 * fs));
        std::printf ("    output rms at %.0f Hz: hump -12 dB %.5f, 0 dB %.5f, +12 dB %.5f\n", f0, rM, r0, rP);
        CHECK (rP > r0 && r0 > rM, "raising the hump level raises the level of the hump band");
        CHECK (rP / rM > 1.6, "+-12 dB of hump level makes a clear difference (> 4 dB) in the hump band");

        // Far below the hump the branch is filtered out: the control should matter much less there.
        const double fLow = 70.0;
        const auto l0 = at (0.0f, fLow, 0.02), lP = at (12.0f, fLow, 0.02), lM = at (-12.0f, fLow, 0.02);
        std::printf ("    output rms at %.0f Hz (below the hump): -12 dB %.5f, +12 dB %.5f\n", fLow, rmsOf (lM, (size_t) (0.1 * fs)), rmsOf (lP, (size_t) (0.1 * fs)));
        CHECK (rmsOf (lP, (size_t) (0.1 * fs)) / rmsOf (lM, (size_t) (0.1 * fs)) < 0.5 * (rP / rM), "hump level has less effect below the hump than in it");
        (void) l0;

        // hump level changes must not click: sudden jump from -12 to +12 dB mid-signal
        Tubescreamer ts;
        ts.prepare (fs);
        auto p = base;
        p.humpLevelDb = -12.0f;
        ts.setParams (p);
        const auto in = sine (800.0, 0.1, fs, 0.4);
        float maxStep = 0.0f, prev = 0.0f;
        for (size_t i = 0; i < in.size(); ++i)
        {
            if (i == in.size() / 2) { p.humpLevelDb = 12.0f; p.mix = 0.3f; ts.setParams (p); }
            const float y = ts.process (in[i]);
            if (i > 0) maxStep = std::max (maxStep, std::fabs (y - prev));
            prev = y;
        }
        std::printf ("    largest sample step across a hump level / mix jump: %.4f\n", maxStep);
        CHECK (maxStep < 0.1f, "jumping hump level and mix mid-signal causes no click");
    }
}

int main()
{
    testOctaver();
    testTubescreamer();
    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "SOME FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
