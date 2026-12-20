#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "Theme.h"
#include "Widgets.h"

//==============================================================================
// One large panel for one pedal. Controls are grouped into titled sections; sections that share a
// row number sit next to each other, rows are stacked, and everything is centred. Items that are
// hidden (setVisible (false)) are skipped by the layout, so a page can change its content on the fly.
class PedalPage : public juce::Component
{
public:
    PedalPage (juce::AudioProcessorValueTreeState& s, int moduleId, const juce::String& titleText, const juce::String& subtitleText)
        : apvts (s), module (moduleId), accent (theme::accentFor (moduleId)),
          title (titleText), subtitle (subtitleText),
          powerButton ("ON", "BYPASS", theme::accentFor (moduleId), 16.0f, 7.0f)
    {
        addAndMakeVisible (powerButton);
        powerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, theme::onParamId (moduleId), powerButton);
    }

    virtual void tick() {}   // called from the editor's UI timer

    void paint (juce::Graphics& g) override
    {
        using namespace juce;

        const auto r = getLocalBounds().toFloat().reduced (1.0f);

        g.setGradientFill (ColourGradient (theme::panelTop, 0.0f, r.getY(), theme::panelBot, 0.0f, r.getBottom(), false));
        g.fillRoundedRectangle (r, 16.0f);

        // soft accent glow from the top left
        {
            Graphics::ScopedSaveState ss (g);
            Path clip; clip.addRoundedRectangle (r, 16.0f);
            g.reduceClipRegion (clip);
            g.setGradientFill (ColourGradient (accent.withAlpha (0.13f), r.getX() + 120.0f, r.getY() + 40.0f,
                                               accent.withAlpha (0.0f), r.getX() + 120.0f + 520.0f, r.getY() + 40.0f, true));
            g.fillRect (r);

            // accent stripe on top
            g.setColour (accent);
            g.fillRect (r.getX(), r.getY(), r.getWidth(), 5.0f);
        }

        g.setColour (theme::outline);
        g.drawRoundedRectangle (r, 16.0f, 1.3f);

        // title + subtitle
        g.setColour (theme::text);
        g.setFont (theme::font (36.0f, true, 0.07f));
        g.drawText (title, titleRect, Justification::centredLeft);

        g.setColour (theme::textDim);
        g.setFont (theme::font (14.5f));
        g.drawText (subtitle, subtitleRect, Justification::centredLeft);

        // section headings
        for (auto& sec : sections)
        {
            if (! sec->visible || sec->name.isEmpty()) continue;

            const auto font = theme::font (12.0f, true, 0.14f);
            g.setColour (accent.withAlpha (0.95f));
            g.setFont (font);
            g.drawText (sec->name, sec->titleBounds, Justification::centredLeft);

            const float textW = (float) GlyphArrangement::getStringWidthInt (font, sec->name) + 12.0f;
            g.setColour (theme::outline.brighter (0.15f));
            g.drawHorizontalLine (sec->titleBounds.getCentreY(), (float) sec->titleBounds.getX() + textW, (float) sec->titleBounds.getRight());
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (34, 28);
        r.removeFromTop (6);   // clear of the accent stripe

        auto head = r.removeFromTop (headerHeight);
        powerButton.setBounds (head.removeFromRight (172).removeFromTop (62).translated (7, -7));
        titleRect = head.removeFromTop (44);
        subtitleRect = head.removeFromTop (24);
        layoutHeaderExtras (head.withTrimmedTop (10));

        r.removeFromTop (14);
        layoutSections (r);
    }

protected:
    struct Section
    {
        juce::String name;
        int row = 0;
        bool visible = true;
        std::vector<juce::Component*> items;
        juce::Rectangle<int> titleBounds;
    };

    virtual void layoutHeaderExtras (juce::Rectangle<int>) {}

    int addSection (const juce::String& name, int row)
    {
        auto s = std::make_unique<Section>();
        s->name = name;
        s->row = row;
        sections.push_back (std::move (s));
        return (int) sections.size() - 1;
    }

    Knob* addKnob (int section, const char* id, const juce::String& label, const juce::String& hint = {}, bool bipolar = false)
    {
        auto k = std::make_unique<Knob> (apvts, id, label, accent, hint, bipolar);
        auto* raw = k.get();
        addAndMakeVisible (*k);
        sections[(size_t) section]->items.push_back (raw);
        owned.push_back (std::move (k));
        return raw;
    }

    PedalButton* addToggle (int section, const char* id, const juce::String& onText, const juce::String& offText)
    {
        auto b = std::make_unique<PedalButton> (onText, offText, accent, 13.0f, 6.0f);
        auto* raw = b.get();
        addAndMakeVisible (*b);
        buttonAttachments.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, id, *raw));
        sections[(size_t) section]->items.push_back (raw);
        owned.push_back (std::move (b));
        return raw;
    }

    // An arbitrary component that takes 'span' knob-widths in a section.
    void addItem (int section, juce::Component& c, int span = 1)
    {
        c.getProperties().set ("span", span);
        addAndMakeVisible (c);
        sections[(size_t) section]->items.push_back (&c);
    }

    static int spanOf (juce::Component* c) { return (int) c->getProperties().getWithDefault ("span", 1); }

    void layoutSections (juce::Rectangle<int> area)
    {
        // which rows exist and what is in them
        std::vector<int> rowIds;
        for (auto& s : sections)
        {
            int cells = 0;
            for (auto* c : s->items) if (c->isVisible()) cells += spanOf (c);
            s->visible = cells > 0;
            if (s->visible && std::find (rowIds.begin(), rowIds.end(), s->row) == rowIds.end())
                rowIds.push_back (s->row);
        }
        std::sort (rowIds.begin(), rowIds.end());
        if (rowIds.empty()) return;

        const int rowH = area.getHeight() / (int) rowIds.size();
        constexpr int titleH = 24, sectionGap = 44;

        for (size_t ri = 0; ri < rowIds.size(); ++ri)
        {
            auto rowArea = area.withTop (area.getY() + (int) ri * rowH).withHeight (rowH);

            int totalW = 0, nSec = 0;
            for (auto& s : sections)
            {
                if (! s->visible || s->row != rowIds[ri]) continue;
                int cells = 0;
                for (auto* c : s->items) if (c->isVisible()) cells += spanOf (c);
                totalW += cells * cellW;
                ++nSec;
            }
            totalW += juce::jmax (0, nSec - 1) * sectionGap;

            int x = rowArea.getX() + (rowArea.getWidth() - totalW) / 2;
            const int bodyH = rowArea.getHeight() - titleH - 6 - 12;
            const int cellH = juce::jmin (bodyH, maxCellH);
            const int topOff = (bodyH - cellH) / 2;     // centre short rows vertically as a block
            const int y0 = rowArea.getY() + topOff + titleH + 6;

            for (auto& s : sections)
            {
                if (! s->visible || s->row != rowIds[ri]) continue;

                int cells = 0;
                for (auto* c : s->items) if (c->isVisible()) cells += spanOf (c);

                s->titleBounds = { x, rowArea.getY() + topOff, cells * cellW, titleH };

                int cx = x;
                for (auto* c : s->items)
                {
                    if (! c->isVisible()) continue;

                    const juce::Rectangle<int> cell (cx, y0, spanOf (c) * cellW, cellH);

                    if (dynamic_cast<PedalButton*> (c) != nullptr)
                        c->setBounds (cell.reduced (3, 0).withSizeKeepingCentre (juce::jmin (cell.getWidth() - 6, 138), 64));
                    else
                        c->setBounds (cell.reduced (4, 0));

                    cx += spanOf (c) * cellW;
                }

                x += cells * cellW + sectionGap;
            }
        }
    }

    juce::AudioProcessorValueTreeState& apvts;
    const int module;
    const juce::Colour accent;
    juce::String title, subtitle;

    int headerHeight = 84, cellW = 122, maxCellH = 188;
    juce::Rectangle<int> titleRect, subtitleRect;

    PedalButton powerButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAttachment;
    std::vector<std::unique_ptr<Section>> sections;
    std::vector<std::unique_ptr<juce::Component>> owned;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> buttonAttachments;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PedalPage)
};

//==============================================================================
class GatePage : public PedalPage
{
public:
    explicit GatePage (juce::AudioProcessorValueTreeState& s)
        : PedalPage (s, modules::Gate, "NOISE GATE", "Cuts the hiss between notes. Put it first in the chain, before the gain pedals."),
          indicator (theme::accentFor (modules::Gate))
    {
        const int sDetect = addSection ("DETECTION", 0);
        addKnob (sDetect, ids::gateThresh, "Threshold", "opens above this");

        const int sEnv = addSection ("ENVELOPE", 0);
        addKnob (sEnv, ids::gateRelease, "Release", "how slowly it closes");
        addKnob (sEnv, ids::gateRange,   "Range",   "how far it closes");

        const int sStatus = addSection ("STATUS", 0);
        addItem (sStatus, indicator, 3);

        maxCellH = 210;
    }

    void setGateGain (float g)
    {
        gateOn = apvts.getRawParameterValue (ids::gateOn)->load() > 0.5f;
        indicator.setState (g, gateOn);
    }

private:
    GateIndicator indicator;
    bool gateOn = false;
};

//==============================================================================
class OctaverPage : public PedalPage
{
public:
    explicit OctaverPage (juce::AudioProcessorValueTreeState& s)
        : PedalPage (s, modules::Octaver, "OCTAVER", "Analog-style octave down and up. Monophonic: play single notes, neck pickup works best.")
    {
        const int levels = addSection ("LEVELS", 0);
        addKnob (levels, ids::octDry,   "Dry");
        addKnob (levels, ids::octDown1, "-1 Oct");
        addKnob (levels, ids::octDown2, "-2 Oct");
        addKnob (levels, ids::octUp,    "+1 Oct");

        const int character = addSection ("CHARACTER", 0);
        addKnob (character, ids::octFizz,  "Fizz",  "smooth sub / ring buzz");
        addKnob (character, ids::octGrit,  "Grit",  "analog saturation");
        addKnob (character, ids::octTone,  "Tone",  "darkens the octaves");
        addKnob (character, ids::octTrack, "Track", "pitch tracking filter");

        maxCellH = 210;
    }
};

//==============================================================================
class OverdrivePage : public PedalPage
{
public:
    explicit OverdrivePage (juce::AudioProcessorValueTreeState& s)
        : PedalPage (s, modules::Overdrive, "OVERDRIVE", "Tube Screamer style. Clean signal always passes underneath; the clipped mids ride on top.")
    {
        const int main = addSection ("MAIN", 0);
        addKnob (main, ids::tsDrive, "Drive");
        addKnob (main, ids::tsTone,  "Tone");
        addKnob (main, ids::tsLevel, "Level");
        addKnob (main, ids::tsMix,   "Mix", "dry / processed");

        const int pre = addSection ("PRE-EQ  (before the clipper)", 1);
        addKnob (pre, ids::tsLowCut,    "Low Cut",   "tightens the lows");
        addKnob (pre, ids::tsHump,      "Hump",      "where the mid hump sits");
        addKnob (pre, ids::tsHumpLevel, "Hump Level", "how loud the hump is", true);
        addKnob (pre, ids::tsMidGain,   "Mid Gain",  "boost / cut", true);
        addKnob (pre, ids::tsMidFreq,   "Mid Freq");
        addKnob (pre, ids::tsHighCut,   "High Cut",  "tames fizz");
    }
};

//==============================================================================
class FuzzPage : public PedalPage
{
public:
    explicit FuzzPage (juce::AudioProcessorValueTreeState& s)
        : PedalPage (s, modules::Fuzz, "FUZZ", ""),
          voiceSwitch (s, ids::fzVoice, { "Upper Mid", "Glare OD", "Lower Mid" }, theme::accentFor (modules::Fuzz)),
          customButton ("CUSTOM MODE", "CUSTOM MODE", theme::accentFor (modules::Fuzz), 13.5f, 5.0f)
    {
        headerHeight = 150;

        const int common = addSection ("CORE", 0);
        addKnob (common, ids::fzLevel, "Level");
        toneKnob = addKnob (common, ids::fzTone, "Tone");
        addKnob (common, ids::fzDist, "Distortion");

        styleSection = addSection ("", 0);
        crunch = addKnob (styleSection, ids::fzCrunch, "Crunch", "compression");
        scoop  = addKnob (styleSection, ids::fzScoop,  "Scoop",  "mid scoop / flat");
        glare  = addKnob (styleSection, ids::fzGlare,  "Glare",  "octave up + gate");
        blend  = addKnob (styleSection, ids::fzBlend,  "Blend",  "dry mixed in");
        low    = addKnob (styleSection, ids::fzLow,    "Low",    "bass boost / cut");
        high   = addKnob (styleSection, ids::fzHigh,   "High",   "treble boost / cut");
        bass   = addKnob (styleSection, ids::fzBass,   "Bass",   "weight of the low end");
        squash = addKnob (styleSection, ids::fzSquash, "Squash", "compression / sag");

        styleBox.addItemList ({ "Swollen Pickle", "Cathedral", "HM-2", "Big Boy" }, 1);
        styleBox.setColour (juce::ComboBox::outlineColourId, accent);
        styleBox.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (styleBox);
        styleAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, ids::fzStyle, styleBox);

        addAndMakeVisible (voiceSwitch);
        addAndMakeVisible (customButton);
        customAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, ids::fzCustom, customButton);

        styleBox.onChange = [this] { refreshStyle(); };
        refreshStyle();
    }

    void tick() override
    {
        // also follows host automation of the style / voice parameters
        const int st = currentStyle();
        if (st != shownStyle) refreshStyle();
    }

    void paint (juce::Graphics& g) override
    {
        PedalPage::paint (g);

        g.setColour (theme::textFaint);
        g.setFont (theme::font (10.5f, true, 0.12f));
        g.drawText ("STYLE", styleLabelRect, juce::Justification::centredLeft);

        if (currentStyle() == 1)
            g.drawText ("VOICE", voiceLabelRect, juce::Justification::centredLeft);
    }

protected:
    void layoutHeaderExtras (juce::Rectangle<int> area) override
    {
        auto row = area.withHeight (44);
        row.translate (0, 6);

        styleLabelRect = row.withHeight (13).translated (2, -16).withWidth (80);
        styleBox.setBounds (row.removeFromLeft (250));
        row.removeFromLeft (26);

        voiceLabelRect = juce::Rectangle<int> (row.getX() + 2, row.getY() - 16, 80, 13);
        voiceSwitch.setBounds (row.withWidth (360));
        customButton.setBounds (row.withWidth (210).expanded (5, 5));
    }

private:
    int currentStyle() const { return juce::jlimit (0, 3, juce::roundToInt (apvts.getRawParameterValue (ids::fzStyle)->load())); }

    void refreshStyle()
    {
        const int st = currentStyle();
        shownStyle = st;

        static const char* names[]  = { "SWOLLEN PICKLE", "CATHEDRAL", "HM-2", "BIG BOY" };
        static const char* blurbs[] = { "Big Muff style fuzz after the Way Huge Swollen Pickle MkII: huge sustain, smooth low end, scoopable mids.",
                                        "After the Spline Laboratories Cathedral: metal fuzz with a gating octave-up (Glare) and a 3-way voice.",
                                        "After the Boss HM-2 Heavy Metal: the Swedish chainsaw. Dist, Level and big Low / High colour EQs.",
                                        "Big Boy: a huge, bass-heavy, squashed wall of fuzz modelled on a reference recording. Bass sets the weight, Squash the sag." };

        subtitle = blurbs[st];
        sections[(size_t) styleSection]->name = juce::String (names[st]) + "  SPECIFICS";

        toneKnob->setVisible (st != 2);                       // HM-2: Low / High are its tone
        crunch->setVisible (st == 0);  scoop->setVisible (st == 0);
        glare->setVisible (st == 1);   blend->setVisible (st == 1);
        low->setVisible (st == 2);     high->setVisible (st == 2);
        bass->setVisible (st == 3);    squash->setVisible (st == 3);
        voiceSwitch.setVisible (st == 1);
        customButton.setVisible (st == 2);

        resized();
        repaint();
    }

    Segmented voiceSwitch;
    PedalButton customButton;
    juce::ComboBox styleBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> styleAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> customAttachment;

    Knob *toneKnob = nullptr, *crunch = nullptr, *scoop = nullptr, *glare = nullptr, *blend = nullptr, *low = nullptr, *high = nullptr, *bass = nullptr, *squash = nullptr;
    int styleSection = 0, shownStyle = -1;
    juce::Rectangle<int> styleLabelRect, voiceLabelRect;
};

//==============================================================================
class ChaosPage : public PedalPage
{
public:
    explicit ChaosPage (juce::AudioProcessorValueTreeState& s)
        : PedalPage (s, modules::Chaos, "CHAOS", "Inspired by a destructive pitch shifter: octave-up shifts, detune, random drift, glitch and crush.")
    {
        const int destruction = addSection ("DESTRUCTION", 0);
        addKnob (destruction, ids::chIntensity, "Intensity", "amount of destruction");
        addKnob (destruction, ids::chChaos,     "Chaos",     "random pitch + events");
        addKnob (destruction, ids::chStability, "Stability", "steady <> erratic");

        const int textures = addSection ("TEXTURES", 0);
        addKnob (textures, ids::chCrush,  "Crush",  "bits + sample rate");
        addKnob (textures, ids::chGlitch, "Glitch", "stutters + repeats");
        addKnob (textures, ids::chNoise,  "Noise",  "grit that follows you");

        const int blendSection = addSection ("BLEND", 0);
        addKnob (blendSection, ids::chMix, "Mix", "dry / wet");

        const int pitch = addSection ("PITCH SHIFT", 1);
        addToggle (pitch, ids::chShift1, "+1 OCT", "+1 OCT");
        addToggle (pitch, ids::chShift2, "+2 OCT", "+2 OCT");
        addKnob (pitch, ids::chRise,  "Rise",  "glide time");
        addKnob (pitch, ids::chPanic, "Panic", "detune to tritone");
        addKnob (pitch, ids::chSpeed, "Speed", "all-pass + AM");
    }
};

//==============================================================================
class PreampPage : public PedalPage
{
public:
    explicit PreampPage (juce::AudioProcessorValueTreeState& s)
        : PedalPage (s, modules::Preamp, "PREAMP",
                     "Four preamp voicings, from a transparent boost to a heavily driven stage. Mix blends the preamp with the untouched signal."),
          modeSwitch (s, ids::preMode, { "1  CLEAN", "2  WARM", "3  CRUNCH", "4  CRANKED" }, theme::accentFor (modules::Preamp))
    {
        headerHeight = 150;

        const int main = addSection ("PREAMP", 0);
        addKnob (main, ids::preDrive, "Drive", "pushes the gain stage");
        addKnob (main, ids::preTone,  "Tone",  "low <> high balance");
        addKnob (main, ids::preLevel, "Level");

        const int blend = addSection ("BLEND", 0);
        addKnob (blend, ids::preMix, "Mix", "dry / preamp");

        addAndMakeVisible (modeSwitch);
        maxCellH = 210;
    }

    void paint (juce::Graphics& g) override
    {
        PedalPage::paint (g);
        g.setColour (theme::textFaint);
        g.setFont (theme::font (10.5f, true, 0.12f));
        g.drawText ("MODE", modeLabelRect, juce::Justification::centredLeft);
    }

protected:
    void layoutHeaderExtras (juce::Rectangle<int> area) override
    {
        auto row = area.withHeight (44);
        row.translate (0, 6);
        modeLabelRect = juce::Rectangle<int> (row.getX() + 2, row.getY() - 16, 80, 13);
        modeSwitch.setBounds (row.withWidth (520));
    }

private:
    Segmented modeSwitch;
    juce::Rectangle<int> modeLabelRect;
};
