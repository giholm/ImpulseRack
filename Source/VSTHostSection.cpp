#include "VSTHostSection.h"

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
/** Background scanner: runs PluginDirectoryScanner for every registered format. */
class VSTHostSection::ScanThread : public juce::Thread
{
public:
    ScanThread (VSTHostSection& o, juce::StringArray paths, std::function<void()> cb)
        : juce::Thread ("RackPlugin Scanner"), owner (o), searchPaths (std::move (paths)), onComplete (std::move (cb)) {}

    void run() override
    {
        const auto deadMansPedal = getSettingsFolder().getChildFile ("ScanDeadMansPedal.txt");

        for (auto* format : owner.formatManager.getFormats())
        {
            if (threadShouldExit())
                break;

            juce::FileSearchPath path;
            if (searchPaths.isEmpty())
                path = format->getDefaultLocationsToSearch();
            else
                for (auto& p : searchPaths)
                    path.add (juce::File (p));

            juce::PluginDirectoryScanner scanner (owner.knownPlugins, *format, path, true, deadMansPedal, false);
            juce::String nameBeingScanned;

            while (! threadShouldExit() && scanner.scanNextFile (true, nameBeingScanned)) {}
        }

        owner.saveKnownPlugins();

        // Report back on the message thread; `alive` guards against the host being destroyed.
        auto aliveFlag = owner.alive;
        auto* ownerPtr = &owner;
        auto cb = onComplete;

        juce::MessageManager::callAsync ([aliveFlag, ownerPtr, cb]
        {
            if (! aliveFlag->load())
                return;

            ownerPtr->scanning.store (false);
            ownerPtr->listeners.call ([] (VSTHostSection::Listener& l) { l.scanStateChanged (false); });

            if (cb)
                cb();
        });
    }

private:
    VSTHostSection& owner;
    juce::StringArray searchPaths;
    std::function<void()> onComplete;
};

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
    loadKnownPlugins();
}

VSTHostSection::~VSTHostSection()
{
    alive->store (false);

    if (scanThread != nullptr)
        scanThread->stopThread (10000);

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
    auto dir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("MyStudio").getChildFile ("RackPlugin");
    dir.createDirectory();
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
}

void VSTHostSection::scanForPlugins (juce::StringArray searchPaths, std::function<void()> onComplete)
{
    if (scanning.load())
        return;

    if (scanThread != nullptr)
        scanThread->stopThread (2000);   // previous (finished) thread object

    scanning.store (true);
    listeners.call ([] (Listener& l) { l.scanStateChanged (true); });

    scanThread = std::make_unique<ScanThread> (*this, std::move (searchPaths), std::move (onComplete));
    scanThread->startThread();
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
        DBG ("RackPlugin: failed to load " << desc.name << ": " << errorMessage);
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
            DBG ("RackPlugin: could not restore slot " << i << " (" << desc.name << "): " << error);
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
