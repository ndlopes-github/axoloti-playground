// |S| <= 1.00001 and |dS/dx| <= 2 pi (s_sin01: its polynomial's derivative
// stays within [0, 1] on [-pi/2, pi/2]), phase steps|S| <= 1.00001 and |dS/dx| <= 2 pi (s_sin01: its polynomial's derivative
// stays within [0, 1] on [-pi/2, pi/2])strings_voice.h: the "strings" patch's sound engine, a divide-down string
// ensemble (every key sounds, as on the string machines of the 1970s).
//
// Oscillators (divide-down). The hardware has a top-octave generator (12
// oscillators, one per pitch class) and a chain of flip-flops that divides
// each by 2, 4, 8, ... for the octaves below; every key taps its divider, so
// all keys run all the time, octaves are locked in phase and nothing resets
// at a key press. Here: 12 uint32 phase accumulators acc[c] at the LOWEST
// octave (MIDI notes 0..11, C-1 .. B-1), advanced every sample by inc[c]. A
// note m = 12 o + c (octave o >= 0) reads the phase acc[c] << o (mod 2^32).
// So at sample k its phase is (k inc[c]) << o = k (inc[c] << o) mod 2^32:
// exactly an accumulator of increment inc[c] << o started with the others,
// and the phase of the octave above is twice it, mod 1 (proved, integer
// arithmetic; tests/test_strings.cpp checks it against independent
// accumulators). The base increments are round(f 2^32 / 48000) for
// f = 440 2^((c - 69)/12) (computed with bc; error <= 0.5 in 731558, 0.0012
// cent). Pitch modulation (bend, vibrato, the pads) scales all twelve
// increments by one ratio per block, as a modulated master clock does;
// without modulation the ratio is exactly 1 (fast_exp2(0) = 1).
//
// Each key gives three footages from its pitch class: 16' (an octave
// down), 8' (the key) and 4' (an octave up); footage notes below 0 or above
// kSMaxNote fold back by octaves, as a top-octave generator's range does.
// The wave is a saw with the 4-point BLEP of lib/quartet_voice.h (the
// integrated cubic B-spline residual, Valimaki, Pekonen and Nam, JASA
// 2012); here the decisions "within two samples of the reset" are integer
// compares on the phase (ph < 2 inc, -ph < 2 inc), because on the M4 each
// float compare costs a VMRS stall (lib/raw_voice.h). The values are
// quartet's q_saw up to float rounding (tested). Valid while dt < 1/4: the
// top footage note kSMaxNote = 115 (6.3 kHz) has dt = 0.131.
//
// Keys. kSSlots key slots, each with its own envelope (the string machine's
// per-key keying), the ADSR settings shared. The controller
// (lib/strings_ctl.h) assigns keys to slots; a slot's envelope runs per
// block (3 kHz, exponential segments as freak's Env) and is ramped linearly
// across the block's 16 samples.
//
// Sections (faders 5-8, drawbars): BASS = the 16' of the keys below the
// split (or of every key), CELLO = 16', VIOLA = 8', VIOLIN = 4'. Each sums
// its footage of every sounding key into one bus and filters it with a
// fixed state-variable filter whose low-, band- and high-pass outputs are
// mixed (kSecFc, kSecQ, kSecMix: my choice, from the instruments' ranges;
// no circuit is modelled). Then one resonant low-pass for all (SOUND knobs
// 7-8), its cutoff moved by a shared envelope (triggered by the first key
// after all were up) and, with KEY TRACK, by the last key pressed.
//
// The ensemble: one delay line (the lowpassed mix, as a bucket brigade's
// input filter) read by three taps. Each tap's delay is centre + slow
// LFO + fast LFO, the three taps 120 degrees apart in both LFOs (the
// three-phase chorus of string ensembles). Modes (Track < >): SLOW (the
// slow LFO only), FULL (both), FAST (the fast one, deeper). Rates and
// depths are guesses to tune by ear (no circuit values used): slow 0.6 Hz,
// +-1.6 ms; fast 6 Hz, +-0.18 ms, around 5 ms. Pitch deviation of a tap,
// |d'(t)| = 2 pi f D: slow 6.0e-3 (10 cents), fast 6.8e-3 (12 cents), at
// DEPTH 1 and SPEED 1x. Stereo: L = a dry + b (w0 + w1/2), R = a dry +
// b (w2 + w1/2), a = 0.3, b = 0.45, then WIDTH blends L and R. Switching
// the ensemble crossfades over 20 ms; a mode change or a DEPTH jump glides
// the taps' depths, their read points at most 0.25 samples a sample
// (kSEnsDepthSlew, at most 39 ms).
//
// Bounds. A saw with its BLEP is within [-1.2, 1.2] (the residual's
// tail is at most 1/2 and only one edge is near; tested). The section
// filters are TPT state-variable filters with fixed g, k > 0 (stable,
// freak_dsp.h's Svf); the global low-pass likewise. The ensemble's taps
// are interpolated reads of a one-pole-lowpassed copy of the input, so
// |w| <= sup|x|, and fully on |L|, |R| <= (a + 1.5 b) sup|x| = 0.975 sup|x|;
// WIDTH blends them convexly, and the crossfade (1 - g) x + g e keeps
// every output within sup|x|.
//
// Header-only, C++11, no libm, every struct a POD.
#ifndef STRINGS_VOICE_H
#define STRINGS_VOICE_H

#include <stdint.h>

#include "freak_dsp.h"

namespace freak {

const int kSSlots = 12;                  // key slots (polyphony, releases included): 16 measured 93.5 % DSP on the board (2026-12-05), 12 about 83 %
const int kSMaxNote = 115;               // highest footage note (G8, 6.3 kHz: dt 0.131 < 1/4)
const float kSKeyGain = 0.2f;            // a key's footage into its bus
// The BLEP needs dt < 1/4: a footage whose modulated increment would reach
// 2^30 (12 kHz; bend and the OCTAVE pad raise it) plays an octave lower.
const uint32_t kSIncLim = 0x3FFFFFFFu;
static const uint32_t kSBaseInc[12] = {  // round(440 2^((c - 69)/12) 2^32 / 48000), c = 0..11
    731558, 775059, 821146, 869974, 921705, 976513, 1034579, 1096099, 1161276, 1230329, 1303488, 1380998};
// 2^-o, o = 0..10: idt at octave o is idt at octave 0 times this, exactly
static const float kSPow2Neg[11] = {1.0f, 0.5f, 0.25f, 0.125f, 0.0625f, 0.03125f, 0.015625f,
                                    0.0078125f, 0.00390625f, 0.001953125f, 0.0009765625f};

enum { SEC_BASS, SEC_CELLO, SEC_VIOLA, SEC_VIOLIN, NUM_SEC };
enum { FOOT_16, FOOT_8, FOOT_4, NUM_FOOT };
// Section filters: cutoff (Hz), Q, and the low-, band- and high-pass mix.
static const float kSecFc[NUM_SEC] = {350.0f, 800.0f, 1400.0f, 2800.0f};
static const float kSecQ[NUM_SEC] = {0.8f, 1.3f, 1.2f, 1.0f};
static const float kSecMix[NUM_SEC][3] = {
    {1.0f, 0.6f, 0.0f},    // bass: dark, a little body
    {0.7f, 0.9f, 0.1f},    // cello
    {0.4f, 1.0f, 0.3f},    // viola
    {0.15f, 0.9f, 0.6f}};  // violin: thin and bright

enum { ENS_SLOW, ENS_FULL, ENS_FAST, NUM_ENS };
static const char *const kEnsNames[NUM_ENS] = {"SLOW", "FULL", "FAST"};
const int kSEnsLen = 512;                       // 10.7 ms
const float kSEnsCentre = 5.0e-3f * kSampleRate;  // 240 samples
// slow and fast depths (samples at DEPTH 1) per mode, and the rates (Hz at SPEED 1x)
static const float kSEnsSlowD[NUM_ENS] = {1.6e-3f * kSampleRate, 1.6e-3f * kSampleRate, 0.3e-3f * kSampleRate};
static const float kSEnsFastD[NUM_ENS] = {0.0f, 0.18e-3f * kSampleRate, 0.3e-3f * kSampleRate};
const float kSEnsSlowHz = 0.6f, kSEnsFastHz = 6.0f;
const float kSEnsLp = 0.600f;                   // 1 - exp(-2 pi 7 kHz / 48 kHz), as quartet's
const float kSEnsDry = 0.3f, kSEnsWet = 0.45f;
const float kSEnsFadeStep = 1.0f / 60.0f;       // per block: 20 ms
// Max delay: 240 + 1.5 (76.8 + 8.64) (DEPTH 1.5, the WIDE pad) = 368 < 510;
// min 240 - 128 = 112 >= 1.
const float kSEnsMaxDepth = 1.5f;
// The depths in use follow the mode's and DEPTH's at most kSEnsDepthSlew
// samples a block each (2026-12-05: an ENS MODE change or a depth jump moved
// the read points up to 94 samples in one block, 5.9 samples a sample, a
// glitch at FULL <-> FAST). Bound on a tap's read point per block, with
// |S| <= 1.00001 and |dS/dx| <= 2 pi (s_sin01: its polynomial's derivative
// stays within [0, 1] on [-pi/2, pi/2]), phase steps at SPEED 4 of 8.0e-4
// (slow) and 8.0e-3 (fast), depths at most 115.2 and 21.6 samples (DEPTH
// 1.5): 2 pi (115.2 * 8.0e-4 + 21.6 * 8.0e-3) + 2.00002 kSEnsDepthSlew =
// 1.665 + 2 = 3.665 samples, interpolated over the block's 16: 0.229 a sample,
// within the 0.25 of CLAUDE.md's click rule (kDelaySlew). The longest glide
// (115.2 samples) takes 116 blocks, 39 ms. Within one step of its target a
// depth takes the target exactly, so a settled ensemble is the formula
// bit for bit, as before; a DEPTH knob step (0.6 samples) still arrives at
// once.
const float kSEnsDepthSlew = 1.0f;

// What the engine reads, set by the controller once per block.
struct StringsParams {
    float a, d, s, r;          // key envelope: s, s, level, s
    float sec[NUM_SEC];        // section levels 0..1
    int split;                 // BASS: keys below this note (unless bass_all)
    bool bass_all;
    bool velocity;             // key level by velocity
    float pitch_st;            // bend, dive, octave: semitones on every key
    float vib_st;              // vibrato depth (semitones at LFO +-1)
    float lfo_hz;
    int lfo_wave;              // freak's Lfo waves 0..4
    float cut_oct;             // global low-pass cutoff = 20 Hz 2^cut_oct, before modulation
    float q;                   // its Q, 0.5 .. 12
    float env_oct;             // shared envelope -> cutoff, octaves at 1
    float track;               // key track: octaves per octave of the last key from C4 (0 or 1)
    bool ensemble;
    int ens_mode;              // ENS_*
    float ens_depth;           // 0 .. kSEnsMaxDepth
    float ens_speed;           // rate factor
    float width;               // 0 mono .. 1 full
    float level;               // output gain
};

struct StringsBus {
    StringsParams P;
    uint8_t note[kSSlots];
    bool gate[kSSlots];
    uint32_t trig[kSSlots];    // a change restarts the slot's attack (from its level)
    float vel[kSSlots];        // 0..1
    uint8_t last_note;         // for KEY TRACK
};
static StringsBus g_sbus;  // one per patch (one translation unit)
inline StringsBus &sbus() { return g_sbus; }

// Band-limited saw 2p - 1 at phase ph (2^32 = one cycle), increment inc
// (< 2^30, so dt < 1/4), idt = 2^32 / inc. Equal to q_saw(p, idt) of
// quartet_voice.h up to rounding: within two samples after the reset
// (t = p/dt in [0, 2)) it adds 2 tail(t), within two samples before it
// (a = (1 - p)/dt in (0, 2)) it subtracts 2 tail(a), with tail(a) = 1/2 -
// (2a/3 - a^3/3 + a^4/8) on [0, 1) and (2 - a)^4/24 on [1, 2). The two
// windows cannot overlap: 2 dt < 1/2.
inline float s_tail(float a, bool near) {
    if (near) return 0.5f - a * (2.0f / 3.0f - a * a * (1.0f / 3.0f - a * (1.0f / 8.0f)));
    const float u = 2.0f - a, u2 = u * u;
    return u2 * u2 * (1.0f / 24.0f);
}
// One unsigned compare decides whether ph is in either window: with w =
// 2 inc < 2^31, (ph + w - 1) mod 2^32 < 2w - 1 iff ph < w or 2^32 - ph < w
// (ph in [0, w) maps to [w - 1, 2w - 1); ph in (2^32 - w, 2^32) wraps to
// [0, w - 1); every other ph lands at or above 2w - 1). So the common case
// (no correction) costs one compare and no taken branch; the corrections
// are the same expressions as before (2026-12-05: the board measured 16
// keys at 100.5 % DSP; tests/strings_ref.h keeps the old code, and
// test_engine_ref requires the same samples).
inline float s_saw(uint32_t ph, uint32_t inc, float idt) {
    const float p = (float)(ph >> 8) * (1.0f / 16777216.0f);
    float v = 2.0f * p - 1.0f;
    const uint32_t w = inc << 1;
    if (__builtin_expect(ph + (w - 1u) < (w << 1) - 1u, 0)) {
        if (ph < w) v += 2.0f * s_tail(p * idt, ph < inc);
        else v -= 2.0f * s_tail((1.0f - p) * idt, (0u - ph) < inc);  // 2^32 - ph: distance to the reset
    }
    return v;
}

// Footage note of key n (FOOT_*), folded into [0, kSMaxNote].
inline int s_foot_note(int n, int f) {
    int m = n + (f == FOOT_16 ? -12 : f == FOOT_4 ? 12 : 0);
    while (m < 0) m += 12;
    while (m > kSMaxNote) m -= 12;
    return m;
}
// Its octave for the increment inc of its pitch class: m / 12, lowered
// while inc << o would exceed kSIncLim (so inc << o < 2^30, dt < 1/4).
inline int s_foot_oct(int m, uint32_t inc) {
    int o = m / 12;
    while (o > 0 && inc > (kSIncLim >> o)) o--;
    return o;
}

// sin(2 pi x) for x in [0, 1): division-free (x is already reduced).
// Fold to t in [-1/4, 1/4] (sin(2 pi (1/2 - x)) = sin(2 pi x)), then the
// Taylor polynomial of degree 9 in y = 2 pi t, |y| <= pi/2: error below
// (pi/2)^11 / 11! < 3.6e-6 (as fast_sin).
inline float s_sin01(float x) {
    float t = x < 0.5f ? x : x - 1.0f;     // [-1/2, 1/2)
    if (t > 0.25f) t = 0.5f - t;
    else if (t < -0.25f) t = -0.5f - t;
    const float y = 2.0f * kPi * t, y2 = y * y;
    return y * (1.0f + y2 * (-1.0f / 6 + y2 * (1.0f / 120 + y2 * (-1.0f / 5040 + y2 * (1.0f / 362880)))));
}

// A TPT state-variable filter with fixed coefficients and an output mix
// cl lp + cb (k bp) + ch hp (freak_dsp.h's Svf, unrolled).
struct SSection {
    float ic1, ic2, a1, a2, a3, k, cl, cb, ch;
    void init(float fc, float q, const float mix[3]) {
        ic1 = ic2 = 0.0f;
        const float g = fast_tan_pi(clampf(fc, 10.0f, 0.45f * kSampleRate) / kSampleRate);
        k = 1.0f / clampf(q, 0.5f, 25.0f);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
        cl = mix[0]; cb = mix[1] * k; ch = mix[2];
    }
    float process(float v0) {
        const float v3 = v0 - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        return cl * v2 + cb * v1 + ch * (v0 - k * v1 - v2);
    }
};

// The three-phase ensemble (see the header).
struct SEnsemble {
    float buf[kSEnsLen];
    int w;
    float slow, fast;          // LFO phases in [0, 1)
    float d[3];                // the taps' delays at the end of the last block
    float wg, lpi, lp[3];      // wet gain (crossfade), input one-pole, tap one-poles
    float sd, fd;              // the slow and fast depths in use (samples), see kSEnsDepthSlew
    bool primed;               // false until the first block: the depths start at their targets

    void init() {
        for (int i = 0; i < kSEnsLen; i++) buf[i] = 0.0f;
        w = 0;
        slow = fast = 0.0f;
        for (int t = 0; t < 3; t++) { d[t] = kSEnsCentre; lp[t] = 0.0f; }
        wg = lpi = 0.0f;
        sd = fd = 0.0f;
        primed = false;
    }
    float read(float dl) const {  // dl samples ago, 1 <= dl <= kSEnsLen - 2
        float rp = (float)w - dl;
        if (rp < 0.0f) rp += (float)kSEnsLen;
        int i = (int)rp;
        const float f = rp - (float)i;
        if (i >= kSEnsLen) i = 0;  // rp + kSEnsLen rounds to kSEnsLen when -rp < 2^-15 (2026-12-14: buf[kSEnsLen], the next member, was read); f = 0 there
        const int j = i + 1 < kSEnsLen ? i + 1 : 0;
        return buf[i] + f * (buf[j] - buf[i]);
    }
    // x towards its target by at most kSEnsDepthSlew; within one step, the
    // target exactly
    static float slew(float x, float target) {
        const float e = target - x;
        if (e > kSEnsDepthSlew) return x + kSEnsDepthSlew;
        if (e < -kSEnsDepthSlew) return x - kSEnsDepthSlew;
        return target;
    }
    // The taps' delays after the LFOs advanced one block.
    void step_lfos(int mode, float depth, float speed, float out[3]) {
        slow += kSEnsSlowHz * speed * (kBlock / kSampleRate);
        fast += kSEnsFastHz * speed * (kBlock / kSampleRate);
        if (slow >= 1.0f) slow -= 1.0f;
        if (fast >= 1.0f) fast -= 1.0f;
        const float ds = kSEnsSlowD[mode] * depth, df = kSEnsFastD[mode] * depth;  // the targets
        if (!primed) { sd = ds; fd = df; primed = true; }
        sd = slew(sd, ds);
        fd = slew(fd, df);
        for (int t = 0; t < 3; t++) {
            float ps = slow + (float)t * (1.0f / 3.0f), pf = fast + (float)t * (1.0f / 3.0f);
            if (ps >= 1.0f) ps -= 1.0f;
            if (pf >= 1.0f) pf -= 1.0f;
            out[t] = kSEnsCentre + sd * s_sin01(ps) + fd * s_sin01(pf);
        }
    }
    void process(const StringsParams &P, const float *in, float *l, float *r) {
        const int mode = P.ens_mode >= 0 && P.ens_mode < NUM_ENS ? P.ens_mode : ENS_FULL;
        float d1[3];
        step_lfos(mode, clampf(P.ens_depth, 0.0f, kSEnsMaxDepth), clampf(P.ens_speed, 0.25f, 4.0f), d1);
        const float target = P.ensemble ? 1.0f : 0.0f;
        const float g0 = wg;
        wg += clampf(target - wg, -kSEnsFadeStep, kSEnsFadeStep);
        const float dg = (wg - g0) * (1.0f / kBlock);
        const float wd = clampf(P.width, 0.0f, 1.0f);
        const float same = 0.5f + 0.5f * wd, cross = 0.5f - 0.5f * wd;  // L' = same L + cross R
        float li = lpi;
        int wp = w;
        if (g0 == 0.0f && wg == 0.0f) {  // off: keep the line fed, no reads
            for (int i = 0; i < kBlock; i++) {
                li += kSEnsLp * (in[i] - li);
                buf[wp] = li;
                if (++wp >= kSEnsLen) wp = 0;
                l[i] = r[i] = in[i];
            }
        } else {
            const float inv = 1.0f / kBlock;
            const float dd0 = (d1[0] - d[0]) * inv, dd1 = (d1[1] - d[1]) * inv, dd2 = (d1[2] - d[2]) * inv;
            float t0 = d[0], t1 = d[1], t2 = d[2], l0 = lp[0], l1 = lp[1], l2 = lp[2], g = g0;
            for (int i = 0; i < kBlock; i++) {
                li += kSEnsLp * (in[i] - li);
                buf[wp] = li;
                w = wp;
                t0 += dd0; t1 += dd1; t2 += dd2; g += dg;
                l0 += kSEnsLp * (read(t0) - l0);
                l1 += kSEnsLp * (read(t1) - l1);
                l2 += kSEnsLp * (read(t2) - l2);
                const float x = in[i];
                const float el = kSEnsDry * x + kSEnsWet * (l0 + 0.5f * l1);
                const float er = kSEnsDry * x + kSEnsWet * (l2 + 0.5f * l1);
                const float ol = (1.0f - g) * x + g * el, orr = (1.0f - g) * x + g * er;
                l[i] = same * ol + cross * orr;
                r[i] = same * orr + cross * ol;
                if (++wp >= kSEnsLen) wp = 0;
            }
            lp[0] = l0; lp[1] = l1; lp[2] = l2;
        }
        for (int t = 0; t < 3; t++) d[t] = d1[t];
        w = wp;
        lpi = li;
    }
};

// One key slot's envelope, per block (exponential segments as freak's Env).
struct SSlot {
    enum { IDLE, ATTACK, DECAY, SUSTAIN, RELEASE };
    float x;                   // level at the end of the last block
    int st;
    uint32_t trig_seen;
    bool gate_seen;
    void init() { x = 0.0f; st = IDLE; trig_seen = 0; gate_seen = false; }
    // ca, cd, cr: the one-pole coefficients of this block (shared)
    void step(bool gate, uint32_t trig, float ca, float cd, float cr, float s) {
        if (trig != trig_seen) { trig_seen = trig; st = ATTACK; gate_seen = true; }
        if (!gate && gate_seen && st != IDLE) st = RELEASE;
        gate_seen = gate;
        switch (st) {
        case ATTACK:
            x += ca * (1.2f - x);
            if (x >= 1.0f) { x = 1.0f; st = DECAY; }
            break;
        case DECAY:
            x += cd * (s - x);
            if (absf(x - s) < 1e-4f) { x = s; st = SUSTAIN; }
            break;
        case SUSTAIN:
            x = s;
            break;
        case RELEASE:
            x -= cr * x;
            if (x < 1e-5f) { x = 0.0f; st = IDLE; }
            break;
        default:
            x = 0.0f;
        }
    }
};

struct StringsEngine {
    uint32_t acc[12];          // phase accumulators at the lowest octave
    uint32_t inc[12];          // this block's increments
    float idt0[12];            // 2^32 / inc
    float last_ratio;          // the clock ratio inc and idt0 were made for
    SSlot slot[kSSlots];
    SSection sec[NUM_SEC];
    bool sec_on[NUM_SEC];
    Svf lpf;
    Env fenv;                  // shared envelope -> cutoff
    Lfo lfo;
    SEnsemble ens;
    float bus[NUM_SEC][kBlock];
    float mono[kBlock];

    void init() {
        for (int c = 0; c < 12; c++) { acc[c] = 0; inc[c] = kSBaseInc[c]; idt0[c] = 4294967296.0f / (float)kSBaseInc[c]; }
        last_ratio = 1.0f;
        for (int i = 0; i < kSSlots; i++) slot[i].init();
        for (int s = 0; s < NUM_SEC; s++) { sec[s].init(kSecFc[s], kSecQ[s], kSecMix[s]); sec_on[s] = false; }
        lpf.init();
        fenv.init();
        lfo.init();
        ens.init();
    }

    // Add one footage of one key, over the block, to b: gain ramps from g0
    // by dg per sample; phase from ph by step.
    static void add_foot(uint32_t ph, uint32_t step, float idt, float g0, float dg, float *b) {
        float g = g0;
        for (int i = 0; i < kBlock; i++) {
            g += dg;
            b[i] += g * s_saw(ph, step, idt);
            ph += step;
        }
    }
    // The same 16' footage into two buses (CELLO and BASS) at gains g and h g.
    static void add_foot2(uint32_t ph, uint32_t step, float idt, float g0, float dg, float h0, float h1,
                          float *b, float *c) {
        float g = g0;
        for (int i = 0; i < kBlock; i++) {
            g += dg;
            const float v = g * s_saw(ph, step, idt);
            b[i] += h0 * v;
            c[i] += h1 * v;
            ph += step;
        }
    }

    // One block: the keys (B: the controller's bus) -> l, r.
    void render(const StringsBus &B, float *l, float *r) {
        const StringsParams &P = B.P;
        // pitch: one ratio for every key (the master clock)
        const float lv = lfo.tick(P.lfo_hz, P.lfo_wave);
        const float st = P.pitch_st + P.vib_st * lv;
        const float ratio = fast_exp2(clampf(st, -36.0f, 24.0f) * (1.0f / 12.0f));
        if (ratio != last_ratio) {  // twelve divisions only when the clock moves
            last_ratio = ratio;
            for (int c = 0; c < 12; c++) {
                if (ratio == 1.0f) inc[c] = kSBaseInc[c];
                else inc[c] = (uint32_t)((float)kSBaseInc[c] * ratio + 0.5f);
                idt0[c] = 4294967296.0f / (float)inc[c];
            }
        }
        // the envelopes' coefficients, shared
        const float ca = one_pole_coef(P.a, kControlRate, kLog2_6);
        const float cd = one_pole_coef(P.d, kControlRate, kLog2_100);
        const float cr = one_pole_coef(P.r, kControlRate, kLog2_100);
        const float sus = clampf(P.s, 0.0f, 1.0f);
        // which sections sound; a silent one restarts from rest
        float lev[NUM_SEC];
        for (int s = 0; s < NUM_SEC; s++) {
            lev[s] = clampf(P.sec[s], 0.0f, 1.0f);
            const bool on = lev[s] > 0.0f;
            if (!on && sec_on[s]) { sec[s].ic1 = sec[s].ic2 = 0.0f; }
            sec_on[s] = on;
            for (int i = 0; i < kBlock; i++) bus[s][i] = 0.0f;
        }
        const bool need16 = sec_on[SEC_BASS] || sec_on[SEC_CELLO];
        bool any_gate = false;
        for (int k = 0; k < kSSlots; k++) {
            SSlot &S = slot[k];
            const float x0 = S.x;
            S.step(B.gate[k], B.trig[k], ca, cd, cr, sus);
            any_gate |= B.gate[k];
            if (S.st == SSlot::IDLE && x0 == 0.0f) continue;
            const float vg = kSKeyGain * (P.velocity ? 0.3f + 0.7f * clampf(B.vel[k], 0.0f, 1.0f) : 1.0f);
            const float g0 = vg * x0, dg = vg * (S.x - x0) * (1.0f / kBlock);
            const int n = B.note[k];
            const int c = n % 12;
            if (need16) {
                const int o = s_foot_oct(s_foot_note(n, FOOT_16), inc[c]);
                const bool bass = sec_on[SEC_BASS] && (P.bass_all || n < P.split);
                const float hc = sec_on[SEC_CELLO] ? 1.0f : 0.0f;
                if (bass) add_foot2(acc[c] << o, inc[c] << o, idt0[c] * kSPow2Neg[o], g0, dg, hc, 1.0f,
                                    bus[SEC_CELLO], bus[SEC_BASS]);
                else if (hc > 0.0f) add_foot(acc[c] << o, inc[c] << o, idt0[c] * kSPow2Neg[o], g0, dg, bus[SEC_CELLO]);
            }
            if (sec_on[SEC_VIOLA]) {
                const int o = s_foot_oct(s_foot_note(n, FOOT_8), inc[c]);
                add_foot(acc[c] << o, inc[c] << o, idt0[c] * kSPow2Neg[o], g0, dg, bus[SEC_VIOLA]);
            }
            if (sec_on[SEC_VIOLIN]) {
                const int o = s_foot_oct(s_foot_note(n, FOOT_4), inc[c]);
                add_foot(acc[c] << o, inc[c] << o, idt0[c] * kSPow2Neg[o], g0, dg, bus[SEC_VIOLIN]);
            }
        }
        for (int c = 0; c < 12; c++) acc[c] += inc[c] * (uint32_t)kBlock;
        // the global low-pass: cutoff per block
        const float fe = fenv.tick(any_gate, P.a, P.d, sus, P.r, false);
        const float oct = P.cut_oct + P.env_oct * fe + P.track * ((float)B.last_note - 60.0f) * (1.0f / 12.0f);
        lpf.set(20.0f * fast_exp2(clampf(oct, -1.0f, 10.5f)), P.q);
        const float level = clampf(P.level, 0.0f, 4.0f);
        // The sections, one at a time with their state in locals (a loop over
        // the sections inside the sample loop reloaded every coefficient each
        // sample): x[i] = sum over the sounding sections, in section order,
        // of lev[s] * section output, the same additions in the same order.
        float x[kBlock];
        for (int i = 0; i < kBlock; i++) x[i] = 0.0f;
        for (int s = 0; s < NUM_SEC; s++) {
            if (!sec_on[s]) continue;
            SSection &F = sec[s];
            float ic1 = F.ic1, ic2 = F.ic2;
            const float a1 = F.a1, a2 = F.a2, a3 = F.a3, k = F.k, cl = F.cl, cb = F.cb, ch = F.ch, lvs = lev[s];
            const float *b = bus[s];
            for (int i = 0; i < kBlock; i++) {
                const float v0 = b[i];
                const float v3 = v0 - ic2;
                const float v1 = a1 * ic1 + a2 * v3;
                const float v2 = ic2 + a2 * ic1 + a3 * v3;
                ic1 = 2.0f * v1 - ic1;
                ic2 = 2.0f * v2 - ic2;
                x[i] += lvs * (cl * v2 + cb * v1 + ch * (v0 - k * v1 - v2));
            }
            F.ic1 = ic1;
            F.ic2 = ic2;
        }
        for (int i = 0; i < kBlock; i++) mono[i] = level * lpf.process(x[i], 0);
        ens.process(P, mono, l, r);
    }
};

}  // namespace freak

#endif
