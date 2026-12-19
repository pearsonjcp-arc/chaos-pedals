#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

//==============================================================================
// Parameter IDs. Keep these stable: they are what the host stores in sessions
// and what automation lanes in Logic refer to.
namespace ids
{
    // global
    inline constexpr const char* inGain   = "in_gain";
    inline constexpr const char* outGain  = "out_gain";

    // octaver
    inline constexpr const char* octOn    = "oct_on";
    inline constexpr const char* octDry   = "oct_dry";
    inline constexpr const char* octDown1 = "oct_down1";
    inline constexpr const char* octDown2 = "oct_down2";
    inline constexpr const char* octUp    = "oct_up";
    inline constexpr const char* octTone  = "oct_tone";
    inline constexpr const char* octTrack = "oct_track";

    // overdrive (Tube Screamer style)
    inline constexpr const char* tsOn      = "ts_on";
    inline constexpr const char* tsDrive   = "ts_drive";
    inline constexpr const char* tsTone    = "ts_tone";
    inline constexpr const char* tsLevel   = "ts_level";
    inline constexpr const char* tsLowCut  = "ts_lowcut";
    inline constexpr const char* tsHump    = "ts_hump";
    inline constexpr const char* tsMidGain = "ts_midgain";
    inline constexpr const char* tsMidFreq = "ts_midfreq";
    inline constexpr const char* tsHighCut = "ts_highcut";

    // chaos
    inline constexpr const char* chOn        = "ch_on";
    inline constexpr const char* chIntensity = "ch_intensity";
    inline constexpr const char* chChaos     = "ch_chaos";
    inline constexpr const char* chCrush     = "ch_crush";
    inline constexpr const char* chGlitch    = "ch_glitch";
    inline constexpr const char* chNoise     = "ch_noise";
    inline constexpr const char* chStability = "ch_stability";
    inline constexpr const char* chMix       = "ch_mix";
}

//==============================================================================
namespace params
{
    enum class Unit { Percent, Decibel, Hertz };

    inline juce::NormalisableRange<float> logRange (float lo, float hi)
    {
        return { lo, hi,
                 [] (float s, float e, float p) { return s * std::pow (e / s, p); },
                 [] (float s, float e, float v) { return std::log (v / s) / std::log (e / s); },
                 [] (float s, float e, float v) { return juce::jlimit (s, e, v); } };
    }

    inline std::unique_ptr<juce::AudioParameterFloat> makeFloat (const char* id, const juce::String& name,
                                                                 juce::NormalisableRange<float> range,
                                                                 float defaultValue, Unit unit)
    {
        using namespace juce;

        AudioParameterFloatAttributes attr;

        switch (unit)
        {
            case Unit::Percent:
                attr = attr.withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 100.0f)) + " %"; })
                           .withValueFromStringFunction ([] (const String& t) { return t.getFloatValue() * 0.01f; });
                break;

            case Unit::Decibel:
                attr = attr.withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dB"; })
                           .withValueFromStringFunction ([] (const String& t) { return t.getFloatValue(); });
                break;

            case Unit::Hertz:
                attr = attr.withStringFromValueFunction ([] (float v, int)
                                                         {
                                                             return v >= 1000.0f ? String (v / 1000.0f, 2) + " kHz"
                                                                                 : String (roundToInt (v)) + " Hz";
                                                         })
                           .withValueFromStringFunction ([] (const String& t)
                                                         {
                                                             const float v = t.getFloatValue();
                                                             return t.containsIgnoreCase ("k") ? v * 1000.0f : v;
                                                         });
                break;
        }

        return std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, defaultValue, attr);
    }

    inline std::unique_ptr<juce::AudioParameterBool> makeBool (const char* id, const juce::String& name, bool def)
    {
        return std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, def);
    }

    inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
    {
        using juce::NormalisableRange;
        const NormalisableRange<float> unit01 (0.0f, 1.0f, 0.0f);

        juce::AudioProcessorValueTreeState::ParameterLayout layout;

        // --- global -------------------------------------------------------------
        layout.add (makeFloat (ids::inGain,  "Input",  { -12.0f, 24.0f, 0.1f }, 0.0f, Unit::Decibel));
        layout.add (makeFloat (ids::outGain, "Output", { -24.0f, 12.0f, 0.1f }, 0.0f, Unit::Decibel));

        // --- octaver ------------------------------------------------------------
        layout.add (makeBool  (ids::octOn,    "Octaver On", false));
        layout.add (makeFloat (ids::octDry,   "Octaver Dry",    unit01, 1.0f, Unit::Percent));
        layout.add (makeFloat (ids::octDown1, "Octaver -1 Oct", unit01, 0.7f, Unit::Percent));
        layout.add (makeFloat (ids::octDown2, "Octaver -2 Oct", unit01, 0.0f, Unit::Percent));
        layout.add (makeFloat (ids::octUp,    "Octaver +1 Oct", unit01, 0.0f, Unit::Percent));
        layout.add (makeFloat (ids::octTone,  "Octaver Tone",   logRange (300.0f, 8000.0f), 2000.0f, Unit::Hertz));
        layout.add (makeFloat (ids::octTrack, "Octaver Track",  logRange (120.0f, 1000.0f), 400.0f,  Unit::Hertz));

        // --- overdrive ----------------------------------------------------------
        layout.add (makeBool  (ids::tsOn,      "Overdrive On", true));
        layout.add (makeFloat (ids::tsDrive,   "Overdrive Drive",    unit01, 0.5f, Unit::Percent));
        layout.add (makeFloat (ids::tsTone,    "Overdrive Tone",     unit01, 0.5f, Unit::Percent));
        layout.add (makeFloat (ids::tsLevel,   "Overdrive Level",    { -24.0f, 12.0f, 0.1f }, 0.0f, Unit::Decibel));
        layout.add (makeFloat (ids::tsLowCut,  "Overdrive Low Cut",  logRange (20.0f, 600.0f),    40.0f,    Unit::Hertz));
        layout.add (makeFloat (ids::tsHump,    "Overdrive Hump",     logRange (150.0f, 2500.0f),  720.0f,   Unit::Hertz));
        layout.add (makeFloat (ids::tsMidGain, "Overdrive Mid Gain", { -12.0f, 12.0f, 0.1f },     0.0f,     Unit::Decibel));
        layout.add (makeFloat (ids::tsMidFreq, "Overdrive Mid Freq", logRange (300.0f, 3000.0f),  1000.0f,  Unit::Hertz));
        layout.add (makeFloat (ids::tsHighCut, "Overdrive High Cut", logRange (2000.0f, 16000.0f), 12000.0f, Unit::Hertz));

        // --- chaos --------------------------------------------------------------
        layout.add (makeBool  (ids::chOn,        "Chaos On", false));
        layout.add (makeFloat (ids::chIntensity, "Chaos Intensity", unit01, 0.5f, Unit::Percent));
        layout.add (makeFloat (ids::chChaos,     "Chaos Chaos",     unit01, 0.5f, Unit::Percent));
        layout.add (makeFloat (ids::chCrush,     "Chaos Crush",     unit01, 0.3f, Unit::Percent));
        layout.add (makeFloat (ids::chGlitch,    "Chaos Glitch",    unit01, 0.3f, Unit::Percent));
        layout.add (makeFloat (ids::chNoise,     "Chaos Noise",     unit01, 0.2f, Unit::Percent));
        layout.add (makeFloat (ids::chStability, "Chaos Stability", unit01, 0.5f, Unit::Percent));
        layout.add (makeFloat (ids::chMix,       "Chaos Mix",       unit01, 1.0f, Unit::Percent));

        return layout;
    }
}
