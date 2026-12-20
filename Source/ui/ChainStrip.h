#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "Theme.h"
#include "Widgets.h"

//==============================================================================
// "IN -> [pedal] -> [pedal] -> ... -> OUT". Click a tile to select it, click its LED to switch the
// pedal on or off, drag a tile sideways to change the order of the signal chain.
class ChainStrip : public juce::Component, private juce::Timer
{
public:
    std::function<void (int module)> onSelect;
    std::function<void (const modules::Order&)> onOrderChanged;

    explicit ChainStrip (juce::AudioProcessorValueTreeState& apvts)
    {
        for (int m = 0; m < modules::Count; ++m)
        {
            leds[(size_t) m] = std::make_unique<LedToggle> (theme::accentFor (m));
            addAndMakeVisible (*leds[(size_t) m]);
            attachments[(size_t) m] = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, theme::onParamId (m), *leds[(size_t) m]);
            leds[(size_t) m]->onStateChange = [this] { repaint(); };
        }

        order = modules::defaultOrder;
    }

    ~ChainStrip() override { stopTimer(); }

    //--------------------------------------------------------------------------
    void setSelected (int module)
    {
        selected = module;
        repaint();
    }

    // Take a new order from outside (session load, another editor...). Ignored while the user is dragging.
    void setOrder (const modules::Order& newOrder, bool snap = false)
    {
        if (dragging || ! modules::isValid (newOrder))
            return;

        order = newOrder;

        if (snap || ! isShowing())
            snapAll();
        else
            startTimerHz (60);

        repaint();
    }

    const modules::Order& getOrder() const { return order; }

    void setGateGain (float g)
    {
        if (std::abs (g - gateGain) > 0.004f)
        {
            gateGain = g;
            leds[(size_t) modules::Gate]->setBrightness (0.25f + 0.75f * g);
            repaint();
        }
    }

    //--------------------------------------------------------------------------
    // Dragging. The mouse handlers use these; they are public so the snapshot tool can show a drag in progress.
    void beginDragging (int module)
    {
        pressedModule = module;
        dragging = true;
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        leds[(size_t) module]->toFront (false);
        startTimerHz (60);
    }

    void dragTo (float tileLeft)
    {
        if (! dragging) return;

        posX[(size_t) pressedModule] = juce::jlimit (slotX (0) - 24.0f, slotX (modules::Count - 1) + 24.0f, tileLeft);

        const int idx = juce::jlimit (0, modules::Count - 1, juce::roundToInt ((posX[(size_t) pressedModule] - padX) / (tileW + gap)));
        if (idx != indexOf (pressedModule))
            moveTo (pressedModule, idx);

        updateLeds();
        repaint();
    }

    void endDragging()
    {
        if (! dragging) return;

        dragging = false;
        pressedModule = -1;
        setMouseCursor (juce::MouseCursor::NormalCursor);
        startTimerHz (60);

        if (onOrderChanged)
            onOrderChanged (order);
    }

    float getSlotLeft (int index) const { return slotX (index); }

    //--------------------------------------------------------------------------
    void resized() override
    {
        padX = 74.0f;
        gap  = 38.0f;
        tileW = ((float) getWidth() - 2.0f * padX - (float) (modules::Count - 1) * gap) / (float) modules::Count;
        tileH = juce::jmin (76.0f, (float) getHeight() - 6.0f);
        tileY = ((float) getHeight() - tileH) * 0.5f;
        snapAll();
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int h = moduleAt (e.position);
        if (h != hovered) { hovered = h; repaint(); }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        if (hovered != -1) { hovered = -1; repaint(); }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        pressedModule = moduleAt (e.position);
        if (pressedModule < 0) return;

        dragOffset = e.position.x - posX[(size_t) pressedModule];
        dragStartX = e.position.x;

        if (onSelect) onSelect (pressedModule);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (pressedModule < 0) return;

        if (! dragging && std::abs (e.position.x - dragStartX) > 5.0f)
            beginDragging (pressedModule);

        if (dragging)
            dragTo (e.position.x - dragOffset);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragging) endDragging();
        pressedModule = -1;
    }

    //--------------------------------------------------------------------------
    void paint (juce::Graphics& g) override
    {
        using namespace juce;

        const float cy = tileY + tileH * 0.5f;

        // --- signal flow ---------------------------------------------------------
        const float inX = padX * 0.5f - 4.0f, outX = (float) getWidth() - padX * 0.5f + 4.0f;
        g.setColour (Colour (0xff2a2a35));
        g.drawLine (inX, cy, outX, cy, 2.0f);

        auto chevron = [&] (float x)
        {
            Path p;
            p.startNewSubPath (x - 4.0f, cy - 6.0f);
            p.lineTo (x + 3.0f, cy);
            p.lineTo (x - 4.0f, cy + 6.0f);
            g.setColour (Colour (0xff6b6b7c));
            g.strokePath (p, PathStrokeType (2.2f, PathStrokeType::curved, PathStrokeType::rounded));
        };

        chevron (padX - gap * 0.5f - 6.0f);
        for (int i = 0; i < modules::Count - 1; ++i)
            chevron (slotX (i) + tileW + gap * 0.5f);
        chevron (slotX (modules::Count - 1) + tileW + gap * 0.5f - 0.0f);

        drawJack (g, inX, cy, "IN");
        drawJack (g, outX, cy, "OUT");

        // --- where the dragged tile will land -------------------------------------
        if (dragging && pressedModule >= 0)
        {
            const auto slot = Rectangle<float> (slotX (indexOf (pressedModule)), tileY, tileW, tileH);
            const auto accent = theme::accentFor (pressedModule);
            Path outline;
            outline.addRoundedRectangle (slot.reduced (1.0f), 12.0f);
            Path dashed;
            const float dashes[] = { 6.0f, 5.0f };
            PathStrokeType (1.6f).createDashedStroke (dashed, outline, dashes, 2);
            g.setColour (accent.withAlpha (0.85f));
            g.fillPath (dashed);
            g.setColour (accent.withAlpha (0.07f));
            g.fillRoundedRectangle (slot, 12.0f);
        }

        // --- tiles ----------------------------------------------------------------
        for (int m = 0; m < modules::Count; ++m)
            if (! (dragging && m == pressedModule))
                drawTile (g, m, false);

        if (dragging && pressedModule >= 0)
            drawTile (g, pressedModule, true);
    }

private:
    //--------------------------------------------------------------------------
    float slotX (int index) const { return padX + (float) index * (tileW + gap); }

    int indexOf (int module) const
    {
        for (int i = 0; i < modules::Count; ++i)
            if (order[(size_t) i] == module) return i;
        return 0;
    }

    void moveTo (int module, int newIndex)
    {
        std::vector<int> v (order.begin(), order.end());
        v.erase (std::find (v.begin(), v.end(), module));
        v.insert (v.begin() + newIndex, module);
        std::copy (v.begin(), v.end(), order.begin());
        startTimerHz (60);
    }

    int moduleAt (juce::Point<float> p) const
    {
        for (int m = 0; m < modules::Count; ++m)
            if (juce::Rectangle<float> (posX[(size_t) m], tileY, tileW, tileH).contains (p))
                return m;
        return -1;
    }

    void snapAll()
    {
        for (int m = 0; m < modules::Count; ++m)
            posX[(size_t) m] = slotX (indexOf (m));
        updateLeds();
    }

    void updateLeds()
    {
        for (int m = 0; m < modules::Count; ++m)
        {
            const juce::Rectangle<float> tile (posX[(size_t) m], tileY, tileW, tileH);
            leds[(size_t) m]->setBounds (juce::Rectangle<int> (juce::roundToInt (tile.getRight() - 40.0f),
                                                                juce::roundToInt (tile.getCentreY() - 16.0f), 32, 32));
        }
    }

    void timerCallback() override
    {
        bool moving = false;

        for (int m = 0; m < modules::Count; ++m)
        {
            if (dragging && m == pressedModule) continue;

            const float target = slotX (indexOf (m));
            const float d = target - posX[(size_t) m];

            if (std::abs (d) > 0.4f) { posX[(size_t) m] += d * 0.30f; moving = true; }
            else                     posX[(size_t) m] = target;
        }

        lift += ((dragging ? 1.0f : 0.0f) - lift) * 0.32f;
        const bool lifting = std::abs (lift - (dragging ? 1.0f : 0.0f)) > 0.01f;

        updateLeds();
        repaint();

        if (! moving && ! dragging && ! lifting)
        {
            lift = 0.0f;
            stopTimer();
        }
    }

    //--------------------------------------------------------------------------
    static void drawJack (juce::Graphics& g, float x, float cy, const char* label)
    {
        using namespace juce;

        g.setColour (Colour (0xff1b1b23));
        g.fillEllipse (x - 11.0f, cy - 11.0f, 22.0f, 22.0f);
        g.setColour (Colour (0xff4a4a58));
        g.drawEllipse (x - 11.0f, cy - 11.0f, 22.0f, 22.0f, 2.0f);
        g.setColour (Colour (0xff0b0b0f));
        g.fillEllipse (x - 4.0f, cy - 4.0f, 8.0f, 8.0f);

        g.setColour (theme::textDim);
        g.setFont (theme::font (11.0f, true, 0.12f));
        g.drawText (label, Rectangle<float> (x - 24.0f, cy + 14.0f, 48.0f, 14.0f).toNearestInt(), Justification::centred);
    }

    void drawTile (juce::Graphics& g, int m, bool lifted)
    {
        using namespace juce;

        const auto accent = theme::accentFor (m);
        const bool on = leds[(size_t) m]->getToggleState();
        const bool isSelected = m == selected;
        const bool isHover = m == hovered && ! dragging;

        auto r = Rectangle<float> (posX[(size_t) m], tileY, tileW, tileH);
        if (lifted)
            r = r.expanded (5.0f * lift, 4.0f * lift).translated (0.0f, -4.0f * lift);

        const float corner = 12.0f;

        Path rr;
        rr.addRoundedRectangle (r, corner);

        if (lifted)
            DropShadow (Colours::black.withAlpha (0.65f), 22, { 0, 10 }).drawForPath (g, rr);

        if (isSelected || lifted)
        {
            g.setColour (accent.withAlpha (lifted ? 0.20f : 0.13f));
            g.fillRoundedRectangle (r.expanded (4.0f), corner + 4.0f);
        }

        const auto top = Colour (0xff23232d).interpolatedWith (accent, isSelected ? 0.16f : 0.04f);
        const auto bot = Colour (0xff17171d).interpolatedWith (accent, isSelected ? 0.07f : 0.0f);
        g.setGradientFill (ColourGradient (isHover ? top.brighter (0.08f) : top, 0.0f, r.getY(), bot, 0.0f, r.getBottom(), false));
        g.fillPath (rr);

        g.setColour (isSelected || lifted ? accent : (isHover ? Colour (0xff4a4a58) : Colour (0xff30303c)));
        g.drawRoundedRectangle (r, corner, isSelected || lifted ? 2.0f : 1.3f);

        // accent bar along the bottom edge
        {
            Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (rr);
            g.setColour (on ? accent : Colour (0xff3a3a46));
            g.fillRect (r.getX(), r.getBottom() - 4.0f, r.getWidth(), 4.0f);
        }

        // grip (two columns of three dots): "drag me"
        const float gx = r.getX() + 15.0f, gy = r.getCentreY();
        g.setColour (isHover || lifted ? theme::textDim : theme::textFaint);
        for (int col = 0; col < 2; ++col)
            for (int row = 0; row < 3; ++row)
                g.fillEllipse (gx + (float) col * 6.0f - 1.6f, gy + ((float) row - 1.0f) * 7.0f - 1.6f, 3.2f, 3.2f);

        // name + state
        auto textArea = Rectangle<float> (r.getX() + 34.0f, r.getY() + 10.0f, r.getWidth() - 34.0f - 38.0f, r.getHeight() - 24.0f);
        g.setColour (on ? theme::text : theme::textDim);
        g.setFont (theme::font (13.5f, true, 0.04f));
        static const char* const tileNames[modules::Count] = { "GATE", "OCTAVE", "DRIVE", "FUZZ", "CHAOS", "PREAMP" };   // short, so they fit
        g.drawText (tileNames[m], textArea.removeFromTop (textArea.getHeight() * 0.58f).toNearestInt(), Justification::bottomLeft);

        String status = on ? "ACTIVE" : "BYPASS";
        if (m == modules::Gate && on)
            status = gateGain > 0.5f ? "OPEN" : "CLOSED";

        g.setColour (on ? accent.withAlpha (0.95f) : theme::textFaint);
        g.setFont (theme::font (10.5f, true, 0.12f));
        g.drawText (status, textArea.toNearestInt(), Justification::topLeft);
    }

    //--------------------------------------------------------------------------
    std::array<std::unique_ptr<LedToggle>, modules::Count> leds;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>, modules::Count> attachments;

    modules::Order order = modules::defaultOrder;
    std::array<float, modules::Count> posX {};

    float padX = 74.0f, gap = 32.0f, tileW = 168.0f, tileH = 76.0f, tileY = 6.0f;
    int   selected = modules::Overdrive, hovered = -1, pressedModule = -1;
    bool  dragging = false;
    float dragOffset = 0.0f, dragStartX = 0.0f, lift = 0.0f, gateGain = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChainStrip)
};
