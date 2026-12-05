// duo_osc_ref.h: a frozen copy of DuoOsc as it was before 2026-12-05 (float
// compares). tests/test_duo.cpp checks that the current DuoOsc, which
// compares the non-negative phases and widths as integers, gives the same
// bits. Not built into any patch.
#ifndef DUO_OSC_REF_H
#define DUO_OSC_REF_H
#include "../lib/duo_voice.h"
namespace freak {
struct DuoOscRef {
    float p1, p2;      // phases [0, 1)
    bool hi1, hi2;     // pulse states (high on [0, w))
    float dly[NUM_DS]; // the five signals one sample late, with their residuals

    void init() {
        p1 = 0.0f;
        p2 = 0.37f;  // free-running oscillators do not start in phase
        hi1 = hi2 = true;  // p < w for both at these phases and w = 0.5
        for (int i = 0; i < NUM_DS; i++) dly[i] = 0.0f;
    }

    // Insertion into a list kept in time order (the earliest, largest d, first).
    static void ev_add(DuoEvent *ev, int &n, float d, int kind, float h) {
        if (n >= kDuoMaxEv) return;
        d = clampf(d, 0.0f, 1.0f);
        int i = n++;
        while (i > 0 && ev[i - 1].d < d) { ev[i] = ev[i - 1]; i--; }
        ev[i].d = d;
        ev[i].kind = kind;
        ev[i].h = h;
    }

    // One oversampled sample. dt, idt: phase steps and their inverses; w1, w2:
    // pulse widths. out: the five band-limited signals of the PREVIOUS sample
    // (one sample late, complete); naive: the naive signals of this one.
    void step(float dt1, float id1, float dt2, float id2, float w1, float w2, bool sync,
              float *out, float *naive) {
        DuoEvent ev[kDuoMaxEv];
        int ne = 0;
        // VCO1
        float q1 = p1 + dt1;
        const bool wrap1 = q1 >= 1.0f;
        if (wrap1) {
            q1 -= 1.0f;
            ev_add(ev, ne, q1 * id1, DE_W1, 0.0f);
            if (q1 >= w1) ev_add(ev, ne, (q1 - w1) * id1, DE_F1, 0.0f);
        } else if (p1 < w1 && q1 >= w1) {
            ev_add(ev, ne, (q1 - w1) * id1, DE_F1, 0.0f);
        }
        // VCO2: natural edges, and the sync reset at VCO1's edge
        float q2;
        if (sync && wrap1) {
            const float dw = clampf(q1 * id1, 0.0f, 1.0f);  // VCO1's edge, dw samples ago
            float rph = p2 + (1.0f - dw) * dt2;             // VCO2's phase at that instant
            if (rph >= 1.0f) {                              // a natural edge before it
                rph -= 1.0f;
                ev_add(ev, ne, dw + rph * id2, DE_W2, 0.0f);
                if (rph >= w2) ev_add(ev, ne, dw + (rph - w2) * id2, DE_F2, 0.0f);
            } else if (p2 < w2 && rph >= w2) {
                ev_add(ev, ne, dw + (rph - w2) * id2, DE_F2, 0.0f);
            }
            ev_add(ev, ne, dw, DE_R2, 2.0f * rph);  // the saw 1 - 2 rph jumps to 1
            q2 = dw * dt2;
            if (q2 >= w2) ev_add(ev, ne, (q2 - w2) * id2, DE_F2, 0.0f);
        } else {
            q2 = p2 + dt2;
            if (q2 >= 1.0f) {
                q2 -= 1.0f;
                ev_add(ev, ne, q2 * id2, DE_W2, 0.0f);
                if (q2 >= w2) ev_add(ev, ne, (q2 - w2) * id2, DE_F2, 0.0f);
            } else if (p2 < w2 && q2 >= w2) {
                ev_add(ev, ne, (q2 - w2) * id2, DE_F2, 0.0f);
            }
        }
        p1 = q1;
        p2 = q2;
        // the steps in time order: their heights, and the residuals for this
        // sample (cur) and the one before (dly, still unsent)
        float cur[NUM_DS] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
        for (int e = 0; e < ne; e++) {
            const float d = ev[e].d;
            const float ra = blep_r(d), rb = blep_r(d - 1.0f);  // after, before
            float h[NUM_DS] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
            const bool x0 = hi1 != hi2;
            switch (ev[e].kind) {
            case DE_W1: h[DS_SAW1] = 2.0f; if (!hi1) { hi1 = true; h[DS_PUL1] = 2.0f; } break;
            case DE_F1: if (hi1) { hi1 = false; h[DS_PUL1] = -2.0f; } break;
            case DE_W2: h[DS_SAW2] = 2.0f; if (!hi2) { hi2 = true; h[DS_PUL2] = 2.0f; } break;
            case DE_R2: h[DS_SAW2] = ev[e].h; if (!hi2) { hi2 = true; h[DS_PUL2] = 2.0f; } break;
            default: if (hi2) { hi2 = false; h[DS_PUL2] = -2.0f; } break;
            }
            const bool x1 = hi1 != hi2;
            if (x1 != x0) h[DS_RING] = x1 ? 2.0f : -2.0f;
            for (int s = 0; s < NUM_DS; s++) {
                cur[s] += h[s] * ra;
                dly[s] += h[s] * rb;
            }
        }
        // a width that moved past the phase flips a pulse with no edge in
        // time: a step now (rare under PWM; unsmoothed)
        const bool h1n = p1 < w1, h2n = p2 < w2;
        if (h1n != hi1 || h2n != hi2) {
            const bool x0 = hi1 != hi2;
            const float r0 = blep_r(0.0f);
            if (h1n != hi1) { cur[DS_PUL1] += (h1n ? 2.0f : -2.0f) * r0; hi1 = h1n; }
            if (h2n != hi2) { cur[DS_PUL2] += (h2n ? 2.0f : -2.0f) * r0; hi2 = h2n; }
            const bool x1 = hi1 != hi2;
            if (x1 != x0) cur[DS_RING] += (x1 ? 2.0f : -2.0f) * r0;
        }
        naive[DS_SAW1] = 1.0f - 2.0f * p1;
        naive[DS_PUL1] = hi1 ? 1.0f : -1.0f;
        naive[DS_SAW2] = 1.0f - 2.0f * p2;
        naive[DS_PUL2] = hi2 ? 1.0f : -1.0f;
        naive[DS_RING] = hi1 != hi2 ? 1.0f : -1.0f;
        for (int s = 0; s < NUM_DS; s++) {
            out[s] = dly[s];
            dly[s] = naive[s] + cur[s];
        }
    }
};

}  // namespace freak
#endif
