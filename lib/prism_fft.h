// prism_fft.h: the Fourier transforms of the prism patch's spectral engine
// (lib/prism_engine.h): the real FFT of kPN = 1024 points and its inverse,
// each cut into passes of bounded work, so the engine can spread them over
// the ticks of a hop (the DSP load is a 2 ms moving average and above the
// limit the firmware mutes; see CLAUDE.md, soliton).
//
// Header-only, C++11, float32, no allocation and no libm.
//
// Conventions (checked against direct sums in tests/test_prism.cpp):
//   A complex FFT of m = kPM = 512 points, in place, unscaled, decimation in
//   time: pf_bitrev, then pf_stage1 (half-size 1), then pf_pass for the
//   half-sizes h = 2, 8, 32, 128 (each pass fuses the stages h and 2h, as
//   lib/pad_fft.h does). sign -1: x[k] <- sum_j x[j] e^(-2 pi i j k / m);
//   sign +1 the same with +.
//   Forward real FFT of x[0..n-1] (n = kPN): pack z[j] = x[2j] + i x[2j+1],
//   complex FFT (sign -1), then pf_split over the pairs (k, m-k), k = 0..m/2:
//   afterwards z[k] = X[k] for k = 1..m-1 and z[0] = (X[0], X[m]) (both
//   real), X[k] = sum_t x[t] e^(-2 pi i k t / n).
//   Inverse: z[k] = Y[k] (k = 1..m-1), z[0] = (Y[0], Y[m]); pf_merge over
//   the pairs, then the complex FFT with sign +1: z[j] = y[2j] + i y[2j+1],
//   y[t] = sum_{k<n} Y[k] e^(2 pi i k t / n), Y[n-k] = conj Y[k]. So a
//   forward and an inverse transform in a row multiply by n.
//
// The split and merge, derived (E, O: the DFTs of the even and odd
// samples, W = e^(-2 pi i / n), Z = DFT_m(z)):
//   E[k] = (Z[k] + conj Z[m-k]) / 2, O[k] = (Z[k] - conj Z[m-k]) / (2i),
//   X[k] = E[k] + W^k O[k], and since E[m-k] = conj E[k], O[m-k] = conj O[k]
//   and W^(m-k) = -conj W^k: X[m-k] = conj(E[k] - W^k O[k]).
//   Inverse: y[2j] = sum_{k<m} (Y[k] + Y[k+m]) e^(2 pi i k j / m) and
//   y[2j+1] = sum_{k<m} (Y[k] - Y[k+m]) conj(W^k) e^(2 pi i k j / m), with
//   Y[k+m] = conj Y[m-k]: Z[k] = E'[k] + i O'[k], E'[k] = Y[k] + conj Y[m-k],
//   O'[k] = (Y[k] - conj Y[m-k]) conj W^k, and Z[m-k] = conj E'[k] + i conj O'[k].
#ifndef PRISM_FFT_H
#define PRISM_FFT_H

#include <stdint.h>

#include "freak_dsp.h"

namespace freak {

const int kPN = 1024;          // STFT size (real points)
const int kPM = kPN / 2;       // the complex FFT's size
const int kPBins = kPM + 1;    // bins 0..512

struct PCpx { float re, im; };

// sin x for x in [0, pi/2], to float precision: below pi/4 the Taylor
// series of sin to degree 11 (truncation (pi/4)^13/13! < 1e-12), above it
// cos(pi/2 - x) to degree 12 (< (pi/4)^14/14! < 1e-13); the float evaluation
// (about 1e-7) dominates. For the tables only (no division, no libm).
inline float prism_sin_q(float x) {
    if (x <= 0.25f * kPi) {
        const float x2 = x * x;
        return x * (1.0f + x2 * (-1.0f / 6 + x2 * (1.0f / 120 + x2 * (-1.0f / 5040 + x2 * (1.0f / 362880 +
                    x2 * (-1.0f / 39916800))))));
    }
    const float y = 0.5f * kPi - x, y2 = y * y;
    return 1.0f + y2 * (-0.5f + y2 * (1.0f / 24 + y2 * (-1.0f / 720 + y2 * (1.0f / 40320 + y2 * (-1.0f / 3628800 +
           y2 * (1.0f / 479001600))))));
}

struct PrismFftTables {
    float s[kPN / 4 + 1];   // s[j] = sin(2 pi j / kPN), j = 0..256
    float hw[kPN / 2 + 1];  // the periodic Hann window's first half: hw[t] = sin^2(pi t / kPN)
    uint16_t rev[kPM];      // bit reversal of 9 bits

    void init() {
        for (int j = 0; j <= kPN / 4; j++) s[j] = prism_sin_q(2.0f * kPi * (float)j / (float)kPN);
        for (int t = 0; t <= kPN / 2; t++) {
            const float v = prism_sin_q(kPi * (float)t / (float)kPN);
            hw[t] = v * v;
        }
        for (int i = 0; i < kPM; i++) {
            int r = 0;
            for (int b = 0; b < 9; b++) r |= ((i >> b) & 1) << (8 - b);
            rev[i] = (uint16_t)r;
        }
    }
    // w(t) = sin^2(pi t / N) for t = 0..N-1 (periodic Hann; w(t) = w(N - t))
    float hann(int t) const { return t <= kPN / 2 ? hw[t] : hw[kPN - t]; }
    // e^(-2 pi i k / kPN) for k = 0..kPN/2 (cos, -sin)
    PCpx w(int k) const {
        PCpx r;
        if (k <= kPN / 4) { r.re = s[kPN / 4 - k]; r.im = -s[k]; }
        else { r.re = -s[k - kPN / 4]; r.im = -s[kPN / 2 - k]; }
        return r;
    }
};

// ---- the complex FFT of kPM points, in passes

inline void pf_bitrev(PCpx *x, const uint16_t *rev) {
    for (int i = 0; i < kPM; i++) {
        const int j = rev[i];
        if (i < j) { const PCpx t = x[i]; x[i] = x[j]; x[j] = t; }
    }
}

// half-size 1: plain butterflies (twiddle 1, either sign)
inline void pf_stage1(PCpx *x) {
    for (int i = 0; i < kPM; i += 2) {
        const PCpx a = x[i], b = x[i + 1];
        x[i].re = a.re + b.re; x[i].im = a.im + b.im;
        x[i + 1].re = a.re - b.re; x[i + 1].im = a.im - b.im;
    }
}

// The stages h and 2h in one pass (h = 2, 8, 32, 128), as pad_fft: blocks of
// 4h; for offset k < h the elements e0..e3 = g + k + {0, h, 2h, 3h} take
// stage h's butterflies (e0, e1), (e2, e3) with w_2h^k = w1^2 (w1 = w_4h^k),
// then stage 2h's (e0, e2) with w1 and (e1, e3) with w1 (sign i).
// w_L = e^(sign 2 pi i / L); w1's table angle k * kPN / (4h) < kPN / 4.
inline void pf_pass(PCpx *x, int h, int sign, const float *s) {
    const int q = kPN / 4, step = kPN / (4 * h);
    const float sg = sign < 0 ? -1.0f : 1.0f;
    for (int g = 0; g < kPM; g += 4 * h) {
        for (int k = 0; k < h; k++) {
            const int a = k * step;
            const float w1r = s[q - a], w1i = sg * s[a];
            const float w2r = w1r * w1r - w1i * w1i, w2i = 2.0f * w1r * w1i;
            const float w3r = -sg * w1i, w3i = sg * w1r;
            PCpx *p0 = x + g + k, *p1 = p0 + h, *p2 = p1 + h, *p3 = p2 + h;
            const PCpx e0 = *p0, e1 = *p1, e2 = *p2, e3 = *p3;
            float tr = e1.re * w2r - e1.im * w2i, ti = e1.re * w2i + e1.im * w2r;
            const float a0r = e0.re + tr, a0i = e0.im + ti, a1r = e0.re - tr, a1i = e0.im - ti;
            tr = e3.re * w2r - e3.im * w2i; ti = e3.re * w2i + e3.im * w2r;
            const float a2r = e2.re + tr, a2i = e2.im + ti, a3r = e2.re - tr, a3i = e2.im - ti;
            tr = a2r * w1r - a2i * w1i; ti = a2r * w1i + a2i * w1r;
            p0->re = a0r + tr; p0->im = a0i + ti; p2->re = a0r - tr; p2->im = a0i - ti;
            tr = a3r * w3r - a3i * w3i; ti = a3r * w3i + a3i * w3r;
            p1->re = a1r + tr; p1->im = a1i + ti; p3->re = a1r - tr; p3->im = a1i - ti;
        }
    }
}
const int kPPasses = 4;
static const int kPPassH[kPPasses] = {2, 8, 32, 128};

// the whole complex FFT (tests, and the bench)
inline void pf_fft(PCpx *x, int sign, const PrismFftTables &T) {
    pf_bitrev(x, T.rev);
    pf_stage1(x);
    for (int p = 0; p < kPPasses; p++) pf_pass(x, kPPassH[p], sign, T.s);
}

// ---- real transforms: the split (forward) and merge (inverse), for the
// pairs (k, m - k) with k in [k0, k1), k0 >= 0, k1 <= m/2 + 1.

inline void pf_split(PCpx *x, int k0, int k1, const PrismFftTables &T) {
    for (int k = k0; k < k1; k++) {
        if (k == 0) {
            const PCpx z = x[0];
            x[0].re = z.re + z.im;  // X[0]
            x[0].im = z.re - z.im;  // X[m]
            continue;
        }
        const int j = kPM - k;
        const PCpx a = x[k], b = x[j];
        // E = (a + conj b) / 2, O = (a - conj b) / (2i)
        const float er = 0.5f * (a.re + b.re), ei = 0.5f * (a.im - b.im);
        const float orr = 0.5f * (a.im + b.im), oi = -0.5f * (a.re - b.re);
        const PCpx w = T.w(k);
        const float tr = w.re * orr - w.im * oi, ti = w.re * oi + w.im * orr;  // W^k O
        x[k].re = er + tr; x[k].im = ei + ti;
        if (j != k) { x[j].re = er - tr; x[j].im = -(ei - ti); }
    }
}

inline void pf_merge(PCpx *x, int k0, int k1, const PrismFftTables &T) {
    for (int k = k0; k < k1; k++) {
        if (k == 0) {
            const float y0 = x[0].re, ym = x[0].im;
            x[0].re = y0 + ym;  // E'[0]
            x[0].im = y0 - ym;  // O'[0]: Z[0] = E' + i O'
            continue;
        }
        const int j = kPM - k;
        const PCpx a = x[k], b = x[j];
        // E' = a + conj b, D = a - conj b, O' = D conj(W^k)
        const float er = a.re + b.re, ei = a.im - b.im;
        const float dr = a.re - b.re, di = a.im + b.im;
        const PCpx w = T.w(k);
        const float orr = dr * w.re + di * w.im, oi = di * w.re - dr * w.im;  // D conj(w)
        // Z[k] = E' + i O'; Z[m-k] = conj E' + i conj O'
        x[k].re = er - oi; x[k].im = ei + orr;
        if (j != k) { x[j].re = er + oi; x[j].im = -ei + orr; }
    }
}

}  // namespace freak

#endif
