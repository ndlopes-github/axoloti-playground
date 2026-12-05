// pads_build.h: the wavetables of the pads patch, built with the PADsynth
// algorithm (Nasca Octavian Paul, "PADsynth algorithm", published with
// ZynAddSubFX; this is a new implementation from the published description,
// no code taken from it).
//
// The algorithm: each partial of a harmonic profile is spread into a
// Gaussian band of frequencies, wider for the higher partials; every
// frequency bin gets a random phase; one inverse FFT gives a long table that
// loops seamlessly (it is periodic by construction) and sounds like a large
// ensemble playing the same note, with no LFO or chorus.
//
// Here (host and board, one source):
//  - A table set is 7 tables of kPadN = 2^17 16-bit samples (2.7 s at
//    48 kHz), one per octave from C1 (MIDI 24): table o is built for the
//    fundamental f_o near MIDI 29.5 + 12 o (the middle of its octave, on a
//    bin: pad_base_hz) and holds
//    only what stays below 20 kHz when it plays up to 7 semitones higher
//    (the voices change tables beyond that, lib/pads_voice.h): partials up
//    to 20 kHz / 2^(7/12) = 13.3 kHz in the table's own pitch.
//  - The design (PadSpec) is the profile (Track < >) and the BUILD page's
//    eight knobs, plus a seed for the phases. Equal specs give identical
//    tables, on the host and on the board.
//  - Power, not amplitude, is spread over each band: partial p of amplitude
//    a puts a^2 w_i / sum(w) into bin i (w the Gaussian), so a partial's
//    power does not depend on its bandwidth. (The original divides the
//    amplitude by the bandwidth, which makes wide bands quieter; here the
//    BRIGHTNESS knob sets the slope instead.) Overlapping bands add powers,
//    which is what random phases do on average.
//  - A band is at most kPadMaxSigma bins wide (sigma, 750 Hz): beyond that
//    the partials have long merged into noise, and the spectrum loop's cost
//    is bounded (at most 128 partials x 6 sigma bins).
//  - Each table is normalised to the same RMS (kPadRms of full scale), so
//    every octave and every design plays at about the same level; a peak
//    guard keeps it inside 16 bits.
//
// Header-only, C++11, float32, no allocation and no libm (the board's
// thread runs it; the arrays are the caller's, SDRAM there).
#ifndef PADS_BUILD_H
#define PADS_BUILD_H

#include <stdint.h>

#include "pad_fft.h"

namespace freak {

const int kPadTabBits = 17;
const uint32_t kPadN = 1u << kPadTabBits;  // samples per table
const uint32_t kPadM = kPadN / 2;          // complex points of the FFT
const int kPadOct = 7;                     // tables: octaves from C1
const float kPadBinHz = 48000.0f / (float)kPadN;  // 0.366 Hz
const float kPadSwitchSt = 7.0f;           // a voice changes tables beyond +-7 semitones
const float kPadTopHz = 20000.0f;
const float kPadMaxSigma = 2048.0f;        // bins
const float kPadRms = 0.2f;                // of full scale, per table
const int kPadMaxPartials = 128;
// The most-played octaves first (C3, C4, C2, C5, C6, C1, C7).
static const uint8_t kPadOrder[kPadOct] = {2, 3, 1, 4, 5, 0, 6};

inline float pad_mtof(float p) { return 440.0f * fast_exp2((p - 69.0f) * (1.0f / 12.0f)); }

// log2 x for x > 0: x = mt 2^e with mt in [1, 2); with t = (mt-1)/(mt+1) <= 1/3,
// log2 mt = (2/ln 2)(t + t^3/3 + t^5/5 + t^7/7 + ...); stopping at t^7 leaves
// at most (2/ln 2) t^9/9 / (1 - t^2) < 2e-5.
inline float pad_log2f(float x) {
    union { float f; uint32_t u; } v;
    v.f = x;
    const int e = (int)((v.u >> 23) & 255) - 127;
    v.u = (v.u & 0x007FFFFFu) | 0x3F800000u;
    const float t = (v.f - 1.0f) / (v.f + 1.0f), t2 = t * t;
    return (float)e + 2.88539008f * t * (1.0f + t2 * (1.0f / 3 + t2 * (1.0f / 5 + t2 * (1.0f / 7))));
}

// Table o's fundamental: the middle of its octave (MIDI 29.5 + 12 o),
// rounded to a whole number of bins, so the fundamental and every harmonic
// sit exactly on a bin: narrow bands stay harmonic and in tune (unrounded,
// a narrow band falls into the nearest bin, up to half a bin off: 7 cents
// at 45 Hz). The voices play from the rounded frequency's pitch.
inline float pad_base_hz(int o) {
    const float f = pad_mtof(29.5f + 12.0f * (float)o);
    return kPadBinHz * (float)(int)(f / kPadBinHz + 0.5f);
}
inline float pad_base_pitch(int o) { return 69.0f + 12.0f * pad_log2f(pad_base_hz(o) * (1.0f / 440.0f)); }
inline float pad_pow(float x, float y) { return fast_exp2(y * pad_log2f(x)); }  // x > 0

// Harmonic profiles (Track < >).
enum { PADP_SAW, PADP_SOFT, PADP_HOLLOW, PADP_ORGAN, PADP_CHOIR, PADP_BELL, NUM_PADP };
static const char *const kPadProfileNames[NUM_PADP] = {"SAW", "SOFT", "HOLLOW", "ORGAN", "CHOIR", "BELL"};
// ORGAN: the footages 16', 8', 5 1/3', 4', 2 2/3', 2', 1 3/5', 1 1/3', 1'.
static const float kPadOrganRatio[9] = {0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f};
static const float kPadOrganAmp[9] = {0.55f, 1.0f, 0.45f, 0.7f, 0.35f, 0.5f, 0.2f, 0.3f, 0.25f};
// BELL: a church bell's partials (hum, prime, tierce, quint, nominal and
// above), approximate ratios to the prime.
static const float kPadBellRatio[12] = {0.5f, 1.0f, 1.183f, 1.506f, 2.0f, 2.514f, 2.662f, 3.011f, 4.166f, 5.433f, 6.796f, 8.215f};
static const float kPadBellAmp[12] = {0.6f, 1.0f, 0.8f, 0.5f, 0.9f, 0.4f, 0.35f, 0.3f, 0.25f, 0.2f, 0.15f, 0.1f};
// CHOIR: an "ah" sung by a mixed choir, three formants (Hz, gain, width in octaves).
static const float kPadVowelF[3] = {650.0f, 1080.0f, 2650.0f};
static const float kPadVowelG[3] = {1.0f, 0.6f, 0.3f};
static const float kPadVowelW[3] = {0.3f, 0.25f, 0.25f};

// What a table set is built from: a POD compared byte for byte (the
// controller requests a build when it changes), so no padding is left
// undefined: four uint32 words.
struct PadSpec {
    uint8_t profile;
    uint8_t bw, bwscale, stretch;        // BUILD knobs 1-3 (0..127)
    uint8_t bright, oddeven, formant, fdepth;  // 4-7
    uint8_t harmonics, pad_[3];          // 8
    uint32_t seed;
};

inline bool pad_spec_equal(const PadSpec &a, const PadSpec &b) {
    const uint8_t *p = (const uint8_t *)&a, *q = (const uint8_t *)&b;
    for (unsigned i = 0; i < sizeof(PadSpec); i++)
        if (p[i] != q[i]) return false;
    return true;
}

// The BUILD knobs in physical units (u = v / 127).
inline float pad_u(uint8_t v) { return (float)v * (1.0f / 127.0f); }
inline float pad_bw_cents(uint8_t v) { return fast_exp2(8.0f * pad_u(v)); }   // 1 .. 256 cents
inline float pad_bwscale(uint8_t v) { return 2.0f * pad_u(v); }               // 0 .. 2 (1: constant in cents)
inline float pad_stretch(uint8_t v) { return 0.25f * pad_u(v) * pad_u(v); }   // partial r -> r^(1 + st)
inline float pad_tilt(uint8_t v) { return 1.0f - 2.0f * pad_u(v); }           // amp x r^-tilt: 1 (dark) .. -1
inline float pad_even(uint8_t v) { return 2.0f * pad_u(v); }                  // even partials x 0 .. 2
inline float pad_formant_hz(uint8_t v) { return 150.0f * fast_exp2(5.5f * pad_u(v)); }  // 150 .. 6800 Hz
inline float pad_fdepth(uint8_t v) { return pad_u(v); }                       // peak x (1 + 7 d): up to +18 dB
inline int pad_harmonics(uint8_t v) {                                         // 1 .. 128
    const int h = (int)(fast_exp2(7.0f * pad_u(v)) + 0.5f);
    return h < 1 ? 1 : (h > kPadMaxPartials ? kPadMaxPartials : h);
}

// Partial p (0-based) of the profile: its ratio to the fundamental and
// amplitude, before the knobs; false past the profile's last partial.
inline bool pad_partial(int profile, int p, float &r, float &a) {
    switch (profile) {
    case PADP_ORGAN:
        if (p >= 9) return false;
        r = kPadOrganRatio[p]; a = kPadOrganAmp[p]; return true;
    case PADP_BELL:
        if (p >= 12) return false;
        r = kPadBellRatio[p]; a = kPadBellAmp[p]; return true;
    case PADP_SOFT:
        r = (float)(p + 1); a = 1.0f / (r * r); return true;
    case PADP_HOLLOW:
        r = (float)(p + 1); a = ((p & 1) ? 0.08f : 1.0f) / r; return true;  // odd partials (p even: r odd)
    default:  // SAW, CHOIR
        r = (float)(p + 1); a = 1.0f / r; return true;
    }
}

inline float pad_gauss_oct(float x, float w) {  // exp(-(x/w)^2)
    const float y = x / w;
    return fast_exp2(-1.44269504f * y * y);
}

// The power spectrum of table o into x[k].re, k = 0..kPadM-1 (x[k].im = 0).
// Returns the number of partials placed.
inline int pad_spectrum(const PadSpec &sp, int o, Cpx *x) {
    for (uint32_t k = 0; k < kPadM; k++) { x[k].re = 0.0f; x[k].im = 0.0f; }
    const float f0 = pad_base_hz(o);
    const float lim_hz = kPadTopHz * fast_exp2(-kPadSwitchSt / 12.0f);
    const int lim = (int)(lim_hz / kPadBinHz);  // last bin
    const float bw = fast_exp2(pad_bw_cents(sp.bw) * (1.0f / 1200.0f)) - 1.0f;
    const float bws = pad_bwscale(sp.bwscale), st = pad_stretch(sp.stretch), tilt = pad_tilt(sp.bright);
    const float even = pad_even(sp.oddeven), fhz = pad_formant_hz(sp.formant), fd = pad_fdepth(sp.fdepth);
    const int nh = pad_harmonics(sp.harmonics);
    int placed = 0;
    for (int p = 0; p < nh; p++) {
        float r, a;
        if (!pad_partial(sp.profile, p, r, a)) break;
        // even partials: the integer ratios 2, 4, ...
        const int ri = (int)(r + 0.5f);
        if (ri >= 2 && (ri & 1) == 0 && r - (float)ri < 1e-3f && (float)ri - r < 1e-3f) a *= even;
        a *= pad_pow(r, -tilt);
        const float rs = pad_pow(r, 1.0f + st);  // stretched ratio
        const float f = rs * f0;
        if (f >= lim_hz) continue;  // stretched partials need not be in order
        if (fd > 0.0f) a *= 1.0f + 7.0f * fd * pad_gauss_oct(pad_log2f(f / fhz), 0.35f);
        if (sp.profile == PADP_CHOIR) {
            float v = 0.05f;
            for (int k = 0; k < 3; k++) v += kPadVowelG[k] * pad_gauss_oct(pad_log2f(f / kPadVowelF[k]), kPadVowelW[k]);
            a *= v;
        }
        const float pw = a * a;
        if (!(pw > 0.0f)) continue;
        // the band: exp(-((f' - f) / b)^2), b = half the bandwidth in Hz
        const float b = 0.5f * bw * f0 * pad_pow(rs, bws);
        const float c = f / kPadBinHz;
        float sg = b / kPadBinHz;
        if (sg > kPadMaxSigma) sg = kPadMaxSigma;
        int lo = (int)(c - 3.0f * sg) + 1, hi = (int)(c + 3.0f * sg);
        if (lo < 1) lo = 1;
        if (hi > lim) hi = lim;
        placed++;
        if (hi < lo) {  // narrower than a bin: all of it in the nearest one
            int k = (int)(c + 0.5f);
            if (k >= 1 && k <= lim) x[k].re += pw;
            continue;
        }
        if (sg < 2.0f) {  // a few bins: the sum directly
            float sum = 0.0f;
            for (int k = lo; k <= hi; k++) sum += pad_gauss_oct((float)k - c, sg);
            if (!(sum > 0.0f)) continue;
            const float g = pw / sum;
            for (int k = lo; k <= hi; k++) x[k].re += g * pad_gauss_oct((float)k - c, sg);
            continue;
        }
        // Wide: sum(w) = sg sqrt(pi) (for sg >= 2 the sampled sum differs
        // from the integral by under 1e-17, by Poisson summation). Along the
        // band w(k+1) = w(k) rho(k) with rho(k) = exp(-(2(k - c) + 1)/sg^2)
        // and rho(k+1) = rho(k) q, q = exp(-2/sg^2): products only, restarted
        // from fast_exp2 every 256 bins so rounding cannot drift.
        const float g = pw / (sg * 1.77245385f);
        const float is2 = 1.0f / (sg * sg);
        const float lq = -1.44269504f * 2.0f * is2;
        const float qq = fast_exp2(lq);
        for (int k0 = lo; k0 <= hi; k0 += 256) {
            const int k1 = k0 + 255 < hi ? k0 + 255 : hi;
            const float d = (float)k0 - c;
            float w = fast_exp2(-1.44269504f * d * d * is2);
            float rho = fast_exp2(-1.44269504f * (2.0f * d + 1.0f) * is2);
            for (int k = k0; k <= k1; k++) {
                x[k].re += g * w;
                w *= rho;
                rho *= qq;
            }
        }
    }
    return placed;
}

// Random phases: x[k] = sqrt(P_k) e^(i phi_k), phi_k uniform on the table's
// n angles (xorshift32 seeded by the spec's seed and the octave); bin 0 and
// the bins above the limit stay 0.
inline void pad_phases(const PadSpec &sp, int o, Cpx *x, const float *s) {
    uint32_t rng = (sp.seed + 1u) * 2654435761u ^ ((uint32_t)o + 1u) * 0x9E3779B9u;
    if (rng == 0) rng = 1;
    x[0].re = x[0].im = 0.0f;
    for (uint32_t k = 1; k < kPadM; k++) {
        const float p = x[k].re;
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        if (p > 0.0f) {
            const float mag = fast_sqrt(p);
            const Cpx w = pad_twiddle(s, kPadN, rng);
            x[k].re = mag * w.re;
            x[k].im = mag * w.im;
        } else {
            x[k].re = x[k].im = 0.0f;
        }
    }
}

// The transformed signal (x[j] = samples 2j, 2j+1) to 16 bits at RMS
// kPadRms, or less if the peak would pass 32000. Returns the scale used
// (0 for a silent table).
inline float pad_to_table(const Cpx *x, int16_t *t) {
    // sum of squares: float runs of 512 (relative rounding below 512 x 6e-8),
    // their sums in double (soft-float on the board: only 256 additions)
    double s2 = 0.0;
    float pk = 0.0f;
    for (uint32_t j0 = 0; j0 < kPadM; j0 += 512) {
        float run = 0.0f;
        for (uint32_t j = j0; j < j0 + 512; j++) {
            const float a = x[j].re, b = x[j].im;
            run += a * a + b * b;
            const float m = absf(a) > absf(b) ? absf(a) : absf(b);
            if (m > pk) pk = m;
        }
        s2 += (double)run;
    }
    float g = 0.0f;
    if (s2 > 0.0 && pk > 0.0f) {
        const float rms = fast_sqrt((float)(s2 / (double)kPadN));
        g = kPadRms * 32767.0f / rms;
        if (g * pk > 32000.0f) g = 32000.0f / pk;
    }
    for (uint32_t j = 0; j < kPadM; j++) {
        const float a = g * x[j].re, b = g * x[j].im;
        t[2 * j] = (int16_t)(a < 0.0f ? a - 0.5f : a + 0.5f);
        t[2 * j + 1] = (int16_t)(b < 0.0f ? b - 0.5f : b + 0.5f);
    }
    return g;
}

// One whole table: spectrum, phases, transform, 16 bits. x: kPadM complex
// values of work memory; s: pad_sin_table(s, kPadN). False if stop() asked
// to stop (t is then unchanged).
template <class Stop>
bool pad_build_table(const PadSpec &sp, int o, Cpx *x, const float *s, int16_t *t, Stop stop) {
    pad_spectrum(sp, o, x);
    pad_phases(sp, o, x, s);
    if (!pad_real_ifft(x, kPadN, s, kPadN, stop)) return false;
    pad_to_table(x, t);
    return true;
}

}  // namespace freak

#endif
