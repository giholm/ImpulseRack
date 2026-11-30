#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

//==============================================================================
/**
    Central colour palette for the "hardware rack" aesthetic.
    Every component pulls its colours from here so the whole UI stays coherent.
*/
namespace RackColours
{
    inline const juce::Colour background { 0xff1a1a1a };
    inline const juce::Colour panel      { 0xff252525 };
    inline const juce::Colour border     { 0xff3a3a3a };
    inline const juce::Colour accent     { 0xffc8882a };   // amber
    inline const juce::Colour text       { 0xffe0cc9a };   // warm, slightly amber-tinted text
    inline const juce::Colour ledOn      { 0xffff8c00 };
    inline const juce::Colour ledOff     { 0xff3a2800 };
}

//==============================================================================
/**
    Custom LookAndFeel giving every JUCE widget a dark studio-rack look:
      - brushed aluminium knobs with an amber indicator line,
      - raised bevelled buttons,
      - rack panels with screws in every corner,
      - monospace (Courier New) typography.
*/
class RackLookAndFeel : public juce::LookAndFeel_V4
{
public:
    RackLookAndFeel();
    ~RackLookAndFeel() override = default;

    //==========================================================================
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPosProportional, float rotaryStartAngle,
                           float rotaryEndAngle, juce::Slider& slider) override;

    void drawButtonBackground (juce::Graphics& g, juce::Button& button,
                               const juce::Colour& backgroundColour,
                               bool shouldDrawButtonAsHighlighted,
                               bool shouldDrawButtonAsDown) override;

    void drawGroupComponentOutline (juce::Graphics& g, int width, int height,
                                    const juce::String& text,
                                    const juce::Justification& position,
                                    juce::GroupComponent& group) override;

    void drawComboBox (juce::Graphics& g, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH,
                       juce::ComboBox& box) override;

    juce::Font getLabelFont (juce::Label& label) override;
    juce::Font getTextButtonFont (juce::TextButton& button, int buttonHeight) override;
    juce::Font getPopupMenuFont() override;
    juce::Font getComboBoxFont (juce::ComboBox& box) override;

    //==========================================================================
    /** Returns a monospace font: Courier New if installed, else the platform default monospace face. */
    static juce::Font getMonoFont (float height, int styleFlags = juce::Font::plain);

    /** Draws four rack screws, one in each corner of the given bounds. */
    static void drawRackScrews (juce::Graphics& g, juce::Rectangle<int> bounds);

    /** Draws a single Phillips-style rack screw centred on (cx, cy). */
    static void drawScrew (juce::Graphics& g, float cx, float cy, float radius);

    /** Height of the title strip drawn at the top of each rack panel (GroupComponent). */
    static constexpr int panelTitleHeight = 22;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RackLookAndFeel)
};

//==============================================================================
/**
    Small round LED indicator. Glows amber when on, dim brown when off.
*/
class RackLed : public juce::Component
{
public:
    RackLed() { setInterceptsMouseClicks (false, false); }

    void setOn (bool shouldBeOn)
    {
        if (on != shouldBeOn)
        {
            on = shouldBeOn;
            repaint();
        }
    }

    bool isOn() const noexcept { return on; }

    void paint (juce::Graphics& g) override;

private:
    bool on = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RackLed)
};
