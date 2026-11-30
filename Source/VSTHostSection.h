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
      - Plugin scanning is incremental on the MESSAGE thread (one plugin file per
        timer tick, like JUCE's own PluginListComponent default). Many plugins are
        not safe to instantiate from a background thread, which can crash the host.

    Plugin library (scan folders):
      - Only the folders the user chose ("SELECT VST3 FOLDER") are scanned; system
        default locations are never searched and nothing is scanned automatically.
      - The folders are persisted in ScanFolders.xml next to KnownPlugins.xml.
      - A dead-man's-pedal file records the plugin being scanned; if the host crashes
        during a scan, that plugin is blacklisted and skipped on the next scan.
      - ImpulseRack itself (and older RackPlugin builds) is never scanned. Audio Units (macOS) are only scanned on
        explicit request (scanAudioUnits()), as AU discovery is system-wide.
*/
class VSTHostSection : private juce::Timer
{
public:
    static constexpr int numSlots = 5;

    /** UI components register as listeners (all callbacks arrive on the message thread). */
    struct Listener
    {
        virtual ~Listener() = default;
        virtual void slotAboutToChange (int /*slot*/) {}   // close editors before the instance dies
        virtual void slotChanged (int /*slot*/) {}
        virtual void scanStateChanged (bool /*isScanning*/) {}   // also sent on scan progress
        virtual void libraryChanged() {}                          // folders / plugin list changed
    };

    VSTHostSection();
    ~VSTHostSection() override;

    //==========================================================================
    void prepare (double sampleRate, int maximumBlockSize);
    void release();

    //==========================================================================
    // Plugin library ------------------------------------------------------------
    juce::StringArray getScanFolders() const { return scanFolders; }
    void setScanFolders (const juce::StringArray& folders);
    void addScanFolder (const juce::File& folder);
    void clearScanFolders();

    /** Opens an async folder chooser (message thread). The chosen folder replaces the
        current list (or is added to it) and is then scanned. */
    void chooseScanFolder (bool addToExisting);

    /** Scans ONLY the user-chosen VST3 folders. Returns false (and does nothing) if no
        folder is set or a scan is already running. */
    bool scanVST3Folders();

    /** Scans the system's Audio Units (macOS only; returns false elsewhere). */
    bool scanAudioUnits();
    static bool canScanAudioUnits() noexcept;

    /** Forgets all scanned plugins, the blacklist and the dead-man's-pedal. */
    void clearPluginList();

    bool isScanning() const noexcept { return scanning.load(); }
    juce::String getScanStatus() const;                   // e.g. "SCANNING 3/12: FabFilter Pro-Q 3"
    int getNumBlacklisted() const { return knownPlugins.getBlacklistedFiles().size(); }
    juce::StringArray getLastFailedFiles() const { return lastFailedFiles; }

    static juce::File getDefaultVST3Folder();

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
    const juce::KnownPluginList&    getKnownPlugins() const noexcept { return knownPlugins; }
    juce::AudioPluginFormatManager& getFormatManager() noexcept  { return formatManager; }

    void addListener (Listener* l)    { listeners.add (l); }
    void removeListener (Listener* l) { listeners.remove (l); }

    /** Called (message thread) whenever the chain changes, e.g. so the processor can update latency. */
    std::function<void()> onChainChanged;

    static const juce::Identifier stateType;

    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownPlugins;

private:
    void timerCallback() override;   // one scan step
    bool startScan (juce::AudioPluginFormat& format, juce::StringArray identifiers);
    void finishScan();
    void notifyLibraryChanged();
    static bool isSelf (const juce::String& fileOrIdentifier);
    static juce::File getDeadMansPedalFile();
    void saveScanFolders();
    void loadScanFolders();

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

    juce::StringArray scanFolders;                          // message thread only
    std::unique_ptr<juce::PluginDirectoryScanner> scanner;   // active scan (message thread)
    std::unique_ptr<juce::FileChooser> folderChooser;
    juce::String nextScanName;
    int scanTotal = 0, scanDone = 0;
    juce::StringArray lastFailedFiles;
    std::atomic<bool> scanning { false };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

    juce::ListenerList<Listener> listeners;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VSTHostSection)
};
