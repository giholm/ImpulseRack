#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "RackLookAndFeel.h"
#include "IRSlotComponent.h"
#include "PluginSlotComponent.h"

//==============================================================================
/**
    800 x 700 rack-style editor:
      - header with "RACK PLUGIN" title,
      - IR panel: IR A | shared BLEND knob (A..B) | IR B,
      - plugin-chain panel with five slots inside a Viewport.
*/
class RackPluginEditor : public juce::AudioProcessorEditor,
                         private juce::ChangeListener,
                         private VSTHostSection::Listener
{
public:
    explicit RackPluginEditor (RackPluginProcessor&);
    ~RackPluginEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;   // IRSection state restored
    void scanStateChanged (bool) override { updateLibraryStatus(); }
    void libraryChanged() override        { updateLibraryStatus(); }
    void updateLibraryStatus();

    RackPluginProcessor& rackProcessor;

    // Declared first so it outlives every child component.
    RackLookAndFeel rackLookAndFeel;

    juce::GroupComponent irPanel, vstPanel;
    IRSlotComponent irSlotA, irSlotB;

    // Shared A/B blend control in the middle of the IR panel
    juce::Slider blendSlider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::Label blendLabel, blendALabel, blendBLabel;

    // Plugin library toolbar at the top of the plugin-chain panel
    juce::TextButton libraryButton { "PLUGIN LIBRARY" };
    juce::TextButton selectFolderButton { "SELECT VST3 FOLDER" };
    RackLed scanLed;
    juce::Label libraryStatus;

    juce::Viewport slotViewport;
    juce::Component slotContainer;
    std::array<std::unique_ptr<PluginSlotComponent>, VSTHostSection::numSlots> pluginSlots;

    juce::Rectangle<int> headerArea;

    static constexpr int slotHeight = 64;
    static constexpr int slotGap    = 4;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RackPluginEditor)
};
