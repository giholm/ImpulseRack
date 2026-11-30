#include "VSTHostSection.h"
#include <mutex>

const juce::Identifier VSTHostSection::stateType { "VSTHost" };

namespace
{
    const juce::Identifier slotType     { "PluginSlot" };
    const juce::Identifier propIndex    { "index" };
    const juce::Identifier propBypassed { "bypassed" };
    const juce::Identifier propState    { "state" };
    const juce::Identifier descType     { "PLUGIN" };   // tag used by PluginDescription::createXml()
}

//==============================================================================
VSTHostSection::VSTHostSection()
{
    for (auto& b : bypassed)
        b.store (false);

    formatManager.addFormat (std::make_unique<juce::VST3PluginFormat>());
   #if JUCE_PLUGINHOST_AU && JUCE_MAC
    formatManager.addFormat (std::make_unique<juce::AudioUnitPluginFormat>());
   #endif

    scratch.setSize (maxScratchChannels, currentBlockSize);

    // Load the cached plugin list and the user's folders. Never scans automatically.
    loadKnownPlugins();
    loadScanFolders();
}

VSTHostSection::~VSTHostSection()
{
    alive->store (false);

    stopTimer();
    scanner.reset();
    folderChooser.reset();

    const juce::ScopedLock sl (slotsLock);
    const juce::ScopedLock cl (chainLock);

    for (auto& s : slots)
    {
        if (s != nullptr)
            s->releaseResources();
        s.reset();
    }
}

//==============================================================================
void VSTHostSection::prepare (double sampleRate, int maximumBlockSize)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    currentBlockSize  = juce::jmax (1, maximumBlockSize);

    const juce::ScopedLock cl (chainLock);
    scratch.setSize (maxScratchChannels, currentBlockSize, false, true, false);

    for (auto& s : slots)
        if (s != nullptr)
            configureAndPrepare (*s);

    isPrepared = true;
}

void VSTHostSection::release()
{
    const juce::ScopedLock cl (chainLock);

    for (auto& s : slots)
        if (s != nullptr)
            s->releaseResources();

    isPrepared = false;
}

//==============================================================================
juce::File VSTHostSection::getSettingsFolder()
{
    const auto vendorDir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                               .getChildFile ("MyStudio");
    auto dir = vendorDir.getChildFile ("ImpulseRack");
    dir.createDirectory();

    // One-time migration from the pre-rename settings folder (MyStudio/RackPlugin):
    // copy any file that does not yet exist in the new folder. The old folder is left untouched.
    static std::once_flag migrated;
    std::call_once (migrated, [&dir, &vendorDir]
    {
        const auto legacyDir = vendorDir.getChildFile ("RackPlugin");
        if (! legacyDir.isDirectory())
            return;

        for (auto* name : { "KnownPlugins.xml", "ScanFolders.xml", "ScanDeadMansPedal.txt" })
        {
            const auto src = legacyDir.getChildFile (name);
            const auto dst = dir.getChildFile (name);
            if (src.existsAsFile() && ! dst.exists())
                src.copyFileTo (dst);
        }
    });

    return dir;
}

void VSTHostSection::saveKnownPlugins()
{
    if (auto xml = knownPlugins.createXml())
        xml->writeTo (getSettingsFolder().getChildFile ("KnownPlugins.xml"));
}

void VSTHostSection::loadKnownPlugins()
{
    const auto file = getSettingsFolder().getChildFile ("KnownPlugins.xml");

    if (file.existsAsFile())
        if (auto xml = juce::parseXML (file))
            knownPlugins.recreateFromXml (*xml);

    // If the host crashed during the previous scan, blacklist the culprit right away
    // so it shows up as skipped (and is never loaded) without needing a new scan.
    const auto pedal = getDeadMansPedalFile();
    if (pedal.existsAsFile() && pedal.getSize() > 0)
    {
        juce::PluginDirectoryScanner::applyBlacklistingsFromDeadMansPedal (knownPlugins, pedal);
        pedal.deleteFile();
        saveKnownPlugins();
    }
}

//==============================================================================
//  Plugin library: user-chosen scan folders
//==============================================================================
juce::File VSTHostSection::getDeadMansPedalFile()
{
    return getSettingsFolder().getChildFile ("ScanDeadMansPedal.txt");
}

juce::File VSTHostSection::getDefaultVST3Folder()
{
   #if JUCE_MAC
    return juce::File ("~/Library/Audio/Plug-Ins/VST3");
   #elif JUCE_WINDOWS
    return juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory)
               .getChildFile ("Common Files").getChildFile ("VST3");
   #else
    return juce::File ("~/.vst3");
   #endif
}

void VSTHostSection::saveScanFolders()
{
    juce::XmlElement xml ("ScanFolders");
    for (auto& f : scanFolders)
        xml.createNewChildElement ("Folder")->setAttribute ("path", f);

    xml.writeTo (getSettingsFolder().getChildFile ("ScanFolders.xml"));
}

void VSTHostSection::loadScanFolders()
{
    scanFolders.clear();
    const auto file = getSettingsFolder().getChildFile ("ScanFolders.xml");

    if (file.existsAsFile())
        if (auto xml = juce::parseXML (file))
            for (auto* e : xml->getChildWithTagNameIterator ("Folder"))
                scanFolders.addIfNotAlreadyThere (e->getStringAttribute ("path"));

    scanFolders.removeEmptyStrings();
}

void VSTHostSection::setScanFolders (const juce::StringArray& folders)
{
    scanFolders.clear();
    for (auto& f : folders)
        if (juce::File::isAbsolutePath (f))
            scanFolders.addIfNotAlreadyThere (juce::File (f).getFullPathName());

    saveScanFolders();
    notifyLibraryChanged();
}

void VSTHostSection::addScanFolder (const juce::File& folder)
{
    auto folders = scanFolders;
    folders.addIfNotAlreadyThere (folder.getFullPathName());
    setScanFolders (folders);
}

void VSTHostSection::clearScanFolders()
{
    setScanFolders ({});
}

void VSTHostSection::chooseScanFolder (bool addToExisting)
{
    if (isScanning())
        return;

    auto startDir = scanFolders.isEmpty() ? getDefaultVST3Folder() : juce::File (scanFolders[0]);
    if (! startDir.isDirectory())
        startDir = juce::File::getSpecialLocation (juce::File::userHomeDirectory);

    folderChooser = std::make_unique<juce::FileChooser> ("Select your VST3 plug-in folder", startDir);

    static constexpr int chooserFlags = juce::FileBrowserComponent::openMode
                                      | juce::FileBrowserComponent::canSelectDirectories;

    auto aliveFlag = alive;
    folderChooser->launchAsync (chooserFlags, [this, aliveFlag, addToExisting] (const juce::FileChooser& fc)
    {
        if (! aliveFlag->load())
            return;

        const auto folder = fc.getResult();
        if (! folder.isDirectory())
            return;   // cancelled

        if (addToExisting)
            addScanFolder (folder);
        else
            setScanFolders ({ folder.getFullPathName() });

        scanVST3Folders();   // explicit user action -> scan the chosen folder(s) now
    });
}

//==============================================================================
//  Scanning (message thread, one file per timer tick)
//==============================================================================
bool VSTHostSection::isSelf (const juce::String& fileOrIdentifier)
{
    // VST3 / AU bundles of this plug-in ...
    const auto name = juce::File::isAbsolutePath (fileOrIdentifier)
                          ? juce::File (fileOrIdentifier).getFileNameWithoutExtension()
                          : juce::String();

    if (name.equalsIgnoreCase ("RackPlugin") || name.equalsIgnoreCase ("ImpulseRack"))
        return true;

    // ... and AU identifiers, which look like "AudioUnit:Effects/aufx,RKPL,Myst".
    return fileOrIdentifier.containsIgnoreCase ("RKPL,Myst");
}

bool VSTHostSection::scanVST3Folders()
{
    if (isScanning() || scanFolders.isEmpty())
        return false;

    for (auto* format : formatManager.getFormats())
    {
        if (format->getName() != juce::VST3PluginFormat::getFormatName())
            continue;

        juce::FileSearchPath path;
        for (auto& f : scanFolders)
            if (juce::File (f).isDirectory())
                path.add (juce::File (f));

        path.removeRedundantPaths();
        return startScan (*format, format->searchPathsForPlugins (path, true, false));
    }

    return false;
}

bool VSTHostSection::canScanAudioUnits() noexcept
{
   #if JUCE_PLUGINHOST_AU && JUCE_MAC
    return true;
   #else
    return false;
   #endif
}

bool VSTHostSection::scanAudioUnits()
{
    if (isScanning() || ! canScanAudioUnits())
        return false;

    for (auto* format : formatManager.getFormats())
        if (format->getName() == "AudioUnit")
            return startScan (*format, format->searchPathsForPlugins ({}, true, false));

    return false;
}

bool VSTHostSection::startScan (juce::AudioPluginFormat& format, juce::StringArray identifiers)
{
    // Never scan ourselves (loading ImpulseRack inside ImpulseRack is pointless and risky;
    // older builds were called RackPlugin, so both names are skipped).
    for (int i = identifiers.size(); --i >= 0;)
        if (isSelf (identifiers[i]))
            identifiers.remove (i);

    // Empty search path: the scanner gets exactly our filtered list. Setting the list
    // also applies the dead-man's-pedal: anything that crashed last time is
    // blacklisted (and therefore skipped by KnownPluginList::scanAndAddFile).
    scanner = std::make_unique<juce::PluginDirectoryScanner> (knownPlugins, format, juce::FileSearchPath(),
                                                              true, getDeadMansPedalFile(), false);
    scanner->setFilesOrIdentifiersToScan (identifiers);

    scanTotal    = identifiers.size();
    scanDone     = 0;
    nextScanName = scanner->getNextPluginFileThatWillBeScanned();
    lastFailedFiles.clear();

    scanning.store (true);
    listeners.call ([] (Listener& l) { l.scanStateChanged (true); });

    startTimer (15);
    return true;
}

void VSTHostSection::timerCallback()
{
    if (scanner == nullptr)
    {
        stopTimer();
        return;
    }

    juce::String name;
    const bool more = scanner->scanNextFile (true, name);   // dead-man's-pedal is written around this call
    ++scanDone;

    if (! more)
    {
        finishScan();
        return;
    }

    nextScanName = scanner->getNextPluginFileThatWillBeScanned();
    listeners.call ([] (Listener& l) { l.scanStateChanged (true); });
}

void VSTHostSection::finishScan()
{
    stopTimer();

    if (scanner != nullptr)
        lastFailedFiles = scanner->getFailedFiles();

    scanner.reset();   // calls KnownPluginList::scanFinished()
    knownPlugins.sort (juce::KnownPluginList::sortAlphabetically, true);
    saveKnownPlugins();

    scanning.store (false);
    nextScanName.clear();
    listeners.call ([] (Listener& l) { l.scanStateChanged (false); });
    notifyLibraryChanged();
}

juce::String VSTHostSection::getScanStatus() const
{
    if (! isScanning())
        return {};

    return "SCANNING " + juce::String (juce::jmin (scanDone + 1, juce::jmax (1, scanTotal)))
         + "/" + juce::String (scanTotal)
         + (nextScanName.isNotEmpty() ? ": " + nextScanName : juce::String());
}

void VSTHostSection::clearPluginList()
{
    if (isScanning())
        return;

    knownPlugins.clear();
    knownPlugins.clearBlacklistedFiles();
    getDeadMansPedalFile().deleteFile();
    saveKnownPlugins();
    notifyLibraryChanged();
}

void VSTHostSection::notifyLibraryChanged()
{
    listeners.call ([] (Listener& l) { l.libraryChanged(); });
}

//==============================================================================
std::unique_ptr<juce::AudioPluginInstance> VSTHostSection::createInstance (const juce::PluginDescription& desc,
                                                                           juce::String& error)
{
    return formatManager.createPluginInstance (desc, currentSampleRate, currentBlockSize, error);
}

void VSTHostSection::configureAndPrepare (juce::AudioPluginInstance& instance)
{
    // Request a stereo main bus in and out where the plugin supports it.
    auto layout = instance.getBusesLayout();

    if (! layout.inputBuses.isEmpty())  layout.inputBuses.getReference (0)  = juce::AudioChannelSet::stereo();
    if (! layout.outputBuses.isEmpty()) layout.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();

    if (instance.checkBusesLayoutSupported (layout))
        instance.setBusesLayout (layout);

    instance.setRateAndBufferSizeDetails (currentSampleRate, currentBlockSize);
    instance.prepareToPlay (currentSampleRate, currentBlockSize);
}

void VSTHostSection::installInstance (int slot, std::unique_ptr<juce::AudioPluginInstance> newInstance)
{
    jassert (juce::MessageManager::existsAndIsCurrentThread());

    listeners.call ([slot] (Listener& l) { l.slotAboutToChange (slot); });

    std::unique_ptr<juce::AudioPluginInstance> old;
    {
        const juce::ScopedLock sl (slotsLock);
        const juce::ScopedLock cl (chainLock);
        old = std::move (slots[(size_t) slot]);
        slots[(size_t) slot] = std::move (newInstance);
    }

    if (old != nullptr)
        old->releaseResources();
    old.reset();   // destroyed outside both locks

    listeners.call ([slot] (Listener& l) { l.slotChanged (slot); });
    notifyChainChanged();
}

void VSTHostSection::notifyChainChanged()
{
    if (onChainChanged)
        onChainChanged();
}

bool VSTHostSection::loadPlugin (int slot, const juce::PluginDescription& desc)
{
    juce::String error;
    return loadPlugin (slot, desc, error);
}

bool VSTHostSection::loadPlugin (int slot, const juce::PluginDescription& desc, juce::String& errorMessage)
{
    if (! isValidSlot (slot))
        return false;

    auto instance = createInstance (desc, errorMessage);

    if (instance == nullptr)
    {
        DBG ("ImpulseRack: failed to load " << desc.name << ": " << errorMessage);
        return false;
    }

    configureAndPrepare (*instance);
    installInstance (slot, std::move (instance));
    return true;
}

void VSTHostSection::unloadPlugin (int slot)
{
    if (isValidSlot (slot))
        installInstance (slot, nullptr);
}

//==============================================================================
void VSTHostSection::processChain (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedTryLock tl (chainLock);
    if (! tl.isLocked())
        return;   // a swap is in progress: pass audio through untouched for this block

    const int numSamples  = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();

    if (numSamples <= 0 || numChannels <= 0)
        return;

    if (scratch.getNumSamples() < numSamples)
        scratch.setSize (maxScratchChannels, numSamples, false, false, true);

    auto* ph = playHead.load();

    for (int i = 0; i < numSlots; ++i)
    {
        auto* plugin = slots[(size_t) i].get();

        if (plugin == nullptr || bypassed[(size_t) i].load())
            continue;

        const int ins    = plugin->getTotalNumInputChannels();
        const int outs   = plugin->getTotalNumOutputChannels();
        const int needed = juce::jmax (2, ins, outs);

        if (needed > maxScratchChannels)
            continue;

        // Copy our (stereo) signal into the plugin's channel layout; clear extra channels.
        for (int ch = 0; ch < needed; ++ch)
        {
            if (ch < 2)
                scratch.copyFrom (ch, 0, buffer, juce::jmin (ch, numChannels - 1), 0, numSamples);
            else
                scratch.clear (ch, 0, numSamples);
        }

        juce::AudioBuffer<float> view (scratch.getArrayOfWritePointers(), needed, numSamples);

        plugin->setPlayHead (ph);

        {
            const juce::ScopedLock pluginLock (plugin->getCallbackLock());

            if (plugin->isSuspended())
                continue;

            plugin->processBlock (view, midi);
        }

        if (outs <= 0)
            continue;   // MIDI-only plugin: leave audio untouched

        for (int ch = 0; ch < numChannels; ++ch)
            buffer.copyFrom (ch, 0, scratch, juce::jmin (ch, outs - 1), 0, numSamples);
    }
}

//==============================================================================
void VSTHostSection::setBypassed (int slot, bool shouldBypass)
{
    if (! isValidSlot (slot))
        return;

    bypassed[(size_t) slot].store (shouldBypass);

    if (juce::MessageManager::existsAndIsCurrentThread())
        notifyChainChanged();
}

bool VSTHostSection::isBypassed (int slot) const
{
    return isValidSlot (slot) && bypassed[(size_t) slot].load();
}

juce::AudioPluginInstance* VSTHostSection::getPlugin (int slot) const
{
    return isValidSlot (slot) ? slots[(size_t) slot].get() : nullptr;
}

int VSTHostSection::getTotalLatency() const
{
    const juce::ScopedLock sl (slotsLock);
    int total = 0;

    for (int i = 0; i < numSlots; ++i)
        if (auto* p = slots[(size_t) i].get())
            if (! bypassed[(size_t) i].load())
                total += p->getLatencySamples();

    return total;
}

//==============================================================================
juce::ValueTree VSTHostSection::getState() const
{
    juce::ValueTree state (stateType);
    const juce::ScopedLock sl (slotsLock);

    for (int i = 0; i < numSlots; ++i)
    {
        juce::ValueTree slotTree (slotType);
        slotTree.setProperty (propIndex,    i,                            nullptr);
        slotTree.setProperty (propBypassed, bypassed[(size_t) i].load(), nullptr);

        if (auto* p = slots[(size_t) i].get())
        {
            if (auto descXml = p->getPluginDescription().createXml())
                slotTree.appendChild (juce::ValueTree::fromXml (*descXml), nullptr);

            juce::MemoryBlock mb;
            p->getStateInformation (mb);
            slotTree.setProperty (propState, mb.toBase64Encoding(), nullptr);
        }

        state.appendChild (slotTree, nullptr);
    }

    return state;
}

void VSTHostSection::setState (const juce::ValueTree& state)
{
    if (! state.hasType (stateType))
        return;

    // Plugin instantiation must happen on the message thread.
    if (! juce::MessageManager::existsAndIsCurrentThread())
    {
        auto copy = state.createCopy();
        auto aliveFlag = alive;
        juce::MessageManager::callAsync ([this, aliveFlag, copy]
        {
            if (aliveFlag->load())
                setState (copy);
        });
        return;
    }

    for (int i = 0; i < numSlots; ++i)
    {
        const auto slotTree = state.getChildWithProperty (propIndex, i);

        if (! slotTree.isValid())
        {
            unloadPlugin (i);
            continue;
        }

        bypassed[(size_t) i].store ((bool) slotTree.getProperty (propBypassed, false));

        const auto descTree = slotTree.getChildWithName (descType);
        juce::PluginDescription desc;
        std::unique_ptr<juce::XmlElement> descXml = descTree.isValid() ? descTree.createXml() : nullptr;

        if (descXml == nullptr || ! desc.loadFromXml (*descXml))
        {
            unloadPlugin (i);
            continue;
        }

        juce::String error;
        auto instance = createInstance (desc, error);

        if (instance == nullptr)
        {
            DBG ("ImpulseRack: could not restore slot " << i << " (" << desc.name << "): " << error);
            unloadPlugin (i);
            continue;
        }

        configureAndPrepare (*instance);

        juce::MemoryBlock mb;
        if (mb.fromBase64Encoding (slotTree.getProperty (propState).toString()) && mb.getSize() > 0)
            instance->setStateInformation (mb.getData(), (int) mb.getSize());

        installInstance (i, std::move (instance));
    }

    notifyChainChanged();
}
