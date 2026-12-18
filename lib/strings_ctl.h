// strings_ctl.h: maps a Launchkey 49 MK3 (standalone mode) onto the
// strings engine (lib/strings_voice.h), a divide-down string ensemble. This
// file is the single source of truth for docs/strings_cheatsheet.tex.
//
// Keys: every key sounds (kSSlots = 12 at once, releases included). A key
// takes the slot released longest ago, or, with all 16 held, the slot held
// longest; a key already in a slot (held or releasing) restarts that slot's
// attack from its level. HOLD (Play) keeps the keys played while it is on;
// the sustain pedal (CC 64) keeps them while it is down.
// The layout follows the common ground of every patch (lib/launchkey_ctl.h;
// Nuno, 2026-12-01; the played controls on the faders since 2026-12-18:
// "The sliders are preferable to edit in realtime than pots"):
// Faders 1-8: LFO RATE, VIBRATO (the LFO's depth on pitch), CUTOFF,
//   RESONANCE, BASS, CELLO, VIOLA, VIOLIN (the sections, as drawbars);
//   fader 9: volume.
// Knobs, SOUND page (pot mode 1): ATTACK, DECAY, SUSTAIN, RELEASE (every
//   key's envelope), ENS DEPTH, ENS SPEED, SPLIT (the bass section's top
//   key), ENV>CUTOFF (the shared envelope on the low-pass, centre = 0).
// The values keep their storage groups (knob[SOUND] lfo rate .. resonance,
//   fader[] attack .. violin, as before 2026-12-18), so presets and saves
//   keep their meaning; kSPanelKnob / kSPanelFader say which control moves
//   which value, and pickup follows the value (as quartet_ctl.h).
// Knobs, FX page (pot modes 2 and 3; no MOD page): WIDTH (the ensemble's
//   stereo width: a divide-down machine has no glide, so knob 1 is this),
//   DELAY TIME, FB, MIX, REVERB, REVERB TIME, DIFFUSION, LOWPASS.
// Knobs and faders pick up (Launchkey::follow): after a preset or a page
// change, a control moves its value from where it is, without a jump.
// Fader buttons (each press acts): 1 LFO WAVE (sine, triangle, saw, square,
// random; under the LFO RATE fader since 2026-12-18, was button 3), 5 BASS: SPLIT / ALL (under the BASS fader: the bass plays the
// keys below SPLIT, or every key), 6 KEY TRACK (the low-pass follows the
// last key), 7 VELOCITY, 8 ENSEMBLE, 9 next preset; 2, 3 and 4 free.
// Track < >: the ensemble's mode SLOW, FULL, FAST. Play: HOLD. Click: tap
// tempo for the delay. Undo: preset 1. Mod wheel: more vibrato (up to half
// a semitone). Pitch bend: +-2 semitones.
// Top pads: presets 1-8. Bottom pads,
// while held, harder = more: SWELL (opens the low-pass), DARK (closes it),
// VIBRATO, WIDE (deeper ensemble), DIVE (pitch down), OCTAVE (up an
// octave), THROW (into the delay), BLOOM (more reverb).
//
// MIDI arrives in another thread: midi() only queues it (one producer),
// tick() handles it in the DSP thread (one consumer), as quartet_ctl.h.
// Header-only, C++11, no allocation; every type is a POD.
#ifndef STRINGS_CTL_H
#define STRINGS_CTL_H

#include <stdint.h>

#include "launchkey_ctl.h"
#include "strings_voice.h"

namespace freak {

enum { SPAGE_SOUND, SPAGE_FX, NUM_SPAGES };
enum { SK_LFORATE, SK_VIB, SK_ENSDEPTH, SK_ENSSPEED, SK_SPLIT, SK_ENV, SK_CUT, SK_RES };
enum { SX_WIDTH, SX_DTIME, SX_DFB, SX_DMIX, SX_RAMOUNT, SX_RTIME, SX_RDIFF, SX_RLP };
enum { SF_A, SF_D, SF_S, SF_R, SF_BASS, SF_CELLO, SF_VIOLA, SF_VIOLIN, SF_VOL, NUM_SF };
enum { SB_LFOWAVE, SB_FREE2, SB_FREE3, SB_FREE4, SB_BASS, SB_TRACK, SB_VELO, SB_ENS, SB_PRESET };
enum { SPERF_SWELL, SPERF_DARK, SPERF_VIBRATO, SPERF_WIDE, SPERF_DIVE, SPERF_OCTAVE, SPERF_THROW, SPERF_BLOOM, NUM_SPERF };
static const char *const kSLfoNames[5] = {"SINE", "TRIANGLE", "SAW", "SQUARE", "RANDOM"};
enum { SEV_PAGE, SEV_PRESET, SEV_RESET, SEV_ENS, SEV_ENSMODE, SEV_TOGGLE, SEV_LFOWAVE, SEV_HOLD,
       SEV_TAP, SEV_PICKED, SEV_UNMAPPED };
enum { ST_BASSALL, ST_TRACK, ST_VELO, NUM_ST };
static const char *const kSToggleNames[NUM_ST] = {"bass on every key", "key track", "velocity"};
const uint8_t kSPickedFader = 2;  // SEV_PICKED a: page 0/1 for knobs, 2 for faders
// A value's id: SV_SOUND + SK_*, SV_FX + SX_*, SV_FADER + SF_*.
enum { SV_SOUND = 0, SV_FX = 8, SV_FADER = 16, NUM_SV = 16 + NUM_SF };
// The panel (2026-12-18): the value each physical control moves. Every id
// appears exactly once (tested), so each value has one control, and its
// pickup state is the value's.
static const uint8_t kSPanelKnob[NUM_SPAGES][8] = {
    {SV_FADER + SF_A, SV_FADER + SF_D, SV_FADER + SF_S, SV_FADER + SF_R,  // SOUND knobs 1-4: the envelope
     SV_SOUND + SK_ENSDEPTH, SV_SOUND + SK_ENSSPEED, SV_SOUND + SK_SPLIT, SV_SOUND + SK_ENV},
    {SV_FX + SX_WIDTH, SV_FX + SX_DTIME, SV_FX + SX_DFB, SV_FX + SX_DMIX,
     SV_FX + SX_RAMOUNT, SV_FX + SX_RTIME, SV_FX + SX_RDIFF, SV_FX + SX_RLP}};
static const uint8_t kSPanelFader[NUM_SF] = {
    SV_SOUND + SK_LFORATE, SV_SOUND + SK_VIB, SV_SOUND + SK_CUT, SV_SOUND + SK_RES,  // faders 1-4: played
    SV_FADER + SF_BASS, SV_FADER + SF_CELLO, SV_FADER + SF_VIOLA, SV_FADER + SF_VIOLIN, SV_FADER + SF_VOL};

// Knob and fader maps (v = 0..127); the curves are my choice.
inline float s_unit(uint8_t v) { return (float)v * (1.0f / 127.0f); }
inline float s_sq(uint8_t v) { const float u = s_unit(v); return u * u; }
inline float s_bip(uint8_t v) { return clampf(((float)v - 64.0f) / 63.0f, -1.0f, 1.0f); }
inline float s_attack(uint8_t v) { return 0.002f * fast_exp2(11.2877124f * s_unit(v)); }  // 2 ms .. 5 s
inline float s_decay(uint8_t v) { return 0.01f * fast_exp2(9.96578428f * s_unit(v)); }    // 10 ms .. 10 s (decay, release)
inline float s_lfohz(uint8_t v) { return 0.1f * fast_exp2(6.64385619f * s_unit(v)); }      // 0.1 .. 10 Hz
inline float s_vib(uint8_t v) { return s_sq(v); }                                         // 0 .. 1 semitone
inline float s_speed(uint8_t v) { return fast_exp2(2.0f * s_bip(v)); }                    // 1/4 .. 4 x, centre 1 x
inline int s_split(uint8_t v) { return 36 + (int)(s_unit(v) * 36.0f + 0.5f); }            // C2 .. C5
inline float s_env(uint8_t v) { return 5.0f * s_bip(v); }                                 // +-5 octaves
inline float s_cut(uint8_t v) { return 10.0f * s_unit(v); }                               // 20 Hz .. 20 kHz
inline float s_q(uint8_t v) { return 0.5f + 11.5f * s_sq(v); }                            // Q 0.5 .. 12

// Presets: both knob pages, faders 1-8 (not the volume), the toggles, by
// value group (kSPanelKnob, kSPanelFader say which control moves which).
// Chosen from the parameter meanings, not tuned by ear.
enum { SP_ENS = 1, SP_BASSALL = 2, SP_TRACK = 4, SP_VELO = 8, SP_DELAY = 16 };
struct StringsPreset {
    const char *name;
    uint8_t ens_mode, lfo_wave, flags;
    uint8_t knob[NUM_SPAGES][8];
    uint8_t fader[8];
};
// knob[SOUND]: lfo rate, vibrato, ens depth, ens speed, split, env>cutoff, cutoff, resonance
// knob[FX]:    width, delay time, fb, mix, reverb, reverb time, diffusion, lowpass
// fader:       attack, decay, sustain, release, bass, cello, viola, violin
static const StringsPreset kSPresets[] = {
    // 1: every section, the classic ensemble, a 0.15 s attack, a 1.3 s release
    {"full ensemble", ENS_FULL, 0, SP_ENS,
     {{110, 0, 85, 64, 42, 64, 100, 10}, {110, 70, 40, 30, 45, 70, 64, 80}},
     {70, 70, 127, 90, 70, 95, 110, 85}},
    // 2: violins (4') over a little viola, a slower bow (0.28 s)
    {"violins", ENS_FULL, 0, SP_ENS,
     {{110, 20, 90, 64, 42, 64, 105, 15}, {120, 70, 40, 30, 55, 80, 64, 80}},
     {80, 70, 127, 90, 0, 0, 40, 120}},
    // 3: cellos and basses below C3, darker
    {"low strings", ENS_FULL, 0, SP_ENS,
     {{110, 0, 80, 60, 42, 64, 80, 20}, {100, 70, 40, 30, 40, 70, 64, 70}},
     {60, 70, 127, 85, 100, 120, 40, 0}},
    // 4: a 2.5 s swell into a 3 s release, the shared envelope opening the low-pass
    {"slow swell", ENS_FULL, 0, SP_ENS,
     {{70, 0, 100, 50, 42, 85, 75, 25}, {127, 70, 40, 30, 70, 100, 80, 80}},
     {116, 90, 127, 105, 60, 90, 100, 90}},
    // 5: plucked: no sustain, a 0.35 s decay, velocity
    {"pizzicato", ENS_FULL, 0, SP_ENS | SP_VELO,
     {{110, 0, 70, 64, 42, 64, 95, 20}, {110, 64, 50, 35, 50, 60, 64, 80}},
     {0, 65, 0, 66, 40, 70, 110, 80}},
    // 6: bright, a little resonance, the fast ensemble
    {"bright machine", ENS_FAST, 0, SP_ENS,
     {{110, 0, 90, 64, 42, 64, 112, 50}, {127, 70, 40, 30, 40, 70, 64, 90}},
     {40, 70, 127, 80, 0, 60, 120, 110}},
    // 7: dark pad: cello and bass on every key, a low cutoff the envelope opens
    {"dark pad", ENS_SLOW, 0, SP_ENS | SP_BASSALL,
     {{60, 15, 110, 45, 42, 90, 60, 30}, {110, 80, 50, 35, 80, 110, 80, 60}},
     {95, 90, 127, 105, 80, 120, 50, 0}},
    // 8: octave strings: violin and cello, slow ensemble, the delay on
    {"octave strings", ENS_SLOW, 0, SP_ENS | SP_DELAY,
     {{110, 10, 100, 64, 42, 64, 100, 15}, {120, 72, 45, 35, 60, 80, 64, 80}},
     {60, 70, 127, 90, 0, 110, 0, 110}},
};
const int kNumSPresets = sizeof(kSPresets) / sizeof(kSPresets[0]);
const uint8_t kSVolumeInit = 100;

struct SEvent { uint8_t type, a, b, c; };
struct SMidi { uint8_t s, d1, d2, pad_; };
const int kSRing = 64;
const int kSEvents = 8;

#pragma GCC push_options
#pragma GCC optimize("Os")
struct StringsCtl {
    SMidi ring[kSRing];
    volatile uint8_t rhead, rtail;
    uint8_t knob[NUM_SPAGES][8];   // the values, by group (SV_*)
    uint8_t fader[NUM_SF];
    bool picked[NUM_SV];           // pickup (Launchkey::follow), per value: its one control's
    int16_t anchor_phys[NUM_SV];
    uint8_t anchor_val[NUM_SV];
    uint8_t phys[8];               // where each physical knob was last (one set for both pages)
    bool phys_known[8];
    uint8_t fphys[NUM_SF];         // where each physical fader was last
    bool fphys_known[NUM_SF];
    int page, preset, ens_mode, lfo_wave;
    bool ensemble, bass_all, track, velo, delay_on, hold, pedal;
    float bend, modwheel, tap_s;
    float perf[NUM_SPERF];
    uint8_t down[128], latched[128], pedaled[128];
    uint8_t snote[kSSlots];
    bool sgate[kSSlots];
    uint32_t strig[kSSlots], sstamp[kSSlots];  // stamp: last note-on or release
    float svel[kSSlots];
    uint8_t last_note;
    uint32_t ticks, stamp, last_tap;
    SEvent events[kSEvents];
    uint8_t ev_head, ev_count;
    uint32_t unmapped_seen[16][4];
    PsGesture psg;              // Device Lock / Select + a preset pad (preset_store.h)

    void push_event(uint8_t type, uint8_t a, uint8_t b = 0, uint8_t c = 0) {
        if (ev_count == kSEvents) return;
        SEvent &e = events[(ev_head + ev_count) % kSEvents];
        e.type = type; e.a = a; e.b = b; e.c = c;
        ev_count++;
    }
    bool pop_event(SEvent &e) {
        if (ev_count == 0) return false;
        e = events[ev_head];
        ev_head = (uint8_t)((ev_head + 1) % kSEvents);
        ev_count--;
        return true;
    }

    // ---- presets and pickup
    void load(const StringsPreset &p) {
        for (int g = 0; g < NUM_SPAGES; g++)
            for (int k = 0; k < 8; k++) knob[g][k] = p.knob[g][k];
        for (int f = 0; f < 8; f++) fader[f] = p.fader[f];
        ens_mode = p.ens_mode; lfo_wave = p.lfo_wave;
        ensemble = p.flags & SP_ENS; bass_all = p.flags & SP_BASSALL; track = p.flags & SP_TRACK;
        velo = p.flags & SP_VELO; delay_on = p.flags & SP_DELAY;
        tap_s = 0.0f;
    }
    // The value with id (SV_*).
    uint8_t &val(int id) { return id < SV_FADER ? knob[id >> 3][id & 7] : fader[id - SV_FADER]; }
    // Value id's pickup from its control's position (known: the control has
    // sent a position): picked within 2 steps, else scaled from there on.
    void anchor(int id, bool known, uint8_t pos) {
        const int d = (int)pos - (int)val(id);
        picked[id] = known && d >= -2 && d <= 2;
        anchor_phys[id] = known ? pos : -1;
        anchor_val[id] = val(id);
    }
    void reanchor_knobs(int g) {
        for (int k = 0; k < 8; k++) anchor(kSPanelKnob[g][k], phys_known[k], phys[k]);
    }
    void reanchor_faders() {  // not the volume: a preset does not set it
        for (int f = 0; f < NUM_SF; f++)
            if (kSPanelFader[f] != SV_FADER + SF_VOL) anchor(kSPanelFader[f], fphys_known[f], fphys[f]);
    }
    // Saved presets (preset_store.h): what load() sets, as the panel has it.
    // Not saved: the volume (as in a preset), a tapped delay time (load()
    // clears it: the delay follows its knob), the performance pads.
    // Tags: 1-2 knob pages SOUND, FX; 3 faders 1-8; 4 ensemble mode; 5 LFO
    // wave; 6 ensemble; 7 bass on every key; 8 key track; 9 velocity;
    // 10 delay.
    PS_COLD(save_fields) void save_fields(PsWriter &w) const {
        for (int g = 0; g < NUM_SPAGES; g++) w.raw((uint8_t)(1 + g), knob[g], 8);
        w.raw(3, fader, 8);
        w.u8(4, ens_mode); w.u8(5, lfo_wave);
        w.u8(6, ensemble); w.u8(7, bass_all); w.u8(8, track); w.u8(9, velo); w.u8(10, delay_on);
    }
    PS_COLD(recall_fields) void recall_fields(const PsReader &r) {
        for (int g = 0; g < NUM_SPAGES; g++) r.bytes((uint8_t)(1 + g), knob[g], 8, 128);
        uint8_t f[8];
        if (r.bytes(3, f, 8, 128))
            for (int i = 0; i < 8; i++) fader[i] = f[i];  // not the volume (fader 9)
        r.u8(4, ens_mode, NUM_ENS); r.u8(5, lfo_wave, 5);
        r.flag(6, ensemble); r.flag(7, bass_all); r.flag(8, track); r.flag(9, velo); r.flag(10, delay_on);
        tap_s = 0.0f;  // as load()
    }
    PS_COLD(recall_saved) void recall_saved(int i) {
        if (ps_saved(i)) recall_fields(ps_reader(i));
    }
    void apply_preset(int i) {
        preset = i;
        load(kSPresets[i]);
        recall_saved(i);
        for (int g = 0; g < NUM_SPAGES; g++) reanchor_knobs(g);
        reanchor_faders();
        push_event(SEV_PRESET, (uint8_t)i);
    }
    // A preset pad: recall, or with Device Lock held save the panel there,
    // with Device Select give the slot its built-in back.
    PS_COLD(preset_pad) void preset_pad(int i) {
        const int g = psg.take(ticks);
        if (g == PSG_SAVE) {
            if (ps_save(*this, i)) preset = i;
            return;
        }
        if (g == PSG_RESTORE) ps_clear(i);
        apply_preset(i);
    }

    void init() {
        rhead = rtail = 0;
        for (int k = 0; k < 8; k++) { phys[k] = 0; phys_known[k] = false; }
        for (int f = 0; f < NUM_SF; f++) { fphys[f] = 0; fphys_known[f] = false; }
        page = SPAGE_SOUND;
        hold = pedal = false;
        bend = modwheel = 0.0f;
        for (int i = 0; i < NUM_SPERF; i++) perf[i] = 0.0f;
        for (int n = 0; n < 128; n++) down[n] = latched[n] = pedaled[n] = 0;
        for (int i = 0; i < kSSlots; i++) {
            snote[i] = 60; sgate[i] = false; strig[i] = 0; sstamp[i] = 0; svel[i] = 0.0f;
        }
        last_note = 60;
        ticks = stamp = last_tap = 0;
        ev_head = ev_count = 0;
        for (int c = 0; c < 16; c++)
            for (int w = 0; w < 4; w++) unmapped_seen[c][w] = 0;
        preset = 0;
        load(kSPresets[0]);
        recall_saved(0);
        psg.init();
        fader[SF_VOL] = kSVolumeInit;
        for (int id = 0; id < NUM_SV; id++) {
            picked[id] = id < SV_FX || id >= SV_FADER;  // the SOUND page and the faders jump at power-on
            anchor_phys[id] = -1;
            anchor_val[id] = val(id);
        }
        publish();
    }

    // ---- MIDI in: queued here, handled in tick()
    void midi(uint8_t s, uint8_t d1, uint8_t d2) {
        const uint8_t next = (uint8_t)((rtail + 1) % kSRing);
        if (next == rhead) return;  // full: drop
        ring[rtail].s = s; ring[rtail].d1 = d1; ring[rtail].d2 = d2;
        __asm__ volatile("" ::: "memory");
        rtail = next;
    }

    // ---- keys
    bool is_held(int n) const { return down[n] || latched[n] || pedaled[n]; }
    void key_on(int n, uint8_t v = 100) {
        down[n] = 1;
        if (hold) latched[n] = 1;
        if (pedal) pedaled[n] = 1;
        last_note = (uint8_t)n;
        int best = -1;
        for (int i = 0; i < kSSlots && best < 0; i++)  // its own slot, held or releasing
            if (snote[i] == n && (sgate[i] || sstamp[i] != 0)) best = i;
        if (best < 0)
            for (int i = 0; i < kSSlots; i++)  // the slot released longest ago
                if (!sgate[i] && (best < 0 || sstamp[i] < sstamp[best])) best = i;
        if (best < 0)
            for (int i = 0; i < kSSlots; i++)  // all held: the oldest
                if (best < 0 || sstamp[i] < sstamp[best]) best = i;
        snote[best] = (uint8_t)n;
        sgate[best] = true;
        strig[best]++;
        sstamp[best] = ++stamp;
        svel[best] = s_unit(v);
    }
    void key_off(int n) {
        if (!down[n]) return;
        down[n] = 0;
        release_unheld();
    }
    void release_unheld() {
        for (int i = 0; i < kSSlots; i++)
            if (sgate[i] && !is_held(snote[i])) { sgate[i] = false; sstamp[i] = ++stamp; }
    }
    void set_hold(bool on) {
        hold = on;
        push_event(SEV_HOLD, on);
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
        release_unheld();
    }

    // ---- controls
    void set_page(int p, uint8_t src) {
        if (p != page) push_event(SEV_PAGE, (uint8_t)p, src);
        page = p;
        reanchor_knobs(p);
    }
    void on_knob(int k, uint8_t v) {
        const int id = kSPanelKnob[page][k];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(SEV_PICKED, (uint8_t)page, (uint8_t)k, val(id));
        phys[k] = v;
        phys_known[k] = true;
        if (id == SV_FX + SX_DTIME) tap_s = 0.0f;
    }
    // Knob CC from pot mode p (pot_cc): 1 = SOUND, 2 and 3 = FX.
    void on_pot(int pc, uint8_t v, uint8_t cc) {
        const int pg = (pc >> 3) == POT_SOUND ? SPAGE_SOUND : SPAGE_FX;
        if (pg != page) set_page(pg, cc);
        on_knob(pc & 7, v);
    }
    void on_fader(int f, uint8_t v) {
        const int id = kSPanelFader[f];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(SEV_PICKED, kSPickedFader, (uint8_t)f, val(id));
        fphys[f] = v;
        fphys_known[f] = true;
    }
    void toggle(bool &x, uint8_t which) { x = !x; push_event(SEV_TOGGLE, which, x); }
    void on_button(int b) {  // fader buttons, on every message (each press)
        switch (b) {
        case SB_LFOWAVE: lfo_wave = (lfo_wave + 1) % 5; push_event(SEV_LFOWAVE, (uint8_t)lfo_wave); break;
        case SB_BASS: toggle(bass_all, ST_BASSALL); break;  // under the BASS fader
        case SB_TRACK: toggle(track, ST_TRACK); break;
        case SB_VELO: toggle(velo, ST_VELO); break;
        case SB_ENS: ensemble = !ensemble; push_event(SEV_ENS, ensemble); break;
        case SB_PRESET: apply_preset((preset + 1) % kNumSPresets); break;
        default: break;  // 2, 3, 4 free
        }
    }
    void step_ens(int d) {
        const int m = ens_mode + d;
        if (m < 0 || m >= NUM_ENS) return;
        ens_mode = m;
        push_event(SEV_ENSMODE, (uint8_t)m);
    }
    void on_tap() {
        // two taps 0.05 .. 1.5 s apart set the delay time
        const uint32_t dt = ticks - last_tap;
        if (last_tap != 0 && dt >= (uint32_t)(0.05f * kControlRate) && dt <= (uint32_t)(1.5f * kControlRate)) {
            tap_s = (float)dt / kControlRate;
            push_event(SEV_TAP, (uint8_t)clampf(tap_s * 100.0f, 0.0f, 255.0f));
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
        perf[i - 8] = s_unit(v);  // strike sets the amount, pressure then follows
    }
    void unmapped(uint8_t ch, uint8_t num, uint8_t v) {
        uint32_t &w = unmapped_seen[ch][num >> 5];
        const uint32_t bit = 1u << (num & 31);
        if (w & bit) return;
        w |= bit;
        push_event(SEV_UNMAPPED, (uint8_t)(ch + 1), num, v);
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
            else if (d1 == 1) modwheel = s_unit(d2);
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
            case 102: step_ens(-1); break;     // track <
            case 103: step_ens(+1); break;     // track >
            case 115: set_hold(!hold); break;  // Play
            case 76: on_tap(); break;          // Click
            case 77: apply_preset(0); push_event(SEV_RESET, 0); break;  // Undo
            case 104: case 105: case 106: case 107:  // free (106 + 107: the patch switch)
            case 74: case 75: case 116: case 117: case 118: break;
            default: unmapped(ch, d1, d2);
            }
        } else if (type == 0xB0 && ch != 15) {
            unmapped(ch, d1, d2);
        }
    }

    // Once per block: MIDI in, then the buses.
    void tick() {
        ticks++;
        while (rhead != rtail) {
            const SMidi m = ring[rhead];
            __asm__ volatile("" ::: "memory");
            rhead = (uint8_t)((rhead + 1) % kSRing);
            handle(m.s, m.d1, m.d2);
        }
        publish();
    }

    void publish() {
        StringsBus &B = sbus();
        StringsParams &P = B.P;
        const uint8_t *s = knob[SPAGE_SOUND], *x = knob[SPAGE_FX];
        const float *pf = perf;
        P.a = s_attack(fader[SF_A]);
        P.d = s_decay(fader[SF_D]);
        P.s = s_unit(fader[SF_S]);
        P.r = s_decay(fader[SF_R]);
        P.sec[SEC_BASS] = s_unit(fader[SF_BASS]);
        P.sec[SEC_CELLO] = s_unit(fader[SF_CELLO]);
        P.sec[SEC_VIOLA] = s_unit(fader[SF_VIOLA]);
        P.sec[SEC_VIOLIN] = s_unit(fader[SF_VIOLIN]);
        P.split = s_split(s[SK_SPLIT]);
        P.bass_all = bass_all;
        P.velocity = velo;
        P.pitch_st = 2.0f * bend - 2.0f * pf[SPERF_DIVE] + (pf[SPERF_OCTAVE] > 0.0f ? 12.0f : 0.0f);
        P.vib_st = s_vib(s[SK_VIB]) + 0.5f * modwheel + 0.7f * pf[SPERF_VIBRATO];
        P.lfo_hz = s_lfohz(s[SK_LFORATE]);
        P.lfo_wave = lfo_wave;
        P.cut_oct = s_cut(s[SK_CUT]) + 4.0f * pf[SPERF_SWELL] - 4.0f * pf[SPERF_DARK];
        P.q = s_q(s[SK_RES]);
        P.env_oct = s_env(s[SK_ENV]);
        P.track = track ? 1.0f : 0.0f;
        P.ensemble = ensemble;
        P.ens_mode = ens_mode;
        P.ens_depth = s_unit(s[SK_ENSDEPTH]) + 0.5f * pf[SPERF_WIDE];
        P.ens_speed = s_speed(s[SK_ENSSPEED]);
        P.width = s_unit(x[SX_WIDTH]);
        P.level = 1.0f;
        for (int i = 0; i < kSSlots; i++) {
            B.note[i] = snote[i];
            B.gate[i] = sgate[i];
            B.trig[i] = strig[i];
            B.vel[i] = svel[i];
        }
        B.last_note = last_note;
        // freak's Bus: delay, reverb, volume (fx_delay_st, fx_reverb, the master gain)
        Bus &b = bus();
        const float th = pf[SPERF_THROW];
        b.delay_on = delay_on || th > 0.0f;
        b.delay_t = tap_s > 0.0f ? tap_s : 0.01f * fast_exp2(7.22881869f * s_unit(x[SX_DTIME]));  // 10 ms .. 1.5 s
        b.delay_fb = clampf(0.95f * s_unit(x[SX_DFB]) + 0.4f * th, 0.0f, 0.95f);
        b.delay_mix = th > 0.0f ? clampf(s_unit(x[SX_DMIX]) + 0.6f * th, 0.0f, 1.0f) : s_unit(x[SX_DMIX]);
        b.rev_amount = clampf(s_unit(x[SX_RAMOUNT]) + 0.6f * pf[SPERF_BLOOM], 0.0f, 1.0f);
        b.rev_time = s_unit(x[SX_RTIME]);
        b.rev_diff = s_unit(x[SX_RDIFF]);
        b.rev_lp = s_unit(x[SX_RLP]);
        b.master = s_sq(fader[SF_VOL]);  // as every patch: gain/vca, 1 at the top
    }
};
#pragma GCC pop_options

}  // namespace freak

#endif
