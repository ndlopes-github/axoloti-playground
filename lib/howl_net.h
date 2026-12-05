// howl_net.h: the "howl" patch's sound: a feedback network that sings by
// itself, as a mixing desk whose outputs are patched back into its inputs.
//
// Six channels (three notes, a pair each). Channel i, every sample:
//   x_i = its delay line read L_i samples back (linear interpolation),
//   -> a one-pole low-pass (DAMP) -> a band-pass (TPT state-variable filter,
//   unit gain and zero phase at its centre hz_i, Q from RESONANCE)
//   -> a saturator (SOFT, DIODE, FOLD, HARD) driven by DRIVE: z_i = S(d b_i),
//   f_i = z_i / d (so DRIVE changes the distortion, not the loop gain);
//   u_i = g_i f_i + sum_j M_ij f_j + e_i + in, written into the line.
// g_i is the channel's own loop gain (FEEDBACK x the key envelope x TILT x
// the pads; negative with FLIP), M the coupling between channels (zero
// diagonal; the MATRIX topology times LINK), e_i the excitation (a -80 dB
// noise floor, NOISE, the key kicks), in the audio input. The outputs z_i,
// panned, make the stereo out: a low-pass (CUTOFF), a DC blocker, and a
// limiter.
//
// Tuning. With LINK 0 a channel is a loop of exactly L_i samples (read
// before write in the same sample) through the damping low-pass, the
// band-pass and a memoryless saturator. The band-pass has zero phase at its
// centre (its prewarped g puts the digital centre exactly at hz_i), the
// saturator none, the linear interpolation a phase delay equal to its
// fraction to within 0.002 sample up to 4 kHz, and the low-pass a phase
// delay tau (computed per block, exactly: atan2(a sin w, 1 - a cos w)/w with
// a = 1 - c). So L_i = fs/hz_i - tau puts a loop resonance exactly at hz_i,
// where the band-pass passes most: the howl sits on the key (measured in the
// tests: within a few cents from C1 to C7). SKEW moves L_i off it on
// purpose (each channel its own way, up to 25 %), and the howl then hunts
// between the band-pass and the comb.
//
// FLIP (g_i < 0). An inverted loop of delay fs/h_i resonates at the odd
// multiples of h_i/2 (the loop phase there is pi, the inversion another
// pi); left on h_i, the band-pass passed h_i/2 by 1/sqrt(1 + 2.25 Q^2) <=
// 0.69 (Q >= 0.7), so no preset could howl flipped (2026-12-05: silence).
// Flipped, the band-pass sits on h_i/2 and the low-pass delay tau is taken
// there: L_i = fs/h_i - tau(h_i/2) makes the loop half a period of h_i/2
// exactly, with the band-pass at unit gain and zero phase. Loop gain: at
// h_i/2 it is |g_i| |D(h_i/2)| |I(h_i/2)| S'(0), against |g_i| |D(h_i)|
// |I(h_i)| S'(0) unflipped at h_i, where D (the damping one-pole) and I
// (the linear interpolation) have magnitudes decreasing with frequency:
// whatever |g_i| howls unflipped (LINK 0) howls flipped, an octave down;
// with SKEW the comb sits off the band-pass by the same relative amount
// in both cases. The comb's zeros are the multiples of h_i, so an odd
// saturator (SOFT, HARD, FOLD) feeds only the odd harmonics of h_i/2: the
// hollow octave. The band-pass moves in about 5 ms (bpr, a one-pole per
// block): coefficients only, nothing per sample.
//
// Bounds (proved here, checked by the tests):
//  - Every saturator is bounded: |S| <= 1.5 (SOFT c - 4/27 c^3 on c clamped
//    to +-1.5: <= 1; HARD: <= 1; DIODE: (soft(x + b) - soft(b)) / soft'(b)
//    <= 1.35 / 0.946 < 1.43; FOLD: the parabolic sine, <= 1.001). The clamps
//    work on the float's bits, which also maps a NaN to +-limit, so a NaN
//    cannot pass a saturator.
//  - |f_j| <= 1.5 (d >= 1), |g_i| <= 2, each row of M sums to at most 1.5 in
//    absolute value (the topologies are row-normalised, LINK <= 1.5), the
//    excitation is at most 1e-4 + 0.3 NOISE + 1 (the kicks) and the input
//    at most 2 x 2 (L + R): so every value written into a line is below
//    3 + 2.25 + 1.31 + 4 < 11, the delay contents stay below 11, and the
//    band-pass (a stable filter, finite l1 norm) keeps its output bounded
//    too. A strike adds at most Q <= 25 to a band-pass state, once per key.
//  - The output limiter clamps to +-1.5 and applies 0.5 (c - 4/27 c^3), so
//    |m| <= 0.5 goes into the output DC blocker y = m - m1 + R y1, whose
//    impulse response has l1 norm 1 + (1 - R) sum R^k = 2: the output is in
//    [-1, 1] whatever happens inside. The blocker comes after the limiter,
//    so it also removes the DC a limiter makes of an asymmetric (DIODE)
//    waveform.
//  - No stuck DC: the band-pass has a zero at z = 1 (numerator proportional
//    to 1 - z^-2), so a constant output would need an input growing without
//    bound (w[n] - w[n-2] constant), impossible for a bounded input. A
//    saturator's DC (DIODE) goes into the next line and is removed by the
//    next band-pass; it cannot circulate. The output has its own DC blocker.
//  - No dead state: the noise floor (-80 dB) restarts any loop whose gain
//    exceeds 1; a NaN or an infinity in a channel's state (impossible with
//    the bounds above, but cheap to rule out) is found by a per-block check
//    of the bits and that channel is cleared.
//  - Indices: every read and write index is masked with kHLen - 1, so no
//    setting can address outside a line. With hz in [20, 4000] Hz, SKEW
//    <= 25 % and WARP <= 20 %, the read distance stays in [7, 3600] < kHLen.
//
// The lines live in SDRAM (6 x 4096 floats = 96 KB, sdram_malloc in the
// object's init; a null pointer leaves the network silent). Header-only,
// C++11, no allocation; every type is a POD.
#ifndef HOWL_NET_H
#define HOWL_NET_H

#include <stdint.h>

#include "freak_dsp.h"

namespace freak {

const int kHCh = 6;                    // six: eight with the reverb was over the DSP budget (estimated from the .lst)
const int32_t kHLen = 4096;            // per channel, a power of two
const int32_t kHMask = kHLen - 1;
const float kHMinHz = 20.0f;           // loop pitch range (see the index bound above)
const float kHMaxHz = 4000.0f;
const float kHFloor = 1e-4f;           // -80 dB of noise in every loop, always
const float kHSkewMax = 0.25f;
const float kHWarpMax = 0.2f;          // of L, at |f| = 1.5
const float kHGainMax = 2.0f;
const float kHBreathHi = 0.25f;       // the breath's hysteresis, on the mean |z|
const float kHBreathLo = 0.04f;

enum { HSAT_SOFT, HSAT_DIODE, HSAT_FOLD, HSAT_HARD, NUM_HSAT };
static const char *const kHSatNames[NUM_HSAT] = {"SOFT", "DIODE", "FOLD", "HARD"};

// Each channel's own way off its pitch for SKEW, in [-1, 1].
static const float kHSkewDir[kHCh] = {0.37f, -0.61f, 0.83f, -0.29f, 0.55f, -0.91f};

// What the controller publishes, once per block.
struct HowlParams {
    float hz[kHCh];         // loop pitch (the band-pass centre; with FLIP the centre is hz / 2), clamped to [kHMinHz, kHMaxHz]
    float g[kHCh];          // own loop gain, [-2, 2] (negative: FLIP)
    float M[kHCh][kHCh];    // coupling, zero diagonal, rows sum to <= 1.5 in absolute value
    float skew;             // 0..1
    float glide;            // s, 99 % of a retuning
    float q;                // band-pass Q, 0.7..20
    float damp;             // 0..1: the loop low-pass from 20 kHz down to 80 Hz
    float drive;            // 1..10
    int sat;                // HSAT_*
    float shift_hz;         // the spiral: frequency shift in channel 0's loop, 0 = off
    float warp;             // 0..1: the next channel's signal moves this one's read point
    float noise;            // 0..1: noise into every loop
    float kick[kHCh];       // the key kicks' envelopes (noise bursts), 0..1
    float strike[kHCh];     // a key's strike: the band-pass rings at once at this level, 0..1
    uint32_t strikes;       // a change applies strike[] (once per new key)
    float input;            // audio input level into the loops, 0..2
    bool thru;              // the audio input also straight to the output
    float breathe;          // 0..1: loud output turns the loop gains down
    bool breathe_fast;
    float width;            // 0..1 stereo spread of the channels
    float cut_hz;           // output low-pass
    float level;            // output gain into the limiter
    uint32_t reset;         // a change clears every line and filter (Undo)
};
struct HowlBus { HowlParams P; };
static HowlBus g_hbus;  // one per patch (the patch is one translation unit)
inline HowlBus &hbus() { return g_hbus; }

// ---- small exact-enough helpers (block rate unless noted)
union HFU { float f; uint32_t u; };
// Symmetric clamp to +-lim on the bits: integer compare, no FPU status
// read; a NaN (all-ones exponent, nonzero mantissa) compares above any
// finite limit and comes out as +-lim. Per sample.
inline float h_clamp(float x, uint32_t limbits) {
    HFU a;
    a.f = x;
    uint32_t m = a.u & 0x7fffffffu;
    m = m > limbits ? limbits : m;
    a.u = (a.u & 0x80000000u) | m;
    return a.f;
}
inline uint32_t h_bits(float x) { HFU a; a.f = x; return a.u; }
inline bool h_finite(float x) { return (h_bits(x) & 0x7f800000u) != 0x7f800000u; }
const uint32_t kHLim15 = 0x3fc00000u;   // 1.5
const uint32_t kHLim10 = 0x3f800000u;   // 1.0
const uint32_t kHLim1000 = 0x447a0000u; // 1000

// atan(t), t >= 0: on [0, 1] the odd minimax polynomial of degree 9
// (error < 1.1e-5 rad), above 1 through pi/2 - atan(1/t).
inline float h_atan(float t) {
    const bool inv = t > 1.0f;
    if (inv) t = 1.0f / t;
    const float t2 = t * t;
    const float a = t * (0.9998660f + t2 * (-0.3302995f + t2 * (0.1801410f + t2 * (-0.0851330f + t2 * 0.0208351f))));
    return inv ? 1.57079633f - a : a;
}
// log2(x), x > 0 and normal: the exponent from the bits, ln of the mantissa
// m in [1, 2) by 2 atanh(s), s = (m - 1)/(m + 1) <= 1/3, to s^7 (error
// < 2 s^9 / 9 = 1.2e-5 in ln, 1.6e-5 in log2: 0.02 cent).
inline float h_log2(float x) {
    HFU a;
    a.f = x;
    const int32_t e = (int32_t)((a.u >> 23) & 0xff) - 127;
    a.u = (a.u & 0x007fffffu) | 0x3f800000u;
    const float s = (a.f - 1.0f) / (a.f + 1.0f), s2 = s * s;
    const float ln = 2.0f * s * (1.0f + s2 * (1.0f / 3 + s2 * (0.2f + s2 * (1.0f / 7))));
    return (float)e + 1.44269504f * ln;
}

// The saturators (per sample).
struct HSat { uint32_t lim; float b, k3, s0, norm; };
// SOFT, DIODE, HARD as one polynomial on a clamp: (c - k3 c^3 - s0) norm, c
// = clamp(x + b, lim). Slope 1 at x = 0 for all three.
inline HSat h_sat_poly(int type) {
    HSat s;
    if (type == HSAT_HARD) { s.lim = kHLim10; s.b = 0.0f; s.k3 = 0.0f; s.s0 = 0.0f; s.norm = 1.0f; return s; }
    s.lim = kHLim15;
    s.k3 = 4.0f / 27.0f;
    if (type == HSAT_DIODE) {
        s.b = 0.35f;                                   // the bias: the positive side clips first
        s.s0 = s.b - s.k3 * s.b * s.b * s.b;           // soft(b)
        s.norm = 1.0f / (1.0f - 3.0f * s.k3 * s.b * s.b);  // 1/soft'(b)
    } else {
        s.b = 0.0f; s.s0 = 0.0f; s.norm = 1.0f;
    }
    return s;
}
inline float h_poly(float x, const HSat &s) {
    const float c = h_clamp(x + s.b, s.lim);
    return (c - s.k3 * c * c * c - s.s0) * s.norm;
}
// FOLD: sin(x) for any x, a wavefolder (slope 0.987 at 0, folds back past
// pi/2). x is first clamped to +-1000 (also NaN), then reduced to about
// [-pi, pi] by subtracting 2 pi n, n the nearest integer to x/2pi, found as
// the truncation of x/2pi + 512.5 (positive for |x| <= 1000, so truncation
// is a floor) minus 512, all integer after one conversion. Only the choice
// of n carries the offset's rounding (near half-integers, theta may land
// 4e-4 past +-pi, where the parabola still follows the sine); theta itself
// is x minus an exact multiple, so small signals keep their full precision.
// Then the parabolic sine with one refinement (error < 0.0015, |y| <= 1.0001).
inline float h_fold(float x) {
    x = h_clamp(x, kHLim1000);
    const int32_t n = (int32_t)(x * 0.159154943f + 512.5f) - 512;
    const float th = x - 6.28318531f * (float)n;
    const float y = 1.27323954f * th - 0.405284735f * th * __builtin_fabsf(th);  // VABS (absf is a compare)
    return 0.225f * (y * __builtin_fabsf(y) - y) + y;
}

// The 90-degree pair for the spiral (Olli Niemitalo's IIR Hilbert pair:
// two chains of four allpass sections y = a^2 (x + y[n-2]) - x[n-2], the
// first chain one sample late; q leads i by 90 degrees, so i cos + q sin
// shifts up). The tests measure the phase difference and the shifted
// spectrum (image rejection).
static const float kHHilA[4] = {0.6923878f, 0.9360654322959f, 0.9882295226860f, 0.9987488452737f};
static const float kHHilB[4] = {0.4021921162426f, 0.8561710882420f, 0.9722909545651f, 0.9952884791278f};
// Each section uses only x[n-2] and y[n-2], so even and odd samples never
// meet: one state pair per parity, no shifting (the same arithmetic as the
// textbook form, without the 32 moves a sample).
struct HHilbert {
    float xa[2][4], ya[2][4], xb[2][4], yb[2][4];  // [parity][section]: x[n-2], y[n-2]
    float a2[4], b2[4];
    float da;  // chain A's one-sample delay
    int par;
    void init() {
        for (int s = 0; s < 4; s++) {
            a2[s] = kHHilA[s] * kHHilA[s];
            b2[s] = kHHilB[s] * kHHilB[s];
            for (int p = 0; p < 2; p++) xa[p][s] = ya[p][s] = xb[p][s] = yb[p][s] = 0.0f;
        }
        da = 0.0f;
        par = 0;
    }
    // in -> (i, q), q 90 degrees ahead of i over most of the band
    void process(float in, float &i, float &q) {
        float *const pxa = xa[par], *const pya = ya[par], *const pxb = xb[par], *const pyb = yb[par];
        par ^= 1;
        float a = in, b = in;
        for (int s = 0; s < 4; s++) {
            const float ya_ = a2[s] * (a + pya[s]) - pxa[s];
            pxa[s] = a; pya[s] = ya_; a = ya_;
            const float yb_ = b2[s] * (b + pyb[s]) - pxb[s];
            pxb[s] = b; pyb[s] = yb_; b = yb_;
        }
        i = da;
        da = a;
        q = b;
    }
    bool finite() const {
        for (int p = 0; p < 2; p++)
            for (int s = 0; s < 4; s++)
                if (!h_finite(ya[p][s]) || !h_finite(yb[p][s]) || !h_finite(xa[p][s]) || !h_finite(xb[p][s])) return false;
        return h_finite(da);
    }
};

// Each pair spread apart (WIDTH 1): L gets 1 - pan, R 1 + pan.
static const float kHPan[kHCh] = {-1.0f, 1.0f, -0.6f, 0.6f, -0.25f, 0.25f};
// Ramps for one block of the sample loop (start value, step per sample).
struct HRamp { float lvl, dlvl, wd, dwd, dq, ddq, idrv; };  // dq: drive x 1/Q, the band-pass's normalisation folded in

struct HowlNet {
    float *buf;                 // kHCh * kHLen floats; null: silent
    int32_t w;                  // write index, shared by the lines
    float pc[kHCh];             // smoothed pitch, log2 Hz
    float L[kHCh];              // delay in samples at the end of the last block
    float ic1[kHCh], ic2[kHCh]; // band-pass states
    float dmp[kHCh];            // damping low-pass states
    float f[kHCh + 1];          // the feedback signals of the last sample; f[kHCh] = f[0] (warp reads i + 1)
    float gcur[kHCh];           // own loop gain at the end of the last block (ramped)
    float Mcur[kHCh][kHCh];     // coupling, smoothed per block
    float kcur[kHCh];           // excitation levels at the end of the last block
    HHilbert hil;
    float phr, phi;             // the spiral's phasor
    float mix;                  // spiral mix, ramped
    float lp1[2], lp2[2];       // output low-pass (TPT SVF) states, L and R
    float dcx[2], dcy[2];       // output DC blocker
    float env;                  // the breathing detector
    float duck;                 // the loop gain factor from it, at the end of the last block
    bool choked;                // the breath: cut since env passed kHBreathHi, until below kHBreathLo
    uint32_t strikes_seen;
    uint32_t rng;
    uint32_t reset_seen;
    int clearing;               // lines still to clear after a reset (one per block)
    bool primed;
    uint32_t nan_fixes;         // channels cleared by the finite check (the tests read it)
    // Click guards (2026-12-05; tests/test_howl.cpp test_clicks): what a preset,
    // a knob or a key changed at once now moves smoothly. Targets are smoothed
    // per block (one pole, about 1.7 ms) and ramped per sample in the loop.
    float lvl_s, wd_s, drv_s, q_s, lcut_s;  // smoothed targets: level, width, drive, Q, log2 cutoff
    float lvl_c, wd_c, drv_c, idrv_c, kq_c; // the loop's values at the end of the last block
    bool sm_primed;
    int sat_cur;                // the saturator in use: a switch waits until the output dipped to 0
    float dip;                  // the output's gain for that: 0 in 2 ms, the switch, 1 in 2 ms
    uint16_t skn[kHCh];         // a key's strike: samples still to add to the low-pass state
    float skd[kHCh];            // the amount added per sample
    float bpr[kHCh];            // band-pass centre / loop pitch: 1, or 1/2 with FLIP (smoothed, about 5 ms)
    float bpt[kHCh];            // its target: from the sign of the loop gain (a zero gain keeps it)

    void clear_states() {
        for (int i = 0; i < kHCh; i++) {
            ic1[i] = ic2[i] = dmp[i] = f[i] = f[kHCh] = 0.0f;
            gcur[i] = 0.0f;
            kcur[i] = 0.0f;
            for (int j = 0; j < kHCh; j++) Mcur[i][j] = 0.0f;
        }
        hil.init();
        phr = 1.0f; phi = 0.0f; mix = 0.0f;
        for (int s = 0; s < 2; s++) lp1[s] = lp2[s] = dcx[s] = dcy[s] = 0.0f;
        env = 0.0f;
        duck = 1.0f;
        choked = false;
        for (int i = 0; i < kHCh; i++) { skn[i] = 0; skd[i] = 0.0f; bpr[i] = bpt[i] = 1.0f; }
        dip = 1.0f;
        sm_primed = false;
    }
    void init(float *mem) {
        buf = mem;
        w = 0;
        if (buf)
            for (int32_t k = 0; k < kHCh * kHLen; k++) buf[k] = 0.0f;
        for (int i = 0; i < kHCh; i++) { pc[i] = 7.0f; L[i] = 48000.0f / 128.0f; }
        clear_states();
        rng = 0x9E3779B9u;
        reset_seen = 0;
        strikes_seen = 0;
        clearing = 0;
        primed = false;
        nan_fixes = 0;
        sat_cur = HSAT_SOFT;
    }

    uint32_t xorshift() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng;
    }

    // One block: kBlock samples of stereo out. in: the audio input (L + R),
    // or null.
    // The block-rate part runs once per block: compiled for size (at -O3 its
    // unrolled per-channel set-up took 8 KB of SRAM1); the sample loop, core,
    // stays at -O3 and is not inlined.
    __attribute__((optimize("Os"))) void render(const HowlParams &P, const float *in, float *outl, float *outr) {
        if (P.reset != reset_seen) {
            reset_seen = P.reset;
            clear_states();
            clearing = buf ? kHCh : 0;
        }
        if (clearing > 0) {  // one line per block: the load stays flat
            clearing--;
            float *b = buf + clearing * kHLen;
            for (int32_t k = 0; k < kHLen; k++) b[k] = 0.0f;
            for (int n = 0; n < kBlock; n++) outl[n] = outr[n] = 0.0f;
            return;
        }
        if (!buf) {
            for (int n = 0; n < kBlock; n++) outl[n] = outr[n] = 0.0f;
            return;
        }
        // ---- block rate
        // a NaN or infinity anywhere in a channel: clear the channel
        for (int i = 0; i < kHCh; i++)
            if (!h_finite(ic1[i]) || !h_finite(ic2[i]) || !h_finite(dmp[i]) || !h_finite(f[i])) {
                ic1[i] = ic2[i] = dmp[i] = f[i] = 0.0f;
                nan_fixes++;
            }
        f[kHCh] = f[0];
        if (!hil.finite()) { hil.init(); nan_fixes++; }
        for (int s = 0; s < 2; s++)
            if (!h_finite(lp1[s]) || !h_finite(lp2[s]) || !h_finite(dcx[s]) || !h_finite(dcy[s])) {
                lp1[s] = lp2[s] = dcx[s] = dcy[s] = 0.0f;
                nan_fixes++;
            }
        const float fs = kSampleRate;
        // damping: a one-pole at 20 kHz 2^(-8 damp) (80 Hz at full)
        const float fd = 20000.0f * fast_exp2(-8.0f * clampf(P.damp, 0.0f, 1.0f));
        const float cd = one_minus_exp2_neg(2.0f * kPi * fd / fs * 1.44269504f);
        const float ad = 1.0f - cd;
        if (!sm_primed) {
            lvl_s = clampf(P.level, 0.0f, 4.0f); wd_s = clampf(P.width, 0.0f, 1.0f); drv_s = clampf(P.drive, 1.0f, 10.0f);
            q_s = clampf(P.q, 0.5f, 25.0f); lcut_s = h_log2(clampf(P.cut_hz, 20.0f, 20000.0f));
            lvl_c = lvl_s; wd_c = wd_s; drv_c = drv_s; idrv_c = 1.0f / drv_s; kq_c = 1.0f / q_s;
            sat_cur = P.sat;
            sm_primed = true;
        }
        const float ks = 0.45f;  // per block: a 1.7 ms time constant
        q_s += ks * (clampf(P.q, 0.5f, 25.0f) - q_s);
        const float q = q_s, kq = 1.0f / q;
        const float cg = primed ? one_pole_coef(clampf(P.glide, 0.005f, 10.0f), kControlRate, kLog2_100) : 1.0f;
        const float skew = kHSkewMax * clampf(P.skew, 0.0f, 1.0f);
        float a1[kHCh], a2[kHCh], a3[kHCh], Lend[kHCh], dL[kHCh], wk[kHCh];
        const float warp = kHWarpMax / 1.5f * clampf(P.warp, 0.0f, 1.0f);
        for (int i = 0; i < kHCh; i++) {
            const float hz = clampf(P.hz[i], kHMinHz, kHMaxHz);
            pc[i] += cg * (h_log2(hz) - pc[i]);
            const float h = fast_exp2(pc[i]);
            // FLIP (a negative loop gain): the loop's resonances move to the
            // odd multiples of h/2, so the band-pass moves to h/2 (in about
            // 5 ms, a switch must not click; a zero gain keeps the last place)
            const float gi = P.g[i];
            bpt[i] = gi < 0.0f ? 0.5f : (gi > 0.0f ? 1.0f : bpt[i]);
            bpr[i] = primed ? bpr[i] + 0.07f * (bpt[i] - bpr[i]) : bpt[i];
            const float hb = h * bpr[i];  // the band-pass centre
            const float g = fast_tan_pi(hb / fs);
            a1[i] = 1.0f / (1.0f + g * (g + kq));
            a2[i] = g * a1[i];
            a3[i] = g * a2[i];
            // the damping's phase delay at the band-pass centre: the loop
            // (delay + damping) is a period of h there, half a period of h/2
            const float om = 2.0f * kPi * hb / fs;
            const float tau = ad > 0.0f ? h_atan(ad * fast_sin(om) / (1.0f - ad * fast_sin(0.5f * kPi - om))) / om : 0.0f;
            const float Lt = fs / h * (1.0f + skew * kHSkewDir[i]) - tau;
            if (!primed) L[i] = Lt;
            Lend[i] = Lt;
            dL[i] = (Lt - L[i]) * (1.0f / kBlock);
            wk[i] = warp * Lt;
        }
        primed = true;
        // a key's strike: the band-pass state gets the strike times Q, so its
        // output (ic1 / Q, near the centre) rings at once at the strike's level
        // The amount goes into the LOW-PASS state over a quarter period of the
        // channel's pitch (2 to 96 samples), not into the band-pass state at once:
        // the band-pass output then starts from its value and rises, where a jump
        // of the band-pass state stepped the output by the strike's level (a click
        // at every key, 2026-12-05). In free oscillation the two states carry the
        // same amplitude, so the ring is as loud; spreading the push over n
        // samples excites the resonance by fac = sin(pi h n/fs) / (n sin(pi h/fs))
        // (0.90 at a quarter period), which the amount is divided by.
        if (P.strikes != strikes_seen) {
            strikes_seen = P.strikes;
            for (int i = 0; i < kHCh; i++) {
                const float amt = clampf(P.strike[i], 0.0f, 1.0f) * q;
                if (amt <= 0.0f) continue;
                const float h = fast_exp2(pc[i]) * bpr[i];  // where the band-pass rings
                int n = (int)(0.25f * fs / h);
                n = n < 2 ? 2 : n > 96 ? 96 : n;
                const float x1 = kPi * h / fs;
                const float fac = fast_sin(x1 * (float)n) / ((float)n * fast_sin(x1));
                skn[i] = (uint16_t)n;
                skd[i] = amt / ((float)n * fac);
            }
        }
        // applied here, a block's share at a time (a staircase of at most six
        // steps; each moves the band-pass output by about g s / 6), so the
        // sample loop stays as it was
        for (int i = 0; i < kHCh; i++)
            if (skn[i]) {
                const int k = skn[i] < kBlock ? skn[i] : kBlock;
                ic2[i] += skd[i] * (float)k;
                skn[i] = (uint16_t)(skn[i] - k);
            }
        // breathing: a hysteresis on the outputs' level. Above kHBreathHi the
        // loop gains are cut to 1 - 0.75 BREATHE (in 30 ms), until the level
        // falls below kHBreathLo; then they open again (in 1.5 s, or 0.3 s
        // FAST). The howl swells, chokes, swells: the network breathes.
        const float br = clampf(P.breathe, 0.0f, 1.0f);
        if (env > kHBreathHi) choked = true;
        if (env < kHBreathLo) choked = false;
        const float dtarget = choked ? 1.0f - 0.75f * br : 1.0f;
        const float dc = choked ? one_pole_coef(0.03f, kControlRate, kLog2_100)
                                : one_pole_coef(P.breathe_fast ? 0.3f : 1.5f, kControlRate, kLog2_100);
        const float duck_new = duck + dc * (dtarget - duck);
        const float dduck = (duck_new - duck) * (1.0f / kBlock);
        float gend[kHCh], dg[kHCh], kend[kHCh], dk[kHCh];
        for (int i = 0; i < kHCh; i++) {
            gend[i] = clampf(P.g[i], -kHGainMax, kHGainMax);
            dg[i] = (gend[i] - gcur[i]) * (1.0f / kBlock);
            kend[i] = kHFloor + clampf(P.noise, 0.0f, 1.0f) * 0.3f + clampf(P.kick[i], 0.0f, 1.0f);
            if (kend[i] > kcur[i]) kend[i] = kcur[i] + 0.35f * (kend[i] - kcur[i]);  // a kick's noise rises in about 1 ms, not in one block
            dk[i] = (kend[i] - kcur[i]) * (1.0f / kBlock);
        }
        // coupling: one-pole per block (about 5 ms), so a jump of the topology does not click
        float mmax = 0.0f;
        for (int i = 0; i < kHCh; i++)
            for (int j = 0; j < kHCh; j++) {
                Mcur[i][j] += 0.07f * (P.M[i][j] - Mcur[i][j]);
                const float a = __builtin_fabsf(Mcur[i][j]);
                mmax = a > mmax ? a : mmax;
            }
        const bool link = mmax > 1e-6f;  // LINK 0: the sample loop skips the matrix
        // the spiral
        const float sh = clampf(P.shift_hz, -500.0f, 500.0f);
        const float mix_new = (sh > 0.01f || sh < -0.01f) ? 1.0f : 0.0f;
        const float dmix = (mix_new - mix) * (1.0f / kBlock);
        const bool spiral = mix_new > 0.0f || mix > 0.0f;  // off: the Hilbert pair is skipped
        if (spiral && mix <= 0.0f) hil.init();          // and starts clean when it comes back
        const float dph = 2.0f * kPi * sh / fs;
        const float rc = fast_sin(0.5f * kPi - dph), rs = fast_sin(dph);
        {   // renormalise the phasor (one Newton step of 1/sqrt)
            const float m2 = phr * phr + phi * phi;
            const float k = 1.5f - 0.5f * m2;
            phr *= k; phi *= k;
        }
        // output: stereo gains, the low-pass, the DC blocker
        wd_s += ks * (clampf(P.width, 0.0f, 1.0f) - wd_s);
        lcut_s += ks * (h_log2(clampf(P.cut_hz, 20.0f, 20000.0f)) - lcut_s);
        const float gc = fast_tan_pi(fast_exp2(lcut_s) / fs);
        const float c1 = 1.0f / (1.0f + gc * (gc + 1.41421356f)), c2 = gc * c1, c3 = gc * c2;
        const float rdc = 0.99869f;  // 10 Hz
        const float inl = clampf(P.input, 0.0f, 2.0f);
        const float thru = P.thru ? 1.0f : 0.0f;
        drv_s += ks * (clampf(P.drive, 1.0f, 10.0f) - drv_s);
        lvl_s += ks * (clampf(P.level, 0.0f, 4.0f) - lvl_s);
        // a saturator switch: the output dips to 0 (6 blocks, 2 ms), the
        // saturator changes, the output comes back (2 ms)
        const int sat_now = sat_cur;
        float dip_new = dip;
        if (P.sat != sat_cur) {
            dip_new = dip - 1.0f / 6.0f;
            if (dip_new <= 0.0f) { dip_new = 0.0f; sat_cur = P.sat; }  // from the next block
        } else if (dip < 1.0f) {
            dip_new = dip + 1.0f / 6.0f;
            if (dip_new > 1.0f) dip_new = 1.0f;
        }
        dip = dip_new;
        const float kI = 1.0f / kBlock;
        HRamp rp;
        rp.lvl = lvl_c; rp.dlvl = (lvl_s * dip_new - lvl_c) * kI;
        rp.wd = wd_c; rp.dwd = (wd_s - wd_c) * kI;
        rp.dq = drv_c * kq_c; rp.ddq = (drv_s * kq - drv_c * kq_c) * kI;
        rp.idrv = 1.0f / drv_s;  // inside the loops only (the band-pass smooths a block's step): no ramp
        lvl_c = lvl_s * dip_new; wd_c = wd_s; drv_c = drv_s; idrv_c = 1.0f / drv_s; kq_c = kq;
        const HSat sat = h_sat_poly(sat_now);
        const bool fold = sat_now == HSAT_FOLD;
        float pk = 0.0f;
        static const float kZero[kBlock] = {0};
        if (!in) in = kZero;
        if (fold)
            core<true>(sat, rp, a1, a2, a3, cd, dL, wk, dg, dk, dduck, dmix, spiral, link, rc, rs, inl, thru, in, c1, c2, c3, rdc, outl, outr, pk);
        else
            core<false>(sat, rp, a1, a2, a3, cd, dL, wk, dg, dk, dduck, dmix, spiral, link, rc, rs, inl, thru, in, c1, c2, c3, rdc, outl, outr, pk);
        for (int i = 0; i < kHCh; i++) { L[i] = Lend[i]; gcur[i] = gend[i]; kcur[i] = kend[i]; }
        duck = duck_new;
        mix = mix_new;
        // the detector: the mean |z| over the block and the channels, one pole
        // (20 ms)
        pk *= 1.0f / (kBlock * kHCh);
        env += one_pole_coef(0.02f, kControlRate, kLog2_100) * (pk - env);
    }

    // The sample loop. Hot state lives in locals where it fits; the
    // per-channel arrays are read and written once per sample.
    template <bool FOLD> __attribute__((noinline))
    void core(const HSat &sat, const HRamp &rp, const float *a1, const float *a2, const float *a3,
              float cd, const float *dL, const float *wk, const float *dg, const float *dk, float dduck, float dmix,
              bool spiral, bool link, float rc, float rs, float inl, float thru, const float *in,
              float c1, float c2, float c3, float rdc, float *outl, float *outr, float &pk) {
        // the ramps in locals (rp could alias the stores below for all the compiler knows)
        float lv = rp.lvl, wd = rp.wd, dq = rp.dq;
        const float dlv = rp.dlvl, dwd = rp.dwd, ddq = rp.ddq, idrive = rp.idrv;
        float Lc[kHCh], gc[kHCh], kc[kHCh];
        for (int i = 0; i < kHCh; i++) { Lc[i] = L[i]; gc[i] = gcur[i]; kc[i] = kcur[i]; }
        float dk_ = duck, mx = mix, pr = phr, pi = phi;
        float l1 = lp1[0], l2 = lp2[0], r1 = lp1[1], r2 = lp2[1];
        float xl = dcx[0], yl = dcy[0], xr = dcx[1], yr = dcy[1];
        int32_t wi = w;
        float *const B = buf;
        for (int n = 0; n < kBlock; n++) {
            dk_ += dduck;
            lv += dlv; wd += dwd; dq += ddq;
            mx += dmix;
            const float x0 = in[n] * inl;
            // two draws per sample give every channel its own noise (a byte each):
            // shared or mirrored noise lets channels on one pitch cancel exactly
            const uint32_t nw1 = xorshift(), nw2 = xorshift();
            float fn[kHCh];
            float sm = 0.0f, sd = 0.0f, ab = 0.0f;
            for (int i = 0; i < kHCh; i++) {
                Lc[i] += dL[i];
                const float Lr = Lc[i] + wk[i] * f[i + 1];  // WARP: the next channel moves the read point
                const int32_t li = (int32_t)Lr;
                const float fr = Lr - (float)li;
                const float *bi = B + i * kHLen;
                const int32_t i0 = (wi - li) & kHMask, i1 = (i0 - 1) & kHMask;
                const float a = bi[i0];
                float x = a + fr * (bi[i1] - a);
                float d = dmp[i];
                d += cd * (x - d);
                dmp[i] = d;
                // band-pass (TPT SVF), unit gain at the centre
                const float s1 = ic1[i], s2 = ic2[i];
                const float v3 = d - s2;
                const float v1 = a1[i] * s1 + a2[i] * v3;
                const float v2 = s2 + a2[i] * s1 + a3[i] * v3;
                ic1[i] = 2.0f * v1 - s1;
                ic2[i] = 2.0f * v2 - s2;
                const float z = FOLD ? h_fold(dq * v1) : h_poly(dq * v1, sat);
                fn[i] = z * idrive;
                sm += z;
                sd += kHPan[i] * z;
                ab += __builtin_fabsf(z);
            }
            // the spiral: channel 0's feedback shifted in frequency
            if (spiral) {
                float hi_, hq_;
                hil.process(fn[0], hi_, hq_);
                const float npr = pr * rc - pi * rs, npi = pr * rs + pi * rc;
                pr = npr; pi = npi;
                const float shifted = h_clamp(hi_ * pr + hq_ * pi, kHLim15);  // q leads i: up for a shift > 0
                fn[0] += mx * (shifted - fn[0]);
            }
            // own gain, coupling (column by column, the sums in registers:
            // each feedback value is loaded once), excitation, input: into the lines
            float u[kHCh];
            for (int i = 0; i < kHCh; i++) {
                gc[i] += dg[i];
                kc[i] += dk[i];
                u[i] = gc[i] * dk_ * fn[i];
            }
            if (link) {
#pragma GCC unroll 6
                for (int j = 0; j < kHCh; j++) {
                    const float fj = fn[j];
#pragma GCC unroll 6
                    for (int i = 0; i < kHCh; i++) u[i] += Mcur[i][j] * fj;
                }
            }
            for (int i = 0; i < kHCh; i++) {
                const uint32_t rw = i < 4 ? nw1 : nw2;
                const float nz = (float)(int8_t)((rw >> (8 * (i & 3))) & 0xffu) * (1.0f / 128.0f);
                B[i * kHLen + wi] = u[i] + kc[i] * nz + x0;
            }
            for (int i = 0; i < kHCh; i++) f[i] = fn[i];
            f[kHCh] = fn[0];
            wi = (wi + 1) & kHMask;
            // the output: low-pass, DC blocker, limiter
            float sl = (2.0f / kHCh) * (sm - wd * sd) + thru * x0;
            float sr = (2.0f / kHCh) * (sm + wd * sd) + thru * x0;
            {
                const float v3 = sl - l2, v1 = c1 * l1 + c2 * v3, v2 = l2 + c2 * l1 + c3 * v3;
                l1 = 2.0f * v1 - l1; l2 = 2.0f * v2 - l2;
                const float c = h_clamp(lv * v2, kHLim15);
                const float m = 0.5f * (c - (4.0f / 27.0f) * c * c * c);  // the limiter: |m| <= 0.5
                const float h = m - xl + rdc * yl;                       // then the DC blocker
                xl = m; yl = h;
                outl[n] = h;
            }
            {
                const float v3 = sr - r2, v1 = c1 * r1 + c2 * v3, v2 = r2 + c2 * r1 + c3 * v3;
                r1 = 2.0f * v1 - r1; r2 = 2.0f * v2 - r2;
                const float c = h_clamp(lv * v2, kHLim15);
                const float m = 0.5f * (c - (4.0f / 27.0f) * c * c * c);  // the limiter: |m| <= 0.5
                const float h = m - xr + rdc * yr;                       // then the DC blocker
                xr = m; yr = h;
                outr[n] = h;
            }
            pk += ab;
        }
        w = wi;
        phr = pr; phi = pi;
        lp1[0] = l1; lp2[0] = l2; lp1[1] = r1; lp2[1] = r2;
        dcx[0] = xl; dcy[0] = yl; dcx[1] = xr; dcy[1] = yr;
    }
};

}  // namespace freak

#endif
