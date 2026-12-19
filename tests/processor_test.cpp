// Host-less test of the real plugin processor + editor (needs JUCE, but no audio device or display).
// Build:  cmake -B build -DCHAOS_BUILD_TESTS=ON && cmake --build build --target processor_test
// Run:    ./build/processor_test [path/to/editor_snapshot.png]

#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

#include <cstdio>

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

static void setAllEffects (ChaosPedalsProcessor& p, bool oct, bool ts, bool ch)
{
    setParam (p, ids::octOn, oct ? 1.0f : 0.0f);
    setParam (p, ids::tsOn,  ts  ? 1.0f : 0.0f);
    setParam (p, ids::chOn,  ch  ? 1.0f : 0.0f);
}

static void maxOutKnobs (ChaosPedalsProcessor& p)
{
    for (auto* id : { ids::octDry, ids::octDown1, ids::octDown2, ids::octUp, ids::tsDrive, ids::tsTone,
                      ids::chIntensity, ids::chChaos, ids::chCrush, ids::chGlitch, ids::chNoise, ids::chMix })
        setParam (p, id, 1.0f);

    setParam (p, ids::chStability, 0.0f);
    setParam (p, ids::tsLevel, 12.0f);
    setParam (p, ids::inGain, 24.0f);
    setParam (p, ids::outGain, 12.0f);
}

int main (int argc, char** argv)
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
    std::printf ("Audio processing (layouts x block sizes x sample rates x effect combos)\n");
    {
        int runs = 0;
        const int  layoutsIn[]  = { 1, 1, 2 };
        const int  layoutsOut[] = { 1, 2, 2 };
        const int  blockSizes[] = { 1, 7, 64, 480, 512 };
        const double rates[]    = { 44100.0, 48000.0, 96000.0 };
        const bool combos[][3]  = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, { 1, 1, 1 } };

        for (int li = 0; li < 3; ++li)
        for (double sr : rates)
        for (int bs : blockSizes)
        for (auto& c : combos)
        for (int stress = 0; stress < 2; ++stress)
        {
            ChaosPedalsProcessor p;

            juce::AudioProcessor::BusesLayout bl;
            bl.inputBuses.add  (layoutsIn[li]  == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
            bl.outputBuses.add (layoutsOut[li] == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
            if (! p.setBusesLayout (bl)) { CHECK (false, "could not set layout"); continue; }

            p.setPlayConfigDetails (layoutsIn[li], layoutsOut[li], sr, 512);
            p.prepareToPlay (sr, 512);

            setAllEffects (p, c[0], c[1], c[2]);
            if (stress) maxOutKnobs (p);

            const int numCh = juce::jmax (layoutsIn[li], layoutsOut[li]);
            juce::AudioBuffer<float> buf (numCh, bs);
            juce::MidiBuffer midi;
            juce::Random rnd (1234);

            double phase = 0.0;
            bool ok = true;
            float peak = 0.0f;
            const int totalBlocks = (int) (sr * 2.0 / bs) + 1;

            for (int b = 0; b < totalBlocks && ok; ++b)
            {
                // occasional abrupt knob moves while running
                if (b % 40 == 0)
                {
                    setParam (p, ids::chChaos,   rnd.nextFloat());
                    setParam (p, ids::chGlitch,  rnd.nextFloat());
                    setParam (p, ids::tsDrive,   rnd.nextFloat());
                    setParam (p, ids::octDown1,  rnd.nextFloat());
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
                        // The stress case stacks +24 dB input, +12 dB level and +12 dB output (about 63x),
                        // so large but finite peaks are expected there. Normal settings must stay modest.
                        if (! std::isfinite (v) || std::abs (v) > (stress ? 1000.0f : 16.0f)) { ok = false; break; }
                    }
            }

            ++runs;
            CHECK (ok, "non-finite / huge output: layout %d->%d, sr %.0f, block %d, combo %d%d%d, stress %d (peak %.2f)",
                   layoutsIn[li], layoutsOut[li], sr, bs, c[0], c[1], c[2], stress, peak);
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
        setAllEffects (p, false, false, false);

        juce::AudioBuffer<float> buf (2, 256);
        juce::MidiBuffer midi;
        buf.clear();
        for (int i = 0; i < 256; ++i) buf.setSample (0, i, std::sin ((float) i * 0.1f));
        juce::AudioBuffer<float> ref (buf);
        p.processBlock (buf, midi);

        bool same = true;
        for (int i = 0; i < 256; ++i)
            same = same && buf.getSample (0, i) == ref.getSample (0, i) && buf.getSample (1, i) == ref.getSample (0, i);
        CHECK (same, "all pedals bypassed: output differs from input or right channel is not a copy of the mono input");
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

        juce::MemoryBlock state;
        p.getStateInformation (state);

        ChaosPedalsProcessor q;
        q.setStateInformation (state.getData(), (int) state.getSize());
        CHECK (std::abs (q.apvts.getRawParameterValue (ids::chGlitch)->load() - 0.77f) < 1.0e-3f, "glitch not restored");
        CHECK (std::abs (q.apvts.getRawParameterValue (ids::tsHump)->load() - 1234.0f) < 1.0f, "hump not restored");
        CHECK (q.apvts.getRawParameterValue (ids::octOn)->load() > 0.5f, "octaver on not restored");
    }

    //--------------------------------------------------------------------------
    std::printf ("Editor\n");
    {
        ChaosPedalsProcessor p;
        setAllEffects (p, true, true, true);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        CHECK (ed != nullptr, "createEditor returned null");

        if (ed != nullptr)
        {
            std::printf ("    editor size: %d x %d\n", ed->getWidth(), ed->getHeight());
            const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.5f);
            const juce::String out = argc > 1 ? argv[1] : "editor_snapshot.png";
            juce::File f = juce::File::getCurrentWorkingDirectory().getChildFile (out);
            f.deleteFile();
            juce::FileOutputStream fos (f);
            if (fos.openedOk())
            {
                juce::PNGImageFormat png;
                png.writeImageToStream (img, fos);
                std::printf ("    wrote %s\n", f.getFullPathName().toRawUTF8());
            }
            else CHECK (false, "could not write snapshot");
        }
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "SOME FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
