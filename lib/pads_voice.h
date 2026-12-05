// pads_voice.h: the voices of the pads patch. Each plays the table of its
// octave (lib/pads_build.h) at the key's pitch, two read positions half a
// table apart for left and right (the random phases make them unrelated, a
// wide stereo image from one table), with an amp envelope, a filter
// envelope, a stereo state-variable filter and glide.
//
// Tables change under the voices: the builder (a thread on the board,
// objects/pads_build.axo) writes a new table into the buffer the voices are
// not playing, then publishes it (front[o], then gen[o] + 1). A sounding
// voice that sees gen[o] change crossfades from the old table to the new
// one in kPadXf samples (43 ms), so turning a BUILD knob morphs held notes
// without a click; the builder leaves a buffer alone for kPadRewriteMs
// after it stopped being the front one, so no voice is still reading it.
// A voice also crossfades to the next table when its pitch (glide, bend,
// the pads) leaves its table's range by more than kPadSwitchSt semitones,
// which keeps every table's content below 20 kHz.
//
// The read: a 32-bit phase whose top 17 bits index the table (2^17
// samples) and whose low 15 bits are the fraction, so the loop wraps by
// itself; linear interpolation. Header-only, C++11, every struct a POD.
#ifndef PADS_VOICE_H
#define PADS_VOICE_H

#include <stdint.h>

#include "pads_build.h"

namespace freak {

const int kPadVoices = 5;             // board, 2026-12-05, every voice re-struck together (each crossfading): 5 voices 85 %, 6 voices 95 %; held: 5 64 %, 6 68.5 %; 8 voices about 110 % (composed)
const int32_t kPadXf = 2048;          // crossfade, samples
// A crossfading voice reads two tables: 4914 cycles a block against 2919
// (board, 2026-12-05). So a rebuild starts at most kPadMaxFades new
// crossfades at once across the voices; a voice whose table was rebuilt
// waits (still reading its old buffer, which stays valid) until fewer run,
// but never more than kPadMaxWait blocks. A key or an octave change always
// switches at once (and counts). The builder must leave the old buffer
// alone until the last voice has left it: a voice sees the publication
// within a block, switches at the latest when wait reaches kPadMaxWait
// (block 257), and its crossfade reads the old buffer for kPadXf / kBlock =
// 128 more: at most 386 blocks = 128.7 ms < kPadRewriteMs.
const int kPadMaxFades = 2;
const int kPadMaxWait = 256;          // blocks (85 ms)
const uint32_t kPadRewriteMs = 200;   // > 386 blocks = 128.7 ms (above)
const float kPadLevel = 0.3f;         // per voice; tables at RMS 0.2

// Shared between the builder and the voices: one per patch, as the buses.
struct PadTables {
    int16_t *tab[2][kPadOct];          // two buffers per octave (SDRAM on the board)
    Cpx *work;                         // kPadM complex values for the builder
    float *sintab;                     // kPadN / 4 + 1
    volatile int8_t front[kPadOct];    // the buffer the voices play; -1 before the first build
    volatile uint32_t gen[kPadOct];    // +1 at each publication
    uint32_t pub_t[kPadOct];           // builder: when octave o was last published (system ticks)
    volatile bool go;                  // the first DSP tick has run (the board's builder waits for it)
    volatile uint8_t status;           // PADT_*
    volatile uint32_t builds, last_ms, ms_spec, ms_fft, ms_conv;  // statistics for the log
    volatile int8_t last_oct;
    volatile uint32_t oct_done;        // tables published since the patch started
    float base[kPadOct];               // pad_base_pitch(o), computed once
};
enum { PADT_WAIT, PADT_OK, PADT_NO_MEM };
static PadTables g_padtab;
inline PadTables &padtab() { return g_padtab; }

// Before the voices or the builder use T: no tables yet, the base pitches;
// the memory pointers are set by the caller (pads_build.axo: SDRAM).
inline void pad_tables_init(PadTables &T) {
    for (int o = 0; o < kPadOct; o++) {
        T.front[o] = -1;
        T.gen[o] = 0;
        T.pub_t[o] = 0;
        T.base[o] = pad_base_pitch(o);
    }
    T.go = false;
    T.status = PADT_WAIT;
    T.builds = T.last_ms = T.ms_spec = T.ms_fft = T.ms_conv = 0;
    T.last_oct = -1;
    T.oct_done = 0;
}

// Builder side: after writing table o into tab[back][o], make it the front.
inline int pad_back(const PadTables &T, int o) { return T.front[o] < 0 ? 0 : 1 - T.front[o]; }
inline void pad_publish(PadTables &T, int o, int buf) {
    __asm__ volatile("" ::: "memory");  // the samples before the pointer
    T.front[o] = (int8_t)buf;
    __asm__ volatile("" ::: "memory");  // the pointer before the generation
    T.gen[o] = T.gen[o] + 1;
}
inline const int16_t *pad_front(const PadTables &T, int o) {
    const int f = T.front[o];
    return f < 0 ? 0 : T.tab[f][o];
}

// Per block, from the controller (lib/pads_ctl.h). The one-pole
// coefficients of the envelopes and the glide are the controller's: every
// voice would compute the same ones (a division and an exp2 each).
struct PadParams {
    float amp_a, amp_d, amp_s, amp_r;  // s, s, level, s
    float f_a, f_d, f_s, f_r;          // the filter envelope
    float amp_ca, amp_cd, amp_cr;      // one_pole_coef of amp_a (ratio 6), amp_d, amp_r (ratio 100)
    float f_ca, f_cd, f_cr;            // the same for the filter envelope
    float cutoff_oct;                  // cutoff = 20 Hz * 2^oct (LFO and pads applied)
    float q;                           // 0.5 .. 20
    float env_oct;                     // filter envelope -> cutoff, -5 .. +5 octaves
    int fmode;                         // 0 LP, 1 BP, 2 HP
    bool keytrack, velocity, glide;
    float glide_t;                     // s
    float glide_c;                     // one_pole_coef(glide_t) with GLIDE on, else 1 (a jump)
    float pitch_mod;                   // semitones: bend, vibrato, pads
    float width;                       // 0 mono .. 1 full stereo
    float level;                       // per voice (tremolo applied)
};

// The coefficients of PadParams from its times (the controller calls it
// when a control changes; compiled for size, as the controller).
__attribute__((optimize("Os"))) inline void pad_coefs(PadParams &P) {
    P.amp_ca = one_pole_coef(P.amp_a, kControlRate, kLog2_6);
    P.amp_cd = one_pole_coef(P.amp_d, kControlRate, kLog2_100);
    P.amp_cr = one_pole_coef(P.amp_r, kControlRate, kLog2_100);
    P.f_ca = one_pole_coef(P.f_a, kControlRate, kLog2_6);
    P.f_cd = one_pole_coef(P.f_d, kControlRate, kLog2_100);
    P.f_cr = one_pole_coef(P.f_r, kControlRate, kLog2_100);
    P.glide_c = P.glide ? one_pole_coef(P.glide_t, kControlRate, kLog2_100) : 1.0f;
}

// freak's Env (lib/freak_dsp.h) without the cycle mode, from coefficients:
// the same segments and the same arithmetic, so the same output.
struct PadEnv {
    float x;
    int stage;
    bool gate;
    void init() { x = 0.0f; stage = Env::IDLE; gate = false; }
    float tick(bool g, float ca, float cd, float s, float cr) {
        if (g && !gate) stage = Env::ATTACK;
        if (!g && gate) stage = Env::RELEASE;
        gate = g;
        switch (stage) {
        case Env::ATTACK:
            x += ca * (1.2f - x);
            if (x >= 1.0f) { x = 1.0f; stage = Env::DECAY; }
            break;
        case Env::DECAY:
            x += cd * (s - x);
            if (absf(x - s) < 1e-4f) { x = s; stage = Env::SUSTAIN; }
            break;
        case Env::SUSTAIN:
            x = s;
            break;
        case Env::RELEASE:
            x += cr * (0.0f - x);
            if (x < 1e-5f) { x = 0.0f; stage = Env::IDLE; }
            break;
        default:
            x = 0.0f;
        }
        return x;
    }
};

inline int pad_oct_for(float pitch) {
    int o = (int)((pitch - 24.0f) * (1.0f / 12.0f) + 64.0f) - 64;  // floor
    return o < 0 ? 0 : (o >= kPadOct ? kPadOct - 1 : o);
}

struct PadSrc {
    const int16_t *t;  // 0: silence (not built yet)
    uint32_t ph, inc;
    int oct;
};

// The filter for one block: the TPT state-variable filter of freak's Svf
// (lib/freak_dsp.h), its three outputs mixed by the mode instead of
// branched on: LP = v2, BP = k v1, HP = v0 - k v1 - v2, so out = m0 v0 +
// m1 v1 + m2 v2 with (m0, m1, m2) = (0, 0, 1), (0, k, 0), (1, -k, -1).
struct PadFilt {
    float a1, a2, a3, m0, m1, m2;
};
inline PadFilt pad_filt(float fc, float q, int mode) {
    Svf s;
    s.set(fc, q);
    PadFilt f;
    f.a1 = s.a1; f.a2 = s.a2; f.a3 = s.a3;
    f.m0 = mode == 2 ? 1.0f : 0.0f;
    f.m1 = mode == 1 ? s.k : (mode == 2 ? -s.k : 0.0f);
    f.m2 = mode == 0 ? 1.0f : (mode == 2 ? -1.0f : 0.0f);
    return f;
}

// One block of a voice, everything hot in locals (stores to L and R could
// alias the voice's members and force reloads otherwise): read left (at
// the phase) and right (half a table further) with linear interpolation, the
// crossfade when XF, the width, the stereo filter, the gain ramp.
// st: the filter states {l1, l2, r1, r2}, updated.
template <bool XF>
inline void pad_block(PadSrc &c, PadSrc &o, float wc, float dwc, float wo, float dwo, const PadFilt &f,
                      float wp, float wm, float g, float dg, float *st, float *L, float *R) {
    const uint32_t mask = kPadN - 1, half = kPadN / 2;
    const int16_t *tc = c.t, *to = o.t;
    uint32_t pc = c.ph, po = o.ph;
    const uint32_t ic = c.inc, io = o.inc;
    float l1 = st[0], l2 = st[1], r1 = st[2], r2 = st[3];
    const float a1 = f.a1, a2 = f.a2, a3 = f.a3, m0 = f.m0, m1 = f.m1, m2 = f.m2;
    for (int i = 0; i < kBlock; i++) {
        uint32_t i0 = pc >> 15, i1 = (i0 + 1) & mask;
        float fr = (float)(pc & 0x7FFF) * (1.0f / 32768.0f);
        float a0 = (float)tc[i0], b0 = (float)tc[i0 ^ half];
        float a = a0 + fr * ((float)tc[i1] - a0), b = b0 + fr * ((float)tc[i1 ^ half] - b0);
        pc += ic;
        if (XF) {
            a *= wc; b *= wc;
            i0 = po >> 15; i1 = (i0 + 1) & mask;
            fr = (float)(po & 0x7FFF) * (1.0f / 32768.0f);
            a0 = (float)to[i0]; b0 = (float)to[i0 ^ half];
            a += wo * (a0 + fr * ((float)to[i1] - a0));
            b += wo * (b0 + fr * ((float)to[i1 ^ half] - b0));
            po += io;
            wc += dwc; wo += dwo;
        }
        const float xl = wp * a + wm * b, xr = wm * a + wp * b;
        float v3 = xl - l2;
        float v1 = a1 * l1 + a2 * v3, v2 = l2 + a2 * l1 + a3 * v3;
        l1 = 2.0f * v1 - l1; l2 = 2.0f * v2 - l2;
        const float yl = m0 * xl + m1 * v1 + m2 * v2;
        v3 = xr - r2;
        v1 = a1 * r1 + a2 * v3; v2 = r2 + a2 * r1 + a3 * v3;
        r1 = 2.0f * v1 - r1; r2 = 2.0f * v2 - r2;
        const float yr = m0 * xr + m1 * v1 + m2 * v2;
        g += dg;
        L[i] += g * yl;
        R[i] += g * yr;
    }
    c.ph = pc;
    if (XF) o.ph = po;
    st[0] = l1; st[1] = l2; st[2] = r1; st[3] = r2;
}

struct PadVoice {
    PadSrc cur, old;
    int32_t xf;            // crossfade samples left (old -> cur)
    uint32_t gen_seen;
    PadEnv amp, fenv;
    float gp;              // the glided pitch (semitones)
    bool primed;           // gp holds a note
    float st[4];           // filter states: left ic1, ic2, right ic1, ic2
    float vel, g;          // velocity 0..1; the gain at the end of the last block
    uint8_t note;
    bool gate;
    uint32_t trig, trig_seen, rng;
    int wait;              // blocks a rebuilt table has waited for a crossfade slot

    void init(uint32_t seed) {
        cur.t = old.t = 0;
        cur.ph = old.ph = 0;
        cur.inc = old.inc = 1u << 15;
        cur.oct = old.oct = 2;
        xf = 0;
        gen_seen = 0;
        amp.init();
        fenv.init();
        gp = 60.0f;
        primed = false;
        st[0] = st[1] = st[2] = st[3] = 0.0f;
        vel = 0.8f;
        g = 0.0f;
        note = 60;
        gate = false;
        trig = trig_seen = 0;
        wait = 0;
        rng = seed * 2654435761u + 0x6D2B79F5u;
        if (rng == 0) rng = 1;
    }
    uint32_t rnd() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng;
    }
    // Crossfade from what plays now to table o (from the same phase, or a
    // new one). From no table yet (cur.t = 0) that is a fade-in from silence.
    void switch_to(const PadTables &T, int o, bool new_phase) {
        if (g > 0.0f || amp.x > 0.0f) { old = cur; xf = kPadXf; } else { old.t = 0; xf = 0; }
        gen_seen = T.gen[o];
        wait = 0;
        __asm__ volatile("" ::: "memory");  // the generation before the pointer (see pad_publish)
        cur.t = pad_front(T, o);
        cur.oct = o;
        if (new_phase) cur.ph = rnd();
    }

    // Adds one block (kBlock samples) to L, R. fades: the crossfades running
    // in this block across the voices (the caller counts those still
    // running, xf > 0, before the first voice); a rebuilt table starts a new
    // one only below kPadMaxFades (or after kPadMaxWait blocks). 0: no limit
    // (one voice alone, as the tests run it).
    void render(const PadParams &P, const PadTables &T, float *L, float *R, int *fades = 0) {
        // The pitch first (glide moves it, as freak's Glide), then the table
        // for it: a key starts a new random place in its table; past
        // +-kPadSwitchSt from the table's base, the next table; a rebuilt
        // table, a crossfade into it.
        const float target = (float)note;
        if (!primed || P.glide_c >= 1.0f) { gp = target; primed = true; }
        else gp += P.glide_c * (target - gp);
        const float pitch = gp + P.pitch_mod;
        const float base = T.base[cur.oct];
        const bool was_fading = xf > 0;
        if (trig != trig_seen) {
            trig_seen = trig;
            switch_to(T, pad_oct_for(pitch), true);
        } else if ((pitch > base + kPadSwitchSt && cur.oct < kPadOct - 1) || (pitch < base - kPadSwitchSt && cur.oct > 0))
            switch_to(T, pad_oct_for(pitch), false);
        else if (T.gen[cur.oct] != gen_seen) {  // a new table for this octave
            // a silent or already fading voice adds no crossfade
            if (!fades || was_fading || !(g > 0.0f || amp.x > 0.0f) || *fades < kPadMaxFades || wait >= kPadMaxWait)
                switch_to(T, cur.oct, false);
            else
                wait++;  // its old buffer stays valid for kPadRewriteMs
        }
        if (fades && !was_fading && xf > 0) (*fades)++;
        const float a = amp.tick(gate, P.amp_ca, P.amp_cd, P.amp_s, P.amp_cr);
        const float fe = fenv.tick(gate, P.f_ca, P.f_cd, P.f_s, P.f_cr);
        const float vg = P.velocity ? 0.3f + 0.7f * vel : 1.0f;
        const float g1 = a * P.level * vg * (1.0f / 32768.0f);
        cur.inc = (uint32_t)(fast_exp2((pitch - T.base[cur.oct]) * (1.0f / 12.0f)) * 32768.0f + 0.5f);
        const bool fading = xf > 0 && (cur.t || old.t);
        if ((g1 == 0.0f && g == 0.0f) || (!fading && !cur.t)) {  // silent, or nothing to read
            cur.ph += cur.inc * (uint32_t)kBlock;
            xf = 0;
            g = g1;
            return;
        }
        float oct = P.cutoff_oct + P.env_oct * fe;
        if (P.keytrack) oct += ((float)note - 60.0f) * (1.0f / 12.0f);
        if (P.velocity) oct += 2.0f * (vel - 0.7f);
        const PadFilt f = pad_filt(20.0f * fast_exp2(clampf(oct, 0.0f, 10.2f)), P.q, P.fmode);
        // width: a, b -> ((1+w) a + (1-w) b) / 2 and its mirror
        const float wp = 0.5f * (1.0f + P.width), wm = 0.5f * (1.0f - P.width);
        const float dg = (g1 - g) * (1.0f / kBlock);
        if (fading) {  // cur from 1 - xf/K up, old from xf/K down; a missing table weighs 0
            old.inc = (uint32_t)(fast_exp2((pitch - T.base[old.oct]) * (1.0f / 12.0f)) * 32768.0f + 0.5f);
            const float k0 = (float)xf * (1.0f / kPadXf), dk = 1.0f / kPadXf;
            float wc = 1.0f - k0, dwc = dk, wo = k0, dwo = -dk;
            if (!cur.t) { cur.t = old.t; wc = dwc = 0.0f; pad_block<true>(cur, old, wc, dwc, wo, dwo, f, wp, wm, g, dg, st, L, R); cur.t = 0; }
            else if (!old.t) { old.t = cur.t; wo = dwo = 0.0f; pad_block<true>(cur, old, wc, dwc, wo, dwo, f, wp, wm, g, dg, st, L, R); old.t = 0; }
            else pad_block<true>(cur, old, wc, dwc, wo, dwo, f, wp, wm, g, dg, st, L, R);
            xf -= kBlock;
            if (xf <= 0) { xf = 0; old.t = 0; }
        } else {
            pad_block<false>(cur, old, 1.0f, 0.0f, 0.0f, 0.0f, f, wp, wm, g, dg, st, L, R);
            xf = 0;
        }
        g = g1;
    }
};
// After the voices: the high-pass (0 Hz = off), then out.
struct PadMix {
    Svf hl, hr;
    void init() { hl.init(); hr.init(); }
    void process(float hpf_hz, float *L, float *R) {
        if (hpf_hz <= 0.0f) return;
        hl.set(hpf_hz, 0.7071f);
        hr.a1 = hl.a1; hr.a2 = hl.a2; hr.a3 = hl.a3; hr.k = hl.k;
        for (int i = 0; i < kBlock; i++) {
            L[i] = hl.process(L[i], 2);
            R[i] = hr.process(R[i], 2);
        }
    }
};

}  // namespace freak

#endif
