#include "IRSection.h"
#include <cmath>

const juce::Identifier IRSection::stateType { "IRSection" };

namespace
{
    const juce::Identifier slotType     { "IRSlot" };
    const juce::Identifier propIndex    { "index" };
    const juce::Identifier propPath     { "path" };
    const juce::Identifier propRelPath  { "relativePath" };
    const juce::Identifier propGainDb   { "gainDb" };
    const juce::Identifier propBlend    { "blend" };   // on the IRSection root
    // Note: older sessions stored a per-slot "mix" property; it is simply ignored now.
    const juce::Identifier propBypassed { "bypassed" };

    constexpr double smoothingSeconds = 0.05;

    /** IR paths are also stored relative to the user's Documents folder so that
        sessions survive being moved between machines with the same folder layout. */
    juce::File getRelativeBase()
    {
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    }
}

//==============================================================================
IRSection::IRSection()
{
    for (auto& l : loaded)
        l.store (false);
}

//==============================================================================
void IRSection::prepare (double sampleRate, int maximumBlockSize, int numChannels)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    preparedChannels  = juce::jlimit (1, 2, numChannels);
    const int blockSize = juce::jmax (1, maximumBlockSize);

    const juce::dsp::ProcessSpec spec { currentSampleRate,
                                        (juce::uint32) blockSize,
                                        (juce::uint32) preparedChannels };
    irA.prepare (spec);
    irB.prepare (spec);

    dryBuffer.setSize (preparedChannels, blockSize, false, true, false);

    for (int s = 0; s < numSlots; ++s)
    {
        wetBuffers[(size_t) s].setSize (preparedChannels, blockSize, false, true, false);

        gainSmoothers[(size_t) s] .reset (currentSampleRate, smoothingSeconds);
        levelSmoothers[(size_t) s].reset (currentSampleRate, smoothingSeconds);
    }

    blendSmoother.reset (currentSampleRate, smoothingSeconds);
    reset();
}

void IRSection::reset()
{
    irA.reset();
    irB.reset();

    for (int s = 0; s < numSlots; ++s)
    {
        const bool active = loaded[(size_t) s].load() && ! bypass (s).load();
        gainSmoothers[(size_t) s] .setCurrentAndTargetValue (juce::Decibels::decibelsToGain (gain (s).load()));
        levelSmoothers[(size_t) s].setCurrentAndTargetValue (active ? 1.0f : 0.0f);
    }

    blendSmoother.setCurrentAndTargetValue (blend.load());
}

//==============================================================================
bool IRSection::loadIR (int slot, const juce::File& file)
{
    if (! isValidSlot (slot) || ! file.existsAsFile())
        return false;

    // Convolution::loadImpulseResponse is thread-safe: the file is read, resampled
    // and partitioned on the Convolution's background thread, then swapped into
    // the audio thread without locking.
    conv (slot).loadImpulseResponse (file,
                                     juce::dsp::Convolution::Stereo::yes,
                                     juce::dsp::Convolution::Trim::yes,
                                     0,  // 0 = use the whole IR
                                     juce::dsp::Convolution::Normalise::yes);

    {
        const juce::ScopedLock sl (fileLock);
        irFiles[(size_t) slot] = file;
    }

    loaded[(size_t) slot].store (true);
    sendChangeMessage();
    return true;
}

void IRSection::clearIR (int slot)
{
    if (! isValidSlot (slot))
        return;

    loaded[(size_t) slot].store (false);

    {
        const juce::ScopedLock sl (fileLock);
        irFiles[(size_t) slot] = juce::File();
    }

    sendChangeMessage();
}

//==============================================================================
void IRSection::process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const int numChannels = juce::jmin (buffer.getNumChannels(), preparedChannels);
    const int numSamples  = buffer.getNumSamples();

    if (numChannels <= 0 || numSamples <= 0)
        return;

    // Hosts occasionally exceed the announced block size; grow without shrinking.
    if (dryBuffer.getNumSamples() < numSamples)
    {
        dryBuffer.setSize (preparedChannels, numSamples, false, false, true);
        for (auto& w : wetBuffers)
            w.setSize (preparedChannels, numSamples, false, false, true);
    }

    // Copy the dry signal and pre-fill the wet buffers with it.
    for (int ch = 0; ch < numChannels; ++ch)
    {
        dryBuffer.copyFrom (ch, 0, buffer, ch, 0, numSamples);
        for (auto& w : wetBuffers)
            w.copyFrom (ch, 0, buffer, ch, 0, numSamples);
    }

    // Update smoother targets from the (atomic) parameters and convolve.
    for (int s = 0; s < numSlots; ++s)
    {
        const auto idx = (size_t) s;
        // A slot is "active" only when it has an IR and is not bypassed.
        const bool active = loaded[idx].load() && ! bypass (s).load();

        gainSmoothers[idx] .setTargetValue (juce::Decibels::decibelsToGain (gain (s).load()));
        levelSmoothers[idx].setTargetValue (active ? 1.0f : 0.0f);

        // Only run the (expensive) convolution when the slot is audible: active,
        // or still fading out after being bypassed.
        const bool audible = active || levelSmoothers[idx].isSmoothing()
                                    || levelSmoothers[idx].getCurrentValue() > 0.0f;

        if (loaded[idx].load() && audible)
        {
            auto block = juce::dsp::AudioBlock<float> (wetBuffers[idx])
                             .getSubsetChannelBlock (0, (size_t) numChannels)
                             .getSubBlock (0, (size_t) numSamples);

            juce::dsp::ProcessContextReplacing<float> context (block);
            conv (s).process (context);
        }
    }

    blendSmoother.setTargetValue (blend.load());

    // Per-sample combine. Each IR is 100 % wet, scaled by its gain. Weights:
    //   both active : equal-power crossfade  wA = cos(b*pi/2), wB = sin(b*pi/2)
    //   one active  : that IR at full level (blend ignored)
    //   none active : dry pass-through
    // lA/lB (0..1) fade smoothly between these cases so bypass/load never clicks.
    const float* dry[2] = { dryBuffer.getReadPointer (0),
                            dryBuffer.getReadPointer (juce::jmin (1, numChannels - 1)) };
    const float* wetA[2] = { wetBuffers[0].getReadPointer (0),
                             wetBuffers[0].getReadPointer (juce::jmin (1, numChannels - 1)) };
    const float* wetB[2] = { wetBuffers[1].getReadPointer (0),
                             wetBuffers[1].getReadPointer (juce::jmin (1, numChannels - 1)) };

    for (int i = 0; i < numSamples; ++i)
    {
        const float gA = gainSmoothers[0].getNextValue(),  gB = gainSmoothers[1].getNextValue();
        const float lA = levelSmoothers[0].getNextValue(), lB = levelSmoothers[1].getNextValue();
        const float b  = blendSmoother.getNextValue();

        const float angle = b * juce::MathConstants<float>::halfPi;
        const float cA = std::cos (angle), cB = std::sin (angle);

        // When the other slot is inactive, the crossfade weight is replaced by 1.
        const float wA     = lA * (lB * cA + (1.0f - lB));
        const float wB     = lB * (lA * cB + (1.0f - lA));
        const float dryAmt = (1.0f - lA) * (1.0f - lB);

        for (int ch = 0; ch < numChannels; ++ch)
            buffer.setSample (ch, i, wetA[ch][i] * gA * wA
                                   + wetB[ch][i] * gB * wB
                                   + dry[ch][i] * dryAmt);
    }
}

//==============================================================================
void IRSection::setGainDb (int slot, float newGainDb)
{
    if (isValidSlot (slot))
        gain (slot).store (juce::jlimit (minGainDb, maxGainDb, newGainDb));
}

float IRSection::getGainDb (int slot) const
{
    return isValidSlot (slot) ? gain (slot).load() : 0.0f;
}

void IRSection::setBlend (float newBlend)
{
    blend.store (juce::jlimit (0.0f, 1.0f, newBlend));
}

float IRSection::getBlend() const
{
    return blend.load();
}

void IRSection::setBypassed (int slot, bool shouldBypass)
{
    if (isValidSlot (slot))
        bypass (slot).store (shouldBypass);
}

bool IRSection::isBypassed (int slot) const
{
    return isValidSlot (slot) && bypass (slot).load();
}

bool IRSection::hasIR (int slot) const
{
    return isValidSlot (slot) && loaded[(size_t) slot].load();
}

juce::File IRSection::getIRFile (int slot) const
{
    if (! isValidSlot (slot))
        return {};

    const juce::ScopedLock sl (fileLock);
    return irFiles[(size_t) slot];
}

int IRSection::getLatency() const
{
    // Default-constructed Convolutions are zero-latency (non-uniform partitioning
    // with a direct-form head), but query them anyway in case that changes.
    return juce::jmax (irA.getLatency(), irB.getLatency());
}

//==============================================================================
juce::ValueTree IRSection::getState() const
{
    juce::ValueTree state (stateType);
    state.setProperty (propBlend, (double) getBlend(), nullptr);

    for (int s = 0; s < numSlots; ++s)
    {
        const auto file = getIRFile (s);

        juce::ValueTree slotTree (slotType);
        slotTree.setProperty (propIndex,    s,                                   nullptr);
        slotTree.setProperty (propPath,     file.getFullPathName(),              nullptr);
        slotTree.setProperty (propRelPath,  file == juce::File() ? juce::String()
                                                                 : file.getRelativePathFrom (getRelativeBase()),
                              nullptr);
        slotTree.setProperty (propGainDb,   (double) getGainDb (s),              nullptr);
        slotTree.setProperty (propBypassed, isBypassed (s),                      nullptr);

        state.appendChild (slotTree, nullptr);
    }

    return state;
}

void IRSection::setState (const juce::ValueTree& state)
{
    if (! state.hasType (stateType))
        return;

    setBlend ((float) (double) state.getProperty (propBlend, 0.5));   // default for old sessions

    for (int i = 0; i < state.getNumChildren(); ++i)
    {
        const auto slotTree = state.getChild (i);

        if (! slotTree.hasType (slotType))
            continue;

        const int s = (int) slotTree.getProperty (propIndex, -1);
        if (! isValidSlot (s))
            continue;

        setGainDb   (s, (float) (double) slotTree.getProperty (propGainDb, 0.0));
        setBypassed (s, (bool) slotTree.getProperty (propBypassed, false));

        // Resolve the IR file: absolute path first, then relative-to-Documents.
        juce::File file;
        const auto absPath = slotTree.getProperty (propPath).toString();
        const auto relPath = slotTree.getProperty (propRelPath).toString();

        if (juce::File::isAbsolutePath (absPath) && juce::File (absPath).existsAsFile())
            file = juce::File (absPath);
        else if (relPath.isNotEmpty() && getRelativeBase().getChildFile (relPath).existsAsFile())
            file = getRelativeBase().getChildFile (relPath);

        if (file.existsAsFile())
            loadIR (s, file);
        else
            clearIR (s);
    }

    sendChangeMessage();
}
