// prism_ctl.h: maps a Launchkey 49 MK3 (standalone mode) onto the "prism"
// patch, a spectral sculpture (lib/prism_engine.h). This file is the single
// source of truth for docs/prism_cheatsheet.tex.
//
// The keys do two things. They set the COMB that TUNE pulls the spectrum
// to: a gesture (every key pressed from the first one down until all are up
// again) gives the comb its notes (up to 8, the first pressed), latched until
// the next gesture; each note brings its partials (Track < > chooses which:
// HARMONIC, ODD, OCTAVES, FIFTHS, BELL, STIFF). And they play the SAWS, six
// voices with an envelope. KEYS (fader button 1) steps through TUNE + PLAY
// (power-on), TUNE (the keys only set the comb) and PLAY (the comb stays).
// HOLD (Play) keeps the played keys sounding, the sustain pedal while down.
//
// The layout follows the common ground of every patch (lib/launchkey_ctl.h;
// Nuno, 2026-12-01) where it fits, and Nuno's rule of 2026-12-05 (a switch
// sits under the slider it modifies):
// Knobs, SOUND page (pot mode 1): LFO RATE, LFO DEPTH, TUNE, FOCUS (how
//   narrow the comb's teeth are), SHIFT (moves every bin, +-2 kHz; centre
//   0), STRETCH (scales the spectrum, half to double; centre 1), CUTOFF
//   (a spectral low-pass; at the top it is open), RESONANCE (a peak at the
//   cutoff).
// Knobs, SPECTRAL page (pot mode 2): BLUR (magnitudes smoothed over 0 .. 6
//   s), SUSTAIN (peaks held, falling 60 dB in 0 .. 15 s), SMEAR (random
//   phase: clouds), GATE (only the bins near the loudest), TILT (+-6 dB per
//   octave about 1 kHz; centre flat), WIDTH (a decorrelated copy added to
//   the left and taken from the right), DUST (clicks per second, 0.5 .. 300), DETUNE
//   (the saws' second oscillator, 0 .. 25 cents).
// Knobs, FX page (pot mode 3): GLIDE (the comb slides to a new chord in 0 ..
//   3 s), DELAY TIME, FB, MIX, REVERB, REVERB TIME, DIFFUSION, LOWPASS.
// Faders 1-8: ATTACK, DECAY, SUSTAIN, RELEASE (the saws, and the keyed
//   sources), NOISE, DUST, SAWS, INPUT (the board's input; 0 at power-on,
//   not part of a preset); fader 9: volume.
// Knobs and faders pick up (Launchkey::follow) after a preset or a page
// change.
// Fader buttons (each press acts): 1 KEYS, 2 LFO TARGET (SHIFT, STRETCH,
//   CUTOFF, TUNE), 3 LFO WAVE (SINE, TRIANGLE, S&H, DRIFT), 4 DELAY, then
//   under their faders: 5 NOISE drone / keyed, 6 DUST rain / pulse / keyed
//   rain, 7 SAWS saw / square, 8 INPUT dry (the input also reaches the
//   output unprocessed), 9 next preset.
// Track < >: the comb (HARMONIC, ODD, OCTAVES, FIFTHS, BELL, STIFF).
//   Capture MIDI: dice (the spectral page, tune, shift, stretch at random).
//   Quantise: FREEZE (latched: the spectrum is captured and held; the phases
//   keep turning). Click: tap tempo for the delay. Undo: preset 1. Play:
//   HOLD. Stop: CLEAR (blur, sustain and the freeze let go).
// Top pads: presets 1-8. Bottom pads, while held, harder = more: FREEZE
//   (captures at the strike, holds while pressed), BLUR, SMEAR, DIVE (shift
//   down), GATE, TUNE (the comb, fully, narrower), SCATTER (bins dropped at
//   random), THROW (into the delay). Mod wheel: more LFO. Pitch bend: +-2
//   semitones (the comb and the saws).
// The PATCH pad mode's bottom row (ch 14) loads patches 9-16 (the patch
// switcher): this controller leaves ch 14 alone.
//
// MIDI arrives in another thread: midi() only queues it (one producer),
// tick() handles it in the DSP thread (one consumer), as quartet_ctl.h.
// Header-only, C++11, no allocation; every type is a POD.
#ifndef PRISM_CTL_H
#define PRISM_CTL_H

#include <stdint.h>

#include "launchkey_ctl.h"
#include "prism_engine.h"

namespace freak {

enum { PPAGE_SOUND, PPAGE_SPEC, PPAGE_FX, NUM_PPAGES };
enum { PK_LFORATE, PK_LFODEPTH, PK_TUNE, PK_FOCUS, PK_SHIFT, PK_STRETCH, PK_CUT, PK_RES };
enum { PG_BLUR, PG_SUSTAIN, PG_SMEAR, PG_GATE, PG_TILT, PG_WIDTH, PG_DUST, PG_DETUNE };
enum { PX_GLIDE, PX_DTIME, PX_DFB, PX_DMIX, PX_RAMOUNT, PX_RTIME, PX_RDIFF, PX_RLP };
enum { PF_A, PF_D, PF_S, PF_R, PF_NOISE, PF_DUST, PF_SAWS, PF_INPUT, PF_VOL, NUM_PF };
enum { PB_KEYS, PB_LFOTGT, PB_LFOWAVE, PB_DELAY, PB_NOISE, PB_DUST, PB_SAWS, PB_DRY, PB_PRESET };
enum { PPERF_FREEZE, PPERF_BLUR, PPERF_SMEAR, PPERF_DIVE, PPERF_GATE, PPERF_TUNE, PPERF_SCATTER, PPERF_THROW,
       NUM_PPERF };
enum { PKEYS_BOTH, PKEYS_TUNE, PKEYS_PLAY, NUM_PKEYS };
static const char *const kPKeysNames[NUM_PKEYS] = {"TUNE + PLAY", "TUNE (comb only)", "PLAY (comb stays)"};
enum { PLT_SHIFT, PLT_STRETCH, PLT_CUTOFF, PLT_TUNE, NUM_PLT };
static const char *const kPLfoTargetNames[NUM_PLT] = {"SHIFT", "STRETCH", "CUTOFF", "TUNE"};
enum { PLW_SINE, PLW_TRIANGLE, PLW_SH, PLW_DRIFT, NUM_PLW };
static const char *const kPLfoWaveNames[NUM_PLW] = {"SINE", "TRIANGLE", "S&H", "DRIFT"};
enum { PEV_PAGE, PEV_PRESET, PEV_RESET, PEV_DICE, PEV_COMB, PEV_CHORD, PEV_KEYS, PEV_LFOTGT, PEV_LFOWAVE, PEV_DELAY,
       PEV_NOISE, PEV_DUST, PEV_SAWS, PEV_DRY, PEV_HOLD, PEV_FREEZE, PEV_CLEAR, PEV_TAP, PEV_PICKED, PEV_UNMAPPED };
const uint8_t kPPickedFader = 3;  // PEV_PICKED a: page 0..2 for knobs, 3 for faders
static const char *const kPPageNames[NUM_PPAGES] = {"SOUND", "SPECTRAL", "FX"};

// Knob and fader maps (v = 0..127); the curves are my choice.
inline float p_unit(uint8_t v) { return (float)v * (1.0f / 127.0f); }
inline float p_sq(uint8_t v) { const float u = p_unit(v); return u * u; }
// a knob with a centre: -1 .. 1, exactly 0 within one step of 64
inline float p_bip(uint8_t v) {
    const int d = (int)v - 64;
    if (d >= -1 && d <= 1) return 0.0f;
    return clampf((float)(d > 0 ? d - 1 : d + 1) * (1.0f / 62.0f), -1.0f, 1.0f);
}
inline float p_lfohz(uint8_t v) { return 0.02f * fast_exp2(9.96578428f * p_unit(v)); }      // 0.02 .. 20 Hz
inline float p_focus(uint8_t v) { return 4.0f * fast_exp2(-4.0f * p_unit(v)); }             // 4 .. 0.25 bins
inline float p_shift(uint8_t v) { const float x = p_bip(v); return (x < 0.0f ? -1.0f : 1.0f) * x * x * (2000.0f / kPBinHz); }  // bins
inline float p_stretch(uint8_t v) { return fast_exp2(p_bip(v)); }                          // 0.5 .. 2
inline float p_cut(uint8_t v) { return v >= 127 ? 1e6f : 20.0f * fast_exp2(9.96578428f * p_unit(v)) * (1.0f / kPBinHz); }  // bins; open at the top
inline float p_blur_t(uint8_t v) { return 6.0f * p_sq(v); }                                // s
inline float p_sus_t(uint8_t v) { return 15.0f * p_sq(v); }                                // s to -60 dB
inline float p_tilt(uint8_t v) { return p_bip(v); }                                        // exponent: +-6 dB/oct
inline float p_dusthz(uint8_t v) { return 0.5f * fast_exp2(9.22881869f * p_unit(v)); }     // 0.5 .. 300 Hz
inline float p_detune(uint8_t v) { return 25.0f * p_unit(v); }                             // cents
inline float p_glide(uint8_t v) { return 3.0f * p_sq(v); }                                 // s
inline float p_attack(uint8_t v) { return 0.002f * fast_exp2(11.9657843f * p_unit(v)); }   // 2 ms .. 8 s
inline float p_decay(uint8_t v) { return 0.02f * fast_exp2(8.96578428f * p_unit(v)); }     // 20 ms .. 10 s
inline float p_release(uint8_t v) { return 0.02f * fast_exp2(9.55074679f * p_unit(v)); }   // 20 ms .. 15 s
inline float p_dtime(uint8_t v) { return clampf(0.05f * fast_exp2(5.0f * p_unit(v)), 0.05f, 1.55f); }  // 50 ms .. 1.55 s
inline float p_note_bins(float n) { return 440.0f * fast_exp2((n - 69.0f) * (1.0f / 12.0f)) * (1.0f / kPBinHz); }

// Presets: the comb (type and chord), switches, the three knob pages, faders
// 1-7 (not INPUT, not the volume). Chosen from the parameter meanings, not
// tuned by ear.
enum { PP_NOISE_KEYED = 1, PP_SQUARE = 2, PP_DRY = 4, PP_DELAY = 8 };
struct PrismPreset {
    const char *name;
    uint8_t comb, dust_mode, lfo_target, lfo_wave, flags;
    uint8_t chord[kPCombMax];  // MIDI notes, 0 = none
    uint8_t knob[NUM_PPAGES][8];
    uint8_t fader[7];
};
// knob[SOUND]:    lfo rate, lfo depth, tune, focus, shift, stretch, cutoff, resonance
// knob[SPECTRAL]: blur, sustain, smear, gate, tilt, width, dust, detune
// knob[FX]:       glide, delay time, fb, mix, reverb, reverb time, diffusion, lowpass
// fader:          attack, decay, sustain, release, noise, dust, saws
static const PrismPreset kPPresets[] = {
    // 1: noise sung into a chord: noise drone, full tune, a soft blur
    {"noise choir", PCOMB_HARMONIC, PDUST_RAIN, PLT_SHIFT, PLW_DRIFT, PP_DELAY,
     {48, 55, 58, 62, 65, 0, 0, 0},
     {{30, 12, 120, 70, 64, 64, 110, 20}, {40, 50, 30, 0, 52, 90, 30, 40}, {50, 100, 60, 35, 90, 100, 80, 70}},
     {40, 80, 100, 90, 100, 0, 0}},
    // 2: clicks rung like glass: random dust, a sharp bell comb, long sustain
    {"glass rain", PCOMB_BELL, PDUST_RAIN, PLT_STRETCH, PLW_SINE, PP_DELAY,
     {60, 67, 72, 76, 0, 0, 0, 0},
     {{20, 10, 127, 110, 64, 64, 127, 0}, {0, 75, 20, 0, 70, 110, 85, 0}, {0, 95, 70, 45, 85, 100, 80, 90}},
     {5, 60, 80, 80, 0, 127, 0}},
    // 3: the saws held in a long blur, smeared and wide
    {"frozen strings", PCOMB_HARMONIC, PDUST_RAIN, PLT_CUTOFF, PLW_SINE, 0,
     {48, 0, 0, 0, 0, 0, 0, 0},
     {{25, 15, 0, 60, 64, 64, 100, 25}, {80, 40, 45, 0, 56, 100, 30, 70}, {0, 90, 50, 30, 90, 110, 90, 70}},
     {70, 90, 110, 100, 0, 0, 95}},
    // 4: the saws shifted up and stretched: inharmonic, metallic
    {"shifted metal", PCOMB_HARMONIC, PDUST_RAIN, PLT_SHIFT, PLW_TRIANGLE, PP_DELAY,
     {48, 0, 0, 0, 0, 0, 0, 0},
     {{12, 20, 0, 60, 78, 70, 120, 30}, {10, 30, 10, 0, 64, 70, 30, 40}, {0, 80, 55, 35, 75, 85, 80, 80}},
     {10, 85, 90, 80, 0, 0, 95}},
    // 5: wind whistling in fifths: noise, a high gate, a slow shift
    {"whistle wind", PCOMB_FIFTHS, PDUST_RAIN, PLT_SHIFT, PLW_DRIFT, PP_DELAY,
     {55, 62, 0, 0, 0, 0, 0, 0},
     {{20, 25, 80, 90, 64, 64, 120, 10}, {30, 55, 20, 100, 70, 90, 30, 40}, {40, 110, 65, 40, 95, 105, 80, 80}},
     {40, 80, 100, 90, 110, 0, 0}},
    // 6: octaves only: noise and dust smeared into a cloud, the stretch drifting
    {"octave cloud", PCOMB_OCTAVES, PDUST_RAIN, PLT_STRETCH, PLW_DRIFT, 0,
     {36, 0, 0, 0, 0, 0, 0, 0},
     {{15, 18, 120, 80, 64, 64, 115, 15}, {50, 60, 80, 0, 60, 120, 60, 40}, {60, 100, 60, 30, 100, 115, 90, 70}},
     {40, 80, 100, 90, 90, 60, 0}},
    // 7: underwater: dark saws, a resonant low cutoff swaying
    {"underwater", PCOMB_HARMONIC, PDUST_RAIN, PLT_CUTOFF, PLW_SINE, PP_DELAY,
     {48, 0, 0, 0, 0, 0, 0, 0},
     {{22, 35, 0, 60, 64, 64, 62, 85}, {30, 45, 35, 0, 40, 80, 30, 50}, {0, 105, 60, 40, 90, 105, 80, 50}},
     {50, 90, 100, 100, 0, 0, 85}},
    // 8: stiff-string bells struck by a slow pulse, ringing on
    {"stiff bells", PCOMB_STIFF, PDUST_PULSE, PLT_SHIFT, PLW_SINE, PP_DELAY,
     {48, 55, 64, 0, 0, 0, 0, 0},
     {{10, 0, 127, 105, 64, 64, 127, 0}, {0, 105, 15, 0, 66, 115, 58, 0}, {0, 100, 65, 45, 90, 110, 80, 90}},
     {5, 60, 80, 80, 0, 127, 0}},
};
const int kNumPPresets = sizeof(kPPresets) / sizeof(kPPresets[0]);
const uint8_t kPVolumeInit = 100;

struct PEvent { uint8_t type, a, b, c; };
struct PMidi { uint8_t s, d1, d2, pad_; };
const int kPRing = 64;
const int kPEvents = 8;

#pragma GCC push_options
#pragma GCC optimize("Os")
struct PrismCtl {
    PMidi ring[kPRing];
    volatile uint8_t rhead, rtail;
    uint8_t knob[NUM_PPAGES][8];
    bool picked[NUM_PPAGES][8];
    int16_t anchor_phys[NUM_PPAGES][8];
    uint8_t anchor_val[NUM_PPAGES][8];
    uint8_t phys[8];
    bool phys_known[8];
    uint8_t fader[NUM_PF];
    bool fpicked[NUM_PF];
    int16_t fanchor_phys[NUM_PF];
    uint8_t fanchor_val[NUM_PF];
    uint8_t fphys[NUM_PF];
    bool fphys_known[NUM_PF];
    int page, preset, keys_mode, comb, dust_mode, lfo_target, lfo_wave;
    bool noise_keyed, saw_square, input_dry, delay_on, hold, pedal, freeze_latch;
    float bend, modwheel, tap_s, lfo_drift;
    float perf[NUM_PPERF];
    uint8_t down[128], latched[128], pedaled[128];
    int down_count;
    // the comb: the latched chord, and the notes of the gesture in progress
    uint8_t chord[kPCombMax], gesture[kPCombMax];
    int chord_n, gesture_n;
    float comb_f0[kPCombMax];     // gliding, bins
    uint32_t comb_version, capture, clear;
    // voices
    uint8_t s_note[kPVoices], s_key[kPVoices];
    bool s_gate[kPVoices];
    float s_vel[kPVoices];
    uint32_t s_trig[kPVoices], s_stamp[kPVoices];
    uint32_t ticks, stamp, last_tap, dice_count;
    Lfo lfo;
    PRng rng_dice;
    PEvent events[kPEvents];
    uint8_t ev_head, ev_count;
    uint32_t unmapped_seen[16][4];

    void push_event(uint8_t type, uint8_t a, uint8_t b = 0, uint8_t c = 0) {
        if (ev_count == kPEvents) return;
        PEvent &e = events[(ev_head + ev_count) % kPEvents];
        e.type = type; e.a = a; e.b = b; e.c = c;
        ev_count++;
    }
    bool pop_event(PEvent &e) {
        if (ev_count == 0) return false;
        e = events[ev_head];
        ev_head = (uint8_t)((ev_head + 1) % kPEvents);
        ev_count--;
        return true;
    }

    // ---- the comb
    // A new chord: sorted ascending; slot i glides from the old slot i (if
    // there was one), else starts on its note.
    void set_chord(const uint8_t *notes, int n) {
        uint8_t s[kPCombMax];
        int m = 0;
        for (int i = 0; i < n && m < kPCombMax; i++) if (notes[i]) s[m++] = notes[i];
        for (int i = 1; i < m; i++)
            for (int j = i; j > 0 && s[j - 1] > s[j]; j--) { const uint8_t t = s[j]; s[j] = s[j - 1]; s[j - 1] = t; }
        for (int i = 0; i < m; i++) {
            if (i >= chord_n || comb_f0[i] <= 0.0f) comb_f0[i] = p_note_bins((float)s[i]);
            chord[i] = s[i];
        }
        for (int i = m; i < kPCombMax; i++) { chord[i] = 0; comb_f0[i] = 0.0f; }
        chord_n = m;
        comb_version++;
        if (m > 0) push_event(PEV_CHORD, (uint8_t)m, s[0]);
    }

    // ---- presets and pickup
    void load(const PrismPreset &p) {
        for (int g = 0; g < NUM_PPAGES; g++)
            for (int k = 0; k < 8; k++) knob[g][k] = p.knob[g][k];
        for (int f = 0; f < 7; f++) fader[f] = p.fader[f];
        comb = p.comb % NUM_PCOMB;
        dust_mode = p.dust_mode % NUM_PDUST;
        lfo_target = p.lfo_target % NUM_PLT;
        lfo_wave = p.lfo_wave % NUM_PLW;
        noise_keyed = p.flags & PP_NOISE_KEYED;
        saw_square = p.flags & PP_SQUARE;
        input_dry = p.flags & PP_DRY;
        delay_on = p.flags & PP_DELAY;
        tap_s = 0.0f;
        set_chord(p.chord, kPCombMax);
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
        for (int f = 0; f < 7; f++) {
            const int d = (int)fphys[f] - (int)fader[f];
            fpicked[f] = fphys_known[f] && d >= -2 && d <= 2;
            fanchor_phys[f] = fphys_known[f] ? fphys[f] : -1;
            fanchor_val[f] = fader[f];
        }
    }
    void apply_preset(int i) {
        preset = i;
        load(kPPresets[i]);
        for (int g = 0; g < NUM_PPAGES; g++) reanchor_knobs(g);
        reanchor_faders();
        push_event(PEV_PRESET, (uint8_t)i);
    }
    // dice: the spectral page, tune, focus, shift, stretch, at random (in
    // playable ranges; shift and stretch near their centres half the time)
    void dice() {
        dice_count++;
        PRng &r = rng_dice;
        uint8_t *s = knob[PPAGE_SOUND], *g = knob[PPAGE_SPEC];
        s[PK_TUNE] = (uint8_t)(r.uni() * 127.0f);
        s[PK_FOCUS] = (uint8_t)(40.0f + r.uni() * 87.0f);
        s[PK_SHIFT] = r.uni() < 0.5f ? 64 : (uint8_t)(40.0f + r.uni() * 48.0f);
        s[PK_STRETCH] = r.uni() < 0.5f ? 64 : (uint8_t)(48.0f + r.uni() * 32.0f);
        for (int k = PG_BLUR; k <= PG_WIDTH; k++) g[k] = (uint8_t)(r.uni() * 127.0f);
        g[PG_GATE] = r.uni() < 0.6f ? 0 : g[PG_GATE];
        g[PG_TILT] = (uint8_t)(44.0f + r.uni() * 40.0f);
        comb = (int)(r.uni() * NUM_PCOMB) % NUM_PCOMB;
        comb_version++;
        reanchor_knobs(PPAGE_SOUND);
        reanchor_knobs(PPAGE_SPEC);
        push_event(PEV_DICE, (uint8_t)dice_count);
    }

    void init() {
        rhead = rtail = 0;
        for (int k = 0; k < 8; k++) { phys[k] = 0; phys_known[k] = false; }
        for (int f = 0; f < NUM_PF; f++) {
            fphys[f] = 0;
            fphys_known[f] = false;
            fpicked[f] = true;
            fanchor_phys[f] = -1;
        }
        page = PPAGE_SOUND;
        keys_mode = PKEYS_BOTH;
        hold = pedal = freeze_latch = false;
        bend = modwheel = tap_s = lfo_drift = 0.0f;
        for (int i = 0; i < NUM_PPERF; i++) perf[i] = 0.0f;
        for (int n = 0; n < 128; n++) down[n] = latched[n] = pedaled[n] = 0;
        down_count = 0;
        chord_n = gesture_n = 0;
        for (int i = 0; i < kPCombMax; i++) { chord[i] = gesture[i] = 0; comb_f0[i] = 0.0f; }
        comb_version = capture = clear = 0;
        for (int i = 0; i < kPVoices; i++) {
            s_note[i] = 60; s_key[i] = 255; s_gate[i] = false; s_vel[i] = 0.0f; s_trig[i] = 0; s_stamp[i] = 0;
        }
        ticks = stamp = last_tap = dice_count = 0;
        lfo.init();
        rng_dice.seed(0xD1CE5EEDu);
        ev_head = ev_count = 0;
        for (int c = 0; c < 16; c++)
            for (int w = 0; w < 4; w++) unmapped_seen[c][w] = 0;
        fader[PF_INPUT] = 0;
        fader[PF_VOL] = kPVolumeInit;
        apply_preset(0);
        ev_head = ev_count = 0;  // no log line for the power-on preset
        for (int g = 0; g < NUM_PPAGES; g++)
            for (int k = 0; k < 8; k++) {
                picked[g][k] = (g == PPAGE_SOUND);  // power-on page: knobs jump
                anchor_phys[g][k] = -1;
                anchor_val[g][k] = knob[g][k];
            }
        for (int f = 0; f < NUM_PF; f++) { fpicked[f] = true; fanchor_val[f] = fader[f]; }
        publish();
    }

    // ---- MIDI in: queued here, handled in tick()
    void midi(uint8_t s, uint8_t d1, uint8_t d2) {
        const uint8_t nx = (uint8_t)((rtail + 1) % kPRing);
        if (nx == rhead) return;  // full: drop
        ring[rtail].s = s; ring[rtail].d1 = d1; ring[rtail].d2 = d2;
        __asm__ volatile("" ::: "memory");
        rtail = nx;
    }

    // ---- voices
    int alloc(int note) {
        for (int i = 0; i < kPVoices; i++) if (s_key[i] == note) return i;  // the key again: its slot
        int best = -1;
        for (int i = 0; i < kPVoices; i++)  // released longest ago
            if (!s_gate[i] && (best < 0 || s_stamp[i] < s_stamp[best])) best = i;
        if (best < 0)
            for (int i = 0; i < kPVoices; i++)  // the oldest held
                if (best < 0 || s_stamp[i] < s_stamp[best]) best = i;
        return best;
    }
    void release_slot(int i) {
        if (!s_gate[i]) return;
        s_gate[i] = false;
        s_key[i] = 255;
        s_stamp[i] = ++stamp;
    }
    static float vel_unit(uint8_t v) { return clampf((float)v * (1.0f / 127.0f), 0.05f, 1.0f); }

    // ---- keys
    bool is_held(int n) const { return down[n] || latched[n] || pedaled[n]; }
    void key_on(int n, uint8_t v = 100) {
        if (!down[n]) {
            if (down_count == 0) gesture_n = 0;  // a new gesture
            down_count++;
        }
        down[n] = 1;
        if (hold) latched[n] = 1;
        if (pedal) pedaled[n] = 1;
        if (keys_mode != PKEYS_PLAY) {
            bool known = false;
            for (int i = 0; i < gesture_n; i++) known = known || gesture[i] == n;
            if (!known && gesture_n < kPCombMax) {
                gesture[gesture_n++] = (uint8_t)n;
                set_chord(gesture, gesture_n);
            }
        }
        if (keys_mode != PKEYS_TUNE) {
            const int i = alloc(n);
            s_note[i] = (uint8_t)n;
            s_key[i] = (uint8_t)n;
            s_vel[i] = vel_unit(v);
            s_gate[i] = true;
            s_trig[i]++;
            s_stamp[i] = ++stamp;
        }
    }
    void key_off(int n) {
        if (!down[n]) return;
        down[n] = 0;
        if (down_count > 0) down_count--;
        release_unheld();
    }
    void release_unheld() {
        for (int i = 0; i < kPVoices; i++)
            if (s_gate[i] && s_key[i] != 255 && !is_held(s_key[i])) release_slot(i);
    }
    void set_hold(bool on) {
        hold = on;
        push_event(PEV_HOLD, on);
        for (int n = 0; n < 128; n++) latched[n] = on ? down[n] : 0;
        if (!on) release_unheld();
    }
    void set_pedal(bool on) {
        if (on == pedal) return;
        pedal = on;
        for (int n = 0; n < 128; n++) pedaled[n] = on ? down[n] : 0;
        if (!on) release_unheld();
    }
    void all_off() {
        for (int n = 0; n < 128; n++) down[n] = latched[n] = pedaled[n] = 0;
        down_count = 0;
        release_unheld();
    }

    // ---- controls
    void set_page(int p, uint8_t src) {
        if (p != page) push_event(PEV_PAGE, (uint8_t)p, src);
        page = p;
        reanchor_knobs(p);
    }
    void on_knob(int k, uint8_t v) {
        const int p = page;
        if (Launchkey::follow(knob[p][k], picked[p][k], anchor_phys[p][k], anchor_val[p][k], v))
            push_event(PEV_PICKED, (uint8_t)p, (uint8_t)k, knob[p][k]);
        phys[k] = v;
        phys_known[k] = true;
        if (p == PPAGE_FX && k == PX_DTIME) tap_s = 0.0f;
    }
    void on_pot(int pc, uint8_t v, uint8_t cc) {
        const int pg = pc >> 3;  // pot modes 1, 2, 3 = SOUND, SPECTRAL, FX
        if (pg != page) set_page(pg, cc);
        on_knob(pc & 7, v);
    }
    void on_fader(int f, uint8_t v) {
        if (Launchkey::follow(fader[f], fpicked[f], fanchor_phys[f], fanchor_val[f], v))
            push_event(PEV_PICKED, kPPickedFader, (uint8_t)f, fader[f]);
        fphys[f] = v;
        fphys_known[f] = true;
    }
    void set_freeze(bool on) {
        if (on && !freeze_latch) capture++;
        freeze_latch = on;
        push_event(PEV_FREEZE, on);
    }
    void on_button(int b) {  // fader buttons, on every message (each press)
        switch (b) {
        case PB_KEYS: keys_mode = (keys_mode + 1) % NUM_PKEYS; push_event(PEV_KEYS, (uint8_t)keys_mode); break;
        case PB_LFOTGT: lfo_target = (lfo_target + 1) % NUM_PLT; push_event(PEV_LFOTGT, (uint8_t)lfo_target); break;
        case PB_LFOWAVE: lfo_wave = (lfo_wave + 1) % NUM_PLW; push_event(PEV_LFOWAVE, (uint8_t)lfo_wave); break;
        case PB_DELAY: delay_on = !delay_on; push_event(PEV_DELAY, delay_on); break;
        case PB_NOISE: noise_keyed = !noise_keyed; push_event(PEV_NOISE, noise_keyed); break;
        case PB_DUST: dust_mode = (dust_mode + 1) % NUM_PDUST; push_event(PEV_DUST, (uint8_t)dust_mode); break;
        case PB_SAWS: saw_square = !saw_square; push_event(PEV_SAWS, saw_square); break;
        case PB_DRY: input_dry = !input_dry; push_event(PEV_DRY, input_dry); break;
        case PB_PRESET: apply_preset((preset + 1) % kNumPPresets); break;
        default: break;
        }
    }
    void step_comb(int d) {
        const int c = comb + d;
        if (c < 0 || c >= NUM_PCOMB) return;
        comb = c;
        comb_version++;
        push_event(PEV_COMB, (uint8_t)c);
    }
    void on_tap() {
        const uint32_t dt = ticks - last_tap;
        if (last_tap != 0 && dt >= (uint32_t)(0.05f * kControlRate) && dt <= (uint32_t)(1.5f * kControlRate)) {
            tap_s = (float)dt / kControlRate;
            push_event(PEV_TAP, (uint8_t)clampf(tap_s * 100.0f, 0.0f, 255.0f));
        }
        last_tap = ticks == 0 ? 1 : ticks;
    }
    void on_pad(uint8_t n, uint8_t v, bool pressure) {
        const int i = Launchkey::pad_index(n);
        if (i < 0) return;
        if (i < 8) {
            if (!pressure && v > 0) apply_preset(i);
            return;
        }
        const int p = i - 8;
        if (p == PPERF_FREEZE && !pressure && v > 0) capture++;  // the strike captures
        perf[p] = p_unit(v);  // strike sets the amount, pressure then follows
    }
    void unmapped(uint8_t ch, uint8_t num, uint8_t v) {
        uint32_t &w = unmapped_seen[ch][num >> 5];
        const uint32_t bit = 1u << (num & 31);
        if (w & bit) return;
        w |= bit;
        push_event(PEV_UNMAPPED, (uint8_t)(ch + 1), num, v);
    }

    void handle(uint8_t status, uint8_t d1, uint8_t d2) {
        const uint8_t type = status & 0xF0, ch = status & 0x0F;
        if (type == 0x90 && ch == 0) {
            if (d2 > 0) key_on(d1 & 127, d2); else key_off(d1 & 127);
        } else if (type == 0x80 && ch == 0) {
            key_off(d1 & 127);
        } else if (type == 0xB0 && ch == 0) {
            const int pc = pot_cc(d1);
            if (pc >= 0) on_pot(pc, d2, d1);
            else if (d1 >= 71 && d1 <= 79) on_fader(d1 - 71, d2);
            else if (d1 >= 11 && d1 <= 19) on_button(d1 - 11);  // each press acts
            else if (d1 == 1) modwheel = p_unit(d2);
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
        } else if (type == 0xB0 && ch == 15 && d2 > 0) {
            switch (d1) {
            case 102: step_comb(-1); break;    // track <
            case 103: step_comb(+1); break;    // track >
            case 74: dice(); break;            // Capture MIDI
            case 75: set_freeze(!freeze_latch); break;  // Quantise
            case 76: on_tap(); break;          // Click
            case 77: apply_preset(0); push_event(PEV_RESET, 0); break;  // Undo
            case 115: set_hold(!hold); break;  // Play
            case 116: clear++; freeze_latch = false; push_event(PEV_CLEAR, 0); break;  // Stop
            case 51: case 52: case 104: case 105: case 106: case 107:  // free (106 + 107: the patch switch)
            case 117: case 118: break;
            default: unmapped(ch, d1, d2);
            }
        } else if (type == 0xB0 && ch != 15) {
            unmapped(ch, d1, d2);
        }
    }

    // Once per block: MIDI in, the comb's glide, the LFO, the buses.
    void tick() {
        ticks++;
        while (rhead != rtail) {
            const PMidi m = ring[rhead];
            __asm__ volatile("" ::: "memory");
            rhead = (uint8_t)((rhead + 1) % kPRing);
            handle(m.s, m.d1, m.d2);
        }
        const float gt = p_glide(knob[PPAGE_FX][PX_GLIDE]);
        const float gc = one_pole_coef(gt, kControlRate, kLog2_100);
        for (int i = 0; i < chord_n; i++) {
            const float t = p_note_bins((float)chord[i]);
            comb_f0[i] += gc * (t - comb_f0[i]);
        }
        publish();
    }

    void publish() {
        PrismBus &Bs = pbus();
        PrismParams &P = Bs.P;
        const uint8_t *s = knob[PPAGE_SOUND], *g = knob[PPAGE_SPEC], *x = knob[PPAGE_FX];
        const float *pf = perf;
        // the LFO (DRIFT: the S&H through a one-pole at the rate)
        const float hz = p_lfohz(s[PK_LFORATE]);
        const float raw = lfo.tick(hz, lfo_wave == PLW_SINE ? 0 : lfo_wave == PLW_TRIANGLE ? 1 : 4);
        lfo_drift += one_pole_coef(1.0f / hz, kControlRate, kLog2_100) * (raw - lfo_drift);
        const float lv = lfo_wave == PLW_DRIFT ? lfo_drift : raw;
        const float depth = clampf(p_unit(s[PK_LFODEPTH]) + modwheel, 0.0f, 1.0f) * lv;
        P.a = p_attack(fader[PF_A]);
        P.d = p_decay(fader[PF_D]);
        P.s = p_unit(fader[PF_S]);
        P.r = p_release(fader[PF_R]);
        P.noise = p_sq(fader[PF_NOISE]);
        P.dust = p_sq(fader[PF_DUST]);
        P.saws = p_sq(fader[PF_SAWS]);
        P.input = p_sq(fader[PF_INPUT]);
        P.noise_keyed = noise_keyed;
        P.saw_square = saw_square;
        P.input_dry = input_dry;
        P.dust_mode = dust_mode;
        P.dust_hz = p_dusthz(g[PG_DUST]);
        P.detune_ct = p_detune(g[PG_DETUNE]);
        P.bend_st = 2.0f * bend;
        // the spectrum: knobs, then the LFO and the pads
        float tune = p_unit(s[PK_TUNE]), focus = p_focus(s[PK_FOCUS]);
        float shift = p_shift(s[PK_SHIFT]), stretch = p_stretch(s[PK_STRETCH]), cut = p_cut(s[PK_CUT]);
        switch (lfo_target) {
        case PLT_SHIFT: shift += depth * (500.0f / kPBinHz); break;
        case PLT_STRETCH: stretch *= fast_exp2(0.25f * depth); break;
        case PLT_CUTOFF: if (cut < 1e5f) cut *= fast_exp2(3.0f * depth); break;
        default: tune = clampf(tune + 0.5f * depth, 0.0f, 1.0f); break;
        }
        shift -= pf[PPERF_DIVE] * (1500.0f / kPBinHz);
        if (pf[PPERF_TUNE] > 0.0f) { tune = clampf(tune + pf[PPERF_TUNE], 0.0f, 1.0f); focus *= 1.0f - 0.7f * pf[PPERF_TUNE]; }
        P.tune = tune;
        P.focus = focus;
        P.shift = shift;
        P.stretch = stretch;
        P.cut = cut;
        P.res = p_unit(s[PK_RES]);
        P.tilt = p_tilt(g[PG_TILT]);
        const float bt = p_blur_t(g[PG_BLUR]) + 6.0f * pf[PPERF_BLUR];
        P.blur_c = one_pole_coef(bt, kPHopRate, kLog2_100);
        const float st = p_sus_t(g[PG_SUSTAIN]);
        P.sus_g = st > 0.0f ? fast_exp2(-9.96578428f / (st * kPHopRate)) : 0.0f;
        P.smear = clampf(p_unit(g[PG_SMEAR]) + pf[PPERF_SMEAR], 0.0f, 1.0f);
        P.gate = clampf(p_unit(g[PG_GATE]) + 0.9f * pf[PPERF_GATE], 0.0f, 1.0f);
        P.width = p_unit(g[PG_WIDTH]);
        P.scatter = pf[PPERF_SCATTER];
        P.freeze = (freeze_latch || pf[PPERF_FREEZE] > 0.0f) ? 1.0f : 0.0f;
        P.capture = capture;
        P.clear = clear;
        P.comb_type = comb;
        P.comb_count = chord_n;
        for (int i = 0; i < kPCombMax; i++) { P.comb_note[i] = (float)chord[i]; P.comb_f0[i] = comb_f0[i]; }
        P.comb_version = comb_version;
        P.level = 1.0f;
        for (int i = 0; i < kPVoices; i++) {
            Bs.note[i] = s_note[i];
            Bs.gate[i] = s_gate[i];
            Bs.trig[i] = s_trig[i];
            Bs.vel[i] = s_vel[i];
        }
        // freak's Bus: delay, reverb, volume (fx_delay_st, fx_reverb, the master gain)
        Bus &b = bus();
        const float th = pf[PPERF_THROW];
        b.delay_on = delay_on || th > 0.0f;
        b.delay_t = tap_s > 0.0f ? tap_s : p_dtime(x[PX_DTIME]);
        b.delay_fb = clampf(0.95f * p_unit(x[PX_DFB]) + 0.4f * th, 0.0f, 0.95f);
        b.delay_mix = th > 0.0f ? clampf(p_unit(x[PX_DMIX]) + 0.6f * th, 0.0f, 1.0f) : p_unit(x[PX_DMIX]);
        b.rev_amount = p_unit(x[PX_RAMOUNT]);
        b.rev_time = p_unit(x[PX_RTIME]);
        b.rev_diff = p_unit(x[PX_RDIFF]);
        b.rev_lp = p_unit(x[PX_RLP]);
        b.master = p_sq(fader[PF_VOL]);
    }
};
#pragma GCC pop_options

}  // namespace freak

#endif
