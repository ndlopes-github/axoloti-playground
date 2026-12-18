// plate_ctl.h: maps a Launchkey 49 MK3 (standalone mode) onto the plate
// engine (lib/plate_voice.h), a resonant-object sculpture by modal
// synthesis. This file is the single source of truth for
// docs/plate_cheatsheet.tex.
//
// Keys. PITCH (power-on): every key strikes its own copy of the object,
// tuned to the key (kPlVoices copies): a new key takes the copy already on
// that note, else the quietest copy not held, else the one held longest.
// PLACE (fader button 3): one object, tuned by SIZE (from C3), and the key
// chooses where it is struck, from the edge (C2) to the middle (C6).
// Velocity is the force (a soft key still sounds: 0.25 + 0.75 velocity).
// HOLD (Play) keeps the keys played; the sustain pedal (CC 64) too. A held
// key keeps the continuous exciters going (bow, scrape, feedback, input).
// The layout follows the common ground of every patch (lib/launchkey_ctl.h;
// Nuno, 2026-12-01; since 2026-12-18 the played controls on the faders, the
// envelope on SOUND knobs 1-4) where the instrument has the control, and
// Nuno's rule (2026-12-05): a switch sits under the slider it modifies. The
// values keep their storage groups (knob[page][8], fader[9]: presets, saves,
// the bus); kPlPanelKnob and kPlPanelFader say which control moves which
// value, and pickup follows the value.
// Faders 1-8: BREATH RATE, BREATH (the sculpture's slow motion: the common
//   ground's LFO rate and depth), BRIGHT, RING (where the others have
//   cutoff and resonance), MALLET, FEED, BOW (or SCRAPE), INPUT (the
//   board's audio input; fader 8 as in every patch); fader 9: volume.
// Knobs, SOUND page (pot mode 1): ATTACK, DECAY, SUSTAIN, RELEASE (the
//   envelope of the continuous exciters, opened by a held key), MORPH
//   (towards the next geometry), MATERIAL (wood .. metal), POSITION (the
//   strike point), CRACK.
// Knobs, OBJECT page (pot mode 2): SIZE (+-2 octaves), SPREAD, MODES,
//   HARDNESS (the mallet's contact time), BOW SPEED, PRESSURE, GRIT (scrape
//   bursts and the roll's rate), FEED TONE.
// Knobs, FX page (pot mode 3): WIDTH (no glide in a struck object), DELAY
//   TIME, FB, MIX, REVERB, REVERB TIME, DIFFUSION, LOWPASS.
// Knobs and faders pick up (Launchkey::follow) after a preset or a page change.
// Fader buttons (each press acts): 1 BREATH WAVE (SINE, DRIFT, STEPS: the
// common ground's LFO wave, under BREATH RATE), 2 RELEASE (RING / DAMP: a
// released key lets its object ring or damps it), 3 KEYS (PITCH / PLACE), 4
// free, 5 MALLET
// (SINGLE, BOUNCE, ROLL), 6 FEED + / -, 7 BOW / SCRAPE (what fader 7
// drives), 8 INPUT (KEYS: only while a key is held / OPEN: always), 9 next
// preset. Buttons 5-8 sit under the faders they modify.
// Track < >: GEOMETRY (STRING, BAR, DRUM, PLATE, BELL, STRETCH, SQUEEZE,
// CHAOS). Capture MIDI: DICE (a new random object). Quantise: FREEZE (the
// decays stop). Click: tap tempo for the delay. Undo: preset 1. Play: HOLD.
// Stop: DAMP (a hand on every object for a quarter second). Mod wheel:
// MORPH (added to the knob). Pitch bend: +-2 semitones.
// Top pads: presets 1-8. Bottom pads, while held, harder = more: DAMP,
// SWELL (bow, feedback and input up), SCRAPE, BOW (on every object), CRACK,
// TWIST (more morph), THROW (into the delay), BLOOM (more reverb).
// The PATCH pad mode's bottom row (ch 14) loads patches 9-16
// (lib/patch_switch.h): not handled here.
//
// MIDI arrives in another thread: midi() only queues it (one producer),
// tick() handles it in the DSP thread (one consumer), as quartet_ctl.h.
// Header-only, C++11, no allocation; every type is a POD.
#ifndef PLATE_CTL_H
#define PLATE_CTL_H

#include <stdint.h>

#include "launchkey_ctl.h"
#include "plate_voice.h"

namespace freak {

enum { PLPAGE_SOUND, PLPAGE_OBJECT, PLPAGE_FX, NUM_PLPAGES };
enum { PK_BRATE, PK_BREATH, PK_MORPH, PK_MATERIAL, PK_POS, PK_CRACK, PK_BRIGHT, PK_RING };
enum { PO_SIZE, PO_SPREAD, PO_MODES, PO_HARD, PO_BSPEED, PO_PRESS, PO_GRIT, PO_FTONE };
enum { PX_WIDTH, PX_DTIME, PX_DFB, PX_DMIX, PX_RAMOUNT, PX_RTIME, PX_RDIFF, PX_RLP };
enum { PF_A, PF_D, PF_S, PF_R, PF_MALLET, PF_INPUT, PF_BOW, PF_FEED, PF_VOL, NUM_PF };
enum { PBT_BREATH, PBT_RELEASE, PBT_KEYS, PBT_FREE4, PBT_MALLET, PBT_FEED, PBT_BOW, PBT_INPUT, PBT_PRESET };
enum { PPERF_DAMP, PPERF_SWELL, PPERF_SCRAPE, PPERF_BOW, PPERF_CRACK, PPERF_TWIST, PPERF_THROW, PPERF_BLOOM, NUM_PPERF };
enum { PLEV_PAGE, PLEV_PRESET, PLEV_RESET, PLEV_GEO, PLEV_TOGGLE, PLEV_MALLET, PLEV_BREATH, PLEV_HOLD,
       PLEV_TAP, PLEV_PICKED, PLEV_UNMAPPED, PLEV_DICE, PLEV_FREEZE };
enum { PT_PLACE, PT_DAMPREL, PT_INOPEN, PT_SCRAPE, PT_FEEDNEG, NUM_PT };
static const char *const kPlToggleNames[NUM_PT] = {"keys: PLACE", "release: DAMP", "input: OPEN", "fader 7: SCRAPE", "feedback: -"};
static const char *const kPlToggleOff[NUM_PT] = {"keys: PITCH", "release: RING", "input: KEYS", "fader 7: BOW", "feedback: +"};
static const char *const kPlPageNames[NUM_PLPAGES] = {"SOUND", "OBJECT", "FX"};
const uint8_t kPlPickedFader = 3;  // PLEV_PICKED a: page 0..2 for knobs, 3 for faders
// A value's id: PV_SOUND + PK_*, PV_OBJECT + PO_*, PV_FX + PX_*, PV_FADER + PF_*.
enum { PV_SOUND = 0, PV_OBJECT = 8, PV_FX = 16, PV_FADER = 24, NUM_PV = 24 + NUM_PF };
// The panel (2026-12-18): the value each physical control moves. Every id
// appears exactly once (tested), so each value has one control, and its
// pickup state is the value's. The OBJECT and FX pages are as before.
static const uint8_t kPlPanelKnob[NUM_PLPAGES][8] = {
    {PV_FADER + PF_A, PV_FADER + PF_D, PV_FADER + PF_S, PV_FADER + PF_R,  // SOUND knobs 1-4: the envelope
     PV_SOUND + PK_MORPH, PV_SOUND + PK_MATERIAL, PV_SOUND + PK_POS, PV_SOUND + PK_CRACK},
    {PV_OBJECT + 0, PV_OBJECT + 1, PV_OBJECT + 2, PV_OBJECT + 3, PV_OBJECT + 4, PV_OBJECT + 5, PV_OBJECT + 6, PV_OBJECT + 7},
    {PV_FX + 0, PV_FX + 1, PV_FX + 2, PV_FX + 3, PV_FX + 4, PV_FX + 5, PV_FX + 6, PV_FX + 7}};
static const uint8_t kPlPanelFader[NUM_PF] = {
    PV_SOUND + PK_BRATE, PV_SOUND + PK_BREATH, PV_SOUND + PK_BRIGHT, PV_SOUND + PK_RING,  // faders 1-4: played
    PV_FADER + PF_MALLET, PV_FADER + PF_FEED, PV_FADER + PF_BOW, PV_FADER + PF_INPUT, PV_FADER + PF_VOL};

// Knob and fader maps (v = 0..127); the curves are my choice.
inline float pl_unit(uint8_t v) { return (float)v * (1.0f / 127.0f); }
inline float pl_sq(uint8_t v) { const float u = pl_unit(v); return u * u; }
inline float pl_bip(uint8_t v) { return clampf(((float)v - 64.0f) / 63.0f, -1.0f, 1.0f); }
inline float pl_brate(uint8_t v) { return 0.02f * fast_exp2(7.64385619f * pl_unit(v)); }     // 0.02 .. 4 Hz
inline float pl_alpha(uint8_t v) { return 1.8f - 1.6f * pl_unit(v); }                        // wood 1.8 .. metal 0.2
inline float pl_pos(uint8_t v) { return 0.03f + 0.47f * pl_unit(v); }                        // edge .. middle
inline float pl_tilt(uint8_t v) { return 1.6f * (1.0f - pl_unit(v)); }                       // dark .. flat
inline float pl_ring(uint8_t v) { return 0.15f * fast_exp2(8.05889369f * pl_unit(v)); }      // 0.15 .. 40 s
inline float pl_size(uint8_t v) { return 24.0f * pl_bip(v); }                                // +-24 semitones
inline float pl_spread(uint8_t v) { return 0.3f * pl_bip(v); }
inline float pl_modes(uint8_t v) { return 4.0f + (float)(kPlModes - 4) * pl_unit(v); }
inline float pl_contact(uint8_t v) { return 0.008f * fast_exp2(-5.73697142f * pl_unit(v)); }  // 8 .. 0.15 ms
inline float pl_bspeed(uint8_t v) { return 0.02f * fast_exp2(4.32192809f * pl_unit(v)); }    // 0.02 .. 0.4
inline float pl_grit(uint8_t v) { return 2.0f * fast_exp2(7.64385619f * pl_unit(v)); }       // 2 .. 400 /s
inline float pl_ftone(uint8_t v) { return 150.0f * fast_exp2(6.32192809f * pl_unit(v)); }    // 150 Hz .. 12 kHz
inline float pl_attack(uint8_t v) { return 0.001f * fast_exp2(12.2877124f * pl_unit(v)); }   // 1 ms .. 5 s
inline float pl_decay(uint8_t v) { return 0.01f * fast_exp2(9.96578428f * pl_unit(v)); }     // 10 ms .. 10 s

// Presets: the three knob pages, faders 1-8 (not the volume), the switches.
// Chosen from the parameter meanings, not tuned by ear.
enum { PLP_PLACE = 1, PLP_DAMPREL = 2, PLP_INOPEN = 4, PLP_SCRAPE = 8, PLP_FEEDNEG = 16, PLP_DELAY = 32 };
struct PlatePreset {
    const char *name;
    uint8_t geo, mallet_mode, breath_wave, flags;
    uint8_t knob[NUM_PLPAGES][8];
    uint8_t fader[8];
};
// knob[SOUND]:  breath rate, breath, morph, material, position, crack, bright, ring
// knob[OBJECT]: size, spread, modes, hardness, bow speed, pressure, grit, feed tone
// knob[FX]:     width, delay time, fb, mix, reverb, reverb time, diffusion, lowpass
// fader:        attack, decay, sustain, release, mallet, input, bow, feed
static const PlatePreset kPlPresets[] = {
    // 1: a glass-like plate struck off centre, 4 s ring
    {"glass plate", PG_PLATE, PM_SINGLE, PB_SINE, 0,
     {{30, 10, 0, 75, 30, 0, 85, 82}, {64, 64, 127, 85, 60, 70, 60, 80}, {100, 70, 40, 30, 45, 70, 64, 90}},
     {20, 70, 100, 60, 110, 0, 0, 0}},
    // 2: a bell, metal, long ring, a slight crack that beats, a slow breath
    {"temple bell", PG_BELL, PM_SINGLE, PB_DRIFT, 0,
     {{15, 25, 0, 120, 50, 30, 75, 105}, {40, 64, 127, 70, 60, 70, 60, 80}, {110, 70, 40, 30, 60, 90, 70, 80}},
     {20, 70, 100, 60, 96, 0, 0, 0}},
    // 3: wooden bars, soft mallets, short ring
    {"wood bars", PG_BAR, PM_SINGLE, PB_SINE, 0,
     {{30, 0, 0, 10, 118, 0, 85, 55}, {64, 64, 127, 65, 60, 70, 60, 80}, {90, 70, 40, 30, 40, 60, 64, 80}},
     {20, 70, 100, 60, 115, 0, 0, 0}},
    // 4: a bowl, bowed while the key is held (0.8 s attack)
    {"bowed bowl", PG_BELL, PM_SINGLE, PB_SINE, 0,
     {{20, 10, 30, 115, 45, 10, 80, 100}, {52, 64, 110, 70, 90, 80, 60, 80}, {110, 70, 40, 30, 55, 85, 70, 80}},
     {80, 70, 110, 80, 30, 0, 110, 0}},
    // 5: a frame drum, skin (damped high modes), hard stick near the rim
    {"frame drum", PG_DRUM, PM_SINGLE, PB_SINE, PLP_DAMPREL,
     {{30, 0, 0, 40, 20, 0, 70, 60}, {40, 64, 127, 95, 60, 70, 60, 80}, {90, 70, 40, 30, 40, 60, 64, 80}},
     {20, 70, 100, 60, 120, 0, 0, 0}},
    // 6: a gong half-way between plate and bell that sings while held
    {"feedback gong", PG_PLATE, PM_SINGLE, PB_DRIFT, 0,
     {{12, 20, 64, 110, 35, 0, 80, 95}, {40, 64, 120, 70, 60, 70, 60, 70}, {110, 70, 40, 30, 60, 90, 70, 80}},
     {60, 70, 110, 90, 90, 0, 0, 80}},
    // 7: a stretched wire, scraped while held
    {"scraped wire", PG_STRETCH, PM_SINGLE, PB_STEPS, PLP_SCRAPE,
     {{40, 20, 0, 110, 25, 20, 90, 85}, {64, 64, 127, 85, 60, 70, 70, 80}, {120, 70, 40, 30, 50, 80, 70, 90}},
     {40, 70, 110, 70, 50, 0, 110, 0}},
    // 8: a random object that breathes, rolled while held, the delay on
    {"chaos sculpture", PG_CHAOS, PM_ROLL, PB_DRIFT, PLP_DELAY,
     {{25, 70, 35, 90, 40, 45, 80, 95}, {64, 64, 110, 75, 60, 70, 45, 80}, {127, 75, 50, 30, 55, 85, 70, 80}},
     {20, 70, 100, 60, 70, 0, 0, 0}},
};
const int kNumPlPresets = sizeof(kPlPresets) / sizeof(kPlPresets[0]);
const uint8_t kPlVolumeInit = 100;

struct PlEvent { uint8_t type, a, b, c; };
struct PlMidi { uint8_t s, d1, d2, pad_; };
const int kPlRing = 64;
const int kPlEvents = 8;

#pragma GCC push_options
#pragma GCC optimize("Os")
struct PlateCtl {
    PlMidi ring[kPlRing];
    volatile uint8_t rhead, rtail;
    uint8_t knob[NUM_PLPAGES][8];  // the values, by group (PV_*)
    uint8_t fader[NUM_PF];
    bool picked[NUM_PV];           // pickup (Launchkey::follow), per value: its one control's
    int16_t anchor_phys[NUM_PV];
    uint8_t anchor_val[NUM_PV];
    uint8_t phys[8];               // where each physical knob was last (one set for every page)
    bool phys_known[8];
    uint8_t fphys[NUM_PF];         // where each physical fader was last
    bool fphys_known[NUM_PF];
    int page, preset, geo, mallet_mode, breath_wave;
    bool place, damp_rel, in_open, scrape, feed_neg, delay_on, hold, pedal, freeze;
    float bend, modwheel, tap_s;
    float perf[NUM_PPERF];
    uint8_t down[128], latched[128], pedaled[128];
    float vnote[kPlVoices], vpos[kPlVoices];
    bool vgate[kPlVoices];
    uint32_t vtrig[kPlVoices], vstamp[kPlVoices];
    float vvel[kPlVoices];
    float place_pos;
    uint32_t seed;
    uint32_t ticks, stamp, last_tap, stop_until;
    PlEvent events[kPlEvents];
    uint8_t ev_head, ev_count;
    uint32_t unmapped_seen[16][4];
    PsGesture psg;              // Device Lock / Select + a preset pad (preset_store.h)

    void push_event(uint8_t type, uint8_t a, uint8_t b = 0, uint8_t c = 0) {
        if (ev_count == kPlEvents) return;
        PlEvent &e = events[(ev_head + ev_count) % kPlEvents];
        e.type = type; e.a = a; e.b = b; e.c = c;
        ev_count++;
    }
    bool pop_event(PlEvent &e) {
        if (ev_count == 0) return false;
        e = events[ev_head];
        ev_head = (uint8_t)((ev_head + 1) % kPlEvents);
        ev_count--;
        return true;
    }

    // ---- presets and pickup
    void load(const PlatePreset &p) {
        for (int g = 0; g < NUM_PLPAGES; g++)
            for (int k = 0; k < 8; k++) knob[g][k] = p.knob[g][k];
        for (int f = 0; f < 8; f++) fader[f] = p.fader[f];
        geo = p.geo; mallet_mode = p.mallet_mode; breath_wave = p.breath_wave;
        place = p.flags & PLP_PLACE; damp_rel = p.flags & PLP_DAMPREL; in_open = p.flags & PLP_INOPEN;
        scrape = p.flags & PLP_SCRAPE; feed_neg = p.flags & PLP_FEEDNEG; delay_on = p.flags & PLP_DELAY;
        tap_s = 0.0f;
    }
    // The value with id (PV_*).
    uint8_t &val(int id) { return id < PV_FADER ? knob[id >> 3][id & 7] : fader[id - PV_FADER]; }
    // Value id's pickup from its control's position (known: the control has
    // sent a position): picked within 2 steps, else scaled from there on.
    void anchor(int id, bool known, uint8_t pos) {
        const int d = (int)pos - (int)val(id);
        picked[id] = known && d >= -2 && d <= 2;
        anchor_phys[id] = known ? pos : -1;
        anchor_val[id] = val(id);
    }
    void reanchor_knobs(int g) {  // the values knob page g moves
        for (int k = 0; k < 8; k++) anchor(kPlPanelKnob[g][k], phys_known[k], phys[k]);
    }
    void reanchor_faders() {  // faders 1-8, not the volume
        for (int f = 0; f < 8; f++) anchor(kPlPanelFader[f], fphys_known[f], fphys[f]);
    }
    // Value id, against the control that moves it (DICE).
    void reanchor_value(int id) {
        for (int f = 0; f < NUM_PF; f++)
            if (kPlPanelFader[f] == id) { anchor(id, fphys_known[f], fphys[f]); return; }
        for (int g = 0; g < NUM_PLPAGES; g++)
            for (int k = 0; k < 8; k++)
                if (kPlPanelKnob[g][k] == id) { anchor(id, phys_known[k], phys[k]); return; }
    }
    // Saved presets (preset_store.h): what load() sets, as the panel has it,
    // and the object's seed (a DICE's CHAOS ratios: no preset sets it, but
    // it is part of the object a save keeps). Not saved: the INPUT fader and
    // the volume (as in a preset), HOLD, FREEZE, a tapped delay time.
    // Tags: 1-3 knob pages, 4 faders 1-8, 5 geometry, 6 mallet, 7 breath
    // wave, 8 PLACE, 9 release DAMP, 10 input OPEN, 11 SCRAPE, 12 feedback -,
    // 13 delay, 14 seed (u32).
    PS_COLD(plate_save) void save_fields(PsWriter &w) const {
        for (int g = 0; g < NUM_PLPAGES; g++) w.raw((uint8_t)(1 + g), knob[g], 8);
        w.raw(4, fader, 8);
        w.u8(5, geo); w.u8(6, mallet_mode); w.u8(7, breath_wave);
        w.u8(8, place); w.u8(9, damp_rel); w.u8(10, in_open); w.u8(11, scrape); w.u8(12, feed_neg); w.u8(13, delay_on);
        uint8_t b[4];
        ps_put32(b, seed);
        w.raw(14, b, 4);
    }
    PS_COLD(plate_recall) void recall_fields(const PsReader &r) {
        for (int g = 0; g < NUM_PLPAGES; g++) r.bytes((uint8_t)(1 + g), knob[g], 8, 128);
        uint8_t f[8];
        if (r.bytes(4, f, 8, 128))
            for (int i = 0; i < 8; i++)
                if (i != PF_INPUT) fader[i] = f[i];
        r.u8(5, geo, NUM_PG); r.u8(6, mallet_mode, NUM_PM); r.u8(7, breath_wave, NUM_PB);
        r.flag(8, place); r.flag(9, damp_rel); r.flag(10, in_open); r.flag(11, scrape); r.flag(12, feed_neg);
        r.flag(13, delay_on);
        uint8_t b[4];
        if (r.raw(14, b, 4)) seed = ps_get32(b);
    }
    PS_COLD(plate_recall_saved) void recall_saved(int i) {
        if (ps_saved(i)) recall_fields(ps_reader(i));
    }
    // A preset pad: recall, or with Device Lock held save the panel there,
    // with Device Select give the slot its built-in back.
    PS_COLD(plate_preset_pad) void preset_pad(int i) {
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
        load(kPlPresets[i]);
        recall_saved(i);
        for (int g = 0; g < NUM_PLPAGES; g++) reanchor_knobs(g);
        reanchor_faders();
        push_event(PLEV_PRESET, (uint8_t)i);
    }

    void init() {
        rhead = rtail = 0;
        for (int k = 0; k < 8; k++) { phys[k] = 0; phys_known[k] = false; }
        for (int f = 0; f < NUM_PF; f++) { fphys[f] = 0; fphys_known[f] = false; }
        page = PLPAGE_SOUND;
        hold = pedal = freeze = false;
        bend = modwheel = 0.0f;
        for (int i = 0; i < NUM_PPERF; i++) perf[i] = 0.0f;
        for (int n = 0; n < 128; n++) down[n] = latched[n] = pedaled[n] = 0;
        for (int i = 0; i < kPlVoices; i++) {
            vnote[i] = 60.0f; vpos[i] = 0.2f; vgate[i] = false; vtrig[i] = 0; vstamp[i] = 0; vvel[i] = 0.8f;
            plbus().energy[i] = 0.0f;  // the engine writes them back; a new run starts from silence
        }
        place_pos = 0.2f;
        seed = 1;
        ticks = stamp = last_tap = stop_until = 0;
        ev_head = ev_count = 0;
        for (int c = 0; c < 16; c++)
            for (int w = 0; w < 4; w++) unmapped_seen[c][w] = 0;
        preset = 0;
        load(kPlPresets[0]);
        recall_saved(0);
        psg.init();
        fader[PF_VOL] = kPlVolumeInit;
        for (int id = 0; id < NUM_PV; id++) {
            picked[id] = id < PV_OBJECT || id >= PV_FADER;  // the SOUND page and the faders jump at power-on
            anchor_phys[id] = -1;
            anchor_val[id] = val(id);
        }
        publish();
    }

    // ---- MIDI in: queued here, handled in tick()
    void midi(uint8_t s, uint8_t d1, uint8_t d2) {
        const uint8_t next = (uint8_t)((rtail + 1) % kPlRing);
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
    // The voice a key takes (PITCH): its own, else the quietest not held,
    // else the one held longest. en: the engine's energies (plbus().energy).
    int pick_voice(int n, const float *en) const {
        for (int i = 0; i < kPlVoices; i++)
            if ((int)vnote[i] == n && (vgate[i] || en[i] > 1e-4f)) return i;
        int best = -1;
        for (int i = 0; i < kPlVoices; i++)
            if (!vgate[i] && (best < 0 || en[i] < en[best])) best = i;
        if (best >= 0) return best;
        for (int i = 0; i < kPlVoices; i++)
            if (best < 0 || vstamp[i] < vstamp[best]) best = i;
        return best;
    }
    static float place_of(int n) { return 0.03f + 0.47f * clampf((float)(n - 36) / 48.0f, 0.0f, 1.0f); }
    void key_on(int n, uint8_t v = 100) {
        down[n] = 1;
        if (hold) latched[n] = 1;
        if (pedal) pedaled[n] = 1;
        const int i = place ? 0 : pick_voice(n, plbus().energy);
        vnote[i] = place ? 48.0f : (float)n;
        if (place) place_pos = place_of(n);
        vgate[i] = true;
        vtrig[i]++;
        vstamp[i] = ++stamp;
        vvel[i] = pl_unit(v);
    }
    void key_off(int n) {
        if (!down[n]) return;
        down[n] = 0;
        release_unheld();
    }
    void release_unheld() {
        if (place) {
            if (vgate[0] && !any_held()) { vgate[0] = false; vstamp[0] = ++stamp; }
            return;
        }
        for (int i = 0; i < kPlVoices; i++)
            if (vgate[i] && !is_held((int)vnote[i])) { vgate[i] = false; vstamp[i] = ++stamp; }
    }
    void set_hold(bool on) {
        hold = on;
        push_event(PLEV_HOLD, on);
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
        for (int i = 0; i < kPlVoices; i++)
            if (vgate[i]) { vgate[i] = false; vstamp[i] = ++stamp; }
    }
    void set_place(bool on) {
        all_off();
        place = on;
        push_event(PLEV_TOGGLE, PT_PLACE, on);
    }

    // ---- controls
    void set_page(int p, uint8_t src) {
        if (p != page) push_event(PLEV_PAGE, (uint8_t)p, src);
        page = p;
        reanchor_knobs(p);
    }
    void on_knob(int k, uint8_t v) {
        const int id = kPlPanelKnob[page][k];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(PLEV_PICKED, (uint8_t)page, (uint8_t)k, val(id));
        phys[k] = v;
        phys_known[k] = true;
        if (id == PV_FX + PX_DTIME) tap_s = 0.0f;
    }
    // Knob CC from pot mode p (pot_cc): 1 = SOUND, 2 = OBJECT, 3 = FX.
    void on_pot(int pc, uint8_t v, uint8_t cc) {
        const int m = pc >> 3;
        const int pg = m == POT_SOUND ? PLPAGE_SOUND : (m == POT_MOD ? PLPAGE_OBJECT : PLPAGE_FX);
        if (pg != page) set_page(pg, cc);
        on_knob(pc & 7, v);
    }
    void on_fader(int f, uint8_t v) {
        const int id = kPlPanelFader[f];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(PLEV_PICKED, kPlPickedFader, (uint8_t)f, val(id));
        fphys[f] = v;
        fphys_known[f] = true;
    }
    void toggle(bool &x, uint8_t which) { x = !x; push_event(PLEV_TOGGLE, which, x); }
    void on_button(int b) {  // fader buttons, on every message (each press)
        switch (b) {
        case PBT_KEYS: set_place(!place); break;
        case PBT_RELEASE: toggle(damp_rel, PT_DAMPREL); break;
        case PBT_BREATH: breath_wave = (breath_wave + 1) % NUM_PB; push_event(PLEV_BREATH, (uint8_t)breath_wave); break;
        case PBT_MALLET: mallet_mode = (mallet_mode + 1) % NUM_PM; push_event(PLEV_MALLET, (uint8_t)mallet_mode); break;  // under MALLET
        case PBT_FEED: toggle(feed_neg, PT_FEEDNEG); break; // under FEED
        case PBT_BOW: toggle(scrape, PT_SCRAPE); break;     // under BOW
        case PBT_INPUT: toggle(in_open, PT_INOPEN); break;  // under INPUT
        case PBT_PRESET: apply_preset((preset + 1) % kNumPlPresets); break;
        default: break;  // 4 free
        }
    }
    void step_geo(int d) {
        const int g = geo + d;
        if (g < 0 || g >= NUM_PG) return;
        geo = g;
        push_event(PLEV_GEO, (uint8_t)g);
    }
    // DICE: a new random object (geometry, CHAOS ratios, the shape knobs).
    void dice() {
        uint32_t s = seed * 1103515245u + 12345u + ticks;
        if (s == 0) s = 1;
        seed = pl_rand(s) | 1u;
        auto r = [&](int lo, int hi) { return (uint8_t)(lo + (int)(pl_rand(s) % (uint32_t)(hi - lo + 1))); };
        geo = r(0, NUM_PG - 1);
        uint8_t *k = knob[PLPAGE_SOUND];
        k[PK_MORPH] = r(0, 90); k[PK_MATERIAL] = r(20, 127); k[PK_POS] = r(10, 110);
        k[PK_CRACK] = r(0, 60); k[PK_BRIGHT] = r(45, 110); k[PK_RING] = r(60, 110);
        k[PK_BREATH] = r(0, 50);
        knob[PLPAGE_OBJECT][PO_SPREAD] = r(44, 84);
        for (int k = 0; k < 8; k++) {  // the SOUND and OBJECT groups, each value against its control
            reanchor_value(PV_SOUND + k);
            reanchor_value(PV_OBJECT + k);
        }
        push_event(PLEV_DICE, (uint8_t)geo);
    }
    void on_tap() {
        // two taps 0.05 .. 1.5 s apart set the delay time
        const uint32_t dt = ticks - last_tap;
        if (last_tap != 0 && dt >= (uint32_t)(0.05f * kControlRate) && dt <= (uint32_t)(1.5f * kControlRate)) {
            tap_s = (float)dt / kControlRate;
            push_event(PLEV_TAP, (uint8_t)clampf(tap_s * 100.0f, 0.0f, 255.0f));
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
        perf[i - 8] = pl_unit(v);  // strike sets the amount, pressure then follows
    }
    void unmapped(uint8_t ch, uint8_t num, uint8_t v) {
        uint32_t &w = unmapped_seen[ch][num >> 5];
        const uint32_t bit = 1u << (num & 31);
        if (w & bit) return;
        w |= bit;
        push_event(PLEV_UNMAPPED, (uint8_t)(ch + 1), num, v);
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
            else if (d1 == 1) modwheel = pl_unit(d2);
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
            case 102: step_geo(-1); break;     // track <
            case 103: step_geo(+1); break;     // track >
            case 74: dice(); break;            // Capture MIDI
            case 75: freeze = !freeze; push_event(PLEV_FREEZE, freeze); break;  // Quantise
            case 76: on_tap(); break;          // Click
            case 77: apply_preset(0); push_event(PLEV_RESET, 0); break;  // Undo
            case 115: set_hold(!hold); break;  // Play
            case 116: stop_until = ticks + (uint32_t)(0.25f * kControlRate); break;  // Stop: damp everything
            case 104: case 105: case 106: case 107:  // free (106 + 107: the patch switch)
            case 117: case 118: break;
            default: unmapped(ch, d1, d2);
            }
        } else if (type == 0xB0 && ch != 15) {
            unmapped(ch, d1, d2);
        }
    }

    // Once per block: MIDI in, then the bus.
    void tick() {
        ticks++;
        while (rhead != rtail) {
            const PlMidi m = ring[rhead];
            __asm__ volatile("" ::: "memory");
            rhead = (uint8_t)((rhead + 1) % kPlRing);
            handle(m.s, m.d1, m.d2);
        }
        publish();
    }

    void publish() {
        PlateBus &B = plbus();
        PlateParams &P = B.P;
        const uint8_t *s = knob[PLPAGE_SOUND], *o = knob[PLPAGE_OBJECT], *x = knob[PLPAGE_FX];
        const float *pf = perf;
        const float swell = 0.5f * pf[PPERF_SWELL];
        P.geo = geo;
        P.morph = clampf(pl_unit(s[PK_MORPH]) + modwheel + 0.5f * pf[PPERF_TWIST], 0.0f, 1.0f);
        P.spread = pl_spread(o[PO_SPREAD]);
        P.crack = clampf(pl_sq(s[PK_CRACK]) + pf[PPERF_CRACK], 0.0f, 1.0f);
        P.alpha = pl_alpha(s[PK_MATERIAL]);
        P.ring_s = pl_ring(s[PK_RING]);
        P.tilt = pl_tilt(s[PK_BRIGHT]);
        P.modes = pl_modes(o[PO_MODES]);
        P.gnorm = 1.0f / fast_sqrt(P.modes);
        P.breath_hz = pl_brate(s[PK_BRATE]);
        P.breath_depth = pl_unit(s[PK_BREATH]);
        P.breath_wave = breath_wave;
        P.size_st = pl_size(o[PO_SIZE]);
        P.pitch_st = 2.0f * bend;
        P.contact_s = pl_contact(o[PO_HARD]);
        P.mallet_mode = mallet_mode;
        P.grit_hz = pl_grit(o[PO_GRIT]);
        P.mallet = pl_unit(fader[PF_MALLET]);
        P.input = clampf(pl_sq(fader[PF_INPUT]) + swell, 0.0f, 1.0f) * (fader[PF_INPUT] > 0 ? 1.0f : 0.0f);
        P.bow = clampf(pl_unit(fader[PF_BOW]) + (fader[PF_BOW] > 0 ? swell : 0.0f), 0.0f, 1.0f);
        P.feed = clampf(pl_unit(fader[PF_FEED]) + (fader[PF_FEED] > 0 ? swell : 0.0f), 0.0f, 1.0f);
        P.scrape = scrape;
        P.input_open = in_open;
        P.feed_neg = feed_neg;
        P.damp_release = damp_rel;
        P.freeze = freeze;
        P.bow_speed = pl_bspeed(o[PO_BSPEED]);
        P.bow_press = pl_unit(o[PO_PRESS]);
        P.feed_tone_hz = pl_ftone(o[PO_FTONE]);
        P.damp = clampf(pf[PPERF_DAMP] + ((int32_t)(stop_until - ticks) > 0 ? 1.0f : 0.0f), 0.0f, 1.0f);
        P.scrape_add = pf[PPERF_SCRAPE];
        P.bow_add = pf[PPERF_BOW];
        P.a = pl_attack(fader[PF_A]);
        P.d = pl_decay(fader[PF_D]);
        P.s = pl_unit(fader[PF_S]);
        P.r = pl_decay(fader[PF_R]);
        P.width = pl_unit(x[PX_WIDTH]);
        P.seed = seed;
        const float kpos = pl_pos(s[PK_POS]);
        for (int i = 0; i < kPlVoices; i++) {
            B.note[i] = vnote[i];
            B.pos[i] = place && i == 0 ? place_pos : kpos;
            B.gate[i] = vgate[i];
            B.trig[i] = vtrig[i];
            B.vel[i] = vvel[i];
        }
        // freak's Bus: delay, reverb, volume (fx_delay_st, fx_reverb, the master gain)
        Bus &b = bus();
        const float th = pf[PPERF_THROW];
        b.delay_on = delay_on || th > 0.0f;
        b.delay_t = tap_s > 0.0f ? tap_s : 0.01f * fast_exp2(7.22881869f * pl_unit(x[PX_DTIME]));  // 10 ms .. 1.5 s
        b.delay_fb = clampf(0.95f * pl_unit(x[PX_DFB]) + 0.4f * th, 0.0f, 0.95f);
        b.delay_mix = th > 0.0f ? clampf(pl_unit(x[PX_DMIX]) + 0.6f * th, 0.0f, 1.0f) : pl_unit(x[PX_DMIX]);
        b.rev_amount = clampf(pl_unit(x[PX_RAMOUNT]) + 0.6f * pf[PPERF_BLOOM], 0.0f, 1.0f);
        b.rev_time = pl_unit(x[PX_RTIME]);
        b.rev_diff = pl_unit(x[PX_RDIFF]);
        b.rev_lp = pl_unit(x[PX_RLP]);
        b.master = pl_sq(fader[PF_VOL]);  // as every patch: gain/vca, 1 at the top
    }
};
#pragma GCC pop_options

}  // namespace freak

#endif
