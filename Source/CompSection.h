#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "optocomp/OptoCompressor.h"

//==============================================================================
/**
    LA-3A-style optical compressor module (Lite build), wrapping optocomp::OptoCompressor.
    Sits after the EQ: IR loader -> EQ -> compressor.

    - Front panel like the hardware: GAIN, PEAK REDUCTION, plus BYPASS and the VU meter
      mode switch (Gain Reduction / Output). No Mix, HF Emphasis or Comp/Limit.
    - Defaults are fully neutral (Peak Reduction 0, Gain 0 dB, not bypassed): the
      compressor is bit-transparent until Peak Reduction is turned up, so sessions saved
      before the compressor existed sound exactly as before.
    - Meter values are published to the UI with lock-free atomics ("max since last read").
    - Zero latency; process() is realtime-safe.
*/
class CompSection
{
public:
    /** Stable parameter IDs (hosts store automation by ID - never rename). */
    struct IDs
    {
        static inline const juce::String gain      { "comp_gain" };
        static inline const juce::String peak      { "comp_peak" };
        static inline const juce::String bypass    { "comp_bypass" };
        static inline const juce::String meterMode { "comp_meter" };   // 0 = Gain Reduction, 1 = Output
    };

    static constexpr float defaultGainDb = 0.0f, defaultPeak = 0.0f;

    /** Adds the compressor parameters to the shared (Lite) parameter layout. */
    static void addParameters (juce::AudioProcessorValueTreeState::ParameterLayout&);

    void attach (juce::AudioProcessorValueTreeState& apvts);
    void prepare (double sampleRate);
    void process (juce::AudioBuffer<float>& buffer) noexcept;
    int  getLatency() const noexcept { return comp.getLatencySamples(); }

    /** Every comp_* parameter back to its default (used for sessions without a saved compressor). */
    static void resetToDefaults (juce::AudioProcessorValueTreeState& apvts);

    /** After apvts.replaceState(): comp_* parameters absent from the loaded tree go to their defaults. */
    static void defaultMissingParameters (juce::AudioProcessorValueTreeState& apvts, const juce::ValueTree& loaded);

    // Meter feed (UI thread). Both return the maximum since the previous call and reset it.
    float takeGainReductionDb() noexcept   { return meterGrDb.exchange (0.0f); }
    float takeOutputMeanSquare() noexcept  { return meterOutMs.exchange (0.0f); }

private:
    static void storeMax (std::atomic<float>& a, float v) noexcept
    {
        auto cur = a.load (std::memory_order_relaxed);
        while (v > cur && ! a.compare_exchange_weak (cur, v, std::memory_order_relaxed)) {}
    }

    optocomp::OptoCompressor comp;

    std::atomic<float>* pGain = nullptr;
    std::atomic<float>* pPeak = nullptr;
    std::atomic<float>* pBypass = nullptr;

    std::atomic<float> meterGrDb { 0.0f }, meterOutMs { 0.0f };
};
