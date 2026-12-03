// raw_voice.h: the "raw" patch's voice, a monosynth after the Korg MS-20.
//
// Signal path, as on the MS-20's panel: VCO1 (triangle, saw, pulse with
// width, noise) and VCO2 (saw, square, narrow pulse, ring) and a noise
// source into a mixer, a resonant high-pass and a resonant low-pass (both
// Korg-35s, below) and the VCA. DRIVE (an addition: the MS-20 has no such
// knob) sets how hard the mixer drives the filters' diodes. A
// modulation generator (MG: ramp down - triangle - ramp up, or sample and
// hold), EG1 (delay, attack, release) and EG2 (hold, attack, decay,
// sustain, release) modulate pitch and the two cutoffs; EG2 drives the VCA.
// One departure from the MS-20: EG1 has no decay (it stays up while the
// key is held), so on the panel's routing, EG1 -> pitch detunes held notes.
// Here the pitch starts pitch_eg1 off and reaches the note as EG1 rises:
// offset = pitch_eg1 (1 - EG1), a zap (from above) or a scoop (from below)
// whose length is EG1's attack, after EG1's delay.
// External input (2026-12-01, Nuno asked; the MS-20's external signal
// processor feeds its filters too): the board's audio input joins the mixer
// at INPUT, so it goes through both filters and the VCA, and the
// keys gate it. It arrives at 48 kHz and is upsampled to the voice's 96 kHz
// by linear interpolation (the two sub-samples are the midpoint of the last
// two input samples and the newest one: half a sample of delay). The
// interpolator's images lie above 24 kHz, attenuated by cos^2(pi f / 96 kHz)
// (-20 dB for a 10 kHz input, image at 38 kHz), and the half-band decimator
// removes them on the way down.
//
// Filters (2026-12-03). Both are the Korg-35 of the MS-20's first revision,
// after T. E. Stinchcombe, "A Study of the Korg MS10 & MS20 Filters" (2006;
// sections cited as "sec."). A Sallen-Key low-pass whose two resistors are
// transistors in the Korg-35 chip, R1 = R2/3 with C1 = 3 C2, so both
// sections have the cutoff w (sec. 2.2); behind it the gain stage (a JFET
// buffer and an op amp with gain 1 + 270k/4.7k, back-to-back 1N4148 diodes
// across the 270k) sits in the FORWARD path: the filter's output is that
// stage's output, and the PEAK pot feeds a fraction of it back through C1.
// Nodes: V2 (between R1 and R2, C1 to the feedback), V3 (on C2, into the
// gain stage); output y = phi(V3), phi the gain stage (normalised, below).
// The high-pass is the same circuit with R1's input grounded and the input
// on the far end of C2 (sec. 7). Linear model (phi(v) = v, K = k1 k2 the
// loop gain, S = s/w):
//   LPF  Y/X = 1 / (S^2 + (7/3 - K) S + 1)                 (sec. 2.2, eq. 8)
//   HPF  Y/X = (S^2 + (4/3) S) / (S^2 + (7/3 - K) S + 1)
// (the HPF derived here for R1 = R2/3, C1 = 3 C2, as eq. 8; sec. 7 has it
// for equal parts). So the high-pass falls at 6 dB/oct below w, not 12: the
// (4/3) S term wins (sec. 7). Q = 1/(7/3 - K); self-oscillation starts at
// K = 7/3. PEAK sets K in [0, kPeakMax], kPeakMax = 1.1 x 7/3 (the former
// model's margin; the component values in sec. 2.2 give 2.2 to 2.4 with a
// JFET gain of 1 to 1.1, close to the threshold either way: an assumption).
//
// Discretisation: trapezoidal (TPT), g = tan(pi fc/fs). With the capacitor
// voltages c1 = V2 - w, c2 = V3 - x_hp (w = K phi(V3), the fed-back voltage;
// x_lp, x_hp the inputs at R1 and at C2, one of them 0) and states s1, s2:
//   c1 = s1 + (g/3)(3 x_lp - 4 V2 + V3),    c2 = s2 + g (V2 - V3).
// Eliminating V2 leaves V3 affine in w:
//   V3 = A + B w,  A = (g (g x_lp + s1) + a (s2 + x_hp)) / D,  B = g / D,
//   a = 1 + 4g/3,  D = 1 + 7g/3 + g^2,
// so each sample solves r(V) = V - beta phi(V) - A = 0, beta = K B. Over all
// g > 0, B <= 3/13 (at g = 1), so beta <= 0.593; with 0 < phi' <= 1,
// r' >= 0.407: r is strictly increasing, and the root exists and is unique
// (proved). Then V2 = (g x_lp + (g/3) V3 + s1 + w) / a and s <- 2c - s.
//
// The gain stage (sec. 5, fig. 16 left). Input v (volts), output
// Vo = v + Vd, where the diode voltage Vd carries the 4.7k's current v/Rg
// through the 270k in parallel with the two diodes:
//   v / Rg = Vd / Rf + 2 Is sinh(Vd / (n VT)),
// with the 1N4148's SPICE values Is = 2.52 nA, n = 1.752, VT at 27 C. Small
// signals see the gain g0 = Vo'(0) = 56.8 (the diodes already take 3 %);
// from about 0.2 V out the diodes take over, and Vo then grows by
// n VT ln 10 = 0.10 V per decade of input, plus v itself (fig. 17).
// Normalised: u = g0 v / Vk, phi(u) = Vo / Vk, Vk = 0.2 V. Then
// phi'(0) = 1; the incremental gain has halved at u = 1.2 (phi = 1.0);
// phi(2) = 1.27, phi(4) = 1.57, phi(32) = 2.62. phi is odd and concave on
// u >= 0 (Vd is the inverse of a convex function), with 1/g0 <= phi' <= 1.
// With t = Vd / (n VT) it is explicit:
//   u = p t + q sinh t,  phi = u / g0 + r t,
//   p = g0 Rg n VT / (Rf Vk),  q = 2 g0 Rg Is / Vk,  r = n VT / Vk,
// so raw_diode_build (at init) solves for t at the nodes of a table:
// piecewise linear, 1024 segments of 1/32 on [0, 32], the last one
// extended beyond (phi(64) then 2.4 % high). Interpolation error < 1e-4
// (8.2e-5 measured against the exact curve; the tests compare the built
// table with it). The chords of a concave phi with phi'(0) = 1 keep
// 0 < phi' <= 1, and Newton on a piecewise-linear phi is exact as soon as
// it lands in the root's segment.
//
// Gain staging (an assumption, to tune by ear). The mixer gives +-0.5 per
// oscillator at full level; kRawStage = 2 normalised units per unit, so
// one oscillator at full reaches u = 1 (just into the knee: a sine loses
// 1 dB) and both at full u = 2 (4 dB): the MS-20 distorts when its mixer
// levels are up. DRIVE (0.5 .. 8) multiplies it. The HPF's normalised
// output is the LPF's input. In the Korg-35 the diodes act on every
// frequency (sec. 5, figs. 20-21): a loud passband is distorted, and it
// lowers the loop gain too, so a loud signal pushes the resonance down
// (it "starts at the zero crossings", sec. 8, myth 2). The output is
// y_lp / phi(kRawStage drive), folded into the VCA gain: a full-scale
// input comes out at about the same level at any DRIVE, as with the
// former drive stage.
//
// Not modelled: the transistors' own non-linearity (the signal changes
// their resistance, so the resonance is asymmetric, sec. 4: 1.7 vs 2 kHz
// ringing on the two half-waves in SPICE), and the top of the cutoff range,
// where the Korg-35's exponential converter (a tanh, sec. 3.2) flattens.
//
// Stability. With g and K fixed and the exact root, the filter is the
// bilinear transform of the linear filter with K' = K m_tail (m_tail =
// 0.025, the slope of the extended last segment: K' < 7/3, stable), driven
// by x and by K psi(V3), psi = phi - m_tail u, which is bounded (constant
// beyond u = 32): bounded input, bounded output (proved). With a modulated
// cutoff there is no proof; the tests sweep it with PEAK at the top and a
// full-scale input and check the bounds. The solve (K35::solve) takes two
// fixed-point steps from V = A, then kNewton = 2 Newton steps; its local
// error against a converged solve, measured over a swept naive saw at 1, 4
// and 16 times full scale with PEAK rising to the top: at most 3e-5 in V3,
// 6e-5 in the output.
// Cost on the board (patches/bench_raw, 2026-12-03): a filter sample 190
// cycles with its coefficients (the cubic model: 165 without them); the
// voice 23,982 cycles per block (22,606); DSP 72-80 % for the bench
// presets (70.5-79.5 % before). The table lookup is branch-free: with
// float compares and branches the filter took 258 cycles and the patch up
// to 90.5 %.
// (Before 2026-12-03: an unloaded 2-pole with a cubic clip in the feedback
// path, the 12 dB/oct high-pass of the usual descriptions, and a cubic
// drive stage before the filters. Stinchcombe places that structure in
// the later OTA filter, with its diodes in the feedback path.)
//
// Oversampling. The voice runs at 2 x 48 kHz: oscillators (PolyBLEP saw
// and pulse, PolyBLAMP triangle) and filters, where the diodes add
// harmonics. A linear-phase half-band FIR (Kaiser window, 55 taps) then
// decimates to 48 kHz. Its response is measured in the tests.
//
// Rates. The envelopes run per 48 kHz sample. Pitch and the two cutoffs are
// computed every kSub = 4 samples (12 kHz) and interpolated linearly in
// between (dt and g; a convex combination of positive g stays positive, and
// B <= 3/13 holds for every g > 0). Settings come from the bus once per
// block.
//
// Header-only, C++11, no libm, every struct a POD.
#ifndef RAW_VOICE_H
#define RAW_VOICE_H

#include <stdint.h>

#include "freak_dsp.h"

namespace freak {

const int kRawOver = 2;
static_assert(kRawOver == 2, "the input upsampler (RawVoice::render) assumes 2x");
const float kRawRate = kSampleRate * kRawOver;  // 96 kHz
const int kSub = 4;                            // samples per pitch/cutoff update
const int kNewton = 2;
const float kPeakMax = 1.1f * 7.0f / 3.0f;     // K; self-oscillation from 7/3
const float kRawMaxCut = 22000.0f;             // < 96 kHz / 4: tan's argument < pi/4 (raw_g, raw_G)
const float kRawStage = 2.0f;                  // normalised filter input per unit

enum { W1_TRI, W1_SAW, W1_PULSE, W1_NOISE, NUM_W1 };
enum { W2_SAW, W2_SQUARE, W2_PULSE, W2_RING, NUM_W2 };
const float kNarrowPulse = 0.15f;  // VCO2's narrow pulse width

// What the voice reads; published by raw_ctl.h.
struct RawBus {
    float note;          // MIDI note of the key that sounds (last-note priority)
    bool gate;
    uint32_t trig;       // counts (re)triggers of the envelopes
    float vel;           // 0..1
    float glide;         // s, 99 % of an interval
    float bend;          // semitones, both VCOs (wheel and pads)
    int wave1, wave2;    // W1_*, W2_*
    int oct1, oct2;      // octaves from 8': VCO1 -2..1 (32'..4'), VCO2 -1..2 (16'..2')
    float pw;            // VCO1 pulse width, 0.5 .. 0.05
    float pitch2;        // VCO2 detune, semitones
    float lvl1, lvl2, noise;  // mixer, 0..1
    float drive;         // 0.5 .. 8
    float hp_oct, lp_oct;     // cutoff = 20 Hz * 2^oct
    float hp_k, lp_k;         // feedback, 0 .. kPeakMax
    float hp_mg, lp_mg;       // octaves of MG
    float hp_eg, lp_eg;       // octaves of EG2
    float keytrack;           // 0..1 octave per octave around note 60, both filters
    float pitch_mg;           // semitones of MG
    float pitch_eg1;          // semitones: the pitch starts this far off and reaches
                              // the note as EG1 rises (offset = pitch_eg1 (1 - EG1))
    float mg_hz, mg_shape;    // shape: -1 ramp down, 0 triangle, +1 ramp up
    bool mg_sh;               // MG = sample and hold of noise, clocked at mg_hz
    float sh_lp;              // octaves of an extra S&H on the LPF (S&H pad)
    float e1_d, e1_a, e1_r;   // s
    float e2_h, e2_a, e2_d, e2_s, e2_r;  // s, s, s, level, s
    float velamp;             // 0..1: velocity -> VCA
    float level;              // output gain
    float input;              // external audio input into the mixer, 0 = off
};

// External input at INPUT 1: twice an oscillator at full level (the mixer
// takes 0.5 of each), so a quiet source still drives the filters.
const float kRawLvlInputMax = 1.0f;
// A silent block, for voices rendered without the external input.
static const float kRawSilence[kBlock] = {0.0f};

static RawBus g_rawbus;  // one per patch (see launchkey_ctl.h on g_bus)
inline RawBus &rawbus() { return g_rawbus; }

// PolyBLEP residual of a unit upward step at t = 0, t in samples from the
// step, nonzero on (-1, 1): (1+t)^2/2 before, -(1-t)^2/2 after. Adding
// h R(t) to a naive signal with a step of height h band-limits the step.
inline float blep_r(float t) {
    if (t < 0.0f) { const float u = 1.0f + t; return 0.5f * u * u; }
    const float u = 1.0f - t;
    return -0.5f * u * u;
}
// Its integral (PolyBLAMP): (1 - |t|)^3 / 6 on (-1, 1). Adding d R1(t) to a
// naive signal whose slope (per sample) jumps by d band-limits the corner.
inline float blamp_r(float t) {
    const float u = 1.0f - (t < 0.0f ? -t : t);
    return u * u * u * (1.0f / 6.0f);
}
// The corrections for an edge where the phase p in [0, 1) wraps: within one
// sample of it means p < dt (just after; t = p/dt) or p > 1 - dt (just
// before; t = (p - 1)/dt). The two cases are disjoint because dt <= 0.45
// (note_dt clamps it). An edge at phase e is an edge at 0 of the phase
// p - e (mod 1), see shift().
inline float blep0(float p, float dt, float idt) {
    if (p < dt) return blep_r(p * idt);
    if (p > 1.0f - dt) return blep_r((p - 1.0f) * idt);
    return 0.0f;
}
inline float blamp0(float p, float dt, float idt) {
    if (p < dt) return blamp_r(p * idt);
    if (p > 1.0f - dt) return blamp_r((p - 1.0f) * idt);
    return 0.0f;
}
inline float shift(float p, float e) {  // p - e mod 1, for p, e in [0, 1)
    const float q = p - e;
    return q < 0.0f ? q + 1.0f : q;
}
// Band-limited saw 2p - 1 (falls by 2 at p = 0).
inline float raw_saw(float p, float dt, float idt) {
    return 2.0f * p - 1.0f - 2.0f * blep0(p, dt, idt);
}
// Band-limited pulse of width w, as saw(p) - saw(p - w): 2w - 2 on [0, w)
// and 2w on [w, 1), so zero mean for every w (as groove_synth.h).
inline float raw_pulse(float p, float w, float dt, float idt) {
    return raw_saw(p, dt, idt) - raw_saw(shift(p, w), dt, idt);
}
// Band-limited triangle: 1 at p = 0, -1 at p = 1/2, slope -+4 per cycle.
// The slope per sample jumps by +8 dt at p = 1/2 and by -8 dt at p = 0.
inline float raw_tri(float p, float dt, float idt) {
    const float y = 4.0f * (p < 0.5f ? 0.5f - p : p - 0.5f) - 1.0f;
    return y + 8.0f * dt * (blamp0(shift(p, 0.5f), dt, idt) - blamp0(p, dt, idt));
}

// The Korg-35's gain stage, normalised (see the header): a piecewise-linear
// table of phi on [0, kDiU], segment j = [j h, (j+1) h], phi(u) = m u + b
// there (s[j]); index kDiN is the last segment extended beyond kDiU. Odd:
// phi(-u) = -phi(u); b >= 0 (phi concave on u >= 0, phi(0) = 0). Built once,
// at init (bss, so CCM on the board: 8 KB).
const float kDiRf = 270e3f, kDiRg = 4.7e3f;         // the op amp's feedback and ground resistors
const float kDiIs = 2.52e-9f, kDiNVt = 1.752f * 0.025852f;  // 1N4148 (SPICE): Is, n VT at 27 C
const float kDiVk = 0.2f;                           // volts at the output per normalised unit
const int kDiN = 1024;
const float kDiInvH = 32.0f;                        // 1/h
const float kDiU = kDiN / kDiInvH;                  // 32

struct RawSeg {
    float m, b;
};
struct RawDiode {
    RawSeg s[kDiN + 1];
    bool built;
};
static RawDiode g_raw_diode;

// e^x for 0 <= x <= 16: (e^(x/32))^32, degree-8 Taylor polynomial for
// x/32 <= 1/2 (remainder < 0.5^9/9! = 5.4e-9 relative), then 5 squarings
// (relative error x 32): about 2e-6 with rounding. Init only.
inline float raw_exp_init(float x) {
    const float y = x * (1.0f / 32.0f);
    float e = 1.0f + y * (1.0f + y * (1.0f / 2 + y * (1.0f / 6 + y * (1.0f / 24 + y * (1.0f / 120 +
              y * (1.0f / 720 + y * (1.0f / 5040 + y * (1.0f / 40320))))))));
    e *= e; e *= e; e *= e; e *= e; e *= e;
    return e;
}

// Fill g_raw_diode: at each node u_i = i h solve u = p t + q sinh t for t
// (f(t) = p t + q sinh t - u is increasing and convex on t >= 0; Newton from
// the last node's root, where f < 0, steps once past the root and then
// decreases to it monotonically), phi_i = u_i / g0 + r t.
inline void raw_diode_build() {
    RawDiode &d = g_raw_diode;
    if (d.built) return;
    const float g0 = 1.0f + 1.0f / (kDiRg * (1.0f / kDiRf + 2.0f * kDiIs / kDiNVt));
    const float p = g0 * kDiRg * kDiNVt / (kDiRf * kDiVk), q = 2.0f * g0 * kDiRg * kDiIs / kDiVk;
    const float r = kDiNVt / kDiVk;
    float t = 0.0f, phi0 = 0.0f;
    for (int i = 1; i <= kDiN; i++) {
        const float u = (float)i / kDiInvH;
        for (int it = 0; it < 40; it++) {
            float sh, ch;
            if (t < 1.0f) {  // Taylor: remainders below 1/11! and 1/10! for t < 1
                const float t2 = t * t;
                sh = t * (1.0f + t2 * (1.0f / 6 + t2 * (1.0f / 120 + t2 * (1.0f / 5040 + t2 * (1.0f / 362880)))));
                ch = 1.0f + t2 * (0.5f + t2 * (1.0f / 24 + t2 * (1.0f / 720 + t2 * (1.0f / 40320 + t2 * (1.0f / 3628800)))));
            } else {
                const float e = raw_exp_init(t), ie = 1.0f / e;
                sh = 0.5f * (e - ie);
                ch = 0.5f * (e + ie);
            }
            const float dt = (p * t + q * sh - u) / (p + q * ch);
            t -= dt;
            if (absf(dt) <= 1e-7f * t) break;
        }
        const float phi = u / g0 + r * t;
        const float m = (phi - phi0) * kDiInvH;
        d.s[i - 1].m = m;
        d.s[i - 1].b = phi0 - m * ((float)(i - 1) / kDiInvH);
        phi0 = phi;
    }
    d.s[kDiN] = d.s[kDiN - 1];
    d.built = true;
}

inline uint32_t raw_fbits(float x) {
    uint32_t u;
    __builtin_memcpy(&u, &x, 4);
    return u;
}
inline float raw_bitsf(uint32_t u) {
    float x;
    __builtin_memcpy(&x, &u, 4);
    return x;
}

// The segment of V: phi(V) = m V + bs there (bs = b with V's sign). Branch
// free: a positive float's bits order like the float, so the range test is
// an integer compare (NaN, inf and anything past kDiU take the tail; the
// conversion runs only below kDiN), and the sign is copied as a bit (b >= 0).
// (With float compares and branches it cost 3 VMRS stalls per lookup.)
inline void raw_seg(float V, float &m, float &bs) {
    const uint32_t vb = raw_fbits(V);
    const float t = __builtin_fabsf(V) * kDiInvH;  // VABS, no round trip through a core register
    const uint32_t tb = raw_fbits(t);
    const int j = tb < 0x44800000u ? (int)t : kDiN;  // 0x44800000 = 1024.0f
    const RawSeg &s = g_raw_diode.s[j];
    m = s.m;
    bs = raw_bitsf(raw_fbits(s.b) | (vb & 0x80000000u));
}
static_assert(kDiN == 1024, "raw_seg's range test is the bit pattern of 1024.0f");
inline float raw_phi(float V) {
    float m, bs;
    raw_seg(V, m, bs);
    return m * V + bs;
}

// A filter's coefficients from g = tan(pi fc/fs): g, 1/D, 1/a (g/3, a and
// B = g/D follow in lp, hp). Per sample, from the interpolated g, so that
// they are exact for it: interpolating 1/D and 1/a too saved a division,
// but a cutoff jump inside a sub-block (S&H: up to 3 octaves) made them 9 %
// inconsistent with g, and the voice test's peak rose from 0.96 to 1.44.
struct K35Coef {
    float g, invD, inva;
};
inline void k35_coef(K35Coef &c, float g) {
    c.g = g;
    const float a = 1.0f + g * (4.0f / 3.0f);
    const float D = 1.0f + g * (7.0f / 3.0f + g);
    const float inv = 1.0f / (a * D);  // one division for 1/D and 1/a
    c.invD = a * inv;
    c.inva = D * inv;
}

// The Korg-35, low- or high-pass (see the header). K in [0, kPeakMax].
struct K35 {
    float s1, s2;  // TPT states of C1 and C2
    float v;       // V3 of the last sample

    void init() { s1 = s2 = v = 0.0f; }

    // Solve V = A + beta phi(V), beta in [0, 0.593]; returns y, keeps V in v.
    // Two fixed-point steps from V = A (no division; the map is a
    // contraction, factor beta phi' <= 0.593, and a strong one where phi
    // saturates, which is where the saw's edges land), then kNewton Newton
    // steps on the piecewise-linear phi (divisor 1 - beta m >= 0.407).
    // y = m V + bs on the last Newton step's segment, so V = A + beta y holds
    // exactly (the filter's equations are met, with phi replaced by that
    // segment's line, which is phi itself unless the step crossed a node).
    // Measured local error 3e-5 in V and 6e-5 in y (the tests); from the
    // previous sample's tangent instead it was 1e-2 to 0.27 at saw edges.
    float solve(float A, float beta) {
        float m, bs;
        raw_seg(A, m, bs);
        float V = A + beta * (m * A + bs);
        raw_seg(V, m, bs);
        V = A + beta * (m * V + bs);
        for (int i = 0; i < kNewton; i++) {
            raw_seg(V, m, bs);
            V = (A + beta * bs) / (1.0f - beta * m);
        }
        v = V;
        return m * V + bs;
    }

    float lp(float x, const K35Coef &c, float K) {
        const float g = c.g, a = 1.0f + g * (4.0f / 3.0f);
        const float A = c.invD * (g * (g * x + s1) + a * s2);
        const float y = solve(A, K * g * c.invD);
        const float w = K * y;
        const float V2 = c.inva * (g * x + g * (1.0f / 3.0f) * v + s1 + w);
        s1 = 2.0f * (V2 - w) - s1;
        s2 = 2.0f * v - s2;
        return y;
    }

    float hp(float x, const K35Coef &c, float K) {
        const float g = c.g, a = 1.0f + g * (4.0f / 3.0f);
        const float A = c.invD * (g * s1 + a * (s2 + x));
        const float y = solve(A, K * g * c.invD);
        const float w = K * y;
        const float V2 = c.inva * (g * (1.0f / 3.0f) * v + s1 + w);
        s1 = 2.0f * (V2 - w) - s1;
        s2 = 2.0f * (v - x) - s2;
        return y;
    }
};

// sin x and cos x for x = pi fc/fs at the oversampled rate, fc clamped to
// [5, kRawMaxCut]: with fc < fs/4, x is in (0, pi/4), so no range
// reduction. Taylor polynomials, degree 7 for sin and 8 for cos; on
// [0, pi/4] the remainders are below (pi/4)^9/9! < 3.1e-7 and
// (pi/4)^10/10! < 2.5e-8.
inline void raw_sc(float fc, float &s, float &c) {
    fc = clampf(fc, 5.0f, kRawMaxCut);
    const float x = fc * (kPi / kRawRate), x2 = x * x;
    s = x * (1.0f + x2 * (-1.0f / 6 + x2 * (1.0f / 120 + x2 * (-1.0f / 5040))));
    c = 1.0f + x2 * (-0.5f + x2 * (1.0f / 24 + x2 * (-1.0f / 720 + x2 * (1.0f / 40320))));
}

// One-pole TPT coefficient G = g/(1+g) = sin x / (sin x + cos x): one
// division; sin + cos >= 1 on [0, pi/4], so G is within 4e-7 (proved;
// float rounding adds ~1e-7). (westcoast's LPG uses it.)
inline float raw_G(float fc) {
    float s, c;
    raw_sc(fc, s, c);
    return s / (s + c);
}

// g = tan x = sin x / cos x: cos >= 0.707 on [0, pi/4] and tan <= 1, so g is
// within (3.1e-7 + 2.5e-8) / 0.707 < 5e-7 (proved; plus float rounding).
inline float raw_g(float fc) {
    float s, c;
    raw_sc(fc, s, c);
    return s / c;
}

// Half-band decimator, 96 -> 48 kHz: linear-phase FIR, 2M+1 taps with
// M = 27 odd, h[M] = 1/2, and h[M +- j] = 0 for even j != 0 (half-band), so
// 14 coefficient pairs. h[M +- j] = sin(pi j/2)/(pi j) w(j), with w a Kaiser
// window of beta 7 (about 70 dB of stop-band attenuation, by Kaiser's
// formula; the tests measure it). Pass band to 20 kHz, stop band from
// 28 kHz: what aliases into 0..20 kHz must come from above 76 kHz.
const int kHbM = 27;
const int kHbPairs = (kHbM + 1) / 2;  // odd j = 1, 3, .., 27
const int kHbLen = 2 * kHbM + 1;
struct HalfbandCoefs {
    float c[kHbPairs];  // c[i] for j = 2i + 1
};
// I0 by its power series sum (x^2/4)^n / (n!)^2, in float (no soft double
// code on the board). For x <= 7 the terms are below 1e-9 of the sum
// after n = 30, so the error is float rounding (~1e-6 relative).
inline float raw_i0(float x) {
    float s = 1.0f, t = 1.0f;
    for (int n = 1; n < 30; n++) {
        t *= (x * x * 0.25f) / ((float)n * (float)n);
        s += t;
    }
    return s;
}
inline void raw_halfband_design(HalfbandCoefs &hc) {
    const float beta = 7.0f;
    const float i0b = raw_i0(beta);
    for (int i = 0; i < kHbPairs; i++) {
        const int j = 2 * i + 1;
        const float r = (float)j / (float)kHbM;
        const float w = raw_i0(beta * fast_sqrt(1.0f - r * r)) / i0b;
        const float sinc = ((i & 1) ? -1.0f : 1.0f) / (kPi * (float)j);  // sin(pi j/2) = (-1)^i
        hc.c[i] = sinc * w;
    }
}

struct Halfband {
    float x[2 * kHbLen];  // history, written twice (circular, read contiguously)
    int w;

    void init() {
        for (int i = 0; i < 2 * kHbLen; i++) x[i] = 0.0f;
        w = 0;
    }
    // Push two input samples (a then b), return one output sample.
    float process(const HalfbandCoefs &hc, float a, float b) {
        x[w] = x[w + kHbLen] = a;
        if (++w == kHbLen) w = 0;
        x[w] = x[w + kHbLen] = b;
        if (++w == kHbLen) w = 0;
        // x[w .. w + kHbLen - 1] is the history, oldest first; the centre
        // tap is at offset kHbM.
        const float *h = x + w;
        float acc = 0.5f * h[kHbM];
        for (int i = 0; i < kHbPairs; i++) {
            const int j = 2 * i + 1;
            acc += hc.c[i] * (h[kHbM - j] + h[kHbM + j]);
        }
        return acc;
    }
};

// Envelopes, per 48 kHz sample, exponential (RC-like) segments as
// freak_dsp.h's Env: the attack aims at 1.2 and ends at 1 (exactly the
// attack time from 0), decay and release cover 99 % of their way.
// EG1 (MS-20): delay, attack, release. EG2: hold, attack, decay, sustain,
// release, where hold keeps the gate on for the hold time after the key is
// released.
struct RawEnv {
    enum { IDLE, DELAY, ATTACK, DECAY, SUSTAIN, RELEASE };
    float x;
    int stage;
    uint32_t n;  // samples spent in DELAY, or since the key went up (hold)
    bool gate;

    void init() { x = 0.0f; stage = IDLE; n = 0; gate = false; }
    void trigger(bool with_delay) { stage = with_delay ? DELAY : ATTACK; n = 0; }
};

struct EnvCoefs {
    float ca, cd, cr;
    uint32_t nd, nh;  // delay, hold in samples
    float s;
};

inline void env_coefs(EnvCoefs &c, float d_or_h, float a, float dcy, float s, float r) {
    c.ca = one_pole_coef(a, kSampleRate, kLog2_6);
    c.cd = one_pole_coef(dcy, kSampleRate, kLog2_100);
    c.cr = one_pole_coef(r, kSampleRate, kLog2_100);
    c.nd = c.nh = (uint32_t)(clampf(d_or_h, 0.0f, 20.0f) * kSampleRate);
    c.s = clampf(s, 0.0f, 1.0f);
}

// EG1: delay -> attack -> held at 1 while the gate is on -> release.
inline float eg1_tick(RawEnv &e, const EnvCoefs &c, bool g) {
    if (!g && e.gate && e.stage != RawEnv::IDLE) e.stage = RawEnv::RELEASE;
    e.gate = g;
    switch (e.stage) {
    case RawEnv::DELAY:
        if (++e.n >= c.nd) e.stage = RawEnv::ATTACK;
        break;
    case RawEnv::ATTACK:
        e.x += c.ca * (1.2f - e.x);
        if (e.x >= 1.0f) { e.x = 1.0f; e.stage = RawEnv::SUSTAIN; }
        break;
    case RawEnv::SUSTAIN:
        e.x = 1.0f;
        break;
    case RawEnv::RELEASE:
        e.x -= c.cr * e.x;
        if (e.x < 1e-5f) { e.x = 0.0f; e.stage = RawEnv::IDLE; }
        break;
    default:
        e.x = 0.0f;
    }
    return e.x;
}

// EG2: attack -> decay -> sustain while the gate is on; after the key goes
// up the gate stays on for the hold time, then release.
inline float eg2_tick(RawEnv &e, const EnvCoefs &c, bool key) {
    bool g = key;
    if (key) e.n = 0;
    else if (e.n < c.nh) { e.n++; g = true; }
    if (!g && e.gate && e.stage != RawEnv::IDLE) e.stage = RawEnv::RELEASE;
    e.gate = g;
    switch (e.stage) {
    case RawEnv::ATTACK:
        e.x += c.ca * (1.2f - e.x);
        if (e.x >= 1.0f) { e.x = 1.0f; e.stage = RawEnv::DECAY; }
        break;
    case RawEnv::DECAY:
        e.x += c.cd * (c.s - e.x);
        if (absf(e.x - c.s) < 1e-4f) { e.x = c.s; e.stage = RawEnv::SUSTAIN; }
        break;
    case RawEnv::SUSTAIN:
        e.x = c.s;  // follows the sustain fader
        break;
    case RawEnv::RELEASE:
        e.x -= c.cr * e.x;
        if (e.x < 1e-5f) { e.x = 0.0f; e.stage = RawEnv::IDLE; }
        break;
    default:
        e.x = 0.0f;
    }
    return e.x;
}

struct RawRng {
    uint32_t s;
    float uni() {  // [-1, 1)
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return (float)(s >> 8) * (2.0f / 16777216.0f) - 1.0f;
    }
};

struct RawVoice {
    HalfbandCoefs hc;
    Halfband dec;
    K35 hpf, lpf;
    RawEnv eg1, eg2;
    RawRng rng, rng_sh;
    float p1, p2;          // oscillator phases
    float pitch;           // glided note, semitones
    bool primed;
    uint32_t trig_seen;
    float mg_phase, mg_held;  // MG phase; the S&H value (new each MG cycle)
    float dt1, dt2, ghp, glp;  // values at the end of the last sub-block (g = tan)
    float id1, id2;            // 1/dt1, 1/dt2 there (interpolated in between)
    float dc_x, dc_y;      // DC blocker
    float gain_prev;
    float in_prev;            // the last input sample (the upsampler's memory)

    void init() {
        raw_halfband_design(hc);
        raw_diode_build();  // before the filters' init, which reads the table
        dec.init();
        hpf.init();
        lpf.init();
        eg1.init();
        eg2.init();
        rng.s = 0x9E3779B9u;
        rng_sh.s = 0x85EBCA6Bu;
        p1 = p2 = 0.0f;
        pitch = 60.0f;
        primed = false;
        trig_seen = 0;
        mg_phase = 0.0f;
        mg_held = 0.0f;
        dt1 = dt2 = 0.0f;
        id1 = id2 = 1.0f;
        ghp = raw_g(20.0f);
        glp = raw_g(20000.0f);
        dc_x = dc_y = 0.0f;
        gain_prev = 0.0f;
        in_prev = 0.0f;
    }

    // MG value in [-1, 1] at phase p: rises over [0, a), falls over [a, 1),
    // a = (shape + 1)/2: a = 0 ramp down, 1/2 triangle, 1 ramp up.
    static float mg_wave(float p, float shape) {
        const float a = clampf(0.5f * (shape + 1.0f), 0.0f, 1.0f);
        if (p < a) return -1.0f + 2.0f * p / a;          // p < a implies a > 0
        return 1.0f - 2.0f * (p - a) / (1.0f - a);       // p >= a, and p < 1, so a < 1
    }

    static float note_dt(float note) {
        const float f = 440.0f * fast_exp2((note - 69.0f) * (1.0f / 12.0f));
        return clampf(f / kRawRate, 1e-6f, 0.45f);
    }

    // One block of kBlock samples at 48 kHz into out; in: the external
    // input's block (48 kHz, mixed in at b.input).
    void render(const RawBus &b, float *out) { render(b, kRawSilence, out); }
    void render(const RawBus &b, const float *in, float *out) {
        // triggers and the glide (per block)
        if (b.trig != trig_seen) {
            trig_seen = b.trig;
            eg1.trigger(b.e1_d > 0.0f);
            eg2.trigger(false);
        }
        const float target = b.note;
        if (!primed || b.glide <= 0.0f) {
            pitch = target;
            primed = true;
        }
        const float pitch0 = pitch;
        if (b.glide > 0.0f) pitch += one_pole_coef(b.glide, kControlRate, kLog2_100) * (target - pitch);
        EnvCoefs c1, c2;
        env_coefs(c1, b.e1_d, b.e1_a, 0.0f, 1.0f, b.e1_r);
        env_coefs(c2, b.e2_h, b.e2_a, b.e2_d, b.e2_s, b.e2_r);
        const float w = clampf(b.pw, 0.02f, 0.5f);
        const float l1 = 0.5f * b.lvl1, l2 = 0.5f * b.lvl2, ln = 0.5f * b.noise;
        const float lin = clampf(b.input, 0.0f, kRawLvlInputMax);
        float xin = in_prev;
        // DRIVE: the filters' input level (normalised units per unit); the
        // output is divided by phi of a full-scale input (see the header)
        const float stage = kRawStage * clampf(b.drive, 0.1f, 16.0f);
        const float kt = b.keytrack * (b.note - 60.0f) * (1.0f / 12.0f);
        const float khp = clampf(b.hp_k, 0.0f, kPeakMax), klp = clampf(b.lp_k, 0.0f, kPeakMax);
        const float gain = clampf(b.level, 0.0f, 4.0f) * (1.0f - b.velamp * (1.0f - b.vel)) / raw_phi(stage);
        const float gstep = (gain - gain_prev) * (1.0f / kBlock);
        float gg = gain_prev;
        gain_prev = gain;
        const float dc_r = 1.0f - 2.0f * kPi * 5.0f / kSampleRate;  // DC blocker at 5 Hz

        for (int sb = 0; sb < kBlock; sb += kSub) {
            // MG and S&H, advanced by one sub-block
            const float dmg = b.mg_hz * (float)kSub / kSampleRate;
            mg_phase += dmg;
            if (mg_phase >= 1.0f) { mg_phase -= (float)(int32_t)mg_phase; mg_held = rng_sh.uni(); }
            const float mg = b.mg_sh ? mg_held : mg_wave(mg_phase, b.mg_shape);
            const float sh = mg_held;
            // pitch and cutoffs at the end of this sub-block, from the
            // envelopes' current values
            const float frac = (float)(sb + kSub) / (float)kBlock;
            const float pn = pitch0 + frac * (pitch - pitch0) + b.bend + b.pitch_mg * mg + b.pitch_eg1 * (1.0f - eg1.x);
            const float ndt1 = note_dt(pn + 12.0f * (float)b.oct1);
            const float ndt2 = note_dt(pn + 12.0f * (float)b.oct2 + b.pitch2);
            const float e2 = eg2.x;
            const float nghp = raw_g(20.0f * fast_exp2(b.hp_oct + b.hp_mg * mg + b.hp_eg * e2 + kt));
            const float nglp = raw_g(20.0f * fast_exp2(b.lp_oct + b.lp_mg * mg + b.lp_eg * e2 + kt + b.sh_lp * sh));
            const float nid1 = 1.0f / ndt1, nid2 = 1.0f / ndt2;
            if (dt1 <= 0.0f) { dt1 = ndt1; dt2 = ndt2; ghp = nghp; glp = nglp; id1 = nid1; id2 = nid2; }
            const float inv = 1.0f / (float)(kSub * kRawOver);
            const float ddt1 = (ndt1 - dt1) * inv, ddt2 = (ndt2 - dt2) * inv;
            // 1/dt interpolated too: for dt moving from d0 to d1 the error of the
            // chord of the convex 1/dt is at most (d1 - d0)^2 / (4 d0 d1) relative
            const float did1 = (nid1 - id1) * inv, did2 = (nid2 - id2) * inv;
            const float dghp = (nghp - ghp) * inv, dglp = (nglp - glp) * inv;

            for (int i = sb; i < sb + kSub; i++) {
                eg1_tick(eg1, c1, b.gate);
                const float env = eg2_tick(eg2, c2, b.gate);
                float y2[kRawOver];
                // the input at 96 kHz: the midpoint, then the new sample
                const float xi[kRawOver] = {0.5f * (xin + in[i]), in[i]};
                xin = in[i];
                for (int o = 0; o < kRawOver; o++) {
                    dt1 += ddt1; dt2 += ddt2; ghp += dghp; glp += dglp;
                    id1 += did1; id2 += did2;
                    // an oscillator at level 0 is not computed (the ring reads
                    // VCO1's phase, not its output)
                    float v1 = 0.0f;
                    if (l1 > 0.0f) {
                        switch (b.wave1) {
                        case W1_TRI: v1 = raw_tri(p1, dt1, id1); break;
                        case W1_SAW: v1 = raw_saw(p1, dt1, id1); break;
                        case W1_PULSE: v1 = raw_pulse(p1, w, dt1, id1); break;
                        default: v1 = rng.uni(); break;
                        }
                    }
                    float v2 = 0.0f;
                    if (l2 > 0.0f) {
                        switch (b.wave2) {
                        case W2_SAW: v2 = raw_saw(p2, dt2, id2); break;
                        case W2_SQUARE: v2 = raw_pulse(p2, 0.5f, dt2, id2); break;
                        case W2_PULSE: v2 = raw_pulse(p2, kNarrowPulse, dt2, id2); break;
                        default:  // ring: the product of the two band-limited squares
                            v2 = raw_pulse(p1, 0.5f, dt1, id1) * raw_pulse(p2, 0.5f, dt2, id2);
                            break;
                        }
                    }
                    p1 += dt1;
                    if (p1 >= 1.0f) p1 -= 1.0f;
                    p2 += dt2;
                    if (p2 >= 1.0f) p2 -= 1.0f;
                    float x = l1 * v1 + l2 * v2 + lin * xi[o];
                    if (ln > 0.0f) x += ln * rng.uni();
                    K35Coef ch, cl;  // exact for the interpolated g (one division each)
                    k35_coef(ch, ghp);
                    k35_coef(cl, glp);
                    x = hpf.hp(stage * x, ch, khp);
                    y2[o] = lpf.lp(x, cl, klp);
                }
                float y = dec.process(hc, y2[0], y2[1]);
                gg += gstep;
                y *= gg * env;
                // DC blocker: y - y[-1] + R out[-1]
                const float o = y - dc_x + dc_r * dc_y;
                dc_x = y;
                dc_y = o;
                out[i] = o;
            }
        }
        in_prev = xin;
    }
};

}  // namespace freak

#endif
