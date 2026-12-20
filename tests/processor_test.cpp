// Host-less test of the real plugin processor (needs JUCE, but no audio device or display).
// Build:  cmake -B build -DCHAOS_BUILD_TESTS=ON && cmake --build build --target processor_test
// Run:    ./build/processor_test

#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

#include <algorithm>
#include <cstdio>
#include <random>

static int failures = 0;

#define CHECK(cond, ...)                                                          \
    do {                                                                          \
        const bool ok_ = (cond);                                                  \
        if (! ok_) { ++failures; std::printf ("  [FAIL] "); std::printf (__VA_ARGS__); std::printf ("\n"); } \
    } while (0)

static void setParam (ChaosPedalsProcessor& p, const char* id, float plainValue)
{
    if (auto* prm = p.apvts.getParameter (id))
        prm->setValueNotifyingHost (prm->convertTo0to1 (plainValue));
}

static const char* const kOnIds[modules::Count] = { ids::gateOn, ids::octOn, ids::tsOn, ids::fzOn, ids::chOn, ids::preOn };

static void setModulesOn (ChaosPedalsProcessor& p, std::array<bool, modules::Count> on)
{
    for (int m = 0; m < modules::Count; ++m)
        setParam (p, kOnIds[m], on[(size_t) m] ? 1.0f : 0.0f);
}

static void maxOutKnobs (ChaosPedalsProcessor& p)
{
    for (auto* id : { ids::octDry, ids::octDown1, ids::octDown2, ids::octUp, ids::octGrit, ids::octFizz,
                      ids::tsDrive, ids::tsTone, ids::tsMix,
                      ids::fzLevel, ids::fzTone, ids::fzDist, ids::fzCrunch, ids::fzScoop, ids::fzGlare, ids::fzBlend,
                      ids::fzLow, ids::fzHigh, ids::fzBass, ids::fzSquash,
                      ids::preDrive, ids::preTone, ids::preLevel, ids::preMix,
                      ids::chIntensity, ids::chChaos, ids::chCrush, ids::chGlitch, ids::chNoise, ids::chMix,
                      ids::chPanic, ids::chSpeed })
        setParam (p, id, 1.0f);

    setParam (p, ids::chStability, 0.0f);
    setParam (p, ids::chShift1, 1.0f);
    setParam (p, ids::fzCustom, 1.0f);
    setParam (p, ids::tsLevel, 12.0f);
    setParam (p, ids::tsHumpLevel, 12.0f);
    setParam (p, ids::gateThresh, -20.0f);
    setParam (p, ids::inGain, 24.0f);
    setParam (p, ids::outGain, 12.0f);
}

static juce::AudioBuffer<float> render (ChaosPedalsProcessor& p, double sr, int blockSize, double seconds, float amp = 0.3f)
{
    const int total = (int) (sr * seconds);
    juce::AudioBuffer<float> out (2, total);
    juce::AudioBuffer<float> buf (2, blockSize);
    juce::MidiBuffer midi;
    double phase = 0.0;

    for (int pos = 0; pos < total; pos += blockSize)
    {
        const int n = juce::jmin (blockSize, total - pos);
        buf.setSize (2, n, false, false, true);
        for (int i = 0; i < n; ++i)
        {
            phase += 2.0 * juce::MathConstants<double>::pi * 196.0 / sr;
            const float s = amp * (float) std::sin (phase);
            buf.setSample (0, i, s);
            buf.setSample (1, i, s);
        }
        p.processBlock (buf, midi);
        for (int ch = 0; ch < 2; ++ch) out.copyFrom (ch, pos, buf, ch, 0, n);
    }
    return out;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    //--------------------------------------------------------------------------
    std::printf ("Bus layouts\n");
    {
        ChaosPedalsProcessor p;
        struct L { int in, out; bool expected; };
        const L layouts[] = { { 1, 1, true }, { 1, 2, true }, { 2, 2, true }, { 2, 1, false } };
        for (auto l : layouts)
        {
            auto make = [] (int n) { return n == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo(); };
            juce::AudioProcessor::BusesLayout bl;
            bl.inputBuses.add (make (l.in));
            bl.outputBuses.add (make (l.out));
            CHECK (p.checkBusesLayoutSupported (bl) == l.expected, "layout %d->%d support mismatch", l.in, l.out);
        }
    }

    //--------------------------------------------------------------------------
    std::printf ("Audio processing (layouts x block sizes x sample rates x pedals x orders)\n");
    {
        int runs = 0;
        const int  layoutsIn[]  = { 1, 1, 2 };
        const int  layoutsOut[] = { 1, 2, 2 };
        const int  blockSizes[] = { 1, 64, 512 };
        const double rates[]    = { 44100.0, 48000.0, 96000.0 };
        std::mt19937 rng (42);

        // each pedal alone, then all six together
        constexpr size_t kAll = (size_t) modules::Count;
        std::array<std::array<bool, modules::Count>, kAll + 1> combos {};
        for (int m = 0; m < modules::Count; ++m) combos[(size_t) m][(size_t) m] = true;
        combos[kAll].fill (true);

        for (int li = 0; li < 3; ++li)
        for (double sr : rates)
        for (int bs : blockSizes)
        for (size_t ci = 0; ci < combos.size(); ++ci)
        for (int stress = 0; stress < 2; ++stress)
        {
            ChaosPedalsProcessor p;

            juce::AudioProcessor::BusesLayout bl;
            bl.inputBuses.add  (layoutsIn[li]  == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
            bl.outputBuses.add (layoutsOut[li] == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
            if (! p.setBusesLayout (bl)) { CHECK (false, "could not set layout"); continue; }

            p.setPlayConfigDetails (layoutsIn[li], layoutsOut[li], sr, 512);
            p.prepareToPlay (sr, 512);

            setModulesOn (p, combos[ci]);
            if (stress) maxOutKnobs (p);

            if (ci == kAll)   // all together: a random order each time
            {
                modules::Order o = modules::defaultOrder;
                std::shuffle (o.begin(), o.end(), rng);
                p.setChainOrder (o);
            }

            const int numCh = juce::jmax (layoutsIn[li], layoutsOut[li]);
            juce::AudioBuffer<float> buf (numCh, bs);
            juce::MidiBuffer midi;
            juce::Random rnd (1234);

            double phase = 0.0;
            bool ok = true;
            float peak = 0.0f;
            const int totalBlocks = (int) (sr * 1.5 / bs) + 1;

            for (int b = 0; b < totalBlocks && ok; ++b)
            {
                // occasional abrupt knob moves while running (including style switches and shift toggles)
                if (b % 40 == 0)
                {
                    setParam (p, ids::chChaos,   rnd.nextFloat());
                    setParam (p, ids::chGlitch,  rnd.nextFloat());
                    setParam (p, ids::tsDrive,   rnd.nextFloat());
                    setParam (p, ids::octDown1,  rnd.nextFloat());
                    setParam (p, ids::fzStyle,   (float) rnd.nextInt (4));
                    setParam (p, ids::preMode,   (float) rnd.nextInt (4));
                    setParam (p, ids::preDrive,  rnd.nextFloat());
                    setParam (p, ids::fzVoice,   (float) rnd.nextInt (3));
                    setParam (p, ids::fzDist,    rnd.nextFloat());
                    setParam (p, ids::chShift1,  rnd.nextBool() ? 1.0f : 0.0f);
                    setParam (p, ids::chShift2,  rnd.nextBool() ? 1.0f : 0.0f);
                }

                buf.clear();
                for (int i = 0; i < bs; ++i)
                {
                    phase += 2.0 * juce::MathConstants<double>::pi * 196.0 / sr;
                    const float s = (float) (0.5 * std::sin (phase)) + 0.05f * (rnd.nextFloat() * 2.0f - 1.0f);
                    for (int ch = 0; ch < layoutsIn[li]; ++ch) buf.setSample (ch, i, s);
                }

                p.processBlock (buf, midi);

                for (int ch = 0; ch < numCh && ok; ++ch)
                    for (int i = 0; i < bs; ++i)
                    {
                        const float v = buf.getSample (ch, i);
                        peak = juce::jmax (peak, std::abs (v));
                        // The stress case stacks +24 dB input, +12 dB level and +12 dB output on every pedal,
                        // so large but finite peaks are expected there. Normal settings must stay modest.
                        if (! std::isfinite (v) || std::abs (v) > (stress ? 20000.0f : 24.0f)) { ok = false; break; }
                    }
            }

            ++runs;
            CHECK (ok, "non-finite / huge output: layout %d->%d, sr %.0f, block %d, combo %zu, stress %d (peak %.2f)",
                   layoutsIn[li], layoutsOut[li], sr, bs, ci, stress, peak);
        }
        std::printf ("    %d runs\n", runs);
    }

    //--------------------------------------------------------------------------
    std::printf ("Bypass is transparent / mono feeds both channels\n");
    {
        ChaosPedalsProcessor p;
        juce::AudioProcessor::BusesLayout bl;
        bl.inputBuses.add (juce::AudioChannelSet::mono());
        bl.outputBuses.add (juce::AudioChannelSet::stereo());
        p.setBusesLayout (bl);
        p.setPlayConfigDetails (1, 2, 48000.0, 256);
        p.prepareToPlay (48000.0, 256);
        setModulesOn (p, { false, false, false, false, false, false });

        juce::AudioBuffer<float> buf (2, 256);
        juce::MidiBuffer midi;
        buf.clear();
        for (int i = 0; i < 256; ++i) buf.setSample (0, i, std::sin ((float) i * 0.1f));
        juce::AudioBuffer<float> ref (buf);
        p.processBlock (buf, midi);

        bool same = true;
        for (int i = 0; i < 256; ++i)
            same = same && std::abs (buf.getSample (0, i) - ref.getSample (0, i)) < 1.0e-7f
                        && std::abs (buf.getSample (1, i) - ref.getSample (0, i)) < 1.0e-7f;
        CHECK (same, "all pedals bypassed: output differs from input or right channel is not a copy of the mono input");
    }

    //--------------------------------------------------------------------------
    std::printf ("Pedal order\n");
    {
        ChaosPedalsProcessor p;
        CHECK (p.getChainOrder() == modules::defaultOrder, "default order wrong");

        modules::Order custom { modules::Chaos, modules::Fuzz, modules::Preamp, modules::Octaver, modules::Gate, modules::Overdrive };
        p.setChainOrder (custom);
        CHECK (p.getChainOrder() == custom, "order not stored");

        modules::Order bad { 0, 0, 1, 2, 3, 4 };
        p.setChainOrder (bad);
        CHECK (p.getChainOrder() == custom, "invalid order was accepted");

        // the order is saved with the session
        juce::MemoryBlock state;
        p.getStateInformation (state);
        ChaosPedalsProcessor q;
        q.setStateInformation (state.getData(), (int) state.getSize());
        CHECK (q.getChainOrder() == custom, "order not restored from state");

        // an old session without an order falls back to the default
        ChaosPedalsProcessor r;
        r.setChainOrder (custom);
        auto xml = r.apvts.copyState().createXml();
        xml->removeAttribute (ChaosPedalsProcessor::chainOrderProperty.toString());
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary (*xml, old);
        r.setStateInformation (old.getData(), (int) old.getSize());
        CHECK (r.getChainOrder() == modules::defaultOrder, "missing order did not fall back to default");

        // a session saved with the five-pedal order (before the Preamp existed) gets the Preamp added at the end
        CHECK (modules::parse ("3,4,0,1,2") == modules::Order ({ 3, 4, 0, 1, 2, modules::Preamp }), "old five-pedal order not upgraded");
        CHECK (modules::parse ("0,1,2,3,3") == modules::defaultOrder, "invalid five-pedal order not rejected");

        // order really changes the sound: octaver -> fuzz is not the same as fuzz -> octaver
        auto renderWithOrder = [] (modules::Order o)
        {
            ChaosPedalsProcessor a;
            a.prepareToPlay (48000.0, 256);
            setModulesOn (a, { false, true, false, true, false, false });
            setParam (a, ids::octDown1, 1.0f);
            setParam (a, ids::fzOn, 1.0f);
            setParam (a, ids::fzDist, 0.8f);
            a.setChainOrder (o);
            return render (a, 48000.0, 256, 1.0);
        };
        const auto x = renderWithOrder ({ modules::Octaver, modules::Fuzz, modules::Gate, modules::Overdrive, modules::Chaos, modules::Preamp });
        const auto y = renderWithOrder ({ modules::Fuzz, modules::Octaver, modules::Gate, modules::Overdrive, modules::Chaos, modules::Preamp });
        double diff = 0.0, energy = 0.0;
        for (int i = 0; i < x.getNumSamples(); ++i)
        {
            const double d = (double) x.getSample (0, i) - (double) y.getSample (0, i);
            diff += d * d;
            energy += (double) x.getSample (0, i) * (double) x.getSample (0, i);
        }
        std::printf ("    octaver->fuzz vs fuzz->octaver: rms difference = %.1f %% of signal\n", 100.0 * std::sqrt (diff / juce::jmax (energy, 1.0e-12)));
        CHECK (diff > 0.05 * energy, "pedal order did not change the sound");
    }

    //--------------------------------------------------------------------------
    std::printf ("Gate, meters\n");
    {
        ChaosPedalsProcessor p;
        p.prepareToPlay (48000.0, 256);
        setModulesOn (p, { true, false, false, false, false });
        setParam (p, ids::gateThresh, -40.0f);
        setParam (p, ids::gateRange, -80.0f);

        auto quiet = render (p, 48000.0, 256, 1.0, 0.0005f);   // -66 dBFS: should be gated
        const float qPeak = quiet.getMagnitude (0, 24000, 24000);
        auto loud = render (p, 48000.0, 256, 1.0, 0.3f);
        const float lPeak = loud.getMagnitude (0, 24000, 24000);
        std::printf ("    gate: quiet input out peak %.6f, loud input out peak %.3f\n", qPeak, lPeak);
        CHECK (qPeak < 0.0001f, "gate did not close on quiet input");
        CHECK (lPeak > 0.25f, "gate attenuated loud input");

        CHECK (p.takeInputPeak() > 0.1f && p.takeOutputPeak() > 0.1f, "meters did not register signal");
        CHECK (p.takeInputPeak() == 0.0f, "meter did not reset after reading");
    }

    //--------------------------------------------------------------------------
    std::printf ("Latency / state\n");
    {
        ChaosPedalsProcessor p;
        p.prepareToPlay (48000.0, 512);
        std::printf ("    reported latency: %d samples\n", p.getLatencySamples());
        CHECK (p.getLatencySamples() > 0 && p.getLatencySamples() < 200, "unexpected latency");

        setParam (p, ids::chGlitch, 0.77f);
        setParam (p, ids::tsHump, 1234.0f);
        setParam (p, ids::octOn, 1.0f);
        setParam (p, ids::fzStyle, 2.0f);
        setParam (p, ids::fzVoice, 1.0f);
        setParam (p, ids::chShift2, 1.0f);

        juce::MemoryBlock state;
        p.getStateInformation (state);

        ChaosPedalsProcessor q;
        q.setStateInformation (state.getData(), (int) state.getSize());
        CHECK (std::abs (q.apvts.getRawParameterValue (ids::chGlitch)->load() - 0.77f) < 1.0e-3f, "glitch not restored");
        CHECK (std::abs (q.apvts.getRawParameterValue (ids::tsHump)->load() - 1234.0f) < 1.0f, "hump not restored");
        CHECK (q.apvts.getRawParameterValue (ids::octOn)->load() > 0.5f, "octaver on not restored");
        CHECK (juce::roundToInt (q.apvts.getRawParameterValue (ids::fzStyle)->load()) == 2, "fuzz style not restored");
        CHECK (juce::roundToInt (q.apvts.getRawParameterValue (ids::fzVoice)->load()) == 1, "fuzz voice not restored");
        CHECK (q.apvts.getRawParameterValue (ids::chShift2)->load() > 0.5f, "+2 oct not restored");
    }

    //--------------------------------------------------------------------------
    std::printf ("Editor\n");
    {
        ChaosPedalsProcessor p;
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        CHECK (ed != nullptr, "createEditor returned null");

        if (auto* e = dynamic_cast<ChaosPedalsEditor*> (ed.get()))
        {
            std::printf ("    editor size: %d x %d\n", e->getWidth(), e->getHeight());
            CHECK (e->getWidth() > 600 && e->getHeight() > 400, "editor size looks wrong");

            for (int m = 0; m < modules::Count; ++m)
            {
                e->selectModule (m);
                CHECK (e->getSelectedModule() == m, "selectModule(%d) did not stick", m);
            }

            // changing the order while an editor is open must not crash (the editor follows it asynchronously)
            p.setChainOrder ({ modules::Chaos, modules::Fuzz, modules::Preamp, modules::Octaver, modules::Gate, modules::Overdrive });
        }
        else CHECK (false, "editor has an unexpected type");
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "SOME FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
