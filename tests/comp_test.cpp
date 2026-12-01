// Offline test for the LA-3A-style OptoCompressor used by the Lite build.
// Build & run:  g++ -std=c++17 -O2 tests/comp_test.cpp -o /home/ubuntu/comptest/comp_test && /home/ubuntu/comptest/comp_test
#include "../Source/optocomp/OptoCompressor.h"

#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace
{
    int failures = 0;
    void check (const char* what, bool ok, const char* detail = "")
    {
        std::printf ("%-58s %s  %s\n", what, ok ? "OK" : "FAIL", detail);
        failures += ok ? 0 : 1;
    }

    /** Runs `seconds` of a stereo sine (amp, hz) in odd-sized blocks; returns steady-state gain (dB) over the last 0.2 s. */
    double steadyGainDb (optocomp::OptoCompressor& c, double fs, double amp, double hz = 1000.0, double seconds = 1.5,
                         bool* finite = nullptr)
    {
        const int total = (int) (fs * seconds), meas = (int) (fs * 0.2);
        std::vector<float> l (997), r (997);
        double inSq = 0, outSq = 0;
        bool ok = true;
        for (int start = 0; start < total; start += 997)
        {
            const int n = std::min (997, total - start);
            for (int i = 0; i < n; ++i)
                l[(size_t) i] = r[(size_t) i] = (float) (amp * std::sin (2.0 * M_PI * hz * (start + i) / fs));
            std::vector<float> in (l.begin(), l.begin() + n);
            float* ch[2] = { l.data(), r.data() };
            c.process (ch, 2, n);
            for (int i = 0; i < n; ++i)
            {
                ok = ok && std::isfinite (l[(size_t) i]) && std::isfinite (r[(size_t) i]);
                if (start + i >= total - meas)
                {
                    inSq += (double) in[(size_t) i] * in[(size_t) i];
                    outSq += (double) l[(size_t) i] * l[(size_t) i];
                }
            }
        }
        if (finite) *finite = ok;
        return 10.0 * std::log10 (outSq / inSq);
    }
}

int main()
{
    char buf[160];

    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        std::printf ("--- fs = %.0f Hz ---\n", fs);

        // 1) Gain reduction grows monotonically with PEAK REDUCTION
        double prev = 1.0;
        bool mono = true, finite = true;
        std::string row;
        for (float p : { 0.0f, 2.5f, 5.0f, 7.5f, 10.0f })
        {
            optocomp::OptoCompressor c;
            c.prepare (fs);
            c.setPeakReduction (p);
            c.reset();
            bool f = true;
            const double g = steadyGainDb (c, fs, 0.25, 1000.0, 1.5, &f);   // -12 dBFS peak sine
            finite = finite && f;
            mono = mono && g <= prev + 1e-6;
            prev = g;
            std::snprintf (buf, sizeof buf, " %.1f:%+.2f", p, g);
            row += buf;
        }
        check ("GR increases with Peak Reduction (gain dB per setting)", mono, row.c_str());
        check ("output finite (no NaN/Inf)", finite);

        // 2) At PR 10 a -12 dBFS sine is reduced substantially; at PR 0 not at all
        {
            optocomp::OptoCompressor c; c.prepare (fs); c.setPeakReduction (10.0f); c.reset();
            const double g = steadyGainDb (c, fs, 0.25);
            std::snprintf (buf, sizeof buf, "%.2f dB", g);
            check ("PR 10, -12 dBFS sine: gain reduction > 10 dB", g < -10.0, buf);
        }

        // 3) Ratio rises with level: equal input steps give shrinking output steps (~3:1 .. 5:1)
        {
            double out[3];
            const double amps[3] = { 0.1, 0.316, 1.0 };   // 10 dB steps
            for (int k = 0; k < 3; ++k)
            {
                optocomp::OptoCompressor c; c.prepare (fs); c.setPeakReduction (8.0f); c.reset();
                out[k] = steadyGainDb (c, fs, amps[k]) + 20.0 * std::log10 (amps[k]);
            }
            const double r1 = 10.0 / (out[1] - out[0]), r2 = 10.0 / (out[2] - out[1]);
            std::snprintf (buf, sizeof buf, "ratio %.2f:1 then %.2f:1", r1, r2);
            check ("level-dependent ratio ~3:1 .. 4:1, rising", r1 > 2.8 && r2 < 4.6 && r2 > r1, buf);
        }

        // 4) Attack: step from silence to a loud tone, GR reaches 63 % of its value in ~1-4 ms
        {
            optocomp::OptoCompressor c; c.prepare (fs); c.setPeakReduction (10.0f); c.reset();
            const int n = (int) (fs * 0.3);
            std::vector<float> l ((size_t) n), r ((size_t) n);
            for (int i = 0; i < n; ++i) l[(size_t) i] = r[(size_t) i] = 0.5f;   // DC step (constant detector)
            int t63 = -1;
            const float finalGr = [&] { optocomp::OptoCompressor d; d.prepare (fs); d.setPeakReduction (10.0f); d.reset();
                                        std::vector<float> a ((size_t) n, 0.5f), b ((size_t) n, 0.5f); float* ch[2] = { a.data(), b.data() };
                                        d.process (ch, 2, n); return d.getGainReductionDb(); }();
            for (int i = 0; i < n && t63 < 0; i += 1)
            {
                float* ch[2] = { l.data() + i, r.data() + i };
                c.process (ch, 2, 1);
                if (c.getGainReductionDb() >= 0.632f * finalGr) t63 = i;
            }
            const double ms = 1000.0 * t63 / fs;
            std::snprintf (buf, sizeof buf, "%.2f ms (final GR %.1f dB)", ms, finalGr);
            check ("attack time constant ~1.5 ms", ms > 0.8 && ms < 4.0, buf);
        }

        // 5) Two-stage, program-dependent release
        {
            const auto releaseAfter = [fs] (double holdSeconds, double& t50ms, double& grAt500ms)
            {
                optocomp::OptoCompressor c; c.prepare (fs); c.setPeakReduction (10.0f); c.reset();
                const int hold = (int) (fs * holdSeconds), rel = (int) (fs * 1.0);
                std::vector<float> a ((size_t) hold, 0.5f), b ((size_t) hold, 0.5f);
                float* ch[2] = { a.data(), b.data() };
                c.process (ch, 2, hold);
                const float gr0 = c.getGainReductionDb();
                t50ms = -1; grAt500ms = 0;
                std::vector<float> z (1, 0.0f), z2 (1, 0.0f);
                for (int i = 0; i < rel; ++i)
                {
                    z[0] = z2[0] = 0.0f;
                    float* cz[2] = { z.data(), z2.data() };
                    c.process (cz, 2, 1);
                    if (t50ms < 0 && c.getGainReductionDb() <= 0.5f * gr0) t50ms = 1000.0 * i / fs;
                    if (i == (int) (fs * 0.5)) grAt500ms = c.getGainReductionDb() / gr0;
                }
            };
            double tShort, gShort, tLong, gLong;
            releaseAfter (0.05, tShort, gShort);
            releaseAfter (3.0,  tLong,  gLong);
            std::snprintf (buf, sizeof buf, "50%% after %.0f ms; at 0.5 s: short hit %.0f%%, long hit %.0f%%",
                           tLong, 100 * gShort, 100 * gLong);
            check ("fast first stage (50 % in < 150 ms) + slow, program-dependent tail",
                   tLong > 0 && tLong < 150.0 && gLong > 0.15 && gShort < gLong * 0.5, buf);
        }

        // 6) Neutral settings are bit-transparent; bypass is bit-transparent once settled
        for (int mode = 0; mode < 2; ++mode)
        {
            optocomp::OptoCompressor c; c.prepare (fs);
            if (mode == 1) { c.setPeakReduction (10.0f); c.setGainDb (12.0f); c.setBypassed (true); }
            c.reset();
            bool exact = true;
            std::vector<float> l (512), r (512), refL (512);
            for (int blk = 0; blk < 50; ++blk)
            {
                for (int i = 0; i < 512; ++i)
                    refL[(size_t) i] = l[(size_t) i] = r[(size_t) i] = (float) (0.7 * std::sin (0.03 * (blk * 512 + i)));
                float* ch[2] = { l.data(), r.data() };
                c.process (ch, 2, 512);
                exact = exact && std::memcmp (l.data(), refL.data(), 512 * sizeof (float)) == 0;
            }
            check (mode == 0 ? "neutral (PR 0, GAIN 0 dB): bit-identical output" : "bypassed (PR 10, GAIN +12): bit-identical output", exact);
        }

        // 7) Bypass toggling is click-free: max sample-to-sample jump stays small
        {
            optocomp::OptoCompressor c; c.prepare (fs); c.setPeakReduction (10.0f); c.setGainDb (12.0f); c.reset();
            std::vector<float> l (256), r (256);
            float last = 0.0f, maxJump = 0.0f;
            long n = 0;
            for (int blk = 0; blk < (int) (fs / 256); ++blk)
            {
                if (blk % 40 == 20) c.setBypassed ((blk / 40) % 2 == 0);
                for (int i = 0; i < 256; ++i, ++n)
                    l[(size_t) i] = r[(size_t) i] = (float) (0.3 * std::sin (2.0 * M_PI * 100.0 * (double) n / fs));
                float* ch[2] = { l.data(), r.data() };
                c.process (ch, 2, 256);
                for (int i = 0; i < 256; ++i) { maxJump = std::max (maxJump, std::abs (l[(size_t) i] - last)); last = l[(size_t) i]; }
            }
            // Pure 100 Hz sine at the max output level moves < 0.06 per sample at 44.1k; a click would be >> that.
            std::snprintf (buf, sizeof buf, "max step %.4f", maxJump);
            check ("bypass toggling is click-free", maxJump < 0.12f * (float) (44100.0 / fs) + 0.02f, buf);
        }

        // 8) Zero latency: an impulse through a neutral-gain, active compressor stays at sample 0
        {
            optocomp::OptoCompressor c; c.prepare (fs); c.setPeakReduction (5.0f); c.reset();
            std::vector<float> l (64, 0.0f), r (64, 0.0f);
            l[0] = r[0] = 1.0e-3f;   // tiny impulse (below threshold)
            float* ch[2] = { l.data(), r.data() };
            c.process (ch, 2, 64);
            int peakAt = 0;
            for (int i = 1; i < 64; ++i) if (std::abs (l[(size_t) i]) > std::abs (l[(size_t) peakAt])) peakAt = i;
            check ("zero latency (impulse stays at sample 0), getLatencySamples()==0", peakAt == 0 && c.getLatencySamples() == 0);
        }

        // 9) Denormals / silence: decaying tail into silence leaves no subnormal state or output
        {
            optocomp::OptoCompressor c; c.prepare (fs); c.setPeakReduction (10.0f); c.reset();
            std::vector<float> l (4096), r (4096);
            bool clean = true;
            for (int blk = 0; blk < (int) (fs * 20.0 / 4096.0); ++blk)
            {
                for (int i = 0; i < 4096; ++i)
                    l[(size_t) i] = r[(size_t) i] = blk < 5 ? 0.8f * std::sin (0.01f * (float) i) * std::exp (-(float) (blk * 4096 + i) / 2000.0f) : 0.0f;
                float* ch[2] = { l.data(), r.data() };
                c.process (ch, 2, 4096);
                for (int i = 0; i < 4096; ++i)
                    clean = clean && std::isfinite (l[(size_t) i]) && (l[(size_t) i] == 0.0f || std::abs (l[(size_t) i]) >= FLT_MIN);
            }
            std::snprintf (buf, sizeof buf, "GR after silence %.6f dB", c.getGainReductionDb());
            check ("no denormal output; GR returns to exactly 0 in silence", clean && c.getGainReductionDb() == 0.0f, buf);
        }

        // 10) Arbitrary block sizes give the same result as one big block
        {
            optocomp::OptoCompressor a, b; a.prepare (fs); b.prepare (fs);
            a.setPeakReduction (7.0f); b.setPeakReduction (7.0f); a.reset(); b.reset();
            const int n = 9000;
            std::vector<float> x ((size_t) n), y ((size_t) n);
            for (int i = 0; i < n; ++i) x[(size_t) i] = y[(size_t) i] = (float) (0.6 * std::sin (0.05 * i) * (i > 3000 ? 1.0 : 0.2));
            std::vector<float> x2 = x, y2 = y;
            float* c1[2] = { x.data(), x2.data() };
            a.process (c1, 2, n);
            int pos = 0, sz = 1;
            while (pos < n) { const int m = std::min (sz, n - pos); float* c2[2] = { y.data() + pos, y2.data() + pos }; b.process (c2, 2, m); pos += m; sz = sz * 3 % 517 + 1; }
            check ("block-size independent (1 big block == ragged blocks)", std::memcmp (x.data(), y.data(), sizeof (float) * (size_t) n) == 0);
        }
    }

    std::printf (failures == 0 ? "ALL PASSED\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
