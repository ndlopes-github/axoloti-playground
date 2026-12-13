// groove_drums.h: the groove patch's drum sampler: a kit of 16 one-shots
// (one per pad, files /kit/NN_name.wav on the SD card, NN = 01..16) and one
// playback voice per pad.
//
// Until a pad's file is loaded (or without a card) it plays a sound of the
// built-in kit, synthesised at init: kick, snare, hats, clap, rim, tom, in
// the roles of the real kit.
//
// Publication: the loader thread fills the free one of a pad's two slots and
// then flips the pad's index (one byte, a single store), with a compiler
// barrier between. A voice copies the source at its trigger and keeps the
// copy, so a swap never changes a sample under a playing voice, and a reader
// never sees half of a pointer/length pair.
//
// Header-only, C++11, no libm, every struct a POD.
#ifndef GROOVE_DRUMS_H
#define GROOVE_DRUMS_H

#include <stdint.h>

#include "freak_dsp.h"
#include "grains.h"
#include "groove_seq.h"

namespace freak {

enum { G_KICK, G_SNARE, G_HATS, G_PERC, NUM_DRUM_GROUPS };
// Mix group, pan (-1 left .. +1 right) and the built-in sound of each pad.
enum { B_KICK, B_SNARE, B_HAT, B_OHAT, B_CLAP, B_RIM, B_TOM, NUM_BUILTIN };
struct PadInfo { uint8_t group; float pan; uint8_t builtin; };
static const PadInfo kPads[kNumPads] = {
    {G_KICK, 0.0f, B_KICK},    {G_SNARE, 0.0f, B_SNARE},  {G_SNARE, 0.1f, B_SNARE},  {G_SNARE, -0.1f, B_CLAP},
    {G_HATS, 0.25f, B_HAT},    {G_HATS, 0.25f, B_OHAT},   {G_PERC, -0.2f, B_RIM},    {G_PERC, 0.35f, B_HAT},
    {G_KICK, 0.0f, B_KICK},    {G_SNARE, 0.05f, B_SNARE}, {G_PERC, -0.3f, B_CLAP},   {G_PERC, 0.2f, B_RIM},
    {G_HATS, 0.3f, B_HAT},     {G_PERC, -0.35f, B_TOM},   {G_PERC, -0.15f, B_TOM},   {G_HATS, 0.3f, B_OHAT},
};

// Two kits of 16 pads (2026-12-13): slots 0-15 the first, which the
// patch uploads to /kit (/mykit overrides a pad); 16-31 the second, which
// bank-2 styles play, only from /kit2 on the card (sounds of your own:
// no upload writes there). A second-kit pad with no file plays the first
// kit's (kit_slot).
const int kKitPads = 2 * kNumPads;
struct Kit {
    GrainSource slot[kKitPads][2];
    volatile uint8_t cur[kKitPads];   // the slot in use
    volatile bool from_file[kKitPads];
    GrainSource builtin[NUM_BUILTIN];
    char name[kKitPads][13];
    volatile int32_t state;           // BANK_IDLE / LOADING / DONE (grains_bank.h's)
    volatile bool go;
    int32_t status, found, loaded, failed;
    int32_t own;                      // of loaded: from /mykit (kOwnKitDir)
    int32_t second;                   // second-kit pads loaded from /kit2 (kKit2Dir)
    uint32_t bytes, ms;
};
static Kit g_kit;
inline Kit &kit() { return g_kit; }

inline GrainSource kit_source(const Kit &k, int pad) { return k.slot[pad][k.cur[pad]]; }
// The slot pad (0..15) of kit bank (0, 1) plays: the second kit's when it
// has a file there, else the first kit's. from_file is set after the
// publish, so a strike meanwhile reads the first kit's, also valid.
inline int kit_slot(const Kit &k, int bank, int pad) {
    return bank && k.from_file[kNumPads + pad] ? kNumPads + pad : pad;
}

inline void kit_publish(Kit &k, int pad, const GrainSource &s) {
    const uint8_t next = (uint8_t)(k.cur[pad] ^ 1u);
    k.slot[pad][next] = s;
    __asm__ volatile("" ::: "memory");  // the slot is written before the flip
    k.cur[pad] = next;
}

// Init-only code, compiled for size (see groove_seq.h).
#pragma GCC push_options
#pragma GCC optimize("Os")
// ---- built-in kit, synthesised: a few hundred ms each, 48 kHz.
struct Noise {  // xorshift32, uniform in [-1, 1)
    uint32_t r;
    float next() { r ^= r << 13; r ^= r >> 17; r ^= r << 5; return (float)(r >> 8) * (2.0f / 16777216.0f) - 1.0f; }
};
inline int16_t to16(float x) { return (int16_t)(clampf(x, -1.0f, 1.0f) * 32000.0f); }
// Exponential decay e^(-t/tau) per sample, as a factor.
inline float decay_coef(float tau) { return 1.0f - one_pole_coef(tau, kSampleRate, 1.44269504f); }  // 2^-(1/(tau fs) log2 e)

inline int32_t builtin_len(int b) {
    static const int32_t ms[NUM_BUILTIN] = {450, 250, 60, 350, 300, 50, 400};
    return ms[b] * 48;
}
inline void make_builtin(int b, int16_t *d) {
    const int32_t n = builtin_len(b);
    Noise ns = {0x1234567u + (uint32_t)b};
    float env = 1.0f, ph = 0.0f, lp = 0.0f, hp = 0.0f;
    for (int32_t i = 0; i < n; i++) {
        const float t = (float)i / kSampleRate;
        float x = 0.0f;
        switch (b) {
        case B_KICK: {  // sine sweeping 150 -> 45 Hz, 0.12 s decay
            const float f = 45.0f + 105.0f * fast_exp2(-t * 40.0f);
            ph += f / kSampleRate;
            if (ph >= 1.0f) ph -= 1.0f;
            env *= decay_coef(0.12f);
            x = env * fast_sin(2.0f * kPi * ph);
            break;
        }
        case B_SNARE: {  // 190 Hz tone + noise, 60 ms
            ph += 190.0f / kSampleRate;
            if (ph >= 1.0f) ph -= 1.0f;
            env *= decay_coef(0.06f);
            x = env * (0.4f * fast_sin(2.0f * kPi * ph) + 0.6f * ns.next());
            break;
        }
        case B_HAT: case B_OHAT: {  // high-passed noise, 15 / 90 ms
            const float w = ns.next();
            hp = w - lp;
            lp += 0.3f * (w - lp);
            env *= decay_coef(b == B_HAT ? 0.015f : 0.09f);
            x = env * hp;
            break;
        }
        case B_CLAP: {  // three noise bursts 10 ms apart, then a 60 ms tail
            const float burst = t < 0.03f ? (t - 0.01f * (float)(int)(t * 100.0f) < 0.004f ? 1.0f : 0.25f) : 1.0f;
            if (t >= 0.03f) env *= decay_coef(0.06f);
            x = 0.8f * env * burst * ns.next();
            break;
        }
        case B_RIM: {  // 1.7 kHz click, 8 ms
            ph += 1700.0f / kSampleRate;
            if (ph >= 1.0f) ph -= 1.0f;
            env *= decay_coef(0.008f);
            x = env * fast_sin(2.0f * kPi * ph);
            break;
        }
        default: {  // tom: 110 -> 90 Hz, 0.15 s
            ph += (90.0f + 20.0f * fast_exp2(-t * 20.0f)) / kSampleRate;
            if (ph >= 1.0f) ph -= 1.0f;
            env *= decay_coef(0.15f);
            x = env * fast_sin(2.0f * kPi * ph);
        }
        }
        d[i] = to16(0.9f * x);
    }
}
inline int32_t builtin_total() {
    int32_t n = 0;
    for (int b = 0; b < NUM_BUILTIN; b++) n += (builtin_len(b) + 1) & ~1;  // keep each 4-byte aligned
    return n;
}
// Reset the kit to the built-in sounds, synthesised into mem
// (builtin_total() samples, 4-byte aligned); null mem: silent pads.
inline void kit_init(Kit &k, int16_t *mem) {
    for (int b = 0; b < NUM_BUILTIN; b++) {
        k.builtin[b].data = 0; k.builtin[b].len = 0; k.builtin[b].ratio = 1.0f;
        if (!mem) continue;
        make_builtin(b, mem);
        k.builtin[b].data = mem;
        k.builtin[b].len = builtin_len(b);
        mem += (builtin_len(b) + 1) & ~1;
    }
    for (int p = 0; p < kKitPads; p++) {
        k.slot[p][0] = k.builtin[kPads[p % kNumPads].builtin];
        k.slot[p][1] = k.slot[p][0];
        k.cur[p] = 0;
        k.from_file[p] = false;
        k.name[p][0] = 0;
    }
    k.state = 0;
    k.go = false;
    k.status = 0;
    k.found = k.loaded = k.failed = k.own = k.second = 0;
    k.bytes = k.ms = 0;
}

#pragma GCC pop_options

// ---- playback
// A voice reads its sample at a rate (the pad's tune times the file's own
// rate over 48 kHz) with linear interpolation, in 16.16 fixed point, and
// can decay (HAT DECAY): its gain falls by dk per sample. At rate 1 and no
// decay it takes the plain copy loop, as before the BEAT page.
//
// No step on a ringing drum (2026-12-05: a retriggered 808 kick fell from
// 0.034 to 0 in one sample, click ratio 28). A retriggered pad, and an open
// hat choked by a closed one, move to the pad's fade slot (voice pad +
// kNumPads), which goes on playing them while its gain falls linearly to 0
// in kDrumFadeN samples (2 ms; the choke kChokeN, 4 ms); the new hit starts
// in the main slot. A third hit on a pad within one fade replaces the fading
// voice (it would need hits under 2 ms apart; the sequencer's are a 16th).
// The group gains (faders 1-4, mutes, KILL pads) reach the voices through a
// one-pole per block (tau 5 ms, as colony's tracks) and a per-sample ramp.
const uint32_t kRateOne = 65536u;
const int kDrumFadeN = 96, kChokeN = 192;
const float kGrooveGainSlew = 0.0645f;  // 1 - exp(-16 / (5 ms x 48 kHz))
struct DrumVoice {
    const int16_t *data;
    int32_t len, pos;
    uint32_t frac, inc;   // position fraction and step, 16.16
    float gl, gr;         // gains, pan included, with the int16 scale
    float env, dk;        // decay: gain and its factor per sample (1: none)
    float lin;            // a fade: the gain's fall per sample (0: none)
    bool on;
};

// Velocity to gain: 0.1 + 0.9 (v/127)^2. A ghost stroke (45) is at 0.21
// (-13.5 dB), a hit (100) at 0.66, an accent (124) at 0.96.
inline float vel_gain(int v) { const float u = (float)v * (1.0f / 127.0f); return 0.1f + 0.9f * u * u; }

struct Drums {
    DrumVoice v[2 * kNumPads];        // 0..15 the pads, 16..31 their fade slots
    float gs[NUM_DRUM_GROUPS];        // group gains reached at the last block's end
    bool gprimed;

    void init() {
        for (int i = 0; i < 2 * kNumPads; i++) {
            v[i].on = false; v[i].data = 0; v[i].len = v[i].pos = 0;
            v[i].frac = 0; v[i].inc = kRateOne; v[i].env = v[i].dk = 1.0f; v[i].lin = 0.0f;
        }
        gprimed = false;
    }

    // Pad p's voice stops; if it has sounded, its fade slot plays it on,
    // falling to silence in 1 / inv_n samples (env - n lin <= 0).
    void fade(int p, float inv_n) {
        DrumVoice &d = v[p];
        if (!d.on) return;
        d.on = false;
        if (d.pos == 0 && d.frac == 0) return;  // struck in this block: not heard yet
        DrumVoice &f = v[p + kNumPads];
        f = d;
        f.on = true;
        f.lin = d.env * inv_n;
    }

    // A hit restarts the pad's voice (the old one fades out). The closed
    // hats choke the open hat. rate: the pad's tune (1 = as recorded); dk:
    // its decay factor per sample (1 = none); bank: the kit (kit_slot).
    void trigger(const Kit &k, int pad, int vel, float rate = 1.0f, float dk = 1.0f, int bank = 0) {
        if (pad < 0 || pad >= kNumPads) return;
        if (pad == P_CHAT || pad == P_CHAT9) fade(P_OHAT, 1.0f / kChokeN);
        fade(pad, 1.0f / kDrumFadeN);
        const GrainSource s = kit_source(k, kit_slot(k, bank, pad));
        DrumVoice &d = v[pad];
        if (!s.data || s.len <= 0) return;
        const float g = vel_gain(vel) * (1.0f / 32768.0f);
        const float ang = 0.25f * kPi * (kPads[pad].pan + 1.0f);  // equal power
        const float r = clampf(rate * (s.ratio > 0.0f ? s.ratio : 1.0f), 0.25f, 4.0f);
        d.data = s.data;
        d.len = s.len;
        d.pos = 0;
        d.frac = 0;
        d.inc = (uint32_t)(r * 65536.0f + 0.5f);
        d.gl = g * fast_sin(0.5f * kPi - ang);
        d.gr = g * fast_sin(ang);
        d.env = 1.0f;
        d.dk = clampf(dk, 0.0f, 1.0f);
        d.lin = 0.0f;
        d.on = true;
    }

    // One block: each pad's group gain (mutes as 0), and the send amount;
    // dry and send outputs are overwritten. A group's gain at sample i is
    // g0 + (i + 1) dg: from the last block's end to this one's, so it is
    // continuous across blocks; steady, dg = 0 and the voices' arithmetic
    // is the same as with a constant gain.
    void render(const float *group_gain, float send, float *dl, float *dr, float *sl, float *sr) {
        static_assert(kNumPads == 16, "fade slots: p & 15 is the pad");
        for (int i = 0; i < kBlock; i++) dl[i] = dr[i] = 0.0f;
        float g0[NUM_DRUM_GROUPS], dg[NUM_DRUM_GROUPS];
        for (int g = 0; g < NUM_DRUM_GROUPS; g++) {
            if (!gprimed) gs[g] = group_gain[g];
            g0[g] = gs[g];
            gs[g] += kGrooveGainSlew * (group_gain[g] - gs[g]);
            dg[g] = (gs[g] - g0[g]) * (1.0f / kBlock);
        }
        gprimed = true;
        for (int p = 0; p < 2 * kNumPads; p++) {
            DrumVoice &d = v[p];
            if (!d.on) continue;
            const int grp = kPads[p & 15].group;
            const float dgl = d.gl * dg[grp], dgr = d.gr * dg[grp];
            float gl = d.gl * g0[grp] + dgl, gr = d.gr * g0[grp] + dgr;
            if (d.inc == kRateOne && d.dk >= 1.0f && d.lin == 0.0f) {  // as recorded: copy
                int32_t n = d.len - d.pos;
                if (n > kBlock) n = kBlock;
                const int16_t *src = d.data + d.pos;
                for (int i = 0; i < n; i++) {
                    const float x = (float)src[i];
                    dl[i] += gl * x;
                    dr[i] += gr * x;
                    gl += dgl;
                    gr += dgr;
                }
                d.pos += n;
                if (d.pos >= d.len) d.on = false;
                continue;
            }
            // tuned, decaying or fading: interpolate between pos and pos + 1,
            // both inside [0, len) (the voice stops when pos + 1 reaches len)
            const int16_t *src = d.data;
            int32_t pos = d.pos;
            uint32_t frac = d.frac;
            float env = d.env;
            const float dk = d.dk, lin = d.lin;
            const uint32_t inc = d.inc;
            for (int i = 0; i < kBlock; i++) {
                if (pos + 1 >= d.len || env < 1e-4f) { d.on = false; break; }
                const float a = (float)src[pos], b = (float)src[pos + 1];
                const float x = env * (a + (float)frac * (1.0f / 65536.0f) * (b - a));
                dl[i] += gl * x;
                dr[i] += gr * x;
                gl += dgl;
                gr += dgr;
                env = env * dk - lin;
                frac += inc;
                pos += (int32_t)(frac >> 16);
                frac &= 0xFFFFu;
            }
            d.pos = pos; d.frac = frac; d.env = env;
        }
        for (int i = 0; i < kBlock; i++) { sl[i] = send * dl[i]; sr[i] = send * dr[i]; }
    }
};

}  // namespace freak

#endif
