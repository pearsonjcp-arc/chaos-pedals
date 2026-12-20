#include "PluginEditor.h"

namespace
{
    constexpr int kWidth = 1180, kHeight = 748;
    constexpr int kMargin = 28;
}

ChaosPedalsEditor::ChaosPedalsEditor (ChaosPedalsProcessor& p)
    : AudioProcessorEditor (&p),
      proc (p),
      inKnob  (p.apvts, ids::inGain,  "Input",  theme::neutral),
      outKnob (p.apvts, ids::outGain, "Output", theme::neutral),
      strip (p.apvts)
{
    setLookAndFeel (&laf);

    inKnob.reserveHint = outKnob.reserveHint = false;
    addAndMakeVisible (inKnob);
    addAndMakeVisible (outKnob);
    addAndMakeVisible (inMeter);
    addAndMakeVisible (outMeter);
    addAndMakeVisible (strip);

    auto gate = std::make_unique<GatePage> (p.apvts);
    gatePage = gate.get();
    pages[(size_t) modules::Gate] = std::move (gate);

    pages[(size_t) modules::Octaver]   = std::make_unique<OctaverPage> (p.apvts);
    pages[(size_t) modules::Overdrive] = std::make_unique<OverdrivePage> (p.apvts);

    auto fuzz = std::make_unique<FuzzPage> (p.apvts);
    fuzzPage = fuzz.get();
    pages[(size_t) modules::Fuzz] = std::move (fuzz);

    pages[(size_t) modules::Chaos]  = std::make_unique<ChaosPage> (p.apvts);
    pages[(size_t) modules::Preamp] = std::make_unique<PreampPage> (p.apvts);

    for (auto& page : pages)
    {
        addChildComponent (*page);
        page->setVisible (false);
    }

    strip.onSelect = [this] (int m) { selectModule (m); };
    strip.onOrderChanged = [this] (const modules::Order& o) { proc.setChainOrder (o); };

    setSize (kWidth, kHeight);

    syncOrderFromProcessor (true);
    selectModule (modules::Overdrive, false);

    proc.apvts.state.addListener (this);
    startTimerHz (30);
}

ChaosPedalsEditor::~ChaosPedalsEditor()
{
    stopTimer();
    proc.apvts.state.removeListener (this);
    setLookAndFeel (nullptr);
}

//==============================================================================
void ChaosPedalsEditor::selectModule (int module, bool animate)
{
    module = juce::jlimit (0, (int) modules::Count - 1, module);
    selected = module;

    auto& animator = juce::Desktop::getInstance().getAnimator();

    for (int m = 0; m < modules::Count; ++m)
    {
        auto& page = *pages[(size_t) m];
        if (m == module) continue;
        animator.cancelAnimation (&page, false);
        page.setAlpha (1.0f);
        page.setVisible (false);
    }

    auto& page = *pages[(size_t) module];
    animator.cancelAnimation (&page, false);
    page.setAlpha (1.0f);

    if (animate && isShowing())
        animator.fadeIn (&page, 170);
    else
        page.setVisible (true);

    page.toFront (false);
    strip.setSelected (module);
    repaint();
}

void ChaosPedalsEditor::syncOrderFromProcessor (bool snap)
{
    strip.setOrder (proc.getChainOrder(), snap);
}

void ChaosPedalsEditor::valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier& property)
{
    if (property != ChaosPedalsProcessor::chainOrderProperty)
        return;

    // can be called from any thread (e.g. when the host restores a session)
    juce::Component::SafePointer<ChaosPedalsEditor> safe (this);
    juce::MessageManager::callAsync ([safe]
    {
        if (safe != nullptr)
            safe->syncOrderFromProcessor (false);
    });
}

void ChaosPedalsEditor::timerCallback()
{
    inMeter.pushPeak  (proc.takeInputPeak());
    outMeter.pushPeak (proc.takeOutputPeak());

    const float gateGain = proc.getGateGain();
    strip.setGateGain (gateGain);
    gatePage->setGateGain (gateGain);

    for (auto& page : pages)
        if (page->isVisible())
            page->tick();
}

//==============================================================================
void ChaosPedalsEditor::paint (juce::Graphics& g)
{
    using namespace juce;

    g.setGradientFill (ColourGradient (Colour (0xff12121a), (float) getWidth() * 0.3f, 0.0f,
                                       theme::bg, (float) getWidth() * 0.5f, (float) getHeight(), false));
    g.fillAll();

    // title
    g.setColour (theme::text);
    g.setFont (theme::font (38.0f, true, 0.16f));
    g.drawText ("CHAOS PEDALS", kMargin, 16, 560, 46, Justification::centredLeft);

    // six colour bars, one per pedal
    for (int m = 0; m < modules::Count; ++m)
    {
        g.setColour (theme::accentFor (m));
        g.fillRoundedRectangle ((float) (kMargin + 2 + m * 46), 66.0f, 40.0f, 4.0f, 2.0f);
    }

    g.setColour (theme::textDim);
    g.setFont (theme::font (13.0f));
    g.drawText ("Six pedals, one chain. Drag the tiles to change their order.", kMargin + 2, 76, 600, 20, Justification::centredLeft);
}

void ChaosPedalsEditor::resized()
{
    auto area = getLocalBounds().reduced (kMargin, 0);

    // header: Input and Output knobs, each with a meter
    auto header = area.removeFromTop (118).withTrimmedTop (8);
    {
        auto out = header.removeFromRight (130);
        outMeter.setBounds (out.removeFromRight (14).withTrimmedTop (28).withTrimmedBottom (30));
        out.removeFromRight (8);
        outKnob.setBounds (out);

        header.removeFromRight (18);

        auto in = header.removeFromRight (130);
        inMeter.setBounds (in.removeFromRight (14).withTrimmedTop (28).withTrimmedBottom (30));
        in.removeFromRight (8);
        inKnob.setBounds (in);
    }

    strip.setBounds (area.removeFromTop (92));
    area.removeFromTop (10);

    for (auto& page : pages)
        page->setBounds (area.withTrimmedBottom (kMargin));
}
