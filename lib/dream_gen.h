// dream_gen.h: the "dream" patch's generator: it plays by itself, slowly,
// with no beat. The keys set the harmony (lib/dream_ctl.h); this file
// decides when and which notes sound.
//
// Loops. kDLoops = 8 loops, two in each of four layers (DEEP, MID, HIGH,
// AIR: an octave below the register, at it, an octave and two above). Loop
// i runs a cycle of period
//   T_i = CYCLE * mul(layer) * (1 + SPREAD q_i) * (1 + j_i) / (1 + SCATTER)
// with q_i fractional parts of multiples of the golden ratio (my choice:
// they spread the periods evenly and no two are in a simple ratio) and j_i
// a small random offset (+-3 %) drawn at each seed. Once per cycle the loop
// arrives: first, with probability MUTATE, its note moves by one or two
// steps of its layer's note list (a random walk, reflected at the ends);
// then, with probability DENSITY (raised by SCATTER, lowered by HUSH), it
// strikes its note. A struck note is held for 0.45 T_i (0.8 .. 8 s), then
// released; with probability SHIMMER a second, softer note sounds an octave
// above. Each loop keeps its note between cycles, so the music is a few
// slowly shifting repeated notes whose combinations rarely recur (the
// periods are incommensurate in practice: assumed, not a theorem about
// floats).
//
// Harmony. The note pool is a 12-bit pitch-class mask (the controller sets
// it from the keys or the scale). Each layer's list holds the notes of the
// mask within RANGE octaves around its centre, clamped to MIDI 24..108;
// a mask with no note in range falls back to the mask's note nearest the
// centre (so a list is never empty while the mask is not). When the pool or
// the range changes, each loop moves to the new list's note nearest its own
// (voice leading: the music glides into a new harmony, it does not jump).
//
// Guarantees (tests/test_dream.cpp checks them over long runs):
//  - No flood: a loop strikes at most once per cycle (plus its shimmer), and
//    T_i >= 4 s * 0.8 * 0.97 / 2 = 1.55 s, so at most 2 * 8 / 1.55 = 10.3
//    notes per second at the most extreme settings (proved from the
//    periods' bounds; a loop cannot arrive twice in one tick).
//  - No stall: with DENSITY > 0 (after HUSH), a layer on and a pool, the
//    gap between two notes is at most G + T_max, where G is the longest
//    period: after G ticks without a note the next arrival strikes for sure
//    (the gap guard), and every loop arrives once per period (proved).
//  - Determinism: the state evolves only from the seed and the inputs
//    (splitmix32 streams, one per kind of draw), so the same seed and the
//    same controls give the same notes (tested bit for bit).
//
// Header-only, C++11, no libm, every struct a POD.
#ifndef DREAM_GEN_H
#define DREAM_GEN_H

#include <stdint.h>

#include "dream_voice.h"

namespace freak {

const int kDLoops = 8;
const int kDLayers = 4;
const int kDMaxList = 48;          // notes per layer list (3 octaves + 1 = 37 at most)
const int kDLowNote = 24, kDHighNote = 108;
const int kDGenEvents = 2 * kDLoops;  // at most one strike and one shimmer per loop per tick
enum { DLAYER_DEEP, DLAYER_MID, DLAYER_HIGH, DLAYER_AIR };
static const char *const kDLayerNames[kDLayers] = {"DEEP", "MID", "HIGH", "AIR"};
static const int kDLayerOffset[kDLayers] = {-12, 0, 12, 24};      // semitones from the register
static const float kDLayerMul[kDLayers] = {1.6f, 1.0f, 0.8f, 1.3f};  // period factor
static const float kDLayerVel[kDLayers] = {0.85f, 0.75f, 0.65f, 0.5f};
// frac(k phi) for k = 0..7, phi = (1 + sqrt 5)/2: the periods' spread
static const float kDLoopQ[kDLoops] = {0.0f, 0.618034f, 0.236068f, 0.854102f, 0.472136f, 0.090170f, 0.708204f, 0.326238f};
static const float kDLoopPan[kDLoops] = {-0.6f, 0.5f, -0.3f, 0.75f, -0.8f, 0.3f, 0.6f, -0.45f};
const float kDMinCycle = 4.0f, kDMaxCycle = 40.0f;  // CYCLE's range (s)
const float kDMaxSpread = 1.5f;

// Scales (Track < >), as pitch-class masks above the root (bit i = i semitones).
enum { DSC_PENTA_MAJ, DSC_PENTA_MIN, DSC_LYDIAN, DSC_DORIAN, DSC_AEOLIAN, DSC_SUS, DSC_FIFTHS, DSC_WHOLE, NUM_DSC };
static const char *const kDScaleNames[NUM_DSC] = {"MAJOR PENTATONIC", "MINOR PENTATONIC", "LYDIAN", "DORIAN",
                                                  "AEOLIAN", "SUSPENDED", "FIFTHS", "WHOLE TONE"};
static const uint16_t kDScaleMask[NUM_DSC] = {
    (1 << 0) | (1 << 2) | (1 << 4) | (1 << 7) | (1 << 9),                                // 1 2 3 5 6
    (1 << 0) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 10),                               // 1 b3 4 5 b7
    (1 << 0) | (1 << 2) | (1 << 4) | (1 << 6) | (1 << 7) | (1 << 9) | (1 << 11),         // lydian
    (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 10),         // dorian
    (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10),         // aeolian
    (1 << 0) | (1 << 2) | (1 << 5) | (1 << 7),                                           // 1 2 4 5
    (1 << 0) | (1 << 7),                                                                 // 1 5
    (1 << 0) | (1 << 2) | (1 << 4) | (1 << 6) | (1 << 8) | (1 << 10)};                   // whole tone
inline uint16_t d_rot12(uint16_t m, int r) {
    r = ((r % 12) + 12) % 12;
    return (uint16_t)(((m << r) | (m >> (12 - r))) & 0xFFF);
}

// What the generator reads, from the controller, once per tick.
struct DGenParams {
    float density;          // 0..1, probability that an arriving loop strikes
    float cycle_s;          // CYCLE, s
    float spread;           // 0..kDMaxSpread
    float range_oct;        // 0.5..3
    int reg;                // the register: the MID layer's centre (MIDI)
    float mutate;           // 0..1
    float dynamics;         // 0..1: velocity spread
    float shimmer;          // 0..1
    float layer[kDLayers];  // layer levels 0..1 (0 = the layer does not strike)
    bool layer_on[kDLayers];
    bool glide;             // a struck note glides from its loop's last note
    float scatter;          // 0..1: denser and up to twice as fast
    float hush;             // 0..1: sparser (1 = no new notes)
    bool run;               // false: paused (phases stop)
    bool freeze;            // true: everything stops where it is
};

struct DNoteEv {
    uint8_t note, from, loop, layer;
    float vel, pan;   // 0..1, -1..1
    uint16_t hold;    // ticks
};

// The generator runs once per tick: compiled for size, as the controllers.
#pragma GCC push_options
#pragma GCC optimize("Os")
struct DLoop {
    float phase;  // 0..1: arrives at 1
    float jit;    // period offset
    int16_t idx;  // its note: index in its layer's list (-1: not placed yet)
    uint8_t cur;  // that note (kept across list rebuilds, for the voice leading)
    uint8_t last; // its last struck note
    bool has_last;
};

struct DGen {
    DLoop loop[kDLoops];
    uint16_t mask;
    uint8_t list[kDLayers][kDMaxList];
    int nlist[kDLayers];
    int key_reg, key_half2;        // the lists were built for these (half range in half-semitones)
    uint16_t key_mask;
    DSplit r_strike, r_mut, r_vel, r_pan, r_shim, r_seed;
    uint32_t since;                // ticks since the last strike
    uint32_t strikes;              // all strikes so far (shimmer notes not counted)
    DNoteEv out[kDGenEvents];
    int nout;

    void seed(uint32_t s) {
        r_strike.seed(s ^ 0x6A09E667u);
        r_mut.seed(s ^ 0xBB67AE85u);
        r_vel.seed(s ^ 0x3C6EF372u);
        r_pan.seed(s ^ 0xA54FF53Au);
        r_shim.seed(s ^ 0x510E527Fu);
        r_seed.seed(s ^ 0x9B05688Cu);
        for (int i = 0; i < kDLoops; i++) {
            DLoop &l = loop[i];
            l.phase = r_seed.uni();
            l.jit = 0.06f * (r_seed.uni() - 0.5f);
            l.idx = -1;  // placed at the next list build
            l.has_last = false;
            l.last = 60;
            l.cur = 60;
        }
        since = 0;
        strikes = 0;
        nout = 0;
        key_reg = -1000;  // force a rebuild
    }

    void init(uint32_t s, uint16_t m) {
        mask = m;
        for (int L = 0; L < kDLayers; L++) nlist[L] = 0;
        key_mask = 0;
        key_half2 = 0;
        seed(s);
    }

    void set_mask(uint16_t m) { mask = (uint16_t)(m & 0xFFF); }

    float period(int i, const DGenParams &p) const {
        return p.cycle_s * kDLayerMul[i >> 1] * (1.0f + p.spread * kDLoopQ[i]) * (1.0f + loop[i].jit) /
               (1.0f + clampf(p.scatter, 0.0f, 1.0f));
    }

    // The lists of the four layers, rebuilt when the mask, register or range change.
    void build_lists(const DGenParams &p) {
        const int half2 = (int)(p.range_oct * 12.0f + 0.5f);  // the full range in semitones
        if (mask == key_mask && p.reg == key_reg && half2 == key_half2) return;
        key_mask = mask; key_reg = p.reg; key_half2 = half2;
        for (int L = 0; L < kDLayers; L++) {
            const int c = p.reg + kDLayerOffset[L];
            int lo = c - half2 / 2, hi = lo + half2;
            if (lo < kDLowNote) lo = kDLowNote;
            if (hi > kDHighNote) hi = kDHighNote;
            int n = 0;
            for (int x = lo; x <= hi && n < kDMaxList; x++)
                if (mask & (1u << (x % 12))) list[L][n++] = (uint8_t)x;
            if (n == 0 && mask) {  // nothing in range: the mask's note nearest the centre
                const int cc = c < kDLowNote ? kDLowNote : c > kDHighNote ? kDHighNote : c;
                int best = -1;
                for (int x = kDLowNote; x <= kDHighNote; x++)
                    if ((mask & (1u << (x % 12))) && (best < 0 || (x > cc ? x - cc : cc - x) < (best > cc ? best - cc : cc - best)))
                        best = x;
                if (best >= 0) list[L][n++] = (uint8_t)best;
            }
            nlist[L] = n;
        }
        // each loop moves to the new list's note nearest its own
        for (int i = 0; i < kDLoops; i++) {
            DLoop &l = loop[i];
            const int L = i >> 1, n = nlist[L];
            if (n == 0) { l.idx = -1; continue; }
            if (l.idx < 0) {  // not placed yet: a random note of the list
                l.idx = (int16_t)(r_seed.uni() * (float)n);
                if (l.idx > n - 1) l.idx = (int16_t)(n - 1);
                l.cur = list[L][l.idx];
                continue;
            }
            const int want = l.cur;
            int best = 0;
            for (int j = 1; j < n; j++) {
                const int dj = list[L][j] > want ? list[L][j] - want : want - list[L][j];
                const int db = list[L][best] > want ? list[L][best] - want : want - list[L][best];
                if (dj < db) best = j;
            }
            l.idx = (int16_t)best;
            l.cur = list[L][best];
        }
    }

    // Starts the music soon: the first loop of the first layer that is on
    // (MID, DEEP, HIGH, AIR) arrives after about `s` seconds, and the first
    // arrival strikes for sure (the gap guard is armed).
    void start_soon(const DGenParams &p, float s) {
        since = 0x7FFFFFFFu;
        static const int order[kDLayers] = {DLAYER_MID, DLAYER_DEEP, DLAYER_HIGH, DLAYER_AIR};
        for (int o = 0; o < kDLayers; o++) {
            const int L = order[o];
            if (p.layer_on[L] && p.layer[L] > 0.001f) {
                const int i = 2 * L;
                const float T = period(i, p);
                loop[i].phase = clampf(1.0f - s / T, 0.0f, 0.999f);
                return;
            }
        }
    }

    void emit(const DNoteEv &e) {
        if (nout < kDGenEvents) out[nout++] = e;
    }

    // Once per tick (3 kHz). The events of this tick are out[0 .. nout).
    void tick(const DGenParams &p) {
        nout = 0;
        build_lists(p);
        if (!p.run || p.freeze) return;
        since++;
        const float pd = clampf(p.density + 0.8f * clampf(p.scatter, 0.0f, 1.0f), 0.0f, 1.0f) *
                         (1.0f - clampf(p.hush, 0.0f, 1.0f));
        // the gap guard: the longest period (SCATTER only shortens them)
        const float tmax = p.cycle_s * kDLayerMul[DLAYER_DEEP] * (1.0f + p.spread) * 1.03f;
        const bool force = pd > 0.0f && (float)since >= tmax * kControlRate;
        for (int i = 0; i < kDLoops; i++) {
            DLoop &l = loop[i];
            const float T = period(i, p);
            l.phase += 1.0f / (T * kControlRate);
            if (l.phase < 1.0f) continue;
            l.phase -= (float)(int32_t)l.phase;
            const int L = i >> 1, n = nlist[L];
            if (n == 0 || l.idx < 0 || !p.layer_on[L] || p.layer[L] <= 0.001f) continue;
            if (r_mut.uni() < p.mutate) {
                const float u = r_mut.uni();
                int s = u < 0.35f ? -1 : u < 0.7f ? 1 : u < 0.85f ? -2 : 2;
                int x = l.idx + s;
                if (x < 0) x = -x;
                if (x > n - 1) x = 2 * (n - 1) - x;
                l.idx = (int16_t)(x < 0 ? 0 : x > n - 1 ? n - 1 : x);
                l.cur = list[L][l.idx];
            }
            if (!(force || r_strike.uni() < pd)) continue;
            DNoteEv e;
            e.note = list[L][l.idx];
            e.from = p.glide && l.has_last ? l.last : e.note;
            e.loop = (uint8_t)i;
            e.layer = (uint8_t)L;
            e.vel = clampf(kDLayerVel[L] * p.layer[L] * (1.0f - p.dynamics * r_vel.uni()), 0.05f, 1.0f);
            e.pan = clampf(kDLoopPan[i] + 0.35f * r_pan.bip(), -1.0f, 1.0f);
            e.hold = (uint16_t)(clampf(0.45f * T, 0.8f, 8.0f) * kControlRate);
            emit(e);
            l.last = e.note;
            l.has_last = true;
            since = 0;
            strikes++;
            if (r_shim.uni() < p.shimmer && e.note + 12 <= kDHighNote) {
                DNoteEv s = e;
                s.note = s.from = (uint8_t)(e.note + 12);
                s.vel = 0.5f * e.vel;
                s.pan = -0.7f * e.pan;
                emit(s);
            }
        }
    }
};

#pragma GCC pop_options
}  // namespace freak

#endif
