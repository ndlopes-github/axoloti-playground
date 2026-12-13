// groove_prog.h: the PROGRESSION page of the groove patch (pot mode 2, CC
// 41-48; 2026-12-07, Nuno: "Instead use this pots to make auto chord
// progressions and controlled them", in place of the CHORDS page, which only
// reshaped the chords recorded in the loop). The patch plays a progression on
// the synth, on the loop's clock:
//
//   PROGRESSION  off, one of 11 progressions (kProgs), or WANDER major,
//                minor or soft (Nuno: "wander"): a new progression every
//                cycle, drawn by harmonic function (prog_wander). Off:
//                groove as before.
//   CHANGES      a chord every 2 bars, every bar, every bar pushed (an 8th
//                early), 2 a bar. A cycle is 4 chords.
//   COLOUR       triads, sevenths, ninths, thirteenths (kQTones)
//   VOICING      close, drop 2, spread (the root low), fourths (kQFourths)
//   REGISTER     where the voicings sit: their mean pitch within 6
//                semitones of MIDI 48..72
//   RHYTHM       held (struck at each change), or one of kRhythms
//   VARIATION    per cycle: substitutions (prog_sub) and a ii before a
//                dominant; for WANDER, chromatic chords and secondary
//                dominants
//   LENGTH       how long a strike lasts; 127 legato
//
// The keys, while PROGRESSION is not off (Nuno chose the split): the lowest
// octave (below kProgSplit) sets the key, the lowest of them held, at the
// next bar line; silent and not recorded. The keys above play the synth over
// the progression and are recorded as before.
//
// Time: the harmony moves only on even 16ths (bar lines, the pushed 15th
// 16th, half and whole slots), which swing never delays; the rhythm's
// strikes are on its 16ths, swung as the drums. PROGRESSION, CHANGES and the
// key latch at the next bar line (2 16ths early when pushed); the other
// knobs act at the next change or strike (with RHYTHM held: at the next 8th).
//
// Voices: the synth has 4. While m melody notes sound (keys or the loop), the
// progression keeps its first 4 - m tones by priority (at least 2: the 3rd
// and the 7th first, kQTones' order); the ones it drops are released before
// the melody note sounds, so with up to 2 melody notes no sounding voice is
// stolen. A note sounded by both belongs to whoever struck it last: the
// progression never releases a note the melody holds.
//
// Memory (groove's SRAM1 is full): the engine is cold code in SRAM3
// (FREAK_COLD) and its tables are there too (PROG_TAB).
//
// Part of groove_seq.h, which includes it before struct Groove (it uses
// hash32, swing_delay, BlockOut and kRhythms). Header-only, C++11, no libm,
// every struct a POD.
#ifndef GROOVE_PROG_H
#define GROOVE_PROG_H

#ifndef GROOVE_SEQ_H
#error "groove_prog.h is part of groove_seq.h: include that"
#endif

namespace freak {

#if defined(__arm__)
#define PROG_TAB __attribute__((section(".sram3.prog")))
#else
#define PROG_TAB
#endif

const int kProgSplit = 48;      // keys below set the key (the Launchkey 49's lowest octave at its default octave)
const int kProgTones = 4;       // at most: the synth's 4 voices (checked in groove_ctl.h)
const int kProgMinTones = 2;    // under a melody: never fewer
const int kProgSlots = 4;       // chords a cycle
const int kProgWindow = 6;      // a voicing's mean lies in [centre - 6, centre + 6)
const int kProgCentreLo = 48, kProgCentreSpan = 24;  // REGISTER: centre 48 .. 72
const uint8_t kProgVel = 100, kProgAccent = 112;     // a strike; on a bar line

enum { CH_2BARS, CH_BAR, CH_PUSHED, CH_HALF, NUM_CHANGES };
enum { CO_TRIADS, CO_SEVENTHS, CO_NINTHS, CO_THIRTEENTHS, NUM_COLOURS };
enum { VO_CLOSE, VO_DROP2, VO_SPREAD, VO_FOURTHS, NUM_VOICINGS };
// Chord qualities. MAJ7S11: lydian (its thirteenths are maj9#11); ALT: an
// altered dominant; DOMS11: lydian dominant (a tritone substitute, 9#11).
enum { Q_MAJ7, Q_MAJ7S11, Q_MIN7, Q_DOM7, Q_ALT, Q_DOMS11, Q_SUS, Q_HDIM, NUM_QUALITIES };
const int kNumProgs = 11;
// PROGRESSION's zones: 0 off, 1..11 kProgs, then WANDER major, minor and
// soft (the WANDER modes 0, 1, 2, in this order).
enum { PROG_OFF = 0, PROG_WANDER_MAJ = kNumProgs + 1, PROG_WANDER_MIN, PROG_WANDER_SOFT, NUM_PROG_ZONES };
const int kWanderModes = NUM_PROG_ZONES - PROG_WANDER_MAJ;

// A chord: its root (a pitch class; in the tables, semitones above the
// tonic), -1 for none, and its quality.
struct ProgChord { int8_t root; uint8_t q; };
inline bool prog_same(ProgChord a, ProgChord b) { return a.root == b.root && (a.root < 0 || a.q == b.q); }

// The tones of each quality at each COLOUR, as semitones above the root (-1:
// none), in priority order: under a melody the progression keeps the first
// ones. Triads have 3 tones; sevenths have the root; ninths and thirteenths
// are rootless 4-note voicings (3 and 7 first). The jazz demo's voicings
// (2026-12-04) are among them: Dm9 F A C E, G13 F A B E, Cmaj9 E G B D,
// A7alt F G Bb C#, Fmaj9#11 A B E G, Db9#11 F G B Eb.
static const int8_t kQTones[NUM_QUALITIES][NUM_COLOURS][kProgTones] PROG_TAB = {
    {{0, 4, 7, -1}, {4, 11, 0, 7}, {4, 11, 2, 7}, {4, 11, 2, 9}},   // maj7: C | Cmaj7 | Cmaj9 | Cmaj13
    {{0, 4, 7, -1}, {4, 11, 0, 7}, {4, 11, 2, 7}, {4, 11, 2, 6}},   // maj7#11: ... | Cmaj9#11
    {{0, 3, 7, -1}, {3, 10, 0, 7}, {3, 10, 2, 7}, {3, 10, 2, 5}},   // m7: Cm | Cm7 | Cm9 | Cm11
    {{0, 4, 7, -1}, {4, 10, 0, 7}, {4, 10, 2, 7}, {4, 10, 2, 9}},   // 7: C | C7 | C9 | C13
    {{0, 4, 7, -1}, {4, 10, 0, 7}, {4, 10, 1, 8}, {4, 10, 3, 8}},   // alt: C | C7 | C7b9b13 | C7#9b13
    {{0, 4, 7, -1}, {4, 10, 0, 7}, {4, 10, 2, 7}, {4, 10, 2, 6}},   // 7#11: C | C7 | C9 | C9#11
    {{0, 5, 7, -1}, {5, 10, 0, 7}, {5, 10, 2, 7}, {5, 10, 2, 9}},   // sus: Csus4 | C7sus4 | C9sus4 | C13sus4
    {{0, 3, 6, -1}, {3, 10, 0, 6}, {3, 10, 6, 0}, {3, 10, 6, 5}},   // m7b5: Cdim | Cm7b5 | Cm7b5 | Cm11b5 (no 9th: the b9 clashes)
};
// FOURTHS (COLOUR does not apply): a stack of fourths (and one tritone in
// the dominants) from each quality's scale, in priority order; the voicing
// keeps these intervals (sorted), it is not packed into an octave.
static const int8_t kQFourths[NUM_QUALITIES][kProgTones] PROG_TAB = {
    {4, 14, 9, 19},    // maj7:    E A D G     (3 6 9 5; fourths)
    {16, 11, 21, 6},   // maj7#11: F# B E A    (#11 7 3 13; fourths)
    {15, 10, 5, 0},    // m7:      C F Bb Eb   (1 4 b7 b3; fourths)
    {16, 10, 21, 26},  // 7:       Bb E A D    (b7 3 13 9; a tritone, fourths)
    {4, 10, 15, 20},   // alt:     E Bb D# G#  (3 b7 #9 b13; a tritone, fourths)
    {16, 10, 30, 21},  // 7#11:    Bb E A F#   (b7 3 13 #11; a tritone, a fourth, the #11 on top)
    {5, 10, 14, 0},    // sus:     C F Bb D    (1 4 b7 9)
    {15, 10, 6, 0},    // m7b5:    C Gb Bb Eb  (1 b5 b7 b3)
};

// The 11 progressions, in C (major or minor as each one is): the first four
// are the jazz demo's (2026-12-04), shown here at NINTHS / THIRTEENTHS.
// 9-11 (2026-12-13, Nuno's request) are major and soft: plagal motion, a sus
// dominant instead of V7, the iii and its major III, the minor iv; 9 never
// lands on I for long (Vsus goes back to IV), 10 lifts into the relative
// minor, 11 slides up a semitone in parallel (iii9 to iv9: in close and
// drop 2 voicings every voice moves up by one, at every colour and
// register, tested; spread and fourths mostly) and sighs back to I.
static const ProgChord kProgs[kNumProgs][kProgSlots] PROG_TAB = {
    {{2, Q_MIN7}, {7, Q_DOM7}, {0, Q_MAJ7}, {9, Q_ALT}},        // 1 ii-V-I-VI: Dm9 G13 Cmaj9 A7alt
    {{0, Q_MIN7}, {5, Q_MIN7}, {10, Q_DOM7}, {3, Q_MAJ7}},      // 2 i-iv-VII-III: Cm9 Fm9 Bb13 Ebmaj9
    {{5, Q_MAJ7S11}, {4, Q_MIN7}, {2, Q_MIN7}, {7, Q_SUS}},     // 3 IV-iii-ii-V: Fmaj9#11 Em9 Dm9 G13sus
    {{3, Q_MAJ7}, {2, Q_MIN7}, {1, Q_DOMS11}, {0, Q_MIN7}},     // 4 bIII-ii-bII-i: Ebmaj9 Dm9 Db9#11 Cm9
    {{0, Q_MAJ7}, {9, Q_MIN7}, {2, Q_MIN7}, {7, Q_DOM7}},       // 5 I-vi-ii-V: Cmaj7 Am7 Dm7 G7
    {{4, Q_MIN7}, {9, Q_DOM7}, {2, Q_MIN7}, {7, Q_DOM7}},       // 6 iii-VI-ii-V: Em7 A7 Dm7 G7
    {{2, Q_HDIM}, {7, Q_ALT}, {0, Q_MIN7}, {0, Q_MIN7}},        // 7 minor ii-V-i: Dm7b5 G7alt Cm9 Cm9
    {{0, Q_MIN7}, {5, Q_DOM7}, {0, Q_MIN7}, {5, Q_DOM7}},       // 8 i-IV vamp: Cm9 F13 Cm9 F13
    {{5, Q_MAJ7S11}, {0, Q_MAJ7}, {5, Q_MAJ7S11}, {7, Q_SUS}},  // 9 IV-I-IV-Vsus: Fmaj9#11 Cmaj9 Fmaj9#11 G13sus
    {{5, Q_MAJ7}, {4, Q_MIN7}, {4, Q_ALT}, {9, Q_MIN7}},        // 10 IV-iii-III-vi: Fmaj9 Em9 E7alt Am9
    {{0, Q_MAJ7}, {5, Q_MAJ7}, {4, Q_MIN7}, {5, Q_MIN7}},       // 11 I-IV-iii-iv: Cmaj9 Fmaj9 Em9 Fm9
};

// WANDER: each cycle is tonic - tonic or subdominant - subdominant -
// dominant, so its last chord leads to the next cycle's first. Each chord is
// drawn from its function's pool (weighted), or, with probability VARIATION
// / 2, from a chromatic pool (borrowed chords and tritone substitutes); then,
// with probability VARIATION / 2 each, the 3rd and 2nd chords become the
// dominant of the chord after them (secondary dominants). [mode: 0 major,
// 1 minor, 2 soft][function][0 diatonic, 1 chromatic][3]
// Soft (2026-12-13) is major with soft cadences, as progressions 9-11: at
// VARIATION 0 its dominant is a sus chord (3 of 4) or a plain V9, never
// altered; its chromatic chords are the borrowed ones (iv, bVII9, bIII,
// bVI) and the III7 that leads to vi.
enum { F_T, F_S, F_D, NUM_FUNCS };
static const ProgChord kWander[kWanderModes][NUM_FUNCS][2][3] PROG_TAB = {
    {{{{0, Q_MAJ7}, {9, Q_MIN7}, {4, Q_MIN7}},          // T: I vi iii
      {{3, Q_MAJ7}, {8, Q_MAJ7S11}, {9, Q_DOM7}}},      //    bIII bVI VI7
     {{{2, Q_MIN7}, {5, Q_MAJ7S11}, {2, Q_MIN7}},       // S: ii IV
      {{5, Q_MIN7}, {2, Q_DOM7}, {8, Q_MAJ7S11}}},      //    iv II7 bVI
     {{{7, Q_DOM7}, {7, Q_SUS}, {11, Q_HDIM}},          // D: V7 Vsus viiø
      {{1, Q_DOMS11}, {10, Q_DOM7}, {7, Q_ALT}}}},      //    bII7 bVII7 V7alt
    {{{{0, Q_MIN7}, {3, Q_MAJ7}, {8, Q_MAJ7S11}},       // T: i bIII bVI
      {{1, Q_MAJ7S11}, {9, Q_HDIM}, {10, Q_SUS}}},      //    bII viø bVIIsus
     {{{5, Q_MIN7}, {2, Q_HDIM}, {5, Q_DOM7}},          // S: iv iiø IV7
      {{1, Q_MAJ7S11}, {8, Q_DOM7}, {2, Q_MIN7}}},      //    bII bVI7 ii
     {{{7, Q_ALT}, {10, Q_DOM7}, {7, Q_MIN7}},          // D: V7alt bVII7 v
      {{1, Q_DOMS11}, {7, Q_SUS}, {10, Q_SUS}}}},       //    bII7 Vsus bVIIsus
    {{{{0, Q_MAJ7}, {4, Q_MIN7}, {9, Q_MIN7}},          // T: I iii vi
      {{3, Q_MAJ7}, {4, Q_ALT}, {9, Q_DOM7}}},          //    bIII III7alt VI7
     {{{5, Q_MAJ7S11}, {2, Q_MIN7}, {9, Q_MIN7}},       // S: IV ii vi
      {{5, Q_MIN7}, {10, Q_DOM7}, {8, Q_MAJ7S11}}},     //    iv bVII9 bVI
     {{{7, Q_SUS}, {7, Q_DOM7}, {7, Q_SUS}},            // D: Vsus V9
      {{5, Q_MIN7}, {10, Q_DOM7}, {1, Q_DOMS11}}}},     //    iv bVII9 bII9#11
};
static const uint8_t kWanderW[kWanderModes][NUM_FUNCS][3] PROG_TAB = {
    {{3, 2, 1}, {3, 3, 0}, {3, 2, 1}},
    {{4, 2, 1}, {3, 2, 1}, {3, 2, 1}},
    {{3, 2, 1}, {3, 2, 1}, {3, 1, 0}},
};
const uint32_t kProgSubSalt = 0x53554253u, kProgIISalt = 0x49495349u, kWanderSalt = 0x57414E44u,
               kWanderChromSalt = 0x4348524Fu, kWanderSecSalt = 0x53454344u, kWanderPickSalt = 0x5049434Bu;

inline int prog_slot_steps(int ch) { return ch == CH_2BARS ? 32 : ch == CH_HALF ? 8 : 16; }
inline int prog_push(int ch) { return ch == CH_PUSHED ? 2 : 0; }
inline float prog_u(uint32_t salt, uint32_t cycle, int slot) {
    return (float)(hash32(salt, cycle * 8u + (uint32_t)slot) >> 8) * (1.0f / 16777216.0f);
}
inline bool prog_dominant(int q) { return q == Q_DOM7 || q == Q_ALT || q == Q_DOMS11 || q == Q_SUS; }
inline bool prog_minor(int q) { return q == Q_MIN7 || q == Q_HDIM; }
inline int prog_pc(int x) { return ((x % 12) + 12) % 12; }

// VARIATION's substitute for a chord: a dominant by its tritone substitute
// (and back), a 7sus4 by the altered dominant on its root (the tritone
// substitute would share one tone), a major seventh by its relative minor, a
// minor seventh by its relative major, m7b5 by the minor seventh a minor
// third up. At SEVENTHS each shares two or three tones with the chord it
// replaces (tested).
FREAK_COLD inline ProgChord prog_sub(ProgChord c) {
    ProgChord s = c;
    if (c.q == Q_DOMS11) { s.root = (int8_t)prog_pc(c.root + 6); s.q = Q_DOM7; }
    else if (c.q == Q_SUS) s.q = Q_ALT;
    else if (prog_dominant(c.q)) { s.root = (int8_t)prog_pc(c.root + 6); s.q = Q_DOMS11; }
    else if (c.q == Q_MAJ7 || c.q == Q_MAJ7S11) { s.root = (int8_t)prog_pc(c.root + 9); s.q = Q_MIN7; }
    else if (c.q == Q_MIN7) { s.root = (int8_t)prog_pc(c.root + 3); s.q = Q_MAJ7; }
    else if (c.q == Q_HDIM) { s.root = (int8_t)prog_pc(c.root + 3); s.q = Q_MIN7; }
    return s;
}

// A WANDER cycle (mode 0 major, 1 minor, 2 soft): a pure function of (mode, var, cycle).
FREAK_COLD inline void prog_wander(int mode, float var, uint32_t cycle, ProgChord *c) {
    const uint32_t h = hash32(kWanderSalt ^ (uint32_t)mode, cycle);
    const int fn[kProgSlots] = {F_T, (h & 1u) ? F_T : F_S, F_S, F_D};
    for (int k = 0; k < kProgSlots; k++) {
        const bool chrom = prog_u(kWanderChromSalt ^ (uint32_t)mode, cycle, k) < 0.5f * var;
        const ProgChord *pool = kWander[mode][fn[k]][chrom ? 1 : 0];
        const uint8_t *w = kWanderW[mode][fn[k]];
        const float u = prog_u(kWanderPickSalt ^ (uint32_t)mode, cycle, k);
        int i;
        if (chrom) i = (int)(u * 3.0f);
        else {
            const int tot = w[0] + w[1] + w[2];
            const int x = (int)(u * (float)tot);
            i = x < w[0] ? 0 : x < w[0] + w[1] ? 1 : 2;
        }
        if (i > 2) i = 2;
        // no chord twice in a row: the next entry of the pool (with weight)
        for (int t = 0; t < 3 && k > 0 && prog_same(pool[i], c[k - 1]); t++) {
            do i = (i + 1) % 3; while (!chrom && w[i] == 0);
        }
        c[k] = pool[i];
    }
    for (int k = kProgSlots - 2; k >= 1; k--) {  // secondary dominants, the later first (V/V then V/V/V)
        if (prog_u(kWanderSecSalt ^ (uint32_t)mode, cycle, k) >= 0.5f * var) continue;
        ProgChord d;
        d.root = (int8_t)prog_pc(c[k + 1].root + 7);
        d.q = prog_minor(c[k + 1].q) ? Q_ALT : Q_DOM7;
        if (!prog_same(d, c[k - 1])) c[k] = d;
    }
}

// Chord `slot` of cycle `cycle`, relative to the tonic.
FREAK_COLD inline ProgChord prog_cycle_chord(int prog, float var, uint32_t cycle, int slot) {
    if (prog >= PROG_WANDER_MAJ) {
        ProgChord c[kProgSlots];
        prog_wander((prog - PROG_WANDER_MAJ) % kWanderModes, var, cycle, c);
        return c[slot];
    }
    const ProgChord c = kProgs[(prog - 1) % kNumProgs][slot];
    return prog_u(kProgSubSalt, cycle, slot) < 0.5f * var ? prog_sub(c) : c;
}

// The chord at absolute 16th s (since Play), relative to the tonic. A slot is
// Ls 16ths, starting p 16ths early; cycle q / 4, slot q % 4 with
// q = (s + p) / Ls. In a slot's second half (slots of a bar or more), with
// probability VARIATION / 2, the ii of the next chord when that is a dominant.
FREAK_COLD inline ProgChord prog_chord_at(int prog, int changes, float var, uint32_t s) {
    const uint32_t ls = (uint32_t)prog_slot_steps(changes), q = (s + (uint32_t)prog_push(changes)) / ls;
    const uint32_t r = (s + (uint32_t)prog_push(changes)) % ls, cycle = q / kProgSlots;
    const int slot = (int)(q % kProgSlots);
    ProgChord c = prog_cycle_chord(prog, var, cycle, slot);
    if (ls >= 16 && r >= ls / 2 && prog_u(kProgIISalt, cycle, slot) < 0.5f * var) {
        const ProgChord n = prog_cycle_chord(prog, var, slot == kProgSlots - 1 ? cycle + 1 : cycle, (slot + 1) % kProgSlots);
        if (prog_dominant(n.q)) {
            c.root = (int8_t)prog_pc(n.root + 7);
            c.q = n.q == Q_ALT ? Q_HDIM : Q_MIN7;
        }
    }
    return c;
}

// ---- voicings

// A voicing: notes ascending, each with its tone's priority (0 first).
struct Voicing {
    uint8_t n[kProgTones], t[kProgTones];
    int cnt;
};

inline int prog_floor_div(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }  // b > 0

// Place a shape (keys: semitones above the root pitch class, any order, with
// their priorities) by octaves so that the mean of its notes lies in
// [centre - 6, centre + 6): the sum must lie in [n (c - 6), n (c + 6)), an
// interval of length 12 n, and moving the shape an octave moves the sum by
// exactly 12 n, so exactly one octave does. The notes come out ascending.
FREAK_COLD inline void prog_place(const int *key, const uint8_t *t, int n, int root, int centre, Voicing &v) {
    int a = 0;
    for (int i = 0; i < n; i++) a += root + key[i];
    const int span = 12 * n, o = prog_floor_div(n * (centre - kProgWindow) - a + span - 1, span);
    v.cnt = n;
    for (int i = 0; i < n; i++) {
        int j = i;  // insertion sort by pitch
        const int note = root + key[i] + 12 * o;
        while (j > 0 && v.n[j - 1] > note) { v.n[j] = v.n[j - 1]; v.t[j] = v.t[j - 1]; j--; }
        v.n[j] = (uint8_t)note;
        v.t[j] = t[i];
    }
}

// How far the voices move from prev to v: with as many notes, the sum of
// |moves| pairing them in order (for |x - y| on a line the sorted pairing is
// a minimum-cost matching); otherwise each new note to the nearest old one.
// With no previous voicing, the distance of v's mean from the centre.
FREAK_COLD inline int prog_motion(const Voicing &prev, const Voicing &v, int centre) {
    int c = 0;
    if (prev.cnt == 0) {
        for (int i = 0; i < v.cnt; i++) c += v.n[i] - centre;
        return c < 0 ? -c : c;
    }
    for (int i = 0; i < v.cnt; i++) {
        int best = 1000;
        if (prev.cnt == v.cnt) best = v.n[i] > prev.n[i] ? v.n[i] - prev.n[i] : prev.n[i] - v.n[i];
        else
            for (int j = 0; j < prev.cnt; j++) {
                const int d = v.n[i] > prev.n[j] ? v.n[i] - prev.n[j] : prev.n[j] - v.n[i];
                if (d < best) best = d;
            }
        c += best;
    }
    return c;
}

// The tones of chord c at COLOUR co, at most nv of them: intervals above the
// root in priority order. Returns how many.
FREAK_COLD inline int prog_tones(int q, int co, int nv, int *iv) {
    int n = 0;
    for (int i = 0; i < kProgTones && n < nv; i++) {
        const int x = kQTones[q % NUM_QUALITIES][co % NUM_COLOURS][i];
        if (x >= 0) iv[n++] = x;
    }
    return n;
}

// Keep v if it beats best: least motion from prev, then nearest the centre
// (|sum - n centre| < 256 for any voicing here, so motion decides first),
// then the first found.
FREAK_COLD inline void prog_consider(const Voicing &v, const Voicing &prev, int centre, int &bestk, Voicing &best) {
    int reg = 0;
    for (int i = 0; i < v.cnt; i++) reg += v.n[i] - centre;
    const int k = 256 * prog_motion(prev, v, centre) + (reg < 0 ? -reg : reg);
    if (k < bestk) { bestk = k; best = v; }
}

// The voicing of chord c (root an absolute pitch class) for these settings
// and nv voices that moves least from prev (ties: nearer the centre, then
// the first found). Candidates: close and drop 2, every inversion; spread,
// every inversion of the upper tones over the root; fourths, the stack.
FREAK_COLD inline Voicing prog_voice(ProgChord c, int colour, int voicing, int centre, int nv, const Voicing &prev) {
    Voicing best;
    best.cnt = 0;
    if (c.root < 0) return best;
    int bestk = 1 << 30;
    int iv[kProgTones], key[kProgTones];
    uint8_t t[kProgTones];
    const int root = c.root;
    Voicing v;
    if (voicing == VO_FOURTHS) {
        const int n = nv < kProgTones ? nv : kProgTones;
        for (int i = 0; i < n; i++) { key[i] = kQFourths[c.q % NUM_QUALITIES][i]; t[i] = (uint8_t)i; }
        prog_place(key, t, n, root, centre, v);
        prog_consider(v, prev, centre, bestk, best);
        return best;
    }
    if (voicing == VO_SPREAD) {
        // the root in the octave [c - 19, c - 8], under the upper tones
        int all[kProgTones], up[kProgTones];
        const int na = prog_tones(c.q, colour, kProgTones, all);
        int nu = 0;
        for (int i = 0; i < na && nu < nv - 1; i++)
            if (all[i] % 12 != 0) up[nu++] = all[i];
        const int bass0 = centre - 19 + prog_pc(root - (centre - 19));
        for (int j = 0; j < nu; j++) {
            for (int i = 0; i < nu; i++) {
                key[i] = up[j] % 12 + prog_pc(up[i] - up[j]);
                t[i] = (uint8_t)(i + 1);
            }
            Voicing u;
            prog_place(key, t, nu, root, centre, u);
            int bass = bass0;
            if (nu > 0 && bass >= u.n[0]) bass -= 12;
            v.cnt = nu + 1;
            v.n[0] = (uint8_t)bass;
            v.t[0] = 0;
            for (int i = 0; i < nu; i++) { v.n[i + 1] = u.n[i]; v.t[i + 1] = u.t[i]; }
            prog_consider(v, prev, centre, bestk, best);
        }
        if (nu == 0) { v.cnt = 1; v.n[0] = (uint8_t)bass0; v.t[0] = 0; prog_consider(v, prev, centre, bestk, best); }
        return best;
    }
    const int n = prog_tones(c.q, colour, nv, iv);
    for (int j = 0; j < n; j++) {  // the inversion with tone j at the bottom
        for (int i = 0; i < n; i++) { key[i] = iv[j] % 12 + prog_pc(iv[i] - iv[j]); t[i] = (uint8_t)i; }
        if (voicing == VO_DROP2 && n >= 3) {  // the second from the top an octave down
            int idx[kProgTones];
            for (int i = 0; i < n; i++) idx[i] = i;
            for (int a = 1; a < n; a++)  // indices by key, ascending
                for (int b = a; b > 0 && key[idx[b - 1]] > key[idx[b]]; b--) { const int x = idx[b]; idx[b] = idx[b - 1]; idx[b - 1] = x; }
            key[idx[n - 2]] -= 12;
        }
        prog_place(key, t, n, root, centre, v);
        prog_consider(v, prev, centre, bestk, best);
    }
    return best;
}

// ---- the engine

// The page as the controller sets it, every block.
struct ProgSet {
    int prog;       // PROG_* zone
    int changes;    // CH_*
    int colour;     // CO_*
    int voicing;    // VO_*
    int centre;     // REGISTER: MIDI 48..72
    int rhythm;     // 0 held, else kRhythms[rhythm - 1]
    float var;      // VARIATION 0..1
    uint32_t len;   // LENGTH in ticks, 0 legato
};
// Which notes the melody sounds: keys held (live) and the loop's notes
// (counts), and how many in all.
struct ProgMel {
    const bool *live;
    const uint8_t *loop;
    int n;
    bool has(int k) const { return live[k] || loop[k] > 0; }
};

struct Prog {
    ProgSet set;
    int prog, changes, tonic;  // latched at the bar line
    int key_req;               // a key asked for (pitch class), -1 none
    ProgChord cur;             // the chord now (absolute root), root -1 none
    Voicing vo;                // its voicing
    int vo_colour, vo_voicing, vo_centre, vo_nv;  // what vo was made for
    uint8_t snd[kProgTones], snd_t[kProgTones];   // the notes it sounds (and their priority)
    int nsnd;
    uint32_t t_strike;         // when they were struck (absolute ticks)
    uint32_t step;             // the last 16th taken, ~0 none since Play

    void init() {
        set.prog = PROG_OFF; set.changes = CH_BAR; set.colour = CO_NINTHS; set.voicing = VO_CLOSE;
        set.centre = 60; set.rhythm = 0; set.var = 0.0f; set.len = 0;
        prog = PROG_OFF; changes = CH_BAR; tonic = 0;
        key_req = -1;
        cur.root = -1; cur.q = 0;
        vo.cnt = 0;
        vo_colour = vo_voicing = vo_centre = vo_nv = -1;
        nsnd = 0;
        t_strike = 0;
        step = 0xFFFFFFFFu;
    }
    static int budget(int nmel) {
        const int v = kProgTones - nmel;
        return v < kProgMinTones ? kProgMinTones : v > kProgTones ? kProgTones : v;
    }
    bool sounds(int k) const {
        for (int i = 0; i < nsnd; i++) if (snd[i] == k) return true;
        return false;
    }
    FREAK_COLD void release_all(BlockOut &out) {
        for (int i = 0; i < nsnd; i++) out.note(EV_OFF, snd[i], 0);
        nsnd = 0;
    }
    // Stop, or PROGRESSION off: silent, the next chord voiced afresh.
    FREAK_COLD void off(BlockOut &out) {
        release_all(out);
        cur.root = -1;
        vo.cnt = 0;
        vo_nv = -1;
    }
    // Play: from the first 16th again.
    void rewind() { step = 0xFFFFFFFFu; }
    // PROGRESSION, CHANGES and the key take their new values; whether any changed.
    FREAK_COLD bool latch() {
        bool ch = false;
        if (set.prog != prog) { prog = set.prog; ch = true; }
        if (set.changes != changes) { changes = set.changes; ch = true; }
        if (key_req >= 0) {
            if (key_req != tonic) { tonic = key_req; ch = true; }
            key_req = -1;
        }
        return ch;
    }
    FREAK_COLD void revoice(int nv) {
        vo = prog_voice(cur, set.colour, set.voicing, set.centre, nv, vo);
        vo_colour = set.colour; vo_voicing = set.voicing; vo_centre = set.centre; vo_nv = nv;
    }
    bool stale(int nv) const {
        return vo_colour != set.colour || vo_voicing != set.voicing || vo_centre != set.centre || vo_nv != nv;
    }
    // Every note of the voicing struck again (those the melody holds left to it).
    FREAK_COLD void strike(uint32_t at, uint8_t vel, const ProgMel &m, BlockOut &out) {
        release_all(out);
        for (int i = 0; i < vo.cnt; i++) {
            if (m.has(vo.n[i])) continue;
            out.note(EV_ON, vo.n[i], vel);
            snd[nsnd] = vo.n[i]; snd_t[nsnd] = vo.t[i]; nsnd++;
        }
        t_strike = at;
    }
    // A change on sounding notes: the notes the new voicing keeps go on
    // sounding, the others move (released, the new ones struck).
    FREAK_COLD void tie(uint32_t at, uint8_t vel, const ProgMel &m, BlockOut &out) {
        int j = 0;
        for (int i = 0; i < nsnd; i++) {
            bool keep = false;
            for (int k = 0; k < vo.cnt; k++)
                if (vo.n[k] == snd[i]) { keep = true; snd_t[i] = vo.t[k]; }
            if (keep) { snd[j] = snd[i]; snd_t[j] = snd_t[i]; j++; }
            else out.note(EV_OFF, snd[i], 0);
        }
        nsnd = j;
        for (int k = 0; k < vo.cnt; k++) {
            if (sounds(vo.n[k]) || m.has(vo.n[k])) continue;
            out.note(EV_ON, vo.n[k], vel);
            snd[nsnd] = vo.n[k]; snd_t[nsnd] = vo.t[k]; nsnd++;
        }
        t_strike = at;
    }
    // Before a melody note k sounds (nmel melody notes with it): k is the
    // melody's now, and the progression drops to its budget, its
    // last-priority tones released first, so the synth finds a free voice.
    FREAK_COLD void melody_on(int k, int nmel, BlockOut &out) {
        if (cur.root < 0) return;
        int j = 0;
        for (int i = 0; i < nsnd; i++)
            if (snd[i] != k) { snd[j] = snd[i]; snd_t[j] = snd_t[i]; j++; }
        nsnd = j;
        const int nv = budget(nmel);
        if (vo_nv <= nv) return;
        j = 0;
        for (int i = 0; i < nsnd; i++) {
            if (snd_t[i] < nv) { snd[j] = snd[i]; snd_t[j] = snd_t[i]; j++; }
            else out.note(EV_OFF, snd[i], 0);
        }
        nsnd = j;
        j = 0;
        for (int i = 0; i < vo.cnt; i++)
            if (vo.t[i] < nv) { vo.n[j] = vo.n[i]; vo.t[j] = vo.t[i]; j++; }
        vo.cnt = j;
        vo_nv = nv;
    }
    // Stopped: the page's settings take effect at once (nothing sounds).
    void idle() { latch(); }

    // Once per block while the loop runs, after the loop's events: t1 the
    // block's end (absolute ticks since Play). A 16th is taken in the first
    // block that passes its (swung) time, as the loop's events are; a block
    // is under one tick, so no 16th is passed over.
    FREAK_COLD void block(uint32_t t1, float swing, const ProgMel &m, BlockOut &out) {
        if (set.len && nsnd && (int32_t)(t1 - (t_strike + set.len)) >= 0) release_all(out);  // LENGTH
        const uint32_t s = t1 / kStepTicks, at = s * kStepTicks + swing_delay(s, swing);
        if (s == step || (int32_t)(t1 - at) <= 0) return;
        step = s;
        const bool relatch = (s + (uint32_t)prog_push(changes)) % kStepsPerBar == 0 && latch();
        if (prog == PROG_OFF) { if (cur.root >= 0) off(out); return; }
        const uint32_t ls = (uint32_t)prog_slot_steps(changes), r = (s + (uint32_t)prog_push(changes)) % ls;
        const bool turn = r == 0 || (ls >= 16 && r == ls / 2) || relatch || cur.root < 0;
        const int nv = budget(m.n);
        const bool hit = set.rhythm > 0 && kRhythms[(set.rhythm - 1) % kNumRhythms][s % kStepsPerBar] == 'x';
        const uint8_t vel = s % kStepsPerBar == 0 ? kProgAccent : kProgVel;
        if (turn) {
            ProgChord w = prog_chord_at(prog, changes, set.var, s);
            w.root = (int8_t)prog_pc(w.root + tonic);
            if (!prog_same(w, cur)) {
                cur = w;
                revoice(nv);
                if (hit) strike(at, vel, m, out);
                else if (set.rhythm == 0 || nsnd) tie(at, vel, m, out);  // held: always; a rhythm: what sounds
                return;
            }
        }
        if (set.rhythm == 0) {  // held: the knobs (and the voices freed) on the next 8th
            if ((s & 1u) == 0 && stale(nv)) {
                revoice(nv);
                if (nsnd) tie(at, vel, m, out);
            }
        } else if (hit) {
            if (stale(nv)) revoice(nv);
            strike(at, vel, m, out);
        }
    }
};

}  // namespace freak

#endif
