// groove_seq.h: timing, loop and drum generator of the "groove" patch: a
// real-time looper for drums (the 16 pads) and chords (the keys, played on a
// 4-voice synth).
//
//  - Clock: ticks at 960 per quarter note (about 0.5 ms at 120 BPM), in
//    32.32 fixed point, so the tempo never drifts.
//  - Loop: 4 bars of events (a drum hit, a note on or off) sorted by
//    tick. Recording adds a pass; Undo swaps with a snapshot taken before
//    each change, so a second Undo is a redo. Capture puts the last bars
//    played (while the loop ran, not recording) into the loop.
//  - Player: plays the events as the clock passes them. Drum events on the
//    16th grid get swing and "drunk" lateness; both only ever delay, so a
//    small queue of pending events schedules them.
//  - Generator: 16 broken-beat drum styles, in apc-chord's notation and
//    variation rules (src/grooves.c), each with its own pads, tempo, swing
//    and drunk; a 4-bar loop (bar 3 a little changed, bar 4 with a fill).
//    Every stroke it writes has a rank (see loop_bar), so the BEAT page
//    (density, evolve, ghosts, accent, hat swing) acts on the playing loop.
//  - Chords: the loop's notes play through the CHORDS page (rhythm, arp,
//    length, transpose, variation, velocity, lay back; see chords()).
//  - Performance: beat repeat (a window of the lap over and over), four
//    scenes (stored loops, recalled on the next bar line).
//
// Header-only, C++11, no allocation, no libm, every struct a POD.
#ifndef GROOVE_SEQ_H
#define GROOVE_SEQ_H

#include <stdint.h>
#include <string.h>

#include "freak_dsp.h"

namespace freak {

const int kPPQ = 960;                              // ticks per quarter note
const int kStepTicks = kPPQ / 4;                   // a 16th: 240
const int kStepsPerBar = 16;
const int kBarTicks = kStepTicks * kStepsPerBar;   // 3840
const int kMaxBars = 4;                            // loop at most 15360 ticks: fits uint16
const int kNumPads = 16;
const int kMaxEvents = 768;                        // 4.6 KB, plus as much for undo
const int kPending = 64;
const int kHistory = 512;                          // played events kept for Capture

// apc-chord's eng_hash32: a 32-bit mix of two words.
inline uint32_t hash32(uint32_t a, uint32_t b) {
    uint32_t x = a ^ (b * 0x9E3779B9u);
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

// Swing as on an MPC: the first 16th of each pair takes 50 % (swing 0) to
// 75 % (swing 1) of the pair, so a grid event on an odd step is late by
// swing / 2 of a step (at most 120 ticks).
inline uint32_t swing_delay(uint32_t step, float swing) {
    return (step & 1u) ? (uint32_t)(0.5f * clampf(swing, 0.0f, 1.0f) * kStepTicks + 0.5f) : 0u;
}

// The kit's pads (files NN_name.wav are pad NN - 1).
enum { P_KICK, P_SNARE, P_GHOST, P_CLAP, P_CHAT, P_OHAT, P_RIM, P_SHAKE,
       P_KICK2, P_SNR2, P_SNAP, P_RIM8, P_CHAT9, P_CONGA, P_TOM, P_RIDE };
inline bool is_kick(int pad) { return pad == P_KICK || pad == P_KICK2; }

// Drunk, as apc-chord's lateness(): how late pad's hit at absolute step g
// lands, a pure function of (pad, g), so it changes every bar; up to a third
// of a step at drunk 1, never for the kicks, which hold the groove.
inline uint32_t drunk_delay(uint32_t seed, int pad, uint32_t g, float drunk) {
    const uint32_t most = (uint32_t)(clampf(drunk, 0.0f, 1.0f) * (kStepTicks / 3));
    if (is_kick(pad) || most == 0) return 0;
    return hash32(seed ^ 0x6472756Bu, g * kNumPads + (uint32_t)pad) % (most + 1u);
}

struct Clock {
    uint64_t pos;   // ticks since Play, 32.32
    uint64_t inc;   // per block
    float bpm;
    bool running;

    // Ticks per block (at most 1.07 at 200 BPM) to 2^-24 of a tick, then
    // shifted to 32.32: a relative tempo error below 1.4e-7 at 40 BPM.
    void set_bpm(float b) {
        bpm = clampf(b, 40.0f, 200.0f);
        const float tpb = bpm * ((float)kPPQ / 60.0f) * (float)kBlock / kSampleRate;
        inc = (uint64_t)(uint32_t)(tpb * 16777216.0f + 0.5f) << 8;
    }
    void init() { pos = 0; running = false; set_bpm(120.0f); }
    uint32_t now() const { return (uint32_t)(pos >> 32); }
};

enum { EV_DRUM, EV_ON, EV_OFF };
// EVF_GRID: on the 16th grid (swing, drunk apply); EVF_SKIP: do not play in
// this lap. EVF_GEN: a generated drum stroke; its vel byte holds its rank
// (1..255, see Groove::plays), and its velocity follows from its pad and
// class (stroke_vel): EVF_GHOST a ghost, EVF_ACC an accent, else a hit.
// Recorded hits carry none of these and keep their velocity.
enum { EVF_GRID = 1, EVF_SKIP = 2, EVF_GEN = 4, EVF_GHOST = 16, EVF_ACC = 32 };
struct Ev {
    uint16_t tick;   // within the loop
    uint8_t type;    // EV_*
    uint8_t a;       // pad, or MIDI note
    uint8_t vel;     // velocity; the rank of an EVF_GEN stroke
    uint8_t flags;   // EVF_*
};

// What one block plays: read by the drum and synth objects in the same block.
const int kOutMax = 24;
struct BlockOut {
    uint8_t nd, nn;
    uint8_t dpad[kOutMax], dvel[kOutMax];
    uint8_t ntype[kOutMax], nnote[kOutMax], nvel[kOutMax];
    bool all_off;    // release every synth voice
    uint8_t click;   // metronome: 0, 1 beat, 2 bar
    void clear() { nd = nn = 0; all_off = false; click = 0; }
    void drum(int pad, int vel) {
        if (nd < kOutMax) { dpad[nd] = (uint8_t)pad; dvel[nd] = (uint8_t)vel; nd++; }
    }
    void note(int type, int n, int vel) {
        if (nn < kOutMax) { ntype[nn] = (uint8_t)type; nnote[nn] = (uint8_t)n; nvel[nn] = (uint8_t)vel; nn++; }
    }
};

// Everything below runs once per block or per event, not per sample, so it
// is compiled for size: at the patch's -O3 the groove patch did not fit in
// its 44 KB of SRAM1. GCC does not inline across differing optimisation
// options, so callers keep their own.
#pragma GCC push_options
#pragma GCC optimize("Os")

// ------------------------------------------------------------------ styles

// 16 drum styles, all broken beat (2026-12-03, Nuno: West London broken beat,
// "4hero, Bugz in the Attic, Mark de Clive-Lowe, Domu, Seiji, Dego and Kaidi
// Tatham"; before, four each of funk, neo-soul, boom-bap and broken beat).
// Pads 1-4 bruk (busy, displaced), 5-8 swung (laid back), 9-12 percussion,
// half time and four to the floor, 13-16 the first broken-beat set. What
// the scene's drums share: 114-130 BPM, a moderate 16th swing (MPC 54-60
// %), a kick that skips through the bar, the second backbeat moved off
// beat 4 (to the "a" of 3 or the "e"/"and" of 4), ghost snares and
// rimshots, conga, shaker and ride layers, and two-bar phrases whose second
// bar answers the first. A style is a phrase of 1 or 2 bars: up to kMaxParts parts,
// each a pad and 16 characters per bar in apc-chord's notation: X accent,
// x hit, g ghost (always); O o q optional (a variation keeps each with
// p 1/2); * + a variation may add a hit / a ghost (p 1/3); . rest. A ghost
// stroke on the snare pad plays the ghost-snare pad instead. The patterns
// follow those conventions; they are written here, not transcribed from
// records.
const int kMaxParts = 6;
struct StylePart { int8_t pad; const char *steps; };  // steps null: unused
struct GrooveStyle {
    const char *name;
    uint8_t bpm, swing, drunk;  // swing and drunk 0..127, as the knobs
    uint8_t bars;               // phrase length: 1 or 2
    StylePart part[kMaxParts];
};
const int kNumStyles = 16;
static const GrooveStyle kStyles[kNumStyles] = {
    // ---- 1-4 bruk: busy displaced kicks, the second backbeat moved off 4
    {"bruk", 126, 20, 15, 2, {{P_KICK, "X..x..x...x.....X.....x..x..x.o."},
                              {P_SNARE, "....X..g.+....X.....X..g...X..+g"},
                              {P_CHAT9, "xgXgxgXgxgXgxgXgxgXgxgXgxgXgxgXg"},
                              {P_OHAT, "...............o...............x"},
                              {P_CONGA, "......*.......x.......x....*...."}}},
    {"bruk rim", 124, 25, 20, 2, {{P_KICK, "X.....x..x...x..X..x....x.x....o"},
                                  {P_RIM8, "....X......X........X.........X."},
                                  {P_SNAP, "....x...............x.....q....."},
                                  {P_SHAKE, "xgxgxgxgxgxgxgxgxgxgxgxgxgxgxgxg"},
                                  {P_CHAT, "..x...x...x...x...x...x...x...x."},
                                  {P_SNARE, "..g....g..+..g.....g..g.+....g.."}}},
    {"bruk stepper", 128, 15, 10, 2, {{P_KICK, "X.....x...x..x..X..x......x..x.."},
                                      {P_CLAP, "....X.......X.......X.....X...X."},
                                      {P_SNARE, "...g......g..+.g.+.g......g....g"},
                                      {P_CHAT9, "xgx.xgx.xgx.xgx.xgx.xgx.xgx.xgx."},
                                      {P_OHAT, "...o.......x.......o.......x...."}}},
    {"bruk toms", 126, 20, 25, 2, {{P_KICK, "X..x...x..x.....X......x.x...x.."},
                                   {P_SNARE, "....X.........X.....X......X...."},
                                   {P_TOM, "......x.......*...*.......x..x.x"},
                                   {P_CONGA, "..x.....x.*.........*.x.....x..."},
                                   {P_RIDE, "x..x..x.x..x..x.x..x..x.x..x..x."}}},
    // ---- 5-8 swung: more swing and drunk, laid back (still 114-120)
    {"broken shuffle", 118, 51, 40, 2, {{P_KICK, "X......x..x.....X..x.....x..x..."},
                                        {P_SNARE, "....X..g.g...X.g....X..g...X...+"},
                                        {P_CHAT, "x.xxx.xxx.xxx.xxx.xxx.xxx.xxx.xx"},
                                        {P_SHAKE, "..g...g...g...g...g...g...g...g."},
                                        {P_OHAT, ".............................o.."}}},
    {"broken drag", 116, 45, 80, 2, {{P_KICK2, "X.......x..x....X.....x...x....."},
                                     {P_CLAP, "....X.........X.....X......X...."},
                                     {P_RIM, "......x...q.........x.....q....."},
                                     {P_CHAT, "x.x+x.x.x.x+x.x.x.x+x.x.x.x+x.x."},
                                     {P_SHAKE, ".g.g.g.g.g.g.g.g.g.g.g.g.g.g.g.g"}}},
    {"broken triplet", 120, 82, 30, 1, {{P_KICK, "X.....x...x..x.o"}, {P_SNARE, "....X.....g.+.X."},
                                        {P_RIDE, "x..xx..xx..xx..x"}, {P_CHAT9, "..x...x...x...*."},
                                        {P_CONGA, ".......o.....o.."}}},
    {"broken dusty", 114, 55, 45, 2, {{P_KICK2, "X..x......x.....X.......x.x....."},
                                      {P_SNR2, "....X.......X.......X......X...."},
                                      {P_SNARE, ".......g.+...g..........g..g..+."},
                                      {P_CHAT, "x.xxx.x.x.xxx.x.x.xxx.x.x.xxx.x."},
                                      {P_SHAKE, "..g...g...g...g...g...g...g...g."}}},
    // ---- 9-12 percussion, half time, four to the floor
    {"broken ride", 122, 30, 20, 2, {{P_KICK, "X.....x....x....X..x....x...x..."},
                                     {P_SNARE, "....X..g.....X......X..g...X...+"},
                                     {P_RIDE, "x..xx..xx..xx..xx..xx..xx..xx..x"},
                                     {P_CHAT, "....x.......x.......x.......x..."},
                                     {P_CONGA, "..........*...........*........."}}},
    {"broken congas", 124, 25, 25, 2, {{P_KICK, "X..x....x..x....X.....x...x..x.."},
                                       {P_CLAP, "....X........X......X.....X....."},
                                       {P_CONGA, "..x..x.x..x.x..x.x..x..x.x..x..*"},
                                       {P_TOM, "...............*..........x....."},
                                       {P_SHAKE, "xgxgxgxgxgxgxgxgxgxgxgxgxgxgxgxg"},
                                       {P_CHAT9, "..x...x...x...x...x...x...x...x."}}},
    {"broken half time", 124, 20, 15, 2, {{P_KICK, "X..x......x..x..X.....x.x....x.."},
                                          {P_SNARE, "........X......g........X..g..+."},
                                          {P_CHAT9, "xgxgXgxgxgxgXg.gxgxgXgxgxgxgXg.g"},
                                          {P_RIM, "......x.......*...x...........x."},
                                          {P_OHAT, "..............o...............x."}}},
    {"broken house", 124, 10, 10, 2, {{P_KICK, "X...X...X...X...X...X...X...X..o"},
                                      {P_CLAP, "....X......X........X.......X..."},
                                      {P_SNARE, "..g....g..+..g....g...+..g....g."},
                                      {P_OHAT, "..x...x...x...x...x...x...x...x."},
                                      {P_CHAT9, "xg.gxg.gxg.gxg.gxg.gxg.gxg.gxg.g"}}},
    // ---- 13-16 broken beat (the first set, 2026-11-11)
    {"broken beat", 120, 20, 20, 2, {{P_KICK, "X..x.....x...x..X.....x..x..x..."},
                                     {P_SNARE, "....X....g....X.....X..g...X...."},
                                     {P_CHAT9, "xgxXxgxgxgxXxgxgxgxXxgxgxgxXxgxg"},
                                     {P_CONGA, "......x.......*...*.......x....."}}},
    {"broken clap", 124, 30, 10, 2, {{P_KICK, "X.....x..x......X..x......x..x.."},
                                     {P_CLAP, "....X.......X.......X......X...."},
                                     {P_RIM, "..x....x..x.......x....x.....x.."},
                                     {P_TOM, "..............*............*..x."},
                                     {P_CHAT, "x.x.x.x.x.x.x.x.x.x.x.x.x.x.x.x."}}},
    {"broken 3-3-2", 118, 41, 30, 1, {{P_KICK, "X..x..x...x....."}, {P_SNARE, "....X......X...+"},
                                      {P_CHAT9, "XggXggXggXggXgXg"}, {P_CONGA, ".....*........x."}}},
    {"broken swing", 112, 51, 30, 2, {{P_KICK2, "X.....x...x..x..X..x....x....x.."},
                                      {P_CLAP, "....X.......X.......X........X.."},
                                      {P_SNARE, "......g..g.............g..g...g."},
                                      {P_SHAKE, "xgxgxgxgxgxgxgxgxgxgxgxgxgxgxgxg"},
                                      {P_CONGA, ".x....x..x...x.....x......x..*.."}}},
};
const int kStyleBrokenBeat = 12;

const uint8_t kVelAccent = 124, kVelHit = 100, kVelGhost = 45, kVelGhostPad = 90;

// apc-chord's step_of: the stroke a character gives (0 rest, 1 hit, 2
// accent, 3 ghost); keep: the optional strokes (o O q) play; add: the added
// ones (* +) do.
inline uint8_t style_stroke(char c, bool keep, bool add) {
    switch (c) {
    case 'x': return 1;
    case 'X': return 2;
    case 'g': return 3;
    case 'o': return keep ? 1 : 0;
    case 'O': return keep ? 2 : 0;
    case 'q': return keep ? 3 : 0;
    case '*': return add ? 1 : 0;
    case '+': return add ? 3 : 0;
    default: return 0;
    }
}
inline int stroke_strength(uint8_t v) { return v == 2 ? 3 : v == 1 ? 2 : v == 3 ? 1 : 0; }

// Bar b of style g's phrase (b taken modulo its length) into
// grid[pad][step] (strokes, 0 = rest). mode SB_DRAW: as written (vary
// false), or a variation drawn from h (vary: each (part, phrase bar, step)
// has its own draw, an optional stroke kept with p 1/2, an added one with
// p 1/3); SB_FIXED: the fixed strokes only; SB_ALL: every stroke, optional
// and added ones included. Two parts on one pad: the stronger stroke.
enum { SB_DRAW, SB_FIXED, SB_ALL };
inline void style_bar_mode(int g, int b, int mode, bool vary, uint32_t h, uint8_t grid[kNumPads][kStepsPerBar]) {
    memset(grid, 0, kNumPads * kStepsPerBar);
    const GrooveStyle &s = kStyles[g];
    const int pb = b % s.bars;
    for (int i = 0; i < kMaxParts; i++) {
        const StylePart &p = s.part[i];
        if (!p.steps) continue;
        for (int st = 0; st < kStepsPerBar; st++) {
            const uint32_t r = hash32(h, (uint32_t)((i * 2 + pb) * kStepsPerBar + st)) % 6u;
            const bool keep = mode == SB_ALL || (mode == SB_DRAW && (!vary || r < 3));  // p 1/2
            const bool add = mode == SB_ALL || (mode == SB_DRAW && vary && r < 2);      // p 1/3
            const uint8_t v = style_stroke(p.steps[pb * kStepsPerBar + st], keep, add);
            if (!v) continue;
            const int pad = (p.pad == P_SNARE && v == 3) ? (int)P_GHOST : (int)p.pad;
            if (stroke_strength(v) > stroke_strength(grid[pad][st])) grid[pad][st] = v;
        }
    }
}
inline void style_bar(int g, int b, bool vary, uint32_t h, uint8_t grid[kNumPads][kStepsPerBar]) {
    style_bar_mode(g, b, SB_DRAW, vary, h, grid);
}

inline uint8_t stroke_vel(int pad, uint8_t v) {
    if (pad == P_GHOST) return kVelGhostPad;
    return v == 2 ? kVelAccent : v == 3 ? kVelGhost : kVelHit;
}

// ---- ranks (2026-12-03, after Nuno found DENSITY, EVOLVE, BUSY, SPARSE
// and the variations inaudible: they acted on the few optional strokes
// only, 0-12 of 66-129 per lap, and EVOLVE on none at DENSITY's centre).
//
// Every stroke a generated loop may play has a rank r, 1..255. It plays
// when r reaches DENSITY's threshold (Groove::threshold: 255 at 0, 128 at
// the centre, 1 at 1), after EVOLVE has moved it (every rank below 255, by
// a new draw each lap). So, with EVOLVE at 0, the strokes playing at one
// DENSITY are among those playing at any higher one, and rank 255, the
// skeleton (the kick on a bar's first step, the accented backbeats), plays
// at every setting. The style's written strokes rank 128 or more, so bars 1
// and 2 of a new style play as written at the centre; the candidates rank
// below 128: the optional and added strokes the draw left out, then those
// the generator proposes (hats on the empty 16ths of the style's main hat
// part, ghost snares, syncopated kicks, the style's percussion on empty
// steps). The ranks of a class are spread by a draw per generation, so the
// order in which strokes come and go differs from loop to loop.
enum { R_KICK, R_BACK, R_GHOST, R_HAT, R_PERC };
inline int pad_role(int pad) {
    switch (pad) {
    case P_KICK: case P_KICK2: return R_KICK;
    case P_SNARE: case P_CLAP: case P_SNR2: case P_SNAP: case P_RIM8: return R_BACK;
    case P_GHOST: return R_GHOST;
    case P_CHAT: case P_OHAT: case P_CHAT9: case P_RIDE: case P_SHAKE: return R_HAT;
    default: return R_PERC;  // rim, conga, tom
    }
}
// A written stroke (cls 1 hit, 2 accent, 3 ghost) at step st: how long it
// survives as DENSITY falls (kicks, then the backbeat's plain hits, hat
// accents, eighths, percussion, sixteenths, ghosts).
inline int fixed_rank(int pad, uint8_t cls, int st) {
    switch (pad_role(pad)) {
    case R_KICK: return st == 0 ? 255 : 224;
    case R_BACK: return cls == 2 ? 255 : cls == 3 ? 150 : 208;
    case R_GHOST: return 150;
    case R_HAT: return cls == 2 ? 192 : cls == 3 ? 144 : (st & 1) ? 160 : 176;
    default: return cls == 3 ? 140 : 168;
    }
}
// Uniform in [-span, span], from (h, k).
inline int rank_jitter(uint32_t h, uint32_t k, int span) {
    return (int)(hash32(h, k) % (uint32_t)(2 * span + 1)) - span;
}
inline uint8_t rank_clamp(int r) { return (uint8_t)(r < 1 ? 1 : r > 254 ? 254 : r); }

// Bar b (0..3) of a loop in style g into rank[pad][step] (0: no stroke)
// and cls[pad][step]. hv: the variation's draw (vary), the same for every
// repeat of a phrase bar; hb: this loop's draw (rank spread, bars 3-4).
//  - bars 1-2: the phrase (a 1-bar phrase: bar 2 is bar 1 with small changes);
//  - bar 3: bar 1 with small changes (ranks moved by up to 36: a few
//    strokes in or out at the centre);
//  - bar 4: bar 2 with small changes and a fill in its last beat (a ghost
//    roll, toms, a kick-snare answer, or a gap with an open hat).
// A variation (vary): the optional strokes drawn anew (apc-chord's rule),
// every rank but the skeleton's moved by up to 40, and each written kick
// but the first moved a 16th with p 1/3.
inline void loop_bar(int g, int b, bool vary, uint32_t hv, uint32_t hb,
                     uint8_t rank[kNumPads][kStepsPerBar], uint8_t cls[kNumPads][kStepsPerBar]) {
    static uint8_t drawn[kNumPads][kStepsPerBar], all[kNumPads][kStepsPerBar], fixed[kNumPads][kStepsPerBar];
    const GrooveStyle &s = kStyles[g];
    const int pb = b % s.bars;
    style_bar_mode(g, b, SB_DRAW, vary, hv, drawn);
    style_bar_mode(g, b, SB_ALL, false, 0, all);
    style_bar_mode(g, b, SB_FIXED, false, 0, fixed);
    memset(rank, 0, kNumPads * kStepsPerBar);
    memset(cls, 0, kNumPads * kStepsPerBar);
    int hat = -1, perc = -1, back = P_SNARE, most = 0;
    for (int i = kMaxParts - 1; i >= 0; i--) {  // backwards: the first back and perc parts win
        if (!s.part[i].steps) continue;
        const int p = s.part[i].pad, role = pad_role(p);
        if (role == R_BACK) back = p;
        if (role == R_PERC) perc = p;
    }
    for (int p = 0; p < kNumPads; p++) {
        int n = 0;
        for (int st = 0; st < kStepsPerBar; st++) {
            const uint8_t v = all[p][st];
            if (!v) continue;
            n++;
            cls[p][st] = drawn[p][st] ? drawn[p][st] : v;
            rank[p][st] = (uint8_t)(fixed[p][st] ? fixed_rank(p, fixed[p][st], st) : drawn[p][st] ? 136 : 108);
        }
        if (pad_role(p) == R_HAT && n > most) { most = n; hat = p; }
    }
    const int kick = s.part[0].pad;
    bool bk[kStepsPerBar];  // a backbeat stroke at the step
    for (int st = 0; st < kStepsPerBar; st++) {
        bk[st] = false;
        for (int p = 0; p < kNumPads; p++) bk[st] = bk[st] || (rank[p][st] && pad_role(p) == R_BACK);
    }
    // the candidates, where the pad is free
    for (int st = 0; st < kStepsPerBar; st++) {
        const bool odd = st & 1;
        if (hat >= 0 && !rank[hat][st]) { rank[hat][st] = odd ? 76 : 100; cls[hat][st] = odd ? 3 : 1; }
        if (!bk[st] && (st & 3) && !rank[P_GHOST][st]) {
            const bool near = (st > 0 && bk[st - 1]) || (st < kStepsPerBar - 1 && bk[st + 1]);
            rank[P_GHOST][st] = odd ? (near ? 96 : 64) : 52;
            cls[P_GHOST][st] = 3;
        }
        if ((st & 3) >= 2 && !bk[st] && !rank[kick][st] && rank[kick][st - 1] < 128) { rank[kick][st] = 56; cls[kick][st] = 1; }
        if (perc >= 0 && (st & 3) && !rank[perc][st]) { rank[perc][st] = odd ? 44 : 60; cls[perc][st] = odd ? 3 : 1; }
    }
    // the spread: written strokes stay at 128 or more, candidates below
    for (int p = 0; p < kNumPads; p++)
        for (int st = 0; st < kStepsPerBar; st++) {
            const int r = rank[p][st];
            if (!r || r == 255) continue;
            const int q = r + rank_jitter(hb, (uint32_t)((b * kNumPads + p) * kStepsPerBar + st), r >= 128 ? 8 : 16);
            rank[p][st] = (uint8_t)(r >= 128 ? (q < 128 ? 128 : q) : (q > 127 ? 127 : q));
        }
    if (vary) {
        for (int p = 0; p < kNumPads; p++)
            for (int st = 0; st < kStepsPerBar; st++)
                if (rank[p][st] && rank[p][st] < 255)
                    rank[p][st] = rank_clamp(rank[p][st] + rank_jitter(hv, (uint32_t)((pb * kNumPads + p) * kStepsPerBar + st), 40));
        bool moved[kStepsPerBar] = {false};
        for (int st = 1; st < kStepsPerBar; st++) {
            if (moved[st] || rank[kick][st] < 128 || rank[kick][st] == 255) continue;
            const uint32_t h = hash32(hv ^ 0x6B6D6F76u, (uint32_t)(pb * kStepsPerBar + st));
            const int ns = st + ((h >> 8) & 1u ? 1 : -1);
            if (h % 3u || ns < 1 || ns >= kStepsPerBar || bk[ns] || rank[kick][ns] >= 128) continue;
            rank[kick][ns] = 200; cls[kick][ns] = 1; moved[ns] = true;
            rank[kick][st] = 100;
        }
    }
    if (b >= 2 || (b == 1 && s.bars == 1)) {
        for (int p = 0; p < kNumPads; p++)
            for (int st = 0; st < kStepsPerBar; st++)
                if (rank[p][st] && rank[p][st] < 255)
                    rank[p][st] = rank_clamp(rank[p][st] + rank_jitter(hb ^ (uint32_t)b, (uint32_t)(p * kStepsPerBar + st), 36));
    }
    if (b == 3) {  // the fill: raised to 200 (it plays down to DENSITY 0.21)
        uint8_t fp[3] = {P_GHOST, P_GHOST, (uint8_t)back}, fc[3] = {3, 3, 1};
        int f0 = 13;
        switch (hash32(hb, 0x66696C6Cu) % 4u) {
        case 0: break;                                                                     // ghost roll
        case 1: fp[0] = fp[1] = fp[2] = P_TOM; fc[0] = fc[1] = 1; fc[2] = 2; f0 = 13; break;  // toms
        case 2: fp[0] = (uint8_t)kick; fp[1] = (uint8_t)back; fc[0] = fc[1] = 1; break;      // kick, snare, ghost
        default:  // a gap: the kicks and hats leave the last beat but for an open hat on its "and"
            for (int p = 0; p < kNumPads; p++)
                if (pad_role(p) == R_KICK || pad_role(p) == R_HAT)
                    for (int st = 12; st < kStepsPerBar; st++)
                        if (rank[p][st] > 100 && rank[p][st] < 255) rank[p][st] = 100;
            fp[0] = P_OHAT; fc[0] = 1; fc[1] = fc[2] = 0; f0 = 14;  // cls 0: no stroke
        }
        for (int i = 0; i < 3; i++) {
            const int st = f0 + i;
            if (!fc[i] || st >= kStepsPerBar || rank[fp[i]][st] >= 200) continue;
            rank[fp[i]][st] = 200;
            cls[fp[i]][st] = fc[i];
        }
    }
}

// ------------------------------------------------------------------ loop

struct Loop {
    Ev ev[kMaxEvents];
    int n;
    int bars;             // the patch uses kMaxBars always; the tests also use 1
    Ev bak[kMaxEvents];   // snapshot for Undo
    int nbak;
    bool has_bak;

    void init(int b) { n = 0; bars = b; nbak = 0; has_bak = false; }
    uint32_t len() const { return (uint32_t)bars * kBarTicks; }

    void snapshot() {
        memcpy(bak, ev, (size_t)n * sizeof(Ev));
        nbak = n;
        has_bak = true;
    }
    // Undo: back to the snapshot; the current state becomes the snapshot,
    // so a second call is a redo.
    bool undo() {
        if (!has_bak) return false;
        const int m = n > nbak ? n : nbak;
        for (int i = 0; i < m; i++) { const Ev t = ev[i]; ev[i] = bak[i]; bak[i] = t; }
        const int t = n; n = nbak; nbak = t;
        return true;
    }

    // First index with tick >= t.
    int lower(uint32_t t) const {
        int lo = 0, hi = n;
        while (lo < hi) {
            const int mid = (lo + hi) / 2;
            if (ev[mid].tick < t) lo = mid + 1; else hi = mid;
        }
        return lo;
    }
    // Insert keeping the ticks sorted, after any event with the same tick.
    // Returns the index, or -1 if the loop is full.
    int insert(const Ev &e) {
        if (n >= kMaxEvents) return -1;
        int i = lower((uint32_t)e.tick + 1u);
        memmove(&ev[i + 1], &ev[i], (size_t)(n - i) * sizeof(Ev));
        ev[i] = e;
        n++;
        return i;
    }
    // Remove the events that match: type < 0 any type; a < 0 any pad/note.
    int erase(int type, int a) {
        int j = 0;
        for (int i = 0; i < n; i++) {
            const bool hit = (type < 0 || ev[i].type == type || (type == EV_ON && ev[i].type == EV_OFF)) &&
                             (a < 0 || ev[i].a == a);
            if (!hit) ev[j++] = ev[i];
        }
        const int removed = n - j;
        n = j;
        return removed;
    }
};

// HAT SWING acts on these pads: the hats and the percussion (kick, snare,
// ghost, clap and the 707 snare keep the plain swing).
static const bool kHatSwingPad[kNumPads] = {false, false, false, false, true, true, true, true,
                                            false, false, true, true, true, true, true, true};

// Scenes: four stored loops (the PERFORM pads), 4.6 KB each.
const int kScenes = 4;
struct Scene {
    Ev ev[kMaxEvents];
    int n;
    int style;
    bool used;
};
static Scene g_scenes[kScenes];

// ------------------------------------------------------------------ engine

// The CHORDS page's RHYTHM: the 16ths of each bar on which the loop's held
// notes are struck again (on the swung grid). Written for this patch.
static const char *const kRhythms[] = {
    "x...x...x...x...",  // quarters
    "x.x.x.x.x.x.x.x.",  // eighths
    "..x...x...x...x.",  // off-beats
    "x..x..x...x..x..",  // 3-3-2, 3-3
    "x.....x..x...x..",  // broken
    "...x..x....x..x.",  // pushes
    "x.xx.x.xx.x.x.xx",  // a 16th figure
};
const int kNumRhythms = sizeof(kRhythms) / sizeof(kRhythms[0]);

struct Pending { uint32_t at; uint8_t type, a, vel; };
// EVOLVE at 1 moves a rank by up to this much each lap (written strokes from
// 128 to 254 and candidates from 1 to 127 overlap by it).
const float kEvolveSpan = 80.0f;
struct HistEv { uint32_t at; uint8_t type, a, vel; };

struct Groove {
    Clock clock;
    Loop loop;
    uint32_t lap_start;   // absolute tick where this lap began
    uint32_t done;        // ticks of this lap already played (cursor boundary)
    int cursor;           // first event not yet played in this lap
    Pending pend[kPending];
    int npend;
    HistEv hist[kHistory];
    int hist_head, hist_n;
    bool recording, quantize, click_on;
    float swing, drunk;   // 0..1
    uint32_t seed;
    uint32_t gen_count;   // styles drawn, to vary the variations
    int style;            // the style the drums were last written from, -1 none
    uint8_t sounding[128];// notes on in the synth because of the loop (count)
    // The BEAT page (pot mode 4) and the PERFORM pads (pad mode 2)
    float density;        // 0..1; 1/2 plays the strokes as drawn (see plays)
    float density_hold;   // BUSY (1) or SPARSE (0) while held; -1 none
    float evolve;         // 0..1: how far each lap moves the ranks (see plays)
    float ghosts, accent; // -1..1; 0 = as written
    float hat_swing;      // 0..1: more swing for the hats and percussion
    uint32_t lap_seed;    // EVOLVE's draw, new each lap while EVOLVE > 0
    uint32_t laps;        // laps begun
    uint32_t rep_len;     // beat repeat: window length in ticks, 0 = off
    uint32_t rep_ws, rep_anchor;  // the window's start in the lap, and in absolute ticks
    int pending_scene;    // a scene to recall at the next bar line, -1 none
    // The CHORDS page (pot mode 2): how the loop's notes play. At the
    // power-on settings (all off or centred) they play as recorded.
    int c_rhythm;         // 0 off, else kRhythms[c_rhythm - 1]: strike the held notes on its 16ths
    int c_arp;            // 0 off, 1 up, 2 down, 3 up and down, 4 random: one held note per strike
    uint32_t c_len;       // ticks a strike lasts (LENGTH), 0: as recorded
    int c_transpose;      // semitones (TRANSPOSE and OCTAVE)
    float c_var;          // 0..1: per lap, a note drops with p 0.3 c_var, moves an octave with p 0.3 c_var
    float c_vel;          // -1..1: softer (x 1/4 at -1) .. louder (127 at 1); 0 as recorded
    uint32_t c_lay;       // ticks late (LAY BACK), < 256
    // its state: per loop note (the note as recorded)
    uint8_t c_held[128];  // held in the loop: its velocity; 0 not held (or dropped this lap)
    uint8_t c_out[128];   // the synth note its strike sounds, 0xFF none
    int8_t c_sh[128];     // VARIATION's octave move for this hold
    uint8_t c_dl[128];    // LAY BACK when struck (its release goes as late)
    uint32_t c_t[128];    // when struck (absolute ticks)
    uint8_t c_act[32];    // the notes held or sounding
    int c_nact;
    uint32_t c_step;      // the last lap 16th the rhythm took
    int c_arp_last, c_arp_dir, c_arp_was;
    uint32_t c_seed;      // VARIATION's draw, new each lap while VARIATION > 0

    void init() {
        clock.init();
        loop.init(kMaxBars);
        lap_start = 0;
        done = 0;
        cursor = 0;
        npend = 0;
        hist_head = hist_n = 0;
        recording = false;
        quantize = true;
        click_on = false;
        swing = 0.0f;
        drunk = 0.0f;
        seed = 0x6E1D2B3Au;
        gen_count = 0;
        style = -1;
        for (int i = 0; i < 128; i++) sounding[i] = 0;
        density = 0.5f;
        density_hold = -1.0f;
        evolve = 0.0f;
        ghosts = accent = 0.0f;
        hat_swing = 0.0f;
        lap_seed = 0x5EED1234u;
        laps = 0;
        rep_len = rep_ws = rep_anchor = 0;
        pending_scene = -1;
        c_rhythm = c_arp = 0;
        c_len = c_lay = 0;
        c_transpose = 0;
        c_var = c_vel = 0.0f;
        c_seed = 0xC40D5EEDu;
        chord_reset();
    }
    void chord_reset() {
        memset(c_held, 0, sizeof c_held);
        memset(c_out, 0xFF, sizeof c_out);
        memset(c_sh, 0, sizeof c_sh);
        c_nact = 0;
        c_step = 0xFFFFFFFFu;
        c_arp_last = -1;
        c_arp_dir = 1;
        c_arp_was = 0;
    }

    uint32_t now() const { return clock.now(); }
    uint32_t lap_pos() const { return clock.now() - lap_start; }  // < loop.len() between blocks

    // After the loop changed under the cursor: play on from the same place.
    void resync() {
        if (done > loop.len()) done = loop.len();
        cursor = loop.lower(done);
    }

    void release_loop_notes(BlockOut &out) {
        for (int k = 0; k < 128; k++)
            for (; sounding[k] > 0; sounding[k]--) out.note(EV_OFF, k, 0);
        npend = 0;
        chord_reset();
    }

    // ---- transport
    void play() {
        if (clock.running) return;
        clock.pos = 0;
        lap_start = 0;
        done = 0;
        cursor = 0;
        for (int i = 0; i < loop.n; i++) loop.ev[i].flags &= (uint8_t)~EVF_SKIP;
        clock.running = true;
    }
    void stop(BlockOut &out) {
        clock.running = false;
        recording = false;
        release_loop_notes(out);
    }
    // Record: from stopped, starts the loop and records from its start; while
    // running, punches in at once. Pressed again: back to playing.
    void record_toggle() {
        if (recording) { recording = false; return; }
        loop.snapshot();
        if (!clock.running) play();
        recording = true;
    }

    // ---- input: what the player plays now (also sounds it, through out)
    void push_hist(uint8_t type, uint8_t a, uint8_t vel) {
        HistEv &h = hist[(hist_head + hist_n) % kHistory];
        h.at = now(); h.type = type; h.a = a; h.vel = vel;
        if (hist_n < kHistory) hist_n++;
        else hist_head = (hist_head + 1) % kHistory;
    }
    // The 16th nearest to lap position p, taking swing into account: the
    // step k whose played time k*240 + swing_delay(k) is closest. Steps k-1,
    // k, k+1 with k = p / 240 are the only candidates (swing delays a step by
    // at most half a step). Not reduced modulo the loop: the step after the
    // last one means "the start of the next lap".
    uint32_t nearest_step(uint32_t p) const {
        const uint32_t k = p / kStepTicks;
        const uint32_t t0 = k * kStepTicks + swing_delay(k, swing);
        const uint32_t t1 = (k + 1) * kStepTicks + swing_delay(k + 1, swing);  // > p
        uint32_t best = k, d = p > t0 ? p - t0 : t0 - p;
        if (t1 - p < d) { best = k + 1; d = t1 - p; }
        if (k > 0) {
            const uint32_t tm = (k - 1) * kStepTicks + swing_delay(k - 1, swing);  // <= p
            if (p - tm < d) best = k - 1;
        }
        return best;
    }
    // Store an event played live at lap position p: on the grid (quantized
    // drums) or as played. It already sounded live, so if its stored place
    // is still ahead of the playhead in this lap (at or after done, or past
    // the loop end into the next lap's start) it is skipped once.
    void record_event(uint8_t type, uint8_t a, uint8_t vel, uint32_t p) {
        Ev e = {0, type, a, vel, 0};
        bool ahead;
        if (type == EV_DRUM && quantize) {
            const uint32_t steps = (uint32_t)loop.bars * kStepsPerBar, k = nearest_step(p);
            e.tick = (uint16_t)((k % steps) * kStepTicks);
            e.flags = EVF_GRID;
            ahead = k >= steps || e.tick >= done;
        } else {
            e.tick = (uint16_t)p;
            ahead = e.tick >= done;
        }
        if (ahead) e.flags |= EVF_SKIP;
        // The cursor is the first event at or after done. An event behind
        // done lands at or before the cursor's index (sorted insert), so
        // the cursor moves past it; one at or after done lands at or after
        // the cursor and will be met (and skipped once).
        const int i = loop.insert(e);
        if (i >= 0 && e.tick < done) cursor++;
    }
    void live(uint8_t type, uint8_t a, uint8_t vel, BlockOut &out) {
        if (type == EV_DRUM) out.drum(a, vel);
        else out.note(type, a, vel);
        if (recording && clock.running) record_event(type, a, vel, lap_pos());
        else push_hist(type, a, vel);
    }

    // Capture: the last loop-length of playing (heard over the running loop,
    // not recorded) goes into the loop as a pass, each event at its place in
    // the lap. Notes still held get their release at the capture.
    bool capture(const bool held[128]) {
        if (!clock.running || hist_n == 0) return false;
        loop.snapshot();
        const uint32_t len = loop.len(), t = now();
        for (int i = 0; i < hist_n; i++) {
            const HistEv &h = hist[(hist_head + i) % kHistory];
            if (t - h.at > len) continue;
            const uint32_t p = (h.at - lap_start + len * 64u) % len;  // + 64 laps: h.at may precede lap_start
            Ev e = {(uint16_t)p, h.type, h.a, h.vel, 0};
            bool wrapped = false;
            if (h.type == EV_DRUM && quantize) {
                const uint32_t steps = (uint32_t)loop.bars * kStepsPerBar, k = nearest_step(p);
                wrapped = k >= steps;
                e.tick = (uint16_t)((k % steps) * kStepTicks);
                e.flags = EVF_GRID;
            }
            // Heard in this lap already, and its place still to come: skip once.
            const bool this_lap = h.at - lap_start <= now() - lap_start;
            if (this_lap && (e.tick >= done || wrapped)) e.flags |= EVF_SKIP;
            loop.insert(e);
        }
        for (int k = 0; k < 128; k++)
            if (held[k]) {
                Ev e = {(uint16_t)(lap_pos() % len), EV_OFF, (uint8_t)k, 0, 0};
                loop.insert(e);
            }
        hist_n = 0;
        resync();
        return true;
    }

    // Drums from style g over the whole loop (loop_bar: the phrase, bar 3 a
    // little changed, bar 4 with a fill), each stroke with its rank. vary
    // (the style's pad again, or VARIATION): a variation of the phrase, the
    // same in every repeat. The drum part of the loop is replaced (Undo
    // brings it back). A new style (vary false) also sets the tempo, swing
    // and drunk; a variation keeps them as they are.
    void generate(int g, bool vary) {
        if (g < 0 || g >= kNumStyles) return;
        loop.snapshot();
        loop.erase(EV_DRUM, -1);
        const uint32_t hv = hash32(seed ^ 0x67726F76u, ++gen_count);
        const uint32_t hb = hash32(seed ^ 0x67726F76u, ++gen_count);
        static uint8_t rank[kNumPads][kStepsPerBar], cls[kNumPads][kStepsPerBar];  // static: the DSP thread's stack is small
        for (int b = 0; b < loop.bars; b++) {
            loop_bar(g, b, vary, hv, hb, rank, cls);
            for (int pad = 0; pad < kNumPads; pad++)
                for (int st = 0; st < kStepsPerBar; st++) {
                    if (!rank[pad][st]) continue;
                    const uint8_t c = cls[pad][st];
                    const uint8_t fl = (uint8_t)(EVF_GRID | EVF_GEN | (c == 3 ? EVF_GHOST : c == 2 ? EVF_ACC : 0));
                    const Ev e = {(uint16_t)((b * kStepsPerBar + st) * kStepTicks), EV_DRUM, (uint8_t)pad, rank[pad][st], fl};
                    loop.insert(e);
                }
        }
        if (!vary) {
            clock.set_bpm((float)kStyles[g].bpm);
            swing = kStyles[g].swing / 127.0f;
            drunk = kStyles[g].drunk / 127.0f;
        }
        style = g;
        resync();
    }

    // ---- one block
    void emit(uint8_t type, uint8_t a, uint8_t vel, BlockOut &out) {
        if (type == EV_DRUM) { out.drum(a, vel); return; }
        if (type == EV_ON) { out.note(EV_ON, a, vel); if (sounding[a] < 255) sounding[a]++; return; }
        if (sounding[a] > 0) { sounding[a]--; out.note(EV_OFF, a, 0); }
    }
    // The pending events stay sorted by time, equal times in the order queued
    // (a note's release and its next strike at one time must not swap).
    void queue(uint32_t at, uint8_t type, uint8_t a, uint8_t vel, BlockOut &out) {
        if (npend >= kPending) { emit(type, a, vel, out); return; }  // full: play it now rather than lose it
        int i = npend++;
        for (; i > 0 && (int32_t)(pend[i - 1].at - at) > 0; i--) pend[i] = pend[i - 1];
        Pending &q = pend[i];
        q.at = at; q.type = type; q.a = a; q.vel = vel;
    }

    // ---- the loop's chords, through the CHORDS page
    uint8_t c_velocity(int k) const {
        const float v = (float)c_held[k];
        const float w = c_vel < 0.0f ? v * (1.0f + 0.75f * c_vel) : v + (127.0f - v) * c_vel;
        return (uint8_t)clampf(w + 0.5f, 1.0f, 127.0f);
    }
    void c_emit(uint32_t at, uint8_t type, uint8_t n, uint8_t v, uint32_t dl, BlockOut &out) {
        if (dl == 0) emit(type, n, v, out);
        else queue(at + dl, type, n, v, out);
    }
    void c_activate(int k) {
        for (int i = 0; i < c_nact; i++) if (c_act[i] == k) return;
        if (c_nact < 32) c_act[c_nact++] = (uint8_t)k;
    }
    void c_release(int k, uint32_t at, BlockOut &out) {
        if (c_out[k] == 0xFF) return;
        c_emit(at, EV_OFF, c_out[k], 0, c_dl[k], out);
        c_out[k] = 0xFF;
    }
    void c_strike(int k, uint32_t at, BlockOut &out) {
        c_release(k, at, out);
        const int n = k + c_transpose + c_sh[k];
        c_out[k] = (uint8_t)(n < 0 ? 0 : n > 127 ? 127 : n);
        c_t[k] = at;
        c_dl[k] = (uint8_t)(c_lay < 255u ? c_lay : 255u);
        c_emit(at, EV_ON, c_out[k], c_velocity(k), c_dl[k], out);
        c_activate(k);
    }
    // A loop note on or off at absolute tick at.
    void chord_event(const Ev &e, uint32_t at, BlockOut &out) {
        const int k = e.a;
        if (e.type == EV_ON) {
            const uint32_t h = hash32(c_seed, (uint32_t)e.tick * 128u + (uint32_t)k);
            const float u = (float)(h >> 8) * (1.0f / 16777216.0f);
            if (u < 0.3f * c_var) return;  // VARIATION: dropped in this lap
            c_sh[k] = (int8_t)(u < 0.6f * c_var ? ((h & 1u) ? 12 : -12) : 0);
            c_held[k] = e.vel ? e.vel : 1;
            c_activate(k);
            // a strike of the rhythm just before: this onset is already sounding
            const bool fresh = c_out[k] != 0xFF && c_rhythm && at - c_t[k] < (uint32_t)kStepTicks / 2;
            if (!c_arp && !fresh) c_strike(k, at, out);
        } else if (c_held[k]) {
            c_held[k] = 0;
            c_release(k, at, out);
        }
    }
    // ARP: the next held note (by pitch as recorded), released the last.
    void c_arp_strike(uint32_t at, BlockOut &out) {
        int n = 0, lo = 128, hi = -1, up = 128, dn = -1;
        for (int i = 0; i < c_nact; i++) {
            const int k = c_act[i];
            if (!c_held[k]) continue;
            n++;
            if (k < lo) lo = k;
            if (k > hi) hi = k;
            if (k > c_arp_last && k < up) up = k;
            if (k < c_arp_last && k > dn) dn = k;
        }
        if (!n) return;
        int next;
        if (c_arp == 1) next = up < 128 ? up : lo;
        else if (c_arp == 2) next = dn >= 0 ? dn : hi;
        else if (c_arp == 3) {
            if (c_arp_dir > 0 && up >= 128) c_arp_dir = -1;
            else if (c_arp_dir < 0 && dn < 0) c_arp_dir = 1;
            next = c_arp_dir > 0 ? (up < 128 ? up : lo) : (dn >= 0 ? dn : hi);
        } else {
            int j = (int)(hash32(c_seed ^ 0x61727070u, at) % (uint32_t)n);
            next = lo;
            for (int i = 0; i < c_nact; i++)
                if (c_held[c_act[i]] && j-- == 0) { next = c_act[i]; break; }
        }
        if (c_arp_last >= 0) c_release(c_arp_last, at, out);
        c_strike(next, at, out);
        c_arp_last = next;
    }
    // Once per block, after the loop's events: LENGTH ends strikes; RHYTHM
    // and ARP strike on their swung 16ths.
    void chords(uint32_t t1, BlockOut &out) {
        if (c_len)
            for (int i = 0; i < c_nact; i++) {
                const int k = c_act[i];
                if (c_out[k] != 0xFF && t1 - c_t[k] > c_len) c_release(k, c_t[k] + c_len, out);
            }
        if (c_arp != c_arp_was) {  // ARP on: the chord gives way to it; off: the held notes sound again
            for (int i = 0; i < c_nact; i++) {
                const int k = c_act[i];
                if (c_arp) c_release(k, t1, out);
                else if (c_held[k] && c_out[k] == 0xFF) c_strike(k, t1, out);
            }
            c_arp_was = c_arp;
            c_arp_last = -1;
        }
        if (c_rhythm || c_arp) {
            const uint32_t s = (t1 - lap_start) / kStepTicks, at = lap_start + s * kStepTicks + swing_delay(s, swing);
            if (s != c_step && (int32_t)(t1 - at) > 0) {  // > : as play_until, which plays the ticks before t1
                c_step = s;
                if (!c_rhythm || kRhythms[c_rhythm - 1][s % kStepsPerBar] == 'x') {
                    if (c_arp) c_arp_strike(at, out);
                    else
                        for (int i = 0; i < c_nact; i++) {
                            const int k = c_act[i];
                            if (c_held[k] && (c_out[k] == 0xFF || at - c_t[k] >= (uint32_t)kStepTicks / 2)) c_strike(k, at, out);
                        }
                }
            }
        }
        int j = 0;  // keep the notes still held or sounding
        for (int i = 0; i < c_nact; i++)
            if (c_held[c_act[i]] || c_out[c_act[i]] != 0xFF) c_act[j++] = c_act[i];
        c_nact = j;
    }
    // DENSITY d's threshold on the ranks: 255 at d = 0 (the skeleton only),
    // 128 at 1/2 (the loop as written), 1 at 1 (every stroke); linear on
    // each half. BUSY and SPARSE hold d while held.
    float threshold() const {
        const float d = density_hold >= 0.0f ? density_hold : density;
        return d <= 0.5f ? 128.0f + 254.0f * (0.5f - d) : 128.0f - 254.0f * (d - 0.5f);
    }
    // Whether a stroke plays in this lap: recorded hits and the skeleton
    // always; a generated stroke when its rank, moved by EVOLVE (by up to
    // kEvolveSpan * evolve, a hash of the lap's seed, tick and pad), reaches
    // the threshold. With EVOLVE at 0 every lap plays the same strokes.
    bool plays(const Ev &e) const {
        if (!(e.flags & EVF_GEN) || e.vel == 255) return true;
        float r = (float)e.vel;
        if (evolve > 0.0f) {
            const float u = (float)(hash32(lap_seed, (uint32_t)e.tick * kNumPads + e.a) >> 8) * (1.0f / 16777216.0f);
            r += kEvolveSpan * evolve * (2.0f * u - 1.0f);
        }
        return r >= threshold();
    }
    // A stroke's velocity: as recorded, or a generated one's from its pad and class.
    static uint8_t ev_vel(const Ev &e) {
        if (!(e.flags & EVF_GEN)) return e.vel;
        return stroke_vel(e.a, (e.flags & EVF_ACC) ? 2 : (e.flags & EVF_GHOST) ? 3 : 1);
    }
    // GHOSTS scales a ghost's velocity by 1 + ghosts (silent at -1, double at
    // +1); ACCENT puts an accent at 124 + 24 accent (a plain hit's 100 at
    // -1). 0: nothing to play.
    uint8_t shaped_vel(const Ev &e) const {
        float v = (float)ev_vel(e);
        if (e.flags & EVF_GHOST) v *= 1.0f + ghosts;
        else if (e.flags & EVF_ACC) v = (float)kVelAccent + 24.0f * accent;
        return (uint8_t)clampf(v + 0.5f, 0.0f, 127.0f);
    }
    // Swing (more of it for the hats and percussion: HAT SWING) and drunk,
    // for a grid event at lap tick e.tick heard at absolute tick at.
    uint32_t grid_delay(const Ev &e, uint32_t at) const {
        float sw = swing;
        if (kHatSwingPad[e.a]) sw += hat_swing * (1.0f - sw);
        return swing_delay(e.tick / kStepTicks, sw) + drunk_delay(seed, e.a, at / kStepTicks, drunk);
    }
    // Play the lap's events with ticks in [done, upto). While the beat repeat
    // runs, the loop's drums stay silent (the window plays them) and the
    // chords play on.
    void play_until(uint32_t upto, BlockOut &out) {
        while (cursor < loop.n && loop.ev[cursor].tick < upto) {
            Ev &e = loop.ev[cursor++];
            if (e.flags & EVF_SKIP) { e.flags &= (uint8_t)~EVF_SKIP; continue; }
            if (e.type != EV_DRUM) { chord_event(e, lap_start + e.tick, out); continue; }
            if (rep_len || !plays(e)) continue;
            const uint8_t vel = shaped_vel(e);
            if (!vel) continue;
            const uint32_t delay = (e.flags & EVF_GRID) ? grid_delay(e, lap_start + e.tick) : 0u;
            if (delay == 0) emit(e.type, e.a, vel, out);
            else queue(lap_start + e.tick + delay, e.type, e.a, vel, out);
        }
        done = upto;
    }
    // ---- the beat repeat: while it runs, the drums of the window
    // [rep_ws, rep_ws + rep_len) of the lap play over and over from where it
    // began (the start of the 1/4, 1/8 or 1/16 being played when the pad went
    // down); the loop keeps its time underneath, so on release it goes on
    // from where it would have been.
    void repeat_start(uint32_t len) {
        if (!clock.running || len == 0 || len > kBarTicks) return;
        rep_ws = (lap_pos() / len) * len;
        rep_anchor = lap_start + rep_ws;
        rep_len = len;
    }
    void repeat_stop() { rep_len = 0; }
    void repeat_play(uint32_t t0, uint32_t t1, BlockOut &out) {
        const uint32_t L = rep_len;
        uint32_t r0 = (t0 - rep_anchor) % L, left = t1 - t0, at0 = t0;
        while (left > 0) {
            const uint32_t seg = left < L - r0 ? left : L - r0;
            const uint32_t a = rep_ws + r0, b = a + seg;
            for (int i = loop.lower(a); i < loop.n && loop.ev[i].tick < b; i++) {
                const Ev &e = loop.ev[i];
                if (e.type != EV_DRUM || !plays(e)) continue;
                const uint8_t vel = shaped_vel(e);
                if (!vel) continue;
                const uint32_t at = at0 + (e.tick - a);
                const uint32_t delay = (e.flags & EVF_GRID) ? grid_delay(e, at) : 0u;
                if (delay == 0) emit(EV_DRUM, e.a, vel, out);
                else queue(at + delay, EV_DRUM, e.a, vel, out);
            }
            at0 += seg;
            left -= seg;
            r0 = 0;
        }
    }
    // ---- scenes: four stored loops; a recall waits for the next bar line
    // (at once when stopped), so the change lands on the beat.
    void scene_store(int k) {
        if (k < 0 || k >= kScenes) return;
        Scene &s = g_scenes[k];
        memcpy(s.ev, loop.ev, (size_t)loop.n * sizeof(Ev));
        for (int i = 0; i < loop.n; i++) s.ev[i].flags &= (uint8_t)~EVF_SKIP;
        s.n = loop.n;
        s.style = style;
        s.used = true;
    }
    bool scene_recall(int k, BlockOut &out) {
        if (k < 0 || k >= kScenes || !g_scenes[k].used) return false;
        pending_scene = k;
        if (!clock.running) scene_swap(out);
        return true;
    }
    void scene_swap(BlockOut &out) {
        const Scene &s = g_scenes[pending_scene];
        pending_scene = -1;
        loop.snapshot();
        memcpy(loop.ev, s.ev, (size_t)s.n * sizeof(Ev));
        loop.n = s.n;
        style = s.style;
        release_loop_notes(out);
        resync();
    }
    void tick(BlockOut &out) {
        out.clear();
        if (!clock.running) return;
        const uint32_t t0 = clock.now();
        clock.pos += clock.inc;
        const uint32_t t1 = clock.now();
        if (click_on && t1 / kPPQ != t0 / kPPQ)  // a beat begins in this block
            out.click = ((t1 / kPPQ) * kPPQ - lap_start) % kBarTicks == 0 ? 2 : 1;
        const uint32_t len = loop.len();
        while (t1 - lap_start >= len) {  // the lap ends in this block
            play_until(len, out);
            lap_start += len;
            done = 0;
            cursor = 0;
            laps++;
            // EVOLVE and the chords' VARIATION: a new draw for each lap
            if (evolve > 0.0f) lap_seed = hash32(lap_seed, laps);
            if (c_var > 0.0f) c_seed = hash32(c_seed, laps);
        }
        if (pending_scene >= 0) {  // a bar line in [done, now]: play up to it, then swap
            const uint32_t line = ((t1 - lap_start) / kBarTicks) * kBarTicks;
            if (line >= done) {
                play_until(line, out);
                scene_swap(out);
            }
        }
        play_until(t1 - lap_start, out);
        chords(t1, out);
        if (rep_len) repeat_play(t0, t1, out);
        int k = 0;  // the pending events now due, in order
        for (; k < npend && (int32_t)(t1 - pend[k].at) >= 0; k++) emit(pend[k].type, pend[k].a, pend[k].vel, out);
        if (k) {
            npend -= k;
            memmove(pend, pend + k, (size_t)npend * sizeof(Pending));
        }
    }
};

#pragma GCC pop_options

}  // namespace freak

#endif
