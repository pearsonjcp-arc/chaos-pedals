// Standalone tests for the Chaos module (pitch shifter, Speed, Rise, Panic, glitch, crush, noise).
//   g++ -std=c++17 -O2 -Wall -Wextra -I../Source/dsp chaos_test.cpp -o chaos_test && ./chaos_test

#include "Chaos.h"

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

static const double kFs = 48000.0;

//------------------------------------------------------------------------------
// helpers
static double binMag (const std::vector<float>& x, size_t start, size_t count, double f, double fs)
{
    double re = 0.0, im = 0.0, wsum = 0.0;
    for (size_t i = 0; i < count; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (2.0 * kPi * (double) i / (double) (count - 1));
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

static float peakOf (const std::vector<float>& v)
{
    float m = 0.0f;
    for (float s : v) m = std::max (m, std::fabs (s));
    return m;
}

// Frequency estimate from interpolated positive-going zero crossings inside a window.
static double windowFreq (const std::vector<float>& x, size_t start, size_t count, double fs)
{
    std::vector<double> t;
    for (size_t i = start + 1; i < start + count && i < x.size(); ++i)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
            t.push_back ((double) (i - 1) + (double) (-x[i - 1]) / (double) (x[i] - x[i - 1]));
    if (t.size() < 3) return 0.0;
    return (double) (t.size() - 1) / ((t.back() - t.front()) / fs);
}

static std::vector<double> freqTrack (const std::vector<float>& x, double fs, double winSec, double hopSec, double t0, double t1)
{
    std::vector<double> f;
    for (double t = t0; t + winSec <= t1; t += hopSec)
        f.push_back (windowFreq (x, (size_t) (t * fs), (size_t) (winSec * fs), fs));
    return f;
}

static double stdDev (const std::vector<double>& v)
{
    if (v.size() < 2) return 0.0;
    double m = 0.0; for (double d : v) m += d; m /= (double) v.size();
    double s = 0.0; for (double d : v) s += (d - m) * (d - m);
    return std::sqrt (s / (double) v.size());
}

// Mean power spectral density between f0 and f1 (Hann-windowed DFT on a 100 Hz grid, 1 s long segments).
static double meanPsd (const std::vector<float>& x, size_t start, size_t count, double f0, double f1, double fs)
{
    double sum = 0.0; int n = 0;
    for (double f = f0; f <= f1; f += 100.0)
    {
        const double m = binMag (x, start, count, f, fs);
        sum += m * m; ++n;
    }
    return sum / (double) std::max (1, n);
}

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

static ChaosParams zeroParams()
{
    ChaosParams p;
    p.intensity = 0.0f; p.chaos = 0.0f; p.crush = 0.0f; p.glitch = 0.0f; p.noise = 0.0f;
    p.stability = 0.5f; p.mix = 1.0f; p.panic = 0.0f; p.speed = 0.0f; p.rise = 0.0f;
    p.shift1 = p.shift2 = false;
    return p;
}

static std::vector<float> runChaos (const ChaosParams& p, const std::vector<float>& in, uint32_t seed)
{
    Chaos c;
    c.prepare (kFs, seed);
    c.setParams (p);
    std::vector<float> out (in.size());
    for (size_t i = 0; i < in.size(); ++i) out[i] = c.process (in[i]);
    return out;
}

//------------------------------------------------------------------------------
static void testBasics (const std::vector<float>& in)
{
    std::printf ("Basics\n");

    const auto o0 = runChaos (zeroParams(), in, 1);
    double maxDiff = 0.0;
    for (size_t i = 0; i < in.size(); ++i) maxDiff = std::max (maxDiff, (double) std::fabs (o0[i] - in[i]));
    std::printf ("    max |out - in| with everything at 0, shifts off: %.6f\n", maxDiff);
    CHECK (maxDiff < 1.0e-4, "all knobs at 0, shifts off -> transparent");

    // Rise and Panic do nothing while no shift switch is engaged
    {
        ChaosParams p = zeroParams();
        p.panic = 1.0f; p.rise = 1.0f;
        const auto o = runChaos (p, in, 1);
        double d = 0.0;
        for (size_t i = 0; i < in.size(); ++i) d = std::max (d, (double) std::fabs (o[i] - in[i]));
        std::printf ("    panic + rise at max, shifts off: max diff %.6f\n", d);
        CHECK (d < 1.0e-4, "panic and rise are inert without a shift switch");
    }

    for (float stab : { 0.0f, 0.5f, 1.0f })
    for (int shifts = 0; shifts < 3; ++shifts)
    {
        ChaosParams mx;
        mx.intensity = mx.chaos = mx.crush = mx.glitch = mx.noise = 1.0f;
        mx.panic = mx.speed = mx.rise = 1.0f;
        mx.stability = stab; mx.mix = 1.0f;
        mx.shift1 = shifts == 1;
        mx.shift2 = shifts == 2;
        const auto o = runChaos (mx, in, 3);
        char msg[128];
        std::snprintf (msg, sizeof msg, "all knobs at max, stability %.1f, shift %s: finite and bounded (peak %.2f)",
                       stab, shifts == 0 ? "off" : shifts == 1 ? "+1" : "+2", peakOf (o));
        CHECK (allFinite (o, 4.0f), msg);
    }

    // each knob on its own actually does something
    ChaosParams base = zeroParams();
    base.stability = 0.3f;
    struct Case { const char* name; ChaosParams p; };
    Case cases[7];
    cases[0] = { "crush",  base }; cases[0].p.crush  = 0.8f; cases[0].p.intensity = 0.5f;
    cases[1] = { "glitch", base }; cases[1].p.glitch = 0.9f; cases[1].p.intensity = 0.5f;
    cases[2] = { "noise",  base }; cases[2].p.noise  = 0.8f; cases[2].p.intensity = 0.5f;
    cases[3] = { "chaos (wobble)", base }; cases[3].p.chaos = 1.0f; cases[3].p.intensity = 1.0f;
    cases[4] = { "intensity > noon (saturator)", base }; cases[4].p.intensity = 1.0f; cases[4].p.crush = 0.1f;
    cases[5] = { "mix 0", base }; cases[5].p.crush = 1.0f; cases[5].p.intensity = 1.0f; cases[5].p.mix = 0.0f;
    cases[6] = { "speed", base }; cases[6].p.speed = 0.7f;

    for (int k = 0; k < 7; ++k)
    {
        const auto o = runChaos (cases[k].p, in, 5);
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
}

//------------------------------------------------------------------------------
static void testStabilityRegularity()
{
    std::printf ("Glitch timing vs Stability\n");

    auto glitchStarts = [] (float stab)
    {
        ChaosParams p = zeroParams();
        p.glitch = 0.3f; p.intensity = 0.5f; p.stability = stab; p.chaos = 0.0f;
        Chaos c;
        c.prepare (kFs, 11);
        c.setParams (p);
        std::vector<size_t> starts;
        const size_t gap = (size_t) (0.06 * kFs);
        size_t lastDiff = 0;
        bool any = false;
        Rng noise; noise.seed (5);
        for (size_t i = 0; i < (size_t) (60.0 * kFs); ++i)
        {
            const float x = 0.4f * noise.bi();          // non-repeating input so a loop never equals the live signal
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
}

//------------------------------------------------------------------------------
static void testShifter()
{
    std::printf ("Pitch shifter\n");
    const auto in = sine (220.0, 0.5, kFs, 3.0);
    const size_t start = (size_t) (1.0 * kFs), count = (size_t) (1.0 * kFs);

    ChaosParams p = zeroParams();
    p.rise = 0.0f;

    p.shift1 = true;
    auto o1 = runChaos (p, in, 7);
    const double a220 = binMag (o1, start, count, 220.0, kFs), a440 = binMag (o1, start, count, 440.0, kFs);
    std::printf ("    +1 oct: 220 Hz = %.3f, 440 Hz = %.3f (input amplitude 0.5)\n", a220, a440);
    CHECK (a440 > 0.25 && a440 > 3.0 * a220, "+1 octave: strong 440 Hz, weak 220 Hz");
    CHECK (allFinite (o1, 2.0f), "+1 octave output bounded");

    p.shift1 = false; p.shift2 = true;
    auto o2 = runChaos (p, in, 7);
    const double b440 = binMag (o2, start, count, 440.0, kFs), b880 = binMag (o2, start, count, 880.0, kFs);
    std::printf ("    +2 oct: 440 Hz = %.3f, 880 Hz = %.3f\n", b440, b880);
    CHECK (b880 > 0.2 && b880 > 3.0 * b440, "+2 octaves: strong 880 Hz, weak 440 Hz");

    p.shift1 = true; p.shift2 = true;
    auto o3 = runChaos (p, in, 7);
    const double c880 = binMag (o3, start, count, 880.0, kFs);
    CHECK (c880 > 0.2, "both switches: +2 octaves wins");

    // sweep of intervals: the shifter tracks different input pitches
    for (double f : { 110.0, 330.0 })
    {
        p.shift1 = true; p.shift2 = false;
        const auto oi = runChaos (p, sine (f, 0.5, kFs, 3.0), 7);
        const double w = binMag (oi, start, count, 2.0 * f, kFs), n = binMag (oi, start, count, f, kFs);
        char msg[96];
        std::snprintf (msg, sizeof msg, "+1 octave tracks a %.0f Hz input (%.3f at %.0f Hz vs %.3f at the input pitch)", f, w, 2.0 * f, n);
        CHECK (w > 0.2 && w > 3.0 * n, msg);
    }
}

static void testRise()
{
    std::printf ("Rise (glide)\n");
    ChaosParams p = zeroParams();
    p.rise = 0.4f;                                  // 0.6 s
    const double riseSec = 0.6, tOn = 0.5, tOff = 2.5;

    Chaos c;
    c.prepare (kFs, 9);
    c.setParams (p);
    const auto in = sine (220.0, 0.5, kFs, 4.0);
    std::vector<float> out (in.size());
    for (size_t i = 0; i < in.size(); ++i)
    {
        if (i == (size_t) (tOn * kFs))  { p.shift1 = true;  c.setParams (p); }
        if (i == (size_t) (tOff * kFs)) { p.shift1 = false; c.setParams (p); }
        if (i % 512 == 0) c.setParams (p);          // blocks of 512 must not restart the glide
        out[i] = c.process (in[i]);
    }

    auto fAt = [&] (double t) { return windowFreq (out, (size_t) ((t - 0.03) * kFs), (size_t) (0.06 * kFs), kFs); };

    const double f0 = fAt (0.35), fMid = fAt (tOn + riseSec * 0.5), fEnd = fAt (tOn + riseSec + 0.5);
    const double fMid2 = fAt (tOff + riseSec * 0.5), fBack = fAt (tOff + riseSec + 0.5);
    std::printf ("    frequency: before %.0f, mid-glide %.0f (expect ~311), engaged %.0f, mid-release %.0f, after release %.0f\n",
                 f0, fMid, fEnd, fMid2, fBack);
    CHECK (f0 > 205 && f0 < 235, "before engaging: input pitch (220 Hz)");
    CHECK (fMid > 265 && fMid < 365, "halfway through Rise: pitch is gliding up (about 311 Hz)");
    CHECK (fEnd > 410 && fEnd < 470, "after Rise: full +1 octave (440 Hz)");
    CHECK (fMid2 > 265 && fMid2 < 365, "release glides back down over the Rise time");
    CHECK (fBack > 205 && fBack < 235, "after release: back at the input pitch");

    // short and long rise settings: reaching the target takes about the Rise time
    auto timeTo = [&] (float rise)
    {
        ChaosParams q = zeroParams();
        q.rise = rise; q.shift1 = true;
        Chaos cc; cc.prepare (kFs, 4); cc.setParams (q);
        const auto sig = sine (220.0, 0.5, kFs, 3.0);
        std::vector<float> o (sig.size());
        for (size_t i = 0; i < sig.size(); ++i) { if (i % 512 == 0) cc.setParams (q); o[i] = cc.process (sig[i]); }
        for (double t = 0.05; t < 2.5; t += 0.02)
            if (windowFreq (o, (size_t) ((t - 0.03) * kFs), (size_t) (0.06 * kFs), kFs) > 418.0) return t;
        return 9.9;
    };
    const double tFast = timeTo (0.0f), tSlow = timeTo (1.0f);
    std::printf ("    time to reach ~440 Hz: rise 0 -> %.2f s, rise 1 -> %.2f s (expect about 1.5 s)\n", tFast, tSlow);
    CHECK (tFast < 0.2, "Rise 0: pitch shift engages almost instantly");
    CHECK (tSlow > 1.1 && tSlow < 1.9, "Rise 1: swell takes about 1.5 s");
}

static void testPanic()
{
    std::printf ("Panic\n");
    const auto in = sine (220.0, 0.5, kFs, 3.0);
    const size_t start = (size_t) (1.0 * kFs), count = (size_t) (1.0 * kFs);
    ChaosParams p = zeroParams();
    p.shift1 = true;

    p.panic = 0.0f;
    const auto o0 = runChaos (p, in, 2);
    p.panic = 1.0f;
    const auto o1 = runChaos (p, in, 2);
    const double tritone = 440.0 * std::pow (2.0, 0.5);
    const double m0 = binMag (o0, start, count, 440.0, kFs), t0 = binMag (o0, start, count, tritone, kFs);
    const double m1 = binMag (o1, start, count, 440.0, kFs), t1 = binMag (o1, start, count, tritone, kFs);
    std::printf ("    panic 0: 440 Hz = %.3f, tritone (%.0f Hz) = %.3f\n", m0, tritone, t0);
    std::printf ("    panic 1: 440 Hz = %.3f, tritone (%.0f Hz) = %.3f\n", m1, tritone, t1);
    CHECK (t0 < 0.1 * m0, "panic 0: no second voice");
    CHECK (t1 > 0.4 * m1 && t1 > 0.15, "panic 1: strong second voice a tritone above the first");
    CHECK (allFinite (o1, 2.0f), "panic output bounded");
}

static void testChaosPitch()
{
    std::printf ("Chaos pitch movement\n");
    const auto in = sine (220.0, 0.5, kFs, 6.0);
    ChaosParams p = zeroParams();
    p.shift1 = true; p.intensity = 1.0f; p.stability = 0.2f;

    p.chaos = 0.0f;
    const auto a = runChaos (p, in, 6);
    p.chaos = 1.0f;
    const auto b = runChaos (p, in, 6);
    const double sa = stdDev (freqTrack (a, kFs, 0.05, 0.025, 1.0, 5.5));
    const double sb = stdDev (freqTrack (b, kFs, 0.05, 0.025, 1.0, 5.5));
    std::printf ("    windowed-frequency std: chaos 0 -> %.1f Hz, chaos 1 -> %.1f Hz\n", sa, sb);
    CHECK (sb > 3.0 * sa && sb > 15.0, "Chaos makes the shifted pitch wander");

    // high stability = slower, gentler movement than low stability
    p.stability = 1.0f;
    const auto c = runChaos (p, in, 6);
    const auto tc = freqTrack (c, kFs, 0.05, 0.025, 1.0, 5.5), tb = freqTrack (b, kFs, 0.05, 0.025, 1.0, 5.5);
    auto meanAbsStep = [] (const std::vector<double>& v)
    {
        double s = 0.0; int n = 0;
        for (size_t i = 1; i < v.size(); ++i) { s += std::fabs (v[i] - v[i - 1]); ++n; }
        return s / std::max (1, n);
    };
    std::printf ("    mean pitch change per 25 ms: stability 0.2 -> %.1f Hz, stability 1 -> %.1f Hz\n", meanAbsStep (tb), meanAbsStep (tc));
    CHECK (meanAbsStep (tc) < meanAbsStep (tb), "high stability: pitch drifts more gently than low stability");
}

static void testSpeed()
{
    std::printf ("Speed\n");
    const auto in = sine (220.0, 0.5, kFs, 3.0);
    const size_t start = (size_t) (1.0 * kFs), count = (size_t) (1.0 * kFs);
    ChaosParams p = zeroParams();

    p.speed = 0.0f;
    const auto o0 = runChaos (p, in, 3);
    double d = 0.0;
    for (size_t i = 0; i < in.size(); ++i) d = std::max (d, (double) std::fabs (o0[i] - in[i]));
    CHECK (d < 1.0e-4, "speed 0: inert");

    p.speed = 1.0f;                                         // ring mod at ~150 Hz
    const auto o1 = runChaos (p, in, 3);
    const double side1 = binMag (o1, start, count, 370.0, kFs), side1b = binMag (o1, start, count, 70.0, kFs);
    const double s0 = binMag (o0, start, count, 370.0, kFs);
    std::printf ("    speed 1: 370 Hz = %.3f, 70 Hz = %.3f (speed 0: %.4f)\n", side1, side1b, s0);
    CHECK (side1 > 0.08 && side1b > 0.08 && s0 < 0.01, "speed 1: ring-modulation sidebands at 220 +- 150 Hz");

    p.speed = 0.5f;                                         // ~17 Hz AM + all-pass
    const auto o2 = runChaos (p, in, 3);
    const double rate = 2.0 * std::pow (75.0, 0.5);
    const double sb = std::max (binMag (o2, start, count, 220.0 + rate, kFs), binMag (o2, start, count, 220.0 - rate, kFs));
    std::printf ("    speed 0.5: AM sideband at +-%.1f Hz = %.3f\n", rate, sb);
    CHECK (sb > 0.03, "speed 0.5: amplitude-modulation sidebands");
    CHECK (allFinite (o1, 4.0f) && allFinite (o2, 4.0f), "speed output bounded");
}

static void testNoise()
{
    std::printf ("Noise texture\n");

    // silent input: nothing at all
    {
        ChaosParams p = zeroParams();
        p.noise = 1.0f; p.intensity = 1.0f; p.chaos = 0.5f;
        const std::vector<float> silence ((size_t) (2.0 * kFs), 0.0f);
        const auto o = runChaos (p, silence, 8);
        std::printf ("    silent input, noise at max: peak output %.6f\n", peakOf (o));
        CHECK (peakOf (o) < 1.0e-4f, "silent input -> silent output (no hiss bed)");
    }

    // with a note: not a flat spectrum
    {
        const auto in = sine (220.0, 0.3, kFs, 4.0);
        ChaosParams p = zeroParams();
        p.noise = 1.0f; p.intensity = 1.0f;
        const auto o = runChaos (p, in, 8);
        // reference run with the noise knob at 0 (same saturation etc.), so only the added noise is measured
        ChaosParams p0 = p;
        p0.noise = 0.0f;
        const auto ref = runChaos (p0, in, 8);
        std::vector<float> noise (in.size());
        double nr = 0.0, sr = 0.0;
        for (size_t i = 0; i < in.size(); ++i) { noise[i] = o[i] - ref[i]; nr += noise[i] * noise[i]; sr += in[i] * in[i]; }
        const size_t start = (size_t) (1.0 * kFs), count = (size_t) (1.0 * kFs);
        const double lowPsd  = meanPsd (noise, start, count, 200.0, 2000.0, kFs);
        const double highPsd = meanPsd (noise, start, count, 6000.0, 12000.0, kFs);
        const double dB = 10.0 * std::log10 (highPsd / lowPsd);
        std::printf ("    noise RMS vs signal RMS: %.1f dB; PSD high band (6-12 kHz) relative to low band (0.2-2 kHz): %.1f dB\n",
                     10.0 * std::log10 (nr / sr), dB);
        CHECK (dB < -6.0, "noise is coloured: 6-12 kHz at least 6 dB below 0.2-2 kHz");
        CHECK (nr / sr < 1.0 && nr / sr > 0.001, "noise at max is aggressive but not a wall of static (below the signal level)");

        // the noise follows the note: decays with the input
        std::vector<float> decay (in.size());
        for (size_t i = 0; i < in.size(); ++i) decay[i] = in[i] * (i < in.size() / 2 ? 1.0f : 0.0f);
        const auto od = runChaos (p, decay, 8);
        double tail = 0.0;
        for (size_t i = in.size() / 2 + (size_t) (0.6 * kFs); i < in.size(); ++i) tail = std::max (tail, (double) std::fabs (od[i]));
        std::printf ("    peak 0.6 s after the input stops: %.6f\n", tail);
        CHECK (tail < 1.0e-3, "noise stops shortly after the input does");
    }
}

static void testClicks()
{
    std::printf ("Switch toggling\n");
    const auto in = sine (220.0, 0.5, kFs, 6.0);

    for (float rise : { 0.0f, 0.2f })
    {
        ChaosParams p = zeroParams();
        p.rise = rise;
        Chaos c; c.prepare (kFs, 12); c.setParams (p);
        double maxJump = 0.0, prev = 0.0;
        bool ok = true;
        for (size_t i = 0; i < in.size(); ++i)
        {
            const double t = (double) i / kFs;
            // sequence: +1 at 0.5 s, +2 at 1.2 s, off at 2.0 s, +2 at 2.5 s, +1 at 3.1 s, off at 3.5 s, rapid flutter at 4.0 s
            const bool s1 = (t >= 0.5 && t < 1.2) || (t >= 3.1 && t < 3.5) || (t >= 4.0 && std::fmod (t - 4.0, 0.1) < 0.05);
            const bool s2 = (t >= 1.2 && t < 2.0) || (t >= 2.5 && t < 3.1);
            if (p.shift1 != s1 || p.shift2 != s2) { p.shift1 = s1; p.shift2 = s2; c.setParams (p); }
            const double y = (double) c.process (in[i]);
            if (! std::isfinite (y)) ok = false;
            if (i > 0 && t > 0.3) maxJump = std::max (maxJump, std::fabs (y - prev));
            prev = y;
        }
        // a clean 880 Hz sine at amplitude 0.5 changes by at most 2*pi*880/48000*0.5 = 0.058 per sample
        std::printf ("    rise %.1f: largest sample-to-sample step %.3f\n", rise, maxJump);
        char msg[96];
        std::snprintf (msg, sizeof msg, "rise %.1f: toggling the switches produces no clicks or NaNs", rise);
        CHECK (ok && maxJump < 0.3, msg);
    }
}

static void testRobustness (const std::vector<float>& in)
{
    std::printf ("Robustness\n");
    Chaos c;
    c.prepare (kFs, 9);
    Rng r; r.seed (99);
    bool ok = true;
    float peak = 0.0f;
    for (size_t i = 0; i < (size_t) (30.0 * kFs) && ok; ++i)
    {
        if (i % 2400 == 0)
        {
            ChaosParams p;
            p.intensity = r.uni(); p.chaos = r.uni(); p.crush = r.uni(); p.glitch = r.uni();
            p.noise = r.uni(); p.stability = r.uni(); p.mix = r.uni();
            p.panic = r.uni(); p.speed = r.uni(); p.rise = r.uni();
            p.shift1 = r.uni() < 0.4f; p.shift2 = r.uni() < 0.3f;
            c.setParams (p);
        }
        const float y = c.process (in[i % in.size()]);
        peak = std::max (peak, std::fabs (y));
        ok = std::isfinite (y) && std::fabs (y) <= 4.0f;
    }
    std::printf ("    random parameter and switch jumps every 50 ms for 30 s: peak %.2f\n", peak);
    CHECK (ok, "random parameter jumps (incl. shifts, panic, speed, rise): finite and bounded");

    // other sample rates
    for (double sr : { 44100.0, 96000.0 })
    {
        Chaos cc;
        cc.prepare (sr, 5);
        ChaosParams p;
        p.intensity = p.chaos = p.crush = p.glitch = p.noise = 1.0f;
        p.panic = p.speed = 1.0f; p.rise = 0.1f; p.shift2 = true;
        cc.setParams (p);
        bool fine = true;
        for (size_t i = 0; i < (size_t) (4.0 * sr) && fine; ++i)
        {
            const float x = (float) (0.4 * std::sin (2.0 * kPi * 196.0 * (double) i / sr));
            const float y = cc.process (x);
            fine = std::isfinite (y) && std::fabs (y) <= 4.0f;
        }
        char msg[96];
        std::snprintf (msg, sizeof msg, "everything at max, +2 octaves, sample rate %.0f: finite and bounded", sr);
        CHECK (fine, msg);
    }
}

static void testCpu (const std::vector<float>& in)
{
    std::printf ("CPU\n");
    auto bench = [&] (const char* name, bool shifts)
    {
        ChaosParams mx;
        mx.intensity = mx.chaos = mx.crush = mx.glitch = mx.noise = 0.8f;
        mx.panic = mx.speed = 0.8f; mx.rise = 0.2f;
        mx.shift1 = shifts;
        Chaos c;
        c.prepare (kFs, 2);
        c.setParams (mx);
        const auto t0 = std::chrono::steady_clock::now();
        float sink = 0.0f;
        for (size_t i = 0; i < in.size(); ++i) sink += c.process (in[i]);
        const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("    %s: %.0fx realtime per channel (sink %.2f)\n", name, (double) in.size() / kFs / secs, sink);
        return (double) in.size() / kFs / secs;
    };
    const double a = bench ("everything on, shifter off", false);
    const double b = bench ("everything on, +1 octave with panic voice", true);
    CHECK (a > 50.0 && b > 50.0, "comfortably real-time (more than 50x per channel)");
}

int main()
{
    const auto guitar = guitarishSignal (kFs, 20.0, 7);

    testBasics (guitar);
    testStabilityRegularity();
    testShifter();
    testRise();
    testPanic();
    testChaosPitch();
    testSpeed();
    testNoise();
    testClicks();
    testRobustness (guitar);
    testCpu (guitar);

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "SOME FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
