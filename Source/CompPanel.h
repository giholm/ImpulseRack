#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "CompSection.h"
#include "GarianTheme.h"

//==============================================================================
/**
    Compressor module panel (Lite build), laid out like the LA-3A front panel:
    GAIN knob | METER switch | VU meter | COMP IN/OUT | PEAK REDUCTION knob.
    GARIAN styling: dark faceplate, G-Dial knobs, Plex Mono legends; the cream VU face is
    the only warm, light surface. The needle runs VU ballistics (~300 ms) on the UI thread,
    fed lock-free from CompSection.
*/
class CompPanel : public juce::Component,
                  private juce::AudioProcessorValueTreeState::Listener,
                  private juce::AsyncUpdater,
                  private juce::Timer
{
public:
    CompPanel (juce::AudioProcessorValueTreeState&, CompSection&);
    ~CompPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int preferredHeight = 200;

    /** Cream analog VU face with a needle; position in VU dB (-20 ... +3). */
    class VuMeter : public juce::Component
    {
    public:
        void paint (juce::Graphics&) override;
        void setReading (float vuDb, bool gainReductionMode);
        float getReading() const noexcept { return reading; }

    private:
        float reading = -20.0f;
        bool grMode = true;
    };

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    struct Toggle
    {
        juce::ToggleButton button;
        std::unique_ptr<ButtonAttachment> attachment;
        juce::String onLabel, offLabel;
    };

    void setupKnob (juce::Slider&, const juce::String& paramID);
    void setupToggle (Toggle&, const juce::String& paramID, const juce::String& onText, const juce::String& offText);
    void paintScale (juce::Graphics&, const juce::Slider&, const juce::StringArray& labels) const;
    void paintToggleLabels (juce::Graphics&, const Toggle&) const;

    bool outputMode() const;
    float meterTarget();   // consumes the meter feed; VU dB
    void timerCallback() override;

    void parameterChanged (const juce::String&, float) override { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override { repaint(); }

    juce::AudioProcessorValueTreeState& apvts;
    CompSection& section;

    GarianLookAndFeel lookAndFeel;   // declared before the children that use it

    juce::Slider gain, peak;
    Toggle meterSwitch, compOut;
    VuMeter vu;
    std::vector<std::unique_ptr<SliderAttachment>> sliderAttachments;

    juce::Rectangle<float> plate, header, gainCaption, peakCaption, meterCaption, compCaption, gainValue, peakValue;
    std::vector<float> dividers;
    juce::Point<float> compLamp;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CompPanel)
};
