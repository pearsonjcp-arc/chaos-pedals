#pragma once

#include <atomic>

#include "Common.h"

namespace chaospedals
{
//==============================================================================
// Simple, musical noise gate.
//
//   * Detector: peak follower (instant attack, ~10 ms release), LINKED across
//     channels (the loudest channel drives one shared gain, so the stereo image
//     never shifts).
//   * Hysteresis: opens at the threshold, closes 3 dB lower.
//   * Hold: stays open for 20 ms after the level falls below the close threshold,
//     so low notes and ripple in the envelope never make it chatter.
//   * Gain is smoothed in the dB domain (no clicks):
//       attack  ~1 ms  (reaches 90 % of the way to open in 1 ms, so a pick is not cut)
//       release        (reaches 90 % of the way to the range floor in releaseMs)
//   * rangeDb is how far it closes: -80 (nearly mute) .. 0 (no attenuation).
struct NoiseGateParams
{
    float thresholdDb = -55.0f;   // -80 .. -20
    float releaseMs   = 120.0f;   // 10 .. 1000
    float rangeDb     = -60.0f;   // -80 .. 0
};

class NoiseGate
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate > 1000.0 ? sampleRate : 44100.0;
        detRelease  = std::exp (-1.0f / (0.010f * (float) fs));
        attackCoef  = 1.0f - std::exp (-2.302585f / (0.001f * (float) fs));
        holdSamples = (int) (0.020 * fs);
        setParams (params);
        reset();
    }

    void reset()
    {
        env = 0.0f;
        isOpen = false;
        hold = 0;
        gainDb = rangeFloorDb;
        gain.store (dbToLin (gainDb), std::memory_order_relaxed);
    }

    void setParams (const NoiseGateParams& p)
    {
        params.thresholdDb = sane (p.thresholdDb, -55.0f, -100.0f, 0.0f);
        params.releaseMs   = sane (p.releaseMs,   120.0f, 1.0f, 5000.0f);
        params.rangeDb     = sane (p.rangeDb,     -60.0f, -120.0f, 0.0f);

        openThr = dbToLin (params.thresholdDb);
        closeThr = dbToLin (params.thresholdDb - 3.0f);
        rangeFloorDb = params.rangeDb;
        if (fs > 0.0)
            releaseCoef = 1.0f - std::exp (-2.302585f / (0.001f * params.releaseMs * (float) fs));
    }

    // In-place. Works for 1 or 2 channels (more are processed with the same linked gain).
    void processBlock (float* const* channels, int numChannels, int numSamples)
    {
        if (numChannels <= 0 || numSamples <= 0)
            return;

        float lastLin = gain.load (std::memory_order_relaxed);

        for (int i = 0; i < numSamples; ++i)
        {
            float peak = 0.0f;
            for (int ch = 0; ch < numChannels; ++ch)
                peak = std::max (peak, std::fabs (channels[ch][i]));

            if (! std::isfinite (peak)) peak = 0.0f;

            // peak follower
            env = peak > env ? peak : peak + (env - peak) * detRelease;

            // open / hold / close with hysteresis
            if (env > openThr)
            {
                isOpen = true;
                hold = holdSamples;
            }
            else if (isOpen)
            {
                if (env > closeThr)       hold = holdSamples;
                else if (hold > 0)        --hold;
                else                      isOpen = false;
            }

            const float targetDb = isOpen ? 0.0f : rangeFloorDb;
            gainDb += (targetDb - gainDb) * (targetDb > gainDb ? attackCoef : releaseCoef);

            lastLin = rangeFloorDb >= 0.0f ? 1.0f : dbToLin (gainDb);

            for (int ch = 0; ch < numChannels; ++ch)
                channels[ch][i] *= lastLin;
        }

        gain.store (lastLin, std::memory_order_relaxed);
    }

    // Last applied gain, 0..1 (safe to read from the UI thread).
    float getGain() const { return gain.load (std::memory_order_relaxed); }

private:
    static float sane (float v, float def, float lo, float hi)
    {
        if (! std::isfinite (v)) v = def;
        return clampT (v, lo, hi);
    }

    double fs = 0.0;
    NoiseGateParams params;

    float openThr = 0.0018f, closeThr = 0.0013f;
    float rangeFloorDb = -60.0f;
    float detRelease = 0.998f, attackCoef = 0.05f, releaseCoef = 0.0005f;
    int   holdSamples = 960, hold = 0;

    float env = 0.0f, gainDb = -60.0f;
    bool  isOpen = false;
    std::atomic<float> gain { 1.0f };
};

} // namespace chaospedals
