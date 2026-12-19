#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "Theme.h"

//==============================================================================
// Rotary knob with a name above it, the value box below it and an optional tiny hint line.
class Knob : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState& apvts, const char* paramId, const juce::String& labelText,
          juce::Colour accent, const juce::String& hintText = {}, bool bipolar = false)
    {
        nameLabel.setText (labelText.toUpperCase(), juce::dontSendNotification);
        nameLabel.setJustificationType (juce::Justification::centred);
        nameLabel.setFont (theme::font (12.0f, true, 0.07f));
        nameLabel.setColour (juce::Label::textColourId, theme::textDim);
        nameLabel.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (nameLabel);

        hintLabel.setText (hintText, juce::dontSendNotification);
        hintLabel.setJustificationType (juce::Justification::centred);
        hintLabel.setFont (theme::font (10.5f));
        hintLabel.setColour (juce::Label::textColourId, theme::textFaint);
        hintLabel.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (hintLabel);
        hasHint = hintText.isNotEmpty();

        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 86, 20);
        slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
        slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
        slider.getProperties().set ("bipolar", bipolar);
        addAndMakeVisible (slider);

        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, paramId, slider);
    }

    // Pages keep every knob the same size by reserving the hint line even when empty;
    // the header knobs switch that off.
    bool reserveHint = true;

    void resized() override
    {
        auto r = getLocalBounds();
        nameLabel.setBounds (r.removeFromTop (20));
        { auto hintArea = reserveHint ? r.removeFromBottom (15) : juce::Rectangle<int>(); hintLabel.setBounds (hasHint ? hintArea : juce::Rectangle<int>()); }
        slider.setBounds (r);
    }

private:
    juce::Label  nameLabel, hintLabel;
    juce::Slider slider;
    bool hasHint = false;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

//==============================================================================
// Small glowing LED that doubles as an on/off toggle (used in the chain strip).
class LedToggle : public juce::ToggleButton
{
public:
    explicit LedToggle (juce::Colour c) : accent (c)
    {
        setClickingTogglesState (true);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip ("Switch this pedal on / off");
    }

    void setBrightness (float b)
    {
        b = juce::jlimit (0.0f, 1.0f, b);
        if (std::abs (b - brightness) > 0.01f) { brightness = b; repaint(); }
    }

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        using namespace juce;

        const auto c = getLocalBounds().toFloat().getCentre();
        Rectangle<float> led (15.0f, 15.0f);
        led.setCentre (c);

        const bool on = getToggleState();

        if (on)
        {
            g.setColour (accent.withAlpha (0.10f * brightness));
            g.fillEllipse (led.expanded (9.0f));
            g.setColour (accent.withAlpha (0.22f * brightness));
            g.fillEllipse (led.expanded (4.5f));
        }

        g.setColour (on ? accent.withMultipliedBrightness (0.40f + 0.60f * brightness) : Colour (0xff383843));
        g.fillEllipse (led);
        g.setColour (Colours::black.withAlpha (0.55f));
        g.drawEllipse (led, 1.2f);

        if (on)
        {
            g.setColour (Colours::white.withAlpha (0.55f * brightness));
            g.fillEllipse (led.reduced (4.6f).translated (-1.2f, -1.4f).withSizeKeepingCentre (3.6f, 3.6f));
        }

        if (over)
        {
            g.setColour (Colours::white.withAlpha (0.35f));
            g.drawEllipse (led.expanded (2.5f), 1.2f);
        }
    }

private:
    juce::Colour accent;
    float brightness = 1.0f;
};

//==============================================================================
// Big pill / footswitch style toggle with an LED. Used for the ON/BYPASS switch of each pedal and
// for latching buttons such as Chaos +1 OCT / +2 OCT.
class PedalButton : public juce::ToggleButton
{
public:
    PedalButton (const juce::String& onLabel, const juce::String& offLabel, juce::Colour c,
                 float fontHeight = 15.0f, float glowMarginPx = 6.0f)
        : onText (onLabel), offText (offLabel), accent (c), fontH (fontHeight), margin (glowMarginPx)
    {
        setClickingTogglesState (true);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        using namespace juce;

        const auto r = getLocalBounds().toFloat().reduced (margin);
        const bool on = getToggleState();
        const float corner = jmin (12.0f, r.getHeight() * 0.30f);

        if (on)
        {
            for (int i = 3; i >= 1; --i)
            {
                g.setColour (accent.withAlpha (0.045f * (float) (4 - i)));
                g.fillRoundedRectangle (r.expanded ((float) i * 2.0f), corner + (float) i * 2.0f);
            }

            g.setGradientFill (ColourGradient (accent.withAlpha (0.34f), 0.0f, r.getY(),
                                               accent.withAlpha (0.10f), 0.0f, r.getBottom(), false));
        }
        else
        {
            g.setGradientFill (ColourGradient (Colour (over ? 0xff2d2d38 : 0xff262630), 0.0f, r.getY(),
                                               Colour (0xff1b1b22), 0.0f, r.getBottom(), false));
        }

        g.fillRoundedRectangle (r, corner);

        g.setColour (on ? accent : Colour (over ? 0xff505060 : 0xff3a3a47));
        g.drawRoundedRectangle (r, corner, on ? 1.8f : 1.3f);

        if (down)
        {
            g.setColour (Colours::black.withAlpha (0.18f));
            g.fillRoundedRectangle (r, corner);
        }

        // LED
        const float d = jmin (13.0f, r.getHeight() * 0.28f);
        Rectangle<float> led (d, d);
        led.setCentre (r.getX() + r.getHeight() * 0.52f, r.getCentreY());

        if (on)
        {
            g.setColour (accent.withAlpha (0.20f));
            g.fillEllipse (led.expanded (6.0f));
            g.setColour (accent.withAlpha (0.30f));
            g.fillEllipse (led.expanded (3.0f));
        }

        g.setColour (on ? accent : Colour (0xff3a3a46));
        g.fillEllipse (led);
        g.setColour (Colours::black.withAlpha (0.5f));
        g.drawEllipse (led, 1.1f);

        g.setColour (on ? Colours::white : Colour (0xffa0a0ae));
        g.setFont (theme::font (fontH, true, 0.08f));
        g.drawText (on ? onText : offText, r.withTrimmedLeft (r.getHeight() * 0.95f).toNearestInt(), Justification::centred);
    }

private:
    juce::String onText, offText;
    juce::Colour accent;
    float fontH, margin;
};

//==============================================================================
// Segmented switch bound to a choice parameter (used for the Cathedral voice).
class Segmented : public juce::Component
{
public:
    Segmented (juce::AudioProcessorValueTreeState& apvts, const char* paramId, juce::StringArray items, juce::Colour c)
        : names (std::move (items)), accent (c)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);

        auto* p = apvts.getParameter (paramId);
        jassert (p != nullptr);
        attachment = std::make_unique<juce::ParameterAttachment> (*p, [this] (float v)
        {
            selected = juce::jlimit (0, names.size() - 1, juce::roundToInt (v));
            repaint();
        });
        attachment->sendInitialUpdate();
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;

        const auto r = getLocalBounds().toFloat().reduced (1.5f);
        g.setColour (Colour (0xff17171d));
        g.fillRoundedRectangle (r, 9.0f);
        g.setColour (Colour (0xff343440));
        g.drawRoundedRectangle (r, 9.0f, 1.3f);

        const float segW = r.getWidth() / (float) names.size();

        for (int i = 0; i < names.size(); ++i)
        {
            const auto seg = Rectangle<float> (r.getX() + segW * (float) i, r.getY(), segW, r.getHeight()).reduced (3.0f);
            const bool on = i == selected;

            if (on)
            {
                g.setColour (accent.withAlpha (0.22f));
                g.fillRoundedRectangle (seg.expanded (2.0f), 8.0f);
                g.setGradientFill (ColourGradient (accent.withAlpha (0.95f), 0.0f, seg.getY(),
                                                   accent.withMultipliedBrightness (0.75f), 0.0f, seg.getBottom(), false));
                g.fillRoundedRectangle (seg, 7.0f);
            }

            g.setColour (on ? Colour (0xff0e0e12) : theme::textDim);
            g.setFont (theme::font (13.5f, true, 0.03f));
            g.drawText (names[i], seg.toNearestInt(), Justification::centred);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int idx = juce::jlimit (0, names.size() - 1, (int) (e.position.x / ((float) getWidth() / (float) names.size())));
        attachment->setValueAsCompleteGesture ((float) idx);
    }

private:
    juce::StringArray names;
    juce::Colour accent;
    int selected = 0;
    std::unique_ptr<juce::ParameterAttachment> attachment;
};

//==============================================================================
// Segmented peak meter (vertical).
class LevelMeter : public juce::Component
{
public:
    // Call at the UI rate (about 30 Hz) with the linear peak since the last call.
    void pushPeak (float linearPeak)
    {
        const float db = juce::Decibels::gainToDecibels (linearPeak, -90.0f);

        if (db > levelDb) levelDb = db;                       // instant attack
        else              levelDb += (db - levelDb) * 0.14f;  // smooth release

        if (db >= holdDb)             { holdDb = db; holdFrames = 28; }
        else if (holdFrames > 0)      --holdFrames;
        else                          holdDb -= 1.1f;

        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;

        const auto r = getLocalBounds().toFloat();
        g.setColour (Colour (0xff131318));
        g.fillRoundedRectangle (r, 3.0f);

        constexpr float minDb = -54.0f, maxDb = 3.0f;
        const float segH = 3.0f, gap = 1.5f;
        const int numSegs = (int) ((r.getHeight() - 4.0f) / (segH + gap));

        for (int i = 0; i < numSegs; ++i)
        {
            const float frac = (float) i / (float) (numSegs - 1);
            const float segDb = minDb + frac * (maxDb - minDb);
            const float y = r.getBottom() - 2.0f - (float) (i + 1) * (segH + gap) + gap;

            const Colour col = segDb > -1.0f ? Colour (0xffff4d5e) : segDb > -6.0f ? Colour (0xffffb347) : Colour (0xff3ddc84);
            const bool lit = segDb <= levelDb;

            g.setColour (lit ? col : col.withAlpha (0.12f));
            g.fillRect (r.getX() + 2.0f, y, r.getWidth() - 4.0f, segH);
        }

        if (holdDb > minDb)
        {
            const float frac = jlimit (0.0f, 1.0f, (holdDb - minDb) / (maxDb - minDb));
            const float y = r.getBottom() - 2.0f - frac * (float) numSegs * (segH + gap);
            g.setColour (holdDb > -1.0f ? Colour (0xffff4d5e) : Colours::white.withAlpha (0.85f));
            g.fillRect (r.getX() + 1.0f, y, r.getWidth() - 2.0f, 1.6f);
        }
    }

private:
    float levelDb = -90.0f, holdDb = -90.0f;
    int holdFrames = 0;
};

//==============================================================================
// Live open / closed display for the noise gate page.
class GateIndicator : public juce::Component
{
public:
    explicit GateIndicator (juce::Colour c) : accent (c) {}

    void setState (float newGain, bool newGateOn)
    {
        newGain = juce::jlimit (0.0f, 1.0f, newGain);
        if (std::abs (newGain - gain) > 0.004f || newGateOn != gateOn)
        {
            gain = newGain;
            gateOn = newGateOn;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;

        const auto r = getLocalBounds().toFloat().reduced (2.0f);
        g.setGradientFill (ColourGradient (Colour (0xff1f1f28), 0.0f, r.getY(), Colour (0xff17171d), 0.0f, r.getBottom(), false));
        g.fillRoundedRectangle (r, 12.0f);
        g.setColour (Colour (0xff2e2e3a));
        g.drawRoundedRectangle (r, 12.0f, 1.3f);

        const bool open = gateOn && gain > 0.5f;
        const float bright = gateOn ? gain : 0.0f;

        // LED
        Rectangle<float> led (26.0f, 26.0f);
        led.setCentre (r.getX() + 42.0f, r.getCentreY() - 8.0f);
        if (gateOn)
        {
            g.setColour (accent.withAlpha (0.10f + 0.20f * bright));
            g.fillEllipse (led.expanded (14.0f));
            g.setColour (accent.withAlpha (0.25f * bright));
            g.fillEllipse (led.expanded (7.0f));
        }
        g.setColour (gateOn ? accent.withMultipliedBrightness (0.35f + 0.65f * bright) : Colour (0xff383843));
        g.fillEllipse (led);
        g.setColour (Colours::black.withAlpha (0.5f));
        g.drawEllipse (led, 1.4f);

        // text
        g.setColour (open ? theme::text : theme::textDim);
        g.setFont (theme::font (24.0f, true, 0.08f));
        g.drawText (! gateOn ? "BYPASSED" : (open ? "OPEN" : "CLOSED"),
                    Rectangle<float> (r.getX() + 76.0f, led.getY() - 8.0f, r.getWidth() - 90.0f, 42.0f).toNearestInt(),
                    Justification::centredLeft);

        // gain bar
        const auto bar = Rectangle<float> (r.getX() + 22.0f, r.getBottom() - 38.0f, r.getWidth() - 44.0f, 10.0f);
        g.setColour (Colour (0xff101015));
        g.fillRoundedRectangle (bar, 5.0f);
        if (gateOn && gain > 0.002f)
        {
            g.setColour (accent.withAlpha (0.25f));
            g.fillRoundedRectangle (bar.withWidth (jmax (10.0f, bar.getWidth() * gain)).expanded (0.0f, 2.0f), 6.0f);
            g.setColour (accent);
            g.fillRoundedRectangle (bar.withWidth (jmax (10.0f, bar.getWidth() * gain)), 5.0f);
        }

        g.setColour (theme::textFaint);
        g.setFont (theme::font (10.5f, true, 0.1f));
        g.drawText ("GAIN", Rectangle<float> (bar.getX(), bar.getBottom() + 3.0f, 60.0f, 14.0f).toNearestInt(), Justification::centredLeft);
    }

private:
    juce::Colour accent;
    float gain = 1.0f;
    bool gateOn = false;
};
