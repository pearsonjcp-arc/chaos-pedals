// Standalone tests for the Preamp DSP (no JUCE needed).
//   g++ -std=c++17 -O2 -Wall -Wextra -I../Source/dsp preamp_test.cpp -o preamp_test && ./preamp_test

#include "Preamp.h"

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

static const double kFs = 176400.0;   // the plugin runs the preamp at 4x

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

static std::vector<float> sine (double f, double amp, double seconds)
{
    std::vector<float> v ((size_t) (kFs * seconds));
    for (size_t i = 0; i < v.size(); ++i) v[i] = (float) (amp * std::sin (2.0 * kPi * f * (double) i / kFs));
    return v;
}

static std::vector<float> run (const PreampParams& p, const std::vector<float>& in)
{
    Preamp pre;
    pre.prepare (kFs);
    pre.setParams (p);
    std::vector<float> out (in.size());
    for (size_t i = 0; i < in.size(); ++i) out[i] = pre.process (in[i]);
    return out;
}

static double toDb (double x) { return 20.0 * std::log10 (std::max (x, 1.0e-12)); }

// harmonic content of the output relative to its fundamental: sqrt (sum of H2..H8 power) / H1
static double thd (const std::vector<float>& o, double f0, size_t skip, double* h2db = nullptr)
{
    const double h1 = binMag (o, skip, f0, kFs);
    double hs = 0.0;
    for (int k = 2; k <= 8; ++k) hs += std::pow (binMag (o, skip, f0 * k, kFs), 2.0);
    if (h2db) *h2db = toDb (binMag (o, skip, 2.0 * f0, kFs) / h1);
    return std::sqrt (hs) / h1;
}

int main()
{
    const size_t skip = (size_t) (0.3 * kFs);

    std::printf ("Preamp: small-signal gain of each mode (1 kHz, -50 dBFS)\n");
    {
        const double expect[4] = { 1.8, 5.4, 8.7, 15.9 };
        for (int m = 0; m < 4; ++m)
        {
            PreampParams p; p.mode = m;
            const double a = 0.003;
            const auto o = run (p, sine (1000.0, a, 0.6));
            const double g = toDb (binMag (o, skip, 1000.0, kFs) / a);
            CHECK (std::fabs (g - expect[m]) < 1.0, "mode %d gain %+.1f dB (recorded unit %+.1f dB)", m + 1, g, expect[m]);
        }
    }

    std::printf ("Preamp: the modes get progressively dirtier (110 Hz at -12 dBFS)\n");
    {
        double prev = -1.0;
        for (int m = 0; m < 4; ++m)
        {
            PreampParams p; p.mode = m;
            const auto o = run (p, sine (110.0, 0.25, 0.8));
            double h2 = 0.0;
            const double t = thd (o, 110.0, skip, &h2);
            std::printf ("    mode %d: harmonic content %.3f, 2nd harmonic %.1f dB\n", m + 1, t, h2);
            CHECK (t > prev, "mode %d is more distorted than the one before", m + 1);
            prev = t;
            if (m >= 1) CHECK (h2 > -45.0, "mode %d has even harmonics (asymmetric clipping): H2 %.1f dB", m + 1, h2);
        }
    }

    std::printf ("Preamp: Drive, Level, Tone, Mix\n");
    {
        PreampParams lo, hi; lo.mode = hi.mode = 2; lo.drive = 0.2f; hi.drive = 0.9f;
        const double tl = thd (run (lo, sine (110.0, 0.1, 0.8)), 110.0, skip);
        const double th = thd (run (hi, sine (110.0, 0.1, 0.8)), 110.0, skip);
        CHECK (th > 1.5 * tl, "more Drive = more harmonics (%.3f -> %.3f)", tl, th);

        PreampParams a, b, c; a.mode = b.mode = c.mode = 0; a.level = 0.0f; b.level = 0.5f; c.level = 1.0f;
        const auto in = sine (1000.0, 0.01, 0.6);
        const double ga = binMag (run (a, in), skip, 1000.0, kFs), gb = binMag (run (b, in), skip, 1000.0, kFs), gc = binMag (run (c, in), skip, 1000.0, kFs);
        CHECK (std::fabs (toDb (ga / gb) + 24.0) < 0.5 && std::fabs (toDb (gc / gb) - 12.0) < 0.5,
               "Level 0 / 0.5 / 1 = %.1f / 0 / %+.1f dB", toDb (ga / gb), toDb (gc / gb));

        PreampParams dk, br; dk.mode = br.mode = 0; dk.tone = 0.0f; br.tone = 1.0f;
        auto tilt = [&] (const PreampParams& p)
        {
            return toDb (binMag (run (p, sine (4000.0, 0.01, 0.5)), skip, 4000.0, kFs))
                 - toDb (binMag (run (p, sine (100.0, 0.01, 0.5)), skip, 100.0, kFs));
        };
        const double t0 = tilt (dk), t1 = tilt (br);
        CHECK (t1 - t0 > 8.0, "Tone sweeps dark -> bright (4 kHz vs 100 Hz: %+.1f dB -> %+.1f dB)", t0, t1);

        // Mix: 0 = exactly dry, 0.5 = average of wet and dry
        PreampParams w, d0, h; w.mode = d0.mode = h.mode = 3; d0.mix = 0.0f; h.mix = 0.5f;
        const auto sig = sine (196.0, 0.3, 0.4);
        const auto ow = run (w, sig), od = run (d0, sig), oh = run (h, sig);
        double e0 = 0.0, e1 = 0.0;
        for (size_t i = 0; i < sig.size(); ++i)
        {
            e0 = std::max (e0, (double) std::fabs (od[i] - sig[i]));
            e1 = std::max (e1, (double) std::fabs (oh[i] - 0.5f * (ow[i] + sig[i])));
        }
        CHECK (e0 < 1.0e-6, "Mix 0 is exactly the dry signal (max error %.2e)", e0);
        CHECK (e1 < 1.0e-5, "Mix 0.5 is the average of wet and dry (max error %.2e)", e1);
    }

    std::printf ("Preamp: robustness\n");
    {
        PreampParams p;
        std::vector<float> silence (200000, 0.0f);
        double peak = 0.0;
        for (int m = 0; m < 4; ++m) { p.mode = m; for (float v : run (p, silence)) peak = std::max (peak, (double) std::fabs (v)); }
        CHECK (peak == 0.0, "silence stays silent (peak %.2e)", peak);

        bool ok = true;
        const float nan = std::nanf ("");
        const float weird[] = { nan, -5.0f, 5.0f, 0.0f, 0.5f, 1.0f };
        for (float a : weird) for (float b : weird)
        {
            p.mode = 3; p.drive = a; p.tone = b; p.level = a; p.mix = b;
            for (float v : run (p, sine (82.0, 4.0, 0.2))) ok = ok && std::isfinite (v) && std::fabs (v) < 100.0f;
        }
        CHECK (ok, "NaN / out-of-range parameters and a +12 dBFS input stay finite and bounded");

        // switching modes while playing: no click (the step is limited to what the music itself does)
        Preamp pre; pre.prepare (kFs);
        const auto in = sine (110.0, 0.2, 1.2);
        PreampParams q; q.mode = 0; pre.setParams (q);
        double maxStep = 0.0, maxStepSwitch = 0.0; float last = 0.0f;
        for (size_t i = 0; i < in.size(); ++i)
        {
            if (i == in.size() / 2) { q.mode = 3; pre.setParams (q); }
            const float y = pre.process (in[i]);
            const double step = std::fabs (y - last); last = y;
            if (i > 20000 && i < in.size() / 2 - 100) maxStep = std::max (maxStep, step);
            if (i >= in.size() / 2 && i < in.size() / 2 + 40000) maxStepSwitch = std::max (maxStepSwitch, step);
        }
        CHECK (maxStepSwitch < 3.0 * maxStep + 0.01, "mode switch is click-free (max step %.4f vs %.4f while steady)", maxStepSwitch, maxStep);
    }

    std::printf ("%s\n", failures == 0 ? "ALL PASSED (0 failures)" : "SOME FAILED");
    return failures == 0 ? 0 : 1;
}
