#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <functional>
#include <memory>

//==============================================================================
/**
    VSTHostSection — a 5-slot serial plugin host.

    Signal flow: slot 0 -> slot 1 -> ... -> slot 4 (bypassed/empty slots are skipped).

    Threading model:
      - processChain() runs on the audio thread and takes `chainLock` with a
        *try-lock*: if the message thread is swapping a plugin at that instant,
        the block simply passes through unprocessed (never blocks audio).
      - loadPlugin()/unloadPlugin()/setState() run on the message thread. New
        instances are created, configured, prepared and state-restored BEFORE
        being swapped in; old instances are destroyed AFTER the swap, outside the lock.
      - getState() uses a separate `slotsLock` so saving a session never stalls audio.
      - scanForPlugins() runs PluginDirectoryScanner on a background juce::Thread and
        reports completion on the message thread.
*/
class VSTHostSection
{
public:
    static constexpr int numSlots = 5;

    /** UI components register as listeners (all callbacks arrive on the message thread). */
    struct Listener
    {
        virtual ~Listener() = default;
        virtual void slotAboutToChange (int /*slot*/) {}   // close editors before the instance dies
        virtual void slotChanged (int /*slot*/) {}
        virtual void scanStateChanged (bool /*isScanning*/) {}
    };

    VSTHostSection();
    ~VSTHostSection();

    //==========================================================================
    void prepare (double sampleRate, int maximumBlockSize);
    void release();

    //==========================================================================
    /** Scans the given folders (or the formats' default folders if empty) on a background thread. */
    void scanForPlugins (juce::StringArray searchPaths, std::function<void()> onComplete = nullptr);
    bool isScanning() const noexcept { return scanning.load(); }

    bool loadPlugin (int slot, const juce::PluginDescription& desc);
    bool loadPlugin (int slot, const juce::PluginDescription& desc, juce::String& errorMessage);
    void unloadPlugin (int slot);

    void processChain (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi);

    void setBypassed (int slot, bool shouldBypass);
    bool isBypassed (int slot) const;

    /** Message thread only. */
    juce::AudioPluginInstance* getPlugin (int slot) const;

    int  getTotalLatency() const;
    void setPlayHead (juce::AudioPlayHead* newPlayHead) noexcept { playHead.store (newPlayHead); }

    juce::ValueTree getState() const;
    void setState (const juce::ValueTree& state);

    juce::KnownPluginList&          getKnownPlugins() noexcept   { return knownPlugins; }
    juce::AudioPluginFormatManager& getFormatManager() noexcept  { return formatManager; }

    void addListener (Listener* l)    { listeners.add (l); }
    void removeListener (Listener* l) { listeners.remove (l); }

    /** Called (message thread) whenever the chain changes, e.g. so the processor can update latency. */
    std::function<void()> onChainChanged;

    static const juce::Identifier stateType;

    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownPlugins;

private:
    class ScanThread;

    static bool isValidSlot (int s) noexcept { return s >= 0 && s < numSlots; }
    std::unique_ptr<juce::AudioPluginInstance> createInstance (const juce::PluginDescription&, juce::String& error);
    void configureAndPrepare (juce::AudioPluginInstance&);
    void installInstance (int slot, std::unique_ptr<juce::AudioPluginInstance> newInstance);
    void notifyChainChanged();

    static juce::File getSettingsFolder();
    void saveKnownPlugins();
    void loadKnownPlugins();

    std::array<std::unique_ptr<juce::AudioPluginInstance>, numSlots> slots;
    std::array<std::atomic<bool>, numSlots> bypassed;

    juce::CriticalSection chainLock;   // audio thread (try-lock) vs. swaps
    juce::CriticalSection slotsLock;   // state reads vs. swaps

    juce::AudioBuffer<float> scratch;  // multi-channel buffer for plugins with >2 channels
    static constexpr int maxScratchChannels = 32;

    double currentSampleRate = 44100.0;
    int    currentBlockSize  = 512;
    bool   isPrepared        = false;

    std::atomic<juce::AudioPlayHead*> playHead { nullptr };

    std::unique_ptr<ScanThread> scanThread;
    std::atomic<bool> scanning { false };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

    juce::ListenerList<Listener> listeners;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VSTHostSection)
};
