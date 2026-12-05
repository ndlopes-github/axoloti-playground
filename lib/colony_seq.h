// colony_seq.h: the "colony" groovebox's living pattern (Nuno, 2026-12-05:
// "think the last patch as a new kind of groovebox"). The pattern is a grid
// of kCTracks rows (one per track) by kCSteps columns (the 16 steps of a
// bar), a two-dimensional cellular automaton on a torus: every 1, 2 or 4
// bars it steps one generation under a rule, and a live cell is a hit. This
// header holds the automaton, the Euclidean anchors and the clock; the
// controller (lib/colony_ctl.h) decides the hits from them.
//
// Automaton. Row r is a uint16_t, bit j = step j. A cell's 8 neighbours are
// the cells around it with both coordinates taken modulo the grid (a torus:
// row 7's lower neighbour is row 0, step 15's right neighbour is step 0).
// c_step counts them bit-sliced: the 8 neighbour masks are added into four
// bit planes s3 s2 s1 s0 (a ripple-carry adder per column, 0..8 fits four
// bits), then a cell is alive next generation iff it is dead and its count
// is in the rule's birth set, or alive and its count is in the survival
// set (rules as two 9-bit masks, bit c = count c, the B/S notation). The
// test compares c_step with a cell-by-cell count on random grids under
// every rule, and checks a blinker (period 2) and a glider (moves one row
// down and one step right every 4 generations, back where it started after
// 64 on this 8 x 16 torus).
//
// Guard: the music must never stop. After each generation, if the grid is
// empty, or has equalled the previous grid or the one before (a still life
// or a period-2 oscillator) for kCFrozenMax generations in a row, a glider
// is toggled (XOR) into the quietest row (fewest live cells; ties go to the
// lowest), at a random step and in one of the four diagonal directions.
// XOR with a non-zero pattern always changes the grid (OR could not change
// a full one, which Day & Night keeps full forever); if it empties the grid,
// the glider is set. So a reseed always changes the grid and leaves it
// non-empty, and an empty grid is reseeded in the same generation: never
// empty at the start of a bar, never frozen for kCFrozenMax generations
// (proved by the code's order; tested over long runs).
//
// Anchors: each track also has a Euclidean pattern E(k, 16) rotated by rot:
// step i plays iff (j k) mod 16 < k for j = (i + rot) mod 16. The residues
// j k mod 16 run over the multiples of d = gcd(k, 16), each d times, so
// exactly d (k / d) = k of them are below k; the hits are spread as evenly
// as possible (gaps differ by at most one step; the Bresenham form of
// Bjorklund's pattern; tested for every k and rotation), and with rot 0 the
// first step plays (E(4, 16) is four on the floor).
//
// Clock: exact to the sample at every tempo, with no drift. The tempo is
// kept in tenths of a BPM, b10 (400..1800). A 16th note lasts
// 48000 * 60 / (4 * BPM) = kCStepUnits / b10 samples, kCStepUnits =
// 7,200,000. An accumulator gains b10 per sample; a step starts on the
// sample where it reaches kCStepUnits (it then loses kCStepUnits). Started
// with acc = kCStepUnits - b10, step k starts at sample ceil(k kCStepUnits /
// b10) after the start: integer arithmetic, exact at every tempo (tested
// against that formula over 10 minutes). At most one step starts per block:
// a step lasts at least 4000 samples (180 BPM).
//
// Header-only, C++11, no allocation, every struct a POD.
#ifndef COLONY_SEQ_H
#define COLONY_SEQ_H

#include <stdint.h>

#include "freak_dsp.h"

namespace freak {

const int kCTracks = 8;
const int kCSteps = 16;
const uint32_t kCStepUnits = 7200000u;  // 48000 * 60 / 4 * 10
const int kCB10Min = 400, kCB10Max = 1800;  // 40 .. 180 BPM, as groove
const int kCFrozenMax = 4;                  // generations frozen before a reseed

enum { CT_KICK, CT_SNARE, CT_CLAP, CT_HAT, CT_OHAT, CT_PERC, CT_METAL, CT_BASS };
static const char *const kCTrackNames[kCTracks] = {"KICK", "SNARE", "CLAP", "HAT", "OPEN HAT", "PERC", "METAL", "BASS"};

// Rules: birth and survival sets as 9-bit masks (bit c = c neighbours).
struct CRule {
    const char *name;
    uint16_t birth, survive;
};
#define CB(c) (1u << (c))
static const CRule kCRules[] = {
    {"LIFE", CB(3), CB(2) | CB(3)},                                              // B3/S23
    {"HIGHLIFE", CB(3) | CB(6), CB(2) | CB(3)},                                  // B36/S23
    {"SEEDS", CB(2), 0},                                                         // B2/S
    {"DAY & NIGHT", CB(3) | CB(6) | CB(7) | CB(8), CB(3) | CB(4) | CB(6) | CB(7) | CB(8)},  // B3678/S34678
    {"MOVE", CB(3) | CB(6) | CB(8), CB(2) | CB(4) | CB(5)},                      // B368/S245
    {"34 LIFE", CB(3) | CB(4), CB(3) | CB(4)},                                   // B34/S34
    {"SPARSE", CB(3), CB(2)},          // mine: B3/S2, thin patterns that flicker and drift
    {"PULSE", CB(2) | CB(5), CB(1) | CB(4)},  // mine: B25/S14, cells blink in and out in waves
};
#undef CB
const int kCNumRules = sizeof(kCRules) / sizeof(kCRules[0]);

inline uint16_t c_rotl(uint16_t x) { return (uint16_t)((x << 1) | (x >> 15)); }  // bit j <- bit j - 1
inline uint16_t c_rotr(uint16_t x) { return (uint16_t)((x >> 1) | (x << 15)); }  // bit j <- bit j + 1

// One generation of the 8 x 16 torus g under (birth, survive) into out
// (out may not alias g).
inline void c_step(const uint16_t *g, uint16_t *out, uint16_t birth, uint16_t survive) {
    for (int r = 0; r < kCTracks; r++) {
        const uint16_t up = g[(r + kCTracks - 1) % kCTracks], mid = g[r], dn = g[(r + 1) % kCTracks];
        const uint16_t nb[8] = {c_rotl(up), up, c_rotr(up), c_rotl(mid), c_rotr(mid), c_rotl(dn), dn, c_rotr(dn)};
        uint16_t s0 = 0, s1 = 0, s2 = 0, s3 = 0;
        for (int k = 0; k < 8; k++) {  // ripple-carry add of a 1-bit plane
            const uint16_t c0 = (uint16_t)(s0 & nb[k]);
            s0 ^= nb[k];
            const uint16_t c1 = (uint16_t)(s1 & c0);
            s1 ^= c0;
            const uint16_t c2 = (uint16_t)(s2 & c1);
            s2 ^= c1;
            s3 |= c2;
        }
        uint16_t res = 0;
        for (int c = 0; c <= 8; c++) {
            const bool b = (birth >> c) & 1, s = (survive >> c) & 1;
            if (!b && !s) continue;
            const uint16_t eq = (uint16_t)(((c & 1) ? s0 : ~s0) & ((c & 2) ? s1 : ~s1) & ((c & 4) ? s2 : ~s2) &
                                           ((c & 8) ? s3 : ~s3));
            res |= (uint16_t)(eq & ((b ? (uint16_t)~mid : 0) | (s ? mid : 0)));
        }
        out[r] = res;
    }
}

inline int c_popcount16(uint16_t x) {
    int n = 0;
    while (x) { x &= (uint16_t)(x - 1); n++; }
    return n;
}

// Euclidean anchors: does step i play in E(k, 16) rotated by rot?
inline bool c_euclid(int k, int rot, int i) {
    if (k <= 0) return false;
    if (k >= kCSteps) return true;
    const int j = (i + rot) & (kCSteps - 1);
    return (j * k) % kCSteps < k;
}
inline uint16_t c_euclid_mask(int k, int rot) {
    uint16_t m = 0;
    for (int i = 0; i < kCSteps; i++)
        if (c_euclid(k, rot, i)) m |= (uint16_t)(1u << i);
    return m;
}

// splitmix32 (Steele, Lea, Flood 2014, 32-bit variant); one stream per kind
// of draw, so draws of one kind never shift another.
struct CSplit {
    uint32_t x;
    void seed(uint32_t s) { x = s; }
    uint32_t next() {
        x += 0x9E3779B9u;
        uint32_t z = x;
        z = (z ^ (z >> 16)) * 0x85EBCA6Bu;
        z = (z ^ (z >> 13)) * 0xC2B2AE35u;
        return z ^ (z >> 16);
    }
    float uni() { return (float)(next() >> 8) * (1.0f / 16777216.0f); }  // [0, 1)
};

// The living grid: the automaton, its history (for the guard) and the cells
// born in the last generation (they play accented).
struct CGrid {
    uint16_t g[kCTracks], prev[kCTracks], prev2[kCTracks], born[kCTracks];
    int frozen;               // generations in a row equal to prev or prev2
    uint32_t gens, reseeds;
    CSplit rng;

    void clear() {
        for (int r = 0; r < kCTracks; r++) g[r] = prev[r] = prev2[r] = born[r] = 0;
        frozen = 0;
    }
    void init(uint32_t seed) {
        clear();
        gens = reseeds = 0;
        rng.seed(seed);
    }
    int population() const {
        int n = 0;
        for (int r = 0; r < kCTracks; r++) n += c_popcount16(g[r]);
        return n;
    }
    // A glider with its centre at (row r, step c), heading in direction d
    // (0..3: the four diagonals): set (OR) into the grid.
    void glider(int r, int c, int d) {
        // the down-right glider: (0,1) (1,2) (2,0) (2,1) (2,2) about its centre (1,1)
        static const int8_t cells[5][2] = {{-1, 0}, {0, 1}, {1, -1}, {1, 0}, {1, 1}};
        for (int i = 0; i < 5; i++) {
            int dr = cells[i][0], dc = cells[i][1];
            if (d & 1) dr = -dr;  // heading up
            if (d & 2) dc = -dc;  // heading left
            const int rr = ((r + dr) % kCTracks + kCTracks) % kCTracks;
            const int cc = ((c + dc) % kCSteps + kCSteps) % kCSteps;
            g[rr] |= (uint16_t)(1u << cc);
            born[rr] |= (uint16_t)(1u << cc);
        }
    }
    int quietest_row() const {
        int best = 0, bn = 99;
        for (int r = 0; r < kCTracks; r++) {
            const int n = c_popcount16(g[r]);
            if (n < bn) { bn = n; best = r; }
        }
        return best;
    }
    // The guard's reseed TOGGLES (XOR) a glider's five cells: OR could not
    // change a full grid (Day & Night keeps a full grid full forever), XOR
    // with a non-zero pattern always changes the grid. If that empties it
    // (the grid was exactly that glider), the glider is set instead, so the
    // grid is never empty after a reseed.
    void reseed() {
        const int r = quietest_row(), c = (int)(rng.next() % kCSteps), d = (int)(rng.next() & 3);
        uint16_t before[kCTracks];
        for (int i = 0; i < kCTracks; i++) { before[i] = g[i]; g[i] = 0; }
        glider(r, c, d);  // the pattern alone, in g
        for (int i = 0; i < kCTracks; i++) {
            const uint16_t p = g[i];
            g[i] = (uint16_t)(before[i] ^ p);
            born[i] = (uint16_t)((born[i] & ~p) | (g[i] & p));
        }
        if (population() == 0) glider(r, c, d);
        reseeds++;
        frozen = 0;
    }
    // A random grid, each cell alive with probability p (dice).
    void randomize(float p) {
        for (int r = 0; r < kCTracks; r++) {
            uint16_t row = 0;
            for (int c = 0; c < kCSteps; c++)
                if (rng.uni() < p) row |= (uint16_t)(1u << c);
            g[r] = born[r] = row;
            prev[r] = prev2[r] = 0;
        }
        frozen = 0;
        if (population() == 0) reseed();
    }
    // One generation under rule, then the guard.
    void step(const CRule &rule) {
        uint16_t nx[kCTracks];
        c_step(g, nx, rule.birth, rule.survive);
        bool same1 = true, same2 = true;
        for (int r = 0; r < kCTracks; r++) {
            same1 = same1 && nx[r] == g[r];
            same2 = same2 && nx[r] == prev[r];
        }
        for (int r = 0; r < kCTracks; r++) {
            born[r] = (uint16_t)(nx[r] & ~g[r]);
            prev2[r] = prev[r];
            prev[r] = g[r];
            g[r] = nx[r];
        }
        gens++;
        frozen = (same1 || same2) ? frozen + 1 : 0;
        if (population() == 0 || frozen >= kCFrozenMax) reseed();
    }
};

// The clock (see the header comment). advance() moves one block of n
// samples on and returns the sample offset (0..n-1) at which a step starts
// in it, or -1.
struct CClock {
    uint32_t acc;
    int b10;
    void start(int tempo10) {
        b10 = tempo10;
        acc = kCStepUnits - (uint32_t)b10;  // the first step on the next sample
    }
    int advance(int n) {
        const uint32_t b = (uint32_t)b10, need = kCStepUnits - acc;  // need > 0
        const uint32_t i = (need + b - 1) / b - 1;                   // first sample reaching it
        if (i < (uint32_t)n) {
            acc = acc + (uint32_t)n * b - kCStepUnits;
            return (int)i;
        }
        acc += (uint32_t)n * b;
        return -1;
    }
};

}  // namespace freak

#endif
