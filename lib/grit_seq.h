// grit_seq.h: the sequencer of the grit patch, a dirty drum-and-bass box
// (Nuno, 2026-12-16: "two machines for drum and bass and broken beat ... a
// classic dirty one"). A pattern is two bars of 16ths: 16 drum rows (a
// velocity per step), a bass line (a note, accent and slide per step) and a
// motion lane for every knob of the BASS and DRUMS pages (a value per step).
// This header holds the patterns, the clock and the step logic; the
// controller (lib/grit_ctl.h) maps the Launchkey onto it and the engine
// (lib/grit_voice.h) plays what it publishes.
//
// Clock (colony's, colony_seq.h, exact to the sample): a 16th lasts
// kGStepUnits / b10 samples (b10 the tempo in tenths of a BPM); 16th k
// starts at sample ceil(k kGStepUnits / b10) after Play, in integers. A
// pattern step is a 16th, or two in HALF TIME. Odd pattern steps are late by
// SWING x one step (0 .. 1/2; about 1/3 is the triplet feel). Every event of
// a step is queued with its absolute sample and published in the block that
// contains it, with its offset there (0..15): no drift, no jitter.
//
// Bass line (a 303-style step line; the semantics are this file's): a step
// with a note starts it (the envelopes retrigger) unless the step before had
// SLIDE, in which case the gate stays on and the pitch glides to it (same
// pitch: a tie). A step without SLIDE closes the gate kGGate of a step after
// its start; a rest after a slid step closes it at the rest's start.
//
// Recording (Record on, transport running): pads and keys go to the step
// nearest to when they were played, on the swung grid. A drum hit nearer to
// the coming step is written there and that step skips it once (it has just
// sounded). A key writes its note at the nearest step; held over more steps
// it writes ties up to the step nearest its release; a key pressed while
// another is held (legato) ends the first with a slide into the second. A
// knob of the BASS or DRUMS page turned while recording writes its lane at
// the current step (steps skipped since its last write in the take are
// filled in linearly), and the motion plays back from then on; a knob turned
// while not recording takes over its lane until the pattern starts again.
//
// Header-only, C++11, no allocation, every struct a POD.
#ifndef GRIT_SEQ_H
#define GRIT_SEQ_H

#include <stdint.h>
#include <string.h>

#include "freak_dsp.h"

namespace freak {

const int kGPads = 16;
const int kGSteps = 32;           // two bars
const int kGBar = 16;             // steps in a bar
const int kGLanes = 16;           // BASS page knobs 0..7, DRUMS page knobs 8..15
const uint8_t kGNone = 255;       // a lane step with no value
const uint32_t kGStepUnits = 7200000u;      // 48000 * 60 / 4 * 10
const int kGB10Min = 400, kGB10Max = 1800;  // 40 .. 180 BPM (as groove)
const float kGGate = 0.6f;        // a bass note's gate, of a step
const uint8_t kGAccentVel = 100;  // a key at least this hard is an accent

// The kit (objects/kit_grit, CC0): its pads' mix group and pan. The closed
// hats choke the open hat. The pads are numbered as the files, 1..16;
// the bottom row of the Launchkey's pads is 1-8, the top row 9-16, as in
// groove.
enum { GG_KICK, GG_SNARE, GG_HATS, GG_PERC, NUM_GGROUPS };
enum { GP_KICK, GP_SNARE, GP_GHOST, GP_CLAP, GP_CHAT, GP_OHAT, GP_RIM, GP_SHAKE,
       GP_BOOM, GP_SNR2, GP_CRASH, GP_BELL, GP_CHAT7, GP_BONGO, GP_TOM, GP_RIDE };
struct GPadInfo { uint8_t group; float pan; };
static const GPadInfo kGPadInfo[kGPads] = {
    {GG_KICK, 0.0f},   {GG_SNARE, 0.0f},  {GG_SNARE, 0.1f},  {GG_SNARE, -0.1f},
    {GG_HATS, 0.25f},  {GG_HATS, 0.25f},  {GG_PERC, -0.2f},  {GG_PERC, 0.35f},
    {GG_KICK, 0.0f},   {GG_SNARE, 0.05f}, {GG_HATS, -0.3f},  {GG_PERC, -0.3f},
    {GG_HATS, 0.3f},   {GG_PERC, 0.4f},   {GG_PERC, -0.35f}, {GG_HATS, -0.25f},
};
inline bool g_chokes_ohat(int pad) { return pad == GP_CHAT || pad == GP_CHAT7; }

// Drum steps in the preset table: . rest, o ghost, v soft, x hit, X accent.
inline uint8_t g_vel_of(char c) {
    switch (c) {
    case 'o': return 45;
    case 'v': return 72;
    case 'x': return 100;
    case 'X': return 124;
    default: return 0;
    }
}
// Bass steps: . rest, - tie (the note before, held), else the semitones
// above the pattern's root: the character's place in kGNoteChars (0..23).
static const char kGNoteChars[] = "0123456789abcdefghijklmn";
inline int g_semis_of(char c) {
    for (int i = 0; kGNoteChars[i]; i++)
        if (kGNoteChars[i] == c) return i;
    return -1;
}

// ---- patterns
enum { GB_ACCENT = 1, GB_SLIDE = 2 };
struct GritPattern {
    uint8_t vel[kGPads][kGSteps];    // 0 = no hit
    uint8_t note[kGSteps];           // MIDI note, 0 = rest (stored as played, before TRANSPOSE)
    uint8_t bflag[kGSteps];          // GB_ACCENT | GB_SLIDE
    uint8_t lane[kGLanes][kGSteps];  // kGNone = no value
    int16_t b10;                     // tempo, tenths of a BPM
    uint8_t swing;                   // the SWING knob, 0..127
    int8_t src;                      // the preset it was loaded from, -1 none
    void clear() {
        memset(vel, 0, sizeof vel);
        memset(note, 0, sizeof note);
        memset(bflag, 0, sizeof bflag);
        memset(lane, kGNone, sizeof lane);
    }
};

// The preset patterns, written for this patch from the genres' conventions
// (two-step, breaks chopped amen-style, rollers, half time; broken beat's
// displaced kicks and snares), not transcribed from records. The table lives
// in SRAM3 on the board, so its strings are arrays inside it (a pointer to a
// literal would leave the literal in SRAM1).
#if defined(__arm__)
#define GRIT_TAB __attribute__((section(".sram3.gritpat")))
#else
#define GRIT_TAB
#endif
const int kGRows = 6;
const int kGPatName = 16;
struct GRow { int8_t pad; char s[kGSteps + 1]; };  // pad -1: unused
struct GritPat {
    char name[kGPatName];
    uint16_t b10;
    uint8_t swing, root;
    GRow row[kGRows];
    char bass[kGSteps + 1], acc[kGSteps + 1], slide[kGSteps + 1];
};
#define GR_NONE {-1, ""}
static const GritPat kGPats[] GRIT_TAB = {
    // ---- drum and bass, jungle (pads 1-8)
    {"two step", 1740, 0, 29,
     {{GP_KICK,  "X.........x....." "X.........x....."},
      {GP_SNARE, "....X.......X..." "....X.......X..."},
      {GP_GHOST, ".......o.o......" "...o.....o.....o"},
      {GP_CHAT,  "x.v.x.v.x.v.x.v." "x.v.x.v.x.v.x.v."},
      {GP_SHAKE, ".o.o.o.o.o.o.o.o" ".o.o.o.o.o.o.o.o"}, GR_NONE},
     "0-------....0-.." "0-----....a-7-5-",
     "x...........x..." "x.........x.....",
     "................" "................"},
    {"amen chop", 1650, 0, 31,
     {{GP_KICK,  "X.x.......xx...." "X.x.......x....."},
      {GP_SNARE, "....X.......X..." "....X.......X.X."},
      {GP_GHOST, ".......o.o.....o" ".......o.o......"},
      {GP_RIDE,  "x.x.x.x.x.x.x.x." "x.x.x.x.x.x.x.x."},
      {GP_CRASH, "v..............." "................"}, GR_NONE},
     "0---------------" "3-------5---7-5-",
     "x..............." "x.......x.......",
     "................" "................"},
    {"rollers", 1740, 0, 28,
     {{GP_KICK,  "X.........X....." "X......X..X....."},
      {GP_SNARE, "....X.......X..." "....X.......X..."},
      {GP_GHOST, "..o.....o.....o." "..o.....o..o..o."},
      {GP_CHAT,  "xvvvxvvvxvvvxvvv" "xvvvxvvvxvvvxvvv"}, GR_NONE, GR_NONE},
     "0-----..0-.....7" "5-----..3-..0-..",
     "x..............." "x...............",
     "................" "................"},
    {"half time", 1720, 0, 26,
     {{GP_KICK,  "X.....x........." "X.........x....."},
      {GP_SNARE, "........X......." "........X......."},
      {GP_GHOST, "...........o...o" "...o.......o...."},
      {GP_CHAT,  "x...x...x...x..." "x...x...x.x.x..."},
      {GP_OHAT,  "..............x." "......x........."}, GR_NONE},
     "0-------------.." "0-------5---3---",
     "x..............." "x.......x...x...",
     "................" "................"},
    {"jungle bounce", 1620, 15, 33,
     {{GP_BOOM,  "X.........X....." "X.....X...X....."},
      {GP_SNARE, "....X..x....X..." "....X.......X.x."},
      {GP_GHOST, "..o.....o.o...o." "..o..o..o.....o."},
      {GP_CHAT,  "x.x.x.x.x.x.x.x." "x.x.x.x.x.x.x.x."}, GR_NONE, GR_NONE},
     "0-..0-..7-..5-3-" "0-..0-..a-..7-5-",
     "x...x...x...x..." "x...x...x...x...",
     "................" "................"},
    {"techstep", 1720, 0, 29,
     {{GP_KICK,  "X.....X...X....." "X.........X..X.."},
      {GP_SNARE, "....X.......X..." "....X.......X..."},
      {GP_CLAP,  "....v.......v..." "....v.......v..."},
      {GP_CHAT7, "xvvvxvvvxvvvxvvv" "xvvvxvvvxvvvxvvv"},
      {GP_CRASH, "X..............." "................"}, GR_NONE},
     "0-.00-.30-.00-.7" "0-.00-.30-.00-a-",
     "x...x...x...x..." "x...x...x...x...",
     ".......s........" ".......s........"},
    {"liquid", 1740, 0, 31,
     {{GP_KICK,  "X.........x....." "X.......x.x....."},
      {GP_SNARE, "....X.......X..." "....X.......X..."},
      {GP_RIM,   "..o.....o......." "..o.....o......."},
      {GP_RIDE,  "x.v.x.v.x.v.x.v." "x.v.x.v.x.v.x.v."},
      {GP_SHAKE, ".o.o.o.o.o.o.o.o" ".o.o.o.o.o.o.o.o"}, GR_NONE},
     "0-------3-------" "5-------7---5-3-",
     "x..............." "x...............",
     "...............s" "...............s"},
    {"jungle roll", 1660, 0, 28,
     {{GP_BOOM,  "X.........X....." "X.........X....."},
      {GP_KICK,  "..x............." "..x.......x....."},
      {GP_SNARE, "....X.......X..." "....X.......XxXx"},
      {GP_GHOST, ".......o.o.....o" ".......o.o......"},
      {GP_CHAT,  "x.x.x.x.x.x.x.x." "x.x.x.x.x.x....."}, GR_NONE},
     "0---------..0-3-" "5---------..3-0-",
     "x...........x..." "x...........x...",
     "................" "................"},
    // ---- broken beat (pads 9-16)
    {"broken", 1240, 35, 36,
     {{GP_KICK,  "X.....x...x....." "X..x.....x......"},
      {GP_SNARE, "....X.......X..." "....X.....X....."},
      {GP_CLAP,  "....v.......v..." "....v.....v....."},
      {GP_GHOST, ".......o.....o.." "..o.....o......o"},
      {GP_CHAT,  "xvx.xvx.xvx.xvx." "xvx.xvx.xvx.xvx."},
      {GP_OHAT,  "...x.......x...." "...x.......x...."}},
     "0-.0..7.3-.0.5.." "0-.0..7.a-.7.5.3",
     "x.....x........." "x.......x.......",
     "................" "................"},
    {"bruk", 1260, 25, 34,
     {{GP_KICK,  "X....x....x....." "X....x...x..x..."},
      {GP_SNARE, "....X.......X..." "....X.......X..."},
      {GP_RIM,   "..x.....x.x....." "..x.....x......x"},
      {GP_CHAT,  "x.x.x.x.x.x.x.x." "x.x.x.x.x.x.x.x."}, GR_NONE, GR_NONE},
     "0-.0.0..3-.5.7.." "0-.0.0..a-.7.5.3",
     "x....x.....x...." "x....x..x.......",
     "................" "................"},
    {"swing broken", 1200, 60, 33,
     {{GP_KICK,  "X.......x.x....." "X..x......x....."},
      {GP_SNARE, "....X.......X..." "....X.......X..."},
      {GP_GHOST, "..o...o.......o." "......o...o...o."},
      {GP_RIDE,  "x.xvx.xvx.xvx.xv" "x.xvx.xvx.xvx.xv"}, GR_NONE, GR_NONE},
     "0-..7-..5-..3-.." "0-..7-..a-..7-5-",
     "x...x...x...x..." "x...x...x...x...",
     "................" "................"},
    {"bounce", 1280, 20, 31,
     {{GP_KICK,  "X..x..x...x....." "X..x..x.....x..."},
      {GP_CLAP,  "....X.......X..." "....X.......X..."},
      {GP_SNR2,  "...........o...o" "...o.......o...."},
      {GP_CHAT7, "xvxvxvxvxvxvxvxv" "xvxvxvxvxvxvxvxv"}, GR_NONE, GR_NONE},
     "0-.0-.0-..3-5-.." "0-.0-.0-..7-5-3-",
     "x..x..x........." "x..x..x.........",
     "................" "................"},
    {"deep broken", 1180, 40, 29,
     {{GP_KICK,  "X.........x....." "X.....x.....x..."},
      {GP_SNARE, "....X.........X." "....X.......X..."},
      {GP_GHOST, "......o.o......." "..o.....o......o"},
      {GP_SHAKE, "o.o.o.o.o.o.o.o." "o.o.o.o.o.o.o.o."},
      {GP_OHAT,  "..x...........x." "......x.......x."}, GR_NONE},
     "0-------..3-5-7-" "a-------7-----5-",
     "x.........x....." "x.......x.......",
     "................" "................"},
    {"stutter", 1250, 30, 36,
     {{GP_KICK,  "X.x.......x.x..." "X..x....x.x....."},
      {GP_SNARE, "....X.......X..." "....X.......X..."},
      {GP_TOM,   "..............x." "..........x..xx."},
      {GP_CHAT,  "x.x.x.x.x.x.x.x." "x.x.x.x.x.x....."},
      {GP_BELL,  "......x........." "......x........."}, GR_NONE},
     "0.00..0.7.5.3..." "0.00..0.a.7.5.3.",
     "x.......x......." "x.......x.......",
     "................" "................"},
    {"dirty broken", 1220, 15, 28,
     {{GP_BOOM,  "X.....x...x....." "X.....x.......x."},
      {GP_CLAP,  "....X.......X..." "....X.......X..."},
      {GP_GHOST, "..o.....o......." "......o...o....."},
      {GP_CHAT,  "xvxvxvxvxvxvxvxv" "xvxvxvxvxvxvxvxv"},
      {GP_BONGO, "...x.......x...." ".......x.......x"}, GR_NONE},
     "0-.....0-..3-..." "0-.....0-..5-7-.",
     "x......x........" "x......x........",
     "................" "................"},
    {"electro broken", 1280, 0, 33,
     {{GP_BOOM,  "X......x..x....." "X......x.....x.."},
      {GP_SNARE, "....X.......X..." "....X.......X..."},
      {GP_CLAP,  "............v..." "............v..."},
      {GP_CHAT,  "x.x.x.x.x.x.x.x." "x.x.x.x.x.xxx.x."},
      {GP_BELL,  "..........x....." "......x.......x."}, GR_NONE},
     "0.c.0.0.7.0.a.0." "0.c.0.0.7.0.5.3.",
     "..x.....x.....x." "..x.....x.....x.",
     "................" "................"},
};
#undef GR_NONE
const int kGNumPats = sizeof(kGPats) / sizeof(kGPats[0]);

// A preset into a pattern (cold: once per pattern change).
FREAK_COLD inline void g_load(const GritPat &p, int index, GritPattern &w) {
    w.clear();
    for (int r = 0; r < kGRows; r++) {
        const GRow &row = p.row[r];
        if (row.pad < 0 || row.pad >= kGPads) continue;
        for (int s = 0; s < kGSteps && row.s[s]; s++) w.vel[row.pad][s] = g_vel_of(row.s[s]);
    }
    for (int s = 0; s < kGSteps && p.bass[s]; s++) {
        const char c = p.bass[s];
        if (c == '-') {
            if (s > 0 && w.note[s - 1]) {  // a tie: the note before, its gate held into this step
                w.note[s] = w.note[s - 1];
                w.bflag[s - 1] |= GB_SLIDE;
            }
            continue;
        }
        const int k = g_semis_of(c);
        if (k < 0) continue;
        w.note[s] = (uint8_t)(p.root + k);
        if (p.acc[s] == 'x') w.bflag[s] |= GB_ACCENT;
    }
    for (int s = 0; s < kGSteps && p.slide[s]; s++)
        if (p.slide[s] == 's' && w.note[s]) w.bflag[s] |= GB_SLIDE;
    w.b10 = (int16_t)p.b10;
    w.swing = p.swing;
    w.src = (int8_t)index;
}

// ---- the clock (colony_seq.h's CClock, see the header)
struct GClock {
    uint32_t acc;
    int b10;
    void start(int tempo10) {
        b10 = tempo10;
        acc = kGStepUnits - (uint32_t)b10;  // the first 16th on the next sample
    }
    // n samples on: the offset (0..n-1) of the sample a 16th starts on, or -1.
    // At most one per block: a 16th lasts at least 4000 samples (180 BPM).
    int advance(int n) {
        const uint32_t b = (uint32_t)b10, need = kGStepUnits - acc;  // need > 0
        const uint32_t i = (need + b - 1) / b - 1;                   // first sample reaching it
        if (i < (uint32_t)n) {
            acc = acc + (uint32_t)n * b - kGStepUnits;
            return (int)i;
        }
        acc += (uint32_t)n * b;
        return -1;
    }
};

// ---- what a block plays (the engine reads it from the bus)
struct GHit { uint8_t pad, vel, off, pad_; };
enum { GN_ON, GN_GLIDE, GN_OFF };
struct GNote { uint8_t type, note, off, accent; };
const int kGMaxHits = 24, kGMaxNotes = 8;
struct GBlock {
    GHit hit[kGMaxHits];
    int nhits;
    GNote note[kGMaxNotes];  // in order of their offsets
    int nnotes;
    uint8_t click, click_off;  // metronome: 0, 1 a beat, 2 a bar; its offset
    void clear() { nhits = nnotes = 0; click = 0; click_off = 0; }
    void drum(int pad, int vel, int off) {
        if (nhits >= kGMaxHits) return;
        GHit &h = hit[nhits++];
        h.pad = (uint8_t)pad; h.vel = (uint8_t)vel; h.off = (uint8_t)off; h.pad_ = 0;
    }
    void bass(int type, int n, int accent, int off) {
        if (nnotes >= kGMaxNotes) return;
        int j = nnotes++;
        while (j > 0 && note[j - 1].off > off) { note[j] = note[j - 1]; j--; }  // stable: equal offsets keep their order
        note[j].type = (uint8_t)type; note[j].note = (uint8_t)n; note[j].off = (uint8_t)off; note[j].accent = (uint8_t)accent;
    }
};

// ---- the sequencer
enum { GQ_DRUM, GQ_ON, GQ_GLIDE, GQ_OFF, GQ_CLICK };
struct GQ { uint32_t at; uint8_t kind, a, b, used; };
const int kGQ = 48;
const float kGRollPressure = 96.0f;  // pad pressure from which a pad rolls (of 127), as groove
// At most four pads roll at once, the hardest pressed (ties: the lower pad):
// two hands. Each roll retriggers its pad every 32nd, and a retrigger fades
// the old voice for 2 ms in a slot of its own: all 16 pads rolling put 32
// voices in one block and peaked at 116 % DSP on the board (2026-12-17),
// four rolling over the busiest pattern step (3 hits) at 83 %.
const int kGMaxRolls = 4;
enum { GR_8, GR_16, GR_32, NUM_GROLLS };

#pragma GCC push_options
#pragma GCC optimize("Os")
struct GritSeq {
    GritPattern pat, undo;
    bool undo_ok;
    GClock clock;
    bool running;
    uint32_t now;          // the sample this block starts on
    uint32_t ticks;        // 16ths since Play
    uint32_t tick_at;      // the sample the last 16th started on
    int step;              // the pattern step playing (0..31)
    uint32_t step_at;      // the sample it started on (unswung)
    bool half, half_want;  // HALF TIME, and what it becomes at the next bar line
    uint32_t half_from;    // the 16th HALF TIME began on (its steps: even 16ths after it)
    int pending;           // a preset to load at the next bar line, -1 none
    uint32_t loads;        // patterns loaded (the controller takes their tempo and swing)
    GQ q[kGQ];
    bool bass_held;        // the pattern's gate held by a slide
    int transpose;         // semitones, -5 .. +6
    bool live;             // a key is down: the pattern's bass is silent
    bool rec, click_on;
    bool fill, fill_crash;
    uint8_t fill_n;
    uint8_t skip[kGPads];  // a step + 1 that plays without this pad once (just played live), 0 none
    uint8_t motion[kGLanes];  // each lane's value now (kGNone: none yet)
    bool lane_free[kGLanes];  // a knob turned while not recording: its lane waits for the pattern's start
    int8_t lane_last[kGLanes];  // the step a lane was last written in this take, -1 none
    uint8_t lane_lastv[kGLanes];
    int rec_key;           // the key being written (MIDI), -1 none
    int rec_s0;            // its step
    uint8_t pressure[kGPads];
    int roll_rate;         // GR_8 .. GR_32
    float swing;           // 0 .. 0.5 of a step

    void init() {
        pat.clear();
        undo.clear();
        pat.b10 = undo.b10 = 1740;
        pat.swing = undo.swing = 0;
        pat.src = undo.src = -1;
        undo_ok = false;
        clock.start(1740);
        running = false;
        now = 0;
        ticks = 0;
        tick_at = step_at = 0;
        step = kGSteps - 1;
        half = half_want = false;
        half_from = 0;
        pending = -1;
        loads = 0;
        for (int i = 0; i < kGQ; i++) q[i].used = 0;
        bass_held = false;
        transpose = 0;
        live = false;
        rec = click_on = false;
        fill = fill_crash = false;
        fill_n = 0;
        for (int p = 0; p < kGPads; p++) { skip[p] = 0; pressure[p] = 0; }
        for (int l = 0; l < kGLanes; l++) { motion[l] = kGNone; lane_free[l] = false; lane_last[l] = -1; lane_lastv[l] = 0; }
        rec_key = -1;
        rec_s0 = 0;
        roll_rate = GR_16;
        swing = 0.0f;
    }

    // ---- patterns and undo
    void snapshot() { undo = pat; undo_ok = true; }
    // Undo: the pattern before the last change, and again back (a swap).
    bool do_undo() {
        if (!undo_ok) return false;
        const GritPattern t = pat;
        pat = undo;
        undo = t;
        motion_reset();
        return true;
    }
    void motion_reset() {
        for (int l = 0; l < kGLanes; l++) { motion[l] = kGNone; lane_free[l] = false; lane_last[l] = -1; }
    }
    // Load preset i now (undo keeps the pattern before).
    void load_now(int i) {
        snapshot();
        g_load(kGPats[i % kGNumPats], i % kGNumPats, pat);
        loads++;
        motion_reset();
        for (int p = 0; p < kGPads; p++) skip[p] = 0;
        rec_key = -1;
    }
    // Load preset i: at once when stopped, else at the next bar line (the
    // pattern then starts from its first step). Returns true if queued.
    bool load(int i) {
        if (!running) { load_now(i); return false; }
        pending = i % kGNumPats;
        return true;
    }
    void clear_all() { snapshot(); const int16_t b = pat.b10; const uint8_t s = pat.swing; pat.clear(); pat.b10 = b; pat.swing = s; pat.src = -1; motion_reset(); }
    void clear_pad(int p) { snapshot(); memset(pat.vel[p], 0, kGSteps); }
    void clear_bass() { snapshot(); memset(pat.note, 0, kGSteps); memset(pat.bflag, 0, kGSteps); rec_key = -1; }
    void clear_lane(int l) { snapshot(); memset(pat.lane[l], kGNone, kGSteps); motion[l] = kGNone; lane_last[l] = -1; }
    bool lane_used(int l) const {
        for (int s = 0; s < kGSteps; s++)
            if (pat.lane[l][s] != kGNone) return true;
        return false;
    }

    // ---- transport
    void start(int b10) {
        running = true;
        clock.start(b10);
        ticks = 0;
        step = kGSteps - 1;  // the first 16th starts step 0
        tick_at = step_at = now;
        half = half_want;
        half_from = 0;
        bass_held = false;
        for (int p = 0; p < kGPads; p++) skip[p] = 0;
        for (int l = 0; l < kGLanes; l++) { lane_free[l] = false; lane_last[l] = -1; }
    }
    // Stop: the queue is dropped, but a bass note in it may be sounding: the
    // caller sends the voice a note-off (see stop_off).
    void stop() {
        running = false;
        if (pending >= 0) { load_now(pending); pending = -1; }
        for (int i = 0; i < kGQ; i++) q[i].used = 0;
        bass_held = false;
        fill_crash = false;
        rec_key = -1;
    }

    // ---- the queue
    void queue(uint32_t at, int kind, int a, int b) {
        for (int i = 0; i < kGQ; i++)
            if (!q[i].used) {
                GQ &e = q[i];
                e.at = at; e.kind = (uint8_t)kind; e.a = (uint8_t)a; e.b = (uint8_t)b; e.used = 1;
                return;
            }
    }
    void unqueue_bass() {
        for (int i = 0; i < kGQ; i++)
            if (q[i].used && (q[i].kind == GQ_ON || q[i].kind == GQ_GLIDE || q[i].kind == GQ_OFF)) q[i].used = 0;
        bass_held = false;
    }
    // A live hit of pad p: a queued hit of it within half a step from now
    // would double it (recording writes the live one instead).
    void unqueue_drum_near(int p) {
        const uint32_t h = (uint32_t)(0.5f * step_len());
        for (int i = 0; i < kGQ; i++)
            if (q[i].used && q[i].kind == GQ_DRUM && q[i].a == p && q[i].at - now <= h) q[i].used = 0;
    }

    float tick_len() const { return (float)kGStepUnits / (float)clock.b10; }  // samples per 16th
    float step_len() const { return half ? 2.0f * tick_len() : tick_len(); }
    uint32_t swing_delay(int s) const { return (s & 1) ? (uint32_t)(swing * step_len()) : 0u; }

    // The step nearest to now on the swung grid, and whether it is the
    // coming one (not yet started).
    int nearest(bool &coming) const {
        const float L = step_len();
        const float t0 = (float)(int32_t)(now - step_at);      // since this step's unswung start
        const float d0 = t0 - (float)swing_delay(step);         // from its swung time
        const int nx = (step + 1) % kGSteps;
        const float d1 = (L + (float)swing_delay(nx)) - t0;     // to the next one's
        const float a0 = d0 < 0.0f ? -d0 : d0;
        coming = d1 < a0;
        return coming ? nx : step;
    }

    // ---- recording
    void rec_drum(int p, int v) {
        bool coming;
        const int s = nearest(coming);
        pat.vel[p][s] = (uint8_t)v;
        if (coming) skip[p] = (uint8_t)(s + 1);
        else unqueue_drum_near(p);
    }
    // Key n down while recording; legato: another recorded key is still held.
    void rec_key_on(int n, int v, bool legato) {
        bool coming;
        const int s = nearest(coming);
        if (legato && rec_key >= 0) close_span(s, true);
        const int stored = n - transpose;
        pat.note[s] = (uint8_t)(stored < 1 ? 1 : (stored > 127 ? 127 : stored));
        pat.bflag[s] = v >= kGAccentVel ? GB_ACCENT : 0;
        rec_key = n;
        rec_s0 = s;
    }
    void rec_key_off(int n) {
        if (n != rec_key) return;
        bool coming;
        const int s = nearest(coming);
        close_span(s, false);
        rec_key = -1;
    }
    // The recorded key's note from rec_s0 up to the step before s1: ties,
    // the last one sliding into s1 if into_next.
    void close_span(int s1, bool into_next) {
        const int len = (s1 - rec_s0 + kGSteps) % kGSteps;  // steps covered
        const uint8_t n = pat.note[rec_s0];
        if (len == 0) return;  // released on the step it was written: a plain note
        for (int i = 0; i < len; i++) {
            const int s = (rec_s0 + i) % kGSteps;
            pat.note[s] = n;
            if (i > 0) pat.bflag[s] &= (uint8_t)~GB_ACCENT;
            const bool slide = i < len - 1 || into_next;
            if (slide) pat.bflag[s] |= GB_SLIDE;
            else pat.bflag[s] &= (uint8_t)~GB_SLIDE;
        }
    }
    // A knob of lane l turned to v.
    void knob_moved(int l, uint8_t v) {
        if (!(rec && running)) {  // the knob takes over until the pattern starts again
            if (lane_used(l)) lane_free[l] = true;
            return;
        }
        const int s = step;
        if (lane_last[l] >= 0) {
            const int gap = (s - lane_last[l] + kGSteps) % kGSteps;
            if (gap > 1 && gap <= 8)  // fill the steps skipped since the last write
                for (int i = 1; i < gap; i++)
                    pat.lane[l][(lane_last[l] + i) % kGSteps] =
                        (uint8_t)(lane_lastv[l] + ((int)v - (int)lane_lastv[l]) * i / gap);
        }
        pat.lane[l][s] = v;
        motion[l] = v;
        lane_free[l] = false;
        lane_last[l] = (int8_t)s;
        lane_lastv[l] = v;
    }
    // The value lane l plays now, or kGNone (then the knob's).
    uint8_t lane_value(int l) const { return lane_free[l] ? kGNone : motion[l]; }

    // ---- the steps
    void on_tick(int off) {
        const uint32_t at0 = now + (uint32_t)off;
        tick_at = at0;
        const uint32_t k = ticks++;
        // rolls: the pads pressed hard, on the 16th grid (1/8: even 16ths;
        // 1/32: also half a 16th later)
        const uint32_t L16 = (uint32_t)tick_len();
        for (int p = 0; p < kGPads; p++) {
            if (pressure[p] < kGRollPressure) continue;
            if (roll_rate == GR_8 && (k & 1)) continue;
            int ahead = 0;  // rolling pads ranked before p
            for (int q = 0; q < kGPads; q++)
                if (q != p && pressure[q] >= kGRollPressure && (pressure[q] > pressure[p] || (pressure[q] == pressure[p] && q < p))) ahead++;
            if (ahead >= kGMaxRolls) continue;
            queue(at0, GQ_DRUM, p, pressure[p]);
            if (roll_rate == GR_32) queue(at0 + L16 / 2, GQ_DRUM, p, pressure[p] * 3 / 4);
            if (rec) rec_drum(p, pressure[p]);
        }
        const bool adv = !half || ((k - half_from) & 1) == 0;
        if (adv) {
            step = (step + 1) % kGSteps;
            if (step % kGBar == 0) {  // a bar line: what waited for it
                if (fill) { fill = false; fill_crash = true; }  // FILL ends: a crash on this step
                if (half != half_want) { half = half_want; half_from = k; }
                if (pending >= 0) { load_now(pending); pending = -1; step = 0; }
            }
            step_at = at0;
            on_step(step, at0);
        }
        if (click_on && (k & 3) == 0) queue(at0, GQ_CLICK, step % kGBar == 0 && adv ? 2 : 1, 0);
    }
    void on_step(int s, uint32_t at0) {
        if (s == 0)
            for (int l = 0; l < kGLanes; l++) lane_free[l] = false;  // the lanes play again
        const uint32_t at = at0 + swing_delay(s);
        for (int p = 0; p < kGPads; p++) {
            const uint8_t v = pat.vel[p][s];
            if (skip[p] == s + 1) { skip[p] = 0; continue; }
            if (v) queue(at, GQ_DRUM, p, v);
        }
        // the fill (Capture MIDI held): the snare on every step, rising, the
        // low tom on the third step of each beat; a crash on the bar after.
        if (fill) {
            const int v = 40 + 6 * fill_n;
            queue(at, GQ_DRUM, GP_SNARE, v > 127 ? 127 : v);
            if ((s & 3) == 2) queue(at, GQ_DRUM, GP_TOM, 90);
            if (fill_n < 255) fill_n++;
        } else if (fill_crash && s % kGBar == 0) {
            queue(at, GQ_DRUM, GP_CRASH, 110);
            fill_crash = false;
        }
        // the bass line
        if (!live) {
            const uint8_t n0 = pat.note[s];
            const uint8_t f = pat.bflag[s];
            if (n0) {
                int n = (int)n0 + transpose;
                n = n < 12 ? 12 : (n > 108 ? 108 : n);
                queue(at, bass_held ? GQ_GLIDE : GQ_ON, n, (f & GB_ACCENT) ? 1 : 0);
                if (f & GB_SLIDE) bass_held = true;
                else {
                    queue(at + (uint32_t)(kGGate * step_len()), GQ_OFF, 0, 0);
                    bass_held = false;
                }
            } else if (bass_held) {
                queue(at, GQ_OFF, 0, 0);
                bass_held = false;
            }
        }
        for (int l = 0; l < kGLanes; l++)
            if (pat.lane[l][s] != kGNone) motion[l] = pat.lane[l][s];
    }

    // Once per block, before the live MIDI: the clock, the steps and the
    // queued events that fall in this block.
    void tick(GBlock &out, int b10) {
        if (running) {
            clock.b10 = b10;
            const int off = clock.advance(kBlock);
            if (off >= 0) on_tick(off);
        }
        for (int i = 0; i < kGQ; i++) {
            GQ &e = q[i];
            if (!e.used) continue;
            const int32_t d = (int32_t)(e.at - now);
            if (d >= kBlock) continue;
            e.used = 0;
            const int off = d < 0 ? 0 : d;
            switch (e.kind) {
            case GQ_DRUM: out.drum(e.a, e.b, off); break;
            case GQ_ON: out.bass(GN_ON, e.a, e.b, off); break;
            case GQ_GLIDE: out.bass(GN_GLIDE, e.a, e.b, off); break;
            case GQ_OFF: out.bass(GN_OFF, 0, 0, off); break;
            case GQ_CLICK: out.click = e.a; out.click_off = (uint8_t)off; break;
            }
        }
    }
    // The block is over.
    void advance() { now += kBlock; }
};
#pragma GCC pop_options

}  // namespace freak

#endif
