// dream_voice.h: the "dream" patch's sound engine: kDVoices soft voices
// (two-operator phase modulation, a second detuned carrier), each with its
// own envelope, glide, slow drift and stereo place; one resonant low-pass
// over the stereo mix. The notes come from the generator (lib/dream_gen.h)
// through the controller (lib/dream_ctl.h), which assigns them to voices.
//
// A voice, per sample (phases are uint32, 2^32 = one cycle):
//   m  = S(pm)                      the modulator, at ratio x the carrier
//   o  = round(I m 2^32 / (2 pi))   the phase offset, |I| <= kDMaxIndex
//   y  = amp (S(p1 + o) + d2 S(p2 + o))
// S is a 1024-point sine table read with linear interpolation (error
// <= (2 pi / 1024)^2 / 8 = 4.7e-6). The offset fits an int32: |I m| <= 3 rad
// gives |o| <= 3 * 2^32 / (2 pi) = 2.05e9 < 2^31 (kDMaxIndex < pi; proved by
// the bound, the index is clamped). p2 runs detune_ct cents above p1 and
// shares the modulator, so the second carrier is the same timbre, slowly
// beating against the first.
//
// Per block (3 kHz), per voice: the envelope (exponential segments, freak's
// Env with the coefficients computed once per block by the controller), the
// glide (one pole, 99 % in the glide time), the drift (two smoothed random
// values per voice, on pitch: up to +-30 cents at depth 1, and on the index:
// up to +-50 %; shapes SMOOTH, SINE, STEPS), the pan gains (constant power,
// computed at a note's start, approached in about 30 ms).
// Amplitude, index and the pan gains are ramped linearly across the block's
// 16 samples. The index follows the envelope (0.25 + 0.75 env): brighter at
// the peak of a note, softer in its tail.
//
// Bounds. |S| <= 1 + 4.7e-6, so a voice is within amp (1 + d2) (1 + 1e-5)
// <= kDGain * 1.8 * 1.00001; with kDVoices voices the mix is within
// kDVoices * kDGain * 1.8 = 3.0 (all at full level at once: not reached in
// practice). The low-pass is freak_dsp.h's TPT Svf (stable for every
// setting; Q <= 6). The object clamps its outputs to +-1, as every patch.
//
// Header-only, C++11, no libm, every struct a POD.
#ifndef DREAM_VOICE_H
#define DREAM_VOICE_H

#include <stdint.h>

#include "freak_dsp.h"

namespace freak {

const int kDVoices = 12;  // 16 measured 91.5 % DSP on the board with every voice sounding (2026-12-05)
const int kDSinBits = 10;
const int kDSinN = 1 << kDSinBits;
// The sustain level follows its value in about 3 ms (per block, at 3 kHz:
// 1 - exp(-1/9)), not in one block: a preset stepped held notes (2026-12-05).
const float kDSusSlew = 0.1052f;
const float kDGain = 0.14f;                // a voice at full level (velocity 1, envelope 1)
const float kDMaxIndex = 3.0f;             // rad: < pi, so the phase offset fits an int32
const float kDRadToPhase = 683565275.58f;  // 2^32 / (2 pi)
const float kDIncPerHz = 89478.4853f;      // 2^32 / 48000
const float kDMaxInc = 0.42f * 4294967296.0f;  // 20 kHz: no modulator above it
// The modulator's ratio to the carrier: COLOR (SOUND knob 4) steps through these.
const int kDNumRatios = 8;
static const float kDRatios[kDNumRatios] = {0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 3.5f, 4.0f, 7.0f};
enum { DRIFT_SMOOTH, DRIFT_SINE, DRIFT_STEPS, NUM_DRIFT };
static const char *const kDDriftNames[NUM_DRIFT] = {"SMOOTH", "SINE", "STEPS"};

// What the engine reads, set by the controller once per block.
struct DreamParams {
    float a_c, d_c, r_c;   // envelope coefficients per block (one_pole_coef)
    float s;               // sustain level
    float index;           // phase-modulation index at full level (rad)
    float ratio;           // modulator / carrier frequency
    float detune_ct;       // second carrier, cents above the first
    float d2;              // its level
    float drift;           // drift depth 0..1
    float drift_hz;        // drift rate
    int drift_shape;       // DRIFT_*
    float pitch_st;        // bend, warble: semitones on every voice
    float cut_oct;         // low-pass cutoff = 20 Hz 2^cut_oct
    float q;               // its Q, 0.5 .. 6
    float glide_c;         // glide coefficient per block (1 = no glide)
    float level;           // output gain
};

struct DreamBus {
    DreamParams P;
    float note[kDVoices];  // target pitch (MIDI note number, may be fractional)
    float from[kDVoices];  // where a glide starts at a trigger
    bool gate[kDVoices];
    uint32_t trig[kDVoices];  // a change restarts the attack (from the current level)
    float vel[kDVoices];      // 0..1
    float pan[kDVoices];      // -1 left .. 1 right
};
static DreamBus g_dbus;  // one per patch (one translation unit)
inline DreamBus &dbus() { return g_dbus; }

// The sine table, built once (fast_sin: error < 3.6e-6). kDSinN + 1 entries,
// so index i + 1 never wraps.
static float g_dsin[kDSinN + 1];
inline void d_sin_init() {
    for (int i = 0; i <= kDSinN; i++) g_dsin[i] = fast_sin(2.0f * kPi * (float)i / (float)kDSinN);
}
// sin(2 pi ph / 2^32), linear interpolation in the table
inline float d_sin(const float *t, uint32_t ph) {
    const uint32_t i = ph >> (32 - kDSinBits);
    const float f = (float)((ph >> 6) & 0xFFFFu) * (1.0f / 65536.0f);
    const float a = t[i];
    return a + f * (t[i + 1] - a);
}

// splitmix32 (Steele, Lea, Flood 2014, 32-bit variant): one stream per kind
// of draw, so draws of one kind never shift another (aeolian's lesson).
struct DSplit {
    uint32_t x;
    void seed(uint32_t s) { x = s; }
    uint32_t next() {
        x += 0x9E3779B9u;
        uint32_t z = x;
        z = (z ^ (z >> 16)) * 0x85EBCA6Bu;
        z = (z ^ (z >> 13)) * 0xC2B2AE35u;
        return z ^ (z >> 16);
    }
    float uni() { return (float)(next() >> 8) * (1.0f / 16777216.0f); }  // [0, 1)
    float bip() { return 2.0f * uni() - 1.0f; }                           // [-1, 1)
};

struct DVoice {
    enum { IDLE, ATTACK, DECAY, SUSTAIN, RELEASE };
    uint32_t pm, p1, p2;
    float env;
    int stage;
    bool gate;
    uint32_t trig_seen;
    float amp, idx, gl, gr;  // current (end of the last block)
    float pitch;             // glided pitch
    float dpv, dtv;          // drift values (pitch, index), -1..1
    float dpt, dtt;          // drift targets
    float dph;               // drift phase 0..1
    float glt, grt;          // pan gain targets (constant power), set at a note's start
    float gls, grs;          // the gains, smoothed per block toward them
    DSplit rng;

    void init(uint32_t seed) {
        pm = p1 = p2 = 0;
        env = 0.0f;
        stage = IDLE;
        gate = false;
        trig_seen = 0;
        amp = idx = 0.0f;
        gl = gr = 0.70710678f;
        pitch = 60.0f;
        dpv = dtv = dpt = dtt = 0.0f;
        rng.seed(seed);
        dph = rng.uni();
        glt = grt = gls = grs = 0.70710678f;
    }

    // The envelope, once per block.
    void env_tick(bool g, bool retrig, const DreamParams &P) {
        if ((g && !gate) || (g && retrig)) stage = ATTACK;
        if (!g && gate) stage = RELEASE;
        gate = g;
        switch (stage) {
        case ATTACK:
            env += P.a_c * (1.2f - env);
            if (env >= 1.0f) { env = 1.0f; stage = DECAY; }
            break;
        case DECAY:
            env += P.d_c * (P.s - env);
            if (absf(env - P.s) < 1e-4f) { env = P.s; stage = SUSTAIN; }
            break;
        case SUSTAIN:
            env += kDSusSlew * (P.s - env);
            break;
        case RELEASE:
            env += P.r_c * (0.0f - env);
            if (env < 1e-5f) { env = 0.0f; stage = IDLE; }
            break;
        default:
            env = 0.0f;
        }
    }

    // The drift, once per block: new targets once per drift period.
    void drift_tick(const DreamParams &P, float smooth_c) {
        dph += P.drift_hz * (1.0f / kControlRate);
        const bool wrap = dph >= 1.0f;
        if (wrap) dph -= (float)(int32_t)dph;
        switch (P.drift_shape) {
        case DRIFT_SINE:
            dpv = fast_sin(2.0f * kPi * dph);
            dtv = fast_sin(2.0f * kPi * dph + 0.5f * kPi);
            break;
        case DRIFT_STEPS:
            if (wrap) { dpt = rng.bip(); dtt = rng.bip(); }
            dpv += 0.05f * (dpt - dpv);  // a 6 ms edge, so a step does not click
            dtv += 0.05f * (dtt - dtv);
            break;
        default:  // SMOOTH: a new target each period, approached in about one period
            if (wrap) { dpt = rng.bip(); dtt = rng.bip(); }
            dpv += smooth_c * (dpt - dpv);
            dtv += smooth_c * (dtt - dtv);
        }
    }
};

struct DreamEngine {
    DVoice v[kDVoices];
    Svf fl, fr;
    float level;
    // a preset's cutoff, resonance, level and second-carrier level reach the
    // sound through a one-pole per block (about 1.7 ms), not at once (a click
    // at every preset change, 2026-12-05)
    float cut_s, q_s, lvl_s, d2_s;
    bool sm_primed;

    void init() {
        d_sin_init();
        for (int i = 0; i < kDVoices; i++) v[i].init(0x51ED270Bu + 0x2545F491u * (uint32_t)i);
        fl.init();
        fr.init();
        level = 1.0f;
        sm_primed = false;
    }

    void render(const DreamBus &B, float *L, float *R) {
        const DreamParams &P = B.P;
        const float *T = g_dsin;
        for (int i = 0; i < kBlock; i++) L[i] = R[i] = 0.0f;
        const float smooth_c = one_pole_coef(P.drift_hz > 0.0f ? 1.0f / P.drift_hz : 1.0f, kControlRate, kLog2_100);
        const float inv_n = 1.0f / (float)kBlock;
        const float dratio = fast_exp2(P.detune_ct * (1.0f / 1200.0f));  // the second carrier
        if (!sm_primed) { cut_s = P.cut_oct; q_s = P.q; lvl_s = P.level; d2_s = P.d2; sm_primed = true; }
        cut_s += 0.45f * (P.cut_oct - cut_s);
        q_s += 0.45f * (P.q - q_s);
        lvl_s += 0.45f * (P.level - lvl_s);
        d2_s += 0.45f * (P.d2 - d2_s);
        for (int k = 0; k < kDVoices; k++) {
            DVoice &x = v[k];
            const bool retrig = B.trig[k] != x.trig_seen;
            x.trig_seen = B.trig[k];
            if (retrig) {
                // a glide starts where the loop's last note was; else the pitch jumps
                x.pitch = P.glide_c < 1.0f ? B.from[k] : B.note[k];
                const float th = 0.25f * kPi * (clampf(B.pan[k], -1.0f, 1.0f) + 1.0f);  // 0 .. pi/2
                x.glt = fast_sin(0.5f * kPi - th);
                x.grt = fast_sin(th);
            }
            x.env_tick(B.gate[k], retrig, P);
            if (x.stage == DVoice::IDLE && x.amp < 1e-6f) { x.amp = 0.0f; continue; }
            x.drift_tick(P, smooth_c);
            x.pitch += P.glide_c * (B.note[k] - x.pitch);
            // targets for the end of this block
            const float semis = x.pitch + P.pitch_st + 0.3f * P.drift * x.dpv;
            float f1 = fast_exp2((semis - 69.0f) * (1.0f / 12.0f)) * (440.0f * kDIncPerHz);
            f1 = clampf(f1, 1.0f, kDMaxInc);
            const float fm = clampf(f1 * P.ratio, 1.0f, kDMaxInc);
            const float f2 = clampf(f1 * dratio, 1.0f, kDMaxInc);
            const uint32_t im = (uint32_t)fm, i1 = (uint32_t)f1, i2 = (uint32_t)f2;
            const float vel = B.vel[k];
            const float amp_t = x.env * kDGain * (0.3f + 0.7f * vel);
            const float idx_t = clampf(P.index * (0.25f + 0.75f * x.env) * (0.55f + 0.45f * vel) *
                                           (1.0f + 0.5f * P.drift * x.dtv),
                                       0.0f, kDMaxIndex) * kDRadToPhase;
            x.gls += 0.05f * (x.glt - x.gls);  // a moved note glides to its new place (99 % in 30 ms)
            x.grs += 0.05f * (x.grt - x.grs);
            const float gl_t = x.gls, gr_t = x.grs;
            // the sample loop: hot state in locals (stores to L, R would force reloads)
            uint32_t pm = x.pm, p1 = x.p1, p2 = x.p2;
            float amp = x.amp, idx = x.idx * kDRadToPhase, gl = x.gl, gr = x.gr;
            const float damp = (amp_t - amp) * inv_n, didx = (idx_t - idx) * inv_n;
            const float dgl = (gl_t - gl) * inv_n, dgr = (gr_t - gr) * inv_n;
            const float d2 = d2_s;
            for (int i = 0; i < kBlock; i++) {
                pm += im;
                p1 += i1;
                p2 += i2;
                amp += damp;
                idx += didx;
                gl += dgl;
                gr += dgr;
                const int32_t o = (int32_t)(idx * d_sin(T, pm));
                const float y = amp * (d_sin(T, p1 + (uint32_t)o) + d2 * d_sin(T, p2 + (uint32_t)o));
                L[i] += gl * y;
                R[i] += gr * y;
            }
            x.pm = pm; x.p1 = p1; x.p2 = p2;
            x.amp = amp_t;
            x.idx = idx_t * (1.0f / kDRadToPhase);
            x.gl = gl_t; x.gr = gr_t;
        }
        // the low-pass and the output level
        const float fc = 20.0f * fast_exp2(clampf(cut_s, 0.0f, 10.2f));
        fl.set(fc, q_s);
        fr.set(fc, q_s);
        const float lt = lvl_s, dl = (lt - level) * inv_n;
        float lv = level;
        for (int i = 0; i < kBlock; i++) {
            lv += dl;
            L[i] = lv * fl.process(L[i], 0);
            R[i] = lv * fr.process(R[i], 0);
        }
        level = lt;
    }
};

}  // namespace freak

#endif
