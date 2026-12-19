#include "PluginEditor.h"

namespace
{
    const juce::Colour kOctaverColour   { 0xffe8a838 };   // amber
    const juce::Colour kOverdriveColour { 0xff56c96b };   // green
    const juce::Colour kChaosColour     { 0xffec4a62 };   // red
    const juce::Colour kNeutral         { 0xff8a8af0 };
}

ChaosPedalsEditor::ChaosPedalsEditor (ChaosPedalsProcessor& p)
    : AudioProcessorEditor (&p),
      octaver   (p.apvts, "OCTAVER",   "octave down / up",              ids::octOn, kOctaverColour),
      overdrive (p.apvts, "OVERDRIVE", "tube screamer style, pre-EQ",   ids::tsOn,  kOverdriveColour),
      chaos     (p.apvts, "CHAOS",     "noise / glitch / instability",  ids::chOn,  kChaosColour),
      inKnob    (p.apvts, ids::inGain,  "Input",  kNeutral),
      outKnob   (p.apvts, ids::outGain, "Output", kNeutral)
{
    setLookAndFeel (&laf);

    octaver.addSection ("LEVELS", 2, { { ids::octDry, "Dry" }, { ids::octDown1, "-1 Oct" },
                                        { ids::octDown2, "-2 Oct" }, { ids::octUp, "+1 Oct" } });
    octaver.addSection ("FILTER", 2, { { ids::octTone, "Tone" }, { ids::octTrack, "Track" } });

    overdrive.addSection ("TONE",   3, { { ids::tsDrive, "Drive" }, { ids::tsTone, "Tone" }, { ids::tsLevel, "Level" } });
    overdrive.addSection ("PRE-EQ", 3, { { ids::tsLowCut, "Low Cut" }, { ids::tsHump, "Hump" }, { ids::tsMidGain, "Mid Gain" },
                                          { ids::tsMidFreq, "Mid Freq" }, { ids::tsHighCut, "High Cut" } });

    chaos.addSection ("DESTRUCTION", 3, { { ids::chIntensity, "Intensity" }, { ids::chChaos, "Chaos" }, { ids::chStability, "Stability" } });
    chaos.addSection ("TEXTURES",    3, { { ids::chCrush, "Crush" }, { ids::chGlitch, "Glitch" }, { ids::chNoise, "Noise" } });
    chaos.addSection ("BLEND",       3, { { ids::chMix, "Mix" } });

    addAndMakeVisible (octaver);
    addAndMakeVisible (overdrive);
    addAndMakeVisible (chaos);
    addAndMakeVisible (inKnob);
    addAndMakeVisible (outKnob);

    setSize (1040, 656);
}

ChaosPedalsEditor::~ChaosPedalsEditor()
{
    setLookAndFeel (nullptr);
}

void ChaosPedalsEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff0f0f13));

    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (30.0f, juce::Font::bold));
    g.drawText ("CHAOS PEDALS", 24, 16, 400, 40, juce::Justification::centredLeft);

    g.setColour (juce::Colour (0xff8c8c99));
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ("signal path:  octaver  >  overdrive  >  chaos", 26, 54, 500, 20, juce::Justification::centredLeft);
}

void ChaosPedalsEditor::resized()
{
    auto r = getLocalBounds().reduced (12);

    auto header = r.removeFromTop (108);
    outKnob.setBounds (header.removeFromRight (100));
    inKnob.setBounds  (header.removeFromRight (100));

    const int gap = 12;
    const int w = (r.getWidth() - 2 * gap) / 3;
    octaver.setBounds   (r.removeFromLeft (w));   r.removeFromLeft (gap);
    overdrive.setBounds (r.removeFromLeft (w));   r.removeFromLeft (gap);
    chaos.setBounds     (r);
}
