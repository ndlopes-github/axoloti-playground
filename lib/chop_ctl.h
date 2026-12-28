// chop_ctl.h: maps a Launchkey 49 MK3 (standalone mode) onto the loop
// sculptor (lib/chop_engine.h). First version (2026-12-28): the keys, pads,
// wheels, transport and faders; no knobs, reverb, tap tempo or saves yet. Every gesture lands on the 16th grid (chop_engine.h).
//
//   keys C2-B2 (36-47)   effects while held: C 1/8, C# 1/8 triplet, D 1/16,
//                        D# 1/16 triplet, E 1/32, F 1/64 repeat; F# BACK
//                        (plays on, jumping back half way), G REVERSE, G#
//                        FALL, A HALF speed, A# RISE, B STOP
//   white C3-D5 (48-74)  the loop's 16 slices, from that slice on while
//                        held, velocity; two held: the span between them
//                        goes round
//   black C#3-D#5        the slice of the white key to the left, backwards
//   white E5-C6 (76-84)  loop 1-6, from the next step
//   pads                 the 16 hits, velocity; pressed hard they roll in 1/16
//   pitch bend           down brakes the tape to a stop, up an octave
//   mod wheel            BACK's length: 1, 2, 3 or 4 steps
//   Play, Stop, Record   Record (overdub; from stopped it starts) writes
//                        each step's gesture and hits into the two-bar
//                        pattern; ERASE (CC 105) held + Record clears it
//   faders               1 TEMPO 60-200, 2 PITCH +-12 (the middle: the
//                        loop's own at this tempo), 3 LOOP, 4 HITS, on the loop 5
//                        CUTOFF, 6 RESONANCE, 7 CRUSH, 8 DELAY; 9 volume
//
// MIDI arrives in another thread: midi() only queues it, tick() handles it
// in the DSP thread, as grit_ctl.h. Header-only, C++11, no allocation.
#ifndef CHOP_CTL_H
#define CHOP_CTL_H

#include "chop_engine.h"

namespace freak {

enum { CKEY_NONE, CKEY_FX, CKEY_SLICE, CKEY_BACK, CKEY_LOOP };
struct ChopKey { uint8_t type, n; };
// What key `note` does (docs above).
inline ChopKey chop_key(int note) {
    static const int8_t kWhite[12] = {0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6};
    ChopKey k = {CKEY_NONE, 0};
    if (note < 36 || note > 84) return k;
    if (note < 48) { k.type = CKEY_FX; k.n = (uint8_t)(note - 36); return k; }
    const int oct = (note - 48) / 12, pc = (note - 48) % 12;
    const bool black = kWhite[pc] < 0;
    const int w = 7 * oct + kWhite[black ? pc - 1 : pc];  // white keys from C3; pc 0 is white
    if (w < 16) { k.type = black ? CKEY_BACK : CKEY_SLICE; k.n = (uint8_t)w; }
    else if (!black && w - 16 < kCLoops) { k.type = CKEY_LOOP; k.n = (uint8_t)(w - 16); }
    return k;
}
// Drum-mode note -> pad 0..15 (bottom row 0-7, top row 8-15), or -1.
inline int chop_pad(int n) {
    if (n >= 36 && n <= 39) return n - 36;
    if (n >= 44 && n <= 47) return n - 40;
    if (n >= 40 && n <= 43) return n - 32;
    if (n >= 48 && n <= 51) return n - 36;
    return -1;
}

struct ChopCtl {
    static const int kRing = 128;
    enum { TEMPO, PITCH, LOOP, HITS, CUTOFF, RESO, CRUSH, DELAY, VOLUME, NVAL };
    ChopEngine *e;
    struct { uint8_t s, d1, d2; } ring[kRing];
    volatile uint8_t head, tail;
    uint8_t val[NVAL];
    int16_t last[NVAL];     // the fader's last position, -1: not seen
    bool picked[NVAL];
    bool erase;

    void init(ChopEngine *engine) {
        memset((void *)this, 0, sizeof *this);
        e = engine;
        static const uint8_t v[NVAL] = {95, 64, 100, 90, 127, 0, 0, 0, 100};  // 164.7 BPM
        for (int i = 0; i < NVAL; i++) { last[i] = -1; set(i, v[i]); }
    }
    void midi(uint8_t s, uint8_t d1, uint8_t d2) {
        const uint8_t next = (uint8_t)((tail + 1) % kRing);
        if (next == head) return;  // full: drop
        ring[tail].s = s; ring[tail].d1 = d1; ring[tail].d2 = d2;
        __asm__ volatile("" ::: "memory");
        tail = next;
    }
    void tick() {
        while (head != tail) {
            const uint8_t s = ring[head].s, a = ring[head].d1, b = ring[head].d2;
            head = (uint8_t)((head + 1) % kRing);
            handle(s, a, b);
        }
    }
    void set(int i, uint8_t v) {
        val[i] = v;
        const float u = (float)v * (1.0f / 127.0f);
        switch (i) {
        case TEMPO: e->bpm = 60.0f + 140.0f * u; break;
        case PITCH: e->semis = v >= 60 && v <= 68 ? 0.0f : (v < 60 ? (float)(v - 60) * 0.2f : (float)(v - 68) * (12.0f / 59.0f)); break;
        case LOOP: e->loop_gain = u * u; break;
        case HITS: e->hit_gain = u * u; break;
        case CUTOFF: e->cutoff = 40.0f * fast_exp2(9.0f * u); break;  // 40 Hz to 20.5 kHz
        case RESO: e->q = 0.7071f * fast_exp2(4.0f * u); break;       // to 11.3
        case CRUSH: e->crush = u; break;
        case DELAY: e->echo = u; break;
        case VOLUME: e->master = 1.26f * u * u; break;
        }
    }
    void fader(int i, uint8_t v) {  // pickup: nothing until it reaches or crosses the value
        if (!picked[i]) {
            const int d = (int)v - val[i], d0 = (int)last[i] - val[i];
            if (d == 0 || d == 1 || d == -1 || (last[i] >= 0 && (d < 0) != (d0 < 0))) picked[i] = true;
        }
        last[i] = v;
        if (picked[i]) set(i, v);
    }
    void handle(uint8_t s, uint8_t a, uint8_t b) {
        const int type = s & 0xF0, ch = s & 0x0F;
        const bool on = type == 0x90 && b > 0;
        if ((type == 0x90 || type == 0x80) && ch == 0) {
            const ChopKey k = chop_key(a);
            if (k.type == CKEY_FX) { if (on) e->fx_on(k.n); else e->fx_off(k.n); }
            else if (k.type == CKEY_SLICE || k.type == CKEY_BACK) {
                if (on) e->key_on(k.n, k.type == CKEY_BACK, b); else e->key_off(k.n, k.type == CKEY_BACK);
            } else if (k.type == CKEY_LOOP && on) {
                e->loopnext = k.n;
                if (!e->playing) e->loop = k.n;
            }
        } else if ((type == 0x90 || type == 0x80) && ch == 9) {
            const int p = chop_pad(a);
            if (p >= 0) { if (on) e->pad_on(p, b); else e->pressure[p] = 0.0f; }
        } else if (type == 0xA0 && ch == 9) {
            const int p = chop_pad(a);
            if (p >= 0) e->pressure[p] = (float)b;
        } else if (type == 0xE0 && ch == 0) {
            const int v = ((int)b << 7 | a) - 8192;
            e->bend = v < 0 ? (float)v * (1.0f / 8192.0f) : (float)v * (1.0f / 8191.0f);
        } else if (type == 0xB0 && ch == 0) {
            if (a == 1) e->back_steps = 1 + b / 32;
            else if (a >= 71 && a <= 79) fader(a - 71, b);
        } else if (type == 0xB0 && ch == 15) {
            if (a == 105) erase = b > 0;
            else if (b == 0) return;
            else if (a == 115) { if (e->playing) e->stop(); else e->play(); }
            else if (a == 116) e->stop();
            else if (a == 117) {
                if (erase) e->clear_pattern();
                else if (!e->playing) { e->play(); e->recording = true; }
                else e->recording = !e->recording;
            }
        }
    }
};

}  // namespace freak

#endif
