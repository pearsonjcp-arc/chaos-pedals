#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "../Modules.h"
#include "../Parameters.h"

//==============================================================================
// Colours, fonts and the look-and-feel shared by every widget.
namespace theme
{
    inline const juce::Colour bg        { 0xff0b0b0f };
    inline const juce::Colour panelTop  { 0xff1c1c24 };
    inline const juce::Colour panelBot  { 0xff131318 };
    inline const juce::Colour outline   { 0xff2b2b36 };
    inline const juce::Colour text      { 0xffecedf4 };
    inline const juce::Colour textDim   { 0xff9a9ba9 };
    inline const juce::Colour textFaint { 0xff64646f };
    inline const juce::Colour neutral   { 0xff8f93f5 };

    inline juce::Colour accentFor (int module)
    {
        switch (module)
        {
            case modules::Gate:      return juce::Colour (0xff4dd0e1);   // teal
            case modules::Octaver:   return juce::Colour (0xffe8a838);   // amber
            case modules::Overdrive: return juce::Colour (0xff56c96b);   // green
            case modules::Fuzz:      return juce::Colour (0xffb27cff);   // violet
            case modules::Chaos:     return juce::Colour (0xffec4a62);   // red
            case modules::Preamp:    return juce::Colour (0xff5aa9ff);   // blue
            default:                 return neutral;
        }
    }

    inline const char* onParamId (int module)
    {
        switch (module)
        {
            case modules::Gate:      return ids::gateOn;
            case modules::Octaver:   return ids::octOn;
            case modules::Overdrive: return ids::tsOn;
            case modules::Fuzz:      return ids::fzOn;
            case modules::Chaos:     return ids::chOn;
            case modules::Preamp:    return ids::preOn;
            default:                 return ids::tsOn;
        }
    }

    inline juce::Font font (float height, bool bold = false, float kerning = 0.0f)
    {
        return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain).withKerningFactor (kerning));
    }
}

//==============================================================================
class PedalLookAndFeel : public juce::LookAndFeel_V4
{
public:
    PedalLookAndFeel()
    {
        using namespace juce;

        setColour (ResizableWindow::backgroundColourId, theme::bg);

        setColour (Slider::textBoxTextColourId,       theme::text);
        setColour (Slider::textBoxOutlineColourId,    Colours::transparentBlack);
        setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
        setColour (Slider::textBoxHighlightColourId,  theme::neutral.withAlpha (0.4f));
        setColour (Label::textColourId,               theme::text);
        setColour (TextEditor::backgroundColourId,    Colour (0xff111116));
        setColour (TextEditor::textColourId,          theme::text);
        setColour (TextEditor::outlineColourId,       theme::outline);
        setColour (TextEditor::focusedOutlineColourId, theme::neutral);
        setColour (CaretComponent::caretColourId,     theme::text);

        setColour (ComboBox::backgroundColourId,      Colour (0xff1b1b23));
        setColour (ComboBox::textColourId,            theme::text);
        setColour (ComboBox::outlineColourId,         theme::outline);
        setColour (ComboBox::arrowColourId,           theme::textDim);

        setColour (PopupMenu::backgroundColourId,            Colour (0xff17171d));
        setColour (PopupMenu::textColourId,                  theme::text);
        setColour (PopupMenu::highlightedBackgroundColourId, Colour (0xff2c2c3a));
        setColour (PopupMenu::highlightedTextColourId,       Colours::white);
    }

    juce::Font getLabelFont (juce::Label&) override          { return theme::font (13.0f); }
    juce::Font getComboBoxFont (juce::ComboBox&) override    { return theme::font (16.0f, true, 0.03f); }
    juce::Font getPopupMenuFont() override                   { return theme::font (15.5f); }

    juce::Label* createSliderTextBox (juce::Slider& s) override
    {
        auto* l = juce::LookAndFeel_V4::createSliderTextBox (s);
        l->setFont (theme::font (13.5f, true));
        l->setJustificationType (juce::Justification::centred);
        return l;
    }

    //--------------------------------------------------------------------------
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                           float startAngle, float endAngle, juce::Slider& s) override
    {
        using namespace juce;

        const auto bounds  = Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (3.0f);
        const float radius = jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre  = bounds.getCentre();
        const float angle  = startAngle + pos * (endAngle - startAngle);
        const auto accent  = s.findColour (Slider::rotarySliderFillColourId);
        const bool hot     = s.isMouseOverOrDragging();
        const bool bipolar = (bool) s.getProperties().getWithDefault ("bipolar", false);

        const float arcR   = radius * 0.91f;
        const float stroke = jmax (3.0f, radius * 0.075f);
        const PathStrokeType round (stroke, PathStrokeType::curved, PathStrokeType::rounded);

        // --- track ---------------------------------------------------------------
        Path track;
        track.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
        g.setColour (Colour (0xff272731));
        g.strokePath (track, round);

        // --- value arc with a soft glow -----------------------------------------
        float from = startAngle, to = angle;
        if (bipolar)
        {
            from = (startAngle + endAngle) * 0.5f;
            if (to < from) std::swap (from, to);
        }

        if (to - from > 0.004f)
        {
            Path v;
            v.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, from, to, true);

            g.setColour (accent.withAlpha (hot ? 0.20f : 0.12f));
            g.strokePath (v, PathStrokeType (stroke * 2.8f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (accent.withAlpha (0.30f));
            g.strokePath (v, PathStrokeType (stroke * 1.8f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (accent);
            g.strokePath (v, round);
        }

        // --- body ----------------------------------------------------------------
        const float body = radius * 0.70f;
        Path bodyPath;
        bodyPath.addEllipse (centre.x - body, centre.y - body, body * 2.0f, body * 2.0f);

        DropShadow (Colours::black.withAlpha (0.6f), (int) (radius * 0.40f), { 0, (int) (radius * 0.12f) }).drawForPath (g, bodyPath);

        g.setGradientFill (ColourGradient (Colour (0xff484855), centre.x - body * 0.5f, centre.y - body,
                                           Colour (0xff16161b), centre.x + body * 0.5f, centre.y + body, false));
        g.fillPath (bodyPath);

        g.setColour (Colour (0xff09090c));
        g.drawEllipse (centre.x - body, centre.y - body, body * 2.0f, body * 2.0f, 1.5f);
        g.setColour (Colours::white.withAlpha (hot ? 0.16f : 0.09f));
        g.drawEllipse (centre.x - body + 1.6f, centre.y - body + 1.6f, body * 2.0f - 3.2f, body * 2.0f - 3.2f, 1.0f);

        const float cap = body * 0.60f;
        g.setGradientFill (ColourGradient (Colour (0xff2b2b35), centre.x, centre.y - cap,
                                           Colour (0xff1a1a20), centre.x, centre.y + cap, false));
        g.fillEllipse (centre.x - cap, centre.y - cap, cap * 2.0f, cap * 2.0f);
        g.setColour (Colour (0xff0d0d10));
        g.drawEllipse (centre.x - cap, centre.y - cap, cap * 2.0f, cap * 2.0f, 1.0f);

        // --- pointer ---------------------------------------------------------------
        Path pointer;
        pointer.startNewSubPath (0.0f, -body * 0.34f);
        pointer.lineTo (0.0f, -body * 0.93f);
        g.setColour (Colours::white);
        g.strokePath (pointer, PathStrokeType (jmax (2.4f, radius * 0.06f), PathStrokeType::curved, PathStrokeType::rounded),
                      AffineTransform::rotation (angle).translated (centre));
    }

    //--------------------------------------------------------------------------
    void drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box) override
    {
        using namespace juce;

        const auto r = Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (1.5f);
        const auto accent = box.findColour (ComboBox::outlineColourId);
        const bool hot = box.isMouseOver (true) || box.isPopupActive();

        if (hot)
        {
            g.setColour (accent.withAlpha (0.12f));
            g.fillRoundedRectangle (r.expanded (2.0f), 11.0f);
        }

        g.setGradientFill (ColourGradient (Colour (0xff25252f), 0.0f, r.getY(), Colour (0xff1a1a21), 0.0f, r.getBottom(), false));
        g.fillRoundedRectangle (r, 9.0f);
        g.setColour (accent.withAlpha (hot ? 1.0f : 0.75f));
        g.drawRoundedRectangle (r, 9.0f, 1.6f);

        // chevron
        const float cx = r.getRight() - 22.0f, cy = r.getCentreY();
        Path chevron;
        chevron.startNewSubPath (cx - 5.5f, cy - 2.5f);
        chevron.lineTo (cx, cy + 3.0f);
        chevron.lineTo (cx + 5.5f, cy - 2.5f);
        g.setColour (accent);
        g.strokePath (chevron, PathStrokeType (2.2f, PathStrokeType::curved, PathStrokeType::rounded));
    }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (16, 1, box.getWidth() - 48, box.getHeight() - 2);
        label.setFont (getComboBoxFont (box));
    }
};
