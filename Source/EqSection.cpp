#include "EqSection.h"

namespace
{
    using Tables = consoleeq::ConsoleEq4Tables;

    constexpr const char* bandPrefix[EqSection::numBands] = { "lf", "lmf", "hmf", "hf" };
    constexpr int defaultStep[EqSection::numBands]        = { 2, 4, 4, 3 };   // 100 Hz, 470 Hz, 3.3 kHz, 10 kHz

    /** Host-facing label: "100 Hz", "3.3 kHz", "10 kHz". */
    juce::String hzLabel (float hz)
    {
        if (hz >= 1000.0f)
        {
            const float k = hz / 1000.0f;
            const bool whole = std::abs (k - std::round (k)) < 0.01f;
            return juce::String (k, whole ? 0 : 1) + " kHz";
        }
        return juce::String (juce::roundToInt (hz)) + " Hz";
    }

    /** Compact panel label: "33", "820", "1k", "1.2k", "15k". */
    juce::String shortLabel (float hz)
    {
        if (hz >= 1000.0f)
        {
            const float k = hz / 1000.0f;
            const bool whole = std::abs (k - std::round (k)) < 0.01f;
            return juce::String (k, whole ? 0 : 1) + "k";
        }
        return juce::String (juce::roundToInt (hz));
    }

    template <size_t N>
    juce::StringArray makeChoices (const std::array<float, N>& table, bool withOff, bool compact)
    {
        juce::StringArray s;
        if (withOff)
            s.add (compact ? "OFF" : "Off");
        for (auto hz : table)
            s.add (compact ? shortLabel (hz) : hzLabel (hz));
        return s;
    }

    juce::StringArray bandChoices (int band, bool compact)
    {
        switch (band)
        {
            case 0:  return makeChoices (Tables::lf,  false, compact);
            case 1:  return makeChoices (Tables::lmf, false, compact);
            case 2:  return makeChoices (Tables::hmf, false, compact);
            default: return makeChoices (Tables::hf,  false, compact);
        }
    }

    bool on (const std::atomic<float>* p) noexcept { return p->load (std::memory_order_relaxed) > 0.5f; }
    int  idx (const std::atomic<float>* p) noexcept { return juce::roundToInt (p->load (std::memory_order_relaxed)); }
}

//==============================================================================
juce::String EqSection::IDs::freq   (int b) { return "eq_" + juce::String (bandPrefix[b]) + "_freq"; }
juce::String EqSection::IDs::gain   (int b) { return "eq_" + juce::String (bandPrefix[b]) + "_gain"; }
bool EqSection::IDs::isRetired (const juce::String& id)
{
    if (id == "eq_analog")
        return true;
    for (auto* prefix : bandPrefix)
        if (id == "eq_" + juce::String (prefix) + "_bypass")
            return true;
    return false;
}

const char* EqSection::bandName (int band)
{
    static constexpr const char* names[numBands] = { "LF", "LMF", "HMF", "HF" };
    return names[juce::jlimit (0, numBands - 1, band)];
}

juce::StringArray EqSection::stepLabels (const juce::String& id)
{
    for (int b = 0; b < numBands; ++b)
        if (id == IDs::freq (b))
            return bandChoices (b, true);

    if (id == IDs::hpf) return makeChoices (Tables::hpf, true, true);
    if (id == IDs::lpf) return makeChoices (Tables::lpf, true, true);
    return {};
}

juce::AudioProcessorValueTreeState::ParameterLayout EqSection::createParameterLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    const auto dB = AudioParameterFloatAttributes().withLabel ("dB");

    for (int b = 0; b < numBands; ++b)
    {
        const String name = String ("EQ ") + bandName (b);
        layout.add (std::make_unique<AudioParameterChoice> (ParameterID { IDs::freq (b), 1 }, name + " Freq",
                                                            bandChoices (b, false), defaultStep[b]));
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { IDs::gain (b), 1 }, name + " Gain",
                                                           NormalisableRange<float> (-Tables::kMaxGainDb, Tables::kMaxGainDb, 0.1f),
                                                           0.0f, dB));
    }

    layout.add (std::make_unique<AudioParameterBool> (ParameterID { IDs::lfShelf, 1 }, "EQ LF Shelf", true));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { IDs::hfShelf, 1 }, "EQ HF Shelf", true));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { IDs::lmfHiQ, 1 },  "EQ LMF Hi-Q", false));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { IDs::hmfHiQ, 1 },  "EQ HMF Hi-Q", false));

    // HPF / LPF selectors have an "Off" position at index 0, like the hardware.
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { IDs::hpf, 1 }, "EQ HPF", makeChoices (Tables::hpf, true, false), 0));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { IDs::lpf, 1 }, "EQ LPF", makeChoices (Tables::lpf, true, false), 0));

    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { IDs::trim, 1 }, "EQ Output Trim",
                                                       NormalisableRange<float> (Tables::kMinTrimDb, Tables::kMaxTrimDb, 0.1f), 0.0f, dB));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { IDs::drive, 1 }, "EQ Drive",
                                                       NormalisableRange<float> (0.0f, Tables::kMaxDriveDb, 0.1f), 6.0f, dB));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { IDs::bypassAll, 1 }, "EQ Bypass", false));
    return layout;
}

void EqSection::resetToDefaults (juce::AudioProcessorValueTreeState& apvts)
{
    for (auto* p : apvts.processor.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (rp->getParameterID().startsWith ("eq_"))
                rp->setValueNotifyingHost (rp->getDefaultValue());
}

juce::ValueTree EqSection::withoutRetiredParameters (const juce::ValueTree& state)
{
    auto copy = state.createCopy();
    for (int i = copy.getNumChildren(); --i >= 0;)
        if (IDs::isRetired (copy.getChild (i).getProperty ("id").toString()))
            copy.removeChild (i, nullptr);
    return copy;
}

//==============================================================================
void EqSection::attach (juce::AudioProcessorValueTreeState& apvts)
{
    const auto get = [&apvts] (const juce::String& id)
    {
        auto* p = apvts.getRawParameterValue (id);
        jassert (p != nullptr);
        return p;
    };

    for (int b = 0; b < numBands; ++b)
    {
        pFreq[b]   = get (IDs::freq (b));
        pGain[b]   = get (IDs::gain (b));
    }
    pLfShelf   = get (IDs::lfShelf);
    pHfShelf   = get (IDs::hfShelf);
    pLmfHiQ    = get (IDs::lmfHiQ);
    pHmfHiQ    = get (IDs::hmfHiQ);
    pHpf       = get (IDs::hpf);
    pLpf       = get (IDs::lpf);
    pTrim      = get (IDs::trim);
    pDrive     = get (IDs::drive);
    pBypassAll = get (IDs::bypassAll);
}

void EqSection::pushParameters() noexcept
{
    if (pTrim == nullptr)
        return;

    using consoleeq::Band;
    constexpr Band bands[numBands] = { Band::LF, Band::LMF, Band::HMF, Band::HF };

    for (int b = 0; b < numBands; ++b)
    {
        eq.setBandFrequencyIndex (bands[b], idx (pFreq[b]));   // choice index == table index
        eq.setBandGainDb (bands[b], pGain[b]->load (std::memory_order_relaxed));
        eq.setBandBypassed (bands[b], false);   // bands are always in
    }
    eq.setBandShelf (Band::LF, on (pLfShelf));
    eq.setBandShelf (Band::HF, on (pHfShelf));
    eq.setBandHiQ (Band::LMF, on (pLmfHiQ));
    eq.setBandHiQ (Band::HMF, on (pHmfHiQ));

    const int hpf = idx (pHpf);   // 0 = Off, 1..5 = steps
    eq.setHighPassEnabled (hpf > 0);
    if (hpf > 0) eq.setHighPassIndex (hpf - 1);

    const int lpf = idx (pLpf);
    eq.setLowPassEnabled (lpf > 0);
    if (lpf > 0) eq.setLowPassIndex (lpf - 1);

    eq.setOutputTrimDb (pTrim->load (std::memory_order_relaxed));
    eq.setSaturationEnabled (true);         // analog stage is always on
    eq.setSaturationDriveDb (pDrive->load (std::memory_order_relaxed));
    eq.setBypassed (on (pBypassAll));
}

void EqSection::prepare (double sampleRate, int maxBlockSize, int numChannels)
{
    pushParameters();   // so prepare()/reset() starts exactly at the current settings
    eq.prepare (sampleRate, maxBlockSize, numChannels);
    prepared = true;
}

void EqSection::process (juce::AudioBuffer<float>& buffer)
{
    if (! prepared)
        return;

    pushParameters();
    eq.process (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), buffer.getNumSamples());
}
