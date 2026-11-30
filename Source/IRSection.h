#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <array>

//==============================================================================
/**
    IRSection — dual impulse-response (convolution) engine.

    This is a plain DSP helper owned by the AudioProcessor (it is NOT an
    AudioProcessor itself). It holds two juce::dsp::Convolution engines (IR A
    and IR B). Each IR is fully wet (100 % convolved) and scaled by its own gain;
    the two are combined with an equal-power crossfade:

        wetA'  = convA(in) * gainA        wetB' = convB(in) * gainB
        output = wetA' * cos(blend * pi/2) + wetB' * sin(blend * pi/2)

    blend: 0 = only IR A, 1 = only IR B, 0.5 = equal mix (default).
    If only one IR is active (the other bypassed or not loaded) that IR is output
    at full level and the blend is ignored. If neither is active the dry input
    passes through. Every transition is smoothed so toggling never clicks.

    Threading:
      - Parameters (gain/blend/bypass) are std::atomic and may be set from any thread.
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

    void  setBlend (float newBlend);                 // 0 = only IR A, 1 = only IR B
    float getBlend() const;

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
    std::atomic<bool>&      bypass (int slot) noexcept { return slot == 0 ? bypassA : bypassB; }

    const std::atomic<float>& gain   (int slot) const noexcept { return slot == 0 ? gainA : gainB; }
    const std::atomic<bool>&  bypass (int slot) const noexcept { return slot == 0 ? bypassA : bypassB; }

    //==========================================================================
    // The two convolution engines (IR A / IR B)
    juce::dsp::Convolution irA, irB;

    // User parameters (written by UI / state restore, read by the audio thread)
    std::atomic<float> gainA { 0.0f },  gainB { 0.0f };    // dB
    std::atomic<float> blend { 0.5f };                     // 0 = A .. 1 = B
    std::atomic<bool>  bypassA { false }, bypassB { false };
    std::array<std::atomic<bool>, numSlots> loaded;        // has an IR been loaded?

    // Per-slot smoothers (audio thread only)
    // levelSmoothers fade a slot in/out when it becomes (in)active (bypass / IR loaded).
    std::array<juce::SmoothedValue<float>, numSlots> gainSmoothers, levelSmoothers;
    juce::SmoothedValue<float> blendSmoother;

    // Scratch buffers allocated in prepare()
    juce::AudioBuffer<float> dryBuffer;   // copy of the input (for dry pass-through)
    std::array<juce::AudioBuffer<float>, numSlots> wetBuffers;

    // File paths of the loaded IRs (message thread / state, guarded by fileLock)
    juce::CriticalSection fileLock;
    std::array<juce::File, numSlots> irFiles;

    double currentSampleRate = 44100.0;
    int    preparedChannels  = 2;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (IRSection)
};
