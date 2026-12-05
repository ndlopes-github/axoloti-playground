// prism_engine.h: the "prism" patch's sound engine: internal sources and the
// board's input, analysed by a short-time Fourier transform, reshaped bin by
// bin, resynthesised. Spectral sculpture.
//
// Sources (mono, summed): NOISE (white), DUST (single-sample clicks: random,
// RAIN; periodic, PULSE), SAWS (six voices of two band-limited saws or
// squares on the keys, each with its envelope), INPUT (the board's input,
// left + right). NOISE and DUST drone, or follow the keys' envelope (KEYED).
//
// The transform (prism_fft.h): N = 1024 points, hop H = 256 (a quarter),
// periodic Hann window before the transform and again after the inverse.
// Weighted overlap-add with H = N/4 is exact: sum_k w^2(t + kH) = 3/2 for
// every t, since w^2 = sin^4(pi t/N) = 3/8 - cos(2 phi)/2 + cos(4 phi)/8
// (phi = pi t/N) and over the four shifts (phi + k pi/4) the cosines of
// 2 phi + k pi/2 and of 4 phi + k pi sum to 0. A transform pair multiplies
// by N, so the output is scaled by 1 / (1.5 N): without changes the engine
// returns its input (to 18 kHz; 5.6e-5 of the peak, tested), delayed by
// kPLatency = N + H - 16 = 1264 samples (26.3 ms).
//
// The spectrum, per hop (bins 46.9 Hz apart; bins 1 .. 383 are processed,
// 0 .. 18 kHz, the rest is silent: a quarter of the work saved):
//  1. analysis, per input bin j: magnitude a, phase theta, and the true
//     frequency from the phase advance since the last hop,
//     omega = 2 pi j H/N + wrap(theta - theta_prev - 2 pi j H/N) (rad/hop);
//     FREEZE blends a toward the magnitudes captured at the freeze (and
//     takes their frequencies above half); BLUR smooths the magnitudes over
//     time (one pole); SUSTAIN holds peaks, falling by a set time.
//  2. synthesis, per output bin k: SHIFT and STRETCH warp the spectrum (the
//     output bin k reads the input at j = (k - shift)/stretch, magnitude
//     interpolated, frequency stretch * omega + shift); TUNE moves each
//     bin's frequency toward the nearest partial of the comb (the latched
//     keys' partials: lib/prism_ctl.h) and weights it by its distance,
//     g = 1 - tune + tune / (1 + (d/focus)^2); GATE keeps the bins near the
//     loudest (soft, within a range of 60 dB .. 3 dB); SCATTER drops bins at
//     random; then a spectral low-pass with a resonant peak at CUTOFF and a
//     TILT. The phase advances by the bin's frequency, plus SMEAR's random
//     step; without changes the phase relocks to the analysis phase (so the
//     engine is transparent).
//  3. a makeup gain restores what TUNE, GATE and SCATTER took away (the
//     ratio of the powers before and after them, 1 .. 8), applied to the
//     frame at the overlap-add.
//
// WIDTH (after the transform: one inverse per hop instead of two): three
// all-passes make a decorrelated copy d of the mono output; left = y + w d,
// right = y - w d, so their mean is y.
//
// Work. One hop is 16 ticks (blocks). The hop's work is a list of steps
// (the passes of the transforms, chunks of bins), each with a modelled
// cost; tick t (0..15) runs steps until the work done reaches (t+1)/16 of
// the total, and tick 15 runs the rest. So every step is done within its
// hop, and a tick does at most total/16 + the largest step (proof: the
// tick stops at the first step that reaches its share; the previous tick
// had reached its own). Tested on the model; the board's cycles are
// measured by objects/dev/prism_cycles.axo.
//
// Header-only, C++11, no allocation, no libm: every type is a POD. The
// input and output rings live in SDRAM on the board (the caller passes
// them); the rest is the object's (CCM).
#ifndef PRISM_ENGINE_H
#define PRISM_ENGINE_H

#include <stdint.h>

#include "freak_dsp.h"
#include "prism_fft.h"

namespace freak {

const int kPH = kPN / 4;                   // hop, samples
const int kPHopTicks = kPH / kBlock;       // 16
const float kPHopRate = kSampleRate / kPH;  // 187.5 Hz
const float kPBinHz = kSampleRate / kPN;   // 46.875 Hz
const int kPLatency = kPN + kPH - kBlock;   // 1264 samples
const int kPInLen = kPN;                    // input ring (a power of 2)
const int kPOutLen = 2048;                  // the output ring: >= N + H, a power of 2
const int kPTop = 384;                      // bins 1 .. 383 are processed (0 .. 18 kHz); above, silence
const int kPVoices = 6;
const int kPCombMax = 8;
const int kPPartials = 64;                  // per comb note, at most
const float kPMakeupMax = 8.0f;

enum { PCOMB_HARMONIC, PCOMB_ODD, PCOMB_OCTAVES, PCOMB_FIFTHS, PCOMB_BELL, PCOMB_STIFF, NUM_PCOMB };
static const char *const kPCombNames[NUM_PCOMB] = {"HARMONIC", "ODD", "OCTAVES", "FIFTHS", "BELL", "STIFF"};
enum { PDUST_RAIN, PDUST_PULSE, PDUST_KEYED, NUM_PDUST };
static const char *const kPDustNames[NUM_PDUST] = {"RAIN", "PULSE", "KEYED RAIN"};

// The ratio of partial i (i = 1, 2, ...) of a comb to its note.
inline float p_partial(int type, int i) {
    switch (type) {
    case PCOMB_ODD: return (float)(2 * i - 1);
    case PCOMB_OCTAVES: return (float)(1u << (i - 1 > 20 ? 20 : i - 1));
    case PCOMB_FIFTHS: {  // 1, 1.5, 2, 3, 4, 6, 8, 12 ...
        const int e = (i - 1) >> 1;
        const float p = (float)(1u << (e > 20 ? 20 : e));
        return (i & 1) ? p : 1.5f * p;
    }
    case PCOMB_BELL: {  // a free bar's modes, ((2i + 1)/3)^2: 1, 2.78, 5.44, 9 ...
        const float r = (float)(2 * i + 1) * (1.0f / 3.0f);
        return r * r;
    }
    case PCOMB_STIFF: {  // a stiff string, i sqrt(1 + B (i^2 - 1)), B = 0.004
        const float fi = (float)i;
        return fi * fast_sqrt(1.0f + 0.004f * (fi * fi - 1.0f));
    }
    default: return (float)i;
    }
}

// What the engine reads (the controller writes it once per block).
struct PrismParams {
    float a, d, s, r;            // envelope: s; level; s
    float noise, dust, saws, input;  // source levels
    bool noise_keyed, saw_square, input_dry;
    int dust_mode;
    float dust_hz, detune_ct, bend_st;
    // the spectrum
    float tune, focus;           // 0..1; bins
    float shift, stretch;        // bins; factor
    float cut, res, tilt;        // cutoff in bins; 0..1; exponent of (f / 1 kHz)
    float blur_c, sus_g;         // per-hop coefficient (1: none); per-hop factor (0: none)
    float smear, gate, width, scatter, freeze;  // 0..1
    uint32_t capture, clear;     // counters: a change captures the freeze / clears the memories
    int comb_type, comb_count;
    float comb_note[kPCombMax];  // MIDI notes (the map's partials)
    float comb_f0[kPCombMax];    // the partials' fundamentals now (bins, gliding, without bend)
    uint32_t comb_version;       // a change rebuilds the map
    float level;
};
struct PrismBus {
    PrismParams P;
    uint8_t note[kPVoices];
    bool gate[kPVoices];
    uint32_t trig[kPVoices];
    float vel[kPVoices];
};
static PrismBus g_prismbus;  // one per patch (the patch is one translation unit)
inline PrismBus &pbus() { return g_prismbus; }

// ---- small exact-enough math, without libm or divisions where it counts

// The loops decide on integers: on the M4 a float compare stalls on VMRS
// (raw's lesson). For floats a, b >= 0, a > b iff their bit patterns
// compare so as unsigned integers.
inline uint32_t p_bits(float x) { union { float f; uint32_t u; } v; v.f = x; return v.u; }
inline float p_float(uint32_t u) { union { float f; uint32_t u; } v; v.u = u; return v.f; }
inline float p_maxpos(float a, float b) { return p_bits(a) > p_bits(b) ? a : b; }  // a, b >= 0
// round to the nearest integer, for |k| < 1024, without a compare
inline int32_t p_round(float k) { return (int32_t)(k + 1024.5f) - 1024; }

// wrap to [-pi, pi] (|x| < 2048 pi)
inline float p_wrap(float x) {
    return x - (float)p_round(x * (1.0f / (2.0f * kPi))) * (2.0f * kPi);
}
// atan2(y, x): octant reduction, then |z| <= tan(pi/12) by
// atan z = pi/6 + atan((sqrt3 z - 1)/(z + sqrt3)), and the Taylor series to
// degree 11 (truncation |z|^13/13 < 3e-9). atan2(0, 0) = 0. The octant's
// tests are on the bit patterns.
inline float p_atan2(float y, float x) {
    const uint32_t bx = p_bits(x), by = p_bits(y), ux = bx & 0x7FFFFFFFu, uy = by & 0x7FFFFFFFu;
    const bool swap = uy > ux;
    const uint32_t umx = swap ? uy : ux, umn = swap ? ux : uy;
    if (umx == 0) return 0.0f;
    float z = p_float(umn) / p_float(umx), base = 0.0f;
    if (p_bits(z) > 0x3E8930A3u) {  // z > tan(pi/12) = 0.26794919
        z = (z * 1.73205081f - 1.0f) / (z + 1.73205081f);
        base = kPi / 6.0f;
    }
    const float z2 = z * z;
    float a = base + z * (1.0f + z2 * (-1.0f / 3 + z2 * (1.0f / 5 + z2 * (-1.0f / 7 + z2 * (1.0f / 9 + z2 * (-1.0f / 11))))));
    if (swap) a = 0.5f * kPi - a;
    if (bx >> 31) a = kPi - a;
    return (by >> 31) ? -a : a;
}
// cos and sin of x (|x| < 2048 pi): quadrant reduction to |r| <= pi/4,
// Taylor to degree 9 (sin) and 10 (cos): truncation below 3e-11.
inline void p_sincos(float x, float &c, float &s) {
    const int32_t q = p_round(x * (2.0f / kPi));
    const float r = x - (float)q * (0.5f * kPi), r2 = r * r;
    const float sn = r * (1.0f + r2 * (-1.0f / 6 + r2 * (1.0f / 120 + r2 * (-1.0f / 5040 + r2 * (1.0f / 362880)))));
    const float cs = 1.0f + r2 * (-0.5f + r2 * (1.0f / 24 + r2 * (-1.0f / 720 + r2 * (1.0f / 40320 + r2 * (-1.0f / 3628800)))));
    switch (q & 3) {
    case 0: c = cs; s = sn; break;
    case 1: c = -sn; s = cs; break;
    case 2: c = -cs; s = -sn; break;
    default: c = sn; s = -cs; break;
    }
}
// log2 x for x > 0: exponent plus a cubic in the mantissa (error < 1e-3
// octave: enough for TILT, a slope in dB per octave).
inline float p_log2(float x) {
    union { float f; uint32_t u; } v;
    v.f = x;
    const float e = (float)((int32_t)((v.u >> 23) & 255) - 127);
    v.u = (v.u & 0x007FFFFFu) | 0x3F800000u;
    const float m = v.f;
    return e - 1.7417939f + m * (2.8212026f + m * (-1.4699568f + m * (0.44717955f - m * 0.056570851f)));
}

// One random stream per kind of draw (aeolian's lesson): splitmix32.
struct PRng {
    uint32_t s;
    void seed(uint32_t x) { s = x; }
    uint32_t next() {
        uint32_t z = (s += 0x9E3779B9u);
        z = (z ^ (z >> 16)) * 0x85EBCA6Bu;
        z = (z ^ (z >> 13)) * 0xC2B2AE35u;
        return z ^ (z >> 16);
    }
    float uni() { return (float)(next() >> 8) * (1.0f / 16777216.0f); }        // [0, 1)
    float bi() { return (float)(next() >> 8) * (2.0f / 16777216.0f) - 1.0f; }  // [-1, 1)
};

// A band-limited saw from a 32-bit phase p with increment inc (iinc =
// 1/inc): 2t - 1 with t = p / 2^32, minus the 2-point PolyBLEP residual
// within one increment of the reset, decided on the integers (t < dt iff
// p < inc; t > 1 - dt iff 2^32 - p < inc).
inline float p_saw(uint32_t p, uint32_t inc, float iinc) {
    float s = (float)(int32_t)(p + 0x80000000u) * (1.0f / 2147483648.0f);
    if (p < inc) { const float x = (float)p * iinc; s -= x + x - x * x - 1.0f; }
    else if (0u - p < inc) { const float x = -(float)(0u - p) * iinc; s -= x * x + x + x + 1.0f; }
    return s;
}
// A band-limited square (+1 for t < 1/2, -1 after), the same 2-point
// PolyBLEP at its rise (t = 0, a step of +2) and its fall (t = 1/2, -2),
// decided on the integers: one call, about one saw's cost.
inline float p_square(uint32_t p, uint32_t inc, float iinc) {
    float s = p < 0x80000000u ? 1.0f : -1.0f;
    const uint32_t q = p - 0x80000000u;  // the phase from the fall
    if (p < inc) { const float x = 1.0f - (float)p * iinc; s -= x * x; }
    else if (0u - p < inc) { const float x = 1.0f - (float)(0u - p) * iinc; s += x * x; }
    if (q < inc) { const float x = 1.0f - (float)q * iinc; s += x * x; }
    else if (0u - q < inc) { const float x = 1.0f - (float)(0u - q) * iinc; s -= x * x; }
    return s;
}

// Steps of a hop.
enum { PS_CAPTURE, PS_FBITREV, PS_FSTAGE1, PS_FPASS, PS_FSPLIT, PS_ANA, PS_MAPCLEAR, PS_MAPSLOT, PS_SYN,
       PS_IMERGE, PS_IBITREV, PS_ISTAGE1, PS_IPASS, PS_OLA, PS_TILT, NUM_PS };
// Modelled costs, in cycles (estimates from the instruction counts; the
// board's are logged by objects/dev/prism_cycles.axo).
static const uint16_t kPStepCost[NUM_PS] = {
    7500,   // capture, half the frame: 512 window products, SDRAM reads
    3000,   // bit reversal
    3000,   // stage 1
    7700,   // a fused pass: 128 groups of 4
    6500,   // half of the split
    10500,  // analysis, 64 bins: a division pair and a square root each (about 160 cycles a bin)
    1200,   // map: clear
    6000,   // map: one comb note (up to 512 bins)
    9500,   // synthesis, 32 bins (about 300 cycles a bin, all on)
    6500,   // half of the merge
    3000, 3000, 7700,
    10000,  // overlap-add, half the frame (SDRAM read-modify-write)
    6000,   // the tilt's gains, 128 bins (on a change only)
};
const int kPAnaChunk = 64, kPSynChunk = 32;
const int kPMaxSteps = 80;

struct PStep { uint8_t kind, buf; uint16_t a, b; };

struct PVoice {
    uint32_t ph1, ph2;
    Env env;
    float amp, vel;
    uint32_t trig_seen;
};

struct PrismEngine {
    PrismFftTables T;
    PCpx A[kPM];                  // the frame: forward transform, spectrum, inverse
    float prev_ph[kPBins], syn_ph[kPBins], fz_mag[kPBins], fz_w[kPBins];
    float blur[kPBins], sus[kPBins], mag[kPBins], dv[kPBins], map_r[kPBins];  // dv, fz_w: the frequency's deviation from the bin centre, rad/hop
    uint8_t map_slot[kPBins];
    float map_d[kPBins];           // the distance to the bin's partial while the map is built
    float tilt_g[kPBins];          // TILT's gain per bin, rebuilt when it changes
    float tilt_seen;
    float map_f0[kPCombMax];       // the map's fundamentals (bins)
    int map_count;
    float *in_ring, *out_ring;     // SDRAM on the board (null: silent)
    // WIDTH: three all-passes make a decorrelated copy d of the mono output;
    // left = y + width d, right = y - width d (their mean is y)
    float ap1[113], ap2[241], ap3[397];
    int api1, api2, api3;
    uint32_t wpos, rpos, out_dest;
    int tick_in_hop;
    uint32_t hops;
    // the hop's plan
    PStep steps[kPMaxSteps];
    int nsteps, next;
    uint32_t total, done, max_tick_cost, last_tick_cost;
    PrismParams H;                 // the parameters, latched at the hop's start
    bool capture_now, frozen, clear_now, warp_id;
    uint32_t capture_seen, clear_seen, comb_seen;
    float peak, pin, pout, gain_frame, gain_prev, inv_thr, lock;
    // sources
    PVoice v[kPVoices];
    Env kenv;
    float kamp;
    PRng rng_noise, rng_dust, rng_bins, rng_smear;
    uint32_t dust_ph;
    bool any_gate;

    void init(float *inr, float *outr) {
        T.init();
        in_ring = inr; out_ring = outr;
        if (in_ring) for (int i = 0; i < kPInLen; i++) in_ring[i] = 0.0f;
        if (out_ring) for (int i = 0; i < kPOutLen; i++) out_ring[i] = 0.0f;
        for (int i = 0; i < kPM; i++) { A[i].re = A[i].im = 0.0f; }
        for (int i = 0; i < 113; i++) ap1[i] = 0.0f;
        for (int i = 0; i < 241; i++) ap2[i] = 0.0f;
        for (int i = 0; i < 397; i++) ap3[i] = 0.0f;
        api1 = api2 = api3 = 0;
        for (int k = 0; k < kPBins; k++) {
            prev_ph[k] = syn_ph[k] = fz_mag[k] = fz_w[k] = blur[k] = sus[k] = mag[k] = dv[k] = map_r[k] = 0.0f;
            map_slot[k] = 255;
            map_d[k] = 1e9f;
            tilt_g[k] = 1.0f;
        }
        tilt_seen = 0.0f;
        for (int c = 0; c < kPCombMax; c++) map_f0[c] = 0.0f;
        map_count = 0;
        wpos = rpos = out_dest = 0;
        tick_in_hop = 0;
        hops = 0;
        nsteps = next = 0;
        total = done = max_tick_cost = last_tick_cost = 0;
        capture_now = frozen = clear_now = false;
        warp_id = true;
        capture_seen = clear_seen = 0;
        comb_seen = 0xFFFFFFFFu;
        peak = pin = pout = 0.0f;
        gain_frame = gain_prev = 1.0f;
        inv_thr = 0.0f;
        lock = 0.0f;
        for (int i = 0; i < kPVoices; i++) {
            v[i].ph1 = (uint32_t)i * 0x3C6EF372u;
            v[i].ph2 = (uint32_t)i * 0x9E3779B9u;
            v[i].env.init();
            v[i].amp = v[i].vel = 0.0f;
            v[i].trig_seen = 0;
        }
        kenv.init();
        kamp = 0.0f;
        rng_noise.seed(0x1234567u);
        rng_dust.seed(0x89ABCDEu);
        rng_bins.seed(0x2468ACEu);
        rng_smear.seed(0x13579BDu);
        dust_ph = 0;
        any_gate = false;
        H = PrismParams();
        H.stretch = 1.0f;
        H.blur_c = 1.0f;
        H.level = 1.0f;
        H.cut = 1000.0f;
    }

    // ---- sources: one block into the input ring
    void sources(const PrismBus &Bs, const float *inl, const float *inr) {
        const PrismParams &P = Bs.P;
        float x[kBlock];
        for (int i = 0; i < kBlock; i++) x[i] = 0.0f;
        // the keys' envelope (KEYED sources), once per block, ramped
        any_gate = false;
        for (int i = 0; i < kPVoices; i++) any_gate = any_gate || Bs.gate[i];
        const float k0 = kamp;
        kamp = kenv.tick(any_gate, P.a, P.d, P.s, P.r, false);
        const float kstep = (kamp - k0) * (1.0f / kBlock);
        // noise
        const float nl = P.noise;
        if (nl > 0.0f) {
            float e = P.noise_keyed ? k0 : 1.0f;
            const float de = P.noise_keyed ? kstep : 0.0f;
            for (int i = 0; i < kBlock; i++) { e += de; x[i] += 0.5f * nl * e * rng_noise.bi(); }
        }
        // dust
        const float dl = P.dust;
        if (dl > 0.0f) {
            const bool keyed = P.dust_mode == PDUST_KEYED;
            float e = keyed ? k0 : 1.0f;
            const float de = keyed ? kstep : 0.0f;
            if (P.dust_mode == PDUST_PULSE) {
                const uint32_t inc = (uint32_t)(clampf(P.dust_hz, 0.1f, 1000.0f) * (4294967296.0f / kSampleRate));
                for (int i = 0; i < kBlock; i++) {
                    const uint32_t o = dust_ph;
                    dust_ph += inc;
                    if (dust_ph < o) x[i] += dl * (rng_dust.uni() < 0.5f ? 0.9f : -0.9f);
                }
            } else {
                const uint32_t p = (uint32_t)(clampf(P.dust_hz / kSampleRate, 0.0f, 0.5f) * 4294967296.0f);
                for (int i = 0; i < kBlock; i++) {
                    e += de;
                    if (rng_dust.next() < p) x[i] += dl * e * rng_dust.bi();
                }
            }
        }
        // saws (or squares)
        if (P.saws > 0.0f) {
            const float det = fast_exp2(P.detune_ct * (1.0f / 1200.0f));
            for (int vi = 0; vi < kPVoices; vi++) {
                PVoice &w = v[vi];
                if (Bs.trig[vi] != w.trig_seen) { w.trig_seen = Bs.trig[vi]; w.vel = Bs.vel[vi]; }
                const float a0 = w.amp;
                w.amp = w.env.tick(Bs.gate[vi], P.a, P.d, P.s, P.r, false);
                if (a0 <= 0.0f && w.amp <= 0.0f) continue;
                const float f = 440.0f * fast_exp2(((float)Bs.note[vi] + P.bend_st - 69.0f) * (1.0f / 12.0f));
                const float dt1 = clampf(f / kSampleRate, 0.0f, 0.45f), dt2 = clampf(dt1 * det, 0.0f, 0.45f);
                const uint32_t i1 = (uint32_t)(dt1 * 4294967296.0f), i2 = (uint32_t)(dt2 * 4294967296.0f);
                const float g = 0.22f * P.saws * (0.45f + 0.55f * w.vel);
                const float ii1 = 1.0f / (float)i1, ii2 = 1.0f / (float)i2;
                float a = a0;
                const float da = (w.amp - a0) * (1.0f / kBlock);
                uint32_t p1 = w.ph1, p2 = w.ph2;
                const bool sq = P.saw_square;
                for (int i = 0; i < kBlock; i++) {
                    a += da;
                    const float s1 = sq ? 0.7f * p_square(p1, i1, ii1) : p_saw(p1, i1, ii1);
                    const float s2 = sq ? 0.7f * p_square(p2, i2, ii2) : p_saw(p2, i2, ii2);
                    x[i] += g * a * (s1 + s2);
                    p1 += i1; p2 += i2;
                }
                w.ph1 = p1; w.ph2 = p2;
            }
        } else {
            for (int vi = 0; vi < kPVoices; vi++) {  // keep the envelopes moving
                PVoice &w = v[vi];
                if (Bs.trig[vi] != w.trig_seen) { w.trig_seen = Bs.trig[vi]; w.vel = Bs.vel[vi]; }
                w.amp = w.env.tick(Bs.gate[vi], P.a, P.d, P.s, P.r, false);
            }
        }
        // the input
        if (inl && inr && P.input > 0.0f)
            for (int i = 0; i < kBlock; i++) x[i] += 0.5f * P.input * (inl[i] + inr[i]);
        if (in_ring)
            for (int i = 0; i < kBlock; i++) in_ring[(wpos + (uint32_t)i) & (kPInLen - 1)] = x[i];
        wpos += kBlock;
    }

    // ---- the hop's plan
    void add(uint8_t kind, uint8_t buf = 0, uint16_t a = 0, uint16_t b = 0) {
        if (nsteps >= kPMaxSteps) return;
        PStep &s = steps[nsteps++];
        s.kind = kind; s.buf = buf; s.a = a; s.b = b;
        total += kPStepCost[kind];
    }
    void plan_inverse(uint8_t buf) {
        add(PS_IMERGE, buf, 0, kPM / 4);
        add(PS_IMERGE, buf, kPM / 4, kPM / 2 + 1);
        add(PS_IBITREV, buf);
        add(PS_ISTAGE1, buf);
        for (int p = 0; p < kPPasses; p++) add(PS_IPASS, buf, (uint16_t)kPPassH[p]);
        add(PS_OLA, buf, 0, kPM / 2);
        add(PS_OLA, buf, kPM / 2, kPM);
    }
    void start_hop(const PrismParams &P) {
        H = P;
        nsteps = next = 0;
        total = done = 0;
        capture_now = P.capture != capture_seen;
        capture_seen = P.capture;
        if (capture_now) frozen = true;
        clear_now = P.clear != clear_seen;
        clear_seen = P.clear;
        if (clear_now) frozen = false;
        if (!frozen) H.freeze = 0.0f;
        warp_id = H.shift == 0.0f && H.stretch == 1.0f;
        lock = warp_id ? 0.5f * (1.0f - H.tune) * (1.0f - H.smear) * (1.0f - H.freeze) : 0.0f;
        out_dest = rpos + kPH;
        add(PS_CAPTURE, 0, 0, kPM / 2);
        add(PS_CAPTURE, 0, kPM / 2, kPM);
        add(PS_FBITREV);
        add(PS_FSTAGE1);
        for (int p = 0; p < kPPasses; p++) add(PS_FPASS, 0, (uint16_t)kPPassH[p]);
        add(PS_FSPLIT, 0, 0, kPM / 4);
        add(PS_FSPLIT, 0, kPM / 4, kPM / 2 + 1);
        for (int j = 1; j < kPTop; j += kPAnaChunk) add(PS_ANA, 0, (uint16_t)j, (uint16_t)(j + kPAnaChunk < kPTop ? j + kPAnaChunk : kPTop));
        if (P.comb_version != comb_seen) {
            comb_seen = P.comb_version;
            add(PS_MAPCLEAR);
            map_count = P.comb_count < 0 ? 0 : (P.comb_count > kPCombMax ? kPCombMax : P.comb_count);
            for (int c = 0; c < map_count; c++) {
                map_f0[c] = 440.0f * fast_exp2((P.comb_note[c] - 69.0f) * (1.0f / 12.0f)) * (1.0f / kPBinHz);
                add(PS_MAPSLOT, 0, (uint16_t)c);
            }
        }
        if (P.tilt != tilt_seen) {  // the tilt's gains, before the synthesis
            tilt_seen = P.tilt;
            for (int k = 0; k < kPBins; k += 128) add(PS_TILT, 0, (uint16_t)k, (uint16_t)(k + 128 < kPBins ? k + 128 : kPBins));
        }
        for (int k = 1; k < kPTop; k += kPSynChunk) add(PS_SYN, 0, (uint16_t)k, (uint16_t)(k + kPSynChunk < kPTop ? k + kPSynChunk : kPTop));
        plan_inverse(0);
    }

    // ---- the steps
    void run(const PStep &s) {
        PCpx *X = A;
        switch (s.kind) {
        case PS_CAPTURE: step_capture(s.a, s.b); break;
        case PS_FBITREV: case PS_IBITREV: pf_bitrev(X, T.rev); break;
        case PS_FSTAGE1: case PS_ISTAGE1: pf_stage1(X); break;
        case PS_FPASS: pf_pass(X, s.a, -1, T.s); break;
        case PS_IPASS: pf_pass(X, s.a, +1, T.s); break;
        case PS_FSPLIT: pf_split(X, s.a, s.b, T); break;
        case PS_IMERGE: pf_merge(X, s.a, s.b, T); break;
        case PS_ANA: step_ana(s.a, s.b); break;
        case PS_MAPCLEAR: for (int k = 0; k < kPBins; k++) { map_slot[k] = 255; map_d[k] = 1e9f; } break;
        case PS_MAPSLOT: step_map(s.a); break;
        case PS_SYN: step_syn(s.a, s.b); break;
        case PS_OLA: step_ola(s.a, s.b); break;
        case PS_TILT: step_tilt(s.a, s.b); break;
        default: break;
        }
    }

    void step_capture(int j0, int j1) {
        const uint32_t w0 = wpos - kPN;
        if (j0 == 0) { peak = 0.0f; pin = pout = 0.0f; }
        if (!in_ring) { for (int j = j0; j < j1; j++) A[j].re = A[j].im = 0.0f; return; }
        for (int j = j0; j < j1; j++) {
            const int t = 2 * j;
            A[j].re = in_ring[(w0 + (uint32_t)t) & (kPInLen - 1)] * T.hann(t);
            A[j].im = in_ring[(w0 + (uint32_t)t + 1) & (kPInLen - 1)] * T.hann(t + 1);
        }
    }

    void step_ana(int j0, int j1) {
        const float F = H.freeze, cb = H.blur_c, sg = H.sus_g;
        const bool cap = capture_now, clr = clear_now, fz = F >= 0.5f;
        float pk = peak;
        for (int j = j0; j < j1; j++) {
            const float re = A[j].re, im = A[j].im;
            const float a = fast_sqrt(re * re + im * im);
            const float th = p_atan2(im, re);
            const float expct = (float)(j & 3) * (0.5f * kPi);  // 2 pi j H/N = j pi/2, mod 2 pi
            const float dw = p_wrap(th - prev_ph[j] - expct);   // the frequency: j + dw 2/pi bins
            prev_ph[j] = th;
            if (cap) { fz_mag[j] = a; fz_w[j] = dw; }
            const float af = a + F * (fz_mag[j] - a);
            const float b0 = clr ? af : blur[j];
            const float bl = b0 + cb * (af - b0);
            blur[j] = bl;
            const float s0 = clr ? 0.0f : sus[j] * sg;
            const float sv = p_maxpos(bl, s0);
            sus[j] = sv;
            mag[j] = sv;
            dv[j] = fz ? fz_w[j] : dw;
            pk = p_maxpos(sv, pk);
        }
        peak = pk;
    }

    // the comb's map: every bin gets the nearest partial of every comb note
    // (regions halfway between neighbouring partials; below half the first
    // partial a bin stays unmapped)
    void step_map(int c) {
        const float f0 = map_f0[c];
        if (f0 <= 0.0f) return;
        const int type = H.comb_type;
        float rp = 0.0f, r = p_partial(type, 1);
        for (int i = 1; i <= kPPartials; i++) {
            const float rn = p_partial(type, i + 1);
            const float f = r * f0;
            if (f > (float)(kPM - 1) + 0.5f) break;
            int k0 = (int)(0.5f * (rp + r) * f0 + 0.999f), k1 = (int)(0.5f * (r + rn) * f0);
            if (k0 < 1) k0 = 1;
            if (k1 > kPM - 1) k1 = kPM - 1;
            for (int k = k0; k <= k1; k++) {
                const float d = absf((float)k - f);
                if (p_bits(d) < p_bits(map_d[k])) { map_slot[k] = (uint8_t)c; map_r[k] = r; map_d[k] = d; }  // d >= 0: compare the bits
            }
            rp = r;
            r = rn;
        }
    }

    // the phase advance per hop of a frequency of fb bins, mod 2 pi, without
    // losing precision to the large multiple of 2 pi: (n mod 4 + frac) pi/2
    static float inc_of(float fb) {
        int32_t n = (int32_t)(fb + 4096.0f) - 4096;  // floor, for fb > -4096
        const float fr = fb - (float)n;
        return ((float)(n & 3) + fr) * (0.5f * kPi);
    }

    // TILT's gains: (f / 1 kHz)^tilt per bin
    void step_tilt(int k0, int k1) {
        const float t = H.tilt, lref = p_log2(1000.0f / kPBinHz);
        for (int k = k0; k < k1; k++) tilt_g[k] = k == 0 ? 0.0f : fast_exp2(t * (p_log2((float)k) - lref));
    }

    void step_syn(int k0, int k1) {
        const float tune = H.tune, isig = 1.0f / clampf(H.focus, 0.05f, 64.0f);
        const float sh = H.shift, st = H.stretch, ist = 1.0f / clampf(st, 0.1f, 10.0f);
        const float bendf = fast_exp2(H.bend_st * (1.0f / 12.0f));
        const float gate = H.gate, scat2 = 2.0f * H.scatter, smear = H.smear * kPi, lk = lock;
        const bool open = H.cut >= 1e5f;
        const float ifc = open ? 0.0f : 1.0f / clampf(H.cut, 0.05f, 1e5f), res4 = 4.0f * H.res;
        // the loop's decisions as integers (a float compare stalls on the M4: raw's lesson)
        const bool do_tune = tune > 0.0f, do_gate = gate > 0.0f, do_scat = scat2 > 0.0f, do_smear = smear > 0.0f;
        const bool do_lock = lk > 0.0f, do_tilt = H.tilt != 0.0f, do_eq = !open || res4 > 0.0f, wid = warp_id;
        if (k0 == 1) {  // the first chunk: the gate's threshold, DC and Nyquist off
            const float range_db = 60.0f - 57.0f * gate;  // 60 dB .. 3 dB below the loudest
            const float thr = peak * fast_exp2(-range_db * (3.32192809f / 20.0f));
            inv_thr = thr > 0.0f ? 2.0f / thr : 0.0f;
            A[0].re = A[0].im = 0.0f;
            for (int k = kPTop; k < kPM; k++) A[k].re = A[k].im = 0.0f;  // above 18 kHz: silence
        }
        const float itw = inv_thr;
        float pi_acc = pin, po_acc = pout;
        for (int k = k0; k < k1; k++) {
            // the warp: magnitude m, frequency fb (bins), phase advance inc
            float m = 0.0f, fb = (float)k, inc = (float)(k & 3) * (0.5f * kPi);
            if (wid) {
                m = mag[k];
                fb = (float)k + dv[k] * (2.0f / kPi);
                inc += dv[k];
            } else {
                const float j = ((float)k - sh) * ist;
                const int32_t ji = (int32_t)(j + 4096.0f) - 4096;  // floor
                if (ji >= 1 && ji < kPM - 1) {
                    const float fr = j - (float)ji;
                    m = mag[ji] + fr * (mag[ji + 1] - mag[ji]);
                    const int jn = (int32_t)(j + 0.5f);
                    fb = st * ((float)jn + dv[jn] * (2.0f / kPi)) + sh;
                    inc = inc_of(fb);
                }
            }
            pi_acc += m * m;
            // tune
            float g = 1.0f;
            if (do_tune) {
                const uint8_t sl = map_slot[k];
                if (sl != 255) {
                    const float tgt = map_r[k] * H.comb_f0[sl] * bendf;  // bins
                    const float d = (fb - tgt) * isig;
                    g = 1.0f - tune + tune / (1.0f + d * d);
                    fb += tune * (tgt - fb);
                    inc = inc_of(fb);
                } else {
                    g = 1.0f - tune;
                }
            }
            if (do_gate) {  // clamp(2 m / thr - 1, 0, 1) on the bits
                const float q = m * itw - 1.0f;
                const uint32_t b = p_bits(q);
                g *= (b >> 31) ? 0.0f : (b > 0x3F800000u ? 1.0f : q);
            }
            if (do_scat) {  // max(0, 1 - 2 scatter u)
                const float q = 1.0f - scat2 * rng_bins.uni();
                g *= (p_bits(q) >> 31) ? 0.0f : q;
            }
            const float mk = m * g;
            po_acc += mk * mk;
            // the low-pass with its resonant peak (one division), the tilt
            float eq = 1.0f;
            if (do_eq) {
                const float u = (float)k * ifc, u2 = u * u, du = u - 1.0f;
                const float db = 1.0f + 36.0f * du * du;
                eq = (db + res4) / (db * (1.0f + u2 * u2));
            }
            if (do_tilt) eq *= tilt_g[k];
            const float mo = mk * eq;
            if (p_bits(mo) == 0) { A[k].re = A[k].im = 0.0f; continue; }  // a silent bin: its phase can wait
            // the phase
            float ph = syn_ph[k] + inc;
            if (do_smear) ph += smear * rng_smear.bi();
            if (do_lock) ph += lk * p_wrap(prev_ph[k] - ph);
            ph = p_wrap(ph);
            syn_ph[k] = ph;
            float c, sn;
            p_sincos(ph, c, sn);
            A[k].re = mo * c; A[k].im = mo * sn;
        }
        pin = pi_acc;
        pout = po_acc;
        if (k1 >= kPTop) {  // the last chunk: the makeup gain for this frame
            float g = 1.0f;
            if (pi_acc > 1e-9f && po_acc > 0.0f) g = clampf(fast_sqrt(pi_acc / po_acc), 1.0f, kPMakeupMax);
            else if (pi_acc > 1e-9f) g = kPMakeupMax;
            gain_frame = 0.5f * (gain_prev + g);
            gain_prev = g;
        }
    }

    void step_ola(int j0, int j1) {
        float *o = out_ring;
        if (!o) return;
        const float sc = H.level * gain_frame * (1.0f / (1.5f * (float)kPN));
        const uint32_t d0 = out_dest;
        for (int j = j0; j < j1; j++) {
            const int t = 2 * j;
            o[(d0 + (uint32_t)t) & (kPOutLen - 1)] += A[j].re * T.hann(t) * sc;
            o[(d0 + (uint32_t)t + 1) & (kPOutLen - 1)] += A[j].im * T.hann(t + 1) * sc;
        }
    }

    // ---- one block: sources in, this tick's share of the hop, output out
    void render(const PrismBus &Bs, const float *inl, const float *inr, float *l, float *r) {
        sources(Bs, inl, inr);
        if (tick_in_hop == 0) start_hop(Bs.P);
        const uint32_t share = tick_in_hop == kPHopTicks - 1 ? 0xFFFFFFFFu
                             : (uint32_t)(((uint64_t)total * (uint32_t)(tick_in_hop + 1)) / kPHopTicks);
        uint32_t c = 0;
        while (next < nsteps && done < share) {
            run(steps[next]);
            const uint32_t k = kPStepCost[steps[next].kind];
            done += k;
            c += k;
            next++;
        }
        last_tick_cost = c;
        if (c > max_tick_cost) max_tick_cost = c;
        if (++tick_in_hop == kPHopTicks) { tick_in_hop = 0; hops++; }
        // read out; WIDTH's decorrelated copy (three Schroeder all-passes,
        // 2.4, 5.0 and 8.3 ms, g = 0.6: each has gain 1 at every frequency)
        const bool dry = Bs.P.input_dry && inl && inr;
        const float dg = 0.5f * Bs.P.input, wd = 0.7f * Bs.P.width;
        const bool wide = wd > 0.0f;
        for (int i = 0; i < kBlock; i++) {
            const uint32_t p = (rpos + (uint32_t)i) & (kPOutLen - 1);
            float y = 0.0f;
            if (out_ring) { y = out_ring[p]; out_ring[p] = 0.0f; }
            float yl = y, yr = y;
            if (wide) {
                float v = y, z;
                z = ap1[api1]; { const float u = v + 0.6f * z; ap1[api1] = u; v = z - 0.6f * u; } api1 = api1 + 1 == 113 ? 0 : api1 + 1;
                z = ap2[api2]; { const float u = v + 0.6f * z; ap2[api2] = u; v = z - 0.6f * u; } api2 = api2 + 1 == 241 ? 0 : api2 + 1;
                z = ap3[api3]; { const float u = v + 0.6f * z; ap3[api3] = u; v = z - 0.6f * u; } api3 = api3 + 1 == 397 ? 0 : api3 + 1;
                yl += wd * v;
                yr -= wd * v;
            }
            if (dry) { yl += dg * inl[i]; yr += dg * inr[i]; }
            l[i] = yl;
            r[i] = yr;
        }
        rpos += kBlock;
    }
};

}  // namespace freak

#endif
