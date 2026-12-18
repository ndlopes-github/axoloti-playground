// howl_ctl.h: maps a Launchkey 49 MK3 (standalone mode) onto the howl
// network (lib/howl_net.h): six channels feeding each other, singing by
// themselves. This file is the single source of truth for
// docs/howl_cheatsheet.tex.
//
// Keys tune the network. A gesture (every key pressed from the first one
// down until all are up) sets three notes, latched until the next gesture:
// one key a: a, a+12, a+19 (its octave and twelfth: a harmonic howl); two
// keys a b: a, b, a+12; three or more: the last three. Channel 2k howls on
// note k, channel 2k+1 on note k + SPREAD. A key also strikes the channels
// of its pitch class: their band-passes ring at once and a noise burst
// (KICK, BURST) follows, by velocity (a soft key still strikes at
// 0.3 + 0.7 vel). The keys hold the FEEDBACK envelope open (SOUND knobs 1-4:
// it shapes the loop gain, not the level): the howl blooms on the attack,
// settles at SUSTAIN x FEEDBACK and dies away on the release. DRONE (button
// 5, under FEEDBACK) holds the envelope open with no key: the network sings
// by itself. HOLD (Play) and the sustain pedal keep the keys down.
// The layout follows the common ground of every patch (lib/launchkey_ctl.h,
// 2026-12-18: the played controls on the faders, the envelope on SOUND
// knobs 1-4) where the instrument has the control, and Nuno's rule
// (2026-12-05): a switch sits under the slider it modifies. The values keep
// their storage groups (knob[page][8], fader[9]: presets, saves, the bus);
// kHPanelKnob and kHPanelFader say which control moves which value, and
// pickup follows the value.
// Faders 1-8: MOTION RATE, MOTION (the LFO moves the matrix: the common
//   ground's LFO rate and depth), CUTOFF (the output low-pass), RESONANCE
//   (the loops' band-pass Q), FEEDBACK (the loop gain at the envelope's top:
//   the howl starts above about 2/3), BREATHE (loud turns the gain down: the
//   network pumps), DRIVE, INPUT (the audio input into the loops; not part
//   of a preset); fader 9: volume.
// Knobs, SOUND page (pot mode 1): ATTACK, DECAY, SUSTAIN, RELEASE (the
//   FEEDBACK envelope), MATRIX (the coupling topology: PAIRS, RING, ALL,
//   RANDOM, morphing), SPREAD (the partner channels' interval, -12..+12
//   semitones, 7 cents of beating at the centre), SPIRAL (a frequency shift
//   in channel 0's loop, centre = off), WIDTH.
// Knobs, NET page (pot mode 2): SKEW (the delays off their pitch), DAMP (a
//   low-pass in the loops), KICK, BURST (the key kick's level and length),
//   NOISE (into every loop), WARP (the next channel's signal moves this
//   one's delay), TILT (low or high channels sing louder), LINK (how hard
//   the channels feed each other; 0 = six separate howls).
// Knobs, FX page (pot mode 3): GLIDE (how fast the loops retune), DELAY
//   TIME, FB, MIX; 5-8 free. No reverb: the Elements reverb (about 21 %
//   DSP) put the patch over its budget, and the network makes its own
//   space (LINK on ALL with SKEW is a feedback delay network).
// Fader buttons (each press acts): 1 MOTION WAVE (sine, triangle, saw,
// square, random; under MOTION RATE), 2 NEW SEED (a new RANDOM topology), 3
// FLIP (every loop inverts: the howl drops an octave, odd harmonics), 4
// DELAY on/off, 5
// DRONE (under FEEDBACK), 6 BREATHE SLOW / FAST (under BREATHE), 7 SATURATOR
// SOFT / DIODE / FOLD / HARD (under DRIVE), 8 INPUT THRU (under INPUT: the
// input also straight to the output), 9 next preset.
// Track < >: OCTAVE -2 .. +2. Capture MIDI: DICE. Quantise: FREEZE (the
// motion stops). Click: tap tempo for the delay. Undo: HARD RESET (every
// line and filter cleared, preset 1). Play: HOLD. Stop: SILENCE (keys,
// HOLD and DRONE off: the howl dies on the release). Mod wheel: more
// MOTION. Pitch bend: +-2 semitones on every loop.
// Top pads (Drum mode): presets 1-8. Bottom pads, while held, harder =
// more: CHOKE (the loop gain down), SCREAM (gain and drive up), FLIP (the
// loops invert while held), SHORT (the loops up to two octaves shorter),
// SPIRAL (a rising shift in channel 0), SMEAR (the channels detune apart,
// coupling towards RANDOM), KICK (noise into every loop), DROWN (into the
// delay: more feedback and mix).
// The PATCH pad mode's rows load patches (lib/patch_switch.h): no
// controller acts on ch 14 or 15.
//
// MIDI arrives in another thread: midi() only queues it (one producer),
// tick() handles it in the DSP thread (one consumer), as quartet_ctl.h.
// Header-only, C++11, no allocation; every type is a POD.
#ifndef HOWL_CTL_H
#define HOWL_CTL_H

#include <stdint.h>

#include "launchkey_ctl.h"
#include "howl_net.h"

namespace freak {

enum { HPAGE_SOUND, HPAGE_NET, HPAGE_FX, NUM_HPAGES };
enum { HK_RATE, HK_MOTION, HK_MATRIX, HK_SPREAD, HK_SPIRAL, HK_WIDTH, HK_CUT, HK_RES };
enum { HN_SKEW, HN_DAMP, HN_KICK, HN_BURST, HN_NOISE, HN_WARP, HN_TILT, HN_LINK };
enum { HX_GLIDE, HX_DTIME, HX_DFB, HX_DMIX, HX_FREE5, HX_FREE6, HX_FREE7, HX_FREE8 };
enum { HF_A, HF_D, HF_S, HF_R, HF_FEEDBACK, HF_BREATHE, HF_INPUT, HF_DRIVE, HF_VOL, NUM_HF };
enum { HB_LFOWAVE, HB_SEED, HB_FLIP, HB_DELAY, HB_DRONE, HB_BREATHE, HB_SAT, HB_THRU, HB_PRESET };
// A value's id: HV_SOUND + HK_*, HV_NET + HN_*, HV_FX + HX_*, HV_FADER + HF_*.
enum { HV_SOUND = 0, HV_NET = 8, HV_FX = 16, HV_FADER = 24, NUM_HV = 24 + NUM_HF };
// The panel (2026-12-18): the value each physical control moves. Every id
// appears exactly once (tested), so each value has one control, and its
// pickup state is the value's. The NET and FX pages are as before.
static const uint8_t kHPanelKnob[NUM_HPAGES][8] = {
    {HV_FADER + HF_A, HV_FADER + HF_D, HV_FADER + HF_S, HV_FADER + HF_R,  // SOUND knobs 1-4: the envelope
     HV_SOUND + HK_MATRIX, HV_SOUND + HK_SPREAD, HV_SOUND + HK_SPIRAL, HV_SOUND + HK_WIDTH},
    {HV_NET + 0, HV_NET + 1, HV_NET + 2, HV_NET + 3, HV_NET + 4, HV_NET + 5, HV_NET + 6, HV_NET + 7},
    {HV_FX + 0, HV_FX + 1, HV_FX + 2, HV_FX + 3, HV_FX + 4, HV_FX + 5, HV_FX + 6, HV_FX + 7}};
static const uint8_t kHPanelFader[NUM_HF] = {
    HV_SOUND + HK_RATE, HV_SOUND + HK_MOTION, HV_SOUND + HK_CUT, HV_SOUND + HK_RES,  // faders 1-4: played
    HV_FADER + HF_FEEDBACK, HV_FADER + HF_BREATHE, HV_FADER + HF_DRIVE, HV_FADER + HF_INPUT, HV_FADER + HF_VOL};
enum { HPERF_CHOKE, HPERF_SCREAM, HPERF_FLIP, HPERF_SHORT, HPERF_SPIRAL, HPERF_SMEAR, HPERF_KICK, HPERF_DROWN, NUM_HPERF };
enum { HTOP_PAIRS, HTOP_RING, HTOP_ALL, HTOP_RANDOM, NUM_HTOP };
static const char *const kHTopNames[NUM_HTOP] = {"PAIRS", "RING", "ALL", "RANDOM"};
static const char *const kHLfoNames[5] = {"SINE", "TRIANGLE", "SAW", "SQUARE", "RANDOM"};
enum { HEV_PAGE, HEV_PRESET, HEV_RESET, HEV_TOGGLE, HEV_SAT, HEV_LFOWAVE, HEV_OCTAVE, HEV_HOLD, HEV_TAP,
       HEV_DICE, HEV_SEED, HEV_SILENCE, HEV_PICKED, HEV_UNMAPPED, HEV_NOTES };
enum { HT_FLIP, HT_DELAY, HT_DRONE, HT_BFAST, HT_THRU, HT_FREEZE, NUM_HT };
static const char *const kHToggleNames[NUM_HT] = {"flip", "delay", "drone", "breathe fast", "input thru", "freeze"};
const uint8_t kHPickedFader = 3;  // HEV_PICKED a: page 0-2 for knobs, 3 for faders
const int kHNotes = kHCh / 2;     // notes a gesture sets (two channels each): 3

// Knob and fader maps (v = 0..127); the curves are my choice.
inline float h_unit(uint8_t v) { return (float)v * (1.0f / 127.0f); }
inline float h_sq(uint8_t v) { const float u = h_unit(v); return u * u; }
inline float h_bip(uint8_t v) { return clampf(((float)v - 64.0f) / 63.0f, -1.0f, 1.0f); }
inline float h_rate(uint8_t v) { return 0.02f * fast_exp2(7.96578428f * h_unit(v)); }    // 0.02 .. 5 Hz
inline float h_motion(uint8_t v) { return 1.5f * h_sq(v); }                            // +- topology steps
inline float h_matrix(uint8_t v) { return 3.0f * h_unit(v); }                          // 0 PAIRS .. 3 RANDOM
inline float h_spread(uint8_t v) { return 12.0f * h_bip(v) + 0.07f; }                  // semitones
// SPIRAL: +-3 steps around the centre are off; beyond, 0.05 Hz .. 200 Hz each way.
inline float h_spiral(uint8_t v) {
    const int d = (int)v - 64;
    if (d >= -3 && d <= 3) return 0.0f;
    const float b = (float)((d > 0 ? d : -d) - 3) / 60.0f;
    const float hz = 0.05f * fast_exp2(11.9657843f * clampf(b, 0.0f, 1.0f));  // log2(4000)
    return d > 0 ? hz : -hz;
}
inline float h_cut(uint8_t v) { return 20.0f * fast_exp2(9.96578428f * h_unit(v)); }    // 20 Hz .. 20 kHz
inline float h_q(uint8_t v) { return 0.7f + 19.3f * h_sq(v); }                          // Q 0.7 .. 20
inline float h_burst(uint8_t v) { return 0.005f * fast_exp2(8.64385619f * h_unit(v)); } // 5 ms .. 2 s
inline float h_link(uint8_t v) { return 1.5f * h_unit(v); }
inline float h_glide(uint8_t v) { return 0.005f * fast_exp2(9.64385619f * h_unit(v)); } // 5 ms .. 4 s
inline float h_attack(uint8_t v) { return 0.002f * fast_exp2(11.2877124f * h_unit(v)); } // 2 ms .. 5 s
inline float h_decay(uint8_t v) { return 0.01f * fast_exp2(9.96578428f * h_unit(v)); }   // 10 ms .. 10 s
// FEEDBACK: 1.3 u^0.6, so the loop gain 1 (where a tuned loop starts to
// howl) sits at u = 0.645, fader step 82, with room for fine moves around it.
inline float h_feedback(uint8_t v) {
    const float u = h_unit(v);
    return u <= 0.0f ? 0.0f : 1.3f * fast_exp2(0.6f * h_log2(u));
}
inline float h_drive(uint8_t v) { return 1.0f + 9.0f * h_sq(v); }
inline float h_input(uint8_t v) { return 2.0f * h_sq(v); }

// Presets: the three knob pages, faders 1-8 except INPUT (6), the switches.
// Chosen from the parameter meanings, not tuned by ear.
enum { HP_DRONE = 1, HP_BFAST = 2, HP_FLIP = 4, HP_DELAY = 8, HP_THRU = 16 };
struct HowlPreset {
    const char *name;
    uint8_t sat, lfo_wave, flags;
    int8_t octave;
    uint8_t root;   // the note a preset tunes to until a key sets others
    int8_t trim;    // output level, dB (the presets differ in loudness by nature)
    uint8_t knob[NUM_HPAGES][8];
    uint8_t fader[8];
};
// knob[SOUND]: rate, motion, matrix, spread, spiral, width, cutoff, resonance
// knob[NET]:   skew, damp, kick, burst, noise, warp, tilt, link
// knob[FX]:    glide, delay time, fb, mix, (5-8 free: kept for a later use)
// fader:       attack, decay, sustain, release, feedback, breathe, (input), drive
static const HowlPreset kHPresets[] = {
    // 1: each key a clean singing howl with its beating twin: it blooms on
    // the attack, sings while held (gain 1.1), fades in a second
    {"singing wire", HSAT_SOFT, 0, HP_DELAY, 0, 48, -3,
     {{30, 0, 0, 64, 64, 90, 110, 70}, {0, 20, 80, 60, 0, 0, 64, 0}, {40, 70, 40, 25, 50, 70, 64, 80}},
     {60, 70, 122, 85, 105, 0, 0, 10}},
    // 2: fifths in pairs, the diode's even harmonics
    {"feedback choir", HSAT_DIODE, 0, 0, 0, 48, 6,
     {{25, 20, 0, 101, 64, 110, 100, 50}, {0, 30, 70, 70, 0, 0, 64, 40}, {60, 64, 30, 20, 80, 90, 80, 70}},
     {90, 70, 118, 100, 110, 0, 0, 30}},
    // 3: the ring topology, hard clipping: a long loop that roars by itself
    {"ring of fire", HSAT_HARD, 0, HP_DRONE, 0, 36, 0,
     {{20, 40, 42, 64, 64, 100, 100, 40}, {20, 30, 60, 60, 10, 10, 70, 90}, {80, 60, 30, 15, 60, 80, 64, 70}},
     {40, 70, 127, 90, 100, 20, 0, 70}},
    // 4: every channel into every other, channel 0 shifted up 3 Hz a pass:
    // a stair that keeps rising
    {"spiral stair", HSAT_SOFT, 0, HP_DRONE, 0, 48, 6,
     {{30, 20, 85, 64, 97, 110, 105, 60}, {0, 25, 60, 60, 0, 0, 64, 30}, {60, 75, 45, 30, 75, 100, 90, 70}},
     {60, 70, 127, 90, 100, 30, 0, 20}},
    // 5: a random topology folding, the loudness ducking the gain: it pumps
    {"breathing machine", HSAT_FOLD, 1, HP_DRONE, 0, 43, 4,
     {{40, 30, 127, 70, 64, 100, 100, 55}, {10, 30, 60, 60, 5, 15, 64, 60}, {50, 70, 35, 20, 60, 90, 70, 70}},
     {40, 70, 127, 90, 115, 110, 0, 50}},
    // 6: below the howl (gain 0.91, no coupling): every key strikes a ringing room
    {"struck room", HSAT_SOFT, 0, HP_DELAY, 0, 48, 0,
     {{30, 0, 0, 64, 64, 100, 105, 90}, {50, 40, 110, 25, 0, 0, 64, 0}, {30, 70, 35, 20, 90, 100, 90, 80}},
     {2, 70, 127, 110, 70, 0, 0, 20}},
    // 7: each channel's signal moving the next one's delay, folding: a storm
    {"warp storm", HSAT_FOLD, 4, HP_DRONE, 0, 40, 0,
     {{70, 90, 127, 60, 64, 120, 100, 30}, {40, 20, 60, 50, 10, 110, 64, 80}, {30, 60, 40, 20, 60, 80, 64, 60}},
     {40, 70, 127, 90, 110, 30, 0, 90}},
    // 8: an octave down, dark loops, slow breathing: a low hum
    {"low hum", HSAT_SOFT, 0, HP_DRONE, -1, 36, 3,
     {{15, 15, 0, 64, 64, 80, 80, 70}, {0, 70, 60, 60, 0, 0, 64, 20}, {80, 64, 30, 15, 70, 100, 80, 60}},
     {80, 70, 127, 100, 100, 60, 0, 15}},
};
const int kNumHPresets = sizeof(kHPresets) / sizeof(kHPresets[0]);
const uint8_t kHVolumeInit = 100;

struct HEvent { uint8_t type, a, b, c; };
struct HMidi { uint8_t s, d1, d2, pad_; };
const int kHRing = 64;
const int kHEvents = 8;

// splitmix32: the controller's random draws (dice, seeds, the topology)
inline uint32_t h_mix32(uint32_t &s) {
    uint32_t z = (s += 0x9E3779B9u);
    z = (z ^ (z >> 16)) * 0x85EBCA6Bu;
    z = (z ^ (z >> 13)) * 0xC2B2AE35u;
    return z ^ (z >> 16);
}
inline float h_uni(uint32_t &s) { return (float)(h_mix32(s) >> 8) * (2.0f / 16777216.0f) - 1.0f; }  // [-1, 1)

// The coupling topologies: zero diagonal, each row's absolute values sum
// to 1 (so any morph between them sums to at most 1, by the triangle
// inequality, and LINK <= 1.5 keeps the network's bound above).
inline void h_topologies(float T[NUM_HTOP][kHCh][kHCh], uint32_t seed) {
    for (int t = 0; t < NUM_HTOP; t++)
        for (int i = 0; i < kHCh; i++)
            for (int j = 0; j < kHCh; j++) T[t][i][j] = 0.0f;
    for (int i = 0; i < kHCh; i++) {
        T[HTOP_PAIRS][i][i ^ 1] = 1.0f;                     // channel 2k <-> 2k+1
        T[HTOP_RING][i][(i + kHCh - 1) % kHCh] = 1.0f;      // channel i - 1 feeds channel i
        for (int j = 0; j < kHCh; j++) {                    // the Hadamard signs off the diagonal
            if (j == i) continue;
            const int m = i & j, par = (m ^ (m >> 1) ^ (m >> 2)) & 1;  // parity of i & j (3 bits)
            T[HTOP_ALL][i][j] = (par ? -1.0f : 1.0f) / (float)(kHCh - 1);
        }
    }
    uint32_t s = seed;
    for (int i = 0; i < kHCh; i++) {
        float sum = 0.0f;
        for (int j = 0; j < kHCh; j++) {
            if (j == i) continue;
            const float r = h_uni(s);
            T[HTOP_RANDOM][i][j] = r;
            sum += absf(r);
        }
        const float k = sum > 1e-3f ? 1.0f / sum : 0.0f;
        for (int j = 0; j < kHCh; j++) T[HTOP_RANDOM][i][j] *= k;
    }
}

#pragma GCC push_options
#pragma GCC optimize("Os")
// Everything the slow part of HowlCtl::publish reads (the knobs, faders,
// pads and settings): when none of it changed since the last tick, the slow
// part's outputs on the bus are still right and are not recomputed. The key
// is zero-filled before it is filled, so padding compares equal, and it is
// compared word by word. (The board's controller tick cost 3730 cycles a
// block, 6.7 % DSP, most of it this part recomputed every tick; 2026-12-05.)
struct HSlowKey {
    uint8_t knob[NUM_HPAGES][8];
    uint8_t fader[NUM_HF];
    float perf[NUM_HPERF];
    float note[kHNotes];
    float smear[kHCh];
    float bend, tap_s;
    int32_t octave, sat, trim;
    uint8_t flip, delay_on, thru, bfast;
};
const int kHSlowWords = (int)((sizeof(HSlowKey) + 3) / 4);
union HSlowBuf { HSlowKey k; uint32_t w[kHSlowWords]; };

struct HowlCtl {
    HMidi ring[kHRing];
    volatile uint8_t rhead, rtail;
    uint8_t knob[NUM_HPAGES][8];   // the values, by group (HV_*)
    uint8_t fader[NUM_HF];
    bool picked[NUM_HV];           // pickup (Launchkey::follow), per value: its one control's
    int16_t anchor_phys[NUM_HV];
    uint8_t anchor_val[NUM_HV];
    uint8_t phys[8];               // where each physical knob was last (one set for every page)
    bool phys_known[8];
    uint8_t fphys[NUM_HF];         // where each physical fader was last
    bool fphys_known[NUM_HF];
    int page, preset, sat, lfo_wave, octave, trim;
    bool flip, delay_on, drone, bfast, thru, freeze, hold, pedal;
    float bend, modwheel, tap_s;
    float perf[NUM_HPERF];
    uint8_t down[128], latched[128], pedaled[128];
    int ndown;                     // keys down (a gesture starts at 0 -> 1)
    uint8_t chord[kHNotes];        // the gesture's keys, in order played
    int nchord;
    float note[kHNotes];           // the latched notes (MIDI numbers)
    float kick[kHCh];              // kick envelopes
    float strike[kHCh];            // this tick's strikes (keys pressed in it)
    uint32_t strikes;              // counts the ticks with a strike
    bool struck;
    float smear[kHCh];             // each channel's way apart for SMEAR, [-1, 1]
    float T[NUM_HTOP][kHCh][kHCh];
    uint32_t seed, rng;
    Env fenv;
    Lfo lfo;
    float lfo_out;
    // caches of pure functions of their inputs (identical results; the test
    // compares the bus with a frozen copy of the controller, tick by tick)
    HSlowBuf skey;
    bool skey_valid;
    float tl_c[kHCh];          // each channel's TILT factor (from its pitch)
    float fbk_c;               // h_feedback(FEEDBACK fader)
    int m_t0; float m_fr, m_lk; uint32_t m_seed; bool m_valid;  // the matrix's inputs
    uint8_t e_key[4]; float e_a, e_d, e_s, e_r; bool e_valid;   // the envelope's times
    uint8_t k_key; float k_kd; bool k_valid;                    // the kick decay
    uint8_t r_key; float r_rate; bool r_valid;                  // the LFO rate
    uint32_t reset;
    uint32_t ticks, last_tap;
    HEvent events[kHEvents];
    uint8_t ev_head, ev_count;
    uint32_t unmapped_seen[16][4];
    PsGesture psg;              // Device Lock / Select + a preset pad (preset_store.h)

    void push_event(uint8_t type, uint8_t a, uint8_t b = 0, uint8_t c = 0) {
        if (ev_count == kHEvents) return;
        HEvent &e = events[(ev_head + ev_count) % kHEvents];
        e.type = type; e.a = a; e.b = b; e.c = c;
        ev_count++;
    }
    bool pop_event(HEvent &e) {
        if (ev_count == 0) return false;
        e = events[ev_head];
        ev_head = (uint8_t)((ev_head + 1) % kHEvents);
        ev_count--;
        return true;
    }

    // ---- presets and pickup
    void set_notes_from_root(int a) {
        note[0] = (float)a; note[1] = (float)(a + 12); note[2] = (float)(a + 19);
    }
    void load(const HowlPreset &p) {
        for (int g = 0; g < NUM_HPAGES; g++)
            for (int k = 0; k < 8; k++) knob[g][k] = p.knob[g][k];
        for (int f = 0; f < 8; f++)
            if (f != HF_INPUT) fader[f] = p.fader[f];  // the input level is not part of a preset
        sat = p.sat; lfo_wave = p.lfo_wave; octave = p.octave; trim = p.trim;
        drone = p.flags & HP_DRONE; bfast = p.flags & HP_BFAST; flip = p.flags & HP_FLIP;
        delay_on = p.flags & HP_DELAY; thru = p.flags & HP_THRU;
        tap_s = 0.0f;
        if (nchord == 0) set_notes_from_root(p.root);
    }
    // The value with id (HV_*).
    uint8_t &val(int id) { return id < HV_FADER ? knob[id >> 3][id & 7] : fader[id - HV_FADER]; }
    // Value id's pickup from its control's position (known: the control has
    // sent a position): picked within 2 steps, else scaled from there on.
    void anchor(int id, bool known, uint8_t pos) {
        const int d = (int)pos - (int)val(id);
        picked[id] = known && d >= -2 && d <= 2;
        anchor_phys[id] = known ? pos : -1;
        anchor_val[id] = val(id);
    }
    void reanchor_knobs(int g) {  // the values knob page g moves
        for (int k = 0; k < 8; k++) anchor(kHPanelKnob[g][k], phys_known[k], phys[k]);
    }
    void reanchor_faders() {  // faders 1-8, not the volume: presets keep it
        for (int f = 0; f < 8; f++) anchor(kHPanelFader[f], fphys_known[f], fphys[f]);
    }
    // Value id, against the control that moves it (DICE).
    void reanchor_value(int id) {
        for (int f = 0; f < NUM_HF; f++)
            if (kHPanelFader[f] == id) { anchor(id, fphys_known[f], fphys[f]); return; }
        for (int g = 0; g < NUM_HPAGES; g++)
            for (int k = 0; k < 8; k++)
                if (kHPanelKnob[g][k] == id) { anchor(id, phys_known[k], phys[k]); return; }
    }
    // Saved presets (preset_store.h): what load() sets, as the panel has it:
    // the three notes the network is tuned to (a preset's root and its
    // octave and twelfth, or the last gesture's notes), the preset's level
    // trim (a save sounds as loud as the preset it came from), and the
    // RANDOM topology's seed (NEW SEED, DICE: no preset sets it, but it is
    // part of the network a save keeps). Not saved: the INPUT fader and the
    // volume (as in a preset), HOLD, FREEZE, a tapped delay time.
    // Tags: 1-3 knob pages, 4 faders 1-8, 5 saturator, 6 motion wave,
    // 7 octave (s8), 8 trim (s8, dB), 9 DRONE, 10 BREATHE fast, 11 FLIP,
    // 12 delay, 13 INPUT THRU, 14 notes (3 MIDI notes, the third up to
    // 127 + 19), 15 seed (u32).
    PS_COLD(howl_save) void save_fields(PsWriter &w) const {
        for (int g = 0; g < NUM_HPAGES; g++) w.raw((uint8_t)(1 + g), knob[g], 8);
        w.raw(4, fader, 8);
        w.u8(5, sat); w.u8(6, lfo_wave); w.u8(7, octave); w.u8(8, trim);
        w.u8(9, drone); w.u8(10, bfast); w.u8(11, flip); w.u8(12, delay_on); w.u8(13, thru);
        uint8_t b[4];
        for (int i = 0; i < kHNotes; i++) b[i] = (uint8_t)note[i];  // whole MIDI notes, 0 .. 146
        w.raw(14, b, kHNotes);
        ps_put32(b, seed);
        w.raw(15, b, 4);
    }
    PS_COLD(howl_recall) void recall_fields(const PsReader &r) {
        for (int g = 0; g < NUM_HPAGES; g++) r.bytes((uint8_t)(1 + g), knob[g], 8, 128);
        uint8_t b[4], f[8];
        if (r.bytes(4, f, 8, 128))
            for (int i = 0; i < 8; i++)
                if (i != HF_INPUT) fader[i] = f[i];
        r.u8(5, sat, NUM_HSAT); r.u8(6, lfo_wave, 5); r.s8(7, octave, -2, 2); r.s8(8, trim, -24, 24);
        r.flag(9, drone); r.flag(10, bfast); r.flag(11, flip); r.flag(12, delay_on); r.flag(13, thru);
        if (r.bytes(14, b, kHNotes, 128 + 19))
            for (int i = 0; i < kHNotes; i++) note[i] = (float)b[i];
        if (r.raw(15, b, 4) && ps_get32(b) != seed) {
            seed = ps_get32(b);
            h_topologies(T, seed);
        }
    }
    PS_COLD(howl_recall_saved) void recall_saved(int i) {
        if (ps_saved(i)) recall_fields(ps_reader(i));
    }
    // A preset pad: recall, or with Device Lock held save the panel there,
    // with Device Select give the slot its built-in back.
    PS_COLD(howl_preset_pad) void preset_pad(int i) {
        const int g = psg.take(ticks);
        if (g == PSG_SAVE) {
            if (ps_save(*this, i)) preset = i;
            return;
        }
        if (g == PSG_RESTORE) ps_clear(i);
        apply_preset(i);
    }
    void apply_preset(int i) {
        preset = i;
        nchord = 0;  // a preset tunes to its own root until the next gesture
        load(kHPresets[i]);
        recall_saved(i);
        for (int g = 0; g < NUM_HPAGES; g++) reanchor_knobs(g);
        reanchor_faders();
        push_event(HEV_PRESET, (uint8_t)i);
    }
    void hard_reset() {
        reset++;
        for (int c = 0; c < kHCh; c++) kick[c] = 0.0f;
        fenv.init();
        apply_preset(0);
        push_event(HEV_RESET, 0);
    }

    void init() {
        rhead = rtail = 0;
        for (int k = 0; k < 8; k++) { phys[k] = 0; phys_known[k] = false; }
        for (int f = 0; f < NUM_HF; f++) { fphys[f] = 0; fphys_known[f] = false; }
        page = HPAGE_SOUND;
        hold = pedal = freeze = false;
        bend = modwheel = 0.0f;
        for (int i = 0; i < NUM_HPERF; i++) perf[i] = 0.0f;
        for (int n = 0; n < 128; n++) down[n] = latched[n] = pedaled[n] = 0;
        ndown = 0;
        nchord = 0;
        for (int c = 0; c < kHCh; c++) kick[c] = strike[c] = 0.0f;
        strikes = 0;
        struck = false;
        seed = 0x5EED0001u;
        rng = 0x1234567u;
        for (int c = 0; c < kHCh; c++) smear[c] = h_uni(rng);
        h_topologies(T, seed);
        fenv.init();
        lfo.init();
        lfo_out = 0.0f;
        skey_valid = m_valid = e_valid = k_valid = r_valid = false;
        reset = 0;
        ticks = last_tap = 0;
        ev_head = ev_count = 0;
        for (int c = 0; c < 16; c++)
            for (int w = 0; w < 4; w++) unmapped_seen[c][w] = 0;
        preset = 0;
        fader[HF_INPUT] = 0;
        load(kHPresets[0]);
        recall_saved(0);
        psg.init();
        fader[HF_VOL] = kHVolumeInit;
        for (int id = 0; id < NUM_HV; id++) {
            picked[id] = id < HV_NET || id >= HV_FADER;  // the SOUND page and the faders jump at power-on
            anchor_phys[id] = -1;
            anchor_val[id] = val(id);
        }
        publish();
    }

    // ---- MIDI in: queued here, handled in tick()
    void midi(uint8_t s, uint8_t d1, uint8_t d2) {
        const uint8_t next = (uint8_t)((rtail + 1) % kHRing);
        if (next == rhead) return;  // full: drop
        ring[rtail].s = s; ring[rtail].d1 = d1; ring[rtail].d2 = d2;
        __asm__ volatile("" ::: "memory");
        rtail = next;
    }

    // ---- keys
    bool is_held(int n) const { return down[n] || latched[n] || pedaled[n]; }
    bool any_held() const {
        for (int n = 0; n < 128; n++)
            if (is_held(n)) return true;
        return false;
    }
    void retune() {
        const int k = nchord;
        if (k <= 0) return;
        const float a = chord[0];
        if (k == 1) set_notes_from_root(chord[0]);
        else if (k == 2) { note[0] = a; note[1] = chord[1]; note[2] = a + 12; }
        else for (int i = 0; i < kHNotes; i++) note[i] = chord[i];
        push_event(HEV_NOTES, (uint8_t)k, chord[k - 1]);
    }
    void key_on(int n, uint8_t v = 100) {
        if (ndown == 0) nchord = 0;  // a new gesture
        if (!down[n]) ndown++;
        down[n] = 1;
        if (hold) latched[n] = 1;
        if (pedal) pedaled[n] = 1;
        if (nchord < kHNotes) chord[nchord++] = (uint8_t)n;
        else {  // the last three
            for (int i = 0; i + 1 < kHNotes; i++) chord[i] = chord[i + 1];
            chord[kHNotes - 1] = (uint8_t)n;
        }
        retune();
        // the kick: the channels of the key's pitch class (all if none)
        const float amt = h_unit(knob[HPAGE_NET][HN_KICK]) * (0.3f + 0.7f * h_unit(v));
        bool hit = false;
        for (int c = 0; c < kHCh; c++) {
            const int nn = (int)(note[c >> 1] + 0.5f);
            if (((nn - n) % 12 + 12) % 12 == 0) { hit_channel(c, amt); hit = true; }
        }
        if (!hit)
            for (int c = 0; c < kHCh; c++) hit_channel(c, amt);

    }
    // a kick (noise burst) and a strike (the band-pass rings at once)
    void hit_channel(int c, float amt) {
        kick[c] = kick[c] > amt ? kick[c] : amt;
        strike[c] = strike[c] > amt ? strike[c] : amt;
        struck = true;
    }
    void key_off(int n) {
        if (!down[n]) return;
        down[n] = 0;
        if (ndown > 0) ndown--;
    }
    void set_hold(bool on) {
        hold = on;
        push_event(HEV_HOLD, on);
        for (int n = 0; n < 128; n++) latched[n] = on ? down[n] : 0;
    }
    void set_pedal(bool on) {
        if (on == pedal) return;
        pedal = on;
        for (int n = 0; n < 128; n++) pedaled[n] = on ? down[n] : 0;
    }
    void all_off() {
        for (int n = 0; n < 128; n++) down[n] = latched[n] = pedaled[n] = 0;
        ndown = 0;
    }
    void silence() {
        all_off();
        hold = false;
        drone = false;
        push_event(HEV_SILENCE, 0);
    }

    // ---- controls
    void set_page(int p, uint8_t src) {
        if (p != page) push_event(HEV_PAGE, (uint8_t)p, src);
        page = p;
        reanchor_knobs(p);
    }
    void on_knob(int k, uint8_t v) {
        const int id = kHPanelKnob[page][k];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(HEV_PICKED, (uint8_t)page, (uint8_t)k, val(id));
        phys[k] = v;
        phys_known[k] = true;
        if (id == HV_FX + HX_DTIME) tap_s = 0.0f;
    }
    // Knob CC from pot mode p (pot_cc): 1 = SOUND, 2 = NET, 3 = FX.
    void on_pot(int pc, uint8_t v, uint8_t cc) {
        const int pg = pc >> 3;
        if (pg != page) set_page(pg, cc);
        on_knob(pc & 7, v);
    }
    void on_fader(int f, uint8_t v) {
        const int id = kHPanelFader[f];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(HEV_PICKED, kHPickedFader, (uint8_t)f, val(id));
        fphys[f] = v;
        fphys_known[f] = true;
    }
    void toggle(bool &x, uint8_t which) { x = !x; push_event(HEV_TOGGLE, which, x); }
    void new_seed() {
        seed = h_mix32(rng);
        h_topologies(T, seed);
        push_event(HEV_SEED, (uint8_t)(seed & 0xff));
    }
    void on_button(int b) {  // fader buttons, on every message (each press)
        switch (b) {
        case HB_FLIP: toggle(flip, HT_FLIP); break;
        case HB_SEED: new_seed(); break;
        case HB_LFOWAVE: lfo_wave = (lfo_wave + 1) % 5; push_event(HEV_LFOWAVE, (uint8_t)lfo_wave); break;
        case HB_DELAY: toggle(delay_on, HT_DELAY); break;
        case HB_DRONE: toggle(drone, HT_DRONE); break;      // under FEEDBACK
        case HB_BREATHE: toggle(bfast, HT_BFAST); break;    // under BREATHE
        case HB_SAT: sat = (sat + 1) % NUM_HSAT; push_event(HEV_SAT, (uint8_t)sat); break;  // under DRIVE
        case HB_THRU: toggle(thru, HT_THRU); break;         // under INPUT
        case HB_PRESET: apply_preset((preset + 1) % kNumHPresets); break;
        default: break;
        }
    }
    void step_octave(int d) {
        const int o = octave + d;
        if (o < -2 || o > 2) return;
        octave = o;
        push_event(HEV_OCTAVE, (uint8_t)(o + 2));
    }
    // DICE: a new topology and the network's character at random, within
    // playable ranges (the levels, envelope and effects stay).
    void dice() {
        new_seed();
        uint8_t *s = knob[HPAGE_SOUND], *nt = knob[HPAGE_NET];
        auto r = [&](int lo, int hi) { return (uint8_t)(lo + (int)((h_uni(rng) * 0.5f + 0.5f) * (float)(hi - lo) + 0.5f)); };
        s[HK_MATRIX] = r(0, 127);
        s[HK_SPREAD] = r(0, 127);
        s[HK_RES] = r(30, 100);
        nt[HN_SKEW] = r(0, 70);
        nt[HN_WARP] = r(0, 90);
        nt[HN_LINK] = r(0, 110);
        nt[HN_DAMP] = r(0, 70);
        sat = (int)(h_mix32(rng) % NUM_HSAT);
        for (int k = 0; k < 8; k++) {  // the SOUND and NET groups, each value against its control
            reanchor_value(HV_SOUND + k);
            reanchor_value(HV_NET + k);
        }
        push_event(HEV_DICE, (uint8_t)sat);
    }
    void on_tap() {
        // two taps 0.05 .. 1.5 s apart set the delay time
        const uint32_t dt = ticks - last_tap;
        if (last_tap != 0 && dt >= (uint32_t)(0.05f * kControlRate) && dt <= (uint32_t)(1.5f * kControlRate)) {
            tap_s = (float)dt / kControlRate;
            push_event(HEV_TAP, (uint8_t)clampf(tap_s * 100.0f, 0.0f, 255.0f));
        }
        last_tap = ticks == 0 ? 1 : ticks;
    }
    void on_pad(uint8_t n, uint8_t v, bool pressure) {
        const int i = Launchkey::pad_index(n);
        if (i < 0) return;
        if (i < 8) {
            if (!pressure && v > 0) preset_pad(i);
            return;
        }
        perf[i - 8] = h_unit(v);  // strike sets the amount, pressure then follows
    }
    void unmapped(uint8_t ch, uint8_t num, uint8_t v) {
        uint32_t &w = unmapped_seen[ch][num >> 5];
        const uint32_t bit = 1u << (num & 31);
        if (w & bit) return;
        w |= bit;
        push_event(HEV_UNMAPPED, (uint8_t)(ch + 1), num, v);
    }

    void handle(uint8_t status, uint8_t d1, uint8_t d2) {
        const uint8_t type = status & 0xF0, ch = status & 0x0F;
        if (type == 0x90 && ch == 0) {
            if (d2 > 0) key_on(d1 & 127, d2); else key_off(d1 & 127);
        } else if (type == 0x80 && ch == 0) {
            key_off(d1 & 127);
        } else if (type == 0xB0 && ch == 0) {
            const int pc = pot_cc(d1);
            if (pc >= 0) on_pot(pc, d2, d1);                     // pot mode = page
            else if (d1 >= 71 && d1 <= 79) on_fader(d1 - 71, d2);
            else if (d1 >= 11 && d1 <= 19) on_button(d1 - 11);  // each press acts
            else if (d1 == 1) modwheel = h_unit(d2);
            else if (d1 == 64) set_pedal(d2 >= 64);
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
            case 102: step_octave(-1); break;  // track <
            case 103: step_octave(+1); break;  // track >
            case 74: dice(); break;            // Capture MIDI
            case 75: toggle(freeze, HT_FREEZE); break;  // Quantise
            case 76: on_tap(); break;          // Click
            case 77: hard_reset(); break;      // Undo
            case 115: set_hold(!hold); break;  // Play
            case 116: silence(); break;        // Stop
            case 104: case 105: case 106: case 107:  // free (106 + 107: the patch switch)
            case 117: case 118: break;
            default: unmapped(ch, d1, d2);
            }
        } else if (type == 0xB0 && ch != 15) {
            unmapped(ch, d1, d2);
        }
    }

    // Once per block: MIDI in, the envelopes, then the buses.
    void tick() {
        ticks++;
        for (int c = 0; c < kHCh; c++) strike[c] = 0.0f;
        struck = false;
        while (rhead != rtail) {
            const HMidi m = ring[rhead];
            __asm__ volatile("" ::: "memory");
            rhead = (uint8_t)((rhead + 1) % kHRing);
            handle(m.s, m.d1, m.d2);
        }
        const bool gate = drone || hold || any_held();
        if (!e_valid || e_key[0] != fader[HF_A] || e_key[1] != fader[HF_D] || e_key[2] != fader[HF_S] || e_key[3] != fader[HF_R]) {
            e_key[0] = fader[HF_A]; e_key[1] = fader[HF_D]; e_key[2] = fader[HF_S]; e_key[3] = fader[HF_R];
            e_a = h_attack(fader[HF_A]); e_d = h_decay(fader[HF_D]); e_s = h_unit(fader[HF_S]); e_r = h_decay(fader[HF_R]);
            e_valid = true;
        }
        fenv.tick(gate, e_a, e_d, e_s, e_r, false);
        // the kick envelopes: 99 % down in BURST; the KICK pad holds them up
        if (!k_valid || k_key != knob[HPAGE_NET][HN_BURST]) {
            k_key = knob[HPAGE_NET][HN_BURST];
            k_kd = 1.0f - one_pole_coef(h_burst(k_key), kControlRate, kLog2_100);
            k_valid = true;
        }
        const float kd = k_kd;
        const float kp = perf[HPERF_KICK];
        for (int c = 0; c < kHCh; c++) {
            kick[c] *= kd;
            if (kick[c] < kp) kick[c] = kp;
        }
        if (!freeze) {
            if (!r_valid || r_key != knob[HPAGE_SOUND][HK_RATE]) { r_key = knob[HPAGE_SOUND][HK_RATE]; r_rate = h_rate(r_key); r_valid = true; }
            const float rate = r_rate;
            lfo_out = lfo.tick(rate, lfo_wave);
        }
        publish();
    }

    void publish() {
        HowlParams &P = hbus().P;
        const uint8_t *s = knob[HPAGE_SOUND], *nt = knob[HPAGE_NET], *x = knob[HPAGE_FX];
        const float *pf = perf;
        HSlowBuf k;
        for (int w = 0; w < kHSlowWords; w++) k.w[w] = 0;
        for (int g = 0; g < NUM_HPAGES; g++) for (int j = 0; j < 8; j++) k.k.knob[g][j] = knob[g][j];
        for (int f = 0; f < NUM_HF; f++) k.k.fader[f] = fader[f];
        for (int i = 0; i < NUM_HPERF; i++) k.k.perf[i] = perf[i];
        for (int i = 0; i < kHNotes; i++) k.k.note[i] = note[i];
        for (int c = 0; c < kHCh; c++) k.k.smear[c] = smear[c];
        k.k.bend = bend; k.k.tap_s = tap_s;
        k.k.octave = octave; k.k.sat = sat; k.k.trim = trim;
        k.k.flip = flip; k.k.delay_on = delay_on; k.k.thru = thru; k.k.bfast = bfast;
        bool slow = !skey_valid;
        for (int w = 0; w < kHSlowWords && !slow; w++) slow = k.w[w] != skey.w[w];
        if (slow) { skey = k; skey_valid = true; }
        // tuning: channel 2k on note k, 2k+1 on note k + SPREAD; SMEAR
        // detunes the channels apart, SHORT shortens every loop
        if (slow) fbk_c = h_feedback(fader[HF_FEEDBACK]);
        const float fb = fbk_c * fenv.x;
        const float gbase = fb * (1.0f - 0.9f * pf[HPERF_CHOKE]) + 0.5f * pf[HPERF_SCREAM];
        const bool fl = flip != (pf[HPERF_FLIP] > 0.5f);
        const float sign = fl ? -1.0f : 1.0f;
        if (slow) {
            const float sp = h_spread(s[HK_SPREAD]);
            const float base = 12.0f * (float)octave + 2.0f * bend - 69.0f;
            const float shortf = 1.0f + 3.0f * pf[HPERF_SHORT];
            const float tilt = h_bip(nt[HN_TILT]);
            for (int c = 0; c < kHCh; c++) {
                float st = note[c >> 1] + ((c & 1) ? sp : 0.0f) + base + 0.5f * pf[HPERF_SMEAR] * smear[c];
                float hz = 440.0f * fast_exp2(st * (1.0f / 12.0f)) * shortf;
                for (int kk = 0; kk < 8 && hz > kHMaxHz; kk++) hz *= 0.5f;  // fold into range by octaves
                for (int kk = 0; kk < 8 && hz < kHMinHz; kk++) hz *= 2.0f;
                P.hz[c] = hz;
                tl_c[c] = clampf(1.0f + tilt * h_log2(hz * (1.0f / 262.0f)) * (1.0f / 3.0f), 0.0f, 1.5f);
            }
        }
        for (int c = 0; c < kHCh; c++) {
            P.g[c] = sign * clampf(gbase * tl_c[c], 0.0f, kHGainMax);
            P.kick[c] = kick[c];
            P.strike[c] = strike[c];
        }
        // coupling: the topology morph (moved by MOTION and the mod wheel;
        // SMEAR pulls it towards RANDOM) times LINK
        const float depth = h_motion(s[HK_MOTION]) + 1.5f * modwheel;
        float pos = h_matrix(s[HK_MATRIX]) + depth * lfo_out;
        pos += pf[HPERF_SMEAR] * (3.0f - pos);
        pos = clampf(pos, 0.0f, 3.0f);
        int t0 = (int)pos;
        if (t0 > 2) t0 = 2;
        const float fr = pos - (float)t0;
        const float lk = sign * h_link(nt[HN_LINK]);
        // compared as bits: -0 and 0 are equal floats but not equal bytes on the bus
        HFU ufr, ulk, umfr, umlk;
        ufr.f = fr; ulk.f = lk; umfr.f = m_fr; umlk.f = m_lk;
        if (!m_valid || t0 != m_t0 || ufr.u != umfr.u || ulk.u != umlk.u || seed != m_seed) {
            m_t0 = t0; m_fr = fr; m_lk = lk; m_seed = seed; m_valid = true;
            for (int i = 0; i < kHCh; i++)
                for (int j = 0; j < kHCh; j++)
                    P.M[i][j] = lk * (T[t0][i][j] + fr * (T[t0 + 1][i][j] - T[t0][i][j]));
        }
        P.reset = reset;
        if (struck) { strikes++; struck = false; }
        P.strikes = strikes;
        if (!slow) return;
        P.skew = h_unit(nt[HN_SKEW]);
        P.glide = h_glide(x[HX_GLIDE]);
        P.q = h_q(s[HK_RES]);
        P.damp = h_unit(nt[HN_DAMP]);
        P.drive = clampf(h_drive(fader[HF_DRIVE]) * (1.0f + 3.0f * pf[HPERF_SCREAM]), 1.0f, 10.0f);
        P.sat = sat;
        P.shift_hz = h_spiral(s[HK_SPIRAL]) + 20.0f * pf[HPERF_SPIRAL];
        P.warp = h_unit(nt[HN_WARP]);
        P.noise = h_sq(nt[HN_NOISE]);
        P.input = h_input(fader[HF_INPUT]);
        P.thru = thru;
        P.breathe = h_unit(fader[HF_BREATHE]);
        P.breathe_fast = bfast;
        P.width = h_unit(s[HK_WIDTH]);
        P.cut_hz = h_cut(s[HK_CUT]);
        P.level = 0.8f * fast_exp2((float)trim * (1.0f / 6.0206f));
        // freak's Bus: delay and volume (fx_delay_st, the master gain)
        Bus &b = bus();
        const float dr = pf[HPERF_DROWN];
        b.delay_on = delay_on || dr > 0.0f;
        b.delay_t = tap_s > 0.0f ? tap_s : 0.01f * fast_exp2(7.22881869f * h_unit(x[HX_DTIME]));  // 10 ms .. 1.5 s
        b.delay_fb = clampf(0.95f * h_unit(x[HX_DFB]) + 0.4f * dr, 0.0f, 0.95f);
        b.delay_mix = dr > 0.0f ? clampf(h_unit(x[HX_DMIX]) + 0.6f * dr, 0.0f, 1.0f) : h_unit(x[HX_DMIX]);
        b.master = h_sq(fader[HF_VOL]);  // as every patch: gain/vca, 1 at the top
    }
};
#pragma GCC pop_options

}  // namespace freak

#endif
