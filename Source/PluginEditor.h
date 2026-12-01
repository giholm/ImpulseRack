#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "RackLookAndFeel.h"
#include "IRSlotComponent.h"
#if IMPULSERACK_LITE
 #include "EqPanel.h"
 #include "CompPanel.h"
 #include "GarianTheme.h"
#else
 #include "PluginSlotComponent.h"
#endif

//==============================================================================
/**
    800 x 770 rack-style editor:
      - header with "IMPULSERACK" title,
      - IR panel: IR A | shared BLEND knob (A..B) + ALIGN toggle/status | IR B,
      - plugin-chain panel with five slots inside a Viewport.
*/
// Lite build (IMPULSERACK_LITE=1): GARIAN title bar + IR panel + console EQ panel + opto compressor panel + footer (no plugin host).
class ImpulseRackEditor : public juce::AudioProcessorEditor,
                         private juce::ChangeListener
                        #if ! IMPULSERACK_LITE
                         , private VSTHostSection::Listener
                        #endif
{
public:
    explicit ImpulseRackEditor (ImpulseRackProcessor&);
    ~ImpulseRackEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;   // IRSection state restored
   #if ! IMPULSERACK_LITE
    void scanStateChanged (bool) override { updateLibraryStatus(); }
    void libraryChanged() override        { updateLibraryStatus(); }
    void updateLibraryStatus();
   #endif

    ImpulseRackProcessor& rackProcessor;

    // Declared first so it outlives every child component.
    RackLookAndFeel rackLookAndFeel;
   #if IMPULSERACK_LITE
    GarianLookAndFeel garianLookAndFeel;   // GARIAN Digital Audio house style
    void paintLiteChrome (juce::Graphics&);
    juce::Rectangle<int> footerArea;
   #endif

    juce::GroupComponent irPanel, vstPanel;
    IRSlotComponent irSlotA, irSlotB;

    // Shared A/B blend control in the middle of the IR panel
    juce::Slider blendSlider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::Label blendLabel, blendALabel, blendBLabel;

    // ALIGN toggle (auto time/polarity alignment of IR B to IR A) + two-line status
   #if ! IMPULSERACK_LITE   // Lite: no ALIGN switch, IRs are always auto-aligned (status lines only)
    juce::TextButton alignButton { "ALIGN" };
    RackLed alignLed;
   #endif
    juce::Label alignStatus1, alignStatus2;
    void refreshAlign();

   #if IMPULSERACK_LITE
    EqPanel eqPanel;     // directly below the IR panel (signal flow IR -> EQ -> compressor)
    CompPanel compPanel; // below the EQ
   #else
    // Plugin library toolbar at the top of the plugin-chain panel
    juce::TextButton libraryButton { "PLUGIN LIBRARY" };
    juce::TextButton selectFolderButton { "SELECT VST3 FOLDER" };
    RackLed scanLed;
    juce::Label libraryStatus;

    juce::Viewport slotViewport;
    juce::Component slotContainer;
    std::array<std::unique_ptr<PluginSlotComponent>, VSTHostSection::numSlots> pluginSlots;
   #endif

    juce::Rectangle<int> headerArea;

    static constexpr int slotHeight = 64;
    static constexpr int slotGap    = 4;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ImpulseRackEditor)
};
