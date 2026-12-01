#pragma once

// LA-3A-style optical compressor (dependency-free, header-only, realtime-safe).
//
// Model of the T4 opto cell behaviour:
//   - Detector: stereo-linked peak follower (instant rise, 20 ms fall) on the input,
//     scaled by the PEAK REDUCTION amount (sidechain gain, 0 = no compression at all).
//   - Static curve: soft knee (12 dB wide) into a ratio that rises with level
//     (3:1 at the top of the knee, rising to 4:1 at 20 dB above it, then 4:1).
//   - Opto ballistics on the gain reduction (dB domain):
//       fast stage: ~1.5 ms attack, ~60 ms release (first ~50 % of the recovery),
//       slow stage: "memory" that charges only during sustained reduction (~0.4 s) and
//       releases over 0.8 s ... 3 s depending on how hard it was hit (program-dependent).
//   - GAIN: smoothed output makeup. BYPASS: 10 ms equal-gain crossfade; once fully
//     bypassed the buffer is not touched at all (bit-transparent).
// Zero latency. Every coefficient is derived from the sample rate in prepare().

#include <algorithm>
#include <cmath>

namespace optocomp
{
class OptoCompressor
{
public:
    static constexpr float kMaxPeakReduction = 10.0f;   // panel scale 0 ... 10
    static constexpr float kMinGainDb = -12.0f, kMaxGainDb = 24.0f;

    void prepare (double sampleRate)
    {
        fs = sampleRate > 0.0 ? sampleRate : 44100.0;
        const auto onePole = [this] (double seconds) { return (float) (1.0 - std::exp (-1.0 / (seconds * fs))); };
        atkCoef      = onePole (0.0015);
        fastRelCoef  = onePole (0.060);
        slowChgCoef  = onePole (0.400);
        detRelMul    = (float) std::exp (-1.0 / (0.020 * fs));
        smoothCoef   = onePole (0.020);
        mixStep      = (float) (1.0 / (0.010 * fs));
        invFs        = (float) (1.0 / fs);
        reset();
    }

    void reset()
    {
        detEnv = fastGr = slowGr = 0.0f;
        sideGain = sideGainTarget;
        makeup = makeupTarget;
        mix = mixTarget;
        lastGrDb = 0.0f;
    }

    /** 0 ... 10 (panel scale). 0 = no gain reduction at all. */
    void setPeakReduction (float amount)
    {
        const float p = std::clamp (amount, 0.0f, kMaxPeakReduction) / kMaxPeakReduction;
        sideGainTarget = p * p * 100.0f;   // up to +40 dB of sidechain drive
    }

    void setGainDb (float dB)
    {
        makeupTarget = std::pow (10.0f, std::clamp (dB, kMinGainDb, kMaxGainDb) / 20.0f);
    }

    void setBypassed (bool b) { mixTarget = b ? 0.0f : 1.0f; }

    int getLatencySamples() const noexcept { return 0; }

    /** Static gain-reduction curve in dB (>= 0) for a detector level in dB relative to threshold. */
    static float staticCurve (float overDb) noexcept
    {
        constexpr float knee = 12.0f, half = knee * 0.5f;
        if (overDb <= -half)
            return 0.0f;
        if (overDb < half)
        {
            const float t = overDb + half;
            return (1.0f - 1.0f / 3.0f) * t * t / (2.0f * knee);
        }
        // Incremental ratio rises linearly from 3:1 at the knee to 4:1 at 20 dB above it,
        // then stays at 4:1 (integrated so the curve and its slope are continuous).
        const float u = overDb - half;
        constexpr float atKneeTop = 4.0f;   // GR at the top of the knee: (1 - 1/3) * knee / 2
        if (u <= 20.0f)
            return atKneeTop + u - 20.0f * std::log ((3.0f + 0.05f * u) / 3.0f);
        constexpr float at20 = 18.246359f;  // 4 + 20 - 20 ln (4/3)
        return at20 + 0.75f * (u - 20.0f);
    }

    /** In-place processing of numChannels x numSamples. Linked across channels. */
    void process (float* const* channels, int numChannels, int numSamples)
    {
        blockMaxGrDb = 0.0f;
        blockOutSumSq = 0.0;
        if (numChannels <= 0 || numSamples <= 0)
            return;

        for (int i = 0; i < numSamples; ++i)
        {
            // Parameter smoothing (snaps when close so settled values are exact)
            sideGain = approach (sideGain, sideGainTarget, smoothCoef);
            makeup   = approach (makeup, makeupTarget, smoothCoef);
            if (mix < mixTarget || mix > mixTarget)
                mix = mixTarget > mix ? std::min (mixTarget, mix + mixStep) : std::max (mixTarget, mix - mixStep);

            // Detector (linked peak follower)
            float peak = 0.0f;
            for (int c = 0; c < numChannels; ++c)
                peak = std::max (peak, std::abs (channels[c][i]));
            const float v = peak * sideGain;
            detEnv = v > detEnv ? v : detEnv * detRelMul;
            if (detEnv < 1.0e-9f) detEnv = 0.0f;

            const float target = detEnv > 0.0f ? staticCurve (20.0f * std::log10 (detEnv)) : 0.0f;

            // Opto cell: fast stage
            fastGr += (target - fastGr) * (target > fastGr ? atkCoef : fastRelCoef);
            // Slow "memory" stage: charges during sustained reduction, program-dependent release
            if (fastGr > slowGr)
                slowGr += (fastGr - slowGr) * slowChgCoef;
            else
            {
                const float tau = std::min (3.0f, 0.8f + 0.15f * slowGr);   // seconds
                slowGr -= (slowGr - fastGr) * std::min (1.0f, invFs / tau);
            }
            if (fastGr < 1.0e-6f) fastGr = 0.0f;
            if (slowGr < 1.0e-6f) slowGr = 0.0f;

            const float grDb = std::max (fastGr, 0.5f * slowGr);
            const float gain = (grDb > 0.0f ? std::pow (10.0f, -grDb / 20.0f) : 1.0f) * makeup;
            blockMaxGrDb = std::max (blockMaxGrDb, grDb);

            if (mix <= 0.0f)
            {
                for (int c = 0; c < numChannels; ++c)
                    blockOutSumSq += (double) channels[c][i] * channels[c][i];
                continue;   // fully bypassed: samples untouched
            }

            for (int c = 0; c < numChannels; ++c)
            {
                const float x = channels[c][i];
                const float wet = x * gain;
                const float y = mix >= 1.0f ? wet : x + (wet - x) * mix;
                channels[c][i] = y;
                blockOutSumSq += (double) y * y;
            }
        }

        lastGrDb = std::max (fastGr, 0.5f * slowGr);
        blockMeanSq = (float) (blockOutSumSq / ((double) numSamples * numChannels));
    }

    float getGainReductionDb() const noexcept { return lastGrDb; }       // at the end of the last block
    float getBlockMaxGainReductionDb() const noexcept { return blockMaxGrDb; }
    float getBlockOutputMeanSquare() const noexcept { return blockMeanSq; }

private:
    static float approach (float cur, float target, float coef) noexcept
    {
        cur += (target - cur) * coef;
        return std::abs (target - cur) <= 1.0e-6f * std::max (1.0f, std::abs (target)) ? target : cur;
    }

    double fs = 44100.0;
    float atkCoef = 0, fastRelCoef = 0, slowChgCoef = 0, detRelMul = 0, smoothCoef = 1, mixStep = 1, invFs = 0;

    float sideGainTarget = 0.0f, sideGain = 0.0f;
    float makeupTarget = 1.0f, makeup = 1.0f;
    float mixTarget = 1.0f, mix = 1.0f;

    float detEnv = 0.0f, fastGr = 0.0f, slowGr = 0.0f;
    float lastGrDb = 0.0f, blockMaxGrDb = 0.0f, blockMeanSq = 0.0f;
    double blockOutSumSq = 0.0;
};
} // namespace optocomp
