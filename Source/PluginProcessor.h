#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include "IRSection.h"
#if IMPULSERACK_LITE
 #include "EqSection.h"
 #include "CompSection.h"
#else
 #include "VSTHostSection.h"
#endif

//==============================================================================
/**
    ImpulseRackProcessor — top-level AudioProcessor.

    Signal flow per block:
        Full: input -> IRSection (IR A + IR B, equal-power blend) -> VSTHostSection (slot 1 -> ... -> slot 5) -> output
        Lite: input -> IRSection -> EqSection (1081-style 4-band EQ) -> CompSection (LA-3A-style opto) -> output (zero added latency)

    Reported latency = IR convolution latency + sum of the active hosted plugins'
    latencies (the chain is serial, so latencies add). A low-rate timer re-checks
    it because hosted plugins may change their latency at runtime.
*/
class ImpulseRackProcessor : public juce::AudioProcessor,
                            private juce::Timer
{
public:
    ImpulseRackProcessor();
    ~ImpulseRackProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

   #if IMPULSERACK_LITE
    const juce::String getName() const override { return "ImpulseRack Lite"; }
    bool acceptsMidi() const override  { return false; }
   #else
    const juce::String getName() const override { return "ImpulseRack"; }
    bool acceptsMidi() const override  { return true; }   // forwarded to hosted plugins
   #endif
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    IRSection&      getIRSection() noexcept { return irSection; }
   #if IMPULSERACK_LITE
    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts; }
    CompSection& getCompSection() noexcept { return compSection; }
   #else
    VSTHostSection& getVSTHost() noexcept   { return vstHost; }
   #endif

private:
    void timerCallback() override { updateLatency(); }
    void updateLatency();

    IRSection irSection;
   #if IMPULSERACK_LITE
    static juce::AudioProcessorValueTreeState::ParameterLayout createLiteLayout();
    // One APVTS for EQ + compressor parameters (the tree type stays "EQ" for session compatibility).
    juce::AudioProcessorValueTreeState apvts { *this, nullptr, EqSection::stateType, createLiteLayout() };
    EqSection eqSection;
    CompSection compSection;
   #else
    VSTHostSection vstHost;
   #endif

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ImpulseRackProcessor)
};
