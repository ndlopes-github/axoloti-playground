// tests/groove_drums_ref.h: a frozen copy of freak::Drums (lib/groove_drums.h)
// as of 2026-12-14, before the per-block exits: test_groove compares the
// optimised render with it sample for sample (bit-identical).
#ifndef GROOVE_DRUMS_REF_H
#define GROOVE_DRUMS_REF_H
#include "../lib/groove_drums.h"
namespace ref {
using namespace freak;
struct DrumVoice {  // frozen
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
inline float vel_gain_ref(int v) { const float u = (float)v * (1.0f / 127.0f); return 0.1f + 0.9f * u * u; }

struct Drums {  // frozen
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
    // its decay factor per sample (1 = none); bank: the kit (kit_pick).
    void trigger(const Kit &k, int pad, int vel, float rate = 1.0f, float dk = 1.0f, int bank = 0) {
        if (pad < 0 || pad >= kNumPads) return;
        if (pad == P_CHAT || pad == P_CHAT9) fade(P_OHAT, 1.0f / kChokeN);
        fade(pad, 1.0f / kDrumFadeN);
        const GrainSource s = kit_pick(k, bank, pad);
        DrumVoice &d = v[pad];
        if (!s.data || s.len <= 0) return;
        const float g = vel_gain_ref(vel) * (1.0f / 32768.0f);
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

}  // namespace ref
#endif
