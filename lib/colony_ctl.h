// colony_ctl.h: maps a Launchkey 49 MK3 (standalone mode) onto the "colony"
// groovebox: eight synthesized tracks (lib/colony_voice.h) played by a
// living pattern (lib/colony_seq.h). This file is the single source of truth
// for docs/colony_cheatsheet.tex.
//
// What plays. At every step s of the bar, track t plays if it is not muted
// and
//   - its anchor plays at s (a Euclidean pattern: ANCHOR page knob t sets the
//     hits 0..16, the preset the rotation): accent, 1.0 on the beats, 0.85
//     between; or
//   - its row of the grid is alive at s and a draw passes its LIFE (LIFE
//     page knob t: 0 = the automaton is silent on that track, 1 = every live
//     cell plays; the mod wheel raises every LIFE towards 1): velocity 0.85
//     for a cell born in the last generation, 0.6 for an older one; or
//   - its bottom pad is pressed hard (pressure above 0.35): a roll, every
//     step, velocity by pressure.
// One draw per track per step always, in a fixed order, so muting a track
// or moving a knob never shifts another track's draws.
// The grid steps one generation at the start of every 1, 2, 4 or 8 bars
// (GROOVE knob 8), not on the first bar after Play; Quantise freezes it
// (latched). Odd steps are late by SWING x one step (0 .. 1/2; 1/3 is the
// triplet feel), exact to the sample.
// The bass (track 8) plays the notes of the last key gesture (every key
// pressed from the first one down until all are up), one per bass hit,
// upwards and round (an arpeggio; one key = that note), for 0.7 of a step;
// pitch bend +-2 semitones. Power-on and presets: the preset's notes.
//
// Layout. The common ground of every patch (lib/launchkey_ctl.h) where a
// groovebox has the control, and Nuno's rule (2026-12-05: a switch sits
// under the slider it modifies), as groove:
// Knobs, TONE page (pot mode 1): a tone macro per track (KICK deep/long ..
//   higher/short, SNARE body and snap, CLAP length, HAT and OPEN HAT
//   brightness and length, PERC pitch, METAL pitch, BASS cutoff).
// Knobs, LIFE page (pot mode 2): LIFE per track.
// Knobs, GROOVE page (pot mode 3, as groove's): TEMPO (40 .. 180 BPM),
//   DELAY TIME (1, 2, 3, 4, 6, 8, 12 or 16 steps, at most 1.55 s), DELAY FB,
//   DELAY MIX (0 = off), REVERB,
//   REVERB TIME, SWING, GENERATION (every 1, 2, 4, 8 bars).
// Knobs, ANCHOR page (pot mode 4 = Shift + top pad 8, CC 81-88, as groove's
//   BEAT and duo's MOD): the anchor hits per track, 0..16.
// Faders 1-8: the tracks' levels; fader 9: volume. Fader buttons 1-8 mute
//   the track above (each press acts), 9 next preset.
// Track < >: the RULE (LIFE, HIGHLIFE, SEEDS, DAY & NIGHT, MOVE, 34 LIFE,
//   SPARSE, PULSE). Capture MIDI: dice (a new random grid, about a quarter
//   alive). Quantise: FREEZE the automaton (latched). Click: tap the tempo.
//   Undo: back to the preset (grid, knobs, faders, mutes). Play: start /
//   pause. Stop: stop and back to the bar's first step.
// Top pads (Drum mode): presets 1-8; a preset starts the music if it is
//   stopped. Bottom pads: a strike drops a glider into that track's row
//   (centred on the coming step); pressing harder rolls the track.
// The PATCH pad mode's bottom row (ch 14) loads patches 9-16 (the patch
// switcher): this controller leaves ch 14 alone. Knobs and faders pick up
// (Launchkey::follow) after a preset or a page change.
//
// Timing. tick() runs once per 16-sample block before the voices: it moves
// the clock (CClock, exact to the sample), decides the step's hits, queues
// the swung ones with their absolute sample time and publishes the block's
// hits with their offsets (0..15) on colony's bus.
//
// MIDI arrives in another thread: midi() only queues it (one producer),
// tick() handles it in the DSP thread (one consumer), as dream_ctl.h.
// Header-only, C++11, no allocation; every type is a POD.
#ifndef COLONY_CTL_H
#define COLONY_CTL_H

#include <stdint.h>

#include "launchkey_ctl.h"
#include "colony_voice.h"

namespace freak {

enum { CPAGE_TONE, CPAGE_LIFE, CPAGE_GROOVE, CPAGE_ANCHOR, NUM_CPAGES };
enum { CG_TEMPO, CG_DTIME, CG_DFB, CG_DMIX, CG_REV, CG_RTIME, CG_SWING, CG_GENS };
const int kCFaderVol = 8;
const int kCButtonPreset = 8;
const uint8_t kCPot4CC = 81;  // pot mode 4: CC 81-88
static const char *const kCPageNames[NUM_CPAGES] = {"TONE", "LIFE", "GROOVE", "ANCHOR"};
enum { CEV_PAGE, CEV_PRESET, CEV_RESET, CEV_DICE, CEV_RULE, CEV_MUTE, CEV_RUN, CEV_STOP, CEV_FREEZE, CEV_TAP,
       CEV_SEED, CEV_RESEED, CEV_BASS, CEV_PICKED, CEV_UNMAPPED };
const uint8_t kCPickedFader = 4;  // CEV_PICKED a: page 0..3 for knobs, 4 for faders
static const uint8_t kCDelaySteps[8] = {1, 2, 3, 4, 6, 8, 12, 16};  // the delay in steps (16ths)
static const uint8_t kCGens[4] = {1, 2, 4, 8};

inline float c_unit(uint8_t v) { return (float)v * (1.0f / 127.0f); }
inline float c_sq(uint8_t v) { const float u = c_unit(v); return u * u; }
inline int c_tempo10(uint8_t v) { return kCB10Min + ((int)v * (kCB10Max - kCB10Min) + 63) / 127; }
inline int c_hits(uint8_t v) { return ((int)v * 16 + 63) / 127; }  // 0 .. 16
inline int c_gens(uint8_t v) { return kCGens[v >> 5]; }
inline float c_swing(uint8_t v) { return 0.5f * c_unit(v); }

// Presets: rule, the starting grid (row t = track t, bit j = step j), the
// anchors' rotations, the four knob pages, faders 1-8, the mutes, the bass
// notes (0 = none), the seed of the draws. Chosen from the parameter
// meanings, not tuned by ear.
struct ColonyPreset {
    const char *name;
    uint8_t rule;
    uint16_t grid[kCTracks];
    uint8_t rot[kCTracks];
    uint8_t knob[NUM_CPAGES][8];
    uint8_t fader[8];
    uint8_t mutes;   // bit t: track t muted
    uint8_t bass[4];
    uint32_t seed;
};
// knob[TONE]:   kick, snare, clap, hat, open hat, perc, metal, bass
// knob[LIFE]:   the same tracks
// knob[GROOVE]: tempo, delay time, fb, mix, reverb, reverb time, swing, generation
// knob[ANCHOR]: hits per track (127 = 16)
// A glider is 0x0002, 0x0004, 0x0007 on three rows; a blinker 0x0007 on one.
static const ColonyPreset kCPresets[] = {
    // 1: four on the floor, a glider and a blinker in the hats and perc
    {"first colony", 0,
     {0x0000, 0x0000, 0x0000, 0x0002, 0x0004, 0x0007, 0x0000, 0x0700},
     {0, 4, 0, 2, 0, 3, 0, 0},
     {{40, 50, 60, 70, 60, 60, 60, 50}, {20, 30, 60, 90, 60, 80, 50, 60},
      {69, 40, 40, 30, 50, 60, 15, 32}, {32, 16, 0, 64, 0, 24, 0, 40}},
     {110, 95, 80, 85, 75, 85, 70, 100}, 0x00, {36, 43, 0, 0}, 0xC0101001u},
    // 2: HIGHLIFE, broken: off-beat kick, swing, open hats
    {"highlife", 1,
     {0x1010, 0x0000, 0x0220, 0x0007, 0x0000, 0x0000, 0x0700, 0x0000},
     {0, 4, 6, 0, 2, 5, 0, 3},
     {{50, 60, 50, 80, 50, 70, 80, 60}, {50, 40, 80, 70, 90, 70, 60, 80},
      {75, 60, 50, 35, 50, 60, 60, 32}, {24, 16, 8, 48, 8, 16, 0, 24}},
     {105, 90, 85, 80, 80, 80, 75, 95}, 0x00, {38, 45, 50, 0}, 0x41641001u},
    // 3: SEEDS, slow and sparse: everything lives a generation
    {"seeds", 2,
     {0x0000, 0x0000, 0x0000, 0x0000, 0x0060, 0x0000, 0x0006, 0x0000},
     {0, 4, 0, 0, 0, 7, 3, 0},
     {{30, 40, 40, 60, 80, 40, 30, 40}, {10, 30, 40, 60, 70, 70, 70, 60},
      {41, 70, 60, 50, 70, 70, 20, 16}, {16, 8, 0, 32, 0, 0, 0, 16}},
     {115, 90, 70, 75, 85, 85, 80, 100}, 0x00, {33, 40, 45, 0}, 0x5EED5001u},
    // 4: DAY & NIGHT, dense and driving
    {"day and night", 3,
     {0x00F0, 0x0000, 0x0000, 0x0F00, 0x0000, 0x0066, 0x0000, 0x000F},
     {0, 4, 0, 1, 2, 3, 0, 0},
     {{60, 70, 60, 90, 40, 60, 60, 70}, {30, 40, 40, 60, 40, 60, 40, 50},
      {89, 50, 40, 30, 40, 50, 10, 32}, {32, 16, 16, 127, 0, 24, 8, 48}},
     {110, 90, 75, 70, 70, 80, 70, 100}, 0x00, {41, 41, 48, 0}, 0xDA7A1001u},
    // 5: MOVE, laid back, long swing
    {"slow moss", 4,
     {0x0000, 0x0000, 0x0000, 0x0007, 0x0000, 0x0102, 0x0201, 0x0000},
     {0, 4, 0, 0, 2, 5, 9, 0},
     {{20, 40, 70, 50, 70, 30, 50, 30}, {20, 30, 50, 80, 70, 80, 80, 70},
      {37, 80, 60, 40, 80, 80, 60, 64}, {16, 8, 0, 32, 8, 8, 0, 24}},
     {115, 85, 75, 80, 80, 85, 75, 100}, 0x00, {31, 38, 43, 0}, 0x51040501u},
    // 6: 34 LIFE, fast and clipped
    {"thirty four", 5,
     {0x0003, 0x0000, 0x3000, 0x0000, 0x00C0, 0x0003, 0x0000, 0x0C00},
     {0, 4, 4, 0, 2, 6, 0, 0},
     {{80, 80, 30, 100, 30, 80, 90, 80}, {30, 50, 60, 80, 40, 70, 60, 70},
      {108, 30, 40, 25, 40, 50, 20, 64}, {32, 24, 8, 64, 8, 32, 8, 40}},
     {105, 90, 80, 75, 70, 80, 70, 95}, 0x00, {40, 40, 47, 52}, 0x34343401u},
    // 7: SPARSE, minimal: kick, hats, a flickering metal line
    {"sparse light", 6,
     {0x0000, 0x0000, 0x0000, 0x0006, 0x0000, 0x0000, 0x0007, 0x0000},
     {0, 4, 0, 2, 0, 0, 1, 0},
     {{30, 60, 60, 60, 60, 60, 40, 30}, {0, 30, 30, 70, 50, 60, 90, 60},
      {58, 50, 50, 40, 70, 70, 30, 48}, {32, 0, 0, 32, 0, 0, 0, 24}},
     {115, 85, 75, 85, 75, 80, 80, 95}, 0x00, {35, 0, 0, 0}, 0x5A45E701u},
    // 8: PULSE, waves of perc and metal over a half-time kick
    {"pulse colony", 7,
     {0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0F00, 0x00F0, 0x0000},
     {0, 8, 0, 0, 2, 0, 0, 0},
     {{50, 50, 50, 70, 50, 50, 70, 50}, {20, 40, 40, 60, 40, 90, 90, 60},
      {50, 80, 50, 40, 60, 60, 40, 32}, {16, 8, 0, 48, 0, 16, 0, 32}},
     {110, 90, 75, 80, 75, 85, 75, 95}, 0x00, {34, 41, 46, 0}, 0x9015E801u},
};
const int kNumCPresets = sizeof(kCPresets) / sizeof(kCPresets[0]);
const uint8_t kCVolumeInit = 100;

struct CEvent { uint8_t type, a, b, c; };
struct CMidi { uint8_t s, d1, d2, pad_; };
struct CPending { uint32_t at; float vel; int32_t gate; uint8_t track, note, used, pad_; };
const int kCRing = 64;
const int kCEvents = 8;
const int kCPending = 16;
const int kCBassMax = 8;

#pragma GCC push_options
#pragma GCC optimize("Os")
struct ColonyCtl {
    CMidi ring[kCRing];
    volatile uint8_t rhead, rtail;
    uint8_t knob[NUM_CPAGES][8];
    bool picked[NUM_CPAGES][8];
    int16_t anchor_phys[NUM_CPAGES][8];
    uint8_t anchor_val[NUM_CPAGES][8];
    uint8_t phys[8];
    bool phys_known[8];
    uint8_t fader[9];
    bool fpicked[9];
    int16_t fanchor_phys[9];
    uint8_t fanchor_val[9];
    uint8_t fphys[9];
    bool fphys_known[9];
    int page, preset, rule;
    bool mute[kCTracks], running, freeze;
    uint8_t rot[kCTracks];
    float fill[kCTracks];
    float bend, modwheel;
    // the sequencer
    CGrid grid;
    CClock clock;
    CSplit draws;
    uint32_t now;            // sample index of this block's start
    uint32_t steps;          // steps since Play (step in bar = steps % 16)
    uint32_t bars;
    int tap_b10;             // tapped tempo, 0 = the knob's
    uint32_t last_tap;
    CPending pend[kCPending];
    // the bass notes
    uint8_t bass_notes[kCBassMax], gesture[kCBassMax];
    int bass_n, gesture_n, arp, down_count;
    uint8_t down[128];
    uint32_t ticks, dice_count;
    CEvent events[kCEvents];
    uint8_t ev_head, ev_count;
    uint32_t unmapped_seen[16][4];
    uint32_t seed0;          // the preset's seed (grid, draws), or a saved preset's
    PsGesture psg;           // Device Lock / Select + a preset pad (preset_store.h)

    void push_event(uint8_t type, uint8_t a, uint8_t b = 0, uint8_t c = 0) {
        if (ev_count == kCEvents) return;
        CEvent &e = events[(ev_head + ev_count) % kCEvents];
        e.type = type; e.a = a; e.b = b; e.c = c;
        ev_count++;
    }
    bool pop_event(CEvent &e) {
        if (ev_count == 0) return false;
        e = events[ev_head];
        ev_head = (uint8_t)((ev_head + 1) % kCEvents);
        ev_count--;
        return true;
    }

    // ---- presets and pickup
    void load(const ColonyPreset &p) {
        for (int g = 0; g < NUM_CPAGES; g++)
            for (int k = 0; k < 8; k++) knob[g][k] = p.knob[g][k];
        for (int f = 0; f < 8; f++) fader[f] = p.fader[f];
        rule = p.rule % kCNumRules;
        for (int t = 0; t < kCTracks; t++) {
            rot[t] = p.rot[t] & 15;
            mute[t] = (p.mutes >> t) & 1;
            fill[t] = 0.0f;
        }
        bass_n = 0;
        for (int i = 0; i < 4; i++)
            if (p.bass[i]) bass_notes[bass_n++] = p.bass[i];
        if (bass_n == 0) bass_notes[bass_n++] = 36;
        arp = 0;
        tap_b10 = 0;
        freeze = false;
        grid.init(p.seed);
        for (int r = 0; r < kCTracks; r++) grid.g[r] = grid.born[r] = p.grid[r];
        if (grid.population() == 0) grid.reseed();
        draws.seed(p.seed ^ 0xA5A5A5A5u);
        seed0 = p.seed;
    }
    void reanchor_knobs(int g) {
        for (int k = 0; k < 8; k++) {
            const int d = (int)phys[k] - (int)knob[g][k];
            picked[g][k] = phys_known[k] && d >= -2 && d <= 2;
            anchor_phys[g][k] = phys_known[k] ? phys[k] : -1;
            anchor_val[g][k] = knob[g][k];
        }
    }
    void reanchor_faders() {
        for (int f = 0; f < 8; f++) {
            const int d = (int)fphys[f] - (int)fader[f];
            fpicked[f] = fphys_known[f] && d >= -2 && d <= 2;
            fanchor_phys[f] = fphys_known[f] ? fphys[f] : -1;
            fanchor_val[f] = fader[f];
        }
    }
    // The seed now: the preset's, or after DICE the dice's.
    uint32_t cur_seed() const { return seed0 ^ (dice_count * 0x9E3779B9u); }
    // Saved presets (preset_store.h): what load() sets, as the panel has it:
    // the grid as it lives at the save (its cells and which were just born),
    // which a recall starts from, with the seed now (the guard's gliders and
    // the LIFE draws, so a recall plays the same from its start every
    // time); the bass notes the keys left. Not saved: the volume (as in a
    // preset), FREEZE, a tapped tempo, the rolls, where the arpeggio is.
    // Tags: 1-4 knob pages, 5 faders 1-8, 6 rule, 7 rotations (8 x 0..15),
    // 8 mutes (bit t), 9 bass (count 1..8, then 8 notes), 10 grid (8 x u16),
    // 11 born (8 x u16), 12 seed (u32).
    PS_COLD(colony_save) void save_fields(PsWriter &w) const {
        for (int g = 0; g < NUM_CPAGES; g++) w.raw((uint8_t)(1 + g), knob[g], 8);
        w.raw(5, fader, 8);
        w.u8(6, rule);
        w.raw(7, rot, kCTracks);
        int m = 0;
        for (int t = 0; t < kCTracks; t++) m |= (mute[t] ? 1 : 0) << t;
        w.u8(8, m);
        uint8_t b[2 * kCTracks];
        const int n = bass_n < 1 ? 1 : (bass_n > kCBassMax ? kCBassMax : bass_n);
        b[0] = (uint8_t)n;
        for (int i = 0; i < kCBassMax; i++) b[1 + i] = i < n ? bass_notes[i] : 0;
        w.raw(9, b, 1 + kCBassMax);
        for (int r = 0; r < kCTracks; r++) ps_put16(b + 2 * r, grid.g[r]);
        w.raw(10, b, 2 * kCTracks);
        for (int r = 0; r < kCTracks; r++) ps_put16(b + 2 * r, grid.born[r]);
        w.raw(11, b, 2 * kCTracks);
        ps_put32(b, cur_seed());
        w.raw(12, b, 4);
    }
    PS_COLD(colony_recall) void recall_fields(const PsReader &r) {
        for (int g = 0; g < NUM_CPAGES; g++) r.bytes((uint8_t)(1 + g), knob[g], 8, 128);
        r.bytes(5, fader, 8, 128);
        r.u8(6, rule, kCNumRules);
        r.bytes(7, rot, kCTracks, 16);
        uint8_t m;
        if (r.u8(8, m, 256))
            for (int t = 0; t < kCTracks; t++) mute[t] = (m >> t) & 1;
        uint8_t b[2 * kCTracks];
        if (r.raw(9, b, 1 + kCBassMax) && b[0] >= 1 && b[0] <= kCBassMax) {
            bool ok = true;
            for (int i = 0; i < b[0]; i++) ok = ok && b[1 + i] < 128;
            if (ok) {
                bass_n = b[0];
                for (int i = 0; i < bass_n; i++) bass_notes[i] = b[1 + i];
                arp = 0;
            }
        }
        // the grid and the seed: as load() sets them, from the saved values
        // (each missing one keeps the built-in's)
        uint16_t gg[kCTracks], bb[kCTracks];
        uint32_t s = seed0;
        for (int t = 0; t < kCTracks; t++) { gg[t] = grid.g[t]; bb[t] = grid.born[t]; }
        bool any = false;
        if (r.raw(10, b, 2 * kCTracks)) { any = true; for (int t = 0; t < kCTracks; t++) gg[t] = (uint16_t)ps_get16(b + 2 * t); }
        if (r.raw(11, b, 2 * kCTracks)) { any = true; for (int t = 0; t < kCTracks; t++) bb[t] = (uint16_t)ps_get16(b + 2 * t); }
        if (r.raw(12, b, 4)) { any = true; s = ps_get32(b); }
        if (!any) return;
        seed0 = s;
        grid.init(s);
        for (int t = 0; t < kCTracks; t++) { grid.g[t] = gg[t]; grid.born[t] = (uint16_t)(bb[t] & gg[t]); }
        if (grid.population() == 0) grid.reseed();
        draws.seed(s ^ 0xA5A5A5A5u);
    }
    PS_COLD(colony_recall_saved) void recall_saved(int i) {
        if (ps_saved(i)) recall_fields(ps_reader(i));
    }
    // A preset pad: recall (and start the music if it is stopped), or with
    // Device Lock held save the panel there, with Device Select give the
    // slot its built-in back.
    PS_COLD(colony_preset_pad) void preset_pad(int i) {
        const int g = psg.take(ticks);
        if (g == PSG_SAVE) {
            if (ps_save(*this, i)) preset = i;
            return;
        }
        if (g == PSG_RESTORE) ps_clear(i);
        apply_preset(i);
        if (!running) { steps = 0; bars = 0; start(); }
    }
    void apply_preset(int i) {
        preset = i;
        load(kCPresets[i]);
        recall_saved(i);
        for (int g = 0; g < NUM_CPAGES; g++) reanchor_knobs(g);
        reanchor_faders();
        dice_count = 0;
        push_event(CEV_PRESET, (uint8_t)i);
    }
    void dice() {
        dice_count++;
        grid.rng.seed(cur_seed());
        grid.randomize(0.25f);
        push_event(CEV_DICE, (uint8_t)dice_count);
    }

    void init() {
        rhead = rtail = 0;
        for (int k = 0; k < 8; k++) { phys[k] = 0; phys_known[k] = false; }
        for (int f = 0; f < 9; f++) {
            fphys[f] = 0;
            fphys_known[f] = false;
            fpicked[f] = true;
            fanchor_phys[f] = -1;
        }
        page = CPAGE_TONE;
        running = false;
        bend = modwheel = 0.0f;
        now = 0;
        steps = bars = 0;
        last_tap = 0;
        for (int i = 0; i < kCPending; i++) pend[i].used = 0;
        gesture_n = down_count = 0;
        for (int n = 0; n < 128; n++) down[n] = 0;
        ticks = dice_count = 0;
        ev_head = ev_count = 0;
        for (int c = 0; c < 16; c++)
            for (int w = 0; w < 4; w++) unmapped_seen[c][w] = 0;
        fader[kCFaderVol] = kCVolumeInit;
        psg.init();
        apply_preset(0);  // a saved preset 1 if there is one
        ev_head = ev_count = 0;  // no log line for the power-on preset
        for (int g = 0; g < NUM_CPAGES; g++)
            for (int k = 0; k < 8; k++) {
                picked[g][k] = (g == CPAGE_TONE);  // power-on page: knobs jump
                anchor_phys[g][k] = -1;
                anchor_val[g][k] = knob[g][k];
            }
        for (int f = 0; f < 9; f++) { fpicked[f] = true; fanchor_val[f] = fader[f]; }
        cbus().nhits = 0;
        publish();
    }

    // ---- MIDI in: queued here, handled in tick()
    void midi(uint8_t s, uint8_t d1, uint8_t d2) {
        const uint8_t next = (uint8_t)((rtail + 1) % kCRing);
        if (next == rhead) return;  // full: drop
        ring[rtail].s = s; ring[rtail].d1 = d1; ring[rtail].d2 = d2;
        __asm__ volatile("" ::: "memory");
        rtail = next;
    }

    // ---- transport
    int tempo10() const { return tap_b10 > 0 ? tap_b10 : c_tempo10(knob[CPAGE_GROOVE][CG_TEMPO]); }
    void start() {
        running = true;
        clock.start(tempo10());
        push_event(CEV_RUN, 1);
    }
    void pause() { running = false; push_event(CEV_RUN, 0); }
    void stop() {
        running = false;
        steps = 0;
        bars = 0;
        for (int i = 0; i < kCPending; i++) pend[i].used = 0;
        push_event(CEV_STOP, 0);
    }

    // ---- keys: the bass notes
    void key_on(int n) {
        if (!down[n]) {
            if (down_count == 0) gesture_n = 0;  // a new gesture
            down_count++;
        }
        down[n] = 1;
        bool have = false;
        for (int i = 0; i < gesture_n; i++) have = have || gesture[i] == n;
        if (!have && gesture_n < kCBassMax) {
            int i = gesture_n++;  // insert sorted (upwards)
            while (i > 0 && gesture[i - 1] > n) { gesture[i] = gesture[i - 1]; i--; }
            gesture[i] = (uint8_t)n;
        }
        for (int i = 0; i < gesture_n; i++) bass_notes[i] = gesture[i];
        bass_n = gesture_n;
        if (arp >= bass_n) arp = 0;
        push_event(CEV_BASS, (uint8_t)bass_n, bass_notes[0]);
    }
    void key_off(int n) {
        if (!down[n]) return;
        down[n] = 0;
        if (down_count > 0) down_count--;
    }

    // ---- controls
    void set_page(int p, uint8_t src) {
        if (p != page) push_event(CEV_PAGE, (uint8_t)p, src);
        page = p;
        reanchor_knobs(p);
    }
    void on_knob(int k, uint8_t v) {
        const int p = page;
        if (Launchkey::follow(knob[p][k], picked[p][k], anchor_phys[p][k], anchor_val[p][k], v))
            push_event(CEV_PICKED, (uint8_t)p, (uint8_t)k, knob[p][k]);
        phys[k] = v;
        phys_known[k] = true;
        if (p == CPAGE_GROOVE && k == CG_TEMPO) tap_b10 = 0;
    }
    void on_pot(int pg, int k, uint8_t v, uint8_t cc) {
        if (pg != page) set_page(pg, cc);
        on_knob(k, v);
    }
    void on_fader(int f, uint8_t v) {
        if (Launchkey::follow(fader[f], fpicked[f], fanchor_phys[f], fanchor_val[f], v))
            push_event(CEV_PICKED, kCPickedFader, (uint8_t)f, fader[f]);
        fphys[f] = v;
        fphys_known[f] = true;
    }
    void on_button(int b) {  // fader buttons, on every message (each press)
        if (b < kCTracks) {
            mute[b] = !mute[b];
            push_event(CEV_MUTE, (uint8_t)b, mute[b]);
        } else if (b == kCButtonPreset) {
            apply_preset((preset + 1) % kNumCPresets);
        }
    }
    void step_rule(int d) {
        const int r = rule + d;
        if (r < 0 || r >= kCNumRules) return;
        rule = r;
        push_event(CEV_RULE, (uint8_t)r);
    }
    void on_tap() {
        const uint32_t dt = ticks - last_tap;  // ticks between taps = a quarter note
        if (last_tap != 0 && dt >= (uint32_t)(kControlRate * 60.0f / 180.0f) - 1 &&
            dt <= (uint32_t)(kControlRate * 60.0f / 40.0f) + 1) {
            const int b10 = (int)(600.0f * kControlRate / (float)dt + 0.5f);
            tap_b10 = b10 < kCB10Min ? kCB10Min : (b10 > kCB10Max ? kCB10Max : b10);
            push_event(CEV_TAP, (uint8_t)(tap_b10 / 10));
        }
        last_tap = ticks == 0 ? 1 : ticks;
    }
    // The column the next step plays.
    int coming_step() const { return running ? (int)(steps % kCSteps) : 0; }
    void on_pad(uint8_t n, uint8_t v, bool pressure) {
        const int i = Launchkey::pad_index(n);
        if (i < 0) return;
        if (i < 8) {
            if (!pressure && v > 0) preset_pad(i);
            return;
        }
        const int t = i - 8;
        if (pressure) { fill[t] = c_unit(v); return; }
        if (v > 0) {  // a strike: a glider into the track's row, on the coming step
            grid.glider(t, coming_step() + 1, (int)(grid.rng.next() & 3));
            push_event(CEV_SEED, (uint8_t)t);
        } else {
            fill[t] = 0.0f;
        }
    }
    void unmapped(uint8_t ch, uint8_t num, uint8_t v) {
        uint32_t &w = unmapped_seen[ch][num >> 5];
        const uint32_t bit = 1u << (num & 31);
        if (w & bit) return;
        w |= bit;
        push_event(CEV_UNMAPPED, (uint8_t)(ch + 1), num, v);
    }
    void all_off() {
        for (int n = 0; n < 128; n++) down[n] = 0;
        down_count = 0;
    }

    void handle(uint8_t status, uint8_t d1, uint8_t d2) {
        const uint8_t type = status & 0xF0, ch = status & 0x0F;
        if (type == 0x90 && ch == 0) {
            if (d2 > 0) key_on(d1 & 127); else key_off(d1 & 127);
        } else if (type == 0x80 && ch == 0) {
            key_off(d1 & 127);
        } else if (type == 0xB0 && ch == 0) {
            const int pc = pot_cc(d1);
            if (pc >= 0) on_pot(pc >> 3, pc & 7, d2, d1);                      // pot modes 1-3
            else if (d1 >= kCPot4CC && d1 < kCPot4CC + 8) on_pot(CPAGE_ANCHOR, d1 - kCPot4CC, d2, d1);  // pot mode 4
            else if (d1 >= 71 && d1 <= 79) on_fader(d1 - 71, d2);
            else if (d1 >= 11 && d1 <= 19) on_button(d1 - 11);  // each press acts
            else if (d1 == 1) modwheel = c_unit(d2);
            else if (d1 == 64) {}                                // the pedal: nothing here
            else if (d1 == 123 || d1 == 120) all_off();
            else unmapped(ch, d1, d2);
        } else if (type == 0xE0 && ch == 0) {
            bend = clampf(((float)(((int)d2 << 7) | d1) - 8192.0f) / 8191.0f, -1.0f, 1.0f);
        } else if (type == 0x90 && ch == 9) {
            on_pad(d1, d2, false);
        } else if (type == 0x80 && ch == 9) {
            on_pad(d1, 0, false);
        } else if (type == 0xA0 && ch == 9) {
            on_pad(d1, d2, true);
        } else if (type == 0xB0 && ch == 15 && psg.cc(d1, d2, ticks)) {
            // Device Select / Lock, press and release: armed for a preset pad
        } else if (type == 0xB0 && ch == 15 && d2 > 0) {
            switch (d1) {
            case 102: step_rule(-1); break;   // track <
            case 103: step_rule(+1); break;   // track >
            case 74: dice(); break;           // Capture MIDI
            case 75: freeze = !freeze; push_event(CEV_FREEZE, freeze); break;  // Quantise
            case 76: on_tap(); break;         // Click
            case 77: apply_preset(preset); push_event(CEV_RESET, (uint8_t)preset); break;  // Undo
            case 115: if (running) pause(); else start(); break;  // Play
            case 116: stop(); break;          // Stop
            case 104: case 105: case 106: case 107:  // free (106 + 107: the patch switch)
            case 117: case 118: break;
            default: unmapped(ch, d1, d2);
            }
        } else if (type == 0xB0 && ch != 15) {
            unmapped(ch, d1, d2);
        }
    }

    // ---- the step: which tracks play, queued at their sample
    float life(int t) const {
        const float l = c_unit(knob[CPAGE_LIFE][t]);
        return l + modwheel * (1.0f - l);
    }
    void queue(uint32_t at, int t, float vel, int note, int32_t gate) {
        for (int i = 0; i < kCPending; i++)
            if (!pend[i].used) {
                CPending &p = pend[i];
                p.at = at; p.vel = vel; p.gate = gate; p.track = (uint8_t)t; p.note = (uint8_t)note; p.used = 1;
                return;
            }
    }
    void on_step(int off) {
        const int s = (int)(steps % kCSteps);
        if (s == 0) {
            if (steps > 0) {
                bars++;
                if (!freeze && bars % (uint32_t)c_gens(knob[CPAGE_GROOVE][CG_GENS]) == 0) {
                    const uint32_t r0 = grid.reseeds;
                    grid.step(kCRules[rule]);
                    if (grid.reseeds != r0) push_event(CEV_RESEED, (uint8_t)grid.quietest_row());
                }
            }
        }
        const int b10 = clock.b10;
        const float L = (float)kCStepUnits / (float)b10;  // samples per step
        const uint32_t delay = (s & 1) ? (uint32_t)(c_swing(knob[CPAGE_GROOVE][CG_SWING]) * L) : 0u;
        const uint32_t at = now + (uint32_t)off + delay;
        for (int t = 0; t < kCTracks; t++) {
            const float draw = draws.uni();  // always drawn: see the header
            const bool anchor = c_euclid(c_hits(knob[CPAGE_ANCHOR][t]), rot[t], s);
            const bool cell = (grid.g[t] >> s) & 1, born = (grid.born[t] >> s) & 1;
            const bool roll = fill[t] > 0.35f;
            float vel = 0.0f;
            if (anchor) vel = (s & 3) == 0 ? 1.0f : 0.85f;
            else if (cell && draw < life(t)) vel = born ? 0.85f : 0.6f;
            else if (roll) vel = 0.3f + 0.6f * fill[t];
            if (vel <= 0.0f || mute[t]) continue;
            int note = 0;
            int32_t gate = 0;
            if (t == CT_BASS) {
                note = bass_notes[arp % (bass_n > 0 ? bass_n : 1)];
                arp = (arp + 1) % (bass_n > 0 ? bass_n : 1);
                gate = (int32_t)(0.7f * L);
            }
            queue(at, t, vel, note, gate);
        }
        steps++;
    }

    // Once per block: MIDI, the clock and the step, the block's hits, the buses.
    void tick() {
        ticks++;
        while (rhead != rtail) {
            const CMidi m = ring[rhead];
            __asm__ volatile("" ::: "memory");
            rhead = (uint8_t)((rhead + 1) % kCRing);
            handle(m.s, m.d1, m.d2);
        }
        ColonyBus &B = cbus();
        B.nhits = 0;
        if (running) {
            clock.b10 = tempo10();
            const int off = clock.advance(kBlock);
            if (off >= 0) on_step(off);
        }
        // this block's hits, in order of their offsets
        for (int i = 0; i < kCPending; i++) {
            CPending &p = pend[i];
            if (!p.used) continue;
            const int32_t d = (int32_t)(p.at - now);
            if (d >= kBlock) continue;
            p.used = 0;
            if (B.nhits >= kCMaxHits) continue;
            CHit h;
            h.track = p.track; h.off = (uint8_t)(d < 0 ? 0 : d); h.note = p.note; h.pad_ = 0;
            h.vel = p.vel; h.gate = p.gate;
            int j = B.nhits++;
            while (j > 0 && B.hit[j - 1].off > h.off) { B.hit[j] = B.hit[j - 1]; j--; }
            B.hit[j] = h;
        }
        publish();
        now += kBlock;
    }

    void publish() {
        ColonyBus &B = cbus();
        ColonyParams &P = B.P;
        for (int t = 0; t < kCTracks; t++) {
            P.gain[t] = mute[t] ? 0.0f : kCTrackGain[t] * c_sq(fader[t]);
            P.tone[t] = c_unit(knob[CPAGE_TONE][t]);
        }
        P.bend_st = 2.0f * bend;
        const uint8_t *g = knob[CPAGE_GROOVE];
        Bus &b = bus();
        const float step_s = (float)kCStepUnits / (float)tempo10() / kSampleRate;
        b.delay_t = clampf(step_s * (float)kCDelaySteps[g[CG_DTIME] >> 4], 0.02f, 1.55f);
        b.delay_fb = clampf(0.95f * c_unit(g[CG_DFB]), 0.0f, 0.95f);
        b.delay_mix = c_unit(g[CG_DMIX]);
        b.delay_on = g[CG_DMIX] > 0;
        b.rev_amount = c_unit(g[CG_REV]);
        b.rev_time = c_unit(g[CG_RTIME]);
        b.rev_diff = 0.7f;
        b.rev_lp = 0.7f;
        b.master = c_sq(fader[kCFaderVol]);  // as every patch: gain/vca, 1 at the top
    }
};
#pragma GCC pop_options

}  // namespace freak

#endif
