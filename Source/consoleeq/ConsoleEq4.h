// ConsoleEq4.h - 4-band British-console-style EQ with HPF/LPF, header-only, C++17.
//
// Control layout follows the classic 1081-type console channel EQ (the hardware that the
// Waves V-EQ4 emulates): stepped frequency selectors, continuous +/-18 dB gain, shelf/bell
// switches on LF and HF, Hi-Q switches on both mid bands, 18 dB/oct HPF and LPF.
// This is an independent "in the style of" implementation; no third-party code is used.
//
// Realtime rules: process() never allocates or locks. Setters are lock-free atomics and can be
// called from any thread. prepare()/reset() must not run concurrently with process().
#pragma once

#include "IProcessorModule.h"
#include "MatchedFilterDesign.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

#if defined(__SSE__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
#include <xmmintrin.h>
#define CONSOLEEQ_HAS_SSE 1
#endif

namespace consoleeq {

//==============================================================================================
// Hardware-style control tables
//==============================================================================================
enum class Band : int { LF = 0, LMF = 1, HMF = 2, HF = 3 };
constexpr int kNumBands = 4;

struct ConsoleEq4Tables {
    static constexpr std::array<float, 5> lf{33.f, 56.f, 100.f, 180.f, 330.f};
    static constexpr std::array<float, 10> lmf{220.f, 270.f, 330.f, 390.f, 470.f, 560.f, 680.f, 820.f, 1000.f, 1200.f};
    static constexpr std::array<float, 10> hmf{1500.f, 1800.f, 2200.f, 2700.f, 3300.f, 3900.f, 4700.f, 5600.f, 6800.f, 8200.f};
    static constexpr std::array<float, 5> hf{3300.f, 4700.f, 6800.f, 10000.f, 15000.f};
    static constexpr std::array<float, 5> hpf{27.f, 47.f, 82.f, 150.f, 270.f};
    static constexpr std::array<float, 5> lpf{3900.f, 5600.f, 8200.f, 12000.f, 18000.f};

    static constexpr float kMaxGainDb = 18.f;
    static constexpr float kMinTrimDb = -24.f, kMaxTrimDb = 24.f;
    static constexpr float kMaxDriveDb = 24.f;

    static constexpr int numSteps(Band b) {
        return (b == Band::LF || b == Band::HF) ? 5 : 10;
    }
    static constexpr float bandFrequencyHz(Band b, int index) {
        switch (b) {
            case Band::LF: return lf[clampIndex(index, 5)];
            case Band::LMF: return lmf[clampIndex(index, 10)];
            case Band::HMF: return hmf[clampIndex(index, 10)];
            default: return hf[clampIndex(index, 5)];
        }
    }
    static constexpr int clampIndex(int i, int n) { return i < 0 ? 0 : (i >= n ? n - 1 : i); }
};

/** Tunable "analog character" constants. Change only before prepare() (not thread-safe). */
struct ConsoleEq4Voicing {
    // Mid bands: Q = base * (1 + proportional * |gain|/18)  -> proportional-Q behaviour.
    double midQ = 0.7;
    double midHiQ = 1.8;
    double midQProportional = 1.0;
    // LF/HF in bell mode.
    double bellQ = 0.8;
    double bellQProportional = 0.8;
    // LF/HF shelves: Q > 0.707 gives the console-style overshoot (opposite-direction dip next
    // to the shelf, slight bump at the knee).
    double shelfQ = 1.0;
    // Smoothing ramp times (ms).
    double gainRampMs = 30.0;
    double freqRampMs = 50.0;
    double switchRampMs = 15.0;  // shelf/bell + band-bypass duck, Hi-Q morph uses gainRampMs
    double mixRampMs = 20.0;     // filter on/off, saturation on/off, module bypass
    // Saturation: asymmetry (even harmonics) and headroom scaling at 0 dB drive.
    double satBias = 0.06;
    double satHeadroom = 0.125;  // a 0 dBFS peak drives the curve to +/-0.125 at 0 dB drive
    // ADAA treble compensation. First-order ADAA behaves like (1 + z^-1)/2 for small signals
    // (-1.25 dB @ 8 kHz, -3 dB @ 12 kHz at 48 kHz). With compensation on, that linear 2-tap
    // average is subtracted from the ADAA output and replaced by the untouched input, so the
    // clean signal passes flat (no latency) and only the generated harmonics keep the ADAA
    // filtering and anti-aliasing (no treble boost, so no extra aliasing).
    bool satHfCompensation = true;
};

//==============================================================================================
// Small helpers
//==============================================================================================
namespace detail {

/** Parameter smoother advanced at control rate (per sub-block): two cascaded one-pole
 *  low-passes (critically damped 2nd order). Unlike a restarted linear ramp, its trajectory has
 *  a continuous first derivative even when the target jumps every block (dense automation), so
 *  gain/frequency modulation does not create "corners" (zipper). Snaps exactly to the target
 *  once within 1e-6, so code can test for exact values (e.g. duck == 0). */
struct ParamSmoother {
    double current = 0.0, target = 0.0, stage1 = 0.0;
    double tauSamples = 1.0;
    bool active = false;

    /** rampSamples ~ time to reach ~95 % of a step. */
    void setRampLength(int rampSamples) { tauSamples = std::max(1.0, rampSamples / 4.7); }
    void snap(double v) { current = target = stage1 = v; active = false; }
    void setTarget(double v) {
        if (v == target) return;
        target = v;
        active = true;
    }
    bool isSmoothing() const { return active; }
    /** Advance by n samples; returns true if the value changed. */
    bool advance(int n) {
        if (!active) return false;
        const double k = 1.0 - std::exp(-n / tauSamples);
        stage1 += k * (target - stage1);
        current += k * (stage1 - current);
        if (std::fabs(target - current) < 1e-6 && std::fabs(target - stage1) < 1e-6) snap(target);
        return true;
    }
};

struct BiquadState { double s1 = 0.0, s2 = 0.0; };

/** TDF-II biquad over a block; coefficients linearly interpolated from c0 to c1 when interp.
 *  The stability region in (a1, a2) is a convex triangle, so interpolating between two stable
 *  coefficient sets stays stable. */
inline void runBiquad(double* x, int n, const BiquadCoeffs& c0, const BiquadCoeffs& c1, bool interp, BiquadState& st) {
    double s1 = st.s1, s2 = st.s2;
    if (!interp) {
        const double b0 = c1.b0, b1 = c1.b1, b2 = c1.b2, a1 = c1.a1, a2 = c1.a2;
        for (int i = 0; i < n; ++i) {
            const double in = x[i];
            const double y = b0 * in + s1;
            s1 = b1 * in - a1 * y + s2;
            s2 = b2 * in - a2 * y;
            x[i] = y;
        }
    } else {
        const double inv = 1.0 / n;
        double b0 = c0.b0, b1 = c0.b1, b2 = c0.b2, a1 = c0.a1, a2 = c0.a2;
        const double db0 = (c1.b0 - b0) * inv, db1 = (c1.b1 - b1) * inv, db2 = (c1.b2 - b2) * inv;
        const double da1 = (c1.a1 - a1) * inv, da2 = (c1.a2 - a2) * inv;
        for (int i = 0; i < n; ++i) {
            b0 += db0; b1 += db1; b2 += db2; a1 += da1; a2 += da2;
            const double in = x[i];
            const double y = b0 * in + s1;
            s1 = b1 * in - a1 * y + s2;
            s2 = b2 * in - a2 * y;
            x[i] = y;
        }
    }
    // Flush tiny state (belt and braces on top of FTZ/DAZ).
    st.s1 = std::fabs(s1) < 1e-25 ? 0.0 : s1;
    st.s2 = std::fabs(s2) < 1e-25 ? 0.0 : s2;
}

/** Enables flush-to-zero / denormals-are-zero for the current scope (x86 SSE, AArch64). */
class ScopedNoDenormals {
public:
    ScopedNoDenormals() noexcept {
#if defined(CONSOLEEQ_HAS_SSE)
        old_ = _mm_getcsr();
        _mm_setcsr(old_ | 0x8040u); // FTZ | DAZ
#elif defined(__aarch64__) && defined(__GNUC__)
        uint64_t v;
        asm volatile("mrs %0, fpcr" : "=r"(v));
        old_ = v;
        asm volatile("msr fpcr, %0" : : "r"(v | (1ull << 24)));
#endif
    }
    ~ScopedNoDenormals() noexcept {
#if defined(CONSOLEEQ_HAS_SSE)
        _mm_setcsr(old_);
#elif defined(__aarch64__) && defined(__GNUC__)
        asm volatile("msr fpcr, %0" : : "r"(old_));
#endif
    }
    ScopedNoDenormals(const ScopedNoDenormals&) = delete;
    ScopedNoDenormals& operator=(const ScopedNoDenormals&) = delete;

private:
#if defined(CONSOLEEQ_HAS_SSE)
    unsigned int old_ = 0;
#else
    uint64_t old_ = 0;
#endif
};

inline double dbToGain(double db) { return std::pow(10.0, db * 0.05); }

} // namespace detail

//==============================================================================================
// The module
//==============================================================================================
class ConsoleEq4 final : public IProcessorModule {
public:
    enum class FilterShape : int { Bell = 0, LowShelf = 1, HighShelf = 2 };
    static constexpr int kSubBlock = 16;   // control-rate interval for smoothing/coefficients
    static constexpr double kHpfParkHz = 10.0;     // HPF cutoff used while switched off
    static constexpr double kLpfParkHz = 40000.0;  // LPF cutoff used while off (clamped to 0.45 fs)

    ConsoleEq4() {
        static_assert(std::atomic<float>::is_always_lock_free, "atomic<float> must be lock-free");
        static_assert(std::atomic<int>::is_always_lock_free, "atomic<int> must be lock-free");
        // Hardware-style defaults: all gains 0 dB, shelves on, filters off.
        const int defaultIdx[kNumBands] = {2, 4, 4, 3}; // 100 Hz, 470 Hz, 3.3 kHz, 10 kHz
        for (int b = 0; b < kNumBands; ++b) {
            p_.gainDb[b].store(0.f);
            p_.freqIndex[b].store(defaultIdx[b]);
            p_.hiQ[b].store(false);
            p_.bandBypass[b].store(false);
        }
        p_.lfShelf.store(true);
        p_.hfShelf.store(true);
    }

    //------------------------------------------------------------------ parameter setters (any thread)
    void setBandGainDb(Band b, float db) {
        p_.gainDb[idx(b)].store(std::clamp(db, -ConsoleEq4Tables::kMaxGainDb, ConsoleEq4Tables::kMaxGainDb), std::memory_order_relaxed);
    }
    void setBandFrequencyIndex(Band b, int index) {
        p_.freqIndex[idx(b)].store(ConsoleEq4Tables::clampIndex(index, ConsoleEq4Tables::numSteps(b)), std::memory_order_relaxed);
    }
    /** LF/HF only: true = shelf (hardware default), false = bell. Ignored for mid bands. */
    void setBandShelf(Band b, bool shelf) {
        if (b == Band::LF) p_.lfShelf.store(shelf, std::memory_order_relaxed);
        else if (b == Band::HF) p_.hfShelf.store(shelf, std::memory_order_relaxed);
    }
    /** LMF/HMF only: Hi-Q switch. Ignored for LF/HF. */
    void setBandHiQ(Band b, bool hiQ) {
        if (b == Band::LMF || b == Band::HMF) p_.hiQ[idx(b)].store(hiQ, std::memory_order_relaxed);
    }
    void setBandBypassed(Band b, bool bypassed) { p_.bandBypass[idx(b)].store(bypassed, std::memory_order_relaxed); }

    void setHighPassIndex(int index) { p_.hpfIndex.store(ConsoleEq4Tables::clampIndex(index, 5), std::memory_order_relaxed); }
    void setHighPassEnabled(bool on) { p_.hpfOn.store(on, std::memory_order_relaxed); }
    void setLowPassIndex(int index) { p_.lpfIndex.store(ConsoleEq4Tables::clampIndex(index, 5), std::memory_order_relaxed); }
    void setLowPassEnabled(bool on) { p_.lpfOn.store(on, std::memory_order_relaxed); }

    void setOutputTrimDb(float db) {
        p_.trimDb.store(std::clamp(db, ConsoleEq4Tables::kMinTrimDb, ConsoleEq4Tables::kMaxTrimDb), std::memory_order_relaxed);
    }
    void setSaturationEnabled(bool on) { p_.satOn.store(on, std::memory_order_relaxed); }
    void setSaturationDriveDb(float db) {
        p_.satDriveDb.store(std::clamp(db, 0.f, ConsoleEq4Tables::kMaxDriveDb), std::memory_order_relaxed);
    }
    void setBypassed(bool shouldBypass) override { p_.bypass.store(shouldBypass, std::memory_order_relaxed); }

    /** Not thread-safe: call before prepare(). */
    void setVoicing(const ConsoleEq4Voicing& v) { voicing_ = v; }
    const ConsoleEq4Voicing& getVoicing() const { return voicing_; }

    //------------------------------------------------------------------ IProcessorModule
    const char* getName() const override { return "ConsoleEq4"; }
    int getLatencySamples() const override { return 0; }

    void prepare(double sampleRate, int maxBlockSize, int numChannels) override {
        sampleRate_ = sampleRate > 0 ? sampleRate : 48000.0;
        maxBlockSize_ = std::max(1, maxBlockSize);
        numChannels_ = std::max(0, numChannels);
        bandState_.assign(static_cast<size_t>(numChannels_ * kNumBands), {});
        hpfState_.assign(static_cast<size_t>(numChannels_ * 2), {});
        lpfState_.assign(static_cast<size_t>(numChannels_ * 2), {});
        satState_.assign(static_cast<size_t>(numChannels_), {});
        dry_.assign(static_cast<size_t>(numChannels_ * kSubBlock), 0.f);

        const auto ms = [this](double m) { return static_cast<int>(std::lround(m * 0.001 * sampleRate_)); };
        for (auto& b : bands_) {
            b.gainDb.setRampLength(ms(voicing_.gainRampMs));
            b.logFreq.setRampLength(ms(voicing_.freqRampMs));
            b.qMorph.setRampLength(ms(voicing_.gainRampMs));
            b.duck.setRampLength(ms(voicing_.switchRampMs));
        }
        for (auto* f : {&hpf_, &lpf_}) {
            f->logFreq.setRampLength(ms(voicing_.freqRampMs));
            f->mix.setRampLength(ms(voicing_.mixRampMs));
        }
        satMix_.setRampLength(ms(voicing_.mixRampMs));
        satDrive_.setRampLength(ms(voicing_.gainRampMs));
        trim_.setRampLength(ms(voicing_.gainRampMs));
        wet_.setRampLength(ms(voicing_.mixRampMs));
        dcCoeff_ = 1.0 - 2.0 * kPi * 5.0 / sampleRate_; // 5 Hz DC blocker on the saturation path
        prepared_ = true;
        reset();
    }

    void reset() override {
        const Targets t = readTargets();
        for (int b = 0; b < kNumBands; ++b) {
            auto& br = bands_[b];
            br.shape = br.pendingShape = t.shape[b];
            br.wantOn = t.bandOn[b];
            br.gainDb.snap(t.gainDb[b]);
            br.logFreq.snap(std::log(t.freqHz[b]));
            br.qMorph.snap(t.hiQ[b] ? 1.0 : 0.0);
            br.duck.snap(t.bandOn[b] ? 1.0 : 0.0);
            br.coeffs = designBand(b);
            br.prevCoeffs = br.coeffs;
        }
        hpf_.parkLogFreq = std::log(kHpfParkHz);
        lpf_.parkLogFreq = std::log(std::min(kLpfParkHz, 0.45 * sampleRate_));
        hpf_.wantOn = t.hpfOn; hpf_.targetLogFreq = std::log(t.hpfHz);
        lpf_.wantOn = t.lpfOn; lpf_.targetLogFreq = std::log(t.lpfHz);
        hpf_.logFreq.snap(t.hpfOn ? hpf_.targetLogFreq : hpf_.parkLogFreq); hpf_.mix.snap(t.hpfOn ? 1.0 : 0.0);
        lpf_.logFreq.snap(t.lpfOn ? lpf_.targetLogFreq : lpf_.parkLogFreq); lpf_.mix.snap(t.lpfOn ? 1.0 : 0.0);
        designPass(hpf_, true); designPass(lpf_, false);
        for (int s = 0; s < 2; ++s) { hpf_.prevCoeffs[s] = hpf_.coeffs[s]; lpf_.prevCoeffs[s] = lpf_.coeffs[s]; }
        satMix_.snap(t.satOn ? 1.0 : 0.0);
        satDrive_.snap(t.satDriveDb);
        trim_.snap(t.trimDb);
        wet_.snap(t.bypass ? 0.0 : 1.0);
        clearAllState();
    }

    void process(float* const* channels, int numSamples) override { process(channels, numChannels_, numSamples); }

    /** Variant with an explicit channel count (clamped to the prepared count). */
    void process(float* const* channels, int numChannels, int numSamples) {
        if (!prepared_ || channels == nullptr || numSamples <= 0) return;
        const int nch = std::min(numChannels, numChannels_);
        detail::ScopedNoDenormals noDenormals;

        applyTargets(readTargets());

        for (int start = 0; start < numSamples; start += kSubBlock) {
            const int n = std::min(kSubBlock, numSamples - start);
            processSubBlock(channels, nch, start, n);
        }
    }

    //------------------------------------------------------------------ analysis helpers (non-RT)
    /** Q actually used for a band at a given gain (exposes the proportional-Q law). */
    double bandQ(int band, double hiQMorph, double gainDb, FilterShape shape) const {
        const double g = std::min(std::fabs(gainDb) / ConsoleEq4Tables::kMaxGainDb, 1.0);
        if (shape != FilterShape::Bell) return voicing_.shelfQ;
        if (band == 1 || band == 2) {
            const double base = voicing_.midQ + (voicing_.midHiQ - voicing_.midQ) * hiQMorph;
            return base * (1.0 + voicing_.midQProportional * g);
        }
        return voicing_.bellQ * (1.0 + voicing_.bellQProportional * g);
    }

    /** Matched digital design of a single EQ band (public for testing/visualisation). */
    static BiquadCoeffs designEqSection(FilterShape shape, double gainDb, double freqHz, double q, double fs) {
        const double w0 = 2.0 * kPi * std::min(freqHz, 0.45 * fs) / fs;
        // The prototypes are exactly reciprocal (H(+g) = 1/H(-g)), so only one polarity is
        // designed and the other is obtained by inversion. We design the polarity whose poles are
        // the "easy" ones for impulse invariance:
        //   bell       -> boost  (sharp, high-Q poles at the centre frequency)
        //   low shelf  -> boost  (poles at w0/sqrt(A), i.e. lowest)
        //   high shelf -> cut    (poles at w0*sqrt(A) < w0, can never exceed Nyquist)
        const bool designBoost = shape != FilterShape::HighShelf;
        const double absG = std::fabs(gainDb);
        if (absG < 1e-9) {
            // 0 dB: return the pole/zero-cancelled limit (b == a) instead of the trivial identity,
            // so coefficients are continuous in gain and the TDF-II state stays consistent while
            // a band ramps through 0 dB.
            BiquadCoeffs c = matched::secondOrder(analogPrototype(shape, w0, 1.0, q), w0);
            c.b0 = 1.0; c.b1 = c.a1; c.b2 = c.a2;
            return c;
        }
        const double A = std::pow(10.0, (designBoost ? absG : -absG) / 40.0);
        const BiquadCoeffs c = matched::secondOrder(analogPrototype(shape, w0, A, q), w0);
        const bool wantBoost = gainDb > 0;
        return wantBoost == designBoost ? c : c.inverted();
    }

    static AnalogSos analogPrototype(FilterShape shape, double w0, double A, double q) {
        switch (shape) {
            case FilterShape::LowShelf: return analog::lowShelf(w0, A, q);
            case FilterShape::HighShelf: return analog::highShelf(w0, A, q);
            default: return analog::peaking(w0, A, q);
        }
    }

    /** 3rd-order Butterworth (18 dB/oct) as matched 2nd-order (Q=1) + 1st-order sections. */
    static void designPassSections(bool highPass, double freqHz, double fs, BiquadCoeffs out[2]) {
        const double wc = 2.0 * kPi * std::min(freqHz, 0.45 * fs) / fs;
        if (highPass) {
            out[0] = matched::secondOrder(analog::highpass2(wc, 1.0), wc);
            out[1] = matched::highpass1(wc);
        } else {
            out[0] = matched::secondOrder(analog::lowpass2(wc, 1.0), wc);
            out[1] = matched::lowpass1(wc);
        }
    }

    /** Ideal analog magnitude (dB) of the current *target* settings, excluding saturation.
     *  Useful to verify the digital response. Not realtime-safe (reads atomics, computes). */
    double analogTargetMagnitudeDb(double freqHz) const {
        const Targets t = readTargets();
        if (t.bypass) return 0.0;
        const double w = 2.0 * kPi * freqHz / sampleRate_;
        double mag2 = 1.0;
        for (int b = 0; b < kNumBands; ++b) {
            if (!t.bandOn[b] || t.gainDb[b] == 0.0) continue;
            const double q = bandQ(b, t.hiQ[b] ? 1.0 : 0.0, t.gainDb[b], t.shape[b]);
            const double w0 = 2.0 * kPi * std::min(t.freqHz[b], 0.45 * sampleRate_) / sampleRate_;
            const double A = std::pow(10.0, t.gainDb[b] / 40.0);
            mag2 *= analogPrototype(t.shape[b], w0, A, q).magnitudeSquared(w);
        }
        if (t.hpfOn) {
            const double wc = 2.0 * kPi * std::min(t.hpfHz, 0.45 * sampleRate_) / sampleRate_;
            mag2 *= analog::highpass2(wc, 1.0).magnitudeSquared(w) * analog::highpass1(wc).magnitudeSquared(w);
        }
        if (t.lpfOn) {
            const double wc = 2.0 * kPi * std::min(t.lpfHz, 0.45 * sampleRate_) / sampleRate_;
            mag2 *= analog::lowpass2(wc, 1.0).magnitudeSquared(w) * analog::lowpass1(wc).magnitudeSquared(w);
        }
        return 10.0 * std::log10(mag2 + 1e-300) + t.trimDb;
    }

    double getSampleRate() const { return sampleRate_; }
    int getNumChannels() const { return numChannels_; }

    /** Debug/test: true if any internal filter state is subnormal or non-finite. */
    bool hasBadInternalState() const {
        const auto bad = [](double v) { return !std::isfinite(v) || std::fpclassify(v) == FP_SUBNORMAL; };
        for (const auto& s : bandState_) if (bad(s.s1) || bad(s.s2)) return true;
        for (const auto& s : hpfState_) if (bad(s.s1) || bad(s.s2)) return true;
        for (const auto& s : lpfState_) if (bad(s.s1) || bad(s.s2)) return true;
        for (const auto& s : satState_) if (bad(s.xPrev) || bad(s.dcX) || bad(s.dcY)) return true;
        return false;
    }

private:
    //------------------------------------------------------------------ parameter storage
    struct AtomicParams {
        std::array<std::atomic<float>, kNumBands> gainDb;
        std::array<std::atomic<int>, kNumBands> freqIndex;
        std::array<std::atomic<bool>, kNumBands> hiQ;
        std::array<std::atomic<bool>, kNumBands> bandBypass;
        std::atomic<bool> lfShelf{true}, hfShelf{true};
        std::atomic<int> hpfIndex{0}, lpfIndex{4};
        std::atomic<bool> hpfOn{false}, lpfOn{false};
        std::atomic<float> trimDb{0.f};
        std::atomic<bool> satOn{false};
        std::atomic<float> satDriveDb{6.f};
        std::atomic<bool> bypass{false};
    };

    struct Targets {
        double gainDb[kNumBands];
        double freqHz[kNumBands];
        bool hiQ[kNumBands];
        bool bandOn[kNumBands];
        FilterShape shape[kNumBands];
        double hpfHz, lpfHz;
        bool hpfOn, lpfOn;
        double trimDb;
        bool satOn;
        double satDriveDb;
        bool bypass;
    };

    struct BandRuntime {
        detail::ParamSmoother gainDb, logFreq, qMorph, duck;
        FilterShape shape = FilterShape::Bell;
        FilterShape pendingShape = FilterShape::Bell;
        bool wantOn = true;
        BiquadCoeffs coeffs, prevCoeffs;
    };

    struct PassRuntime {
        detail::ParamSmoother logFreq, mix;
        bool wantOn = false;
        double targetLogFreq = 0.0, parkLogFreq = 0.0;
        BiquadCoeffs coeffs[2], prevCoeffs[2];
    };

    struct SatState { double xPrev = 0.0, dryPrev = 0.0, dcX = 0.0, dcY = 0.0; };

    static int idx(Band b) { return static_cast<int>(b); }

    Targets readTargets() const {
        Targets t{};
        const auto r = std::memory_order_relaxed;
        for (int b = 0; b < kNumBands; ++b) {
            t.gainDb[b] = p_.gainDb[b].load(r);
            t.freqHz[b] = ConsoleEq4Tables::bandFrequencyHz(static_cast<Band>(b), p_.freqIndex[b].load(r));
            t.hiQ[b] = p_.hiQ[b].load(r);
            t.bandOn[b] = !p_.bandBypass[b].load(r);
            t.shape[b] = FilterShape::Bell;
        }
        t.shape[0] = p_.lfShelf.load(r) ? FilterShape::LowShelf : FilterShape::Bell;
        t.shape[3] = p_.hfShelf.load(r) ? FilterShape::HighShelf : FilterShape::Bell;
        t.hpfHz = ConsoleEq4Tables::hpf[ConsoleEq4Tables::clampIndex(p_.hpfIndex.load(r), 5)];
        t.lpfHz = ConsoleEq4Tables::lpf[ConsoleEq4Tables::clampIndex(p_.lpfIndex.load(r), 5)];
        t.hpfOn = p_.hpfOn.load(r);
        t.lpfOn = p_.lpfOn.load(r);
        t.trimDb = p_.trimDb.load(r);
        t.satOn = p_.satOn.load(r);
        t.satDriveDb = p_.satDriveDb.load(r);
        t.bypass = p_.bypass.load(r);
        return t;
    }

    void applyTargets(const Targets& t) {
        for (int b = 0; b < kNumBands; ++b) {
            auto& br = bands_[b];
            br.gainDb.setTarget(t.gainDb[b]);
            br.logFreq.setTarget(std::log(t.freqHz[b]));
            br.qMorph.setTarget(t.hiQ[b] ? 1.0 : 0.0);
            br.pendingShape = t.shape[b];
            br.wantOn = t.bandOn[b];
        }
        hpf_.wantOn = t.hpfOn; hpf_.targetLogFreq = std::log(t.hpfHz);
        lpf_.wantOn = t.lpfOn; lpf_.targetLogFreq = std::log(t.lpfHz);
        satMix_.setTarget(t.satOn ? 1.0 : 0.0);
        satDrive_.setTarget(t.satDriveDb);
        trim_.setTarget(t.trimDb);
        wet_.setTarget(t.bypass ? 0.0 : 1.0);
    }

    BiquadCoeffs designBand(int b) const {
        const auto& br = bands_[b];
        const double g = br.gainDb.current * br.duck.current;
        const double q = bandQ(b, br.qMorph.current, g, br.shape);
        return designEqSection(br.shape, g, std::exp(br.logFreq.current), q, sampleRate_);
    }

    void designPass(PassRuntime& f, bool highPass) {
        designPassSections(highPass, std::exp(f.logFreq.current), sampleRate_, f.coeffs);
    }

    void clearAllState() {
        std::fill(bandState_.begin(), bandState_.end(), detail::BiquadState{});
        std::fill(hpfState_.begin(), hpfState_.end(), detail::BiquadState{});
        std::fill(lpfState_.begin(), lpfState_.end(), detail::BiquadState{});
        std::fill(satState_.begin(), satState_.end(), SatState{});
    }

    /** True if the band's filter state is negligible on every channel (|s| < 1e-7, -140 dB). */
    bool bandStateNegligible(int b) const {
        for (int ch = 0; ch < numChannels_; ++ch) {
            const auto& st = bandState_[static_cast<size_t>(ch * kNumBands + b)];
            if (std::fabs(st.s1) > 1e-7 || std::fabs(st.s2) > 1e-7) return false;
        }
        return true;
    }

    void clearBandState(int b) {
        for (int ch = 0; ch < numChannels_; ++ch) bandState_[static_cast<size_t>(ch * kNumBands + b)] = {};
    }

    /** Control-rate update of one band. Returns true if the band must be processed. */
    bool updateBand(int b, int n, bool& interp) {
        auto& br = bands_[b];
        // Shelf/bell switching: duck the band gain to 0 dB (b == a, transparent), wait until
        // the residual state has decayed, swap topology, ramp back up.
        const bool shapeMismatch = br.pendingShape != br.shape;
        br.duck.setTarget((shapeMismatch || !br.wantOn) ? 0.0 : 1.0);

        bool changed = br.gainDb.advance(n);
        changed |= br.logFreq.advance(n);
        changed |= br.qMorph.advance(n);
        changed |= br.duck.advance(n);

        const bool transparent = br.gainDb.current * br.duck.current == 0.0;
        if (shapeMismatch && transparent && !br.duck.isSmoothing() && bandStateNegligible(b)) {
            clearBandState(b);
            br.shape = br.pendingShape;
            br.duck.setTarget(br.wantOn ? 1.0 : 0.0);
            br.coeffs = designBand(b);  // new transparent realisation, state is zero -> exact
            br.prevCoeffs = br.coeffs;
            interp = false;
            return false;
        }

        br.prevCoeffs = br.coeffs;
        if (changed) br.coeffs = designBand(b);
        interp = changed;

        // A transparent band (b == a) only carries decaying residual state; once that is
        // below -140 dB it is cleared and the band is skipped until something changes.
        if (transparent && bandStateNegligible(b)) {
            clearBandState(b);
            return false;
        }
        return true;
    }

    /** HPF/LPF always run (kept "warm"). On/off is sequenced so it never crossfades between
     *  signals with very different phase: when off, the cutoff is "parked" outside the audio
     *  band (10 Hz / 40 kHz) where the filter is nearly transparent.
     *    on : crossfade dry -> filter at the park frequency, then sweep to the selected step.
     *    off: sweep back to the park frequency, then crossfade filter -> dry. */
    void updatePass(PassRuntime& f, bool highPass, double& mix0, double& mix1, bool& interp) {
        if (f.wantOn) {
            f.mix.setTarget(1.0);
            f.logFreq.setTarget(f.mix.current == 1.0 ? f.targetLogFreq : f.parkLogFreq);
        } else {
            f.logFreq.setTarget(f.parkLogFreq);
            f.mix.setTarget(f.logFreq.current == f.parkLogFreq ? 0.0 : 1.0);
        }
        mix0 = f.mix.current;
        f.mix.advance(n_);
        mix1 = f.mix.current;
        const bool freqChanged = f.logFreq.advance(n_);
        f.prevCoeffs[0] = f.coeffs[0];
        f.prevCoeffs[1] = f.coeffs[1];
        if (freqChanged) designPass(f, highPass);
        interp = freqChanged;
    }

    void processSubBlock(float* const* channels, int nch, int start, int n) {
        n_ = n;
        // ---- module bypass crossfade --------------------------------------------------------
        const double wet0 = wet_.current;
        wet_.advance(n);
        const double wet1 = wet_.current;
        if (wet0 == 0.0 && wet1 == 0.0) {
            // Fully bypassed: output = input; keep internal state clean for re-engagement.
            if (!stateCleared_) { clearAllState(); stateCleared_ = true; }
            advanceAllSmoothers(n);
            return;
        }
        stateCleared_ = false;
        const bool crossfading = !(wet0 == 1.0 && wet1 == 1.0);

        // ---- control-rate updates -----------------------------------------------------------
        bool bandActive[kNumBands], bandInterp[kNumBands];
        for (int b = 0; b < kNumBands; ++b) bandActive[b] = updateBand(b, n, bandInterp[b]);

        double hpfMix0, hpfMix1, lpfMix0, lpfMix1;
        bool hpfInterp, lpfInterp;
        updatePass(hpf_, true, hpfMix0, hpfMix1, hpfInterp);
        updatePass(lpf_, false, lpfMix0, lpfMix1, lpfInterp);

        const double sat0 = satMix_.current; satMix_.advance(n); const double sat1 = satMix_.current;
        const double drv0 = satDrive_.current; satDrive_.advance(n); const double drv1 = satDrive_.current;
        const bool satActive = !(sat0 == 0.0 && sat1 == 0.0);
        if (!satActive) std::fill(satState_.begin(), satState_.end(), SatState{});

        const double tr0 = detail::dbToGain(trim_.current); trim_.advance(n); const double tr1 = detail::dbToGain(trim_.current);

        const double invN = 1.0 / n;
        double work[kSubBlock];
        double tmp[kSubBlock];

        for (int ch = 0; ch < nch; ++ch) {
            float* io = channels[ch] + start;
            if (io == nullptr) continue;
            float* dry = dry_.data() + ch * kSubBlock;
            for (int i = 0; i < n; ++i) { dry[i] = io[i]; work[i] = io[i]; }

            // HPF (with on/off crossfade)
            runPass(work, tmp, n, hpf_, hpfInterp, &hpfState_[ch * 2], hpfMix0, hpfMix1, invN);

            // EQ bands
            for (int b = 0; b < kNumBands; ++b)
                if (bandActive[b])
                    detail::runBiquad(work, n, bands_[b].prevCoeffs, bands_[b].coeffs, bandInterp[b], bandState_[ch * kNumBands + b]);

            // LPF
            runPass(work, tmp, n, lpf_, lpfInterp, &lpfState_[ch * 2], lpfMix0, lpfMix1, invN);

            // Saturation
            if (satActive) runSaturation(work, n, satState_[ch], sat0, sat1, drv0, drv1, invN);

            // Output trim + bypass crossfade
            for (int i = 0; i < n; ++i) {
                const double t = (i + 1) * invN;
                double y = work[i] * (tr0 + (tr1 - tr0) * t);
                if (crossfading) {
                    const double w = wet0 + (wet1 - wet0) * t;
                    y = dry[i] + w * (y - dry[i]);
                }
                io[i] = static_cast<float>(y);
            }
        }
    }

    static void runPass(double* work, double* tmp, int n, const PassRuntime& f, bool interp,
                        detail::BiquadState* st, double mix0, double mix1, double invN) {
        const bool fading = !(mix0 == 1.0 && mix1 == 1.0);
        if (fading) std::copy(work, work + n, tmp);
        detail::runBiquad(work, n, f.prevCoeffs[0], f.coeffs[0], interp, st[0]);
        detail::runBiquad(work, n, f.prevCoeffs[1], f.coeffs[1], interp, st[1]);
        if (fading)
            for (int i = 0; i < n; ++i) {
                const double m = mix0 + (mix1 - mix0) * (i + 1) * invN;
                work[i] = tmp[i] + m * (work[i] - tmp[i]);
            }
    }

    /** Subtle transformer/class-AB style saturation: asymmetric algebraic sigmoid with
     *  1st-order antiderivative anti-aliasing (ADAA) with treble compensation, small-signal gain
     *  normalised to unity,
     *  DC blocked, crossfaded on/off. */
    void runSaturation(double* work, int n, SatState& s, double mix0, double mix1, double drv0, double drv1, double invN) const {
        const double bias = voicing_.satBias;
        const double fb = bias / std::sqrt(1.0 + bias * bias);
        const double slope0 = 1.0 / ((1.0 + bias * bias) * std::sqrt(1.0 + bias * bias)); // g'(0)
        const auto g = [bias, fb](double x) { const double u = x + bias; return u / std::sqrt(1.0 + u * u) - fb; };
        const auto G = [bias, fb](double x) { const double u = x + bias; return std::sqrt(1.0 + u * u) - fb * x; };
        const double pre0 = detail::dbToGain(drv0) * voicing_.satHeadroom;
        const double pre1 = detail::dbToGain(drv1) * voicing_.satHeadroom;
        const bool comp = voicing_.satHfCompensation;
        for (int i = 0; i < n; ++i) {
            const double t = (i + 1) * invN;
            const double pre = pre0 + (pre1 - pre0) * t;
            const double dryS = work[i];
            const double x = dryS * pre;
            const double dx = x - s.xPrev;
            const double y = std::fabs(dx) > 1e-5 ? (G(x) - G(s.xPrev)) / dx : g(0.5 * (x + s.xPrev));
            s.xPrev = x;
            double sat = y / (pre * slope0);
            if (comp) sat += dryS - 0.5 * (dryS + s.dryPrev); // ADAA treble compensation
            s.dryPrev = dryS;
            const double hp = sat - s.dcX + dcCoeff_ * s.dcY; // DC blocker
            s.dcX = sat;
            s.dcY = std::fabs(hp) < 1e-25 ? 0.0 : hp;
            const double m = mix0 + (mix1 - mix0) * t;
            work[i] = dryS + m * (hp - dryS);
        }
    }

    /** While fully bypassed: keep smoothers moving (so un-bypassing lands on current settings)
     *  but only redesign coefficients when something actually changed. */
    void advanceAllSmoothers(int n) {
        for (int b = 0; b < kNumBands; ++b) {
            auto& br = bands_[b];
            bool changed = br.gainDb.advance(n);
            changed |= br.logFreq.advance(n);
            changed |= br.qMorph.advance(n);
            const double duckTarget = br.wantOn ? 1.0 : 0.0;
            if (br.shape != br.pendingShape || br.duck.current != duckTarget) {
                br.shape = br.pendingShape;
                br.duck.snap(duckTarget);
                changed = true;
            }
            if (changed) { br.coeffs = designBand(b); br.prevCoeffs = br.coeffs; }
        }
        for (auto* f : {&hpf_, &lpf_}) {
            const double lf = f->wantOn ? f->targetLogFreq : f->parkLogFreq;
            if (f->logFreq.current != lf || f->logFreq.target != lf) {
                f->logFreq.snap(lf);
                designPass(*f, f == &hpf_);
                f->prevCoeffs[0] = f->coeffs[0];
                f->prevCoeffs[1] = f->coeffs[1];
            }
            f->mix.snap(f->wantOn ? 1.0 : 0.0);
        }
        satMix_.advance(n); satDrive_.advance(n); trim_.advance(n);
    }

    AtomicParams p_;
    ConsoleEq4Voicing voicing_;
    double sampleRate_ = 48000.0;
    int maxBlockSize_ = 512;
    int numChannels_ = 0;
    int n_ = kSubBlock;
    bool prepared_ = false;
    bool stateCleared_ = false;
    double dcCoeff_ = 0.9993;

    std::array<BandRuntime, kNumBands> bands_{};
    PassRuntime hpf_, lpf_;
    detail::ParamSmoother satMix_, satDrive_, trim_, wet_;

    std::vector<detail::BiquadState> bandState_, hpfState_, lpfState_;
    std::vector<SatState> satState_;
    std::vector<float> dry_;
};

} // namespace consoleeq
