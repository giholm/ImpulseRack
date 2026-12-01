#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "EqSection.h"
#include "GarianTheme.h"

//==============================================================================
/**
    EQ module panel (Lite build): faceplate with HPF/LPF selectors, four band columns
    (stepped frequency selector, gain knob, shape toggle) and an output section
    (TRIM, DRIVE for the always-on analog stage, EQ IN/OUT). All controls are bound to the processor's APVTS.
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
        juce::String onLabel, offLabel;   // painted above / below the switch
    };

    void setupKnob (juce::Slider&, const juce::String& paramID, bool accent, bool stepped);
    void setupToggle (Toggle&, const juce::String& paramID, const juce::String& onText, const juce::String& offText);

    void paintStepLabels (juce::Graphics&, const juce::Slider&, const juce::StringArray& labels) const;
    void paintScale (juce::Graphics&, const juce::Slider&, const juce::StringArray& labels) const;
    void paintToggleLabels (juce::Graphics&, const Toggle&) const;
    
    void parameterChanged (const juce::String&, float) override { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override { repaint(); }

    juce::AudioProcessorValueTreeState& apvts;

    // Declared first so it outlives the child components that use it (GARIAN G-Dial knobs, flat switches).
    GarianLookAndFeel eqLookAndFeel;

    juce::Slider freq[EqSection::numBands], gain[EqSection::numBands];
    juce::Slider hpf, lpf, trim, drive;
    Toggle bandShape[EqSection::numBands];
    Toggle eqOut;

    std::vector<std::unique_ptr<SliderAttachment>> sliderAttachments;

    juce::StringArray freqLabels[EqSection::numBands], hpfLabels, lpfLabels;

    // Faceplate geometry (computed in resized())
    juce::Rectangle<float> plate, header;
    juce::Rectangle<float> bandCaption[EqSection::numBands], hpfCaption, lpfCaption,
                           trimCaption, driveCaption, eqCaption;
    std::vector<float> dividers;
    juce::Point<float> eqLamp;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EqPanel)
};
