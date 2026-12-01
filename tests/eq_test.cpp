// Offline sanity test for the vendored ConsoleEq4 DSP as configured by the Lite EQ module:
// bands always in, analog saturation always on (default DRIVE 6 dB).
// Build & run:  g++ -std=c++17 -O2 tests/eq_test.cpp -o /home/ubuntu/eqtest/eq_test && /home/ubuntu/eqtest/eq_test
#include "../Source/consoleeq/ConsoleEq4.h"

#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
    constexpr double fs = 48000.0;
    constexpr int block = 512;

    struct Measurement { double gainDb, thdPercent; };

    /** Feeds a sine at `hz` / `amp` through the EQ (stereo, block processing) and measures,
        after 0.5 s of settling, the fundamental's gain and the residual (THD+N) relative to it. */
    Measurement measure (consoleeq::ConsoleEq4& eq, double hz, double amp = 0.25)
    {
        eq.reset();
        const int total = (int) fs, skip = (int) (fs * 0.5);
        std::vector<float> l (block), r (block);
        double inSq = 0.0, outSq = 0.0, re = 0.0, im = 0.0;
        long n = 0;

        for (int start = 0; start < total; start += block)
        {
            std::vector<double> in ((size_t) block);
            for (int i = 0; i < block; ++i)
            {
                in[(size_t) i] = amp * std::sin (2.0 * M_PI * hz * (start + i) / fs);
                l[(size_t) i] = r[(size_t) i] = (float) in[(size_t) i];
            }

            float* ch[2] = { l.data(), r.data() };
            eq.process (ch, 2, block);

            for (int i = 0; i < block; ++i)
                if (start + i >= skip && start + i < total)   // exactly 0.5 s window
                {
                    const double y = l[(size_t) i], ph = 2.0 * M_PI * hz * (start + i) / fs;
                    inSq  += in[(size_t) i] * in[(size_t) i];
                    outSq += y * y;
                    re += y * std::cos (ph);
                    im += y * std::sin (ph);
                    ++n;
                }
        }

        // Fundamental power from a single-bin DFT (0.5 s window = whole cycles for every probe used).
        const double fundAmp = 2.0 * std::sqrt (re * re + im * im) / (double) n;
        const double fundSq  = fundAmp * fundAmp * 0.5 * (double) n;
        const double resid   = std::max (0.0, outSq - fundSq);
        return { 10.0 * std::log10 (fundSq / inSq), 100.0 * std::sqrt (resid / fundSq) };
    }

    int failures = 0;
    void check (const char* what, double got, double expected, double tol, const char* unit = "dB")
    {
        const bool ok = std::abs (got - expected) <= tol;
        std::printf ("%-46s %+8.3f %s (expect %+6.2f +/- %.2f)  %s\n", what, got, unit, expected, tol, ok ? "OK" : "FAIL");
        if (! ok) ++failures;
    }
    void checkBelow (const char* what, double got, double limit, const char* unit)
    {
        const bool ok = got < limit;
        std::printf ("%-46s %8.3f %s (expect < %.2f)  %s\n", what, got, unit, limit, ok ? "OK" : "FAIL");
        if (! ok) ++failures;
    }
}

int main()
{
    using consoleeq::Band;

    consoleeq::ConsoleEq4 eq;
    eq.setSaturationEnabled (true);   // Lite: analog stage always on
    eq.setSaturationDriveDb (6.0f);   // default DRIVE
    eq.prepare (fs, block, 2);

    // Flat EQ + analog stage: small-signal gain is normalised to unity, low distortion.
    // The stage's 1st-order ADAA acts like (1 + z^-1)/2 at small signals (-3 dB @ 12 kHz at
    // 48 kHz); the treble compensation swaps that linear part for the dry input -> flat.
    double flat470 = 0.0, flat8k = 0.0;
    for (double hz : { 100.0, 470.0, 3000.0, 8000.0, 12000.0, 16000.0 })
    {
        const auto m = measure (eq, hz);
        if (hz == 470.0)  flat470 = m.gainDb;
        if (hz == 8000.0) flat8k  = m.gainDb;
        char name[80];
        std::snprintf (name, sizeof name, "flat + analog @ %.0f Hz, gain", hz);
        check (name, m.gainDb, 0.0, 0.1);
        std::snprintf (name, sizeof name, "flat + analog @ %.0f Hz, THD+N", hz);
        checkBelow (name, m.thdPercent, 1.0, "%");
    }

    // Analog stage is genuinely engaged: hot input at max drive produces clearly more harmonics.
    eq.setSaturationDriveDb (24.0f);
    eq.prepare (fs, block, 2);
    const auto hot = measure (eq, 100.0, 0.9);
    std::printf ("%-46s %8.3f %% (expect > 0.50)  %s\n", "analog @ 24 dB drive, 0.9 peak, THD+N", hot.thdPercent,
                 hot.thdPercent > 0.5 ? "OK" : "FAIL");
    if (hot.thdPercent <= 0.5) ++failures;

    // Compensation must not raise the residual (harmonics + aliases) of a hot treble tone.
    double hotResid[2] = {};
    for (bool compOn : { false, true })
    {
        consoleeq::ConsoleEq4 e2;
        consoleeq::ConsoleEq4Voicing v; v.satHfCompensation = compOn;
        e2.setVoicing (v);
        e2.setSaturationEnabled (true);
        e2.setSaturationDriveDb (24.0f);
        e2.prepare (fs, block, 2);
        hotResid[compOn ? 1 : 0] = measure (e2, 5000.0, 0.9).thdPercent;
    }
    std::printf ("hot 5 kHz @ 24 dB drive, THD+N without comp       %8.3f %%\n", hotResid[0]);
    checkBelow ("hot 5 kHz @ 24 dB drive, THD+N with comp", hotResid[1], hotResid[0] * 1.05, "%");
    eq.setSaturationDriveDb (6.0f);

    // LMF +12 dB at 470 Hz (table index 4), measured relative to the flat response.
    eq.setBandFrequencyIndex (Band::LMF, 4);
    eq.setBandGainDb (Band::LMF, 12.0f);
    eq.prepare (fs, block, 2);   // re-prepare so the smoothers start at target
    check ("LMF +12 dB @ 470 Hz (relative to flat)", measure (eq, 470.0).gainDb - flat470, 12.0, 1.0);
    check ("LMF +12 dB, probe @ 8 kHz (relative to flat)", measure (eq, 8000.0).gainDb - flat8k, 0.0, 0.5);

    // HPF at 82 Hz (index 2, 18 dB/oct): 27 Hz strongly attenuated, 1 kHz untouched.
    eq.setBandGainDb (Band::LMF, 0.0f);
    eq.setHighPassEnabled (true);
    eq.setHighPassIndex (2);
    eq.prepare (fs, block, 2);
    checkBelow ("HPF 82 Hz, probe @ 27 Hz", measure (eq, 27.0).gainDb, -15.0, "dB");
    check ("HPF 82 Hz, probe @ 1 kHz", measure (eq, 1000.0).gainDb, 0.0, 0.3);

    std::printf (failures == 0 ? "ALL PASSED\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
