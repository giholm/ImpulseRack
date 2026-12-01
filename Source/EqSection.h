#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// The ConsoleEq4 DSP (Source/consoleeq/) is vendored unmodified from the uploaded
// veq4_style_eq package. Its intentional exact float comparisons (smoother snapping) and
// int indexing would trip JUCE's strict warning set, so warnings are silenced for it only.
#if defined (__clang__)
 #pragma clang diagnostic push
 #pragma clang diagnostic ignored "-Wfloat-equal"
 #pragma clang diagnostic ignored "-Wsign-conversion"
 #pragma clang diagnostic ignored "-Wshorten-64-to-32"
 #pragma clang diagnostic ignored "-Wconversion"
 #pragma clang diagnostic ignored "-Wimplicit-int-conversion"
 #pragma clang diagnostic ignored "-Wimplicit-float-conversion"
 #pragma clang diagnostic ignored "-Wswitch-enum"
 #pragma clang diagnostic ignored "-Wshadow-all"
 #pragma clang diagnostic ignored "-Wextra-semi"
 #pragma clang diagnostic ignored "-Wzero-as-null-pointer-constant"
 #pragma clang diagnostic ignored "-Wmissing-field-initializers"
#elif defined (__GNUC__)
 #pragma GCC diagnostic push
 #pragma GCC diagnostic ignored "-Wfloat-equal"
 #pragma GCC diagnostic ignored "-Wsign-conversion"
 #pragma GCC diagnostic ignored "-Wconversion"
 #pragma GCC diagnostic ignored "-Wswitch-enum"
 #pragma GCC diagnostic ignored "-Wshadow"
 #pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#include "consoleeq/ConsoleEq4.h"
#if defined (__clang__)
 #pragma clang diagnostic pop
#elif defined (__GNUC__)
 #pragma GCC diagnostic pop
#endif

//==============================================================================
/**
    1081-style 4-band console EQ module (LF / LMF / HMF / HF + 18 dB/oct HPF/LPF,
    output trim, always-on "analog" saturation with DRIVE, EQ bypass), wrapping consoleeq::ConsoleEq4.

    - Parameters live in the processor's AudioProcessorValueTreeState (host-automatable);
      raw parameter pointers are cached once and pushed into the DSP each block as lock-free
      atomic stores. The DSP smooths every change itself (no zipper / clicks).
    - process() is realtime-safe (no allocation/locks); prepare() sizes all state.
    - Zero latency (matched biquads, no oversampling).
*/
class EqSection
{
public:
    static constexpr const char* stateType = "EQ";   // APVTS state tree type

    /** Stable parameter IDs (hosts store automation by ID - never rename). */
    struct IDs
    {
        static juce::String freq   (int band);   // eq_lf_freq ...
        static juce::String gain   (int band);   // eq_lf_gain ...
        static inline const juce::String lfShelf { "eq_lf_shelf" }, hfShelf { "eq_hf_shelf" };
        static inline const juce::String lmfHiQ  { "eq_lmf_hiq" },  hmfHiQ  { "eq_hmf_hiq" };
        static inline const juce::String hpf     { "eq_hpf" },      lpf     { "eq_lpf" };   // index 0 = Off
        static inline const juce::String trim    { "eq_trim" };
        static inline const juce::String drive   { "eq_drive" };
        static inline const juce::String bypassAll { "eq_bypass" };

        /** Retired IDs (per-band IN/OUT, ANALOG switch): no longer parameters, but they may
            still appear in older saved states, where they are stripped and ignored. */
        static bool isRetired (const juce::String& id);
    };

    static constexpr int numBands = 4;
    static const char* bandName (int band);            // "LF", "LMF", "HMF", "HF"

    /** Short panel labels for each stepped position ("33", "1.2k", "OFF", ...). */
    static juce::StringArray stepLabels (const juce::String& choiceParamID);

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    /** Cache raw parameter pointers (call once, after the APVTS is constructed). */
    void attach (juce::AudioProcessorValueTreeState& apvts);

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void process (juce::AudioBuffer<float>& buffer);
    int  getLatency() const noexcept { return eq.getLatencySamples(); }

    /** Reset every EQ parameter to its default (used when loading pre-EQ sessions). */
    static void resetToDefaults (juce::AudioProcessorValueTreeState& apvts);

    /** Copy of a saved EQ state with retired parameters removed (bands always in, analog always on). */
    static juce::ValueTree withoutRetiredParameters (const juce::ValueTree& state);

private:
    void pushParameters() noexcept;

    consoleeq::ConsoleEq4 eq;
    bool prepared = false;

    std::atomic<float>* pFreq[numBands] {};
    std::atomic<float>* pGain[numBands] {};
    std::atomic<float>* pLfShelf = nullptr;
    std::atomic<float>* pHfShelf = nullptr;
    std::atomic<float>* pLmfHiQ  = nullptr;
    std::atomic<float>* pHmfHiQ  = nullptr;
    std::atomic<float>* pHpf     = nullptr;
    std::atomic<float>* pLpf     = nullptr;
    std::atomic<float>* pTrim    = nullptr;
    std::atomic<float>* pDrive   = nullptr;
    std::atomic<float>* pBypassAll = nullptr;
};
