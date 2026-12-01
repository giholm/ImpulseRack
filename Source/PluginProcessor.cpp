#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
   #if IMPULSERACK_LITE
    const juce::Identifier rootType       { "ImpulseRackLiteState" };
   #else
    const juce::Identifier rootType       { "ImpulseRackState" };
   #endif
    const juce::Identifier legacyRootType { "RackPluginState" };  // sessions saved before the ImpulseRack rename
}

#if IMPULSERACK_LITE
juce::AudioProcessorValueTreeState::ParameterLayout ImpulseRackProcessor::createLiteLayout()
{
    auto layout = EqSection::createParameterLayout();
    CompSection::addParameters (layout);
    return layout;
}
#endif

//==============================================================================
ImpulseRackProcessor::ImpulseRackProcessor()
    : juce::AudioProcessor (BusesProperties()
                                .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                                .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
   #if IMPULSERACK_LITE
    eqSection.attach (apvts);
    compSection.attach (apvts);
   #else
    vstHost.onChainChanged = [this] { updateLatency(); };
   #endif
    startTimerHz (2);
}

ImpulseRackProcessor::~ImpulseRackProcessor()
{
    stopTimer();
   #if ! IMPULSERACK_LITE
    vstHost.onChainChanged = nullptr;
   #endif
}

//==============================================================================
void ImpulseRackProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    irSection.prepare (sampleRate, samplesPerBlock, 2);
   #if IMPULSERACK_LITE
    eqSection.prepare (sampleRate, samplesPerBlock, 2);
    compSection.prepare (sampleRate);
   #else
    vstHost.prepare (sampleRate, samplesPerBlock);
   #endif
    updateLatency();
}

void ImpulseRackProcessor::releaseResources()
{
   #if ! IMPULSERACK_LITE
    vstHost.release();
   #endif
    irSection.reset();
}

bool ImpulseRackProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet()  == juce::AudioChannelSet::stereo();
}

void ImpulseRackProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    // 1) Dual IR loader (A/B equal-power blend), written in place
    irSection.process (buffer, midi);

   #if IMPULSERACK_LITE
    // 2) Console EQ on the IR output (zero latency, smoothed parameters)
    eqSection.process (buffer);
    // 3) LA-3A-style opto compressor after the EQ (zero latency, click-free bypass)
    compSection.process (buffer);
    midi.clear();
   #else
    // 2) Hosted plugin chain (slot 1 -> 5) processes the IR output
    vstHost.setPlayHead (getPlayHead());
    vstHost.processChain (buffer, midi);
   #endif
}

void ImpulseRackProcessor::updateLatency()
{
    // Serial chain (IR section -> plugin slots): latencies add, independent of order.
   #if IMPULSERACK_LITE
    const int total = irSection.getLatency() + eqSection.getLatency() + compSection.getLatency();
   #else
    const int total = irSection.getLatency() + vstHost.getTotalLatency();
   #endif

    if (total != getLatencySamples())
        setLatencySamples (total);
}

//==============================================================================
juce::AudioProcessorEditor* ImpulseRackProcessor::createEditor()
{
    return new ImpulseRackEditor (*this);
}

//==============================================================================
void ImpulseRackProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::ValueTree root (rootType);
    root.setProperty ("version", 1, nullptr);
    root.appendChild (irSection.getState(), nullptr);
   #if IMPULSERACK_LITE
    root.appendChild (apvts.copyState(), nullptr);
   #else
    root.appendChild (vstHost.getState(), nullptr);
   #endif

    if (auto xml = root.createXml())
        copyXmlToBinary (*xml, destData);
}

void ImpulseRackProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr)
        return;

    const auto root = juce::ValueTree::fromXml (*xml);
   #if IMPULSERACK_LITE
    juce::ignoreUnused (legacyRootType);
    if (! root.hasType (rootType))
   #else
    if (! root.hasType (rootType) && ! root.hasType (legacyRootType))
   #endif
        return;

    irSection.setState (root.getChildWithName (IRSection::stateType));
   #if IMPULSERACK_LITE
    // Sessions saved before the EQ existed have no EQ child -> EQ at defaults (flat).
    const auto eqState = root.getChildWithName (EqSection::stateType);
    if (eqState.isValid())
    {
        apvts.replaceState (EqSection::withoutRetiredParameters (eqState));   // old band IN/OUT + ANALOG are ignored
        // Sessions saved before the compressor existed: comp_* at their (neutral) defaults.
        CompSection::defaultMissingParameters (apvts, eqState);
    }
    else
    {
        EqSection::resetToDefaults (apvts);
        CompSection::resetToDefaults (apvts);
    }
   #else
    vstHost.setState (root.getChildWithName (VSTHostSection::stateType));
   #endif
    updateLatency();
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ImpulseRackProcessor();
}
