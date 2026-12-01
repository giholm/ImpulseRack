#include "CompSection.h"

void CompSection::addParameters (juce::AudioProcessorValueTreeState::ParameterLayout& layout)
{
    using namespace juce;
    using Opto = optocomp::OptoCompressor;

    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { IDs::gain, 1 }, "Comp Gain",
                                                       NormalisableRange<float> (Opto::kMinGainDb, Opto::kMaxGainDb, 0.1f),
                                                       defaultGainDb, AudioParameterFloatAttributes().withLabel ("dB")));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { IDs::peak, 1 }, "Comp Peak Reduction",
                                                       NormalisableRange<float> (0.0f, Opto::kMaxPeakReduction, 0.01f),
                                                       defaultPeak));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { IDs::bypass, 1 }, "Comp Bypass", false));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { IDs::meterMode, 1 }, "Comp Meter",
                                                        StringArray { "Gain Reduction", "Output" }, 0));
}

void CompSection::attach (juce::AudioProcessorValueTreeState& apvts)
{
    pGain   = apvts.getRawParameterValue (IDs::gain);
    pPeak   = apvts.getRawParameterValue (IDs::peak);
    pBypass = apvts.getRawParameterValue (IDs::bypass);
    jassert (pGain != nullptr && pPeak != nullptr && pBypass != nullptr);
}

void CompSection::prepare (double sampleRate)
{
    if (pGain != nullptr)
    {
        // Start settled on the current settings (no fade-in / smoothing ramp after prepare).
        comp.setGainDb (pGain->load());
        comp.setPeakReduction (pPeak->load());
        comp.setBypassed (pBypass->load() >= 0.5f);
    }
    comp.prepare (sampleRate);
    meterGrDb = 0.0f;
    meterOutMs = 0.0f;
}

void CompSection::process (juce::AudioBuffer<float>& buffer) noexcept
{
    const bool bypassed = pBypass != nullptr && pBypass->load() >= 0.5f;
    if (pGain != nullptr)
    {
        comp.setGainDb (pGain->load());
        comp.setPeakReduction (pPeak->load());
        comp.setBypassed (bypassed);
    }

    comp.process (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), buffer.getNumSamples());

    // A bypassed compressor shows no gain reduction on the meter.
    storeMax (meterGrDb, bypassed ? 0.0f : comp.getBlockMaxGainReductionDb());
    storeMax (meterOutMs, comp.getBlockOutputMeanSquare());
}

void CompSection::resetToDefaults (juce::AudioProcessorValueTreeState& apvts)
{
    for (auto* p : apvts.processor.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (rp->getParameterID().startsWith ("comp_"))
                rp->setValueNotifyingHost (rp->getDefaultValue());
}

void CompSection::defaultMissingParameters (juce::AudioProcessorValueTreeState& apvts, const juce::ValueTree& loaded)
{
    for (auto* p : apvts.processor.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto id = rp->getParameterID();
            if (id.startsWith ("comp_") && ! loaded.getChildWithProperty ("id", id).isValid())
                rp->setValueNotifyingHost (rp->getDefaultValue());
        }
}
