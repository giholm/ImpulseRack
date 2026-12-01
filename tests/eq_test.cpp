// Offline sanity test for the vendored ConsoleEq4 DSP used by the Lite EQ module.
// Build & run:  g++ -std=c++17 -O2 tests/eq_test.cpp -o /home/ubuntu/eqtest/eq_test && /home/ubuntu/eqtest/eq_test
#include "../Source/consoleeq/ConsoleEq4.h"

#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
    constexpr double fs = 48000.0;
    constexpr int block = 512;

    /** Gain in dB of a sine at `hz` after the EQ has settled (stereo, block processing). */
    double measureDb (consoleeq::ConsoleEq4& eq, double hz)
    {
        eq.reset();
        const int total = (int) fs, skip = (int) (fs * 0.5);   // 1 s, ignore first 0.5 s (smoothing)
        std::vector<float> l (block), r (block);
        double inSq = 0.0, outSq = 0.0;
        long n = 0;

        for (int start = 0; start < total; start += block)
        {
            for (int i = 0; i < block; ++i)
                l[(size_t) i] = r[(size_t) i] = (float) (0.25 * std::sin (2.0 * M_PI * hz * (start + i) / fs));

            std::vector<float> in (l);
            float* ch[2] = { l.data(), r.data() };
            eq.process (ch, 2, block);

            for (int i = 0; i < block; ++i)
                if (start + i >= skip)
                {
                    inSq  += (double) in[(size_t) i] * in[(size_t) i];
                    outSq += (double) l[(size_t) i] * l[(size_t) i];
                    ++n;
                }
        }
        return 10.0 * std::log10 (outSq / inSq);
    }

    int failures = 0;
    void check (const char* what, double got, double expected, double tol)
    {
        const bool ok = std::abs (got - expected) <= tol;
        std::printf ("%-44s %+7.2f dB (expect %+6.2f +/- %.2f)  %s\n", what, got, expected, tol, ok ? "OK" : "FAIL");
        if (! ok) ++failures;
    }
}

int main()
{
    using consoleeq::Band;

    consoleeq::ConsoleEq4 eq;
    eq.prepare (fs, block, 2);

    // Flat (all gains 0, filters off, no saturation) must be unity.
    for (double hz : { 50.0, 470.0, 3300.0, 12000.0 })
    {
        char name[64];
        std::snprintf (name, sizeof name, "flat @ %.0f Hz", hz);
        check (name, measureDb (eq, hz), 0.0, 0.05);
    }

    // LMF +12 dB at 470 Hz (table index 4): boost at 470 Hz, ~nothing far away.
    eq.setBandFrequencyIndex (Band::LMF, 4);
    eq.setBandGainDb (Band::LMF, 12.0f);
    eq.prepare (fs, block, 2);   // re-prepare so smoothers start at target
    check ("LMF +12 dB @ 470 Hz", measureDb (eq, 470.0), 12.0, 1.0);
    check ("LMF +12 dB, probe @ 8 kHz", measureDb (eq, 8000.0), 0.0, 0.5);

    // Band bypass returns to unity.
    eq.setBandBypassed (Band::LMF, true);
    eq.prepare (fs, block, 2);
    check ("LMF bypassed @ 470 Hz", measureDb (eq, 470.0), 0.0, 0.05);

    // HPF at 82 Hz (index 2, 18 dB/oct): 27 Hz strongly attenuated, 1 kHz untouched.
    eq.setBandBypassed (Band::LMF, false);
    eq.setBandGainDb (Band::LMF, 0.0f);
    eq.setHighPassEnabled (true);
    eq.setHighPassIndex (2);
    eq.prepare (fs, block, 2);
    const double hp27 = measureDb (eq, 27.0);
    std::printf ("%-44s %+7.2f dB (expect < -15)  %s\n", "HPF 82 Hz, probe @ 27 Hz", hp27, hp27 < -15.0 ? "OK" : "FAIL");
    if (hp27 >= -15.0) ++failures;
    check ("HPF 82 Hz, probe @ 1 kHz", measureDb (eq, 1000.0), 0.0, 0.3);

    std::printf (failures == 0 ? "ALL PASSED\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
