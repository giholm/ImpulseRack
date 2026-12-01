#pragma once

#include "RackLookAndFeel.h"

//==============================================================================
/**
    GARIAN Digital Audio house style (Lite build only), from the brand guide:
      palette, embedded OFL typefaces (Michroma / IBM Plex Mono / DM Serif Display),
      the horizontal dark logo lockup and the "G-Dial" knob.
*/
namespace Garian
{
    namespace Colours
    {
        inline const juce::Colour studioBlack { 0xff171514 };
        inline const juce::Colour titleBar    { 0xff141211 };
        inline const juce::Colour body        { 0xff1b1817 };
        inline const juce::Colour panel       { 0xff1f1c1b };
        inline const juce::Colour well        { 0xff121110 };   // file label / button fill
        inline const juce::Colour divider     { 0xff3a3330 };
        inline const juce::Colour border      { 0xff3d3633 };
        inline const juce::Colour control     { 0xff403835 };
        inline const juce::Colour charcoal    { 0xff383838 };
        inline const juce::Colour oxblood     { 0xff4e0a12 };
        inline const juce::Colour valveGlow   { 0xffc4313f };
        inline const juce::Colour tapeCream   { 0xffeae2d3 };
        inline const juce::Colour patina      { 0xff8c8784 };
        inline const juce::Colour knobBody    { 0xff0b0a09 };
    }

    // Embedded fonts. Heights are in JUCE font-height units (ascent + descent).
    juce::Font wordmark (float height);   // Michroma: wordmark only
    juce::Font label (float height);      // IBM Plex Mono Medium caps: labels, buttons
    juce::Font value (float height);      // IBM Plex Mono Regular: values
    juce::Font serif (float height);      // DM Serif Display

    /** Draws text with extra letter spacing (tracking, as a fraction of the font height). */
    void drawTracked (juce::Graphics&, const juce::String& text, juce::Rectangle<float> area, const juce::Font&,
                      float tracking, juce::Justification);
    float trackedWidth (const juce::String& text, const juce::Font&, float tracking);

    /** The GARIAN horizontal lockup (dark variant) from the brand guide (transparent, ~2x display size). */
    const juce::Image& logo();

    /** G-Dial knob body + pointer; optionally the outer Patina tick ring (11 ticks). */
    void drawKnob (juce::Graphics&, juce::Rectangle<float> bounds, float pos, float startAngle, float endAngle,
                   bool accentPointer, bool withTicks, bool hover);

    /** One tick of the G-Dial ring (Patina, round caps). */
    void drawTick (juce::Graphics&, juce::Point<float> centre, float angle, float r1, float r2, float thickness,
                   juce::Colour = Colours::patina);

    /** Flat round indicator lamp: Valve Glow when lit, dark when off (no glow, per the guide). */
    void drawLamp (juce::Graphics&, juce::Rectangle<float> area, bool lit);
}

//==============================================================================
/**
    LookAndFeel for the Lite editor. Derives from RackLookAndFeel so shared code
    (panelTitleHeight etc.) keeps working, but repaints every widget in the GARIAN style.
    Slider properties: "garianAccent" (Valve Glow pointer), "garianNoTicks" (EQ knobs whose
    scale is painted by the panel).
*/
class GarianLookAndFeel : public RackLookAndFeel
{
public:
    GarianLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    void drawGroupComponentOutline (juce::Graphics&, int width, int height, const juce::String& text,
                                    const juce::Justification&, juce::GroupComponent&) override;
    void drawLabel (juce::Graphics&, juce::Label&) override;
    juce::Font getLabelFont (juce::Label&) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    juce::Font getSliderPopupFont (juce::Slider&) override;
    int getSliderPopupPlacement (juce::Slider&) override;
    juce::Font getPopupMenuFont() override;
};
