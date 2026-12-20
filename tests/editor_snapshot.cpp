// Renders the plugin editor to PNG files (no host, audio device or display needed).
//   ./editor_snapshot [output directory]      default: /home/claude/ChaosPedals/docs

#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

#include <cstdio>

static void setParam (ChaosPedalsProcessor& p, const char* id, float plainValue)
{
    if (auto* prm = p.apvts.getParameter (id))
        prm->setValueNotifyingHost (prm->convertTo0to1 (plainValue));
}

namespace juce::detail { bool dispatchNextMessageOnSystemQueue (bool returnIfNoPendingMessages); }

// Pumps the message queue for roughly `ms` milliseconds (runDispatchLoopUntil is not compiled in
// without JUCE_MODAL_LOOPS_PERMITTED, so call the platform pump directly).
static void settle (int ms = 80)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
    while (juce::Time::getMillisecondCounter() < end)
    {
        if (! juce::detail::dispatchNextMessageOnSystemQueue (true))
            juce::Thread::sleep (2);
    }
}

static void save (ChaosPedalsEditor& ed, const juce::File& dir, const juce::String& name)
{
    settle (60);
    const auto img = ed.createComponentSnapshot (ed.getLocalBounds(), true, 1.5f);

    auto f = dir.getChildFile (name);
    f.deleteFile();
    juce::FileOutputStream fos (f);
    if (fos.openedOk())
    {
        juce::PNGImageFormat png;
        png.writeImageToStream (img, fos);
        std::printf ("wrote %s\n", f.getFullPathName().toRawUTF8());
    }
    else
        std::printf ("FAILED to write %s\n", f.getFullPathName().toRawUTF8());
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    const juce::File dir (argc > 1 ? juce::String (argv[1]) : juce::String ("/home/claude/ChaosPedals/docs"));
    dir.createDirectory();

    ChaosPedalsProcessor proc;
    proc.prepareToPlay (48000.0, 512);

    // a plausible "in use" state: gate on, overdrive on, fuzz on, octaver and chaos bypassed
    setParam (proc, ids::gateOn, 1.0f);
    setParam (proc, ids::tsOn, 1.0f);
    setParam (proc, ids::fzOn, 1.0f);

    ChaosPedalsEditor ed (proc);
    std::printf ("editor size %d x %d\n", ed.getWidth(), ed.getHeight());
    settle (120);

    auto show = [&] (int module, const juce::String& file)
    {
        ed.selectModule (module, false);
        save (ed, dir, file);
    };

    show (modules::Gate,      "ui_gate.png");
    show (modules::Octaver,   "ui_octaver.png");
    show (modules::Overdrive, "ui_overdrive.png");

    setParam (proc, ids::fzStyle, 0.0f);   show (modules::Fuzz, "ui_fuzz_pickle.png");
    setParam (proc, ids::fzStyle, 1.0f);   setParam (proc, ids::fzVoice, 1.0f);   show (modules::Fuzz, "ui_fuzz_cathedral.png");
    setParam (proc, ids::fzStyle, 2.0f);   setParam (proc, ids::fzCustom, 1.0f);  show (modules::Fuzz, "ui_fuzz_hm2.png");
    setParam (proc, ids::fzStyle, 3.0f);   show (modules::Fuzz, "ui_fuzz_bigboy.png");
    setParam (proc, ids::preMode, 3.0f);   show (modules::Preamp, "ui_preamp.png");

    setParam (proc, ids::chOn, 1.0f);
    setParam (proc, ids::chShift1, 1.0f);
    show (modules::Chaos, "ui_chaos.png");

    // a different order, with some pedals bypassed
    setParam (proc, ids::chOn, 0.0f);
    setParam (proc, ids::octOn, 1.0f);
    setParam (proc, ids::gateOn, 0.0f);
    proc.setChainOrder ({ modules::Chaos, modules::Fuzz, modules::Octaver, modules::Gate, modules::Overdrive, modules::Preamp });
    settle (700);
    std::printf ("order after setChainOrder: %s\n", modules::toString (proc.getChainOrder()).c_str());
    show (modules::Octaver, "ui_reordered.png");

    // a drag in progress: the Octaver tile lifted and hovering over the last slot
    ed.getChainStrip().beginDragging (modules::Octaver);
    ed.getChainStrip().dragTo (ed.getChainStrip().getSlotLeft (3) + 14.0f);
    settle (300);
    save (ed, dir, "ui_dragging.png");
    ed.getChainStrip().endDragging();
    settle (500);
    std::printf ("order after drag: %s\n", modules::toString (proc.getChainOrder()).c_str());

    return 0;
}
