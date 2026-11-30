#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

//==============================================================================
/**
    IRAlign: time and polarity alignment of two impulse responses.

    Pure, dependency-free functions (no JUCE), so a standalone test can compile them.
    They run off the audio thread when an IR is loaded, never in processBlock.

    How it works:
      1. Find the onset of each IR: the first sample whose |x| reaches 10 % of that IR's peak.
      2. Take an analysis window starting 1 ms before the earlier onset (windowMs long).
      3. Cross-correlate directly for every lag in [-maxLagMs, +maxLagMs]:
             r(lag) = sum_n a[n] * b[n + lag]
         and keep the lag with the largest |r|.
      4. lag > 0 means B's content arrives `lag` samples later than A's. A negative
         peak correlation means B has the opposite polarity to A.
*/
namespace IRAlign
{
    struct Result
    {
        bool   valid       = false;  // false if either IR is empty or silent
        int    lagSamples  = 0;      // > 0: B is later than A (delay A); < 0: B is earlier (delay B)
        double correlation = 0.0;    // normalised correlation at the best lag (-1..1)
    };

    /** Index of the first sample with |x| >= relThreshold * peak, or -1 if the signal is silent. */
    inline int findOnset (const float* x, int n, float relThreshold = 0.1f)
    {
        if (x == nullptr || n <= 0)
            return -1;

        float peak = 0.0f;
        for (int i = 0; i < n; ++i)
            peak = std::max (peak, std::abs (x[i]));

        if (peak <= 1.0e-9f)
            return -1;

        const float threshold = peak * relThreshold;
        for (int i = 0; i < n; ++i)
            if (std::abs (x[i]) >= threshold)
                return i;

        return -1;
    }

    /** Finds the lag and polarity that best align b to a. Both signals must be mono and use the same sample rate. */
    inline Result findAlignment (const float* a, int na, const float* b, int nb, double sampleRate,
                                 double windowMs = 30.0, double maxLagMs = 10.0)
    {
        Result result;

        const int onsetA = findOnset (a, na);
        const int onsetB = findOnset (b, nb);

        if (onsetA < 0 || onsetB < 0 || sampleRate <= 0.0)
            return result;

        const int preRoll = (int) std::lround (sampleRate * 0.001);
        const int window  = std::max (16, (int) std::lround (sampleRate * windowMs * 0.001));
        const int maxLag  = std::max (1,  (int) std::lround (sampleRate * maxLagMs * 0.001));
        const int start   = std::max (0, std::min (onsetA, onsetB) - preRoll);
        const int end     = std::min (na, start + window);

        if (end <= start)
            return result;

        auto sampleB = [b, nb] (int i) { return (i >= 0 && i < nb) ? (double) b[i] : 0.0; };

        double bestR = 0.0;
        int bestLag = 0;

        // Scan outwards from 0 (0, -1, +1, -2, +2, ...) so ties go to the smallest |lag|.
        for (int k = 0; k <= 2 * maxLag; ++k)
        {
            const int lag = (k % 2 == 0) ? k / 2 : -(k + 1) / 2;

            double r = 0.0;
            for (int n = start; n < end; ++n)
                r += (double) a[n] * sampleB (n + lag);

            if (std::abs (r) > std::abs (bestR))
            {
                bestR = r;
                bestLag = lag;
            }
        }

        double energyA = 0.0, energyB = 0.0;
        for (int n = start; n < end; ++n)
        {
            energyA += (double) a[n] * a[n];
            const double s = sampleB (n + bestLag);
            energyB += s * s;
        }

        const double denom = std::sqrt (energyA * energyB);

        result.valid       = true;
        result.lagSamples  = bestLag;
        result.correlation = denom > 0.0 ? bestR / denom : 0.0;
        return result;
    }

    inline Result findAlignment (const std::vector<float>& a, const std::vector<float>& b, double sampleRate,
                                 double windowMs = 30.0, double maxLagMs = 10.0)
    {
        return findAlignment (a.data(), (int) a.size(), b.data(), (int) b.size(), sampleRate, windowMs, maxLagMs);
    }
}
