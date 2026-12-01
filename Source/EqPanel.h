#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "EqSection.h"

//==============================================================================
/**
    Neve 1081-flavoured LookAndFeel for the EQ panel (custom painted, no images):
      - Marconi-style knobs: domed cap + fluted skirt + white pointer line,
        maroon for gain/drive, grey for frequency selectors and trim,
      - chrome bat-handle toggle switches (lever up = toggle ON).
    Knob colour is chosen per slider via the "neveColour" property ("red" / "grey").
*/
class NeveEqLookAndFeel : public juce::LookAndFeel_V4
{
public:
    NeveEqLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    juce::Font getSliderPopupFont (juce::Slider&) override;
    int getSliderPopupPlacement (juce::Slider&) override;
};

//==============================================================================
/**
    EQ module panel (Lite build): faceplate with HPF/LPF selectors, four band columns
    (stepped frequency selector, gain knob, shape + IN/OUT toggles) and an output section
    (TRIM, DRIVE, ANALOG, EQ IN/OUT). All controls are bound to the processor's APVTS.
*/
class EqPanel : public juce::Component,
                private juce::AudioProcessorValueTreeState::Listener,
                private juce::AsyncUpdater
{
public:
    explicit EqPanel (juce::AudioProcessorValueTreeState&);
    ~EqPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int preferredHeight = 250;

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    struct Toggle
    {
        juce::ToggleButton button;
        std::unique_ptr<ButtonAttachment> attachment;
        juce::String onLabel, offLabel;   // painted above / below the lever
    };

    void setupKnob (juce::Slider&, const juce::String& paramID, bool red, bool stepped);
    void setupToggle (Toggle&, const juce::String& paramID, const juce::String& onText, const juce::String& offText);

    void paintStepLabels (juce::Graphics&, const juce::Slider&, const juce::StringArray& labels) const;
    void paintScale (juce::Graphics&, const juce::Slider&, const juce::StringArray& labels) const;
    void paintToggleLabels (juce::Graphics&, const Toggle&) const;
    void paintLamp (juce::Graphics&, juce::Point<float> centre, juce::Colour colour, bool lit) const;

    void parameterChanged (const juce::String&, float) override { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override { repaint(); }

    juce::AudioProcessorValueTreeState& apvts;

    // Declared first so it outlives the child components that use it.
    NeveEqLookAndFeel neveLookAndFeel;

    juce::Slider freq[EqSection::numBands], gain[EqSection::numBands];
    juce::Slider hpf, lpf, trim, drive;
    Toggle bandOut[EqSection::numBands], bandShape[EqSection::numBands];
    Toggle analog, eqOut;

    std::vector<std::unique_ptr<SliderAttachment>> sliderAttachments;

    juce::StringArray freqLabels[EqSection::numBands], hpfLabels, lpfLabels;

    // Faceplate geometry (computed in resized())
    juce::Rectangle<float> plate, header;
    juce::Rectangle<float> bandCaption[EqSection::numBands], hpfCaption, lpfCaption,
                           trimCaption, driveCaption, eqCaption, analogCaption;
    std::vector<float> dividers;
    juce::Point<float> eqLamp, analogLamp;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EqPanel)
};
