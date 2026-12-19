#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

//==============================================================================
// Look and feel: dark enclosure, accent-coloured knobs, LED footswitch buttons.
class PedalLookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                           float startAngle, float endAngle, juce::Slider& s) override
    {
        const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (4.0f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre  = bounds.getCentre();
        const float angle  = startAngle + pos * (endAngle - startAngle);
        const auto accent  = s.findColour (juce::Slider::rotarySliderFillColourId);

        // knob body
        const float body = radius * 0.70f;
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a3a44), centre.x, centre.y - body,
                                                 juce::Colour (0xff1c1c22), centre.x, centre.y + body, false));
        g.fillEllipse (centre.x - body, centre.y - body, body * 2.0f, body * 2.0f);
        g.setColour (juce::Colour (0xff0d0d10));
        g.drawEllipse (centre.x - body, centre.y - body, body * 2.0f, body * 2.0f, 1.2f);

        // track + value arc
        const float arcR = radius * 0.92f;
        juce::Path track;
        track.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
        g.setColour (juce::Colour (0xff33333d));
        g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        juce::Path value;
        value.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, startAngle, angle, true);
        g.setColour (accent);
        g.strokePath (value, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // pointer
        juce::Path pointer;
        pointer.addRoundedRectangle (-1.6f, -body * 0.92f, 3.2f, body * 0.50f, 1.2f);
        g.setColour (juce::Colours::white);
        g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre));
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool) override
    {
        const auto r      = b.getLocalBounds().toFloat().reduced (1.0f);
        const bool on     = b.getToggleState();
        const auto accent = b.findColour (juce::ToggleButton::tickColourId);

        g.setColour (on ? accent.withAlpha (0.18f) : juce::Colour (highlighted ? 0xff2d2d36 : 0xff25252d));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (on ? accent : juce::Colour (0xff4a4a55));
        g.drawRoundedRectangle (r, 6.0f, 1.5f);

        const auto led = juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ r.getX() + 17.0f, r.getCentreY() });
        if (on)
        {
            g.setColour (accent.withAlpha (0.35f));
            g.fillEllipse (led.expanded (4.0f));
        }
        g.setColour (on ? accent : juce::Colour (0xff3a3a44));
        g.fillEllipse (led);

        g.setColour (on ? juce::Colours::white : juce::Colour (0xff9a9aa6));
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (on ? "ON" : "BYPASS", r.withTrimmedLeft (32.0f), juce::Justification::centredLeft);
    }
};

//==============================================================================
class Knob : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState& apvts, const char* paramId,
          const juce::String& labelText, juce::Colour accent)
    {
        label.setText (labelText.toUpperCase(), juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        label.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        label.setColour (juce::Label::textColourId, juce::Colour (0xffb8b8c4));
        addAndMakeVisible (label);

        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 74, 16);
        slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
        slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
        slider.setColour (juce::Slider::textBoxTextColourId, juce::Colour (0xffe8e8f0));
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (slider);

        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId, slider);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        label.setBounds (r.removeFromTop (16));
        slider.setBounds (r);
    }

private:
    juce::Label  label;
    juce::Slider slider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

//==============================================================================
// One pedal: title, bypass footswitch and sections of knobs laid out on a grid.
class PedalPanel : public juce::Component
{
public:
    PedalPanel (juce::AudioProcessorValueTreeState& s, const juce::String& titleText, const juce::String& subtitleText,
                const char* onId, juce::Colour accentColour)
        : apvts (s), title (titleText), subtitle (subtitleText), accent (accentColour)
    {
        power.setColour (juce::ToggleButton::tickColourId, accent);
        addAndMakeVisible (power);
        powerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, onId, power);
    }

    void addSection (const juce::String& name, int columns,
                     std::initializer_list<std::pair<const char*, const char*>> knobList)
    {
        auto sec = std::make_unique<Section>();
        sec->name = name;
        sec->columns = columns;
        for (auto& k : knobList)
        {
            sec->knobs.push_back (std::make_unique<Knob> (apvts, k.first, k.second, accent));
            addAndMakeVisible (*sec->knobs.back());
        }
        sections.push_back (std::move (sec));
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (1.0f);

        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1f1f26), 0.0f, 0.0f,
                                                 juce::Colour (0xff17171c), 0.0f, r.getBottom(), false));
        g.fillRoundedRectangle (r, 12.0f);
        g.setColour (juce::Colour (0xff2e2e38));
        g.drawRoundedRectangle (r, 12.0f, 1.2f);

        // accent stripe
        juce::Path stripe;
        stripe.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), 6.0f, 3.0f, 3.0f, true, true, false, false);
        g.setColour (accent);
        g.fillPath (stripe);

        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
        g.drawText (title, titleArea.removeFromTop (30), juce::Justification::centredLeft);
        g.setColour (juce::Colour (0xff8c8c99));
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (subtitle, titleArea, juce::Justification::topLeft);

        for (auto& sec : sections)
        {
            if (sec->name.isEmpty()) continue;
            g.setColour (accent.withAlpha (0.85f));
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText (sec->name, sec->titleBounds, juce::Justification::centredLeft);
            g.setColour (juce::Colour (0xff2e2e38));
            g.drawHorizontalLine (sec->titleBounds.getCentreY(),
                                  (float) sec->titleBounds.getX() + 8.0f + (float) juce::GlyphArrangement::getStringWidthInt (juce::FontOptions (11.0f, juce::Font::bold), sec->name) + 8.0f,
                                  (float) sec->titleBounds.getRight());
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14);
        r.removeFromTop (6);

        auto head = r.removeFromTop (58);
        power.setBounds (head.removeFromRight (96).withSizeKeepingCentre (96, 30));
        titleArea = head;
        titleArea.setTop (head.getY() + 4);
        r.removeFromTop (4);

        constexpr int titleH = 20;
        int rowsTotal = 0, titles = 0;
        for (auto& sec : sections)
        {
            rowsTotal += ((int) sec->knobs.size() + sec->columns - 1) / sec->columns;
            if (sec->name.isNotEmpty()) ++titles;
        }

        const float rowH = (float) (r.getHeight() - titles * titleH) / (float) juce::jmax (1, rowsTotal);
        float y = (float) r.getY();

        for (auto& sec : sections)
        {
            if (sec->name.isNotEmpty())
            {
                sec->titleBounds = { r.getX(), (int) y, r.getWidth(), titleH };
                y += (float) titleH;
            }

            const int n = (int) sec->knobs.size();
            const float cellW = (float) r.getWidth() / (float) sec->columns;

            for (int i = 0; i < n; ++i)
            {
                const int row = i / sec->columns, col = i % sec->columns;
                const int inRow = juce::jmin (sec->columns, n - row * sec->columns);
                const float x0 = (float) r.getX() + (float) (sec->columns - inRow) * cellW * 0.5f;   // centre partial rows

                // Knobs have a fixed maximum size and sit in the middle of their grid cell, so every
                // pedal looks the same no matter how many rows or columns it has.
                const auto cell = juce::Rectangle<float> (x0 + (float) col * cellW, y + (float) row * rowH, cellW, rowH).toNearestInt();
                sec->knobs[(size_t) i]->setBounds (cell.withSizeKeepingCentre (juce::jmin (cell.getWidth(), 104),
                                                                               juce::jmin (cell.getHeight(), 122)));
            }

            y += rowH * (float) (((n + sec->columns - 1) / sec->columns));
        }
    }

private:
    struct Section
    {
        juce::String name;
        int columns = 3;
        juce::Rectangle<int> titleBounds;
        std::vector<std::unique_ptr<Knob>> knobs;
    };

    juce::AudioProcessorValueTreeState& apvts;
    juce::String title, subtitle;
    juce::Colour accent;
    juce::Rectangle<int> titleArea;
    juce::ToggleButton power;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAttachment;
    std::vector<std::unique_ptr<Section>> sections;
};

//==============================================================================
class ChaosPedalsEditor : public juce::AudioProcessorEditor
{
public:
    explicit ChaosPedalsEditor (ChaosPedalsProcessor&);
    ~ChaosPedalsEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    PedalLookAndFeel laf;   // declared first so it outlives every child component

    PedalPanel octaver, overdrive, chaos;
    Knob inKnob, outKnob;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChaosPedalsEditor)
};
