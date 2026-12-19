#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"
#include "ui/ChainStrip.h"
#include "ui/PedalPages.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

//==============================================================================
// Layout: header (title, input / output knobs with meters), the signal chain strip (drag the tiles
// to reorder pedals, click one to select it, click its LED to bypass it) and one big panel for the
// selected pedal.
class ChaosPedalsEditor : public juce::AudioProcessorEditor,
                          private juce::Timer,
                          private juce::ValueTree::Listener
{
public:
    explicit ChaosPedalsEditor (ChaosPedalsProcessor&);
    ~ChaosPedalsEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Show the panel of a pedal (modules::Module). 'animate' fades it in.
    void selectModule (int module, bool animate = true);
    int  getSelectedModule() const { return selected; }

    ChainStrip& getChainStrip() { return strip; }

private:
    void timerCallback() override;
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void syncOrderFromProcessor (bool snap);

    ChaosPedalsProcessor& proc;

    PedalLookAndFeel laf;   // declared first so it outlives every child component

    Knob inKnob, outKnob;
    LevelMeter inMeter, outMeter;
    ChainStrip strip;

    std::array<std::unique_ptr<PedalPage>, modules::Count> pages;
    GatePage* gatePage = nullptr;
    FuzzPage* fuzzPage = nullptr;

    int selected = modules::Overdrive;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChaosPedalsEditor)
};
