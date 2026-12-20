#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include "Modules.h"
#include "Parameters.h"
#include "dsp/Dsp.h"

//==============================================================================
// Signal chain:  Input gain -> [six pedals in the user's chosen order] -> Output gain
// The pedals are Gate, Octaver, Overdrive, Fuzz, Chaos and Preamp (see Modules.h).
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

    //==========================================================================
    // --- API for the editor ---------------------------------------------------
    // The pedal order is stored in apvts.state as the string property "chainOrder"
    // (e.g. "0,1,2,3,4,5"). The editor can listen to apvts.state (juce::ValueTree::Listener) to
    // be told when it changes, including when a session is loaded.
    static inline const juce::Identifier chainOrderProperty { "chainOrder" };

    modules::Order getChainOrder() const;                 // any thread
    void setChainOrder (const modules::Order& newOrder);  // message thread. Ignores invalid orders.

    // Peak levels since the last call (linear, 0..1+). The editor polls these from a timer and applies its own decay.
    float takeInputPeak()  { return inPeak.exchange (0.0f); }
    float takeOutputPeak() { return outPeak.exchange (0.0f); }

    // 1 = gate open, 0 = fully closed (for an LED). Meaningful while the gate is on.
    float getGateGain() const { return gateGainForUi.load(); }

    juce::AudioProcessorValueTreeState apvts;

private:
    static constexpr int kMaxChannels = 2;
    static constexpr int kOversamplingFactor = 4;   // 2^2

    struct Raw
    {
        std::atomic<float> *inGain, *outGain;
        std::atomic<float> *gateOn, *gateThresh, *gateRelease, *gateRange;
        std::atomic<float> *octOn, *octDry, *octDown1, *octDown2, *octUp, *octTone, *octTrack, *octGrit, *octFizz;
        std::atomic<float> *tsOn, *tsDrive, *tsTone, *tsLevel, *tsMix, *tsLowCut, *tsHump, *tsHumpLevel, *tsMidGain, *tsMidFreq, *tsHighCut;
        std::atomic<float> *fzOn, *fzStyle, *fzLevel, *fzTone, *fzDist, *fzCrunch, *fzScoop, *fzGlare, *fzBlend, *fzVoice, *fzLow, *fzHigh, *fzCustom, *fzBass, *fzSquash;
        std::atomic<float> *preOn, *preMode, *preDrive, *preTone, *preLevel, *preMix;
        std::atomic<float> *chOn, *chIntensity, *chChaos, *chCrush, *chGlitch, *chNoise, *chStability, *chMix, *chPanic, *chSpeed, *chRise, *chShift1, *chShift2;
    } raw {};

    void runModule (int module, juce::AudioBuffer<float>& buffer, int numCh, int n);
    void processGate    (juce::AudioBuffer<float>&, int numCh, int n);
    void processOctaver (juce::AudioBuffer<float>&, int numCh, int n);
    void processOverdrive (juce::AudioBuffer<float>&, int numCh, int n);
    void processFuzz    (juce::AudioBuffer<float>&, int numCh, int n);
    void processChaos   (juce::AudioBuffer<float>&, int numCh, int n);
    void processPreamp  (juce::AudioBuffer<float>&, int numCh, int n);

    // DSP
    chaospedals::NoiseGate    gate;
    chaospedals::Octaver      octaver[kMaxChannels];
    chaospedals::Tubescreamer overdrive[kMaxChannels];
    chaospedals::Fuzz         fuzz[kMaxChannels];
    chaospedals::Chaos        chaos[kMaxChannels];
    chaospedals::Preamp       preamp[kMaxChannels];

    juce::dsp::Oversampling<float> overdriveOversampling, fuzzOversampling, preampOversampling;

    // state shared with the editor
    std::array<std::atomic<int>, modules::Count> chainOrder;
    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f }, gateGainForUi { 1.0f };

    double sampleRate = 44100.0;
    int    maxBlockSize = 512;
    float  lastInGain = 1.0f, lastOutGain = 1.0f;
    std::array<bool, modules::Count> wasOn {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChaosPedalsProcessor)
};
