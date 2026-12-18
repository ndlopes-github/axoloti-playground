// dream_ctl.h: maps a Launchkey 49 MK3 (standalone mode) onto the "dream"
// patch: a generator that plays by itself (lib/dream_gen.h) through soft
// voices (lib/dream_voice.h). This file is the single source of truth for
// docs/dream_cheatsheet.tex.
//
// The keys set the harmony; the generator plays it. A gesture is every key
// pressed from the first one down until all are up again:
//  - one pitch class (one key, or one key in several octaves): the scale
//    chosen with Track < > on that root (power-on: the preset's);
//  - two or more: exactly those pitch classes (a chord, spread over the
//    layers' octaves).
// The harmony stays when the keys come up (latched) until the next gesture.
// KEYS (fader button 3) steps through SET (keys only set the harmony),
// SET + PLAY (they also sound, as a normal synth over the generator; the
// power-on mode) and PLAY (they only sound; the harmony stays). HOLD (Play)
// keeps the played keys sounding, the sustain pedal while it is down.
//
// The layout follows the common ground of every patch (lib/launchkey_ctl.h;
// Nuno, 2026-12-01) where it fits, and Nuno's rule of 2026-12-05 (a switch
// sits under the slider it modifies):
// Faders 1-8 (the played controls on the faders since 2026-12-18; Nuno:
//   "The sliders are preferable to edit in realtime than pots"): DRIFT RATE,
//   DRIFT (the drift stands in for the LFO: slow random motion of each
//   voice's pitch and timbre), CUTOFF, RESONANCE, DEEP, MID, HIGH, AIR (the
//   four layers' levels, as drawbars); fader 9: volume.
// Knobs, SOUND page (pot mode 1): ATTACK, DECAY, SUSTAIN, RELEASE (every
//   voice), TIMBRE (the phase-modulation index), COLOR (the modulator's
//   ratio, 8 steps), DETUNE (a second carrier, its level and detune), WIDTH
//   (stereo spread).
// Knobs, GEN page (pot mode 2): DENSITY, CYCLE (4 .. 40 s), SPREAD (how far
//   the loops' periods differ), RANGE (0.5 .. 3 octaves per layer), REGISTER
//   (the MID layer's centre, C2 .. C6), MUTATE, DYNAMICS, SHIMMER.
// Knobs, FX page (pot mode 3): GLIDE (a struck note slides from its loop's
//   last note), DELAY TIME, FB, MIX, REVERB, REVERB TIME, DIFFUSION, LOWPASS.
// The values keep their storage groups (knob[SOUND] drift rate .. resonance,
// fader[] attack .. air, as before 2026-12-18), so presets and saves keep
// their meaning; kDPanelKnob / kDPanelFader say which control moves which
// value. Knobs and faders pick up (Launchkey::follow) after a preset or a
// page change, per value (as quartet_ctl.h).
// Fader buttons (each press acts): 1 DRIFT shape (SMOOTH, SINE, STEPS: the
//   common ground's LFO wave, under the DRIFT RATE fader), 2 GLIDE, 3 KEYS
//   (SET, SET + PLAY, PLAY; buttons 1 and 3 swapped on 2026-12-18), 4 DELAY, 5-8 the layers DEEP, MID, HIGH, AIR on/off (under their
//   faders, as groove's mutes), 9 next preset.
// Track < >: the scale (major pentatonic, minor pentatonic, lydian, dorian,
//   aeolian, suspended, fifths, whole tone). Capture MIDI: dice (new loops:
//   phases, periods' offsets, notes). Quantise: FREEZE (latched: nothing new,
//   every note holds). Click: tap tempo for the delay. Undo: preset 1.
//   Play: HOLD. Stop: PAUSE (the generator stops; notes ring out; again to
//   go on).
// Top pads: presets 1-8. Bottom pads, while held, harder = more: FREEZE,
//   SWELL (opens the low-pass), SHIMMER (octaves above, brighter), SCATTER
//   (denser, up to twice as fast), HUSH (sparser and quieter), WARBLE (a
//   slow pitch wobble on everything), THROW (into the delay), BLOOM (more
//   reverb). Mod wheel: more drift. Pitch bend: +-2 semitones.
// The PATCH pad mode's bottom row (ch 14) loads patches 9-16 (the patch
// switcher): this controller leaves ch 14 alone.
//
// Voices. kDVoices slots; a note (struck or played) takes, in order: a slot
// already on that note (if not held by a key), the slot released longest
// ago, the generator's slot struck longest ago; with every slot held by a
// key, a struck note is dropped. A struck note holds for its time, then
// releases.
//
// MIDI arrives in another thread: midi() only queues it (one producer),
// tick() handles it in the DSP thread (one consumer), as quartet_ctl.h.
// Header-only, C++11, no allocation; every type is a POD.
#ifndef DREAM_CTL_H
#define DREAM_CTL_H

#include <stdint.h>

#include "launchkey_ctl.h"
#include "dream_gen.h"

namespace freak {

enum { DPAGE_SOUND, DPAGE_GEN, DPAGE_FX, NUM_DPAGES };
enum { DK_DRIFTHZ, DK_DRIFT, DK_TIMBRE, DK_COLOR, DK_DETUNE, DK_WIDTH, DK_CUT, DK_RES };
enum { DG_DENSITY, DG_CYCLE, DG_SPREAD, DG_RANGE, DG_REG, DG_MUTATE, DG_DYN, DG_SHIMMER };
enum { DX_GLIDE, DX_DTIME, DX_DFB, DX_DMIX, DX_RAMOUNT, DX_RTIME, DX_RDIFF, DX_RLP };
enum { DF_A, DF_D, DF_S, DF_R, DF_DEEP, DF_MID, DF_HIGH, DF_AIR, DF_VOL, NUM_DF };
enum { DB_DRIFT, DB_GLIDE, DB_KEYS, DB_DELAY, DB_DEEP, DB_MID, DB_HIGH, DB_AIR, DB_PRESET };
enum { DPERF_FREEZE, DPERF_SWELL, DPERF_SHIMMER, DPERF_SCATTER, DPERF_HUSH, DPERF_WARBLE, DPERF_THROW,
       DPERF_BLOOM, NUM_DPERF };
enum { DKEYS_SET, DKEYS_BOTH, DKEYS_PLAY, NUM_DKEYS };
static const char *const kDKeysNames[NUM_DKEYS] = {"SET (harmony only)", "SET + PLAY", "PLAY (harmony stays)"};
enum { DEV_PAGE, DEV_PRESET, DEV_RESET, DEV_DICE, DEV_SCALE, DEV_HARMONY, DEV_KEYS, DEV_GLIDE, DEV_DELAY,
       DEV_DRIFT, DEV_LAYER, DEV_HOLD, DEV_PAUSE, DEV_FREEZE, DEV_TAP, DEV_PICKED, DEV_UNMAPPED };
const uint8_t kDPickedFader = 3;  // DEV_PICKED a: page 0..2 for knobs, 3 for faders
// A value's id: DV_SOUND + DK_*, DV_GEN + DG_*, DV_FX + DX_*, DV_FADER + DF_*.
enum { DV_SOUND = 0, DV_GEN = 8, DV_FX = 16, DV_FADER = 24, NUM_DV = 24 + NUM_DF };
// The panel (2026-12-18): the value each physical control moves. Every id
// appears exactly once (tested), so each value has one control, and its
// pickup state is the value's.
static const uint8_t kDPanelKnob[NUM_DPAGES][8] = {
    {DV_FADER + DF_A, DV_FADER + DF_D, DV_FADER + DF_S, DV_FADER + DF_R,  // SOUND knobs 1-4: the envelope
     DV_SOUND + DK_TIMBRE, DV_SOUND + DK_COLOR, DV_SOUND + DK_DETUNE, DV_SOUND + DK_WIDTH},
    {DV_GEN + DG_DENSITY, DV_GEN + DG_CYCLE, DV_GEN + DG_SPREAD, DV_GEN + DG_RANGE,
     DV_GEN + DG_REG, DV_GEN + DG_MUTATE, DV_GEN + DG_DYN, DV_GEN + DG_SHIMMER},
    {DV_FX + DX_GLIDE, DV_FX + DX_DTIME, DV_FX + DX_DFB, DV_FX + DX_DMIX,
     DV_FX + DX_RAMOUNT, DV_FX + DX_RTIME, DV_FX + DX_RDIFF, DV_FX + DX_RLP}};
static const uint8_t kDPanelFader[NUM_DF] = {
    DV_SOUND + DK_DRIFTHZ, DV_SOUND + DK_DRIFT, DV_SOUND + DK_CUT, DV_SOUND + DK_RES,  // faders 1-4: played
    DV_FADER + DF_DEEP, DV_FADER + DF_MID, DV_FADER + DF_HIGH, DV_FADER + DF_AIR, DV_FADER + DF_VOL};
static const char *const kDPageNames[NUM_DPAGES] = {"SOUND", "GEN", "FX"};
static const char *const kDNoteNames[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};

// Knob and fader maps (v = 0..127); the curves are my choice.
inline float d_unit(uint8_t v) { return (float)v * (1.0f / 127.0f); }
inline float d_sq(uint8_t v) { const float u = d_unit(v); return u * u; }
inline float d_drifthz(uint8_t v) { return 0.02f * fast_exp2(6.64385619f * d_unit(v)); }  // 0.02 .. 2 Hz
inline float d_index(uint8_t v) { return kDMaxIndex * d_sq(v); }                           // 0 .. 3 rad
inline int d_ratio(uint8_t v) { const int s = (int)v * kDNumRatios / 128; return s < kDNumRatios ? s : kDNumRatios - 1; }
inline float d_d2(uint8_t v) { return clampf(1.6f * d_unit(v), 0.0f, 0.8f); }           // second carrier level
inline float d_detune(uint8_t v) { return 2.0f + 10.0f * d_unit(v); }                     // 2 .. 12 cents
inline float d_cut(uint8_t v) { return 10.0f * d_unit(v); }                               // 20 Hz .. 20 kHz
inline float d_q(uint8_t v) { return 0.5f + 5.5f * d_sq(v); }                             // Q 0.5 .. 6
inline float d_cycle(uint8_t v) { return kDMinCycle * fast_exp2(3.32192809f * d_unit(v)); }  // 4 .. 40 s
inline float d_spread(uint8_t v) { return kDMaxSpread * d_unit(v); }
inline float d_range(uint8_t v) { return 0.5f + 2.5f * d_unit(v); }                       // octaves
inline int d_reg(uint8_t v) { return 36 + (int)(48.0f * d_unit(v) + 0.5f); }              // C2 .. C6
inline float d_glide(uint8_t v) { return 4.0f * d_sq(v); }                                // 0 .. 4 s
inline float d_attack(uint8_t v) { return 0.05f * fast_exp2(7.32192809f * d_unit(v)); }   // 50 ms .. 8 s
inline float d_decay(uint8_t v) { return 0.1f * fast_exp2(6.64385619f * d_unit(v)); }     // 0.1 .. 10 s
inline float d_release(uint8_t v) { return 0.2f * fast_exp2(6.22881869f * d_unit(v)); }   // 0.2 .. 15 s
inline float d_dtime(uint8_t v) { return clampf(0.05f * fast_exp2(5.0f * d_unit(v)), 0.05f, 1.55f); }  // 50 ms .. 1.55 s

// Presets: root, scale, drift shape, flags, the three knob pages, faders 1-8
// (not the volume), the seed of the loops. Chosen from the parameter
// meanings, not tuned by ear.
enum { DP_GLIDE = 1, DP_DELAY = 2 };
struct DreamPreset {
    const char *name;
    uint8_t root, scale, drift_shape, flags, layers;  // layers: bit L = layer L on
    uint8_t knob[NUM_DPAGES][8];
    uint8_t fader[8];
    uint32_t seed;
};
// knob[SOUND]: drift rate, drift, timbre, color, detune, width, cutoff, resonance
// knob[GEN]:   density, cycle, spread, range, register, mutate, dynamics, shimmer
// knob[FX]:    glide, delay time, fb, mix, reverb, reverb time, diffusion, lowpass
// fader:       attack, decay, sustain, release, deep, mid, high, air
static const DreamPreset kDPresets[] = {
    // 1: D lydian, warm (ratio 1), slow 12 s cycles, every layer, long tails
    {"slow tide", 2, DSC_LYDIAN, DRIFT_SMOOTH, DP_DELAY, 0xF,
     {{40, 50, 60, 20, 60, 100, 95, 15}, {85, 50, 70, 70, 64, 40, 50, 25}, {0, 110, 70, 45, 90, 100, 80, 70}},
     {80, 90, 90, 100, 80, 110, 90, 60}, 0x1A2B3C4Du},
    // 2: high and glassy: ratio 3.5, shimmer, short attack, A minor pentatonic
    {"glass garden", 9, DSC_PENTA_MIN, DRIFT_SINE, DP_DELAY, 0xE,
     {{50, 35, 75, 85, 30, 110, 110, 20}, {80, 36, 90, 70, 80, 50, 70, 70}, {0, 100, 75, 50, 85, 95, 80, 90}},
     {20, 85, 30, 90, 0, 90, 110, 80}, 0x0BADF00Du},
    // 3: deep water: low register, dark, slow, fifths on F
    {"deep water", 5, DSC_FIFTHS, DRIFT_SMOOTH, 0, 0x7,
     {{25, 60, 45, 16, 70, 80, 60, 25}, {80, 70, 60, 60, 40, 30, 40, 10}, {30, 120, 55, 30, 85, 105, 90, 50}},
     {100, 100, 100, 110, 120, 90, 50, 0}, 0x5EA5EA5Eu},
    // 4: morning mist: C major pentatonic, soft, wide, hollow (ratio 2)
    {"morning mist", 0, DSC_PENTA_MAJ, DRIFT_SMOOTH, DP_DELAY | DP_GLIDE, 0xF,
     {{45, 45, 50, 40, 50, 120, 100, 10}, {90, 44, 80, 80, 66, 50, 40, 30}, {40, 105, 65, 40, 90, 100, 80, 75}},
     {90, 90, 95, 100, 60, 110, 90, 70}, 0xC0FFEE11u},
    // 5: E dorian, slow drift in steps, a little resonance
    {"drifting bells", 4, DSC_DORIAN, DRIFT_STEPS, DP_DELAY, 0xE,
     {{60, 55, 70, 70, 40, 100, 105, 50}, {75, 40, 100, 75, 72, 60, 60, 45}, {0, 95, 80, 55, 85, 100, 80, 85}},
     {10, 95, 30, 95, 0, 110, 115, 90}, 0xBE11BE11u},
    // 6: suspended on G, slow and sparse, the glide on
    {"open sky", 7, DSC_SUS, DRIFT_SMOOTH, DP_GLIDE | DP_DELAY, 0xF,
     {{30, 50, 55, 32, 60, 110, 90, 15}, {65, 75, 110, 90, 64, 50, 40, 40}, {60, 115, 60, 38, 85, 100, 85, 70}},
     {110, 100, 100, 115, 70, 100, 90, 80}, 0x0FEEDBEEu},
    // 7: whole tone on Bb: shimmer, a fast drift, a dream of a dream
    {"aurora", 10, DSC_WHOLE, DRIFT_SINE, DP_DELAY, 0xF,
     {{80, 60, 65, 60, 70, 127, 100, 30}, {85, 45, 127, 90, 70, 70, 60, 90}, {20, 90, 60, 40, 85, 100, 90, 80}},
     {70, 90, 90, 100, 50, 75, 80, 80}, 0xA0B0C0D0u},
    // 8: night pool: A aeolian, low and close, dense, short cycles
    {"night pool", 9, DSC_AEOLIAN, DRIFT_SMOOTH, 0, 0x7,
     {{35, 40, 55, 24, 50, 90, 80, 20}, {105, 25, 50, 50, 52, 60, 70, 20}, {0, 80, 60, 35, 80, 90, 80, 60}},
     {60, 85, 70, 90, 100, 110, 70, 0}, 0x13579BDFu},
};
const int kNumDPresets = sizeof(kDPresets) / sizeof(kDPresets[0]);
const uint8_t kDVolumeInit = 100;

struct DEvent { uint8_t type, a, b, c; };
struct DMidi { uint8_t s, d1, d2, pad_; };
const int kDRing = 64;
const int kDEvents = 8;

#pragma GCC push_options
#pragma GCC optimize("Os")
struct DreamCtl {
    DMidi ring[kDRing];
    volatile uint8_t rhead, rtail;
    uint8_t knob[NUM_DPAGES][8];   // the values, by group (DV_*)
    uint8_t fader[NUM_DF];
    bool picked[NUM_DV];           // pickup (Launchkey::follow), per value: its one control's
    int16_t anchor_phys[NUM_DV];
    uint8_t anchor_val[NUM_DV];
    uint8_t phys[8];               // where each physical knob was last (one set for all pages)
    bool phys_known[8];
    uint8_t fphys[NUM_DF];         // where each physical fader was last
    bool fphys_known[NUM_DF];
    int page, preset, keys_mode, drift_shape, scale, root;
    bool glide, delay_on, layer_on[kDLayers], hold, pedal, paused, freeze_latch, harmony_is_scale;
    uint16_t chord_mask;         // the harmony when it is a chord
    uint16_t gesture_mask;       // pitch classes of the current gesture
    int down_count;
    float bend, modwheel, tap_s, warble_ph;
    float perf[NUM_DPERF];
    uint8_t down[128], latched[128], pedaled[128];
    // voice slots
    uint8_t s_note[kDVoices], s_key[kDVoices];  // s_key: the key that holds it, or 255
    float s_from[kDVoices], s_vel[kDVoices], s_pan[kDVoices];
    bool s_gate[kDVoices];
    int32_t s_hold[kDVoices];                   // ticks left of a struck note
    uint32_t s_trig[kDVoices], s_stamp[kDVoices];
    uint32_t ticks, stamp, last_tap, dice_count, dropped;
    uint8_t last_key;
    DGen gen;
    DGenParams gp;
    DEvent events[kDEvents];
    uint8_t ev_head, ev_count;
    uint32_t unmapped_seen[16][4];
    uint32_t seed0;             // the loops' seed: the preset's, or a saved preset's
    PsGesture psg;              // Device Lock / Select + a preset pad (preset_store.h)

    void push_event(uint8_t type, uint8_t a, uint8_t b = 0, uint8_t c = 0) {
        if (ev_count == kDEvents) return;
        DEvent &e = events[(ev_head + ev_count) % kDEvents];
        e.type = type; e.a = a; e.b = b; e.c = c;
        ev_count++;
    }
    bool pop_event(DEvent &e) {
        if (ev_count == 0) return false;
        e = events[ev_head];
        ev_head = (uint8_t)((ev_head + 1) % kDEvents);
        ev_count--;
        return true;
    }

    // ---- harmony
    uint16_t harmony_mask() const {
        return harmony_is_scale ? d_rot12(kDScaleMask[scale], root) : chord_mask;
    }
    void apply_harmony() {
        gen.set_mask(harmony_mask());
        const uint16_t m = harmony_mask();
        push_event(DEV_HARMONY, harmony_is_scale ? 0 : 1, (uint8_t)(harmony_is_scale ? root : (m >> 8)),
                   (uint8_t)(harmony_is_scale ? scale : (m & 0xFF)));
    }

    // ---- presets and pickup
    void load(const DreamPreset &p) {
        for (int g = 0; g < NUM_DPAGES; g++)
            for (int k = 0; k < 8; k++) knob[g][k] = p.knob[g][k];
        for (int f = 0; f < 8; f++) fader[f] = p.fader[f];
        root = p.root % 12;
        scale = p.scale % NUM_DSC;
        drift_shape = p.drift_shape % NUM_DRIFT;
        glide = p.flags & DP_GLIDE;
        delay_on = p.flags & DP_DELAY;
        for (int L = 0; L < kDLayers; L++) layer_on[L] = (p.layers >> L) & 1;
        harmony_is_scale = true;
        tap_s = 0.0f;
        seed0 = p.seed;
    }
    // The value with id (DV_*).
    uint8_t &val(int id) { return id < DV_FADER ? knob[id >> 3][id & 7] : fader[id - DV_FADER]; }
    // Value id's pickup from its control's position (known: the control has
    // sent a position): picked within 2 steps, else scaled from there on.
    void anchor(int id, bool known, uint8_t pos) {
        const int d = (int)pos - (int)val(id);
        picked[id] = known && d >= -2 && d <= 2;
        anchor_phys[id] = known ? pos : -1;
        anchor_val[id] = val(id);
    }
    void reanchor_knobs(int g) {
        for (int k = 0; k < 8; k++) anchor(kDPanelKnob[g][k], phys_known[k], phys[k]);
    }
    void reanchor_faders() {  // not the volume: a preset does not set it
        for (int f = 0; f < NUM_DF; f++)
            if (kDPanelFader[f] != DV_FADER + DF_VOL) anchor(kDPanelFader[f], fphys_known[f], fphys[f]);
    }
    // The loops' seed now: the preset's, or after DICE the dice's.
    uint32_t loop_seed() const { return seed0 ^ (dice_count * 0x9E3779B9u); }
    // Saved presets (preset_store.h): what load() sets, as the panel has it:
    // the harmony as the keys left it (a scale on its root, or a chord), the
    // loops' seed after any DICE (a recall starts those loops from their
    // start). Not saved: the volume (as in a preset), KEYS, HOLD, FREEZE,
    // PAUSE, a tapped delay time.
    // Tags: 1-3 knob pages, 4 faders 1-8, 5 root, 6 scale, 7 drift shape,
    // 8 glide, 9 delay, 10 layers on (bit L), 11 chord (u16 pitch-class
    // mask, 0 = the scale), 12 seed (u32).
    PS_COLD(dream_save) void save_fields(PsWriter &w) const {
        for (int g = 0; g < NUM_DPAGES; g++) w.raw((uint8_t)(1 + g), knob[g], 8);
        w.raw(4, fader, 8);
        w.u8(5, root); w.u8(6, scale); w.u8(7, drift_shape); w.u8(8, glide); w.u8(9, delay_on);
        int layers = 0;
        for (int L = 0; L < kDLayers; L++) layers |= (layer_on[L] ? 1 : 0) << L;
        w.u8(10, layers);
        uint8_t b[4];
        ps_put16(b, harmony_is_scale ? 0u : (uint32_t)chord_mask);
        w.raw(11, b, 2);
        ps_put32(b, loop_seed());
        w.raw(12, b, 4);
    }
    PS_COLD(dream_recall) void recall_fields(const PsReader &r) {
        for (int g = 0; g < NUM_DPAGES; g++) r.bytes((uint8_t)(1 + g), knob[g], 8, 128);
        r.bytes(4, fader, 8, 128);
        r.u8(5, root, 12); r.u8(6, scale, NUM_DSC); r.u8(7, drift_shape, NUM_DRIFT);
        r.flag(8, glide); r.flag(9, delay_on);
        uint8_t layers;
        if (r.u8(10, layers, 1 << kDLayers))
            for (int L = 0; L < kDLayers; L++) layer_on[L] = (layers >> L) & 1;
        uint8_t b[4];
        if (r.raw(11, b, 2)) {  // a chord has two pitch classes or more (one is a scale)
            const uint32_t m = ps_get16(b);
            if (m == 0) harmony_is_scale = true;
            else if (m < 0x1000 && (m & (m - 1)) != 0) { harmony_is_scale = false; chord_mask = (uint16_t)m; }
        }
        if (r.raw(12, b, 4)) seed0 = ps_get32(b);
    }
    PS_COLD(dream_recall_saved) void recall_saved(int i) {
        if (ps_saved(i)) recall_fields(ps_reader(i));
    }
    // A preset pad: recall, or with Device Lock held save the panel there,
    // with Device Select give the slot its built-in back.
    PS_COLD(dream_preset_pad) void preset_pad(int i) {
        const int g = psg.take(ticks);
        if (g == PSG_SAVE) {
            if (ps_save(*this, i)) preset = i;
            return;
        }
        if (g == PSG_RESTORE) ps_clear(i);
        apply_preset(i);
    }
    // A preset starts its own music: the loops from its seed, the old struck
    // notes released (they ring out), the first note after about 0.4 s.
    void apply_preset(int i) {
        preset = i;
        load(kDPresets[i]);
        recall_saved(i);
        for (int g = 0; g < NUM_DPAGES; g++) reanchor_knobs(g);
        reanchor_faders();
        release_struck();
        dice_count = 0;
        gen.init(seed0, harmony_mask());
        update_gen_params();
        gen.start_soon(gp, 0.4f);
        push_event(DEV_PRESET, (uint8_t)i);
    }
    void dice() {
        dice_count++;
        gen.seed(loop_seed());
        update_gen_params();
        gen.start_soon(gp, 0.3f);
        push_event(DEV_DICE, (uint8_t)dice_count);
    }

    void init() {
        rhead = rtail = 0;
        for (int k = 0; k < 8; k++) { phys[k] = 0; phys_known[k] = false; }
        for (int f = 0; f < NUM_DF; f++) { fphys[f] = 0; fphys_known[f] = false; }
        page = DPAGE_SOUND;
        keys_mode = DKEYS_BOTH;
        hold = pedal = paused = freeze_latch = false;
        chord_mask = gesture_mask = 0;
        down_count = 0;
        bend = modwheel = tap_s = warble_ph = 0.0f;
        for (int i = 0; i < NUM_DPERF; i++) perf[i] = 0.0f;
        for (int n = 0; n < 128; n++) down[n] = latched[n] = pedaled[n] = 0;
        for (int i = 0; i < kDVoices; i++) {
            s_note[i] = 60; s_key[i] = 255; s_from[i] = 60.0f; s_vel[i] = 0.0f; s_pan[i] = 0.0f;
            s_gate[i] = false; s_hold[i] = 0; s_trig[i] = 0; s_stamp[i] = 0;
        }
        ticks = stamp = last_tap = dice_count = dropped = 0;
        last_key = 60;
        ev_head = ev_count = 0;
        for (int c = 0; c < 16; c++)
            for (int w = 0; w < 4; w++) unmapped_seen[c][w] = 0;
        fader[DF_VOL] = kDVolumeInit;
        psg.init();
        apply_preset(0);  // a saved preset 1 if there is one
        ev_head = ev_count = 0;  // no log line for the power-on preset
        for (int id = 0; id < NUM_DV; id++) {
            picked[id] = id < DV_GEN || id >= DV_FADER;  // the SOUND page and the faders jump at power-on
            anchor_phys[id] = -1;
            anchor_val[id] = val(id);
        }
        publish();
    }

    // ---- MIDI in: queued here, handled in tick()
    void midi(uint8_t s, uint8_t d1, uint8_t d2) {
        const uint8_t next = (uint8_t)((rtail + 1) % kDRing);
        if (next == rhead) return;  // full: drop
        ring[rtail].s = s; ring[rtail].d1 = d1; ring[rtail].d2 = d2;
        __asm__ volatile("" ::: "memory");
        rtail = next;
    }

    // ---- voice slots
    int alloc(int note, bool for_key) {
        int best = -1;
        for (int i = 0; i < kDVoices && best < 0; i++)  // already on that note, not a key's
            if (s_note[i] == note && s_key[i] == 255 && (s_gate[i] || s_stamp[i] != 0)) best = i;
        if (best >= 0 && for_key && s_gate[best]) best = -1;  // a key does not take a sounding struck note
        if (best < 0)
            for (int i = 0; i < kDVoices; i++)  // released longest ago
                if (!s_gate[i] && (best < 0 || s_stamp[i] < s_stamp[best])) best = i;
        if (best < 0)
            for (int i = 0; i < kDVoices; i++)  // the generator's, struck longest ago
                if (s_key[i] == 255 && (best < 0 || s_stamp[i] < s_stamp[best])) best = i;
        return best;
    }
    void start_slot(int i, int note, float from, float vel, float pan, int32_t hold_ticks, uint8_t key) {
        s_note[i] = (uint8_t)note;
        s_from[i] = from;
        s_vel[i] = vel;
        s_pan[i] = pan;
        s_hold[i] = hold_ticks;
        s_key[i] = key;
        s_gate[i] = true;
        s_trig[i]++;
        s_stamp[i] = ++stamp;
    }
    void release_slot(int i) {
        if (!s_gate[i]) return;
        s_gate[i] = false;
        s_key[i] = 255;
        s_stamp[i] = ++stamp;
    }
    void release_struck() {
        for (int i = 0; i < kDVoices; i++)
            if (s_key[i] == 255) release_slot(i);
    }

    // ---- keys
    bool is_held(int n) const { return down[n] || latched[n] || pedaled[n]; }
    void key_on(int n, uint8_t v = 100) {
        if (!down[n]) {
            if (down_count == 0) gesture_mask = 0;  // a new gesture
            down_count++;
        }
        down[n] = 1;
        if (hold) latched[n] = 1;
        if (pedal) pedaled[n] = 1;
        if (keys_mode != DKEYS_PLAY) {
            gesture_mask = (uint16_t)(gesture_mask | (1u << (n % 12)));
            int count = 0;
            for (int c = 0; c < 12; c++) count += (gesture_mask >> c) & 1;
            if (count == 1) { harmony_is_scale = true; root = n % 12; }
            else { harmony_is_scale = false; chord_mask = gesture_mask; }
            apply_harmony();
        }
        if (keys_mode != DKEYS_SET) {
            for (int i = 0; i < kDVoices; i++)  // the key again: its own slot restarts
                if (s_key[i] == n) { start_slot(i, n, (float)n, s_unit_vel(v), 0.0f, -1, (uint8_t)n); last_key = (uint8_t)n; return; }
            const int i = alloc(n, true);
            if (i >= 0) start_slot(i, n, glide ? (float)last_key : (float)n, s_unit_vel(v), 0.0f, -1, (uint8_t)n);
            last_key = (uint8_t)n;
        }
    }
    static float s_unit_vel(uint8_t v) { return clampf((float)v * (1.0f / 127.0f), 0.05f, 1.0f); }
    void key_off(int n) {
        if (!down[n]) return;
        down[n] = 0;
        if (down_count > 0) down_count--;
        release_unheld();
    }
    void release_unheld() {
        for (int i = 0; i < kDVoices; i++)
            if (s_gate[i] && s_key[i] != 255 && !is_held(s_key[i])) release_slot(i);
    }
    void set_hold(bool on) {
        hold = on;
        push_event(DEV_HOLD, on);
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
        if (p != page) push_event(DEV_PAGE, (uint8_t)p, src);
        page = p;
        reanchor_knobs(p);
    }
    void on_knob(int k, uint8_t v) {
        const int id = kDPanelKnob[page][k];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(DEV_PICKED, (uint8_t)page, (uint8_t)k, val(id));
        phys[k] = v;
        phys_known[k] = true;
        if (id == DV_FX + DX_DTIME) tap_s = 0.0f;
    }
    void on_pot(int pc, uint8_t v, uint8_t cc) {
        const int pg = pc >> 3;  // pot modes 1, 2, 3 = SOUND, GEN, FX
        if (pg != page) set_page(pg, cc);
        on_knob(pc & 7, v);
    }
    void on_fader(int f, uint8_t v) {
        const int id = kDPanelFader[f];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(DEV_PICKED, kDPickedFader, (uint8_t)f, val(id));
        fphys[f] = v;
        fphys_known[f] = true;
    }
    void on_button(int b) {  // fader buttons, on every message (each press)
        switch (b) {
        case DB_KEYS: keys_mode = (keys_mode + 1) % NUM_DKEYS; push_event(DEV_KEYS, (uint8_t)keys_mode); break;
        case DB_GLIDE: glide = !glide; push_event(DEV_GLIDE, glide); break;
        case DB_DRIFT: drift_shape = (drift_shape + 1) % NUM_DRIFT; push_event(DEV_DRIFT, (uint8_t)drift_shape); break;
        case DB_DELAY: delay_on = !delay_on; push_event(DEV_DELAY, delay_on); break;
        case DB_DEEP: case DB_MID: case DB_HIGH: case DB_AIR: {  // under their faders
            const int L = b - DB_DEEP;
            layer_on[L] = !layer_on[L];
            push_event(DEV_LAYER, (uint8_t)L, layer_on[L]);
            break;
        }
        case DB_PRESET: apply_preset((preset + 1) % kNumDPresets); break;
        default: break;
        }
    }
    void step_scale(int d) {
        const int s = scale + d;
        if (s < 0 || s >= NUM_DSC) return;
        scale = s;
        push_event(DEV_SCALE, (uint8_t)s);
        if (harmony_is_scale) apply_harmony();
    }
    void on_tap() {
        const uint32_t dt = ticks - last_tap;
        if (last_tap != 0 && dt >= (uint32_t)(0.05f * kControlRate) && dt <= (uint32_t)(1.5f * kControlRate)) {
            tap_s = (float)dt / kControlRate;
            push_event(DEV_TAP, (uint8_t)clampf(tap_s * 100.0f, 0.0f, 255.0f));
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
        perf[i - 8] = d_unit(v);  // strike sets the amount, pressure then follows
    }
    void unmapped(uint8_t ch, uint8_t num, uint8_t v) {
        uint32_t &w = unmapped_seen[ch][num >> 5];
        const uint32_t bit = 1u << (num & 31);
        if (w & bit) return;
        w |= bit;
        push_event(DEV_UNMAPPED, (uint8_t)(ch + 1), num, v);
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
            else if (d1 == 1) modwheel = d_unit(d2);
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
            case 102: step_scale(-1); break;   // track <
            case 103: step_scale(+1); break;   // track >
            case 74: dice(); break;            // Capture MIDI
            case 75: freeze_latch = !freeze_latch; push_event(DEV_FREEZE, freeze_latch); break;  // Quantise
            case 76: on_tap(); break;          // Click
            case 77: apply_preset(0); push_event(DEV_RESET, 0); break;  // Undo
            case 115: set_hold(!hold); break;  // Play
            case 116: paused = !paused; push_event(DEV_PAUSE, paused); break;  // Stop
            case 104: case 105: case 106: case 107:  // free (106 + 107: the patch switch)
            case 117: case 118: break;
            default: unmapped(ch, d1, d2);
            }
        } else if (type == 0xB0 && ch != 15) {
            unmapped(ch, d1, d2);
        }
    }

    void update_gen_params() {
        const uint8_t *g = knob[DPAGE_GEN];
        const float *pf = perf;
        gp.density = d_unit(g[DG_DENSITY]);
        gp.cycle_s = d_cycle(g[DG_CYCLE]);
        gp.spread = d_spread(g[DG_SPREAD]);
        gp.range_oct = d_range(g[DG_RANGE]);
        gp.reg = d_reg(g[DG_REG]);
        gp.mutate = d_unit(g[DG_MUTATE]);
        gp.dynamics = d_unit(g[DG_DYN]);
        gp.shimmer = clampf(0.6f * d_unit(g[DG_SHIMMER]) + 0.8f * pf[DPERF_SHIMMER], 0.0f, 1.0f);
        for (int L = 0; L < kDLayers; L++) {
            gp.layer[L] = d_unit(fader[DF_DEEP + L]);
            gp.layer_on[L] = layer_on[L];
        }
        gp.glide = glide;
        gp.scatter = pf[DPERF_SCATTER];
        gp.hush = pf[DPERF_HUSH];
        gp.run = !paused;
        gp.freeze = freeze_latch || pf[DPERF_FREEZE] > 0.0f;
    }

    // Once per block: MIDI in, the generator, the struck notes' holds, the buses.
    void tick() {
        ticks++;
        while (rhead != rtail) {
            const DMidi m = ring[rhead];
            __asm__ volatile("" ::: "memory");
            rhead = (uint8_t)((rhead + 1) % kDRing);
            handle(m.s, m.d1, m.d2);
        }
        update_gen_params();
        gen.tick(gp);
        const float width = d_unit(knob[DPAGE_SOUND][DK_WIDTH]);
        for (int e = 0; e < gen.nout; e++) {
            const DNoteEv &ev = gen.out[e];
            const int i = alloc(ev.note, false);
            if (i < 0) { dropped++; continue; }
            start_slot(i, ev.note, (float)ev.from, ev.vel, width * ev.pan, (int32_t)ev.hold, 255);
        }
        if (!gp.freeze)
            for (int i = 0; i < kDVoices; i++)
                if (s_gate[i] && s_key[i] == 255 && --s_hold[i] <= 0) release_slot(i);
        publish();
    }

    void publish() {
        DreamBus &B = dbus();
        DreamParams &P = B.P;
        const uint8_t *s = knob[DPAGE_SOUND], *x = knob[DPAGE_FX];
        const float *pf = perf;
        P.a_c = one_pole_coef(d_attack(fader[DF_A]), kControlRate, kLog2_6);
        P.d_c = one_pole_coef(d_decay(fader[DF_D]), kControlRate, kLog2_100);
        P.s = d_unit(fader[DF_S]);
        P.r_c = one_pole_coef(d_release(fader[DF_R]), kControlRate, kLog2_100);
        P.index = d_index(s[DK_TIMBRE]) * (1.0f + 0.5f * pf[DPERF_SHIMMER] + 0.3f * pf[DPERF_SWELL]);
        P.ratio = kDRatios[d_ratio(s[DK_COLOR])];
        P.d2 = d_d2(s[DK_DETUNE]);
        P.detune_ct = d_detune(s[DK_DETUNE]);
        P.drift = clampf(d_unit(s[DK_DRIFT]) + 0.6f * modwheel, 0.0f, 1.0f);
        P.drift_hz = d_drifthz(s[DK_DRIFTHZ]);
        P.drift_shape = drift_shape;
        warble_ph += 0.6f / kControlRate;
        if (warble_ph >= 1.0f) warble_ph -= 1.0f;
        P.pitch_st = 2.0f * bend + 0.35f * pf[DPERF_WARBLE] * fast_sin(2.0f * kPi * warble_ph);
        P.cut_oct = d_cut(s[DK_CUT]) + 3.0f * pf[DPERF_SWELL];
        P.q = d_q(s[DK_RES]);
        const float gt = d_glide(x[DX_GLIDE]);
        P.glide_c = glide && gt > 0.0f ? one_pole_coef(gt, kControlRate, kLog2_100) : 1.0f;
        P.level = 1.0f - 0.6f * pf[DPERF_HUSH];
        for (int i = 0; i < kDVoices; i++) {
            B.note[i] = (float)s_note[i];
            B.from[i] = s_from[i];
            B.gate[i] = s_gate[i];
            B.trig[i] = s_trig[i];
            B.vel[i] = s_vel[i];
            B.pan[i] = s_pan[i];
        }
        // freak's Bus: delay, reverb, volume (fx_delay_st, fx_reverb, the master gain)
        Bus &b = bus();
        const float th = pf[DPERF_THROW];
        b.delay_on = delay_on || th > 0.0f;
        b.delay_t = tap_s > 0.0f ? tap_s : d_dtime(x[DX_DTIME]);
        b.delay_fb = clampf(0.95f * d_unit(x[DX_DFB]) + 0.4f * th, 0.0f, 0.95f);
        b.delay_mix = th > 0.0f ? clampf(d_unit(x[DX_DMIX]) + 0.6f * th, 0.0f, 1.0f) : d_unit(x[DX_DMIX]);
        b.rev_amount = clampf(d_unit(x[DX_RAMOUNT]) + 0.6f * pf[DPERF_BLOOM], 0.0f, 1.0f);
        b.rev_time = d_unit(x[DX_RTIME]);
        b.rev_diff = d_unit(x[DX_RDIFF]);
        b.rev_lp = d_unit(x[DX_RLP]);
        b.master = d_sq(fader[DF_VOL]);  // as every patch: gain/vca, 1 at the top
    }
};
#pragma GCC pop_options

}  // namespace freak

#endif
