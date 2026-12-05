// pad_fft.h: the Fourier transforms of the pads patch's table builder
// (lib/pads_build.h): an in-place complex FFT of 2^k points and, on top of
// it, the inverse transform of a real signal of 2^(k+1) points.
//
// Header-only, C++11, float32, no allocation and no libm. The twiddles come
// from a quarter-wave sine table the caller provides (SDRAM on the board),
// filled once by pad_sin_table(). The arrays are large (2^16 complex values,
// 512 KB), so they live in SDRAM: the FFT fuses two radix-2 stages per pass
// (each element is loaded and stored once per two stages), which halves the
// passes over that slow memory.
//
// Conventions (checked against direct sums in tests/test_pads.cpp):
//   pad_fft(x, m, sign, s, ns): x[k] <- sum_j x[j] e^(sign 2 pi i j k / m), unscaled;
//   pad_real_ifft(x, n, s, ns):
//       in:  x[k] = X[k], k = 0..n/2-1, the first half of the spectrum of a
//            real signal of n points (X[n-k] = conj X[k]; X[0] real, X[n/2] = 0);
//       out: x[j] = (y[2j], y[2j+1]) with y[t] = sum_{k<n} X[k] e^(2 pi i k t / n).
// s is the sine table for ns points (a power-of-2 multiple of m or n).
#ifndef PAD_FFT_H
#define PAD_FFT_H

#include <stdint.h>

#include "freak_dsp.h"

namespace freak {

struct Cpx { float re, im; };

// s[j] = sin(2 pi j / n), j = 0..n/4 (n/4 + 1 floats), for transforms of
// up to n real points. fast_sin's error is below 3.6e-6 (freak_dsp.h) on
// [0, pi/2], so each twiddle is within that of the exact value: about the
// size of one step of a 16-bit sample (3.1e-5), which is where the tables
// end up.
inline void pad_sin_table(float *s, uint32_t n) {
    const float k = 2.0f * kPi / (float)n;
    for (uint32_t j = 0; j <= n / 4; j++) s[j] = fast_sin(k * (float)j);
}

// e^(2 pi i a / n) for any integer a, from the quarter-wave table:
// a = quadrant * n/4 + r, and cos, sin of the quadrant's angle plus
// phi = 2 pi r / n are +-sin phi or +-cos phi = +-s[r] or +-s[n/4 - r].
inline Cpx pad_twiddle(const float *s, uint32_t n, uint32_t a) {
    const uint32_t q = n >> 2;
    a &= n - 1;
    const uint32_t r = a & (q - 1);
    Cpx w;
    switch (a / q) {
    case 0: w.re = s[q - r]; w.im = s[r]; break;
    case 1: w.re = -s[r]; w.im = s[q - r]; break;
    case 2: w.re = -s[q - r]; w.im = -s[r]; break;
    default: w.re = s[r]; w.im = -s[q - r]; break;
    }
    return w;
}

inline uint32_t pad_log2(uint32_t m) {
    uint32_t k = 0;
    while ((1u << k) < m) k++;
    return k;
}

// In place, unscaled: x[k] <- sum_j x[j] e^(sign 2 pi i j k / m). m a power
// of 2 (>= 2), n (the sine table's size) a power-of-2 multiple of m. stop()
// is polled about every 2048 butterfly pairs; if it returns true the
// transform is abandoned (x is then garbage) and the result is false.
//
// Decimation in time: bit-reversed order first, then stages of half-size
// h = 1, 2, 4, ...; stage h pairs x[j] and x[j + h] within blocks of 2h with
// the twiddle w_2h^k, k = j mod 2h (w_L = e^(sign 2 pi i / L)). Two stages
// h, 2h are done in one pass over blocks of 4h: for offset k < h the four
// elements e0..e3 = g + k + {0, h, 2h, 3h} take stage h's butterflies
// (e0, e1) and (e2, e3), both with w_2h^k = w1^2 where w1 = w_4h^k, then
// stage 2h's (e0, e2) with w_4h^k = w1 and (e1, e3) with w_4h^(k+h) =
// w1 w_4h^h = w1 (sign i). w1's table angle is k n / (4h) < n/4: the first
// quadrant only. An odd number of stages starts with one plain stage h = 1
// (twiddle 1).
template <class Stop>
bool pad_fft(Cpx *x, uint32_t m, int sign, const float *s, uint32_t n, Stop stop) {
    for (uint32_t i = 1, j = 0; i < m; i++) {  // bit reversal
        uint32_t bit = m >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { const Cpx t = x[i]; x[i] = x[j]; x[j] = t; }
    }
    uint32_t h = 1;
    if (pad_log2(m) & 1) {
        for (uint32_t i = 0; i < m; i += 2) {
            const Cpx a = x[i], b = x[i + 1];
            x[i].re = a.re + b.re; x[i].im = a.im + b.im;
            x[i + 1].re = a.re - b.re; x[i + 1].im = a.im - b.im;
        }
        h = 2;
    }
    const uint32_t q = n >> 2;
    const float sg = sign < 0 ? -1.0f : 1.0f;
    uint32_t ops = 0;
    for (; h < m; h <<= 2) {
        const uint32_t step = n / (4 * h);
        for (uint32_t g = 0; g < m; g += 4 * h) {
            for (uint32_t k = 0; k < h; k++) {
                const uint32_t a = k * step;
                const float w1r = s[q - a], w1i = sg * s[a];
                const float w2r = w1r * w1r - w1i * w1i, w2i = 2.0f * w1r * w1i;
                const float w3r = -sg * w1i, w3i = sg * w1r;
                Cpx *p0 = x + g + k, *p1 = p0 + h, *p2 = p1 + h, *p3 = p2 + h;
                const Cpx e0 = *p0, e1 = *p1, e2 = *p2, e3 = *p3;
                // stage h
                float tr = e1.re * w2r - e1.im * w2i, ti = e1.re * w2i + e1.im * w2r;
                const float a0r = e0.re + tr, a0i = e0.im + ti, a1r = e0.re - tr, a1i = e0.im - ti;
                tr = e3.re * w2r - e3.im * w2i; ti = e3.re * w2i + e3.im * w2r;
                const float a2r = e2.re + tr, a2i = e2.im + ti, a3r = e2.re - tr, a3i = e2.im - ti;
                // stage 2h
                tr = a2r * w1r - a2i * w1i; ti = a2r * w1i + a2i * w1r;
                p0->re = a0r + tr; p0->im = a0i + ti; p2->re = a0r - tr; p2->im = a0i - ti;
                tr = a3r * w3r - a3i * w3i; ti = a3r * w3i + a3i * w3r;
                p1->re = a1r + tr; p1->im = a1i + ti; p3->re = a1r - tr; p3->im = a1i - ti;
                if (++ops >= 2048) {
                    ops = 0;
                    if (stop()) return false;
                }
            }
        }
    }
    return true;
}

// The real inverse transform of n = 2m points with one complex transform of
// m points. With z[j] = y[2j] + i y[2j+1]:
//   y[2j]   = sum_{k<m} (X[k] + X[k+m]) e^(2 pi i k j / m),
//   y[2j+1] = sum_{k<m} (X[k] - X[k+m]) w^k e^(2 pi i k j / m), w = e^(2 pi i / n),
// both real, so z = IDFT_m(E + i O) with E[k] = X[k] + X[k+m] and
// O[k] = (X[k] - X[k+m]) w^k, and X[k+m] = conj X[m-k] (Hermitian symmetry;
// X[m] = 0 for k = 0). Each pair (k, m-k) is transformed in place.
template <class Stop>
bool pad_real_ifft(Cpx *x, uint32_t n, const float *s, uint32_t ns, Stop stop) {
    const uint32_t m = n >> 1, r = ns / n;  // the sine table is for ns >= n points
    x[0].im = x[0].re;  // E[0] = O[0] = X[0] (real; X[m] = 0)
    for (uint32_t k = 1; k <= m / 2; k++) {
        const uint32_t j = m - k;
        const Cpx a = x[k], b = x[j];
        const Cpx wk = pad_twiddle(s, ns, k * r), wj = pad_twiddle(s, ns, j * r);
        // Z[k] = (a + conj b) + i wk (a - conj b)
        float dr = a.re - b.re, di = a.im + b.im;
        float orr = wk.re * dr - wk.im * di, oi = wk.re * di + wk.im * dr;
        x[k].re = a.re + b.re - oi;
        x[k].im = a.im - b.im + orr;
        // Z[j] = (b + conj a) + i wj (b - conj a)
        dr = b.re - a.re; di = b.im + a.im;
        orr = wj.re * dr - wj.im * di; oi = wj.re * di + wj.im * dr;
        x[j].re = b.re + a.re - oi;
        x[j].im = b.im - a.im + orr;
    }
    return pad_fft(x, m, +1, s, ns, stop);
}

struct PadNoStop {
    bool operator()() const { return false; }
};

}  // namespace freak

#endif
