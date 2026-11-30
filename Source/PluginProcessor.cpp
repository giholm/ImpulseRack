#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    const juce::Identifier rootType       { "ImpulseRackState" };
    const juce::Identifier legacyRootType { "RackPluginState" };  // sessions saved before the ImpulseRack rename
}

//==============================================================================
ImpulseRackProcessor::ImpulseRackProcessor()
    : juce::AudioProcessor (BusesProperties()
                                .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                                .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    vstHost.onChainChanged = [this] { updateLatency(); };
    startTimerHz (2);
}

ImpulseRackProcessor::~ImpulseRackProcessor()
{
    stopTimer();
    vstHost.onChainChanged = nullptr;
}

//==============================================================================
void ImpulseRackProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    irSection.prepare (sampleRate, samplesPerBlock, 2);
    vstHost.prepare (sampleRate, samplesPerBlock);
    updateLatency();
}

void ImpulseRackProcessor::releaseResources()
{
    vstHost.release();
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

    // 2) Hosted plugin chain (slot 1 -> 5) processes the IR output
    vstHost.setPlayHead (getPlayHead());
    vstHost.processChain (buffer, midi);
}

void ImpulseRackProcessor::updateLatency()
{
    // Serial chain (IR section -> plugin slots): latencies add, independent of order.
    const int total = irSection.getLatency() + vstHost.getTotalLatency();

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
    root.appendChild (vstHost.getState(), nullptr);

    if (auto xml = root.createXml())
        copyXmlToBinary (*xml, destData);
}

void ImpulseRackProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr)
        return;

    const auto root = juce::ValueTree::fromXml (*xml);
    if (! root.hasType (rootType) && ! root.hasType (legacyRootType))
        return;

    irSection.setState (root.getChildWithName (IRSection::stateType));
    vstHost.setState (root.getChildWithName (VSTHostSection::stateType));
    updateLatency();
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ImpulseRackProcessor();
}
