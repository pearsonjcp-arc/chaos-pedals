// Standalone sanity tests for the pedal DSP (no JUCE needed).
//   g++ -std=c++17 -O2 -Wall -Wextra -I../Source/dsp dsp_test.cpp -o dsp_test && ./dsp_test

#include "Dsp.h"

#include <chrono>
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

static bool allFinite (const std::vector<float>& v, float limit)
{
    for (float s : v) if (! std::isfinite (s) || std::fabs (s) > limit) return false;
    return true;
}

//------------------------------------------------------------------------------
static void testOctaver()
{
    std::printf ("Octaver\n");
    const double fs = 48000.0;
    const auto in = sine (220.0, 0.5, fs, 2.0);

    Octaver oct;
    oct.prepare (fs);

    OctaverParams p;
    p.dry = 0.0f; p.down1 = 1.0f; p.down2 = 0.0f; p.up = 0.0f;
    oct.setParams (p);
    std::vector<float> out (in.size());
    for (size_t i = 0; i < in.size(); ++i) out[i] = oct.process (in[i]);

    const size_t skip = (size_t) (0.5 * fs);
    const double m110 = binMag (out, skip, 110.0, fs), m220 = binMag (out, skip, 220.0, fs);
    std::printf ("    down1: 110 Hz = %.3f, 220 Hz = %.3f\n", m110, m220);
    CHECK (m110 > 0.15 && m110 > 4.0 * m220, "octave down: strong 110 Hz, little 220 Hz");

    oct.reset();
    p.down1 = 0.0f; p.down2 = 1.0f;
    oct.setParams (p);
    for (size_t i = 0; i < in.size(); ++i) out[i] = oct.process (in[i]);
    const double m55 = binMag (out, skip, 55.0, fs);
    std::printf ("    down2: 55 Hz = %.3f\n", m55);
    CHECK (m55 > 0.1, "two octaves down: 55 Hz present");

    oct.reset();
    p.down2 = 0.0f; p.up = 1.0f;
    p.trackHz = 700.0f; p.toneHz = 3000.0f;
    oct.setParams (p);
    for (size_t i = 0; i < in.size(); ++i) out[i] = oct.process (in[i]);
    const double m440 = binMag (out, skip, 440.0, fs), m220u = binMag (out, skip, 220.0, fs);
    std::printf ("    up: 440 Hz = %.3f, 220 Hz = %.3f\n", m440, m220u);
    CHECK (m440 > 0.1 && m440 > 3.0 * m220u, "octave up: strong 440 Hz, little 220 Hz");

    // silence in -> silence out, even with noise-floor-sized input
    oct.reset();
    p.dry = 0.0f; p.down1 = 1.0f; p.up = 1.0f;
    oct.setParams (p);
    float peak = 0.0f;
    for (int i = 0; i < 48000; ++i) peak = std::max (peak, std::fabs (oct.process (0.0f)));
    CHECK (peak == 0.0f, "silence stays silent");
}

//------------------------------------------------------------------------------
static void testTubescreamer()
{
    std::printf ("Tubescreamer\n");
    const double fs = 44100.0 * 4.0;

    auto runTone = [&] (const TubescreamerParams& p, double f, double amp)
    {
        Tubescreamer ts;
        ts.prepare (fs);
        ts.setParams (p);
        auto in = sine (f, amp, fs, 0.4);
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
    auto peakOf = [] (const std::vector<float>& v) { float m = 0.0f; for (float s : v) m = std::max (m, std::fabs (s)); return m; };
    const auto oMx = runTone (mx, 220.0, 1.0);
    TubescreamerParams unity;
    unity.drive = 1.0f;
    const auto oUnity = runTone (unity, 220.0, 1.0);
    std::printf ("    peak, full-scale input, max drive: level 0 dB = %.2f, level +12 dB = %.2f\n", peakOf (oUnity), peakOf (oMx));
    CHECK (allFinite (oUnity, 2.0f), "full scale input, max drive, level 0 dB: peak under 2.0");
    CHECK (allFinite (oMx, 8.0f), "full scale input, max drive, level +12 dB: finite and bounded");
}

//------------------------------------------------------------------------------
static std::vector<float> guitarishSignal (double fs, double seconds, uint32_t seed)
{
    Rng r;
    r.seed (seed);
    std::vector<float> v ((size_t) (fs * seconds));
    const double notes[] = { 82.4, 110.0, 146.8, 196.0, 246.9, 329.6 };
    double f = 110.0, env = 0.0, phase = 0.0;
    for (size_t i = 0; i < v.size(); ++i)
    {
        if (i % (size_t) (0.35 * fs) == 0) { f = notes[(size_t) (r.uni() * 6.0f) % 6]; env = 0.6; }
        env *= 0.99995;
        phase += 2.0 * kPi * f / fs;
        v[i] = (float) (env * (std::sin (phase) + 0.4 * std::sin (2 * phase) + 0.2 * std::sin (3 * phase)) * 0.6);
    }
    return v;
}

static void testChaos()
{
    std::printf ("Chaos\n");
    const double fs = 48000.0;
    const auto in = guitarishSignal (fs, 20.0, 7);

    auto run = [&] (const ChaosParams& p, uint32_t seed)
    {
        Chaos c;
        c.prepare (fs, seed);
        c.setParams (p);
        std::vector<float> out (in.size());
        for (size_t i = 0; i < in.size(); ++i) out[i] = c.process (in[i]);
        return out;
    };

    // all knobs at zero: transparent
    ChaosParams off;
    off.intensity = 0.0f; off.chaos = 0.0f; off.crush = 0.0f; off.glitch = 0.0f; off.noise = 0.0f;
    auto o0 = run (off, 1);
    double maxDiff = 0.0;
    for (size_t i = 0; i < in.size(); ++i) maxDiff = std::max (maxDiff, (double) std::fabs (o0[i] - in[i]));
    std::printf ("    max |out - in| with everything at 0: %.6f\n", maxDiff);
    CHECK (maxDiff < 1.0e-4, "all knobs at 0 -> transparent");

    // everything at maximum, low and high stability
    for (float stab : { 0.0f, 0.5f, 1.0f })
    {
        ChaosParams mx;
        mx.intensity = mx.chaos = mx.crush = mx.glitch = mx.noise = 1.0f;
        mx.stability = stab;
        const auto o = run (mx, 3);
        char msg[96];
        std::snprintf (msg, sizeof msg, "all knobs at max, stability %.1f: finite and bounded", stab);
        CHECK (allFinite (o, 4.0f), msg);
    }

    // each knob on its own actually does something
    struct Case { const char* name; ChaosParams p; };
    ChaosParams base = off;
    base.stability = 0.3f;
    Case cases[6];
    cases[0] = { "crush",  base }; cases[0].p.crush  = 0.8f; cases[0].p.intensity = 0.5f;
    cases[1] = { "glitch", base }; cases[1].p.glitch = 0.9f; cases[1].p.intensity = 0.5f;
    cases[2] = { "noise",  base }; cases[2].p.noise  = 0.8f; cases[2].p.intensity = 0.5f;
    cases[3] = { "chaos",  base }; cases[3].p.chaos  = 1.0f; cases[3].p.intensity = 1.0f;
    cases[4] = { "intensity > noon (saturator)", base }; cases[4].p.intensity = 1.0f; cases[4].p.crush = 0.1f;
    cases[5] = { "mix 0", base }; cases[5].p.crush = 1.0f; cases[5].p.intensity = 1.0f; cases[5].p.mix = 0.0f;

    for (int k = 0; k < 6; ++k)
    {
        const auto o = run (cases[k].p, 5);
        double sumSq = 0.0;
        for (size_t i = 0; i < in.size(); ++i) sumSq += std::pow ((double) o[i] - (double) in[i], 2.0);
        const double rmsDiff = std::sqrt (sumSq / (double) in.size());
        char msg[128];
        if (k == 5)
        {
            std::snprintf (msg, sizeof msg, "%s: output equals input (rms diff %.6f)", cases[k].name, rmsDiff);
            CHECK (rmsDiff < 1.0e-4, msg);
        }
        else
        {
            std::snprintf (msg, sizeof msg, "%s: audibly changes the signal (rms diff %.4f)", cases[k].name, rmsDiff);
            CHECK (rmsDiff > 0.005 && allFinite (o, 4.0f), msg);
        }
    }

    // stability should make glitch timing more regular: compare spread of event start times
    auto glitchStarts = [&] (float stab)
    {
        ChaosParams p = off;
        p.glitch = 0.3f; p.intensity = 0.5f; p.stability = stab; p.chaos = 0.0f;
        Chaos c;
        c.prepare (fs, 11);
        c.setParams (p);
        std::vector<size_t> starts;
        const size_t gap = (size_t) (0.06 * fs);          // events are separated by >= 60 ms of "no difference"
        size_t lastDiff = 0;
        bool any = false;
        Rng noise; noise.seed (5);
        for (size_t i = 0; i < (size_t) (60.0 * fs); ++i)
        {
            // non-repeating input so a glitch loop never equals the live signal
            const float x = 0.4f * noise.bi();
            const float y = c.process (x);
            if (std::fabs (y - x) > 1.0e-3f)
            {
                if (! any || i - lastDiff > gap) starts.push_back (i);
                lastDiff = i;
                any = true;
            }
        }
        return starts;
    };
    auto spread = [] (const std::vector<size_t>& s)
    {
        if (s.size() < 4) return 1.0e9;
        std::vector<double> d;
        for (size_t i = 1; i < s.size(); ++i) d.push_back ((double) (s[i] - s[i - 1]));
        double mean = 0.0; for (double v : d) mean += v; mean /= (double) d.size();
        double var = 0.0;  for (double v : d) var += (v - mean) * (v - mean);
        return std::sqrt (var / (double) d.size()) / mean;
    };
    const auto sa = glitchStarts (0.0f), sb = glitchStarts (1.0f);
    std::printf ("    glitch bursts detected: stability 0 -> %zu, stability 1 -> %zu\n", sa.size(), sb.size());
    std::printf ("    interval variation (std/mean): stability 0 -> %.2f, stability 1 -> %.2f\n", spread (sa), spread (sb));
    CHECK (sa.size() > 3 && sb.size() > 3, "glitch events are produced at both stability extremes");
    CHECK (spread (sb) < spread (sa), "high stability -> more regular glitch timing than low stability");

    // abrupt parameter changes every 50 ms must never blow up
    {
        Chaos c;
        c.prepare (fs, 9);
        Rng r; r.seed (99);
        bool ok = true;
        for (size_t i = 0; i < (size_t) (20.0 * fs) && ok; ++i)
        {
            if (i % 2400 == 0)
            {
                ChaosParams p;
                p.intensity = r.uni(); p.chaos = r.uni(); p.crush = r.uni(); p.glitch = r.uni();
                p.noise = r.uni(); p.stability = r.uni(); p.mix = r.uni();
                c.setParams (p);
            }
            const float y = c.process (in[i % in.size()]);
            ok = std::isfinite (y) && std::fabs (y) <= 4.0f;
        }
        CHECK (ok, "random parameter jumps every 50 ms: finite and bounded");
    }

    // CPU cost
    {
        ChaosParams mx;
        mx.intensity = mx.chaos = mx.crush = mx.glitch = mx.noise = 0.8f;
        Chaos c;
        c.prepare (fs, 2);
        c.setParams (mx);
        const auto t0 = std::chrono::steady_clock::now();
        float sink = 0.0f;
        for (size_t i = 0; i < in.size(); ++i) sink += c.process (in[i]);
        const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("    chaos speed: %.0fx realtime (sink %.2f)\n", (double) in.size() / fs / secs, sink);
    }
}

int main()
{
    testOctaver();
    testTubescreamer();
    testChaos();
    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "SOME FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
