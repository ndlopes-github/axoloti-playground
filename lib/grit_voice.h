// grit_voice.h: the sound of the grit patch (lib/grit_seq.h has the
// sequencer, lib/grit_ctl.h the controls): a drum sampler of 16 pads, a mono
// bass synth, and the mix, which is where the dirt is.
//
// Drums. One voice per pad reads its sample (objects/kit_grit on the card:
// /grit/NN_name.wav) at a rate (TUNE) with linear interpolation, in 16.16
// fixed point, its gain falling by DECAY per sample; it starts at its
// offset in the block (exact to the sample). A retriggered pad and an open
// hat choked by a closed one move to the pad's fade slot, which fades them
// out (2 ms, the choke 4 ms) while the new hit starts: no step on a ringing
// drum (groove's rule). The voices are summed into four groups (KICK,
// SNARE, HATS, PERC), whose gains (faders 1-4, mutes) follow their targets
// through a one-pole per block (tau 5 ms) and a ramp per sample.
//
// The kit's CUTOFF and RESONANCE: one low-pass on the drum bus, not one per
// voice. The two are the same: every voice would have the same
// coefficients, and a linear filter, time-varying or not, applied to each
// voice and summed is the filter applied to the sum (superposition: the
// state and output are linear in the input for a fixed coefficient
// sequence; the pan gains are constants). So the DR-202's "a filter per
// voice" costs two filters here (left, right), not sixteen.
// After the filter: CRUSH (the drum bus rounded to fewer bits, and held for
// several samples: a lower rate), then the FLANGER.
//
// Bass. A mono voice: SAW, SQUARE, SINE or REESE (two saws 14 cents apart),
// band-limited (quartet's 4-point BLEP), a SUB square an octave down, then
// quartet's Ladder4 (four linear TPT stages, the feedback through a
// memoryless limiter, one scalar solve: it self-oscillates at fc exactly,
// see quartet_voice.h), then DRIVE. The cutoff: CUTOFF + ENV MOD x the
// filter envelope (it decays over DECAY from each note's start) + ACCENT x
// the accent sweep (an accent's pulse through a 30 ms lag, so accents in a
// row build up) + LFO DEPTH x the LFO (a sine on the sequencer's clock: its
// phase comes with the bus). An accented note is also louder. A note
// started from a slide (GN_GLIDE) keeps its envelopes and glides its pitch
// over GLIDE. WAVE changes crossfade (5 ms).
//
// Mix. low boost (a first-order low shelf at 90 Hz, 0 .. +12 dB) on drums +
// bass, then DIRT (a blend into a saturator: exactly the dry signal at 0),
// then the sends' returns (a tempo-synced stereo delay and the Elements
// reverb, as groove_mix.h), the click, the master, and an output knee:
// |out| < 0.999 for every input (q_knee bounds it by T + W).
//
// Every gain that multiplies the signal moves in milliseconds (a one-pole
// per block and a ramp per sample), as CLAUDE.md's clicks rule says.
// Header-only, C++11, no allocation; every struct a POD.
#ifndef GRIT_VOICE_H
#define GRIT_VOICE_H

#include <stdint.h>

#pragma GCC diagnostic push  // the vendored engine is not -Wextra clean
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "elements/dsp/fx/reverb.h"
#pragma GCC diagnostic pop
#include "freak_dsp.h"
#include "grains.h"
#include "grit_seq.h"
#include "quartet_voice.h"

namespace freak {

// Stage timing for the cycles bench (objects/dev/grit_cycles.axo defines
// GRIT_PROFILE and the DWT read): empty otherwise.
#ifdef GRIT_PROFILE
extern uint32_t grit_prof[12];
#define GRIT_MARK(k) (grit_prof[k] = GRIT_PROFILE())
#else
#define GRIT_MARK(k) ((void)0)
#endif

// ---- the kit: one sample per pad, loaded by a thread (grit_kit_loader.h)
// or by the host renderer. A pad's flag is set after its source is written
// (a compiler barrier between): the DSP thread outranks the loader, so it
// never reads a half-written source.
struct GritKit {
    GrainSource src[kGPads];
    volatile uint8_t ok[kGPads];
    volatile int32_t state;   // BANK_IDLE / LOADING / DONE (grains_bank.h)
    volatile bool go;
    int32_t status, found, loaded, failed;
    uint32_t bytes, ms;
};
static GritKit g_grit_kit;
inline GritKit &grit_kit() { return g_grit_kit; }
inline void grit_kit_publish(GritKit &k, int pad, const GrainSource &s) {
    k.src[pad] = s;
    __asm__ volatile("" ::: "memory");
    k.ok[pad] = 1;
}

// ---- what the engine reads each block (grit_ctl.h publishes it)
enum { GW_SAW, GW_SQUARE, GW_SINE, GW_REESE, NUM_GWAVES };
struct GritParams {
    // drums
    float tune[kGPads];        // rate, 1 = as recorded
    float dk[kGPads];          // gain factor per sample, 1 = no decay
    float group_gain[NUM_GGROUPS];
    float dcut_oct, dres;      // drum bus low-pass: 20 Hz x 2^oct (to 18 kHz); resonance 0..1
    float crush_bits;          // 0 off, else 3..12
    float crush_hold;          // 1 off, else samples held (1..24)
    float flanger, flange_hz;  // mix 0..1; LFO Hz
    // bass
    int wave;
    float sub;                 // 0..1
    float cut_oct, res;        // cutoff = 30 Hz x 2^oct; resonance 0..1
    float env_oct, acc_oct;    // octaves the envelope / the accent sweep add at full
    float decay_s, accent, drive, glide_s;
    float lfo_oct, lfo_ph, lfo_inc;  // octaves at full; phase at the block's start; per sample
    float bend_st;             // pitch bend, semitones
    float bass_gain;
    // mix
    float boost_db, dirt;      // 0..12 dB; 0..1
    float drum_send, bass_send;
    float delay_t, delay_fb, delay_level, rev_level, rev_time;
    float master;
};
struct GritBus {
    GBlock out;
    GritParams P;
};
static GritBus g_grit_bus;
inline GritBus &gbus_grit() { return g_grit_bus; }

// A gain that moves in milliseconds: block() sets the ramp from where it is
// to one one-pole step (tau 5 ms at the control rate) towards the target;
// at(i) is the gain at sample i of the block.
const float kGSlew = 0.0645f;  // 1 - exp(-16 / (5 ms x 48 kHz))
struct GRamp {
    float cur, step;
    bool primed;
    void init() { cur = step = 0.0f; primed = false; }
    void block(float target) {
        if (!primed) { cur = target; step = 0.0f; primed = true; return; }
        step = kGSlew * (target - cur) * (1.0f / kBlock);
    }
    float at(int i) const { return cur + step * (float)(i + 1); }
    void end() { cur += step * (float)kBlock; }
    // After block(target): a ramp at 0 going to 0 snaps to exactly 0 below
    // 1e-6 (-120 dB), where the one-pole's tail would stop at a denormal
    // (its step rounds to 0) and never reach 0. True: at(i) is 0 all block.
    bool idle(float target) {
        if (target == 0.0f && cur < 1e-6f && cur > -1e-6f) { cur = step = 0.0f; return true; }
        return false;
    }
};
// The same through two one-poles (critically damped, tau 5 ms each; 99 % in
// about 33 ms): its slope starts at 0 (the first block moves kGSlew^2 =
// 0.4 % of the distance), where a one-pole's starts at its largest. A gain
// inside a non-linear or resonant path (the bass's DRIVE, RESONANCE) moved
// by a one-pole kinks the waveform at the move: on a low sine the click
// metric scored 38 (tests/test_grit.cpp, at four phases of the sine).
struct GRamp2 {
    float a, cur, step;  // a: the first pole; cur, step: the second, as GRamp
    bool primed;
    void init() { a = cur = step = 0.0f; primed = false; }
    void block(float target) {
        if (!primed) { a = cur = target; step = 0.0f; primed = true; return; }
        a += kGSlew * (target - a);
        step = kGSlew * (a - cur) * (1.0f / kBlock);
    }
    float at(int i) const { return cur + step * (float)(i + 1); }
    void end() { cur += step * (float)kBlock; }
};

// ---- compare-free twins of quartet_voice.h's helpers. On the M4 every
// float compare costs a VMRS stall (raw, 2026-12-03); for floats x, y >= 0
// (+0 included, no NaN) x < y iff their bit patterns compare so as unsigned
// integers, which costs a VMOV and an integer CMP. Each twin returns
// exactly what its original returns for every finite input
// (tests/test_grit.cpp compares them on 4 million inputs).
inline uint32_t g_bits(float x) { uint32_t u; memcpy(&u, &x, 4); return u; }
inline float g_float(uint32_t u) { float x; memcpy(&x, &u, 4); return x; }
const uint32_t kGBits2 = 0x40000000u;  // 2.0f
const uint32_t kGBits3 = 0x40400000u;  // 3.0f
// q_tanh: |z| >= 3 gives the sign, else z (27 + z^2) / (27 + 9 z^2)
inline float g_tanh(float z) {
    const uint32_t u = g_bits(z);
    if ((u & 0x7FFFFFFFu) >= kGBits3) return (u >> 31) ? -1.0f : 1.0f;
    const float z2 = z * z;
    return z * (27.0f + z2) / (27.0f + 9.0f * z2);
}
// q_knee(x, T, W, 1/W): x for |x| <= T, else sign(x) (T + W q_tanh((|x| - T) / W))
inline float g_knee(float x, float T, float W, float iW) {
    const uint32_t u = g_bits(x), a = u & 0x7FFFFFFFu;
    if (a <= g_bits(T)) return x;
    const float y = T + W * g_tanh((g_float(a) - T) * iW);
    return g_float(g_bits(y) | (u & 0x80000000u));
}
// q_edge(p, idt) for p in [0, 1), idt > 0: ta = p idt >= 0 and
// -tb = (1 - p) idt > 0, so ta < 2 and tb > -2 are bit compares
// ((p - 1) idt is exactly -((1 - p) idt): the negation is exact).
inline float g_edge(float p, float idt) {
    const float ta = p * idt, tb = (p - 1.0f) * idt;
    float r = 0.0f;
    if (g_bits(ta) < kGBits2) r += q_blep4(ta);
    if ((g_bits(tb) & 0x7FFFFFFFu) < kGBits2) r += q_blep4(tb);
    return r;
}
inline float g_saw(float p, float idt) { return 2.0f * p - 1.0f - 2.0f * g_edge(p, idt); }
// q_pulse(p, 1/2, idt): q = p - 1/2, plus 1 if negative (its sign bit)
inline float g_square(float p, float idt) {
    float q = p - 0.5f;
    q += (float)(g_bits(q) >> 31);
    return g_saw(p, idt) - g_saw(q, idt);
}
// a phase p in [0, 2) back to [0, 1): p - 1 for p >= 1 (exact), else p
inline float g_wrap(float p) { return p - (float)(int32_t)p; }

// sin(2 pi p), p in [0, 1): reduced to x in [-1/4, 1/4] of a cycle and a
// Taylor polynomial of degree 9 in 2 pi x (|2 pi x| <= pi/2: remainder
// below (pi/2)^11 / 11! < 3.6e-6).
inline float g_sin01(float p) {
    float x = p - (float)(int)p;           // [0, 1) for p >= 0
    if (x > 0.75f) x -= 1.0f;              // [-1/4, 3/4]
    else if (x > 0.25f) x = 0.5f - x;      // sin(pi - a) = sin a
    const float t = 2.0f * kPi * x, t2 = t * t;
    return t * (1.0f + t2 * (-1.0f / 6 + t2 * (1.0f / 120 + t2 * (-1.0f / 5040 + t2 * (1.0f / 362880)))));
}

// ---- drums
const int kGFadeN = 96, kGChokeN = 192;  // 2 ms, 4 ms
struct GDVoice {
    const int16_t *data;
    int32_t len, pos;
    uint32_t frac, inc;  // 16.16
    float gl, gr;        // gains, pan and velocity, with the int16 scale
    float env, dk;       // decay: gain and its factor per sample
    float lin;           // a fade: the gain's fall per sample (0: none)
    float ilen;          // 1 / len
    int32_t wait;        // samples before it starts, in its first block
    uint8_t group;
    bool on;
};
inline float g_vel_gain(int v) { const float u = (float)v * (1.0f / 127.0f); return 0.1f + 0.9f * u * u; }

// Drum polyphony (Nuno, 2026-12-17: "reduce the voice number"): at most
// kGMaxVoices pads sound at once and kGMaxFades voices fade at once, so the
// drums render at most 16 voices in a block whatever the input. Without it
// all 16 pads retriggered together put 32 voices in a block (16 sounding,
// 16 fading for 2 ms): 108-117 % DSP on the board.
const int kGMaxVoices = 6;
const int kGMaxFades = 6;
struct GritDrums {
    GDVoice v[2 * kGPads];  // pad p, and its fade slot p + 16
    float buf[NUM_GGROUPS][2][kBlock];
    int max_main, max_fade;  // kGMaxVoices, kGMaxFades (16, 16: no limit; the reference test)
    void init() {
        for (int i = 0; i < 2 * kGPads; i++) v[i].on = false;
        max_main = kGMaxVoices;
        max_fade = kGMaxFades;
    }
    // Move the pad's playing voice to its fade slot, fading over n samples.
    void fade(int p, int n) {
        GDVoice &a = v[p];
        if (!a.on) return;
        GDVoice &f = v[p + kGPads];
        f = a;
        if (f.lin == 0.0f) f.lin = 1.0f / (float)n;
        a.on = false;
    }
    // How loud a voice is now, to choose what to steal: its gain and decay
    // times the part of its sample still to play (a drum sample decays over
    // its length: a heuristic, not a measurement).
    // Non-negative (every factor is: pos <= len), so compared as integer bits
    // (the order of non-negative floats; no float-compare stalls).
    static uint32_t level(const GDVoice &d) {
        const float g = g_bits(d.gl) > g_bits(d.gr) ? d.gl : d.gr;
        return g_bits(d.env * g * (float)(d.len - d.pos) * d.ilen);
    }
    // The limits, once a block after its triggers (render calls it first):
    // while more than max_main pads sound, the quietest fades (2 ms, as a
    // retrigger), or stops if it has not sounded yet (a hit of this block:
    // pos and frac still 0); then while more than max_fade voices fade, the
    // quietest stops (its gain already falling: the smallest step there is).
    // Each level is computed once; a choice is 16 integer compares. (Checked
    // in every trigger, three scans of all voices each, a palm on the 16 pads
    // cost 26,000 cycles in its block on the board.) A stolen pad whose fade
    // slot still holds its previous voice (struck again within 2 ms) cuts
    // that fade, as a retrigger does.
    void limit() {
        uint32_t lv[kGPads];
        int n = 0;
        for (int i = 0; i < kGPads; i++)
            if (v[i].on) { lv[i] = level(v[i]); n++; }
        for (; n > max_main; n--) {
            int q = -1;
            for (int i = 0; i < kGPads; i++)
                if (v[i].on && (q < 0 || lv[i] < lv[q])) q = i;
            if (v[q].pos == 0 && v[q].frac == 0) v[q].on = false;
            else fade(q, kGFadeN);
        }
        n = 0;
        for (int i = 0; i < kGPads; i++)
            if (v[kGPads + i].on) { lv[i] = level(v[kGPads + i]); n++; }
        for (; n > max_fade; n--) {
            int q = -1;
            for (int i = 0; i < kGPads; i++)
                if (v[kGPads + i].on && (q < 0 || lv[i] < lv[q])) q = i;
            v[kGPads + q].on = false;
        }
    }
    void trigger(const GritKit &k, int pad, int vel, int off, float tune, float dk) {
        if (pad < 0 || pad >= kGPads || !k.ok[pad]) return;
        const GrainSource s = k.src[pad];
        if (s.len < 2) return;
        fade(pad, kGFadeN);
        if (g_chokes_ohat(pad)) fade(GP_OHAT, kGChokeN);
        GDVoice &d = v[pad];
        d.data = s.data;
        d.len = s.len;
        d.ilen = 1.0f / (float)s.len;
        d.pos = 0;
        d.frac = 0;
        const float r = clampf(tune * (s.ratio > 0.0f ? s.ratio : 1.0f), 0.25f, 4.0f);
        d.inc = (uint32_t)(r * 65536.0f);
        const float g = g_vel_gain(vel) * (1.0f / 32768.0f);
        const float ang = 0.25f * kPi * (kGPadInfo[pad].pan + 1.0f);  // equal power
        d.gl = g * g_sin01(0.25f - ang * (1.0f / (2.0f * kPi)));  // cos(ang)
        d.gr = g * g_sin01(ang * (1.0f / (2.0f * kPi)));          // sin(ang)
        d.env = 1.0f;
        d.dk = dk;
        d.lin = 0.0f;
        d.wait = off;
        d.group = kGPadInfo[pad].group;
        d.on = true;
    }
    // The voices into the group buffers (overwritten).
    void render() {
        limit();
        for (int g = 0; g < NUM_GGROUPS; g++)
            for (int c = 0; c < 2; c++)
                for (int i = 0; i < kBlock; i++) buf[g][c][i] = 0.0f;
        for (int n = 0; n < 2 * kGPads; n++) {
            GDVoice &d = v[n];
            if (!d.on) continue;
            float *L = buf[d.group][0], *R = buf[d.group][1];
            const int16_t *src = d.data;
            int32_t pos = d.pos;
            uint32_t frac = d.frac;
            const uint32_t inc = d.inc;
            float env = d.env, fg = 1.0f;
            const float dk = d.dk, lin = d.lin, gl = d.gl, gr = d.gr;
            const int32_t len = d.len;
            int i0 = d.wait;
            d.wait = 0;
            bool live = true;
            // Four loops, each the same arithmetic as the general one
            // (tests/grit_ref.h, bit-identical): with no fade fg stays 1 and
            // x * 1 = x; at rate 1 from frac 0, frac stays 0, and
            // a + (b - a) * 0 = a (a from an int16 is never -0). (Copying
            // the block's span from SDRAM first, with word reads, was slower
            // on the board: 784 against 651 cycles a voice-block.)
            // A fade's fg and lin are >= 0 (lin > 0): fg > lin compares as
            // their bits, with no FPU compare stall.
            if (lin != 0.0f && inc == 0x10000u && frac == 0) {
                const uint32_t ul = g_bits(lin);
                for (int i = i0; i < kBlock; i++) {
                    if (pos + 1 >= len) { live = false; break; }
                    const float x = (float)src[pos] * env * fg;
                    L[i] += gl * x;
                    R[i] += gr * x;
                    env *= dk;
                    fg = g_bits(fg) > ul ? fg - lin : 0.0f;  // a fade stops at 0, never past it
                    pos++;
                }
            } else if (lin != 0.0f) {
                const uint32_t ul = g_bits(lin);
                for (int i = i0; i < kBlock; i++) {
                    if (pos + 1 >= len) { live = false; break; }
                    const float a = (float)src[pos], b = (float)src[pos + 1];
                    const float x = (a + (b - a) * (float)(frac & 0xFFFFu) * (1.0f / 65536.0f)) * env * fg;
                    L[i] += gl * x;
                    R[i] += gr * x;
                    env *= dk;
                    fg = g_bits(fg) > ul ? fg - lin : 0.0f;
                    frac += inc;
                    pos += (int32_t)(frac >> 16);
                    frac &= 0xFFFFu;
                }
            } else if (inc == 0x10000u && frac == 0) {
                for (int i = i0; i < kBlock; i++) {
                    if (pos + 1 >= len) { live = false; break; }
                    const float x = (float)src[pos] * env;
                    L[i] += gl * x;
                    R[i] += gr * x;
                    env *= dk;
                    pos++;
                }
            } else {
                for (int i = i0; i < kBlock; i++) {
                    if (pos + 1 >= len) { live = false; break; }
                    const float a = (float)src[pos], b = (float)src[pos + 1];
                    const float x = (a + (b - a) * (float)(frac & 0xFFFFu) * (1.0f / 65536.0f)) * env;
                    L[i] += gl * x;
                    R[i] += gr * x;
                    env *= dk;
                    frac += inc;
                    pos += (int32_t)(frac >> 16);
                    frac &= 0xFFFFu;
                }
            }
            // the end of a fade or a decay: checked once a block
            if (lin != 0.0f) {
                d.env = env * fg;
                d.lin = fg > 0.0f ? lin / fg : lin;  // the same fall per sample, relative to the new env
                if (fg <= 0.0f) live = false;
            } else {
                d.env = env;
            }
            if (env < 1e-4f) live = false;
            d.pos = pos;
            d.frac = frac;
            d.on = live;
        }
    }
};

// ---- bass
const float kLog2_E = 1.44269504f;  // log2 e: one_pole_coef to 1/e (a time constant)
const float kGBassCutLo = 30.0f;    // Hz at CUTOFF 0
const float kGResMax = 4.4f;        // RESONANCE 1: Ladder4's k (it self-oscillates from 4)
const float kGReese = 0.004052f;    // 7 cents: 2^(7/1200) - 1, each saw of REESE
const float kGBassLvl = 0.45f;      // the oscillators' sum into the filter
const float kGAmpA = 0.0408f;       // amp envelope per sample: attack tau 0.5 ms (99 % in 2.3 ms)
const float kGAmpR = 0.0052f;       // release tau 4 ms
const float kGAccTau = 0.2f;        // s: an accent's pulse
const float kGAccLag = 0.03f;       // s: its sweep's lag
const float kGWaveXf = 1.0f / 240.0f;  // a wave change: 5 ms
struct GritBass {
    float p1, p2, ps;        // phases: the oscillator, REESE's second saw, the sub
    float pitch, target;     // semitones (MIDI note numbers)
    bool gate;
    float amp, envf, acc_pulse, acc_s;
    float acc_gain;          // 1, or the accent's level for this note
    GRamp accr, gainr, subr;  // gains that multiply the signal: ramped
    GRamp2 kr, compr, drr, dnr;  // the resonance, its level compensation, the drive and its: two poles (see GRamp2)
    float env_s, acc_os, lfo_s;  // the cutoff's depths, smoothed (tau 5 ms)
    Ladder4 lad;
    float G;                 // the filter coefficient at the end of the last block
    int wave, wave_old;
    float xf;                // the new wave's weight during a change (1: done)
    float cut_s;             // the smoothed knob part of the cutoff (octaves)
    bool primed;

    void init() {
        p1 = p2 = ps = 0.0f;
        pitch = target = 36.0f;
        gate = false;
        amp = envf = acc_pulse = acc_s = 0.0f;
        acc_gain = 1.0f;
        accr.init();
        gainr.init();
        subr.init(); kr.init(); compr.init(); drr.init(); dnr.init();
        env_s = acc_os = lfo_s = 0.0f;
        lad.init();
        G = 0.5f;
        wave = wave_old = GW_SAW;
        xf = 1.0f;
        cut_s = 0.0f;
        primed = false;
    }
    void event(const GNote &e, const GritParams &P) {
        if (e.type == GN_OFF) { gate = false; return; }
        target = (float)e.note;
        acc_gain = 1.0f + 0.7f * P.accent * (float)e.accent;
        if (e.accent) acc_pulse = 1.0f;
        if (amp < 0.02f) { accr.cur = acc_gain; accr.step = 0.0f; }  // near silence: the level jumps (a step of at most 0.7 x 0.02 of the signal)
        if (e.type == GN_ON || !gate) {  // a new note: envelopes from their start, the pitch at once
            pitch = target;
            envf = 1.0f;
        }
        gate = true;
    }
    // The wave w over the block from phases a (and b, REESE's second saw)
    // into o: one plain loop per wave (a switch inside the sample loop would
    // be unswitched by -O3 into copies of the whole voice loop, ladder and
    // all). The same values as the per-sample code: g_saw, g_square and
    // g_wrap are q_saw, q_pulse(., 1/2, .) and the "p -= 1 if p >= 1" wrap.
    static void osc_block(int w, float a, float b, float dt1, float idt1, float dt2, float idt2, float *o) {
        switch (w) {
        case GW_SQUARE:
            for (int i = 0; i < kBlock; i++) { o[i] = g_square(a, idt1); a = g_wrap(a + dt1); }
            break;
        case GW_SINE:
            for (int i = 0; i < kBlock; i++) { o[i] = g_sin01(a); a = g_wrap(a + dt1); }
            break;
        case GW_REESE:
            for (int i = 0; i < kBlock; i++) {
                o[i] = 0.5f * (g_saw(a, idt1) + g_saw(b, idt2));
                a = g_wrap(a + dt1);
                b = g_wrap(b + dt2);
            }
            break;
        default:
            for (int i = 0; i < kBlock; i++) { o[i] = g_saw(a, idt1); a = g_wrap(a + dt1); }
            break;
        }
    }
    // One block into out (overwritten), the block's note events applied at
    // their offsets. Silent (no gate, no event, the envelope below 1e-5,
    // -100 dB) the voice pauses: oscillators and filter keep their state
    // together, so a note resumes from a consistent state, from amp 0.
    void render(const GritParams &P, const GBlock &blk, float *out) {
        // per block: the glide, the envelopes, the cutoff
        if (P.wave != wave && P.wave >= 0 && P.wave < NUM_GWAVES) {
            wave_old = xf < 1.0f ? wave_old : wave;  // mid-change: keep fading from the oldest
            wave = P.wave;
            xf = 0.0f;
        }
        const float cg = P.glide_s > 0.0f ? one_pole_coef(P.glide_s, kControlRate, kLog2_100) : 1.0f;
        pitch += cg * (target - pitch);
        envf -= envf * one_pole_coef(P.decay_s, kControlRate, kLog2_E);
        acc_pulse -= acc_pulse * one_pole_coef(kGAccTau, kControlRate, kLog2_E);
        acc_s += one_pole_coef(kGAccLag, kControlRate, kLog2_E) * (acc_pulse - acc_s);
        const float k_t = kGResMax * clampf(P.res, 0.0f, 1.0f);
        if (!primed) {
            cut_s = P.cut_oct; env_s = P.env_oct; acc_os = P.acc_oct; lfo_s = P.lfo_oct;
            primed = true;
        }
        cut_s += kGSlew * (P.cut_oct - cut_s);
        env_s += kGSlew * (P.env_oct - env_s);
        acc_os += kGSlew * (P.acc_oct - acc_os);
        lfo_s += kGSlew * (P.lfo_oct - lfo_s);
        const float lfo = g_sin01(P.lfo_ph < 0.0f ? 0.0f : P.lfo_ph);
        const float oct = cut_s + env_s * envf + acc_os * acc_s + lfo_s * lfo;
        const float G1 = q_G(kGBassCutLo * fast_exp2(clampf(oct, -1.0f, 9.5f)));
        const float dG = (G1 - G) * (1.0f / kBlock);
        kr.block(k_t);  // k moves per sample: Ladder4's output depends on k at once (zero-delay feedback), so a k step per block stepped it
        const float ilim = 1.0f / lad.lim;
        compr.block(1.0f + 0.3f * k_t);  // part of the ladder's bass loss at high resonance (assumed)
        const float sub_t = clampf(P.sub, 0.0f, 1.0f);
        subr.block(sub_t);
        const bool sub_idle = subr.idle(sub_t);
        const float drive = clampf(P.drive, 0.0f, 1.0f), dr_t = 1.0f + 9.0f * drive * drive;
        drr.block(dr_t);
        dnr.block(1.0f / fast_sqrt(dr_t));
        accr.block(acc_gain);
        gainr.block(P.bass_gain);
        if (!gate && blk.nnotes == 0 && g_bits(amp) < g_bits(1e-5f)) {  // amp >= 0 always
            amp = 0.0f;
            for (int i = 0; i < kBlock; i++) out[i] = 0.0f;
            G = G1;
            accr.end(); gainr.end(); subr.end(); kr.end(); compr.end(); drr.end(); dnr.end();
            return;
        }
        const float f = 440.0f * fast_exp2((pitch + P.bend_st - 69.0f) * (1.0f / 12.0f));
        const float dt = clampf(f / kSampleRate, 1e-6f, kQMaxDt);
        const bool reese = wave == GW_REESE || (xf < 1.0f && wave_old == GW_REESE);
        const float dt1 = reese ? dt * (1.0f - kGReese) : dt;
        const float dt2 = clampf(dt * (1.0f + kGReese), 1e-6f, kQMaxDt);
        const float dts = 0.5f * dt;
        const float idt1 = 1.0f / dt1, idt2 = 1.0f / dt2, idts = 1.0f / dts;
        // the oscillators, the wave change's crossfade and the sub into ob
        float ob[kBlock];
        osc_block(wave, p1, p2, dt1, idt1, dt2, idt2, ob);
        if (xf < 1.0f) {
            float o2[kBlock];
            osc_block(wave_old, p1, p2, dt1, idt1, dt2, idt2, o2);
            for (int i = 0; i < kBlock; i++) {
                ob[i] = xf * ob[i] + (1.0f - xf) * o2[i];
                xf += kGWaveXf;
                if (xf > 1.0f) xf = 1.0f;
            }
        }
        for (int i = 0; i < kBlock; i++) { p1 = g_wrap(p1 + dt1); p2 = g_wrap(p2 + dt2); }
        if (!sub_idle) {  // idle, it would add 0 x pulse: nothing
            for (int i = 0; i < kBlock; i++) { ob[i] += subr.at(i) * g_square(ps, idts); ps = g_wrap(ps + dts); }
        } else {
            for (int i = 0; i < kBlock; i++) ps = g_wrap(ps + dts);
        }
        int e = 0;
        float g = G;
        for (int i = 0; i < kBlock; i++) {
            while (e < blk.nnotes && blk.note[e].off <= i) event(blk.note[e++], P);
            g += dG;
            { const float kk = kr.at(i); lad.k = kk; lad.kl = kk * ilim; }  // set_k(kk) without its division (kk >= 0: a smoothing of k_t >= 0)
            float y = lad.process(kGBassLvl * compr.at(i) * ob[i], g);
            y = g_tanh(drr.at(i) * y) * dnr.at(i);
            amp += (gate ? kGAmpA : kGAmpR) * ((gate ? 1.0f : 0.0f) - amp);
            out[i] = y * amp * accr.at(i) * gainr.at(i);
        }
        while (e < blk.nnotes) event(blk.note[e++], P);  // (offsets are below kBlock)
        G = G1;
        accr.end(); gainr.end(); subr.end(); kr.end(); compr.end(); drr.end(); dnr.end();
    }
};

// ---- the mix
const size_t kGReverbBytes = 32768 * sizeof(uint16_t);  // FxEngine<32768, FORMAT_16_BIT>
const int32_t kGDelayLen = 96000;  // 2 s
const int kGFlangeLen = 512;       // 10.7 ms
const float kGBoostHz = 90.0f;
// A stereo delay with one time for both sides: freak::Delay's
// (lib/freak_dsp.h) clamps, slew (kDelaySlew), feedback low-pass and
// return value, run a block at a time. The differences, all for the board's
// cycles: the clamps once a block; the slew's clamp only when it can bind
// (below); the read point as integer and fraction with integer wraps
// (Delay's float position keeps only 1/128 sample at n = 96000).
struct GDelay2 {
    float *b[2];
    int32_t n, w;
    float lp[2], t;  // t: the delay in samples (negative until the first block)
    void init(float *ml, float *mr, int32_t len) {
        b[0] = ml; b[1] = mr;
        n = len;
        w = 0;
        lp[0] = lp[1] = 0.0f;
        t = -1.0f;
        for (int c = 0; c < 2; c++)
            if (b[c])
                for (int32_t i = 0; i < n; i++) b[c][i] = 0.0f;
    }
    // Invariant: 1 <= t <= n - 2. It starts at a target in [1, n - 2] and
    // each step moves it towards the current target, never past it (a step
    // is at most the fraction 0.0005 of the distance), so it stays in the
    // hull of values in [1, n - 2]. Then ti = floor(t) is in [1, n - 2], and
    // the two positions read, w - ti - 1 and w - ti (mod n), are neither w
    // (written this sample) nor out of range.
    void block(const float *inl, const float *inr, float delay, float fb, float *ol, float *orr) {
        if (!b[0] || !b[1]) {
            for (int i = 0; i < kBlock; i++) ol[i] = orr[i] = 0.0f;
            return;
        }
        const float target = clampf(delay, 1.0f, (float)(n - 2));
        const float g = clampf(fb, 0.0f, 0.95f);
        if (t < 0.0f) t = target;
        // |target - t| < 499 at the block's start: it only shrinks (each step
        // multiplies it by 1 - 0.0005), so the step 0.0005 |target - t| stays
        // below 0.25 = kDelaySlew all block and the clamp cannot bind.
        const float dd = target - t;
        const bool free = dd < 499.0f && dd > -499.0f;
        float *L = b[0], *R = b[1];
        float l0 = lp[0], l1 = lp[1], tt = t;
        int32_t ww = w;
        for (int i = 0; i < kBlock; i++) {
            if (free) tt += 0.0005f * (target - tt);
            else tt += clampf(0.0005f * (target - tt), -kDelaySlew, kDelaySlew);
            const int32_t ti = (int32_t)tt;  // floor: tt >= 1
            const float u = 1.0f - (tt - (float)ti);  // the read point w - tt = (w - ti - 1) + u, u in (0, 1]
            int32_t i0 = ww - ti - 1;
            if (i0 < 0) i0 += n;
            int32_t i1 = i0 + 1;
            if (i1 >= n) i1 = 0;
            const float yl = L[i0] + u * (L[i1] - L[i0]);
            const float yr = R[i0] + u * (R[i1] - R[i0]);
            l0 += 0.35f * (yl - l0);
            l1 += 0.35f * (yr - l1);
            L[ww] = inl[i] + g * l0;
            R[ww] = inr[i] + g * l1;
            ol[i] = yl;
            orr[i] = yr;
            if (++ww >= n) ww = 0;
        }
        lp[0] = l0; lp[1] = l1;
        t = tt;
        w = ww;
    }
};

struct GritEngine {
    GritDrums drums;
    GritBass bass;
    // drum bus filter (Simper's TPT SVF, low-pass), left and right
    float ic1[2], ic2[2];
    float dcut_s, dres_s;
    bool dprimed;
    // crush
    float hold[2];
    uint32_t hph;
    // flanger
    float fl[2][kGFlangeLen];
    int32_t fw;
    float fph, fmix, ffb;  // the LFO phase, the mix and the feedback (both smoothed)
    // low boost, dirt, master, sends
    float lp[2];
    GRamp gr[NUM_GGROUPS], boostr, dmixr, ddrvr, ddnr, masterr, dsendr, bsendr;
    GDelay2 dly;
    elements::Reverb *rev;
    float wet_d, wet_r;
    float click_env, click_ph, click_hz;
    float dbus[2][kBlock], bbuf[kBlock], rl[kBlock], rr[kBlock];

    // mem_l, mem_r: kGDelayLen floats each (or null); r: an initialised
    // reverb (or null).
    void init(float *mem_l, float *mem_r, elements::Reverb *r) {
        drums.init();
        bass.init();
        for (int c = 0; c < 2; c++) { ic1[c] = ic2[c] = 0.0f; hold[c] = 0.0f; lp[c] = 0.0f; }
        dcut_s = 10.0f; dres_s = 0.0f;
        dprimed = false;
        hph = 0;
        for (int c = 0; c < 2; c++)
            for (int i = 0; i < kGFlangeLen; i++) fl[c][i] = 0.0f;
        fw = 0;
        fph = 0.0f; fmix = 0.0f; ffb = 0.0f;
        for (int g = 0; g < NUM_GGROUPS; g++) gr[g].init();
        boostr.init(); dmixr.init(); ddrvr.init(); ddnr.init(); masterr.init(); dsendr.init(); bsendr.init();
        dly.init(mem_l, mem_r, kGDelayLen);
        rev = r;
        wet_d = wet_r = 0.0f;
        click_env = 0.0f; click_ph = 0.0f; click_hz = 1000.0f;
    }

    void render(const GritKit &kit, const GritBus &b, float *outl, float *outr) {
        const GritParams &P = b.P;
        const GBlock &o = b.out;
        // ---- drums
        GRIT_MARK(11);
        for (int h = 0; h < o.nhits; h++) {
            const GHit &x = o.hit[h];
            if (x.pad < kGPads) drums.trigger(kit, x.pad, x.vel, x.off, P.tune[x.pad], P.dk[x.pad]);
        }
        GRIT_MARK(0);
        drums.render();
        GRIT_MARK(1);
        for (int g = 0; g < NUM_GGROUPS; g++) gr[g].block(P.group_gain[g]);
        for (int i = 0; i < kBlock; i++) {
            float l = 0.0f, r = 0.0f;
            for (int g = 0; g < NUM_GGROUPS; g++) {
                const float a = gr[g].at(i);
                l += a * drums.buf[g][0][i];
                r += a * drums.buf[g][1][i];
            }
            dbus[0][i] = l;
            dbus[1][i] = r;
        }
        for (int g = 0; g < NUM_GGROUPS; g++) gr[g].end();
        GRIT_MARK(2);
        // the kit's low-pass: coefficients once a block from the smoothed
        // cutoff and resonance (the states stay continuous)
        if (!dprimed) { dcut_s = P.dcut_oct; dres_s = P.dres; dprimed = true; }
        dcut_s += kGSlew * (P.dcut_oct - dcut_s);
        dres_s += kGSlew * (P.dres - dres_s);
        {
            const float gq = q_g(clampf(20.0f * fast_exp2(dcut_s), 20.0f, 18000.0f));
            const float kq = 1.4142f - 1.3142f * clampf(dres_s, 0.0f, 1.0f);  // damping sqrt 2 (Butterworth) .. 0.1 (Q 10)
            const float a1 = 1.0f / (1.0f + gq * (gq + kq)), a2 = gq * a1, a3 = gq * a2;
            for (int c = 0; c < 2; c++) {
                float s1 = ic1[c], s2 = ic2[c];
                float *x = dbus[c];
                for (int i = 0; i < kBlock; i++) {
                    const float v3 = x[i] - s2;
                    const float v1 = a1 * s1 + a2 * v3;
                    const float v2 = s2 + a2 * s1 + a3 * v3;
                    s1 = 2.0f * v1 - s1;
                    s2 = 2.0f * v2 - s2;
                    x[i] = v2;
                }
                ic1[c] = s1;
                ic2[c] = s2;
            }
        }
        GRIT_MARK(3);
        // crush: fewer bits (rounding by the float trick: x + 1.5 2^23 - 1.5
        // 2^23 rounds x to an integer for |x| < 2^22), then held samples
        if (P.crush_bits > 0.0f) {
            const float q = fast_exp2(P.crush_bits - 1.0f), iq = 1.0f / q;
            for (int c = 0; c < 2; c++)
                for (int i = 0; i < kBlock; i++) {
                    const float y = clampf(dbus[c][i], -64.0f, 64.0f) * q;  // |y| < 2^17: the trick is exact
                    dbus[c][i] = ((y + 12582912.0f) - 12582912.0f) * iq;
                }
        }
        if (P.crush_hold > 1.001f) {
            const uint32_t inc = (uint32_t)(4294967295.0f / clampf(P.crush_hold, 1.0f, 64.0f));
            for (int i = 0; i < kBlock; i++) {
                const uint32_t n = hph + inc;
                if (n < hph) { hold[0] = dbus[0][i]; hold[1] = dbus[1][i]; }  // the accumulator wrapped: a new sample
                hph = n;
                dbus[0][i] = hold[0];
                dbus[1][i] = hold[1];
            }
        } else {
            hold[0] = dbus[0][kBlock - 1];
            hold[1] = dbus[1][kBlock - 1];
        }
        GRIT_MARK(4);
        // flanger: 1 .. 4 ms swept by a sine, feedback 0.5 (in and out with
        // the mix), the right side a quarter cycle on; mixed in by FLANGER
        // (smoothed per sample). The sweep is computed at the block's ends
        // and linear between: the delay D(phase) = 48 (1 + 3 m) samples with
        // m = (1 + sin)/2 has |D''| <= 72 (2 pi 10 Hz / 48 kHz)^2 per sample^2
        // at 10 Hz, so the chord is within 16^2 / 8 x 1.24e-4 < 4e-3 samples.
        // The line is 512 = 2^9 long: positions wrap by a mask; the read point
        // fw - d + 512 lies in (fw + 320, fw + 464], always positive.
        {
            const float target = clampf(P.flanger, 0.0f, 1.0f);
            if (target > 0.0f || fmix > 1e-5f || ffb > 1e-5f) {
                const float fi = clampf(P.flange_hz, 0.01f, 10.0f) / kSampleRate;
                float fph1 = fph + fi * (float)kBlock;
                if (fph1 >= 1.0f) fph1 -= 1.0f;
                float d0[2], dd[2];
                for (int c = 0; c < 2; c++) {
                    const float a = c ? g_wrap(fph + 0.25f) : fph, z = c ? g_wrap(fph1 + 0.25f) : fph1;
                    const float da = 48.0f * (1.0f + 3.0f * (0.5f + 0.5f * g_sin01(a)));
                    const float dz = 48.0f * (1.0f + 3.0f * (0.5f + 0.5f * g_sin01(z)));
                    d0[c] = da;
                    dd[c] = (dz - da) * (1.0f / kBlock);
                }
                const float fbt = target > 0.0f ? 0.5f : 0.0f;
                for (int i = 0; i < kBlock; i++) {
                    fmix += 0.002f * (target - fmix);
                    ffb += 0.002f * (fbt - ffb);  // written into the line: a step there is heard d later
                    for (int c = 0; c < 2; c++) {
                        const float rp = (float)(fw + kGFlangeLen) - (d0[c] + dd[c] * (float)i);
                        const int32_t j = (int32_t)rp;
                        const float fr = rp - (float)j;
                        const int32_t j0 = j & (kGFlangeLen - 1), j1 = (j + 1) & (kGFlangeLen - 1);
                        const float y = fl[c][j0] + fr * (fl[c][j1] - fl[c][j0]);
                        fl[c][fw] = dbus[c][i] + ffb * y;
                        dbus[c][i] += fmix * y;
                    }
                    fw = (fw + 1) & (kGFlangeLen - 1);
                }
                fph = fph1;
            } else {
                for (int i = 0; i < kBlock; i++) {  // keep the line current, so a flanger switched in starts from the signal
                    fl[0][fw] = dbus[0][i];
                    fl[1][fw] = dbus[1][i];
                    fw = (fw + 1) & (kGFlangeLen - 1);
                }
                fmix = ffb = 0.0f;
            }
        }
        GRIT_MARK(5);
        // ---- bass
        bass.render(P, o, bbuf);
        GRIT_MARK(6);
        // ---- the sends and the delay
        dsendr.block(P.drum_send);
        bsendr.block(P.bass_send);
        float fxl[kBlock], fxr[kBlock], el[kBlock], er[kBlock];
        for (int i = 0; i < kBlock; i++) {
            const float ds = dsendr.at(i), bs = bsendr.at(i);
            fxl[i] = ds * dbus[0][i] + bs * bbuf[i];
            fxr[i] = ds * dbus[1][i] + bs * bbuf[i];
        }
        dsendr.end(); bsendr.end();
        dly.block(fxl, fxr, P.delay_t * kSampleRate, P.delay_fb, el, er);
        GRIT_MARK(7);
        // ---- low boost, dirt
        const float boost = fast_exp2(clampf(P.boost_db, 0.0f, 12.0f) * (1.0f / 6.0206f)) - 1.0f;  // G - 1
        boostr.block(boost);
        const float dirt = clampf(P.dirt, 0.0f, 1.0f);
        const float dm_t = dirt * 3.0f > 1.0f ? 1.0f : dirt * 3.0f, dd_t = 1.0f + 7.0f * dirt * dirt;
        dmixr.block(dm_t);
        const bool clean = dmixr.idle(dm_t);  // the mix weight is 0 all block: y = x
        ddrvr.block(dd_t);
        ddnr.block(1.0f / fast_sqrt(dd_t));  // the drive's level compensation, ramped as the drive
        const float cb = 1.0f - fast_exp2(-2.0f * kPi * kGBoostHz / kSampleRate * 1.44269504f);  // one-pole at 90 Hz
        float lp0 = lp[0], lp1 = lp[1];
        for (int i = 0; i < kBlock; i++) {
            const float bb = bbuf[i], bg = boostr.at(i);
            const float y0 = dbus[0][i] + bb, y1 = dbus[1][i] + bb;
            lp0 += cb * (y0 - lp0);
            lp1 += cb * (y1 - lp1);
            outl[i] = y0 + bg * lp0;
            outr[i] = y1 + bg * lp1;
        }
        lp[0] = lp0; lp[1] = lp1;
        if (!clean)
            for (int i = 0; i < kBlock; i++) {
                const float m = dmixr.at(i), d = ddrvr.at(i), dn = ddnr.at(i);
                outl[i] += m * (g_tanh(d * outl[i]) * dn - outl[i]);
                outr[i] += m * (g_tanh(d * outr[i]) * dn - outr[i]);
            }
        boostr.end(); dmixr.end(); ddrvr.end(); ddnr.end();
        for (int i = 0; i < kBlock; i++) {
            rl[i] = fxl[i] + 0.5f * el[i];
            rr[i] = fxr[i] + 0.5f * er[i];
            wet_d += 0.002f * (P.delay_level - wet_d);
            outl[i] += wet_d * el[i];
            outr[i] += wet_d * er[i];
        }
        GRIT_MARK(8);
        if (rev) {
            rev->set_amount(1.0f);
            rev->set_input_gain(0.5f);
            rev->set_time(0.35f + 0.6f * clampf(P.rev_time, 0.0f, 1.0f));
            rev->set_diffusion(0.7f);
            rev->set_lp(0.7f);
            rev->Process(rl, rr, kBlock);
            for (int i = 0; i < kBlock; i++) {
                wet_r += 0.002f * (P.rev_level - wet_r);
                outl[i] += wet_r * rl[i];
                outr[i] += wet_r * rr[i];
            }
        }
        GRIT_MARK(9);
        // ---- click, master, the output knee
        if (o.click) {
            click_env = 1.0f;
            click_hz = o.click == 2 ? 1600.0f : 1000.0f;
            click_ph = 0.0f;
        }
        if (click_env > 1e-4f) {  // tested once a block: a block starting above 1e-4 ends above 0.98e-4, so the click stops at under 0.25 x 1.02e-4 < 2.6e-5 (-92 dB)
            const float cdecay = 0.99896f;  // e^(-1/(0.02 fs)): 20 ms
            const float ci = click_hz / kSampleRate;
            for (int i = 0; i < kBlock; i++) {
                const float c = 0.25f * click_env * g_sin01(click_ph);
                click_ph = g_wrap(click_ph + ci);
                click_env *= cdecay;
                outl[i] += c;
                outr[i] += c;
            }
        }
        masterr.block(P.master);
        for (int i = 0; i < kBlock; i++) {
            const float mg = masterr.at(i);
            outl[i] = g_knee(mg * outl[i], 0.8f, 0.199f, 1.0f / 0.199f);
            outr[i] = g_knee(mg * outr[i], 0.8f, 0.199f, 1.0f / 0.199f);
        }
        masterr.end();
        GRIT_MARK(10);
    }
};

}  // namespace freak

#endif
