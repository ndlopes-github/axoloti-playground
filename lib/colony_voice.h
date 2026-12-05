// colony_voice.h: the "colony" groovebox's sound: eight synthesized tracks,
// no samples and no files. The hits come from the controller
// (lib/colony_ctl.h) with their sample offset in the block, so the timing is
// exact to the sample.
//
//   KICK   a sine falling from 4.5 x to its pitch (the click is that fall),
//          exponential decay; TONE: deep and long .. higher and short.
//   SNARE  two body modes (1 : 1.83) and noise through a one-pole high-pass.
//   CLAP   noise through a band-pass, three bursts 10 ms apart, then a tail.
//   HAT, OPEN HAT  a cluster of six square waves at inharmonic frequencies
//          (shared by both) through each track's high-pass; a HAT hit chokes
//          the OPEN HAT (4 ms fade).
//   PERC   three membrane modes (1 : 1.59 : 2.14) with a small pitch drop.
//   METAL  two-operator FM, modulator at sqrt 2 x the carrier, the index
//          decaying: a bell.
//   BASS   a mono saw (2-point polyBLEP on an integer phase) through a
//          resonant low-pass whose cutoff follows a decay; gated for its
//          hit's length; a new note keeps the phase and the filter and starts
//          the envelope from where it is.
//
// Declicked by construction: track gains (faders, mutes, presets) move
// with a 5 ms time constant, ramped inside each block, never in one step;
// every hit starts from silence through a linear attack ramp of kCAtkN
// samples (0.5 ms: the gain grows by 1/24 of its peak per sample), and a
// drum track has two instances: a hit takes the free one, or the older,
// whose sound then fades out linearly over 2 ms (4 ms for a choked open hat)
// instead of stopping. So an instance's gain never moves by more than 1/24
// of its peak in one sample (tested on the gain trajectories, and on the
// output at retriggers, chokes and mutes). The bass is one instance whose
// envelope moves continuously (attack from the current level).
//
// Cost (the board, 2026-12-05): the first version kept each instance's state
// in members and tested the attack, fade and end with float compares every
// sample: 150-340 cycles per sample per track (every store to the mix forced
// the state to be reloaded, and every float compare stalls on VMRS, the
// lessons CLAUDE.md already had). Now each loop holds its state in locals,
// the attack and fade are counted with integers, the end of a decay is
// tested once per block, and the bass runs on an integer phase.
//
// Bounds. Each track's sound is within |gain| (its oscillators and filters
// are bounded: sines and squares by 1, the noise by 1, the band- and
// high-passes are TPT state-variable filters with Q <= 3 and a one-pole
// high-pass, whose gains on a bounded input are bounded); the mix goes
// through a soft limiter that is the identity below 0.7 and maps every input
// below 1 in magnitude (0.7 + 0.3 u / (1 + u), u = (|x| - 0.7) / 0.3:
// continuous, slope 1 at the knee). The object clamps to +-1, as every patch.
//
// Header-only, C++11, no libm, every struct a POD.
#ifndef COLONY_VOICE_H
#define COLONY_VOICE_H

#include <stdint.h>
#include <string.h>

#include "colony_seq.h"

namespace freak {

const int kCAtkN = 24;                       // attack ramp, samples (0.5 ms)
const float kCAtk = 1.0f / kCAtkN;
const int kCFadeN = 96;                      // a replaced instance fades in 2 ms
const int kCChokeN = 192;                    // a choked open hat in 4 ms
const int32_t kCForever = 0x7FFFFFFF;
const float kCIncPerHz = 89478.4853f;        // 2^32 / 48000
const float kCRadToPhase = 683565275.58f;    // 2^32 / (2 pi)
const int kCSinBits = 10;
const int kCSinN = 1 << kCSinBits;
const int kCMaxHits = 24;
const float kCLimKnee = 0.7f;
const float kCGainSlew = 0.0645f;            // 1 - exp(-16 / (5 ms x 48 kHz)): track gains move with tau 5 ms
const float kCEnd = 1e-4f;                   // a decay below this (-80 dB) ends the instance
// Track gains at level 1 and velocity 1, and places in the stereo field.
static const float kCTrackGain[kCTracks] = {0.55f, 0.40f, 0.34f, 0.22f, 0.22f, 0.36f, 0.22f, 0.30f};
static const float kCTrackPan[kCTracks] = {0.0f, 0.05f, -0.25f, 0.30f, 0.35f, -0.40f, 0.45f, 0.0f};
static const float kCHatHz[6] = {205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f};

static float g_csin[kCSinN + 1];
inline void c_sin_init() {
    for (int i = 0; i <= kCSinN; i++) g_csin[i] = fast_sin(2.0f * kPi * (float)i / (float)kCSinN);
}
// sin(2 pi ph / 2^32), linear interpolation (error < 5e-6)
inline float c_sin(uint32_t ph) {
    const uint32_t i = ph >> (32 - kCSinBits);
    const float f = (float)((ph >> 6) & 0xFFFFu) * (1.0f / 65536.0f);
    const float a = g_csin[i];
    return a + f * (g_csin[i + 1] - a);
}
// exp(-1 / (tau fs)): the per-sample factor of an exponential decay
inline float c_decay(float tau_s) { return fast_exp2(-1.44269504f / (tau_s * kSampleRate)); }

// One hit, as the controller publishes it.
struct CHit {
    uint8_t track, off, note, pad_;  // off: the sample in the block (0..15)
    float vel;                       // 0..1
    int32_t gate;                    // the bass: samples the note is held
};
struct ColonyParams {
    float gain[kCTracks];   // level x track gain (0 when muted)
    float tone[kCTracks];   // 0..1, each track's macro
    float bend_st;          // the bass, semitones
};
struct ColonyBus {
    ColonyParams P;
    CHit hit[kCMaxHits];
    int nhits;
};
static ColonyBus g_cbus;  // one per patch (one translation unit)
inline ColonyBus &cbus() { return g_cbus; }

// An instance's gain: the attack ramp (counted by t, samples since the hit)
// times the fade (fade -= fstep each sample; fn counts the samples to the
// end, kCForever when not fading).
struct CGain {
    uint32_t t;
    float fade, fstep;
    int32_t fn;
};
// One sample of an instance's gain; clears on when the fade ends.
inline float cg_step(CGain &g, bool &on) {
    const float a = g.t < (uint32_t)kCAtkN ? (float)g.t * kCAtk : 1.0f;  // integer compare
    const float y = a * g.fade;
    g.t++;
    g.fade -= g.fstep;
    if (--g.fn <= 0) { on = false; g.fade = 0.0f; }
    return y;
}

// One sounding instance of a drum track (the fields each type uses).
struct CInst {
    bool on;
    CGain g;
    float vel;
    uint32_t ph[3], inc[3];
    float e[3], k[3];
    float pe, kp, f0;
    float z1, z2;           // filter state
    int burst, rise_n;      // the clap: next burst, samples left of a rise
    float rise_d;           // its per-sample rise
};

struct ColonyEngine {
    CInst inst[kCTracks][2];
    uint32_t hat_ph[6];
    float hat_hp[2][2];      // HAT and OPEN HAT high-pass states (ic1, ic2)
    uint32_t noise;          // xorshift32 state
    // the bass
    uint32_t b_ph;
    float b_env, b_fenv, b_note, b_ic1, b_ic2, b_vel, b_rise_d;
    int32_t b_gate, b_rise_n;
    bool b_on;
    float pan_l[kCTracks], pan_r[kCTracks];
    float mono[kBlock], mono_h[2][kBlock];
    float gs[kCTracks];      // the smoothed track gains
    bool gprimed;
    uint32_t hits_played;

    void init() {
        c_sin_init();
        memset(inst, 0, sizeof inst);
        for (int t = 0; t < kCTracks; t++) {
            const float a = 0.25f * kPi * (kCTrackPan[t] + 1.0f);  // constant power
            pan_r[t] = fast_sin(a);
            pan_l[t] = fast_sin(0.5f * kPi - a);
            gs[t] = 0.0f;
        }
        for (int i = 0; i < 6; i++) hat_ph[i] = (uint32_t)i * 0x2545F491u;
        hat_hp[0][0] = hat_hp[0][1] = hat_hp[1][0] = hat_hp[1][1] = 0;
        noise = 0x1234567u;
        b_ph = 0; b_env = 0; b_fenv = 0; b_note = 36; b_ic1 = b_ic2 = 0; b_vel = 0; b_rise_d = 0;
        b_gate = 0; b_rise_n = 0; b_on = false;
        gprimed = false;
        hits_played = 0;
    }

    // ---- hits
    void trigger(int t, float vel, int note, int32_t gate, const ColonyParams &P) {
        hits_played++;
        const float tone = clampf(P.tone[t], 0.0f, 1.0f);
        if (t == CT_BASS) {
            b_note = (float)note;
            b_gate = gate;
            b_on = true;
            b_fenv = 1.0f;
            b_vel = vel;
            b_rise_n = 96;                      // 2 ms to full, from where it is
            b_rise_d = (1.0f - b_env) * (1.0f / 96.0f);
            return;
        }
        if (t == CT_HAT) choke(CT_OHAT);
        // the free instance, else the older (the other one fades)
        CInst *a = &inst[t][0], *b = &inst[t][1];
        CInst &v = !a->on ? *a : (!b->on ? *b : (a->g.t > b->g.t ? *a : *b));
        CInst &o = (&v == a) ? *b : *a;
        if (o.on) fade(o, kCFadeN);
        v.on = true;
        v.g.t = 0; v.g.fade = 1.0f; v.g.fstep = 0.0f; v.g.fn = kCForever;
        v.vel = vel;
        v.z1 = v.z2 = 0.0f;
        switch (t) {
        case CT_KICK: {
            v.f0 = 40.0f * fast_exp2(0.8f * tone);           // 40 .. 70 Hz
            v.ph[0] = 0; v.pe = 1.0f; v.kp = c_decay(0.028f);
            v.e[0] = 1.0f; v.k[0] = c_decay(0.75f - 0.5f * tone);
            break;
        }
        case CT_SNARE: {
            const float f = 170.0f * fast_exp2(0.7f * tone);  // body 170 .. 275 Hz
            v.ph[0] = 0; v.ph[1] = 0;
            v.inc[0] = (uint32_t)(f * kCIncPerHz); v.inc[1] = (uint32_t)(1.83f * f * kCIncPerHz);
            v.e[0] = 1.0f; v.k[0] = c_decay(0.12f - 0.05f * tone);
            v.e[1] = 1.0f; v.k[1] = c_decay(0.08f - 0.03f * tone);
            v.e[2] = 1.0f; v.k[2] = c_decay(0.10f + 0.12f * tone);
            v.f0 = 0.12f + 0.1f * tone;                       // its high-pass coefficient
            break;
        }
        case CT_CLAP: {
            v.e[0] = 0.0f; v.burst = 1;
            v.rise_n = kCAtkN; v.rise_d = kCAtk;              // the first burst rises
            v.k[0] = c_decay(0.005f);                         // between bursts
            v.k[1] = c_decay(0.07f + 0.25f * tone);          // the tail
            break;
        }
        case CT_HAT: case CT_OHAT: {
            v.e[0] = 1.0f;
            v.k[0] = t == CT_HAT ? c_decay(0.025f + 0.08f * tone) : c_decay(0.22f + 0.6f * tone);
            break;
        }
        case CT_PERC: {
            const float f = 110.0f * fast_exp2(2.5f * tone);  // 110 .. 620 Hz
            v.f0 = f; v.pe = 1.0f; v.kp = c_decay(0.04f);
            for (int m = 0; m < 3; m++) v.ph[m] = 0;
            const float tau = 0.35f - 0.25f * tone;
            v.e[0] = 1.0f; v.k[0] = c_decay(tau);
            v.e[1] = 0.5f; v.k[1] = c_decay(0.5f * tau);
            v.e[2] = 0.3f; v.k[2] = c_decay(0.33f * tau);
            break;
        }
        case CT_METAL: {
            const float f = 330.0f * fast_exp2(2.0f * tone);  // 330 .. 1320 Hz
            v.ph[0] = v.ph[1] = 0;
            v.inc[0] = (uint32_t)(f * kCIncPerHz); v.inc[1] = (uint32_t)(1.41421356f * f * kCIncPerHz);
            v.e[0] = 1.0f; v.k[0] = c_decay(1.2f - 0.6f * tone);  // amplitude
            v.e[1] = 2.5f; v.k[1] = c_decay(0.25f);               // index (rad)
            break;
        }
        default: break;
        }
    }
    // Start (or shorten) an instance's fade to n samples, from where its gain is.
    static void fade(CInst &v, int32_t n) {
        if (!v.on || v.g.fn <= n) return;
        v.g.fn = n;
        v.g.fstep = v.g.fade / (float)n;
    }
    void choke(int t) {
        for (int j = 0; j < 2; j++) fade(inst[t][j], kCChokeN);
    }
    // The end of a decay, tested once per block.
    static void end_check(CInst &v, float level) {
        if (v.on && v.g.t >= (uint32_t)kCAtkN && level < kCEnd) v.on = false;
    }

    // ---- one instance's samples [a, b), added to mono (velocity applied)
    void run_kick(CInst &v, int a, int b) {
        float *const out = mono;
        const float f0 = v.f0 * kCIncPerHz, kp = v.kp, k0 = v.k[0], vel = v.vel;
        uint32_t ph = v.ph[0];
        float pe = v.pe, e = v.e[0];
        CGain g = v.g;
        bool on = true;
        for (int i = a; i < b && on; i++) {
            const float inc = f0 * (1.0f + 3.5f * pe);
            pe *= kp;
            ph += (uint32_t)inc;
            out[i] += vel * cg_step(g, on) * e * c_sin(ph);
            e *= k0;
        }
        v.ph[0] = ph; v.pe = pe; v.e[0] = e; v.g = g; v.on = on;
        end_check(v, e);
    }
    void run_snare(CInst &v, int a, int b) {
        float *const out = mono;
        const float hp_a = v.f0, vel = v.vel, k0 = v.k[0], k1 = v.k[1], k2 = v.k[2];
        const uint32_t i0 = v.inc[0], i1 = v.inc[1];
        uint32_t p0 = v.ph[0], p1 = v.ph[1], ns = noise;
        float e0 = v.e[0], e1 = v.e[1], e2 = v.e[2], z = v.z1;
        CGain g = v.g;
        bool on = true;
        for (int i = a; i < b && on; i++) {
            p0 += i0;
            p1 += i1;
            ns ^= ns << 13; ns ^= ns >> 17; ns ^= ns << 5;
            const float n = (float)(int32_t)ns * (1.0f / 2147483648.0f);
            z += hp_a * (n - z);
            const float y = 0.55f * (e0 * c_sin(p0) + 0.6f * e1 * c_sin(p1)) + 0.75f * (n - z) * e2;
            out[i] += vel * cg_step(g, on) * y;
            e0 *= k0; e1 *= k1; e2 *= k2;
        }
        v.ph[0] = p0; v.ph[1] = p1; noise = ns;
        v.e[0] = e0; v.e[1] = e1; v.e[2] = e2; v.z1 = z; v.g = g; v.on = on;
        end_check(v, e2 > e0 ? e2 : e0);
    }
    void run_clap(CInst &v, int a, int b) {
        float *const out = mono;
        // band-pass about 1.1 kHz, Q 2.5 (TPT state-variable filter, fixed)
        const float g1 = 0.0723f, kq = 0.4f;  // g = tan(pi 1100/48000), k = 1/Q
        const float a1 = 1.0f / (1.0f + g1 * (g1 + kq)), a2 = g1 * a1, a3 = g1 * a2;
        const float vel = v.vel, kfast = v.k[0], ktail = v.k[1];
        float e = v.e[0], z1 = v.z1, z2 = v.z2, rd = v.rise_d;
        int burst = v.burst, rn = v.rise_n;
        uint32_t ns = noise;
        CGain g = v.g;
        bool on = true;
        for (int i = a; i < b && on; i++) {
            if (burst < 3 && g.t == (uint32_t)burst * 480u) {  // the next burst rises from where it is
                burst++;
                rn = kCAtkN;
                rd = (1.0f - e) * kCAtk;
            }
            if (rn > 0) { e += rd; rn--; }
            else e *= burst < 3 ? kfast : ktail;
            ns ^= ns << 13; ns ^= ns >> 17; ns ^= ns << 5;
            const float x = (float)(int32_t)ns * (1.0f / 2147483648.0f);
            const float v3 = x - z2;
            const float v1 = a1 * z1 + a2 * v3;
            const float v2 = z2 + a2 * z1 + a3 * v3;
            z1 = 2.0f * v1 - z1;
            z2 = 2.0f * v2 - z2;
            out[i] += vel * cg_step(g, on) * e * 2.2f * kq * v1;
        }
        noise = ns;
        v.e[0] = e; v.z1 = z1; v.z2 = z2; v.rise_d = rd; v.burst = burst; v.rise_n = rn; v.g = g; v.on = on;
        if (burst >= 3 && rn == 0) end_check(v, e);
    }
    void run_perc(CInst &v, int a, int b) {
        float *const out = mono;
        const float f0 = v.f0 * kCIncPerHz, kp = v.kp, vel = v.vel, k0 = v.k[0], k1 = v.k[1], k2 = v.k[2];
        uint32_t p0 = v.ph[0], p1 = v.ph[1], p2 = v.ph[2];
        float pe = v.pe, e0 = v.e[0], e1 = v.e[1], e2 = v.e[2];
        CGain g = v.g;
        bool on = true;
        for (int i = a; i < b && on; i++) {
            const float inc = f0 * (1.0f + 0.1f * pe);
            pe *= kp;
            p0 += (uint32_t)inc;
            p1 += (uint32_t)(1.59f * inc);
            p2 += (uint32_t)(2.14f * inc);
            const float y = e0 * c_sin(p0) + e1 * c_sin(p1) + e2 * c_sin(p2);
            out[i] += vel * cg_step(g, on) * 0.6f * y;
            e0 *= k0; e1 *= k1; e2 *= k2;
        }
        v.ph[0] = p0; v.ph[1] = p1; v.ph[2] = p2;
        v.pe = pe; v.e[0] = e0; v.e[1] = e1; v.e[2] = e2; v.g = g; v.on = on;
        end_check(v, e0);
    }
    void run_metal(CInst &v, int a, int b) {
        float *const out = mono;
        const float vel = v.vel, k0 = v.k[0], k1 = v.k[1];
        const uint32_t i0 = v.inc[0], i1 = v.inc[1];
        uint32_t p0 = v.ph[0], p1 = v.ph[1];
        float e0 = v.e[0], e1 = v.e[1];
        CGain g = v.g;
        bool on = true;
        for (int i = a; i < b && on; i++) {
            p0 += i0;
            p1 += i1;
            // |index| <= 2.5 rad: |offset| <= 2.5 * 2^32 / (2 pi) < 2^31
            const int32_t o = (int32_t)(e1 * c_sin(p1) * kCRadToPhase);
            out[i] += vel * cg_step(g, on) * e0 * c_sin(p0 + (uint32_t)o);
            e0 *= k0; e1 *= k1;
        }
        v.ph[0] = p0; v.ph[1] = p1; v.e[0] = e0; v.e[1] = e1; v.g = g; v.on = on;
        end_check(v, e0);
    }
    // The hats: the shared cluster through each sounding hat track's high-pass.
    void run_hats(const ColonyParams &P, int a, int b) {
        uint32_t inc[6], ph[6];
        for (int j = 0; j < 6; j++) { inc[j] = (uint32_t)(kCHatHz[j] * kCIncPerHz); ph[j] = hat_ph[j]; }
        const int n = b - a;
        float c[kBlock];
        for (int i = 0; i < n; i++) {
            int s = 0;
            for (int j = 0; j < 6; j++) {
                ph[j] += inc[j];
                s += (int)(ph[j] >> 31);  // 1 when the square is high
            }
            c[i] = (float)(2 * s - 6) * (1.0f / 6.0f);
        }
        for (int j = 0; j < 6; j++) hat_ph[j] = ph[j];
        for (int h = 0; h < 2; h++) {
            CInst *v0 = &inst[CT_HAT + h][0], *v1 = &inst[CT_HAT + h][1];
            // a silent hat skips its filter (its next hit starts from silence
            // through the attack ramp, so the held state is harmless)
            if (!v0->on && !v1->on) continue;
            const float fc = 6500.0f + 3500.0f * clampf(P.tone[CT_HAT + h], 0.0f, 1.0f);
            const float gg = fast_tan_pi(fc / kSampleRate), kk = 1.0f / 1.2f;
            const float a1 = 1.0f / (1.0f + gg * (gg + kk)), a2 = gg * a1, a3 = gg * a2;
            float ic1 = hat_hp[h][0], ic2 = hat_hp[h][1];
            float hp[kBlock];
            for (int i = 0; i < n; i++) {
                const float v3 = c[i] - ic2;
                const float w1 = a1 * ic1 + a2 * v3;
                const float w2 = ic2 + a2 * ic1 + a3 * v3;
                ic1 = 2.0f * w1 - ic1;
                ic2 = 2.0f * w2 - ic2;
                hp[i] = c[i] - kk * w1 - w2;
            }
            hat_hp[h][0] = ic1; hat_hp[h][1] = ic2;
            float *const out = mono_h[h];
            for (int j = 0; j < 2; j++) {
                CInst &v = j ? *v1 : *v0;
                if (!v.on) continue;
                const float vel = v.vel, k0 = v.k[0];
                float e = v.e[0];
                CGain g = v.g;
                bool on = true;
                for (int i = 0; i < n && on; i++) {
                    out[a + i] += vel * cg_step(g, on) * e * hp[i];
                    e *= k0;
                }
                v.e[0] = e; v.g = g; v.on = on;
                end_check(v, e);
            }
        }
    }
    // The bass, samples [a, b) into mono.
    void run_bass(const ColonyParams &P, int a, int b) {
        if (!b_on) return;
        float *const out = mono;
        const float tone = clampf(P.tone[CT_BASS], 0.0f, 1.0f);
        const float fc = 70.0f * fast_exp2(5.0f * tone + 2.5f * b_fenv);
        const float gg = fast_tan_pi(clampf(fc, 20.0f, 12000.0f) / kSampleRate);
        const float kq = 1.0f / 1.6f;
        const float a1 = 1.0f / (1.0f + gg * (gg + kq)), a2 = gg * a1, a3 = gg * a2;
        const float hz = 440.0f * fast_exp2((b_note + P.bend_st - 69.0f) * (1.0f / 12.0f));
        const uint32_t inc = (uint32_t)(hz * kCIncPerHz);
        const float inv_inc = 4294967296.0f / (float)inc;  // 1 / (inc / 2^32)
        const float kd = c_decay(0.25f), kr = c_decay(0.05f), vel = b_vel;
        uint32_t ph = b_ph;
        float env = b_env, ic1 = b_ic1, ic2 = b_ic2, rd = b_rise_d;
        int32_t gate = b_gate, rn = b_rise_n;
        for (int i = a; i < b; i++) {
            // envelope: a rise from where it is (2 ms), decay to 0.55 while gated, release after
            if (rn > 0) { env += rd; rn--; }
            else if (gate > 0) env = 0.55f + (env - 0.55f) * kd;
            else env *= kr;
            if (gate > 0) gate--;
            ph += inc;
            float y = (float)(int32_t)(ph ^ 0x80000000u) * (1.0f / 2147483648.0f);  // saw -1 .. 1, the edge at ph = 0
            // polyBLEP at the edge (integer tests on the phase)
            if (ph < inc) { const float x = (float)ph * (1.0f / 4294967296.0f) * inv_inc; y -= x + x - x * x - 1.0f; }
            else if (ph > 0u - inc) { const float x = ((float)ph * (1.0f / 4294967296.0f) - 1.0f) * inv_inc; y -= x * x + x + x + 1.0f; }
            const float v3 = y - ic2;
            const float w1 = a1 * ic1 + a2 * v3;
            const float w2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * w1 - ic1;
            ic2 = 2.0f * w2 - ic2;
            out[i] += vel * env * w2;
        }
        b_ph = ph; b_env = env; b_ic1 = ic1; b_ic2 = ic2; b_gate = gate; b_rise_n = rn; b_rise_d = rd;
        if (gate <= 0 && rn == 0 && env < kCEnd) { b_on = false; b_env = 0.0f; }
    }

    // Soft limiter; the knee test on the float's bits (no VMRS stall).
    static inline float limit(float x) {
        union { float f; uint32_t u; } m;
        m.f = x;
        const uint32_t s = m.u & 0x80000000u;
        m.u &= 0x7FFFFFFFu;
        if (m.u <= 0x3F333333u) return x;  // |x| <= 0.7
        const float u = (m.f - kCLimKnee) * (1.0f / (1.0f - kCLimKnee));
        m.f = kCLimKnee + (1.0f - kCLimKnee) * u / (1.0f + u);
        m.u |= s;
        return m.f;
    }

    // Render one block: the hits at their offsets, every track, the mix.
    void render(const ColonyBus &B, float *l, float *r) {
        const ColonyParams &P = B.P;
        for (int i = 0; i < kBlock; i++) { l[i] = 0.0f; r[i] = 0.0f; }
        // the bass decays its filter envelope once per block
        b_fenv *= 0.9978f;  // about 150 ms
        // Track gains (faders, mutes, presets) never jump on a sound that
        // rings: each moves 1/16 of the way per block towards its target
        // (a time constant of about 5 ms), ramped linearly inside the block.
        float g0[kCTracks], dg[kCTracks];
        for (int t = 0; t < kCTracks; t++) {
            const float target = P.gain[t];
            if (!gprimed) gs[t] = target;
            g0[t] = gs[t];
            gs[t] += kCGainSlew * (target - gs[t]);
            dg[t] = (gs[t] - g0[t]) * (1.0f / kBlock);
        }
        gprimed = true;
        bool any = false;
        for (int t = 0; t < kCTracks; t++) {
            if (t == CT_OHAT) continue;  // with HAT
            // a silent track with no hit in this block costs nothing
            bool busy = t == CT_BASS ? b_on : (inst[t][0].on || inst[t][1].on);
            if (t == CT_HAT) busy = busy || inst[CT_OHAT][0].on || inst[CT_OHAT][1].on;
            for (int e = 0; e < B.nhits && !busy; e++)
                busy = B.hit[e].track == t || (t == CT_HAT && B.hit[e].track == CT_OHAT);
            if (!busy) continue;
            any = true;
            for (int i = 0; i < kBlock; i++) mono[i] = 0.0f;
            if (t == CT_HAT)
                for (int i = 0; i < kBlock; i++) mono_h[0][i] = mono_h[1][i] = 0.0f;
            int a = 0;
            for (int e = 0; e <= B.nhits; e++) {
                const bool last = e == B.nhits;
                const CHit *h = last ? 0 : &B.hit[e];
                if (!last && h->track != t && !(t == CT_HAT && h->track == CT_OHAT)) continue;
                const int bnd = last ? kBlock : (int)h->off;
                if (bnd > a) { render_track(t, P, a, bnd); a = bnd; }
                if (!last) trigger(h->track, h->vel, h->note, h->gate, P);
            }
            if (t == CT_HAT) {
                for (int i = 0; i < kBlock; i++) {
                    const float ga = g0[CT_HAT] + dg[CT_HAT] * (float)(i + 1);
                    const float gb = g0[CT_OHAT] + dg[CT_OHAT] * (float)(i + 1);
                    l[i] += pan_l[CT_HAT] * ga * mono_h[0][i] + pan_l[CT_OHAT] * gb * mono_h[1][i];
                    r[i] += pan_r[CT_HAT] * ga * mono_h[0][i] + pan_r[CT_OHAT] * gb * mono_h[1][i];
                }
            } else {
                for (int i = 0; i < kBlock; i++) {
                    const float g = g0[t] + dg[t] * (float)(i + 1);
                    l[i] += pan_l[t] * g * mono[i];
                    r[i] += pan_r[t] * g * mono[i];
                }
            }
        }
        if (any)
            for (int i = 0; i < kBlock; i++) { l[i] = limit(l[i]); r[i] = limit(r[i]); }
    }
    void render_track(int t, const ColonyParams &P, int a, int b) {
        if (t == CT_HAT) {
            if (inst[CT_HAT][0].on || inst[CT_HAT][1].on || inst[CT_OHAT][0].on || inst[CT_OHAT][1].on)
                run_hats(P, a, b);
            return;
        }
        if (t == CT_BASS) { run_bass(P, a, b); return; }
        for (int j = 0; j < 2; j++) {
            CInst &v = inst[t][j];
            if (!v.on) continue;
            switch (t) {
            case CT_KICK: run_kick(v, a, b); break;
            case CT_SNARE: run_snare(v, a, b); break;
            case CT_CLAP: run_clap(v, a, b); break;
            case CT_PERC: run_perc(v, a, b); break;
            case CT_METAL: run_metal(v, a, b); break;
            default: break;
            }
        }
    }
};

}  // namespace freak

#endif
