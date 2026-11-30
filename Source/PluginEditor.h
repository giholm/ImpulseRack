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
      - IR panel with IR A / IR B side by side,
      - plugin-chain panel with five slots inside a Viewport.
*/
class RackPluginEditor : public juce::AudioProcessorEditor
{
public:
    explicit RackPluginEditor (RackPluginProcessor&);
    ~RackPluginEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    RackPluginProcessor& rackProcessor;

    // Declared first so it outlives every child component.
    RackLookAndFeel rackLookAndFeel;

    juce::GroupComponent irPanel, vstPanel;
    IRSlotComponent irSlotA, irSlotB;

    juce::Viewport slotViewport;
    juce::Component slotContainer;
    std::array<std::unique_ptr<PluginSlotComponent>, VSTHostSection::numSlots> pluginSlots;

    juce::Rectangle<int> headerArea;

    static constexpr int slotHeight = 64;
    static constexpr int slotGap    = 4;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RackPluginEditor)
};
