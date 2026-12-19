#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace chaospedals;

//==============================================================================
ChaosPedalsProcessor::ChaosPedalsProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", params::createLayout()),
      oversampling (kMaxChannels, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false)
{
    auto get = [this] (const char* id) { return apvts.getRawParameterValue (id); };

    raw.inGain = get (ids::inGain);   raw.outGain = get (ids::outGain);

    raw.octOn = get (ids::octOn);     raw.octDry = get (ids::octDry);     raw.octDown1 = get (ids::octDown1);
    raw.octDown2 = get (ids::octDown2); raw.octUp = get (ids::octUp);     raw.octTone = get (ids::octTone);
    raw.octTrack = get (ids::octTrack);

    raw.tsOn = get (ids::tsOn);       raw.tsDrive = get (ids::tsDrive);   raw.tsTone = get (ids::tsTone);
    raw.tsLevel = get (ids::tsLevel); raw.tsLowCut = get (ids::tsLowCut); raw.tsHump = get (ids::tsHump);
    raw.tsMidGain = get (ids::tsMidGain); raw.tsMidFreq = get (ids::tsMidFreq); raw.tsHighCut = get (ids::tsHighCut);

    raw.chOn = get (ids::chOn);       raw.chIntensity = get (ids::chIntensity); raw.chChaos = get (ids::chChaos);
    raw.chCrush = get (ids::chCrush); raw.chGlitch = get (ids::chGlitch); raw.chNoise = get (ids::chNoise);
    raw.chStability = get (ids::chStability); raw.chMix = get (ids::chMix);
}

//==============================================================================
bool ChaosPedalsProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in  = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();

    const bool inOk  = in  == juce::AudioChannelSet::mono() || in  == juce::AudioChannelSet::stereo();
    const bool outOk = out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();

    // mono -> mono, mono -> stereo and stereo -> stereo (guitar tracks in Logic are usually mono -> stereo)
    return inOk && outOk && ! (in == juce::AudioChannelSet::stereo() && out == juce::AudioChannelSet::mono());
}

void ChaosPedalsProcessor::prepareToPlay (double newSampleRate, int samplesPerBlock)
{
    sampleRate   = newSampleRate;
    maxBlockSize = juce::jmax (1, samplesPerBlock);

    for (int ch = 0; ch < kMaxChannels; ++ch)
    {
        octaver[ch].prepare (sampleRate);
        overdrive[ch].prepare (sampleRate * kOversamplingFactor);
        chaos[ch].prepare (sampleRate, 0xC0FFEEu + 7919u * (uint32_t) ch);
    }

    oversampling.initProcessing ((size_t) maxBlockSize);
    oversampling.reset();
    setLatencySamples (juce::roundToInt (oversampling.getLatencyInSamples()));

    lastInGain  = dbToLin (raw.inGain->load());
    lastOutGain = dbToLin (raw.outGain->load());
    wasOctOn = wasTsOn = wasChOn = false;
}

//==============================================================================
void ChaosPedalsProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numIn  = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();
    const int n      = buffer.getNumSamples();

    // mono guitar into a stereo track: feed both channels from the input
    if (numIn == 1 && numOut >= 2)
        buffer.copyFrom (1, 0, buffer, 0, 0, n);

    for (int ch = numIn; ch < numOut; ++ch)
        if (! (numIn == 1 && ch == 1))
            buffer.clear (ch, 0, n);

    const int numCh = juce::jmin (buffer.getNumChannels(), kMaxChannels);

    // --- input gain ------------------------------------------------------------
    const float inGain = dbToLin (raw.inGain->load());
    if (std::abs (inGain - 1.0f) > 1.0e-4f || std::abs (lastInGain - 1.0f) > 1.0e-4f)
        buffer.applyGainRamp (0, n, lastInGain, inGain);
    lastInGain = inGain;

    // --- octaver ---------------------------------------------------------------
    const bool octOn = raw.octOn->load() > 0.5f;
    if (octOn)
    {
        if (! wasOctOn)
            for (auto& o : octaver) o.reset();

        OctaverParams p;
        p.dry = raw.octDry->load();     p.down1 = raw.octDown1->load(); p.down2 = raw.octDown2->load();
        p.up = raw.octUp->load();       p.toneHz = raw.octTone->load(); p.trackHz = raw.octTrack->load();

        for (int ch = 0; ch < numCh; ++ch)
        {
            octaver[ch].setParams (p);
            auto* d = buffer.getWritePointer (ch);
            for (int i = 0; i < n; ++i) d[i] = octaver[ch].process (d[i]);
        }
    }
    wasOctOn = octOn;

    // --- overdrive (oversampled) -----------------------------------------------
    const bool tsOn = raw.tsOn->load() > 0.5f;
    if (tsOn)
    {
        if (! wasTsOn)
        {
            for (auto& o : overdrive) o.reset();
            oversampling.reset();
        }

        TubescreamerParams p;
        p.drive = raw.tsDrive->load();      p.tone = raw.tsTone->load();        p.levelDb = raw.tsLevel->load();
        p.lowCutHz = raw.tsLowCut->load();  p.humpHz = raw.tsHump->load();      p.midGainDb = raw.tsMidGain->load();
        p.midFreqHz = raw.tsMidFreq->load(); p.highCutHz = raw.tsHighCut->load();
        for (int ch = 0; ch < numCh; ++ch) overdrive[ch].setParams (p);

        juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), (size_t) numCh, (size_t) n);

        for (size_t start = 0; start < (size_t) n; start += (size_t) maxBlockSize)
        {
            auto sub = block.getSubBlock (start, juce::jmin ((size_t) maxBlockSize, (size_t) n - start));
            auto up  = oversampling.processSamplesUp (sub);

            for (int ch = 0; ch < numCh; ++ch)
            {
                auto* d = up.getChannelPointer ((size_t) ch);
                for (size_t i = 0; i < up.getNumSamples(); ++i)
                    d[i] = overdrive[ch].process (d[i]);
            }

            oversampling.processSamplesDown (sub);
        }
    }
    wasTsOn = tsOn;

    // --- chaos -----------------------------------------------------------------
    const bool chOn = raw.chOn->load() > 0.5f;
    if (chOn)
    {
        if (! wasChOn)
            for (auto& c : chaos) c.reset();

        ChaosParams p;
        p.intensity = raw.chIntensity->load(); p.chaos = raw.chChaos->load(); p.crush = raw.chCrush->load();
        p.glitch = raw.chGlitch->load();       p.noise = raw.chNoise->load(); p.stability = raw.chStability->load();
        p.mix = raw.chMix->load();

        for (int ch = 0; ch < numCh; ++ch)
        {
            chaos[ch].setParams (p);
            auto* d = buffer.getWritePointer (ch);
            for (int i = 0; i < n; ++i) d[i] = chaos[ch].process (d[i]);
        }
    }
    wasChOn = chOn;

    // --- output gain -----------------------------------------------------------
    const float outGain = dbToLin (raw.outGain->load());
    if (std::abs (outGain - 1.0f) > 1.0e-4f || std::abs (lastOutGain - 1.0f) > 1.0e-4f)
        buffer.applyGainRamp (0, n, lastOutGain, outGain);
    lastOutGain = outGain;
}

//==============================================================================
juce::AudioProcessorEditor* ChaosPedalsProcessor::createEditor()
{
    return new ChaosPedalsEditor (*this);
}

void ChaosPedalsProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void ChaosPedalsProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ChaosPedalsProcessor();
}
