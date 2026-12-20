#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace chaospedals;

//==============================================================================
ChaosPedalsProcessor::ChaosPedalsProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", params::createLayout()),
      overdriveOversampling (kMaxChannels, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false),
      fuzzOversampling      (kMaxChannels, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false),
      preampOversampling    (kMaxChannels, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false)
{
    auto get = [this] (const char* id) { return apvts.getRawParameterValue (id); };

    raw.inGain = get (ids::inGain);   raw.outGain = get (ids::outGain);

    raw.gateOn = get (ids::gateOn);   raw.gateThresh = get (ids::gateThresh);
    raw.gateRelease = get (ids::gateRelease); raw.gateRange = get (ids::gateRange);

    raw.octOn = get (ids::octOn);     raw.octDry = get (ids::octDry);     raw.octDown1 = get (ids::octDown1);
    raw.octDown2 = get (ids::octDown2); raw.octUp = get (ids::octUp);     raw.octTone = get (ids::octTone);
    raw.octTrack = get (ids::octTrack); raw.octGrit = get (ids::octGrit); raw.octFizz = get (ids::octFizz);

    raw.tsOn = get (ids::tsOn);       raw.tsDrive = get (ids::tsDrive);   raw.tsTone = get (ids::tsTone);
    raw.tsLevel = get (ids::tsLevel); raw.tsMix = get (ids::tsMix);       raw.tsLowCut = get (ids::tsLowCut);
    raw.tsHump = get (ids::tsHump);   raw.tsHumpLevel = get (ids::tsHumpLevel);
    raw.tsMidGain = get (ids::tsMidGain); raw.tsMidFreq = get (ids::tsMidFreq); raw.tsHighCut = get (ids::tsHighCut);

    raw.fzOn = get (ids::fzOn);       raw.fzStyle = get (ids::fzStyle);   raw.fzLevel = get (ids::fzLevel);
    raw.fzTone = get (ids::fzTone);   raw.fzDist = get (ids::fzDist);     raw.fzCrunch = get (ids::fzCrunch);
    raw.fzScoop = get (ids::fzScoop); raw.fzGlare = get (ids::fzGlare);   raw.fzBlend = get (ids::fzBlend);
    raw.fzVoice = get (ids::fzVoice); raw.fzLow = get (ids::fzLow);       raw.fzHigh = get (ids::fzHigh);
    raw.fzCustom = get (ids::fzCustom); raw.fzBass = get (ids::fzBass); raw.fzSquash = get (ids::fzSquash);

    raw.preOn = get (ids::preOn);     raw.preMode = get (ids::preMode);   raw.preDrive = get (ids::preDrive);
    raw.preTone = get (ids::preTone); raw.preLevel = get (ids::preLevel); raw.preMix = get (ids::preMix);

    raw.chOn = get (ids::chOn);       raw.chIntensity = get (ids::chIntensity); raw.chChaos = get (ids::chChaos);
    raw.chCrush = get (ids::chCrush); raw.chGlitch = get (ids::chGlitch); raw.chNoise = get (ids::chNoise);
    raw.chStability = get (ids::chStability); raw.chMix = get (ids::chMix);
    raw.chPanic = get (ids::chPanic); raw.chSpeed = get (ids::chSpeed);   raw.chRise = get (ids::chRise);
    raw.chShift1 = get (ids::chShift1); raw.chShift2 = get (ids::chShift2);

    for (size_t i = 0; i < chainOrder.size(); ++i)
        chainOrder[i].store (modules::defaultOrder[i]);

    apvts.state.setProperty (chainOrderProperty, juce::String (modules::toString (modules::defaultOrder)), nullptr);
}

//==============================================================================
modules::Order ChaosPedalsProcessor::getChainOrder() const
{
    modules::Order o {};
    for (size_t i = 0; i < o.size(); ++i)
        o[i] = chainOrder[i].load();
    return o;
}

void ChaosPedalsProcessor::setChainOrder (const modules::Order& newOrder)
{
    if (! modules::isValid (newOrder))
        return;

    for (size_t i = 0; i < newOrder.size(); ++i)
        chainOrder[i].store (newOrder[i]);

    apvts.state.setProperty (chainOrderProperty, juce::String (modules::toString (newOrder)), nullptr);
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

    gate.prepare (sampleRate);

    for (int ch = 0; ch < kMaxChannels; ++ch)
    {
        octaver[ch].prepare (sampleRate);
        overdrive[ch].prepare (sampleRate * kOversamplingFactor);
        fuzz[ch].prepare (sampleRate * kOversamplingFactor);
        preamp[ch].prepare (sampleRate * kOversamplingFactor);
        chaos[ch].prepare (sampleRate, 0xC0FFEEu + 7919u * (uint32_t) ch);
    }

    overdriveOversampling.initProcessing ((size_t) maxBlockSize);
    overdriveOversampling.reset();
    fuzzOversampling.initProcessing ((size_t) maxBlockSize);
    fuzzOversampling.reset();
    preampOversampling.initProcessing ((size_t) maxBlockSize);
    preampOversampling.reset();

    // The three oversampled pedals each add a few samples of delay when they are on. We report the sum; when
    // one is bypassed the signal is early by a handful of samples (well under 0.2 ms), which is inaudible.
    setLatencySamples (juce::roundToInt (overdriveOversampling.getLatencyInSamples()
                                         + fuzzOversampling.getLatencyInSamples()
                                         + preampOversampling.getLatencyInSamples()));

    lastInGain  = dbToLin (raw.inGain->load());
    lastOutGain = dbToLin (raw.outGain->load());
    wasOn.fill (false);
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

    {
        const float peak = buffer.getMagnitude (0, n);
        if (peak > inPeak.load()) inPeak.store (peak);
    }

    // --- the pedals, in the user's order ---------------------------------------
    const std::atomic<float>* onParams[modules::Count] = { raw.gateOn, raw.octOn, raw.tsOn, raw.fzOn, raw.chOn, raw.preOn };

    for (int pos = 0; pos < modules::Count; ++pos)
    {
        const int m = chainOrder[(size_t) pos].load();
        if (m < 0 || m >= modules::Count)
            continue;

        const bool on = onParams[m]->load() > 0.5f;

        if (on)
            runModule (m, buffer, numCh, n);
        else if (m == modules::Gate)
            gateGainForUi.store (1.0f);

        wasOn[(size_t) m] = on;
    }

    // --- output gain -----------------------------------------------------------
    const float outGain = dbToLin (raw.outGain->load());
    if (std::abs (outGain - 1.0f) > 1.0e-4f || std::abs (lastOutGain - 1.0f) > 1.0e-4f)
        buffer.applyGainRamp (0, n, lastOutGain, outGain);
    lastOutGain = outGain;

    {
        const float peak = buffer.getMagnitude (0, n);
        if (peak > outPeak.load()) outPeak.store (peak);
    }
}

void ChaosPedalsProcessor::runModule (int module, juce::AudioBuffer<float>& buffer, int numCh, int n)
{
    switch (module)
    {
        case modules::Gate:      processGate (buffer, numCh, n);      break;
        case modules::Octaver:   processOctaver (buffer, numCh, n);   break;
        case modules::Overdrive: processOverdrive (buffer, numCh, n); break;
        case modules::Fuzz:      processFuzz (buffer, numCh, n);      break;
        case modules::Chaos:     processChaos (buffer, numCh, n);     break;
        case modules::Preamp:    processPreamp (buffer, numCh, n);    break;
        default: break;
    }
}

//==============================================================================
void ChaosPedalsProcessor::processGate (juce::AudioBuffer<float>& buffer, int numCh, int n)
{
    if (! wasOn[modules::Gate])
        gate.reset();

    NoiseGateParams p;
    p.thresholdDb = raw.gateThresh->load();
    p.releaseMs   = raw.gateRelease->load();
    p.rangeDb     = raw.gateRange->load();
    gate.setParams (p);

    gate.processBlock (buffer.getArrayOfWritePointers(), numCh, n);
    gateGainForUi.store (gate.getGain());
}

void ChaosPedalsProcessor::processOctaver (juce::AudioBuffer<float>& buffer, int numCh, int n)
{
    if (! wasOn[modules::Octaver])
        for (auto& o : octaver) o.reset();

    OctaverParams p;
    p.dry = raw.octDry->load();     p.down1 = raw.octDown1->load(); p.down2 = raw.octDown2->load();
    p.up = raw.octUp->load();       p.toneHz = raw.octTone->load(); p.trackHz = raw.octTrack->load();
    p.grit = raw.octGrit->load();   p.fizz = raw.octFizz->load();

    for (int ch = 0; ch < numCh; ++ch)
    {
        octaver[ch].setParams (p);
        auto* d = buffer.getWritePointer (ch);
        for (int i = 0; i < n; ++i) d[i] = octaver[ch].process (d[i]);
    }
}

void ChaosPedalsProcessor::processOverdrive (juce::AudioBuffer<float>& buffer, int numCh, int n)
{
    if (! wasOn[modules::Overdrive])
    {
        for (auto& o : overdrive) o.reset();
        overdriveOversampling.reset();
    }

    TubescreamerParams p;
    p.drive = raw.tsDrive->load();      p.tone = raw.tsTone->load();        p.levelDb = raw.tsLevel->load();
    p.mix = raw.tsMix->load();          p.humpLevelDb = raw.tsHumpLevel->load();
    p.lowCutHz = raw.tsLowCut->load();  p.humpHz = raw.tsHump->load();      p.midGainDb = raw.tsMidGain->load();
    p.midFreqHz = raw.tsMidFreq->load(); p.highCutHz = raw.tsHighCut->load();
    for (int ch = 0; ch < numCh; ++ch) overdrive[ch].setParams (p);

    juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), (size_t) numCh, (size_t) n);

    for (size_t start = 0; start < (size_t) n; start += (size_t) maxBlockSize)
    {
        auto sub = block.getSubBlock (start, juce::jmin ((size_t) maxBlockSize, (size_t) n - start));
        auto up  = overdriveOversampling.processSamplesUp (sub);

        for (int ch = 0; ch < numCh; ++ch)
        {
            auto* d = up.getChannelPointer ((size_t) ch);
            for (size_t i = 0; i < up.getNumSamples(); ++i)
                d[i] = overdrive[ch].process (d[i]);
        }

        overdriveOversampling.processSamplesDown (sub);
    }
}

void ChaosPedalsProcessor::processFuzz (juce::AudioBuffer<float>& buffer, int numCh, int n)
{
    if (! wasOn[modules::Fuzz])
    {
        for (auto& f : fuzz) f.reset();
        fuzzOversampling.reset();
    }

    FuzzParams p;
    p.style = juce::roundToInt (raw.fzStyle->load());
    p.level = raw.fzLevel->load();   p.tone = raw.fzTone->load();   p.dist = raw.fzDist->load();
    p.crunch = raw.fzCrunch->load(); p.scoop = raw.fzScoop->load();
    p.glare = raw.fzGlare->load();   p.blend = raw.fzBlend->load(); p.voice = juce::roundToInt (raw.fzVoice->load());
    p.low = raw.fzLow->load();       p.high = raw.fzHigh->load();   p.custom = raw.fzCustom->load() > 0.5f;
    p.bass = raw.fzBass->load();     p.squash = raw.fzSquash->load();
    for (int ch = 0; ch < numCh; ++ch) fuzz[ch].setParams (p);

    juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), (size_t) numCh, (size_t) n);

    for (size_t start = 0; start < (size_t) n; start += (size_t) maxBlockSize)
    {
        auto sub = block.getSubBlock (start, juce::jmin ((size_t) maxBlockSize, (size_t) n - start));
        auto up  = fuzzOversampling.processSamplesUp (sub);

        for (int ch = 0; ch < numCh; ++ch)
        {
            auto* d = up.getChannelPointer ((size_t) ch);
            for (size_t i = 0; i < up.getNumSamples(); ++i)
                d[i] = fuzz[ch].process (d[i]);
        }

        fuzzOversampling.processSamplesDown (sub);
    }
}

void ChaosPedalsProcessor::processChaos (juce::AudioBuffer<float>& buffer, int numCh, int n)
{
    if (! wasOn[modules::Chaos])
        for (auto& c : chaos) c.reset();

    ChaosParams p;
    p.intensity = raw.chIntensity->load(); p.chaos = raw.chChaos->load(); p.crush = raw.chCrush->load();
    p.glitch = raw.chGlitch->load();       p.noise = raw.chNoise->load(); p.stability = raw.chStability->load();
    p.mix = raw.chMix->load();             p.panic = raw.chPanic->load(); p.speed = raw.chSpeed->load();
    p.rise = raw.chRise->load();
    p.shift1 = raw.chShift1->load() > 0.5f;
    p.shift2 = raw.chShift2->load() > 0.5f;

    for (int ch = 0; ch < numCh; ++ch)
    {
        chaos[ch].setParams (p);
        auto* d = buffer.getWritePointer (ch);
        for (int i = 0; i < n; ++i) d[i] = chaos[ch].process (d[i]);
    }
}

void ChaosPedalsProcessor::processPreamp (juce::AudioBuffer<float>& buffer, int numCh, int n)
{
    if (! wasOn[modules::Preamp])
    {
        for (auto& pr : preamp) pr.reset();
        preampOversampling.reset();
    }

    PreampParams p;
    p.mode  = juce::roundToInt (raw.preMode->load());
    p.drive = raw.preDrive->load();  p.tone = raw.preTone->load();
    p.level = raw.preLevel->load();  p.mix  = raw.preMix->load();
    for (int ch = 0; ch < numCh; ++ch) preamp[ch].setParams (p);

    juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), (size_t) numCh, (size_t) n);

    for (size_t start = 0; start < (size_t) n; start += (size_t) maxBlockSize)
    {
        auto sub = block.getSubBlock (start, juce::jmin ((size_t) maxBlockSize, (size_t) n - start));
        auto up  = preampOversampling.processSamplesUp (sub);

        for (int ch = 0; ch < numCh; ++ch)
        {
            auto* d = up.getChannelPointer ((size_t) ch);
            for (size_t i = 0; i < up.getNumSamples(); ++i)
                d[i] = preamp[ch].process (d[i]);
        }

        preampOversampling.processSamplesDown (sub);
    }
}

//==============================================================================
juce::AudioProcessorEditor* ChaosPedalsProcessor::createEditor()
{
    return new ChaosPedalsEditor (*this);
}

void ChaosPedalsProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    // make sure the order saved in the state is the live one
    apvts.state.setProperty (chainOrderProperty, juce::String (modules::toString (getChainOrder())), nullptr);

    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void ChaosPedalsProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));

            // sessions saved before the reorder feature have no order: use the default
            const auto order = modules::parse (apvts.state.getProperty (chainOrderProperty, juce::String()).toString().toStdString());
            for (size_t i = 0; i < order.size(); ++i)
                chainOrder[i].store (order[i]);

            apvts.state.setProperty (chainOrderProperty, juce::String (modules::toString (order)), nullptr);
        }
    }
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ChaosPedalsProcessor();
}
