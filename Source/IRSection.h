#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>
#include <juce_dsp/juce_dsp.h>
#include <juce_audio_formats/juce_audio_formats.h>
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

    Phase / alignment:
      - Each slot has a manual PHASE (polarity invert) switch, applied as a short
        gain ramp from +1 to -1 so it never clicks.
      - ALIGN (on by default): when both IRs are loaded, a background job reads both
        files, cross-correlates their first 30 ms after the onset (lag search +/-10 ms,
        see IRAlign.h), delays the earlier IR with leading zeros and, if the peak
        correlation is negative, auto-inverts IR B. Manual PHASE is applied on top
        (effective B polarity = manual XOR auto).
        Lite build: ALIGN is always on (no switch); every load - file chooser, drag-drop,
        session restore - is auto-aligned, and the old "align" state flag is ignored.
      - All IR (re)loading runs on one background job thread, so jobs are serialised
        and the newest request always wins.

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
    ~IRSection() override;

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

    /** Manual polarity invert per slot (the PHASE button). */
    void  setPhaseFlipped (int slot, bool shouldFlip);
    bool  isPhaseFlipped (int slot) const;

    /** True if the slot's output is actually inverted (manual XOR ALIGN's auto-flip). */
    bool  isEffectivelyFlipped (int slot) const;
    bool  isAutoFlipped (int slot) const;

    /** ALIGN: time/polarity-align the two IRs when both are loaded. */
    void  setAlignEnabled (bool shouldAlign);
    bool  isAlignEnabled() const;

    /** Short status line for the UI, e.g. "ALIGNED: B +0.42 ms, POLARITY FLIPPED". */
    juce::String getAlignStatus() const;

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

    float targetPolarity (int slot) const noexcept { return isEffectivelyFlipped (slot) ? -1.0f : 1.0f; }

    bool storeIR (int slot, const juce::File& file);   // sets file + loaded flag, no rebuild
    void requestRebuild (int changedSlotMask);         // queues an IR (re)load job (bit n = slot n changed)
    void runRebuildJob (int jobGeneration);
    void setAlignStatus (const juce::String& text);

    //==========================================================================
    // The two convolution engines (IR A / IR B)
    juce::dsp::Convolution irA, irB;

    // User parameters (written by UI / state restore, read by the audio thread)
    std::atomic<float> gainA { 0.0f },  gainB { 0.0f };    // dB
    std::atomic<float> blend { 0.5f };                     // 0 = A .. 1 = B
    std::atomic<bool>  bypassA { false }, bypassB { false };
    std::array<std::atomic<bool>, numSlots> loaded;        // has an IR been loaded?
    std::array<std::atomic<bool>, numSlots> phaseFlip;     // manual PHASE switches
    std::array<std::atomic<bool>, numSlots> autoFlip;      // set by ALIGN (only B is ever auto-flipped)
    std::atomic<bool>  alignEnabled { true };

    // Per-slot smoothers (audio thread only)
    // levelSmoothers fade a slot in/out when it becomes (in)active (bypass / IR loaded).
    std::array<juce::SmoothedValue<float>, numSlots> gainSmoothers, levelSmoothers, polaritySmoothers;
    juce::SmoothedValue<float> blendSmoother;

    // Scratch buffers allocated in prepare()
    juce::AudioBuffer<float> dryBuffer;   // copy of the input (for dry pass-through)
    std::array<juce::AudioBuffer<float>, numSlots> wetBuffers;

    // File paths of the loaded IRs (message thread / state, guarded by fileLock)
    juce::CriticalSection fileLock;
    std::array<juce::File, numSlots> irFiles;

    double currentSampleRate = 44100.0;
    int    preparedChannels  = 2;

    // Alignment status text (guarded by statusLock)
    juce::CriticalSection statusLock;
    juce::String alignStatus { "ALIGN: LOAD BOTH IRS" };

    // Background (re)load jobs. Only touched on the job thread:
    std::array<bool, numSlots> convHoldsAligned { { false, false } };
    std::atomic<int> generation { 0 };
    std::atomic<int> pendingMask { 0 };   // slots that need a fresh load
    bool suppressRebuild = false;   // message thread, during setState

    // Declared last so it is destroyed first (its jobs use the members above).
    juce::ThreadPool jobPool { juce::ThreadPoolOptions{}.withThreadName ("IR align").withNumberOfThreads (1) };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (IRSection)
};
