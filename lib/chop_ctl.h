// chop_ctl.h: maps a Launchkey 49 MK3 (standalone mode) onto the loop
// sculptor (lib/chop_engine.h). No knobs, reverb or
// tap tempo yet. Every gesture lands on the 16th grid (chop_engine.h).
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
//                        both buttons right of the pads held + pad n: kit n
//                        (its six loops and 16 hits, read from the card while
//                        the old one plays); the upper one (PATTERN, CC 104)
//                        + pad n: pattern n; both land on a bar line, the
//                        pattern with the kit if one is on its way; the lower
//                        one (ERASE, CC 105) + a pad: its hits out of the
//                        pattern
//   Device Lock (ch 16 CC 52) + pad n: the pattern, loop, kit, tempo, pitch
//                        and sound faders saved as pattern n, on the card
//                        (preset_store.h; not the levels); Device Select (51)
//                        + pad n: the built-in one back. A saved pattern 1 is
//                        there at power-on; else an empty one, the loop alone
//   pitch bend           down brakes the tape to a stop, up an octave
//   mod wheel            BACK's length: 1, 2, 3 or 4 steps
//   Play, Stop, Record   Record (overdub; from stopped it starts) writes
//                        each step's gesture and hits into the two-bar
//                        pattern; ERASE (CC 105) held + Record clears it. Undo: the last
//                        clearing, recording or change of pattern, and redo.
//                        Loop: BPM LOCK, a new pattern keeps the tempo
//   faders               1 TEMPO 60-200, 2 PITCH +-12 (the middle: the
//                        loop's own at this tempo), 3 LOOP, 4 HITS, on the loop 5
//                        CUTOFF, 6 RESONANCE, 7 CRUSH, 8 DELAY; 9 volume
//
// MIDI arrives in another thread: midi() only queues it, tick() handles it
// in the DSP thread, as grit_ctl.h. Header-only, C++11, no allocation.
#ifndef CHOP_CTL_H
#define CHOP_CTL_H

// 16 saved patterns of up to 510 bytes (preset_store.h's defaults: 8 of 254)
#ifdef PRESET_STORE_H
#error "chop_ctl.h must come before preset_store.h: it sets the image's size"
#endif
#define PS_SLOTS 16
#define PS_SLOT_BYTES 512
#include "chop_engine.h"
#include "chop_patterns.h"
#include "preset_store.h"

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
    bool erase, pat, lock;
    uint16_t quiet;         // pads struck for a choice: their pressure rolls nothing
    PsGesture psg;
    uint32_t ticks, loads;
    uint8_t nval[NVAL], oval[NVAL];  // the chosen pattern's; the ones before it
    int8_t npat, cur;       // chosen; playing (-1: none)

    void init(ChopEngine *engine) {
        memset((void *)this, 0, sizeof *this);
        e = engine;
        static const uint8_t v[NVAL] = {95, 64, 100, 90, 127, 0, 0, 0, 100};  // 164.7 BPM
        for (int i = 0; i < NVAL; i++) { last[i] = -1; set(i, v[i]); }
    psg.init();
    npat = cur = -1;
    if (ps_saved(0)) choose(0);
    if (chop_kit().state == CKIT_IDLE) e->ask_kit(0);
    follow();
}

// ---- patterns
static bool in_pattern(int i) { return i != LOOP && i != HITS && i != VOLUME; }
// The records of a saved pattern. Tags are never reused.
enum { TG_VALS = 1, TG_LOOP, TG_KIT, TG_KEY, TG_OTHER, TG_BACK, TG_VEL, TG_FXLO, TG_FXHI, TG_FRESH, TG_HVEL, TG_HITLO, TG_HITHI };
// one byte of a row, for each tag from TG_KEY on
static uint8_t get(const ChopRow &r, int t) {
    switch (t) {
    case TG_KEY: return r.key == kCNone ? 16 : r.key;
    case TG_OTHER: return r.other == kCNone ? 16 : r.other;
    case TG_BACK: return r.back ? 1 : 0;
    case TG_VEL: return r.vel;
    case TG_FXLO: return (uint8_t)r.fx;
    case TG_FXHI: return (uint8_t)(r.fx >> 8);
    case TG_FRESH: return r.fresh ? 1 : 0;
    case TG_HVEL: return r.hvel;
    case TG_HITLO: return (uint8_t)r.hits;
    default: return (uint8_t)(r.hits >> 8);
    }
}
static void put(ChopRow &r, int t, uint8_t x) {
    switch (t) {
    case TG_KEY: r.key = x == 16 ? kCNone : x; break;
    case TG_OTHER: r.other = x == 16 ? kCNone : x; break;
    case TG_BACK: r.back = x; break;
    case TG_VEL: r.vel = x; break;
    case TG_FXLO: r.fx = (uint16_t)((r.fx & 0xFF00) | x); break;
    case TG_FXHI: r.fx = (uint16_t)((r.fx & 0xFF) | x << 8); break;
    case TG_FRESH: r.fresh = x; break;
    case TG_HVEL: r.hvel = x; break;
    case TG_HITLO: r.hits = (uint16_t)((r.hits & 0xFF00) | x); break;
    default: r.hits = (uint16_t)((r.hits & 0xFF) | x << 8); break;
    }
}
static int limit(int t) {
    static const int16_t k[] = {17, 17, 2, 128, 256, 16, 2, 128, 256, 256};
    return k[t - TG_KEY];
}
PS_COLD(chop_save) void save_fields(PsWriter &w) const {
    uint8_t b[kCRows];
    w.raw(TG_VALS, val, NVAL);
    w.u8(TG_LOOP, e->loopnext);
    w.u8(TG_KIT, chop_kit().want < 0 ? 0 : chop_kit().want);
    for (int t = TG_KEY; t <= TG_HITHI; t++) {
        for (int i = 0; i < kCRows; i++) b[i] = get(e->row[i], t);
        w.raw((uint8_t)t, b, kCRows);
    }
}
PS_COLD(chop_slot) bool save_slot(int n) { return ps_save(*this, n); }
// Pattern n, the saved one or the built-in, for the next bar line.
PS_COLD(chop_choose) void choose(int n) {
    const ChopPat &p = kChopPats[n];
    chop_pattern(n, e->next);
    memcpy(nval, val, sizeof nval);
    nval[TEMPO] = (uint8_t)(((p.bpm - 60) * 127 + 70) / 140);
    nval[PITCH] = 64; nval[CUTOFF] = 127; nval[RESO] = nval[CRUSH] = 0; nval[DELAY] = p.delay;
    int l = p.loop, kit = -1;
    if (ps_saved(n)) {
        const PsReader r = ps_reader(n);
        uint8_t b[kCRows], x[NVAL];
        if (r.bytes(TG_VALS, x, NVAL, 128)) for (int i = 0; i < NVAL; i++) if (in_pattern(i)) nval[i] = x[i];
        r.u8(TG_LOOP, l, kCLoops);
        r.u8(TG_KIT, kit, kCKits);
        for (int t = TG_KEY; t <= TG_HITHI; t++)
            if (r.bytes((uint8_t)t, b, kCRows, limit(t))) for (int i = 0; i < kCRows; i++) put(e->next[i], t, b[i]);
    }
    npat = (int8_t)n;
    if (kit >= 0) e->ask_kit(kit);
    e->queue(l);
}
void take_vals(const uint8_t *v) {
    for (int i = 0; i < NVAL; i++)
        if (in_pattern(i) && !(i == TEMPO && lock) && v[i] != val[i]) { set(i, v[i]); picked[i] = false; }
}
void follow() {  // a pattern was taken, at a bar line or at once: its panel
    if (loads == e->loads) return;
    loads = e->loads;
    memcpy(oval, val, sizeof oval);
    take_vals(nval);
    cur = npat;
}
void undo() {
    if (!e->undo() || !e->old_load) return;
    uint8_t v[NVAL];
    memcpy(v, oval, sizeof v);
    memcpy(oval, val, sizeof oval);
    take_vals(v);
}
void pad(int p, uint8_t v) {
    const uint16_t m = (uint16_t)(1 << p);
    const int g = pat || erase ? (int)PSG_NONE : psg.take(ticks);
    if (!pat && !erase && g == PSG_NONE) { quiet &= (uint16_t)~m; e->pad_on(p, v); return; }
    quiet |= m;
    e->pressure[p] = 0.0f;
    if (g == PSG_SAVE) { if (save_slot(p)) cur = (int8_t)p; }
    else if (g == PSG_RESTORE) ps_clear(p);
    else if (pat && erase) e->ask_kit(p);
    else if (pat) choose(p);
    else e->clear_pad(p);
}
    void midi(uint8_t s, uint8_t d1, uint8_t d2) {
        const uint8_t next = (uint8_t)((tail + 1) % kRing);
        if (next == head) return;  // full: drop
        ring[tail].s = s; ring[tail].d1 = d1; ring[tail].d2 = d2;
        __asm__ volatile("" ::: "memory");
        tail = next;
    }
    void tick() {
        ticks++;
        follow();
        while (head != tail) {
            const uint8_t s = ring[head].s, a = ring[head].d1, b = ring[head].d2;
            head = (uint8_t)((head + 1) % kRing);
            handle(s, a, b);
            follow();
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
            if (p >= 0) { if (on) pad(p, b); else { e->pressure[p] = 0.0f; quiet &= (uint16_t)~(1 << p); } }
        } else if (type == 0xA0 && ch == 9) {
            const int p = chop_pad(a);
            if (p >= 0 && !(quiet >> p & 1)) e->pressure[p] = (float)b;
        } else if (type == 0xE0 && ch == 0) {
            const int v = ((int)b << 7 | a) - 8192;
            e->bend = v < 0 ? (float)v * (1.0f / 8192.0f) : (float)v * (1.0f / 8191.0f);
        } else if (type == 0xB0 && ch == 0) {
            if (a == 1) e->back_steps = 1 + b / 32;
            else if (a >= 71 && a <= 79) fader(a - 71, b);
        } else if (type == 0xB0 && ch == 15) {
            if (a == 104) pat = b > 0;
            else if (a == 105) erase = b > 0;
            else if (psg.cc(a, b, ticks)) return;
            else if (b == 0) return;
            else if (a == 118) lock = !lock;
            else if (a == 77) undo();
            else if (a == 115) { if (e->playing) e->stop(); else e->play(); }
            else if (a == 116) e->stop();
            else if (a == 117) {
                if (erase) e->clear_pattern();
                else {
                    if (!e->recording) e->snapshot(false);
                    if (!e->playing) { e->play(); e->recording = true; }
                    else e->recording = !e->recording;
                }
            }
        }
    }
};

}  // namespace freak

#endif
