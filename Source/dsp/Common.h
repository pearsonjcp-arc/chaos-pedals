#pragma once

// Plain C++ helpers shared by the pedal DSP. No JUCE dependency, so this code can
// be unit-tested on any machine with a C++17 compiler.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace chaospedals
{
constexpr double kPi = 3.14159265358979323846;

#ifdef CP_TUNE
// Development only (never defined in the plugin): lets tools override a constant through the
// environment variables T0, T1, ... while a model is being fitted to a recording.
inline float tune (int i, float def)
{
    char n[8]; std::snprintf (n, sizeof n, "T%d", i);
    const char* e = std::getenv (n);
    return e != nullptr ? (float) std::atof (e) : def;
}
#else
constexpr float tune (int, float def) { return def; }
#endif


template <typename T>
inline T clampT (T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }

inline float dbToLin (float db)                 { return std::pow (10.0f, db * 0.05f); }
inline float lerpf (float a, float b, float t)  { return a + (b - a) * t; }
inline float expLerp (float a, float b, float t) { return a * std::pow (b / a, t); }   // log-domain interpolation

inline size_t nextPow2 (size_t v)
{
    size_t p = 1;
    while (p < v) p <<= 1;
    return p;
}

//==============================================================================
// Small, fast xorshift RNG (audio-thread safe, no allocation, deterministic per seed).
struct Rng
{
    uint32_t s = 0x12345678u;

    void seed (uint32_t v)
    {
        s = v != 0 ? v : 0x9E3779B9u;
        for (int i = 0; i < 8; ++i) next();
    }

    uint32_t next()
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }

    float uni()  { return (float) (next() >> 8) * (1.0f / 16777216.0f); }   // [0, 1)
    float bi()   { return uni() * 2.0f - 1.0f; }                             // [-1, 1)
};

//==============================================================================
// One-pole parameter smoother.
struct Smoother
{
    float value = 0.0f, target = 0.0f, coeff = 1.0f;

    void prepare (double sampleRate, float ms)
    {
        coeff = 1.0f - std::exp (-1.0f / (0.001f * ms * (float) sampleRate));
    }

    void snap (float v) { value = target = v; }
    void set (float t)  { target = t; }

    float next()
    {
        value += (target - value) * coeff;
        return value;
    }
};

//==============================================================================
// RBJ biquad (transposed direct form II, double precision state).
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

    void reset() { z1 = z2 = 0.0; }

    static double safeFreq (double f, double fs) { return clampT (f, 5.0, fs * 0.45); }

    void setLowpass (double fs, double f, double q = 0.70710678)
    {
        const double w = 2.0 * kPi * safeFreq (f, fs) / fs, cw = std::cos (w), al = std::sin (w) / (2.0 * q);
        set ((1 - cw) * 0.5, 1 - cw, (1 - cw) * 0.5, 1 + al, -2 * cw, 1 - al);
    }

    void setHighpass (double fs, double f, double q = 0.70710678)
    {
        const double w = 2.0 * kPi * safeFreq (f, fs) / fs, cw = std::cos (w), al = std::sin (w) / (2.0 * q);
        set ((1 + cw) * 0.5, -(1 + cw), (1 + cw) * 0.5, 1 + al, -2 * cw, 1 - al);
    }

    void setPeaking (double fs, double f, double q, double gainDb)
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = 2.0 * kPi * safeFreq (f, fs) / fs, cw = std::cos (w), al = std::sin (w) / (2.0 * q);
        set (1 + al * A, -2 * cw, 1 - al * A, 1 + al / A, -2 * cw, 1 - al / A);
    }

    // Shelves use the RBJ cookbook with shelf slope S = 1.
    void setLowShelf (double fs, double f, double gainDb)
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = 2.0 * kPi * safeFreq (f, fs) / fs, cw = std::cos (w), sw = std::sin (w);
        const double al = sw * 0.70710678;                       // sin(w)/2 * sqrt(2) for S = 1
        const double tsa = 2.0 * std::sqrt (A) * al;
        set (A * ((A + 1) - (A - 1) * cw + tsa), 2 * A * ((A - 1) - (A + 1) * cw), A * ((A + 1) - (A - 1) * cw - tsa),
             (A + 1) + (A - 1) * cw + tsa, -2 * ((A - 1) + (A + 1) * cw), (A + 1) + (A - 1) * cw - tsa);
    }

    void setHighShelf (double fs, double f, double gainDb)
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = 2.0 * kPi * safeFreq (f, fs) / fs, cw = std::cos (w), sw = std::sin (w);
        const double al = sw * 0.70710678;
        const double tsa = 2.0 * std::sqrt (A) * al;
        set (A * ((A + 1) + (A - 1) * cw + tsa), -2 * A * ((A - 1) + (A + 1) * cw), A * ((A + 1) + (A - 1) * cw - tsa),
             (A + 1) - (A - 1) * cw + tsa, 2 * ((A - 1) - (A + 1) * cw), (A + 1) - (A - 1) * cw - tsa);
    }

    // Band-pass with 0 dB peak gain.
    void setBandpass (double fs, double f, double q)
    {
        const double w = 2.0 * kPi * safeFreq (f, fs) / fs, cw = std::cos (w), al = std::sin (w) / (2.0 * q);
        set (al, 0.0, -al, 1 + al, -2 * cw, 1 - al);
    }

    void setAllpass (double fs, double f, double q = 0.70710678)
    {
        const double w = 2.0 * kPi * safeFreq (f, fs) / fs, cw = std::cos (w), al = std::sin (w) / (2.0 * q);
        set (1 - al, -2 * cw, 1 + al, 1 + al, -2 * cw, 1 - al);
    }

    void setNotch (double fs, double f, double q)
    {
        const double w = 2.0 * kPi * safeFreq (f, fs) / fs, cw = std::cos (w), al = std::sin (w) / (2.0 * q);
        set (1.0, -2 * cw, 1.0, 1 + al, -2 * cw, 1 - al);
    }

    inline float process (float x)
    {
        const double in = (double) x;
        const double out = b0 * in + z1;
        z1 = b1 * in - a1 * out + z2;
        z2 = b2 * in - a2 * out;
        return (float) out;
    }

private:
    void set (double nb0, double nb1, double nb2, double a0, double na1, double na2)
    {
        const double inv = 1.0 / a0;
        b0 = nb0 * inv; b1 = nb1 * inv; b2 = nb2 * inv; a1 = na1 * inv; a2 = na2 * inv;
    }
};

//==============================================================================
// Zero-delay-feedback one-pole. lowpass() returns the LP output; HP = x - LP.
struct OnePole
{
    double g = 0.0, s = 0.0;

    void reset() { s = 0.0; }

    void setCutoff (double fs, double fc)
    {
        g = std::tan (kPi * clampT (fc, 1.0, fs * 0.45) / fs);
    }

    inline float lowpass (float x)
    {
        const double v  = ((double) x - s) * g / (1.0 + g);
        const double lp = v + s;
        s = lp + v;
        return (float) lp;
    }
};

} // namespace chaospedals
