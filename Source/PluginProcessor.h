#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include "Parameters.h"
#include "dsp/Dsp.h"

//==============================================================================
// Signal chain:  Input gain -> Octaver -> Overdrive (4x oversampled) -> Chaos -> Output gain
class ChaosPedalsProcessor : public juce::AudioProcessor
{
public:
    ChaosPedalsProcessor();
    ~ChaosPedalsProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;   // keep the double-precision overload visible

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

private:
    static constexpr int kMaxChannels = 2;
    static constexpr int kOversamplingFactor = 4;   // 2^2

    struct Raw
    {
        std::atomic<float> *inGain, *outGain;
        std::atomic<float> *octOn, *octDry, *octDown1, *octDown2, *octUp, *octTone, *octTrack;
        std::atomic<float> *tsOn, *tsDrive, *tsTone, *tsLevel, *tsLowCut, *tsHump, *tsMidGain, *tsMidFreq, *tsHighCut;
        std::atomic<float> *chOn, *chIntensity, *chChaos, *chCrush, *chGlitch, *chNoise, *chStability, *chMix;
    } raw {};

    chaospedals::Octaver      octaver[kMaxChannels];
    chaospedals::Tubescreamer overdrive[kMaxChannels];
    chaospedals::Chaos        chaos[kMaxChannels];

    juce::dsp::Oversampling<float> oversampling;

    double sampleRate = 44100.0;
    int    maxBlockSize = 512;
    float  lastInGain = 1.0f, lastOutGain = 1.0f;
    bool   wasOctOn = false, wasTsOn = false, wasChOn = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChaosPedalsProcessor)
};
