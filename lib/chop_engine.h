// chop_engine.h: a loop sculpted on the keys (Nuno, 2026-12-28: "a way of
// using the keyboard in order to sculpt the loop in realtime"), after the
// effect-per-step drum machine PSI Drum 2 (its help file, not its code).
// lib/chop_ctl.h maps the Launchkey onto it.
//
// The loop never stops. A 64-bit phase `ph` (2^32 = one bar) runs from Play;
// a loop is one bar long, stretched with its pitch, and 16 slices of a 16th.
// With nothing held the engine plays the loop at the phase (the slip). A
// gesture (ChopRow: a slice key, a second one, effects, a velocity) bends
// where the sound is read, never the phase, so when it ends the loop is
// where it would have been. Invariant: at every step boundary with nothing
// held or recorded, the read position is the phase's, within kCSnap frames.
//
// Gestures act on the 16th grid. A key in the first half of a step (late)
// plays at once and belongs to that step; in the second half (early) it
// waits for the next one: at most half a step. A release acts at the next
// step. So the state is constant over a step, and recording stores it: a
// pattern is 32 rows of one gesture each, an effect per step.
//
// The position a gesture reads at step phase b, in loop phase:
//   L(b) = S + dir * e(b - base),  e(r) = r, r/2 (HALF), r - floor(r/T) T/2 (BACK)
// folded into [lo, lo + n) slices when two slice keys are held. S, base and
// dir are set when the gesture starts (apply). Between steps the voice runs
// freely; at a step it is restarted, with a crossfade, only if it is not
// where L says (sync). A retrigger replaces the step sync by its own grid.
//
// The loop then goes through CRUSH (fewer bits, held samples), a low-pass and
// a mono delay of three steps; the hits stay dry.
//
// Choices to veto: a new sound fades in over 0.5 ms, the old one out over
// 2 ms; linear interpolation; pitched up, a slice ends early and leaves a
// gap (its successor's attack must not sound twice).
// Header-only, C++11, no allocation; every type a POD. Single-precision
// floats; 64-bit integer divisions only at steps, never per sample.
#ifndef CHOP_ENGINE_H
#define CHOP_ENGINE_H

#include <stdint.h>
#include <string.h>

#include "freak_dsp.h"
#include "grains.h"

namespace freak {

const int kCLoops = 6, kCPads = 16, kCRows = 32;
const uint8_t kCNone = 0xFF;
const uint64_t kCStep = 1ull << 28;  // a 16th; a bar is 1 << 32
const int32_t kCSnap = 48;           // frames: closer than this, a voice is in place

// Effects held on the lowest octave, C to B.
enum {
    CX_R8 = 1 << 0, CX_R8T = 1 << 1, CX_R16 = 1 << 2, CX_R16T = 1 << 3, CX_R32 = 1 << 4, CX_R64 = 1 << 5,
    CX_BACK = 1 << 6, CX_REV = 1 << 7, CX_FALL = 1 << 8, CX_HALF = 1 << 9, CX_RISE = 1 << 10, CX_STOP = 1 << 11
};
const uint16_t kCRetrigs = 0x3F;
static const uint8_t kCHitsPerBar[6] = {8, 12, 16, 24, 32, 64};

struct ChopRow {
    uint8_t key;    // slice 0..15 of the latest key, kCNone: none
    uint8_t other;  // the other slice held, kCNone: none
    uint8_t back;   // the key is a black one: the slice backwards
    uint8_t vel;    // 1..127
    uint16_t fx;    // CX_*
    uint8_t fresh;  // the key was struck at this step
    uint8_t hvel;   // the pads' velocity
    uint16_t hits;  // pads struck at this step
    bool any() const { return key != kCNone || fx != 0; }
    void clear() { memset((void *)this, 0, sizeof *this); key = other = kCNone; }
};

struct ChopBank {  // written by a loader thread: publish sets ok last
    GrainSource loop[kCLoops], pad[kCPads];
    volatile uint8_t loop_ok[kCLoops], pad_ok[kCPads];
};
// Two banks: the kit playing and a spare, which the loader fills while the
// other plays (chop_kit_loader.h); the engine swaps them.
static ChopBank g_chop_banks[2];
static volatile uint8_t g_chop_cur;
inline ChopBank &chop_bank() { return g_chop_banks[g_chop_cur]; }
inline ChopBank &chop_spare() { return g_chop_banks[g_chop_cur ^ 1]; }
// The request, between the DSP thread and the loader (one core, the loader
// below). DSP: IDLE -> CLEAR (the spare's last voices fade) -> ASK, and
// READY / FAILED -> IDLE or ASK; the loader: ASK -> LOADING -> READY / FAILED.
// `want` may change at any time: the loader starts again when it sees it,
// and a kit that is not (or no longer) the wanted one is never swapped in.
enum { CKIT_IDLE, CKIT_CLEAR, CKIT_ASK, CKIT_LOADING, CKIT_READY, CKIT_FAILED };
const int kCKits = 16;
struct ChopKit {
    volatile uint8_t state;
    volatile int8_t want, loaded, cur;  // kits 0..15, -1 none; loaded: in the spare
    uint8_t wait;
    bool bench;                         // no loader: a request fails at once
};
static ChopKit g_chop_kit;
inline ChopKit &chop_kit() { return g_chop_kit; }
inline void chop_publish(GrainSource &dst, volatile uint8_t &ok, const GrainSource &s) {
    dst = s;
    __asm__ volatile("" ::: "memory");
    ok = 1;
}

struct CVoice {
    const int16_t *d;
    int32_t len, pos;
    int32_t frac, inc;  // 16.16; inc < 0 plays backwards
    float g, env, denv;
    bool wrap, on;
    void start(const GrainSource &s, int32_t p, bool loop, float gain) {
        d = s.data; len = s.len; pos = p; frac = 0; inc = 0;
        g = gain; env = 0.0f; denv = 1.0f / 24.0f;  // 0.5 ms
        wrap = loop; on = true;
    }
    void release() { if (denv >= 0.0f) denv = -1.0f / 96.0f; }  // 2 ms from full
    // Adds n samples. |inc| < 16.0, len >= 256 (start's callers), so one
    // correction brings pos back into [0, len).
    void render(float *out, int n) {
        if (!on) return;
        const float k = g * (1.0f / 32768.0f);
        for (int i = 0; i < n; i++) {
            int32_t q = pos + 1;
            if (q >= len) {
                if (!wrap) { on = false; return; }
                q = 0;
            }
            const float a = (float)d[pos], b = (float)d[q];
            out[i] += (a + (b - a) * (float)frac * (1.0f / 65536.0f)) * k * env;
            env += denv;
            if (env >= 1.0f) { env = 1.0f; denv = 0.0f; }
            else if (env <= 0.0f) { on = false; return; }
            const int32_t f = frac + inc;
            pos += f >> 16;  // arithmetic shift (GCC): floor, for both directions
            frac = f & 0xFFFF;
            if (pos >= len) { if (wrap) pos -= len; else { on = false; return; } }
            else if (pos < 0) { if (wrap) pos += len; else { on = false; return; } }
        }
    }
};

struct ChopEngine {
    static const int kFades = 4, kHits = 6;
    // ---- controls (chop_ctl.h)
    float bpm, semis, bend;                 // bend -1..1: down brakes the tape, up an octave
    float loop_gain, hit_gain, master;
    float cutoff, q, crush, echo;           // Hz; 0.7..12; 0..1, 0 off; the delay's level
    int back_steps;                         // BACK: every so many steps, half of them again
    // ---- clock
    uint64_t ph, next_step, next_hit;
    bool playing, recording;
    // ---- what the hands hold
    uint8_t held[8], hback[8];              // slice keys, oldest first
    int nheld;
    uint8_t lvel;
    uint16_t fxheld, fxnow, fxnext;         // held; tapped, kept for this step; for the next
    ChopRow tap, tapnext;                   // a key struck and maybe already released
    bool fresh, freshnext;
    int loop, loopnext;
    float pressure[kCPads];
    uint16_t skip;                          // pads just played by hand ahead of their row
    // ---- the gesture sounding
    ChopRow act;
    uint64_t S, base;
    int dir, lo, cnt;
    int hits;                               // retriggers a bar, 0: none
    uint64_t RS, rbase;
    uint32_t rk;
    float oct;
    // ---- the pattern
    ChopRow row[kCRows], next[kCRows], old[kCRows];  // playing; chosen, for the next bar line; for undo
    bool pend, old_ok, old_load;            // old_load: undo goes back over a pattern change
    int nloop, oldloop;
    uint32_t roff, loads;                   // the row at phase 0; patterns taken so far
    // ---- sound
    CVoice v, fade[kFades], hv[kHits], hfade[kHits];
    int nfade, nhit;
    uint8_t vloop;
    int32_t left;                           // frames to the end of the slice
    float gl, gh, gm, ge;                   // level ramps
    Svf flt;
    float fc, fq, held_x;                   // the filter's, slewed; CRUSH's held sample
    float hold;
    Delay dly;
    uint32_t restarts;                      // for the tests

    static const int kDelayLen = 36864;     // three steps at 60 BPM are 36000 samples
    void init(float *delay_mem = 0) {
        memset((void *)this, 0, sizeof *this);
        flt.init(); dly.init(delay_mem, kDelayLen);
        cutoff = fc = 20000.0f; q = fq = 0.7071f;
        bpm = 165.0f; loop_gain = hit_gain = 0.7f; master = 0.8f; back_steps = 2;
        gl = loop_gain; gh = hit_gain; gm = master;
        dir = 1; cnt = 16; vloop = kCNone;
        for (int i = 0; i < kCRows; i++) row[i].clear();
        act.clear(); tap.clear(); tapnext.clear();
        ChopKit &k = chop_kit();
        k.state = CKIT_IDLE; k.want = k.loaded = k.cur = -1;
    }

    // ---- patterns
    void snapshot(bool load) { memcpy((void *)old, row, sizeof row); oldloop = loopnext; old_ok = true; old_load = load; }
    void clear_pattern() { snapshot(false); for (int i = 0; i < kCRows; i++) row[i].clear(); }
    void clear_pad(int p) { snapshot(false); for (int i = 0; i < kCRows; i++) row[i].hits &= (uint16_t)~(1 << p); }
    // A pattern (written into `next` by the caller) for the next bar line, or
    // now if stopped. It waits for a kit on its way: both change together.
    void queue(int l) { nloop = l; pend = true; if (!playing) take(0); }
    void take(uint64_t b) {
        snapshot(true);
        memcpy((void *)row, next, sizeof row);
        loopnext = nloop;
        if (!playing) loop = nloop;
        pend = false;
        roff = (uint32_t)(0 - (b >> 28)) & (kCRows - 1);
        loads++;
    }
    bool undo() {  // and redo
        if (!old_ok) return false;
        for (int i = 0; i < kCRows; i++) { const ChopRow r = row[i]; row[i] = old[i]; old[i] = r; }
        if (old_load) { const int l = loopnext; loopnext = oldloop; oldloop = l; if (!playing) loop = loopnext; }
        return true;
    }

    // ---- kits
    bool settled() const { return chop_kit().state == CKIT_IDLE; }
    void ask_kit(int n) {
        ChopKit &k = chop_kit();
        if (n < 0 || n >= kCKits || (k.state == CKIT_IDLE && n == k.cur)) return;
        k.want = (int8_t)n;
        if (k.state != CKIT_IDLE) return;
        // what still rings from the spare must end before it is written
        for (int i = 0; i < kFades; i++) let_go(fade[i]);
        for (int i = 0; i < kHits; i++) { let_go(hv[i]); let_go(hfade[i]); }
        let_go(v);
        k.wait = 8;  // blocks: 128 samples, the fade is 96
        k.state = CKIT_CLEAR;
    }
    static void let_go(CVoice &x) {
        if (!x.on) return;
        const ChopBank &b = chop_bank();
        for (int i = 0; i < kCLoops; i++) if (b.loop_ok[i] && b.loop[i].data == x.d) return;
        for (int i = 0; i < kCPads; i++) if (b.pad_ok[i] && b.pad[i].data == x.d) return;
        x.release();
    }
    void swap_kit() {
        ChopKit &k = chop_kit();
        g_chop_cur = g_chop_cur ^ 1;
        k.cur = k.loaded;
        vloop = kCNone;  // the loop starts again from the new bank, crossfaded
        k.state = CKIT_IDLE;
    }
    void kit_tick() {
        ChopKit &k = chop_kit();
        switch (k.state) {
        case CKIT_CLEAR: if (--k.wait == 0) k.state = CKIT_ASK; break;
        case CKIT_ASK: if (k.bench) { k.want = k.cur; k.state = CKIT_IDLE; } break;
        case CKIT_READY:
            if (k.loaded != k.want) k.state = CKIT_ASK;
            else if (!playing || k.cur < 0) swap_kit();  // else at the bar line (step)
            break;
        case CKIT_FAILED:
            if (k.loaded != k.want) k.state = CKIT_ASK;
            else if (k.cur < 0 && k.loaded != 0) { k.want = 0; k.state = CKIT_ASK; }  // a saved pattern's kit is gone: kit 1
            else { k.want = k.cur; k.state = CKIT_IDLE; }
            break;
        default: break;
        }
    }

    // ---- transport
    void play() {
        if (playing) return;
        playing = true; ph = 0; next_step = 0; roff = 0;
        act.clear(); hits = 0; oct = 0.0f; dir = 1; S = base = 0; lo = 0; cnt = 16;
        drop();
    }
    void stop() { playing = recording = false; act.clear(); hits = 0; oct = 0.0f; drop(); }
    void drop() { if (v.on) { v.release(); push(v); v.on = false; } }

    // ---- hands (called between blocks)
    void key_on(int s, bool back, int vel) {
        if (nheld == 8) { memmove(held, held + 1, 7); memmove(hback, hback + 1, 7); nheld = 7; }
        held[nheld] = (uint8_t)s; hback[nheld] = back; nheld++;
        lvel = (uint8_t)vel;
        if (!playing) {  // audition
            start(back ? (uint64_t)(s + 1) << 28 : (uint64_t)s << 28, back ? -1 : 1, vel_gain(vel));
            left = 0x7FFFFFFF;
            return;
        }
        ChopRow t = live_keys();
        if (in_first_half()) { tap = t; fresh = true; apply_now(); }
        else { tapnext = t; freshnext = true; }
    }
    void key_off(int s, bool back) {
        for (int i = 0; i < nheld; i++)
            if (held[i] == s && (hback[i] != 0) == back) {
                memmove(held + i, held + i + 1, (size_t)(nheld - i - 1));
                memmove(hback + i, hback + i + 1, (size_t)(nheld - i - 1));
                nheld--;
                break;
            }
        if (!playing && nheld == 0) drop();
    }
    void fx_on(int i) {
        const uint16_t m = (uint16_t)(1 << i);
        fxheld |= m;
        if (!playing) return;
        if (in_first_half()) { fxnow |= m; apply_now(); } else fxnext |= m;
    }
    void fx_off(int i) { fxheld &= (uint16_t)~(1 << i); }
    void pad_on(int p, int vel) {
        hit(p, vel);
        pressure[p] = 0.0f;
        if (!playing || !recording) return;
        const bool now = in_first_half();
        ChopRow &r = row[now ? row_at(next_step - kCStep) : row_at(next_step)];
        r.hits |= (uint16_t)(1 << p);
        r.hvel = (uint8_t)vel;
        if (!now) skip |= (uint16_t)(1 << p);
    }

    // ---- sound: one block, mono, added to nothing (overwrites out)
    void render(float *out) {
        kit_tick();
        float L[kBlock], H[kBlock];
        for (int i = 0; i < kBlock; i++) L[i] = H[i] = 0.0f;
        const uint32_t inc = (uint32_t)(bpm * (4294967296.0f / (240.0f * kSampleRate)));  // phase a sample
        const float bs = inc * (1.0f / (float)kCStep) * kBlock;                             // steps a block
        if (act.fx & CX_FALL) oct = clampf(oct - 0.5f * bs, -3.0f, 3.0f);
        if (act.fx & CX_RISE) oct = clampf(oct + 0.5f * bs, -3.0f, 3.0f);
        int i = 0;
        while (i < kBlock) {
            int n = kBlock - i;
            if (playing) {
                while (ph >= next_step) step();
                while (hits && ph >= next_hit) retrigger();
                uint64_t to = next_step - ph;
                if (hits && next_hit - ph < to) to = next_hit - ph;
                const uint64_t whole = (uint64_t)inc * (uint32_t)n;
                if (to < whole) n = (int)(((uint32_t)to + inc - 1) / inc);  // to < 16 inc < 2^32; >= 1
            }
            set_rates(inc, n);
            v.render(L + i, n);
            for (int k = 0; k < kFades; k++) fade[k].render(L + i, n);
            for (int k = 0; k < kHits; k++) { hv[k].render(H + i, n); hfade[k].render(H + i, n); }
            if (playing) ph += (uint64_t)inc * (uint32_t)n;
            i += n;
        }
        // levels: a one-pole a block (tau 5 ms), ramped over it
        const float st = act.fx & CX_STOP ? 0.0f : 1.0f, brake = bend < -0.875f ? (1.0f + bend) * 8.0f : 1.0f;
        const float t1 = loop_gain * st * brake;
        const float d1 = 0.0645f * (t1 - gl) / kBlock, d2 = 0.0645f * (hit_gain - gh) / kBlock, d3 = 0.0645f * (master - gm) / kBlock;
        const float d4 = 0.0645f * (echo - ge) / kBlock;
        if (crush > 0.0f) {
            const float qs = fast_exp2(11.0f - 8.0f * crush), iq = 1.0f / qs, h = 1.0f + 11.0f * crush * crush;  // 12 to 4 bits
            for (int k = 0; k < kBlock; k++) {
                hold -= 1.0f;
                if (hold <= 0.0f) { hold += h; held_x = (float)(int32_t)(L[k] * qs + (L[k] < 0.0f ? -0.5f : 0.5f)) * iq; }
                L[k] = held_x;
            }
        }
        fc += 0.0645f * (cutoff - fc); fq += 0.0645f * (q - fq);
        flt.set(fc, fq);
        const float dt = 3.0f * 15.0f * kSampleRate / bpm;
        for (int k = 0; k < kBlock; k++) {
            gl += d1; gh += d2; gm += d3; ge += d4;
            const float x = flt.process(L[k], 0) * gl;
            out[k] = knee((x + ge * dly.process(x, dt, 0.45f) + H[k] * gh) * gm);
        }
    }

    // ---- inside
    static float vel_gain(int vel) { const float u = (float)vel * (1.0f / 127.0f); return 0.2f + 0.8f * u * u; }
    static float knee(float x) {  // x up to 0.8, then bends towards 1: |out| < 1
        const float a = x < 0.0f ? -x : x;
        if (a <= 0.8f) return x;
        const float z = (a - 0.8f) * 5.0f, y = 0.8f + 0.19f * z / (1.0f + z) ;
        return x < 0.0f ? -y : y;
    }
    int row_at(uint64_t b) const { return (int)(((uint32_t)(b >> 28) + roff) & (kCRows - 1)); }
    bool in_first_half() const { return ph < next_step ? next_step - ph > kCStep / 2 : false; }
    ChopRow live_keys() const {
        ChopRow r; r.clear();
        if (nheld > 0) {
            r.key = held[nheld - 1]; r.back = hback[nheld - 1]; r.vel = lvel;
            if (nheld > 1 && held[nheld - 2] != r.key) r.other = held[nheld - 2];
        }
        return r;
    }
    ChopRow live() const {
        ChopRow r = live_keys();
        if (r.key == kCNone && tap.key != kCNone) r = tap;
        r.fx = (uint16_t)(fxheld | fxnow);
        r.fresh = fresh;
        return r;
    }
    void keep(const ChopRow &r, uint64_t b) {  // into the pattern, its pads kept
        if (!recording || !r.any()) return;
        ChopRow &p = row[row_at(b)];
        const uint16_t h = p.hits; const uint8_t hv_ = p.hvel;
        p = r; p.hits = h; p.hvel = hv_;
    }
    uint64_t where(uint64_t b) const {  // L(b)
        uint64_t r = b - base;
        if (act.fx & CX_HALF) r >>= 1;
        if (act.fx & CX_BACK) { const uint64_t T = (uint64_t)back_steps << 28; r -= r / T * (T / 2); }
        if (cnt >= 16) return dir > 0 ? S + r : S - r;
        const int64_t R = (int64_t)cnt << 28;
        int64_t x = (int64_t)(S & 0xFFFFFFFFu);
        if (dir < 0 && x == 0) x = 1ll << 32;  // the bar's end, not its start
        x -= (int64_t)lo << 28;
        x = (dir > 0 ? x + (int64_t)r : x - (int64_t)r) % R;
        // backwards a position is an end: 0 is the span's end, R
        if (dir > 0 ? x < 0 : x <= 0) x += R;
        return (uint64_t)(((int64_t)lo << 28) + x);
    }
    bool free_run() const { return bend < -0.05f || ((act.fx & (CX_FALL | CX_RISE)) && !hits); }

    void push(const CVoice &x) {
        fade[nfade] = x;
        nfade = (nfade + 1) % kFades;
    }
    int32_t frame(uint64_t p, int d, const GrainSource &s) const {
        int32_t f = (int32_t)(((p & 0xFFFFFFFFu) * (uint32_t)s.len) >> 32);
        if (d < 0) f = f > 0 ? f - 1 : s.len - 1;
        return f;
    }
    bool ready(int l) const { return chop_bank().loop_ok[l] && chop_bank().loop[l].len >= 256; }
    void start(uint64_t p, int d, float g) {
        drop();
        if (!ready(loop)) return;
        const GrainSource &s = chop_bank().loop[loop];
        v.start(s, frame(p, d, s), true, g);
        v.inc = d;  // its sign: set_rates gives the size
        vloop = (uint8_t)loop;
        left = s.len / 16;
        restarts++;
    }
    float gain() const { return act.key != kCNone ? vel_gain(act.vel) : 1.0f; }
    // The voice where L(b) says, restarted only if it is elsewhere.
    void sync(uint64_t b, bool force) {
        const uint64_t p = where(b);
        if (!ready(loop)) { drop(); return; }
        const GrainSource &s = chop_bank().loop[loop];
        if (!force && v.on && v.denv >= 0.0f && vloop == loop && (v.inc < 0) == (dir < 0) && v.g == gain()) {
            int32_t e = v.pos - frame(p, dir, s);
            if (e > s.len / 2) e -= s.len;
            if (e < -s.len / 2) e += s.len;
            if (e < kCSnap && e > -kCSnap) { left = s.len / 16; return; }
        }
        start(p, dir, gain());
    }
    void retrigger() {
        start(RS, dir, gain());
        rk++;
        next_hit = rbase + (((uint64_t)rk << 32) + (uint32_t)hits - 1) / (uint32_t)hits;
    }
    // Make r the gesture sounding from step phase b. Returns whether the
    // sound must restart now even in the middle of a step (a late key).
    bool apply(const ChopRow &r, uint64_t b) {
        const bool struck = r.fresh && r.key != kCNone;
        if (!struck && r.key == act.key && r.other == act.other && r.back == act.back && r.fx == act.fx) return false;
        const uint16_t was = act.fx;
        const bool had_key = act.key != kCNone, other_key = struck || r.key != act.key || r.back != act.back;
        const int bend_fx = CX_REV | CX_HALF | CX_BACK;
        const uint64_t at = where(b);
        const bool same_key = !struck && r.key != kCNone && had_key && r.key == act.key && r.back == act.back;
        const int d = ((r.key != kCNone && r.back) != ((r.fx & CX_REV) != 0)) ? -1 : 1;
        const bool turned = (r.fx & CX_REV) && !(was & CX_REV);
        if (r.key != kCNone && !same_key) S = (uint64_t)(d < 0 ? r.key + 1 : r.key) << 28;
        else if (r.key != kCNone) S = at;
        else if (r.fx & bend_fx) S = had_key || !(was & bend_fx) ? b : at;
        else S = b;
        base = b;
        dir = d;
        if (r.key != kCNone && r.other != kCNone) {
            lo = r.key < r.other ? r.key : r.other;
            cnt = (r.key < r.other ? r.other : r.key) - lo + 1;
        } else { lo = 0; cnt = 16; }
        if (!(r.fx & (CX_FALL | CX_RISE)) || !(was & (CX_FALL | CX_RISE))) oct = 0.0f;
        act = r;
        int h = 0;
        for (int i = 0; i < 6; i++) if (r.fx & (1 << i)) h = kCHitsPerBar[i];  // the fastest held
        const bool rnew = !hits || other_key || turned;  // else only the rate changes: the same sound
        if (h != hits || (h && rnew)) {
            if (rnew) RS = S;
            rbase = next_hit = b;
            rk = 0;
            hits = h;
        }
        return struck || turned;
    }
    void apply_now() {  // a late key or effect, inside the step that began at b
        const uint64_t b = next_step - kCStep;
        const ChopRow r = live();
        keep(r, b);
        const int h0 = hits;
        const bool jump = apply(r, b);
        fresh = false;
        if (hits) {  // the first hit now, the next ones on the grid
            if (hits != h0 || jump) {
                start(RS, dir, gain());
                rk = (uint32_t)(((ph - rbase) * (uint32_t)hits) >> 32) + 1;
                next_hit = rbase + (((uint64_t)rk << 32) + (uint32_t)hits - 1) / (uint32_t)hits;
            }
        } else if (jump) start(S, dir, gain());
    }
    void step() {
        const uint64_t b = next_step;
        next_step += kCStep;
        if ((uint32_t)b == 0) {  // a bar line
            if (chop_kit().state == CKIT_READY && chop_kit().loaded == chop_kit().want) swap_kit();
            if (pend && settled()) take(b);
        }
        loop = loopnext;
        // what was tapped early becomes this step's
        tap = tapnext; tapnext.clear();
        fxnow = fxnext; fxnext = 0;
        fresh = freshnext; freshnext = false;
        ChopRow r = live();
        const ChopRow &p = row[row_at(b)];
        if (r.any()) keep(r, b);
        else { r = p; r.hits = 0; }
        for (int k = 0; k < kCPads; k++) {
            if ((p.hits >> k & 1) && !(skip >> k & 1)) hit(k, p.hvel);
            else if (pressure[k] >= 96.0f) hit(k, (int)pressure[k]);  // a pad pressed hard rolls
        }
        skip = 0;
        const bool jump = apply(r, b);
        fresh = false;
        if (!hits && (jump || !free_run())) sync(b, jump);
        else if (!hits && !v.on) sync(b, false);
    }
    void hit(int p, int vel) {
        if (p < 0 || p >= kCPads || !chop_bank().pad_ok[p]) return;
        const GrainSource &s = chop_bank().pad[p];
        if (s.len < 256) return;
        // the same pad again fades its old voice; else a free voice, else the next in turn
        int k = -1;
        for (int i = 0; i < kHits; i++) if (hv[i].on && hv[i].d == s.data) k = i;
        for (int i = 0; k < 0 && i < kHits; i++) if (!hv[i].on) k = i;
        if (k < 0) { k = nhit; nhit = (nhit + 1) % kHits; }
        if (hv[k].on) { hv[k].release(); hfade[k] = hv[k]; }
        hv[k].start(s, 0, false, vel_gain(vel));
        hv[k].inc = (int32_t)(clampf(s.ratio, 0.25f, 4.0f) * 65536.0f);
    }
    // The loop voice's rate, and the end of its slice when it runs ahead.
    void set_rates(uint32_t inc, int n) {
        if (!v.on) return;
        const float fit = (float)v.len * (float)inc * (1.0f / 4294967296.0f);
        float r = semis == 0.0f && oct == 0.0f && bend <= 0.0f ? 1.0f : fast_exp2(semis * (1.0f / 12.0f) + oct + (bend > 0.0f ? bend : 0.0f));
        const bool ahead = r > 1.01f;
        if (act.fx & CX_HALF) r *= 0.5f;
        if (bend < -0.05f) r *= 1.0f + bend;
        const float f = clampf(fit * r, 0.0f, 15.0f);
        const int32_t q = (int32_t)(f * 65536.0f + 0.5f), was = v.inc;
        v.inc = was < 0 ? -(q > 0 ? q : 1) : q;
        if (playing && ahead && !hits && !free_run()) {
            const int32_t len16 = act.fx & CX_HALF ? v.len / 32 : v.len / 16;
            if (left > len16) left = len16;
            left -= (int32_t)(f * (float)n + 0.5f);
            if (left <= (int32_t)(f * 112.0f)) drop();
        }
    }
};

static ChopEngine g_chop;  // one per patch
inline ChopEngine &chop() { return g_chop; }

}  // namespace freak

#endif
