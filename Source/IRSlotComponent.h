#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "IRSection.h"
#include "RackLookAndFeel.h"

//==============================================================================
/**
    UI for one IR slot (A or B): load button, PHASE (polarity invert) toggle with
    LED, file name, gain (volume) knob, bypass toggle with LED. All controls write straight into IRSection's atomic
    parameters; the component listens to IRSection change messages so it
    refreshes after state restore.
*/
class IRSlotComponent : public juce::Component,
                        private juce::ChangeListener
{
public:
    IRSlotComponent (int slotIndex, IRSection& section);
    ~IRSlotComponent() override;

    void resized() override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void openFileChooser();
    void refreshFromSection();

    const int slot;
    IRSection& irSection;

    juce::GroupComponent group;
    juce::TextButton loadButton   { "LOAD IR" };
    juce::TextButton bypassButton { "BYPASS" };
    juce::TextButton phaseButton  { juce::String::fromUTF8 ("\xc3\x98 PHASE") };
    RackLed led, phaseLed;
    juce::Label fileLabel;
    juce::Slider gainSlider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::Label gainLabel;

    std::unique_ptr<juce::FileChooser> fileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (IRSlotComponent)
};
