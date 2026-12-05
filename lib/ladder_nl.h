// ladder_nl.h: low-pass filters with the non-linearity where each circuit
// has it, for quartet (the OTA cascade) and duo (the two-integrator OTA
// filter and the transistor ladder). Sources and gradings are in
// lib/quartet_voice.h and lib/duo_voice.h; this file holds the numerics.
//
// The saturating element in all three is the cubic soft clip
//   f(z) = z - z^3/3 on |z| <= 1, +-2/3 outside
// (q_clip3 in quartet_voice.h, repeated here as nl_f): odd, nondecreasing,
// C^1, concave on [0, inf), bounded by 2/3, slope 1 at 0; its cubic term is
// tanh's, so for small z it is the differential pair's tanh to third order.
// "c" is the drive: the element sees c times the signal and its output is
// divided by c, so the small-signal gain is 1 for every c.
//
// Discretisation: the trapezoidal rule (TPT, zero-delay), g = tan(pi fc/fs)
// prewarped, G = g/(1 + g). A linear TPT one-pole with input v and state s
// gives y = G v + (1 - G) s, then s' = 2y - s.
//
// Header-only, C++11, no libm, every struct a POD.
#ifndef LADDER_NL_H
#define LADDER_NL_H

#include "freak_dsp.h"

namespace freak {

// The tests |z| >= 1 compare the float's bits as integers: |z| >= 1 iff
// (bits & 0x7fffffff) >= 0x3f800000, exact for every finite z. On the M4
// a float compare costs a VMRS stall (raw's lesson), an integer one not.
union NlBits { float f; uint32_t u; };
inline uint32_t nl_abs_bits(float z) { NlBits b; b.f = z; return b.u & 0x7FFFFFFFu; }
inline float nl_f(float z) {
    NlBits b;
    b.f = z;
    if ((b.u & 0x7FFFFFFFu) >= 0x3F800000u) {
        b.u = (b.u & 0x80000000u) | 0x3F2AAAABu;  // +-2/3, the sign of z
        return b.f;
    }
    return z - z * z * z * (1.0f / 3.0f);
}
inline float nl_fd(float z) {
    if (nl_abs_bits(z) >= 0x3F800000u) return 0.0f;
    return 1.0f - z * z;
}
// An integer key with the float order (finite floats; -0 sorts just below
// +0): non-negative floats keep their bits, negative ones get their
// magnitude bits flipped, so larger magnitudes sort lower.
inline int32_t nl_key(float z) {
    NlBits b;
    b.f = z;
    const int32_t i = (int32_t)b.u;
    return i ^ ((i >> 31) & 0x7FFFFFFF);
}
// sigma = f(z)/z in (0, 1]: 1 - z^2/3 inside, (2/3)/|z| outside.
inline float nl_sigma(float z) {
    NlBits b;
    b.f = z;
    b.u &= 0x7FFFFFFFu;
    if (b.u >= 0x3F800000u) return (2.0f / 3.0f) / b.f;
    return 1.0f - z * z * (1.0f / 3.0f);
}

// ---------------------------------------------------------------------------
// 1. The OTA cascade (quartet). Four OTA one-poles, each
//      dy_i/dt = (wc/c_i) f(c_i (y_{i-1} - y_i)),  y_0 = u = x - F(y_4),
//    an OTA integrator slewing at its bias current; F(y) = L f(k y / L) the
//    resonance feedback, limited (lib/quartet_voice.h for the sources).
//    Stage 1 carries the saturation: its input difference u - y_1 holds
//    the whole input minus the feedback, while stages 2-4 see signals
//    stage 1 has already low-passed (at a saw's edge u - y_1 jumps by the
//    edge; y_1 - y_2 only by G times it). Stages 2-4 are linear here (their
//    saturation costs a division each per pass and moves the
//    self-oscillation off fc). Stage 1 and the feedback are solved
//    together, exactly: with y_4 = G^3 y_1 + B (stages 2-4 linear, B their
//    output for y_1 = 0), the stage-1 TPT equation is
//      phi(y1) = y1 - s1 - (g/c) f(c (u(y1) - y1)) = 0,
//      u(y1) = x - L f(k (G^3 y1 + B) / L).
//    phi'(y1) = 1 + g f'(z) (1 + k G^3 f'(w)) >= 1, so phi is strictly
//    increasing and onto R: the root exists and is unique for every
//    setting and input (proved). f is bounded by 2/3, so the root lies in
//    [s1 - (2/3) g/c, s1 + (2/3) g/c]; the Newton iterates are clamped to
//    that bracket. Start: the linear one-pole with the last sample's
//    stage gain sigma and limiter slope (one division); then kNlNewton
//    Newton steps (one division each). The tests measure the residual
//    against a converged double-precision root.
//    Boundedness. At the exact root stage 1 is the linear one-pole with the
//    gain G_e = g sigma/(1 + g sigma) in (0, Gmax], sigma = f(z)/z in
//    (0, 1] (y1 = s1 + g sigma (u - y1)), so the linear cascade's invariant
//    |s| <= rho sup|v| (lib/quartet_voice.h, for every time-varying gain up
//    to Gmax) holds for it too, with |u| <= |x| + (2/3) L. An inexact
//    iterate is only known to lie in the bracket, so the stage-1 state is
//    also clamped to +-kNlStateMax: then stage 1's output is bounded by
//    kNlStateMax + (2/3) g/c and stages 2-4 by rho^3 times that, for every
//    input and every solve error (proved). The clamp is far above the
//    exact trajectory's bound rho (sup|x| + (2/3) L) for the voices' inputs
//    (|x| <= 2.5: 3.8 (2.5 + 1.4) < 16), so it never acts in normal use.
// ---------------------------------------------------------------------------
const float kNlStateMax = 64.0f;
// clamp to +-kNlStateMax on the bits (|v| > 64 iff abs bits > 0x42800000)
inline float nl_guard(float v) {
    NlBits b;
    b.f = v;
    if ((b.u & 0x7FFFFFFFu) > 0x42800000u) b.u = (b.u & 0x80000000u) | 0x42800000u;
    return b.f;
}
#ifdef LADDER_NL_NEWTON  // the tests' override
const int kNlNewton = LADDER_NL_NEWTON;
#else
const int kNlNewton = 2;
#endif

struct OtaCascade {
    float s1, s2, s3, s4;  // TPT states
    float sg, sw;          // last stage-1 sigma and limiter slope f(w)/w (the start)
    float c, ic, lim;      // stage-1 drive and 1/c, feedback limit L
    float k, kl;           // feedback, k/L

    void init(float drive, float limit) {
        s1 = s2 = s3 = s4 = 0.0f;
        sg = sw = 1.0f;
        c = drive;
        ic = 1.0f / drive;
        lim = limit;
        set_k(0.0f);
    }
    void set_k(float kk) {
        k = kk > 0.0f ? kk : 0.0f;
        kl = k / lim;
    }
    // One sample: g = tan(pi fc/fs) for stage 1, G = g/(1 + g) for stages 2-4.
    float process(float x, float g, float G) {
        const float H = 1.0f - G, G3 = G * G * G;
        const float B = H * ((G * s2 + s3) * G + s4);  // y4 for y1 = 0
        const float gc = g * ic;
        const float lo = s1 - (2.0f / 3.0f) * gc, hi = s1 + (2.0f / 3.0f) * gc;
        const int32_t klo = nl_key(lo), khi = nl_key(hi);
        // start: y1 = s1 + a (u - y1), u = x - k sw y4 (a = g sg)
        const float a = g * sg, ks = k * sw, kG3 = k * G3;
        float y1 = (s1 + a * (x - ks * B)) / (1.0f + a * (1.0f + ks * G3));
        float w = 0.0f, z = 0.0f;
        for (int i = 0; i < kNlNewton; i++) {
            w = kl * (G3 * y1 + B);
            z = c * (x - lim * nl_f(w) - y1);
            const float phi = y1 - s1 - gc * nl_f(z);
            const float dphi = 1.0f + g * nl_fd(z) * (1.0f + kG3 * nl_fd(w));
            y1 -= phi / dphi;
            const int32_t ky = nl_key(y1);
            if (ky < klo) y1 = lo;
            else if (ky > khi) y1 = hi;
        }
        // the next sample's start: sigma and the limiter slope at the last
        // iterate before the final step (close enough for a start)
        sg = nl_sigma(z);
        sw = nl_sigma(w);
        s1 = nl_guard(2.0f * y1 - s1);
        const float y2 = G * y1 + H * s2;
        s2 = 2.0f * y2 - s2;
        const float y3 = G * y2 + H * s3;
        s3 = 2.0f * y3 - s3;
        const float y4 = G * y3 + H * s4;
        s4 = 2.0f * y4 - s4;
        return y4;
    }
};

// ---------------------------------------------------------------------------
// 2. The transistor ladder (duo TYPE II). Four linear one-poles driven by
//    the input pair: u = f(c (x - k y4)) / c. In a transistor ladder the
//    bottom differential pair sees the input minus the feedback and is the
//    first stage to saturate; the upper stages' own saturation is left out
//    (it costs per stage and its effect is smaller). The non-linearity is
//    memoryless and in the loop, so the loop's phase condition is the
//    linear ladder's: self-oscillation sits at fc (describing-function
//    argument; the tests measure it). With v = x - k y4 and
//    y4 = G^4 u + S (S the cascade's output for u = 0):
//      h(v) = v + beta f(c v)/c = b,  beta = k G^4,  b = x - k S.
//    h is odd and strictly increasing (h' = 1 + beta f' >= 1): the root
//    exists and is unique (proved). For b >= 0: v <= h(v) <= (1 + beta) v
//    on v >= 0, so the root lies in [b/(1 + beta), b]; h is concave there
//    (f is), so Newton from a start in the bracket stays in it (from the
//    right of the root the step lands at or left of it, by the tangent
//    above a concave graph; from the left it rises monotonically to it);
//    the iterates are also clamped to the bracket against rounding.
//    b < 0 by symmetry (proved).
// ---------------------------------------------------------------------------
struct TransistorLadder {
    float s1, s2, s3, s4;
    float sg;    // last sigma (the start)
    float c, ic, k;

    void init(float drive) {
        s1 = s2 = s3 = s4 = 0.0f;
        sg = 1.0f;
        c = drive;
        ic = 1.0f / drive;
        k = 0.0f;
    }
    void set_k(float kk) { k = kk > 0.0f ? kk : 0.0f; }
    float process(float x, float G) {
        const float H = 1.0f - G, G2 = G * G, G4 = G2 * G2;
        const float S = H * (((s1 * G + s2) * G + s3) * G + s4);
        const float beta = k * G4, b = x - k * S;
        NlBits sb;
        sb.f = b;
        const uint32_t sign = sb.u & 0x80000000u;
        sb.u &= 0x7FFFFFFFu;
        const float ab = sb.f;  // |b|
        const float bi = beta * ic;
        float v = ab / (1.0f + beta * sg);
        NlBits lo, hi, cur;
        lo.f = ab / (1.0f + beta);
        hi.f = ab;
        for (int i = 0; i < kNlNewton; i++) {
            const float z = c * v;
            v -= (v + bi * nl_f(z) - ab) / (1.0f + beta * nl_fd(z));
            // keep v in [lo, hi], where h is concave: a step from the right
            // can land left of lo (even below 0) when the start sat in the
            // flat part of f; clamped to lo it then rises monotonically.
            // lo, hi >= 0, so comparing the bits as signed integers is the
            // float order (a negative v has negative bits).
            cur.f = v;
            if ((int32_t)cur.u < (int32_t)lo.u) v = lo.f;
            else if ((int32_t)cur.u > (int32_t)hi.u) v = hi.f;
        }
        sb.f = v;
        sb.u ^= sign;  // -v for b < 0
        v = sb.f;
        const float z = c * v;
        sg = nl_sigma(z);
        const float u = nl_f(z) * ic;
        const float y1 = G * u + H * s1;
        s1 = 2.0f * y1 - s1;
        const float y2 = G * y1 + H * s2;
        s2 = 2.0f * y2 - s2;
        const float y3 = G * y2 + H * s3;
        s3 = 2.0f * y3 - s3;
        const float y4 = G * y3 + H * s4;
        s4 = 2.0f * y4 - s4;
        return y4;
    }
};

// ---------------------------------------------------------------------------
// 3. The two-integrator OTA filter (duo TYPE I), 12 dB/oct:
//      dv1/dt = (wc/c1) f(c1 (x - v2))
//      dv2/dt = (wc/c2) f(c2 (v1 - q v2 - D(v2)))
//    low-pass out v2, linear transfer wc^2 / (s^2 + q wc s + wc^2): the
//    pass band is 1 for every q (no bass loss); q <= 0 self-oscillates.
//    D(v) = beta (v - clamp(v, -V, V)) is the diode path that adds damping
//    above V and so sets the oscillation's level.
//    Discretisation: each integrator TPT, v_i = s_i + g sigma_i e_i with
//    sigma_i = f(z_i)/z_i, and D linearised as d_s v2 + d_0 (its piece at
//    the operating point, exact on each piece). With those fixed the pair
//    is linear and solved in closed form (one division):
//      v2 = (s2 + a2 (s1 + a1 x - d_0)) / (1 + a2 (a1 + q + d_s)),
//      v1 = s1 + a1 (x - v2),   a_i = g sigma_i.
//    Two passes per sample: the predictor with the last sample's sigma_i
//    and D-piece, the corrector with those of the predicted values (one
//    fixed-point step on the implicit equations; the lag-one predictor
//    alone detunes a self-oscillating loop, quartet's lesson). The
//    denominator is 1 + a2 a1 + a2 (q + d_s) >= 1 - a2 |q| > 0 for
//    |q| < 1/g (the caller keeps q >= -0.1 and g <= 1.3).
//    Boundedness. For q < 0 the linear part is unstable and the level is
//    held by the non-linear terms (D, and the sigmas falling with level),
//    which the predictor-corrector only approximates; so both states are
//    clamped to +-kNlStateMax (never reached in normal use: the
//    oscillation holds near the knee V). Then, with a_i in (0, g], d_s >= 0,
//    |d_0| <= beta V and the denominator >= 1 - g |q|:
//      |v2| <= (M + g (M + g |x| + beta V)) / (1 - g |q|),
//      |v1| <= M + g (|x| + |v2|),   M = kNlStateMax,
//    for every input and every sample (proved for the clamped states; that
//    the clamp never acts is measured, not proved).
// ---------------------------------------------------------------------------
struct OtaSvf {
    float s1, s2;
    float z1, z2;      // last c_i e_i (the predictor's sigmas)
    float vp;          // last v2 (the predictor's D-piece)
    float c1, c2;      // drives
    float dv, db;      // diode knee V and slope beta

    void init(float drive1, float drive2, float knee, float slope) {
        s1 = s2 = 0.0f;
        z1 = z2 = 0.0f;
        vp = 0.0f;
        c1 = drive1;
        c2 = drive2;
        dv = knee;
        db = slope;
    }
    // D's piece at v: d_s v + d_0 (|v| > V compared on the bits, V > 0)
    void dpiece(float v, float &ds, float &d0) const {
        NlBits b, k;
        b.f = v;
        k.f = dv;
        if ((b.u & 0x7FFFFFFFu) > k.u) {
            ds = db;
            NlBits o;
            o.f = db * dv;
            o.u ^= (b.u & 0x80000000u) ^ 0x80000000u;  // -db V for v > V, +db V for v < -V
            d0 = o.f;
        } else {
            ds = 0.0f;
            d0 = 0.0f;
        }
    }
    float process(float x, float g, float q) {
        // predictor
        float a1 = g * nl_sigma(z1), a2 = g * nl_sigma(z2);
        float ds, d0;
        dpiece(vp, ds, d0);
        float v2 = (s2 + a2 * (s1 + a1 * x - d0)) / (1.0f + a2 * (a1 + q + ds));
        float v1 = s1 + a1 * (x - v2);
        // corrector
        float e1 = x - v2;
        dpiece(v2, ds, d0);
        float e2 = v1 - q * v2 - (ds * v2 + d0);
        a1 = g * nl_sigma(c1 * e1);
        a2 = g * nl_sigma(c2 * e2);
        v2 = (s2 + a2 * (s1 + a1 * x - d0)) / (1.0f + a2 * (a1 + q + ds));
        v1 = s1 + a1 * (x - v2);
        e1 = x - v2;
        e2 = v1 - q * v2 - (ds * v2 + d0);
        z1 = c1 * e1;
        z2 = c2 * e2;
        vp = v2;
        s1 = nl_guard(2.0f * v1 - s1);
        s2 = nl_guard(2.0f * v2 - s2);
        return v2;
    }
};

}  // namespace freak

#endif
