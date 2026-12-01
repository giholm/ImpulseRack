// MatchedFilterDesign.h - "decramped" (magnitude-matched) biquad design.
//
// Method after M. Vicanek, "Matched Second Order Digital Filters" (2016):
//  * Poles are placed by impulse invariance (z = exp(s*T)), which is exact for the analog poles
//    and does not suffer from bilinear frequency warping.
//  * Zeros are chosen so that the digital magnitude equals the analog magnitude at three
//    frequencies: DC, Nyquist and a match frequency (normally the band centre). The minimum-phase
//    solution is taken, so the inverse filter is also stable.
//
// All analog prototypes here use normalised angular frequency w = 2*pi*f/fs (rad/sample), so
// Nyquist is w = pi and the analog response can be evaluated above Nyquist as well.
#pragma once

#include <algorithm>
#include <cmath>

namespace consoleeq {

constexpr double kPi = 3.14159265358979323846;

/** Normalised biquad: H(z) = (b0 + b1 z^-1 + b2 z^-2) / (1 + a1 z^-1 + a2 z^-2). */
struct BiquadCoeffs {
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;

    bool isIdentity() const { return b0 == 1.0 && b1 == 0.0 && b2 == 0.0 && a1 == 0.0 && a2 == 0.0; }

    /** Strict stability triangle test (poles inside the unit circle). */
    bool isStable(double margin = 0.0) const {
        return std::fabs(a2) < 1.0 - margin && std::fabs(a1) < 1.0 + a2 - margin;
    }

    /** Magnitude response in dB at normalised angular frequency w. */
    double magnitudeDb(double w) const {
        const double c1 = std::cos(w), s1 = std::sin(w), c2 = std::cos(2 * w), s2 = std::sin(2 * w);
        const double nr = b0 + b1 * c1 + b2 * c2, ni = -(b1 * s1 + b2 * s2);
        const double dr = 1.0 + a1 * c1 + a2 * c2, di = -(a1 * s1 + a2 * s2);
        return 10.0 * std::log10((nr * nr + ni * ni) / (dr * dr + di * di) + 1e-300);
    }

    /** Reciprocal filter 1/H(z) (requires a minimum-phase numerator, which design() ensures). */
    BiquadCoeffs inverted() const {
        BiquadCoeffs r;
        const double inv = 1.0 / b0;
        r.b0 = inv;
        r.b1 = a1 * inv;
        r.b2 = a2 * inv;
        r.a1 = b1 * inv;
        r.a2 = b2 * inv;
        return r;
    }
};

/** Analog second-order section H(s) = (n2 s^2 + n1 s + n0) / (d2 s^2 + d1 s + d0). */
struct AnalogSos {
    double n2 = 0, n1 = 0, n0 = 1, d2 = 0, d1 = 0, d0 = 1;

    double magnitudeSquared(double w) const {
        const double w2 = w * w;
        const double nr = n0 - n2 * w2, ni = n1 * w;
        const double dr = d0 - d2 * w2, di = d1 * w;
        return (nr * nr + ni * ni) / (dr * dr + di * di);
    }
};

namespace analog {

// RBJ-style analog prototypes with A = 10^(gainDb/40), w0 normalised, Q > 0.
// They are exactly reciprocal: proto(+g) == 1 / proto(-g).

inline AnalogSos peaking(double w0, double A, double Q) {
    return {1.0, A * w0 / Q, w0 * w0, 1.0, w0 / (A * Q), w0 * w0};
}

/** Low shelf, DC gain A^2, HF gain 1. Q > 1/sqrt(2) produces the overshoot "bump/dip". */
inline AnalogSos lowShelf(double w0, double A, double Q) {
    const double sA = std::sqrt(A);
    return {A * 1.0, A * sA / Q * w0, A * A * w0 * w0, A, sA / Q * w0, w0 * w0};
}

/** High shelf, DC gain 1, HF gain A^2. */
inline AnalogSos highShelf(double w0, double A, double Q) {
    const double sA = std::sqrt(A);
    return {A * A, A * sA / Q * w0, A * w0 * w0, 1.0, sA / Q * w0, A * w0 * w0};
}

inline AnalogSos lowpass2(double w0, double Q) { return {0.0, 0.0, w0 * w0, 1.0, w0 / Q, w0 * w0}; }
inline AnalogSos highpass2(double w0, double Q) { return {1.0, 0.0, 0.0, 1.0, w0 / Q, w0 * w0}; }
inline AnalogSos lowpass1(double w0) { return {0.0, 0.0, w0, 0.0, 1.0, w0}; }
inline AnalogSos highpass1(double w0) { return {0.0, 1.0, 0.0, 0.0, 1.0, w0}; }

} // namespace analog

namespace matched {

/**
 * Magnitude-matched digital biquad for an analog section with a complex/real pole PAIR (d2 > 0).
 * wMatch: third match frequency (rad/sample), typically the centre/corner frequency.
 */
inline BiquadCoeffs secondOrder(const AnalogSos& h, double wMatch) {
    BiquadCoeffs c;
    // --- poles by impulse invariance --------------------------------------------------------
    const double wp = std::sqrt(h.d0 / h.d2);
    const double zeta = h.d1 / (2.0 * std::sqrt(h.d0 * h.d2));
    const double r = std::exp(-zeta * wp);
    c.a2 = r * r;
    if (zeta < 1.0) {
        // Clamp the pole angle below Nyquist so it can never alias (only reachable for poles
        // above Nyquist, which the callers avoid by construction).
        const double wd = std::min(wp * std::sqrt(1.0 - zeta * zeta), kPi * 0.999);
        c.a1 = -2.0 * r * std::cos(wd);
    } else {
        c.a1 = -2.0 * r * std::cosh(wp * std::sqrt(zeta * zeta - 1.0));
    }

    // --- zeros by magnitude matching at DC, Nyquist and wMatch -------------------------------
    const double A0 = (1.0 + c.a1 + c.a2) * (1.0 + c.a1 + c.a2);
    const double A1 = (1.0 - c.a1 + c.a2) * (1.0 - c.a1 + c.a2);
    const double A2 = -4.0 * c.a2;

    const double wm = std::clamp(wMatch, 1e-6, kPi * 0.9);
    const double s = std::sin(0.5 * wm);
    const double p1 = s * s, p0 = 1.0 - p1, p2 = 4.0 * p0 * p1;

    const double B0 = h.magnitudeSquared(0.0) * A0;
    const double B1 = h.magnitudeSquared(kPi) * A1;
    const double Am = A0 * p0 + A1 * p1 + A2 * p2;
    const double B2 = (h.magnitudeSquared(wm) * Am - B0 * p0 - B1 * p1) / p2;

    const double sB0 = std::sqrt(std::max(B0, 0.0));
    const double sB1 = std::sqrt(std::max(B1, 0.0));
    const double W = 0.5 * (sB0 + sB1);
    // Guard: if the 3-point match is clearly infeasible (W^2 + B2 < 0 beyond rounding), keep
    // the zeros strictly inside the unit circle (|b2/b0| <= ~0.98) so the reciprocal filter is
    // stable. Zeros legitimately on/near the circle (e.g. high-pass at DC) are left untouched.
    const double d = W * W + B2;
    const double disc = d < -1e-9 * W * W ? 1e-4 * W * W : std::max(d, 0.0);
    c.b0 = std::max(0.5 * (W + std::sqrt(disc)), 1e-30);
    c.b1 = 0.5 * (sB0 - sB1);
    c.b2 = -B2 / (4.0 * c.b0);
    return c;
}

/** Matched first-order low-pass: pole by impulse invariance; zero fitted so the magnitude is
 *  exact at DC and at the cutoff wc (min-phase solution). */
inline BiquadCoeffs lowpass1(double wc) {
    BiquadCoeffs c;
    const double p = std::exp(-wc);
    const double w = std::min(wc, kPi * 0.9);
    const double T = analog::lowpass1(wc).magnitudeSquared(w) * (1.0 + p * p - 2.0 * p * std::cos(w));
    const double S = 1.0 - p;                                    // b0 + b1 (DC gain 1)
    const double P = (S * S - T) / (2.0 * (1.0 - std::cos(w)));  // b0 * b1
    const double disc = std::max(S * S - 4.0 * P, 0.0);
    c.b0 = 0.5 * (S + std::sqrt(disc));
    c.b1 = S - c.b0;
    c.a1 = -p;
    return c;
}

/** Matched first-order high-pass: zero at DC, magnitude exact at the cutoff wc. */
inline BiquadCoeffs highpass1(double wc) {
    BiquadCoeffs c;
    const double p = std::exp(-wc);
    const double w = std::min(wc, kPi * 0.9);
    const double T = analog::highpass1(wc).magnitudeSquared(w) * (1.0 + p * p - 2.0 * p * std::cos(w));
    c.b0 = std::sqrt(T) / (2.0 * std::sin(0.5 * w));
    c.b1 = -c.b0;
    c.a1 = -p;
    return c;
}

} // namespace matched

namespace bilinear {

/** Reference RBJ/bilinear design (used by the test program only, to show cramping). */
inline BiquadCoeffs fromAnalog(const AnalogSos& h, double w0) {
    // Prewarped BLT: s = k (1 - z^-1)/(1 + z^-1), k chosen so w0 maps exactly.
    const double k = w0 / std::tan(0.5 * w0);
    const double k2 = k * k;
    const double b0 = h.n2 * k2 + h.n1 * k + h.n0, b1 = 2.0 * (h.n0 - h.n2 * k2), b2 = h.n2 * k2 - h.n1 * k + h.n0;
    const double a0 = h.d2 * k2 + h.d1 * k + h.d0, a1 = 2.0 * (h.d0 - h.d2 * k2), a2 = h.d2 * k2 - h.d1 * k + h.d0;
    return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
}

} // namespace bilinear
} // namespace consoleeq
