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

    // noise gate
    inline constexpr const char* gateOn      = "gate_on";
    inline constexpr const char* gateThresh  = "gate_thresh";
    inline constexpr const char* gateRelease = "gate_release";
    inline constexpr const char* gateRange   = "gate_range";

    // octaver
    inline constexpr const char* octOn    = "oct_on";
    inline constexpr const char* octDry   = "oct_dry";
    inline constexpr const char* octDown1 = "oct_down1";
    inline constexpr const char* octDown2 = "oct_down2";
    inline constexpr const char* octUp    = "oct_up";
    inline constexpr const char* octTone  = "oct_tone";
    inline constexpr const char* octTrack = "oct_track";
    inline constexpr const char* octGrit  = "oct_grit";
    inline constexpr const char* octFizz  = "oct_fizz";

    // overdrive (Tube Screamer style)
    inline constexpr const char* tsOn        = "ts_on";
    inline constexpr const char* tsDrive     = "ts_drive";
    inline constexpr const char* tsTone      = "ts_tone";
    inline constexpr const char* tsLevel     = "ts_level";
    inline constexpr const char* tsMix       = "ts_mix";
    inline constexpr const char* tsLowCut    = "ts_lowcut";
    inline constexpr const char* tsHump      = "ts_hump";
    inline constexpr const char* tsHumpLevel = "ts_humplevel";
    inline constexpr const char* tsMidGain   = "ts_midgain";
    inline constexpr const char* tsMidFreq   = "ts_midfreq";
    inline constexpr const char* tsHighCut   = "ts_highcut";

    // fuzz (style: 0 Swollen Pickle, 1 Cathedral, 2 HM-2, 3 Big Boy)
    inline constexpr const char* fzOn     = "fz_on";
    inline constexpr const char* fzStyle  = "fz_style";
    inline constexpr const char* fzLevel  = "fz_level";
    inline constexpr const char* fzTone   = "fz_tone";
    inline constexpr const char* fzDist   = "fz_dist";
    inline constexpr const char* fzCrunch = "fz_crunch";   // Swollen Pickle
    inline constexpr const char* fzScoop  = "fz_scoop";    // Swollen Pickle
    inline constexpr const char* fzGlare  = "fz_glare";    // Cathedral
    inline constexpr const char* fzBlend  = "fz_blend";    // Cathedral
    inline constexpr const char* fzVoice  = "fz_voice";    // Cathedral: 0 Upper Mid, 1 Glare OD, 2 Lower Mid
    inline constexpr const char* fzLow    = "fz_low";      // HM-2
    inline constexpr const char* fzHigh   = "fz_high";     // HM-2
    inline constexpr const char* fzCustom = "fz_custom";   // HM-2 (HM-2W Custom mode)
    inline constexpr const char* fzBass   = "fz_bass";     // Big Boy
    inline constexpr const char* fzSquash = "fz_squash";   // Big Boy

    // preamp
    inline constexpr const char* preOn    = "pre_on";
    inline constexpr const char* preMode  = "pre_mode";
    inline constexpr const char* preDrive = "pre_drive";
    inline constexpr const char* preTone  = "pre_tone";
    inline constexpr const char* preLevel = "pre_level";
    inline constexpr const char* preMix   = "pre_mix";

    // chaos
    inline constexpr const char* chOn        = "ch_on";
    inline constexpr const char* chIntensity = "ch_intensity";
    inline constexpr const char* chChaos     = "ch_chaos";
    inline constexpr const char* chCrush     = "ch_crush";
    inline constexpr const char* chGlitch    = "ch_glitch";
    inline constexpr const char* chNoise     = "ch_noise";
    inline constexpr const char* chStability = "ch_stability";
    inline constexpr const char* chMix       = "ch_mix";
    inline constexpr const char* chPanic     = "ch_panic";
    inline constexpr const char* chSpeed     = "ch_speed";
    inline constexpr const char* chRise      = "ch_rise";
    inline constexpr const char* chShift1    = "ch_shift1";   // +1 octave (latching in the plugin)
    inline constexpr const char* chShift2    = "ch_shift2";   // +2 octaves
}

//==============================================================================
namespace params
{
    enum class Unit { Percent, Decibel, Hertz, Milliseconds, Seconds };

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

            case Unit::Milliseconds:
                attr = attr.withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)) + " ms"; })
                           .withValueFromStringFunction ([] (const String& t) { return t.getFloatValue(); });
                break;

            case Unit::Seconds:   // the value is 0..1, displayed as 0..1.5 s (Chaos "Rise")
                attr = attr.withStringFromValueFunction ([] (float v, int) { return String (v * 1.5f, 2) + " s"; })
                           .withValueFromStringFunction ([] (const String& t) { return t.getFloatValue() / 1.5f; });
                break;
        }

        return std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, defaultValue, attr);
    }

    inline std::unique_ptr<juce::AudioParameterBool> makeBool (const char* id, const juce::String& name, bool def)
    {
        return std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, def);
    }

    inline std::unique_ptr<juce::AudioParameterChoice> makeChoice (const char* id, const juce::String& name,
                                                                   const juce::StringArray& choices, int def)
    {
        return std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, choices, def);
    }

    inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
    {
        using juce::NormalisableRange;
        const NormalisableRange<float> unit01 (0.0f, 1.0f, 0.0f);

        juce::AudioProcessorValueTreeState::ParameterLayout layout;

        // --- global -------------------------------------------------------------
        layout.add (makeFloat (ids::inGain,  "Input",  { -12.0f, 24.0f, 0.1f }, 0.0f, Unit::Decibel));
        layout.add (makeFloat (ids::outGain, "Output", { -24.0f, 12.0f, 0.1f }, 0.0f, Unit::Decibel));

        // --- noise gate ---------------------------------------------------------
        layout.add (makeBool  (ids::gateOn,      "Gate On", false));
        layout.add (makeFloat (ids::gateThresh,  "Gate Threshold", { -80.0f, -20.0f, 0.1f }, -55.0f, Unit::Decibel));
        layout.add (makeFloat (ids::gateRelease, "Gate Release",   logRange (10.0f, 1000.0f), 120.0f, Unit::Milliseconds));
        layout.add (makeFloat (ids::gateRange,   "Gate Range",     { -80.0f, 0.0f, 0.1f },    -60.0f, Unit::Decibel));

        // --- octaver ------------------------------------------------------------
        layout.add (makeBool  (ids::octOn,    "Octaver On", false));
        layout.add (makeFloat (ids::octDry,   "Octaver Dry",    unit01, 0.75f, Unit::Percent));
        layout.add (makeFloat (ids::octDown1, "Octaver -1 Oct", unit01, 0.55f, Unit::Percent));
        layout.add (makeFloat (ids::octDown2, "Octaver -2 Oct", unit01, 0.0f, Unit::Percent));
        layout.add (makeFloat (ids::octUp,    "Octaver +1 Oct", unit01, 0.0f, Unit::Percent));
        layout.add (makeFloat (ids::octTone,  "Octaver Tone",   logRange (200.0f, 8000.0f), 650.0f, Unit::Hertz));
        layout.add (makeFloat (ids::octTrack, "Octaver Track",  logRange (120.0f, 1000.0f), 400.0f,  Unit::Hertz));
        layout.add (makeFloat (ids::octGrit,  "Octaver Grit",   unit01, 0.25f, Unit::Percent));
        layout.add (makeFloat (ids::octFizz,  "Octaver Fizz",   unit01, 0.05f, Unit::Percent));

        // --- overdrive ----------------------------------------------------------
        layout.add (makeBool  (ids::tsOn,        "Overdrive On", true));
        layout.add (makeFloat (ids::tsDrive,     "Overdrive Drive",      unit01, 0.5f, Unit::Percent));
        layout.add (makeFloat (ids::tsTone,      "Overdrive Tone",       unit01, 0.5f, Unit::Percent));
        layout.add (makeFloat (ids::tsLevel,     "Overdrive Level",      { -24.0f, 12.0f, 0.1f }, 0.0f, Unit::Decibel));
        layout.add (makeFloat (ids::tsMix,       "Overdrive Mix",        unit01, 1.0f, Unit::Percent));
        layout.add (makeFloat (ids::tsLowCut,    "Overdrive Low Cut",    logRange (20.0f, 600.0f),     40.0f,    Unit::Hertz));
        layout.add (makeFloat (ids::tsHump,      "Overdrive Hump",       logRange (150.0f, 2500.0f),   720.0f,   Unit::Hertz));
        layout.add (makeFloat (ids::tsHumpLevel, "Overdrive Hump Level", { -12.0f, 12.0f, 0.1f },      0.0f,     Unit::Decibel));
        layout.add (makeFloat (ids::tsMidGain,   "Overdrive Mid Gain",   { -12.0f, 12.0f, 0.1f },      0.0f,     Unit::Decibel));
        layout.add (makeFloat (ids::tsMidFreq,   "Overdrive Mid Freq",   logRange (300.0f, 3000.0f),   1000.0f,  Unit::Hertz));
        layout.add (makeFloat (ids::tsHighCut,   "Overdrive High Cut",   logRange (2000.0f, 16000.0f), 12000.0f, Unit::Hertz));

        // --- fuzz ---------------------------------------------------------------
        layout.add (makeBool   (ids::fzOn,     "Fuzz On", false));
        layout.add (makeChoice (ids::fzStyle,  "Fuzz Style", { "Swollen Pickle", "Cathedral", "HM-2", "Big Boy" }, 0));
        layout.add (makeFloat  (ids::fzLevel,  "Fuzz Level",      unit01, 0.5f, Unit::Percent));
        layout.add (makeFloat  (ids::fzTone,   "Fuzz Tone",       unit01, 0.5f, Unit::Percent));
        layout.add (makeFloat  (ids::fzDist,   "Fuzz Distortion", unit01, 0.5f, Unit::Percent));
        layout.add (makeFloat  (ids::fzCrunch, "Fuzz Crunch",     unit01, 0.5f, Unit::Percent));
        layout.add (makeFloat  (ids::fzScoop,  "Fuzz Scoop",      unit01, 0.0f, Unit::Percent));
        layout.add (makeFloat  (ids::fzGlare,  "Fuzz Glare",      unit01, 0.0f, Unit::Percent));
        layout.add (makeFloat  (ids::fzBlend,  "Fuzz Blend",      unit01, 0.0f, Unit::Percent));
        layout.add (makeChoice (ids::fzVoice,  "Fuzz Voice", { "Upper Mid", "Glare OD", "Lower Mid" }, 0));
        layout.add (makeFloat  (ids::fzLow,    "Fuzz Low",        unit01, 0.5f, Unit::Percent));
        layout.add (makeFloat  (ids::fzHigh,   "Fuzz High",       unit01, 0.5f, Unit::Percent));
        layout.add (makeBool   (ids::fzCustom, "Fuzz Custom Mode", false));
        layout.add (makeFloat  (ids::fzBass,   "Fuzz Bass",       unit01, 0.5f, Unit::Percent));
        layout.add (makeFloat  (ids::fzSquash, "Fuzz Squash",     unit01, 0.5f, Unit::Percent));

        // --- preamp -------------------------------------------------------------
        layout.add (makeBool   (ids::preOn,    "Preamp On", false));
        layout.add (makeChoice (ids::preMode,  "Preamp Mode", { "1 Clean", "2 Warm", "3 Crunch", "4 Cranked" }, 0));
        layout.add (makeFloat  (ids::preDrive, "Preamp Drive", unit01, 0.5f, Unit::Percent));
        layout.add (makeFloat  (ids::preTone,  "Preamp Tone",  unit01, 0.5f, Unit::Percent));
        layout.add (makeFloat  (ids::preLevel, "Preamp Level", unit01, 0.5f, Unit::Percent));
        layout.add (makeFloat  (ids::preMix,   "Preamp Mix",   unit01, 1.0f, Unit::Percent));

        // --- chaos --------------------------------------------------------------
        layout.add (makeBool  (ids::chOn,        "Chaos On", false));
        layout.add (makeFloat (ids::chIntensity, "Chaos Intensity", unit01, 0.5f,  Unit::Percent));
        layout.add (makeFloat (ids::chChaos,     "Chaos Chaos",     unit01, 0.5f,  Unit::Percent));
        layout.add (makeFloat (ids::chCrush,     "Chaos Crush",     unit01, 0.3f,  Unit::Percent));
        layout.add (makeFloat (ids::chGlitch,    "Chaos Glitch",    unit01, 0.3f,  Unit::Percent));
        layout.add (makeFloat (ids::chNoise,     "Chaos Noise",     unit01, 0.15f, Unit::Percent));
        layout.add (makeFloat (ids::chStability, "Chaos Stability", unit01, 0.5f,  Unit::Percent));
        layout.add (makeFloat (ids::chMix,       "Chaos Mix",       unit01, 1.0f,  Unit::Percent));
        layout.add (makeFloat (ids::chPanic,     "Chaos Panic",     unit01, 0.0f,  Unit::Percent));
        layout.add (makeFloat (ids::chSpeed,     "Chaos Speed",     unit01, 0.0f,  Unit::Percent));
        layout.add (makeFloat (ids::chRise,      "Chaos Rise",      unit01, 0.3f,  Unit::Seconds));
        layout.add (makeBool  (ids::chShift1,    "Chaos +1 Octave", false));
        layout.add (makeBool  (ids::chShift2,    "Chaos +2 Octaves", false));

        return layout;
    }
}
