#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace { const juce::Identifier rootType { "RackPluginState" }; }

//==============================================================================
RackPluginProcessor::RackPluginProcessor()
    : juce::AudioProcessor (BusesProperties()
                                .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                                .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    vstHost.onChainChanged = [this] { updateLatency(); };
    startTimerHz (2);
}

RackPluginProcessor::~RackPluginProcessor()
{
    stopTimer();
    vstHost.onChainChanged = nullptr;
}

//==============================================================================
void RackPluginProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    irSection.prepare (sampleRate, samplesPerBlock, 2);
    vstHost.prepare (sampleRate, samplesPerBlock);
    updateLatency();
}

void RackPluginProcessor::releaseResources()
{
    vstHost.release();
    irSection.reset();
}

bool RackPluginProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet()  == juce::AudioChannelSet::stereo();
}

void RackPluginProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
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

void RackPluginProcessor::updateLatency()
{
    // Serial chain (IR section -> plugin slots): latencies add, independent of order.
    const int total = irSection.getLatency() + vstHost.getTotalLatency();

    if (total != getLatencySamples())
        setLatencySamples (total);
}

//==============================================================================
juce::AudioProcessorEditor* RackPluginProcessor::createEditor()
{
    return new RackPluginEditor (*this);
}

//==============================================================================
void RackPluginProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::ValueTree root (rootType);
    root.setProperty ("version", 1, nullptr);
    root.appendChild (irSection.getState(), nullptr);
    root.appendChild (vstHost.getState(), nullptr);

    if (auto xml = root.createXml())
        copyXmlToBinary (*xml, destData);
}

void RackPluginProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr)
        return;

    const auto root = juce::ValueTree::fromXml (*xml);
    if (! root.hasType (rootType))
        return;

    irSection.setState (root.getChildWithName (IRSection::stateType));
    vstHost.setState (root.getChildWithName (VSTHostSection::stateType));
    updateLatency();
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new RackPluginProcessor();
}
