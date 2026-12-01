#include "IRSection.h"
#include "IRAlign.h"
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
    const juce::Identifier propPhase    { "phaseFlip" };   // per slot
    const juce::Identifier propAlign    { "align" };       // on the IRSection root

    constexpr double alignWindowMs  = 30.0;   // analysis window after the onset
    constexpr double alignMaxLagMs  = 10.0;   // lag search range (+/-)
    constexpr double minCorrForFlip = 0.2;    // only auto-flip polarity on a clear match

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
    for (int s = 0; s < numSlots; ++s)
    {
        loaded[(size_t) s].store (false);
        phaseFlip[(size_t) s].store (false);
        autoFlip[(size_t) s].store (false);
    }
}

IRSection::~IRSection()
{
    generation.fetch_add (1);           // make any queued job bail out early
    jobPool.removeAllJobs (true, 10000);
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
        polaritySmoothers[(size_t) s].reset (currentSampleRate, smoothingSeconds);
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
        polaritySmoothers[(size_t) s].setCurrentAndTargetValue (targetPolarity (s));
    }

    blendSmoother.setCurrentAndTargetValue (blend.load());
}

//==============================================================================
bool IRSection::loadIR (int slot, const juce::File& file)
{
    if (! storeIR (slot, file))
        return false;

    requestRebuild (1 << slot);
    sendChangeMessage();
    return true;
}

bool IRSection::storeIR (int slot, const juce::File& file)
{
    if (! isValidSlot (slot) || ! file.existsAsFile())
        return false;

    {
        const juce::ScopedLock sl (fileLock);
        irFiles[(size_t) slot] = file;
    }

    loaded[(size_t) slot].store (true);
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

    requestRebuild (0);   // the other IR may need to go back to its raw (unaligned) version
    sendChangeMessage();
}

//==============================================================================
void IRSection::requestRebuild (int changedSlotMask)
{
    if (suppressRebuild)
        return;

    pendingMask.fetch_or (changedSlotMask);
    const int jobGeneration = generation.fetch_add (1) + 1;

    if (alignEnabled.load() && loaded[0].load() && loaded[1].load())
        setAlignStatus ("ALIGNING...");

    jobPool.addJob ([this, jobGeneration] { runRebuildJob (jobGeneration); });
}

namespace
{
    /** Reads an audio file into a (max. 2-channel) buffer. Returns false on failure. */
    bool readIRFile (juce::AudioFormatManager& fm, const juce::File& file,
                     juce::AudioBuffer<float>& dest, double& sampleRate)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));

        if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
            return false;

        // Cap absurdly long files (IRs are normally well under a few seconds).
        const auto maxLength = (juce::int64) (reader->sampleRate * 30.0);
        const int length   = (int) juce::jmin (reader->lengthInSamples, maxLength);
        const int channels = (int) juce::jlimit (1u, 2u, reader->numChannels);

        dest.setSize (channels, length);
        reader->read (&dest, 0, length, 0, true, channels > 1);
        sampleRate = reader->sampleRate;
        return true;
    }

    /** Resamples every channel of buf by sourceRate -> targetRate. */
    void resampleBuffer (juce::AudioBuffer<float>& buf, double sourceRate, double targetRate)
    {
        const double ratio = sourceRate / targetRate;
        const int outLength = juce::jmax (1, (int) std::floor (buf.getNumSamples() / ratio));
        juce::AudioBuffer<float> out (buf.getNumChannels(), outLength);

        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        {
            juce::LagrangeInterpolator interp;
            interp.process (ratio, buf.getReadPointer (ch), out.getWritePointer (ch), outLength,
                            buf.getNumSamples(), 0);
        }

        buf = std::move (out);
    }

    std::vector<float> monoSum (const juce::AudioBuffer<float>& buf)
    {
        std::vector<float> mono ((size_t) buf.getNumSamples(), 0.0f);
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        {
            const auto* src = buf.getReadPointer (ch);
            for (size_t i = 0; i < mono.size(); ++i)
                mono[i] += src[i];
        }
        return mono;
    }

    /** First / last sample (over all channels) above -80 dB relative to the peak. */
    juce::Range<int> audibleRange (const juce::AudioBuffer<float>& buf)
    {
        const float threshold = buf.getMagnitude (0, buf.getNumSamples()) * 1.0e-4f;
        int first = buf.getNumSamples(), last = -1;

        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        {
            const auto* x = buf.getReadPointer (ch);
            for (int i = 0; i < buf.getNumSamples(); ++i)
                if (std::abs (x[i]) > threshold) { first = juce::jmin (first, i); break; }
            for (int i = buf.getNumSamples(); --i >= 0;)
                if (std::abs (x[i]) > threshold) { last = juce::jmax (last, i); break; }
        }

        return last < first ? juce::Range<int>() : juce::Range<int> (first, last + 1);
    }

    /** Copies src[srcStart..srcEnd) into a new buffer after `leadingZeros` zero samples. */
    juce::AudioBuffer<float> withLeadingZeros (const juce::AudioBuffer<float>& src, int leadingZeros,
                                               int srcStart, int srcEnd)
    {
        const int length = juce::jmax (1, leadingZeros + srcEnd - srcStart);
        juce::AudioBuffer<float> out (src.getNumChannels(), length);
        out.clear();

        for (int ch = 0; ch < src.getNumChannels(); ++ch)
            if (srcEnd > srcStart)
                out.copyFrom (ch, leadingZeros, src, ch, srcStart, srcEnd - srcStart);

        return out;
    }
}

void IRSection::runRebuildJob (int jobGeneration)
{
    // A newer request is queued behind this one: let it do the work.
    if (generation.load() != jobGeneration)
        return;

    // Slots whose file changed since the last job that actually loaded something.
    // If this job is superseded before loading, the mask is handed back.
    const int changedSlotMask = pendingMask.exchange (0);
    auto superseded = [this, jobGeneration, changedSlotMask]
    {
        if (generation.load() == jobGeneration)
            return false;

        pendingMask.fetch_or (changedSlotMask);
        return true;
    };

    const bool bothLoaded = loaded[0].load() && loaded[1].load();
    std::array<juce::File, numSlots> files;
    {
        const juce::ScopedLock sl (fileLock);
        files = irFiles;
    }

    auto loadRaw = [this] (int s, const juce::File& f)
    {
        // Original behaviour: Convolution reads, trims and normalises the file itself.
        conv (s).loadImpulseResponse (f, juce::dsp::Convolution::Stereo::yes,
                                      juce::dsp::Convolution::Trim::yes, 0,
                                      juce::dsp::Convolution::Normalise::yes);
        convHoldsAligned[(size_t) s] = false;
    };

    auto loadRawSlots = [&] (int mask)
    {
        for (int s = 0; s < numSlots; ++s)
            if (loaded[(size_t) s].load() && files[(size_t) s].existsAsFile()
                 && (((mask >> s) & 1) != 0 || convHoldsAligned[(size_t) s]))
                loadRaw (s, files[(size_t) s]);
    };

    if (! alignEnabled.load() || ! bothLoaded)
    {
        loadRawSlots (changedSlotMask);
        autoFlip[1].store (false);
        setAlignStatus (alignEnabled.load() ? "ALIGN: LOAD BOTH IRS" : "ALIGN OFF");
        sendChangeMessage();
        return;
    }

    //--------------------------------------------------------------------------
    // ALIGN on and both IRs loaded: read both files, find lag + polarity, rebuild.
    juce::AudioFormatManager formatManager;
    formatManager.registerBasicFormats();

    std::array<juce::AudioBuffer<float>, numSlots> bufs;
    std::array<double, numSlots> rates { { 0.0, 0.0 } };

    for (int s = 0; s < numSlots; ++s)
    {
        if (! readIRFile (formatManager, files[(size_t) s], bufs[(size_t) s], rates[(size_t) s]))
        {
            loadRawSlots (0b11);
            autoFlip[1].store (false);
            setAlignStatus ("ALIGN FAILED: CAN'T READ IR " + juce::String (s == 0 ? "A" : "B"));
            sendChangeMessage();
            return;
        }
    }

    // Analyse and rebuild both IRs at IR A's sample rate (Convolution resamples to the host rate later).
    const double rate = rates[0];
    if (std::abs (rates[1] - rate) > 0.5)
        resampleBuffer (bufs[1], rates[1], rate);

    if (superseded())
        return;

    const auto monoA = monoSum (bufs[0]);
    const auto monoB = monoSum (bufs[1]);
    const auto result = IRAlign::findAlignment (monoA, monoB, rate, alignWindowMs, alignMaxLagMs);

    if (! result.valid)
    {
        loadRawSlots (0b11);
        autoFlip[1].store (false);
        setAlignStatus ("ALIGN FAILED: SILENT IR");
        sendChangeMessage();
        return;
    }

    // lag > 0: B arrives later, so delay A; lag < 0: delay B. Then drop the leading
    // silence common to both (keeps their relative timing, adds no extra delay).
    const int padA = juce::jmax (0,  result.lagSamples);
    const int padB = juce::jmax (0, -result.lagSamples);

    const auto rangeA = audibleRange (bufs[0]);
    const auto rangeB = audibleRange (bufs[1]);
    const int commonLead = juce::jmin (rangeA.getStart() + padA, rangeB.getStart() + padB);

    auto alignedA = withLeadingZeros (bufs[0], padA, 0, juce::jmax (rangeA.getEnd(), 1));
    auto alignedB = withLeadingZeros (bufs[1], padB, 0, juce::jmax (rangeB.getEnd(), 1));

    auto dropLead = [commonLead] (juce::AudioBuffer<float>& b)
    {
        const int keep = b.getNumSamples() - commonLead;
        if (commonLead > 0 && keep > 0)
            b = withLeadingZeros (b, 0, commonLead, b.getNumSamples());
    };
    dropLead (alignedA);
    dropLead (alignedB);

    if (superseded())
        return;

    // Trim::no keeps the leading zeros we just inserted.
    conv (0).loadImpulseResponse (std::move (alignedA), rate, juce::dsp::Convolution::Stereo::yes,
                                  juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::yes);
    conv (1).loadImpulseResponse (std::move (alignedB), rate, juce::dsp::Convolution::Stereo::yes,
                                  juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::yes);
    convHoldsAligned = { { true, true } };

    const bool flip = result.correlation < -minCorrForFlip;
    autoFlip[1].store (flip);

    juce::String status;
    if (result.lagSamples == 0)
        status = "ALIGNED: 0.00 ms";
    else
        status << "ALIGNED: " << (result.lagSamples > 0 ? "A" : "B") << " +"
               << juce::String (1000.0 * std::abs (result.lagSamples) / rate, 2) << " ms";

    if (flip)
        status << ", POLARITY FLIPPED";
    else if (std::abs (result.correlation) < minCorrForFlip)
        status << ", WEAK MATCH";

    setAlignStatus (status);
    sendChangeMessage();
}

void IRSection::setAlignStatus (const juce::String& text)
{
    const juce::ScopedLock sl (statusLock);
    alignStatus = text;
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
        polaritySmoothers[idx].setTargetValue (targetPolarity (s));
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
        // Polarity ramps +1 <-> -1 over 50 ms, so PHASE / auto-flip changes never click.
        const float gA = gainSmoothers[0].getNextValue() * polaritySmoothers[0].getNextValue();
        const float gB = gainSmoothers[1].getNextValue() * polaritySmoothers[1].getNextValue();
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

void IRSection::setPhaseFlipped (int slot, bool shouldFlip)
{
    if (isValidSlot (slot))
        phaseFlip[(size_t) slot].store (shouldFlip);
}

bool IRSection::isPhaseFlipped (int slot) const
{
    return isValidSlot (slot) && phaseFlip[(size_t) slot].load();
}

bool IRSection::isAutoFlipped (int slot) const
{
    return isValidSlot (slot) && alignEnabled.load() && autoFlip[(size_t) slot].load();
}

bool IRSection::isEffectivelyFlipped (int slot) const
{
    return isPhaseFlipped (slot) != isAutoFlipped (slot);
}

void IRSection::setAlignEnabled (bool shouldAlign)
{
   #if IMPULSERACK_LITE
    shouldAlign = true;   // Lite: no ALIGN switch - every IR load is auto-aligned
   #endif
    if (alignEnabled.exchange (shouldAlign) == shouldAlign)
        return;

    if (! shouldAlign)
        autoFlip[1].store (false);

    requestRebuild (0);
    sendChangeMessage();
}

bool IRSection::isAlignEnabled() const
{
    return alignEnabled.load();
}

juce::String IRSection::getAlignStatus() const
{
    const juce::ScopedLock sl (statusLock);
    return alignStatus;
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
   #if ! IMPULSERACK_LITE
    state.setProperty (propAlign, isAlignEnabled(), nullptr);   // Lite: retired (always aligned)
   #endif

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
        slotTree.setProperty (propPhase,    isPhaseFlipped (s),                  nullptr);

        state.appendChild (slotTree, nullptr);
    }

    return state;
}

void IRSection::setState (const juce::ValueTree& state)
{
    if (! state.hasType (stateType))
        return;

    setBlend ((float) (double) state.getProperty (propBlend, 0.5));   // default for old sessions

    // Restore everything first, then (re)load the IRs with one background job.
    suppressRebuild = true;
   #if IMPULSERACK_LITE
    // Retired "align" flag from older Lite sessions is ignored: alignment is always on, and is
    // recomputed from the raw IR files (never from already-aligned audio), so a restored
    // session lands on exactly the same alignment as a fresh load - no double shift.
    setAlignEnabled (true);
   #else
    setAlignEnabled ((bool) state.getProperty (propAlign, true));
   #endif
    int changedMask = 0;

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
        setPhaseFlipped (s, (bool) slotTree.getProperty (propPhase, false));

        // Resolve the IR file: absolute path first, then relative-to-Documents.
        juce::File file;
        const auto absPath = slotTree.getProperty (propPath).toString();
        const auto relPath = slotTree.getProperty (propRelPath).toString();

        if (juce::File::isAbsolutePath (absPath) && juce::File (absPath).existsAsFile())
            file = juce::File (absPath);
        else if (relPath.isNotEmpty() && getRelativeBase().getChildFile (relPath).existsAsFile())
            file = getRelativeBase().getChildFile (relPath);

        if (file.existsAsFile())
            storeIR (s, file);
        else
            clearIR (s);

        changedMask |= 1 << s;
    }

    suppressRebuild = false;
    requestRebuild (changedMask);
    sendChangeMessage();
}
