#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <array>

//==============================================================================
/**
    IRSection — dual impulse-response (convolution) engine.

    This is a plain DSP helper owned by the AudioProcessor (it is NOT an
    AudioProcessor itself). It holds two juce::dsp::Convolution engines (IR A
    and IR B) and blends them:

        slotOut[s] = (dry * (1 - mix[s]) + wet[s] * mix[s]) * gain[s]
        output     = (slotOut[A] + slotOut[B])  (normalised by number of active slots)

    Normalisation: when both slots are active their outputs are averaged so the
    level stays at unity when both mixes are 0 (otherwise the dry signal would
    be doubled). When both slots are bypassed, the dry signal passes through.
    Bypass transitions are smoothed so toggling never clicks.

    Threading:
      - Parameters (gain/mix/bypass) are std::atomic and may be set from any thread.
      - loadIR() may be called from any thread; juce::dsp::Convolution decodes and
        prepares the impulse response on its own background thread and swaps it in
        lock-free on the audio thread.
      - process() must only be called from the audio thread.

    Change notifications (e.g. after setState) are broadcast with
    juce::ChangeBroadcaster so the UI can refresh itself.
*/
class IRSection : public juce::ChangeBroadcaster
{
public:
    static constexpr int   numSlots  = 2;
    static constexpr float minGainDb = -24.0f;
    static constexpr float maxGainDb =  12.0f;

    IRSection();
    ~IRSection() override = default;

    //==========================================================================
    /** Prepares both convolution engines and the internal scratch buffers. */
    void prepare (double sampleRate, int maximumBlockSize, int numChannels = 2);

    /** Clears convolution history / smoothing state. */
    void reset();

    //==========================================================================
    /** Loads an IR file into slot 0 (A) or 1 (B). Decoding happens on a background
        thread inside juce::dsp::Convolution. Returns false if the file doesn't exist. */
    bool loadIR (int slot, const juce::File& file);

    /** Removes the IR from a slot (the slot then behaves as a dry pass-through). */
    void clearIR (int slot);

    /** Runs both convolutions and blends them into the buffer (in place). */
    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi);

    //==========================================================================
    void  setGainDb (int slot, float newGainDb);
    float getGainDb (int slot) const;

    void  setMix (int slot, float newMix);           // 0 = dry, 1 = fully convolved
    float getMix (int slot) const;

    void  setBypassed (int slot, bool shouldBypass);
    bool  isBypassed (int slot) const;

    bool       hasIR (int slot) const;
    juce::File getIRFile (int slot) const;

    /** Latency introduced by the convolution engines, in samples. */
    int getLatency() const;

    //==========================================================================
    juce::ValueTree getState() const;
    void setState (const juce::ValueTree& state);

    static const juce::Identifier stateType;

private:
    //==========================================================================
    static bool isValidSlot (int slot) noexcept { return slot >= 0 && slot < numSlots; }

    juce::dsp::Convolution& conv   (int slot) noexcept { return slot == 0 ? irA : irB; }
    std::atomic<float>&     gain   (int slot) noexcept { return slot == 0 ? gainA : gainB; }
    std::atomic<float>&     mix    (int slot) noexcept { return slot == 0 ? mixA : mixB; }
    std::atomic<bool>&      bypass (int slot) noexcept { return slot == 0 ? bypassA : bypassB; }

    const std::atomic<float>& gain   (int slot) const noexcept { return slot == 0 ? gainA : gainB; }
    const std::atomic<float>& mix    (int slot) const noexcept { return slot == 0 ? mixA : mixB; }
    const std::atomic<bool>&  bypass (int slot) const noexcept { return slot == 0 ? bypassA : bypassB; }

    //==========================================================================
    // The two convolution engines (IR A / IR B)
    juce::dsp::Convolution irA, irB;

    // User parameters (written by UI / state restore, read by the audio thread)
    std::atomic<float> gainA { 0.0f },  gainB { 0.0f };    // dB
    std::atomic<float> mixA  { 1.0f },  mixB  { 1.0f };    // 0..1
    std::atomic<bool>  bypassA { false }, bypassB { false };
    std::array<std::atomic<bool>, numSlots> loaded;        // has an IR been loaded?

    // Per-slot smoothers (audio thread only)
    std::array<juce::SmoothedValue<float>, numSlots> gainSmoothers, mixSmoothers, levelSmoothers;

    // Scratch buffers allocated in prepare()
    juce::AudioBuffer<float> dryBuffer;
    std::array<juce::AudioBuffer<float>, numSlots> wetBuffers;

    // File paths of the loaded IRs (message thread / state, guarded by fileLock)
    juce::CriticalSection fileLock;
    std::array<juce::File, numSlots> irFiles;

    double currentSampleRate = 44100.0;
    int    preparedChannels  = 2;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (IRSection)
};
