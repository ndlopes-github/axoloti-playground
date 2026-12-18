// pads_ctl.h: maps a Launchkey 49 MK3 (standalone mode) onto the pads
// patch: five voices playing spectral wavetables (lib/pads_voice.h) that a
// background thread builds with the PADsynth algorithm (lib/pads_build.h,
// objects/pads_build.axo). This file is the single source of truth for
// docs/pads_cheatsheet.tex.
//
// The common ground of every patch (lib/launchkey_ctl.h; Nuno, 2026-12-01,
// the panel 2026-12-18: "the sliders are preferable to edit in realtime"):
// Faders 1-8: LFO RATE, LFO > CUTOFF (its depth), CUTOFF, RESONANCE,
//   VIBRATO (the LFO on the pitch), WIDTH (stereo), ENV > CUTOFF (the
//   filter envelope, either way), LOW CUT (high-pass, off at 0); 9: volume.
// Knobs, SOUND page (pot mode 1): amp ATTACK, DECAY, SUSTAIN, RELEASE; 5-8:
//   the filter envelope's.
// The values keep their storage (knob[SOUND] = PDK_*, fader[] = PDF_*, as
//   before 2026-12-18; presets and saved records unchanged): kPdPanelKnob /
//   kPdPanelFader say which physical control moves which value, and pickup
//   follows the value.
// Knobs, BUILD page (pot mode 2): BANDWIDTH, BW SCALE (how the bands widen
//   with the partial), STRETCH (partials off the harmonic series),
//   BRIGHTNESS, ODD/EVEN, FORMANT (a resonance's frequency), FORMANT DEPTH,
//   HARMONICS (how many partials). The tables are rebuilt a quarter second
//   after the knobs come to rest; held notes crossfade into the new sound.
// Knobs, FX page (pot mode 3): GLIDE, DELAY TIME, FEEDBACK, MIX, REVERB,
//   REVERB TIME, DIFFUSION, REVERB LOW-PASS.
// Knobs and faders pick up (Launchkey::follow).
// Fader buttons (each press acts): 1 LFO WAVE, 2 NEW TAKE (new random
//   phases: the same spectrum, another recording of it), 3 FILTER MODE
//   (LP, BP, HP), 4 free, 5 GLIDE, 6 KEY TRACK, 7 VELOCITY, 8 DELAY, 9 next
//   preset.
// Track < >: the harmonic profile (SAW, SOFT, HOLLOW, ORGAN, CHOIR, BELL).
// Capture MIDI: dice (a random BUILD page and profile). Click: tap the
// delay time. Undo: preset 1. Play: HOLD. Sustain pedal (CC 64).
// Top pads: presets 1-8. Bottom pads,
// while held (strike, then pressure): SWEEP, DIVE, VIBRATO, OCTAVE, THROW,
// SWELL, TREMOLO, DARK.
//
// MIDI arrives in another thread: midi() only queues it (one producer),
// tick() handles it in the DSP thread (one consumer). The build request is
// handed to the builder thread with a generation count (seqlock: the spec,
// then the count; the reader copies and checks the count did not move).
// Header-only, C++11, no allocation; every type is a POD.
#ifndef PADS_CTL_H
#define PADS_CTL_H

#include <stdint.h>

#include "launchkey_ctl.h"
#include "pads_voice.h"

namespace freak {

// What pads_voices reads, once per block.
struct PadBus {
    PadParams P;
    uint8_t note[kPadVoices];
    bool gate[kPadVoices];
    uint32_t trig[kPadVoices];  // a change starts the voice
    float vel[kPadVoices];
    float hpf_hz;               // 0: off
    PadSpec spec;               // the tables to build
    volatile uint32_t spec_gen; // +1 when spec changes (after it is written)
};
static PadBus g_pbus;
inline PadBus &pbus() { return g_pbus; }

// The builder's side of the handoff: a consistent copy of the latest spec.
inline uint32_t pad_read_spec(const PadBus &b, PadSpec &out) {
    for (;;) {
        const uint32_t g1 = b.spec_gen;
        __asm__ volatile("" ::: "memory");
        out = b.spec;
        __asm__ volatile("" ::: "memory");
        if (b.spec_gen == g1) return g1;
    }
}

enum { PDPAGE_SOUND, PDPAGE_BUILD, PDPAGE_FX, NUM_PDPAGES };
enum { PDK_LFORATE, PDK_LFOCUT, PDK_VIB, PDK_WIDTH, PDK_ENV, PDK_LOWCUT, PDK_CUTOFF, PDK_RESO };
enum { PDB_BW, PDB_BWSCALE, PDB_STRETCH, PDB_BRIGHT, PDB_ODDEVEN, PDB_FORMANT, PDB_FDEPTH, PDB_HARM };
enum { PDX_GLIDE, PDX_DTIME, PDX_DFB, PDX_DMIX, PDX_REV, PDX_RTIME, PDX_RDIFF, PDX_RLP };
enum { PDF_AA, PDF_AD, PDF_AS, PDF_AR, PDF_FA, PDF_FD, PDF_FS, PDF_FR, PDF_VOL, NUM_PDF };
// Fader buttons 1..9 in order; LFO WAVE under LFO RATE, FILTER MODE under
// CUTOFF (swapped 2026-12-18, Nuno: "move LFO WAVE to button 1").
enum { PDBT_LFOWAVE, PDBT_TAKE, PDBT_FMODE, PDBT_FREE4, PDBT_GLIDE, PDBT_KEYTRACK, PDBT_VELOCITY, PDBT_DELAY, PDBT_PRESET };
enum { PDPERF_SWEEP, PDPERF_DIVE, PDPERF_VIBRATO, PDPERF_OCTAVE, PDPERF_THROW, PDPERF_SWELL, PDPERF_TREMOLO, PDPERF_DARK, NUM_PDPERF };
enum { PDEV_PRESET, PDEV_PROFILE, PDEV_TAKE, PDEV_HOLD, PDEV_DICE, PDEV_RESET, PDEV_PICKED, PDEV_UNMAPPED,
       PDEV_TOGGLE, PDEV_BUILD };
const uint8_t kPdPickedFader = 3;  // PDEV_PICKED a: page 0..2 for knobs, 3 for faders
// The panel (2026-12-18, the common ground): value ids, one per stored value,
// and which physical control moves which. PV_SOUND + PDK_* = knob[SOUND][],
// PV_BUILD + PDB_* = knob[BUILD][], PV_FX + PDX_* = knob[FX][], PV_ENV +
// PDF_* = fader[] (PV_ENV + PDF_VOL the volume). Each id is moved by
// exactly one control (tests/test_pads.cpp).
enum { PV_SOUND = 0, PV_BUILD = 8, PV_FX = 16, PV_ENV = 24, NUM_PV = PV_ENV + NUM_PDF };
static const uint8_t kPdPanelKnob[3][8] = {  // [page][knob]
    {PV_ENV + PDF_AA, PV_ENV + PDF_AD, PV_ENV + PDF_AS, PV_ENV + PDF_AR,   // SOUND: amp A D S R,
     PV_ENV + PDF_FA, PV_ENV + PDF_FD, PV_ENV + PDF_FS, PV_ENV + PDF_FR},  // then the filter's
    {PV_BUILD + 0, PV_BUILD + 1, PV_BUILD + 2, PV_BUILD + 3, PV_BUILD + 4, PV_BUILD + 5, PV_BUILD + 6, PV_BUILD + 7},
    {PV_FX + 0, PV_FX + 1, PV_FX + 2, PV_FX + 3, PV_FX + 4, PV_FX + 5, PV_FX + 6, PV_FX + 7},
};
static const uint8_t kPdPanelFader[9] = {
    PV_SOUND + PDK_LFORATE, PV_SOUND + PDK_LFOCUT, PV_SOUND + PDK_CUTOFF, PV_SOUND + PDK_RESO,
    PV_SOUND + PDK_VIB, PV_SOUND + PDK_WIDTH, PV_SOUND + PDK_ENV, PV_SOUND + PDK_LOWCUT,
    PV_ENV + PDF_VOL,
};
static const char *const kPdFmodeNames[3] = {"LOW-PASS", "BAND-PASS", "HIGH-PASS"};
static const char *const kPdLfoNames[kNumLfoWaves] = {"SINE", "TRIANGLE", "SAW", "SQUARE", "S&H"};
const uint32_t kPdDebounce = (uint32_t)(0.25f * kControlRate);  // knobs at rest this long: rebuild

// Knob and fader maps (v = 0..127).
inline float pd_lfo_hz(uint8_t v) { return 0.05f * fast_exp2(8.64385619f * unit(v)); }      // 0.05 .. 20 Hz
inline float pd_cut_oct(uint8_t v) { return 10.0f * unit(v); }                             // 20 Hz .. 20 kHz
inline float pd_q(uint8_t v) { return 0.5f * fast_exp2(5.32192809f * unit(v)); }           // 0.5 .. 20
inline float pd_env_oct(uint8_t v) { return 5.0f * clampf(((float)v - 64.0f) / 63.0f, -1.0f, 1.0f); }
inline float pd_lowcut(uint8_t v) { return v == 0 ? 0.0f : 20.0f * fast_exp2(7.0f * unit(v)); }  // off; 20 .. 2560 Hz
inline float pd_delay_s(uint8_t v) { return 0.01f * fast_exp2(7.22881869f * unit(v)); }    // 10 ms .. 1.5 s
inline float pd_glide(uint8_t v) { return 2.0f * unit(v) * unit(v); }                       // 0 .. 2 s

// Presets: profile, the three knob pages, faders 1-8, switches, the seed.
// Set from the parameter meanings, not tuned by ear.
enum { PDP_GLIDE = 1, PDP_KEYTRACK = 2, PDP_VELOCITY = 4, PDP_DELAY = 8 };
struct PadPreset {
    const char *name;
    uint8_t profile, fmode, lfo_wave, flags;
    uint8_t knob[NUM_PDPAGES][8];
    uint8_t fader[8];  // amp A D S R, filter A D S R
};
// knob[SOUND]: lfo rate, lfo>cutoff, vibrato, width, env>cutoff, low cut, cutoff, resonance
// knob[BUILD]: bandwidth, bw scale, stretch, brightness, odd/even, formant, formant depth, harmonics
// knob[FX]:    glide, delay time, feedback, mix, reverb, reverb time, diffusion, reverb low-pass
// faders: env_time (1 ms .. 10 s, a decade per 32 steps) and sustain levels
static const PadPreset kPdPresets[] = {
    {"warm pad", PADP_SAW, 0, 0, PDP_KEYTRACK,
     {{30, 10, 0, 110, 72, 0, 85, 20}, {80, 64, 0, 50, 64, 64, 0, 110}, {0, 70, 40, 25, 70, 90, 64, 70}},
     {85, 70, 110, 95, 90, 90, 80, 95}},
    {"choir", PADP_CHOIR, 0, 0, PDP_KEYTRACK,
     {{40, 0, 8, 100, 64, 0, 100, 10}, {72, 70, 0, 64, 64, 70, 40, 100}, {0, 70, 40, 20, 80, 95, 70, 64}},
     {80, 70, 115, 90, 0, 70, 127, 90}},
    {"strings", PADP_SAW, 0, 0, PDP_KEYTRACK | PDP_VELOCITY,
     {{90, 0, 12, 115, 64, 15, 95, 15}, {64, 80, 0, 76, 64, 85, 30, 120}, {0, 70, 40, 20, 65, 80, 64, 80}},
     {70, 70, 120, 85, 0, 70, 127, 85}},
    {"organ", PADP_ORGAN, 0, 0, PDP_KEYTRACK,
     {{101, 0, 25, 90, 64, 0, 110, 0}, {30, 40, 0, 64, 64, 64, 0, 127}, {0, 70, 40, 20, 50, 60, 64, 80}},
     {15, 60, 127, 40, 0, 70, 127, 40}},
    {"bell", PADP_BELL, 0, 0, PDP_KEYTRACK | PDP_VELOCITY,
     {{40, 0, 0, 100, 64, 0, 120, 0}, {24, 40, 10, 70, 64, 64, 0, 127}, {0, 75, 45, 30, 90, 100, 70, 80}},
     {2, 110, 0, 105, 0, 70, 127, 105}},
    {"hollow", PADP_HOLLOW, 0, 1, PDP_KEYTRACK,
     {{20, 25, 0, 110, 70, 0, 80, 40}, {96, 64, 0, 60, 64, 64, 0, 90}, {0, 85, 50, 30, 70, 90, 64, 64}},
     {90, 70, 110, 100, 95, 90, 90, 100}},
    {"wind", PADP_SOFT, 0, 0, 0,
     {{10, 50, 0, 127, 64, 30, 100, 50}, {120, 110, 0, 90, 64, 64, 0, 127}, {0, 70, 40, 20, 90, 110, 80, 70}},
     {100, 80, 110, 110, 0, 70, 127, 100}},
    {"dark drone", PADP_SAW, 0, 0, PDP_KEYTRACK,
     {{15, 30, 0, 120, 80, 0, 60, 45}, {100, 90, 0, 30, 64, 30, 60, 127}, {0, 90, 55, 30, 100, 115, 80, 60}},
     {105, 90, 110, 115, 110, 100, 70, 110}},
};
const int kNumPdPresets = sizeof(kPdPresets) / sizeof(kPdPresets[0]);
const uint8_t kPdVolumeInit = 100;

struct PdEvent { uint8_t type, a, b, c; };
struct PdMidi { uint8_t s, d1, d2, pad_; };
const int kPdRing = 64;
const int kPdEvents = 8;

#pragma GCC push_options
#pragma GCC optimize("Os")
struct PadsCtl {
    PdMidi ring[kPdRing];
    volatile uint8_t rhead, rtail;
    uint8_t knob[NUM_PDPAGES][8];
    uint8_t fader[NUM_PDF];
    // pickup (Launchkey::follow), per value id (PV_*); where each physical
    // knob and fader last was
    bool picked[NUM_PV];
    int16_t anchor_phys[NUM_PV];
    uint8_t anchor_val[NUM_PV];
    uint8_t phys[8];
    bool phys_known[8];
    uint8_t fphys[NUM_PDF];
    bool fphys_known[NUM_PDF];
    int page, preset, profile, fmode, lfo_wave;
    bool glide, keytrack, velocity, delay_on, hold, pedal;
    uint32_t seed;
    float bend, modwheel, delay_s, perf[NUM_PDPERF], vib_phase, trem_phase, lfo_hz;
    bool dirty;                  // a control changed: publish recomputes what it sets
    Lfo lfo;
    uint8_t down[128], latched[128];
    uint8_t vnote[kPadVoices];
    bool vgate[kPadVoices];
    uint32_t vtrig[kPadVoices], vstamp[kPadVoices];
    float vvel[kPadVoices];
    uint32_t stamp, ticks, last_tap, rng;
    PadSpec seen, req;           // the design as the knobs have it; the one last requested
    uint32_t seen_tick;          // when seen last changed
    PdEvent events[kPdEvents];
    uint8_t ev_head, ev_count;
    uint32_t unmapped_seen[16][4];
    PsGesture psg;               // Device Lock / Select + a preset pad (preset_store.h)

    void push_event(uint8_t type, uint8_t a, uint8_t b = 0, uint8_t c = 0) {
        if (ev_count == kPdEvents) return;
        PdEvent &e = events[(ev_head + ev_count) % kPdEvents];
        e.type = type; e.a = a; e.b = b; e.c = c;
        ev_count++;
    }
    bool pop_event(PdEvent &e) {
        if (ev_count == 0) return false;
        e = events[ev_head];
        ev_head = (uint8_t)((ev_head + 1) % kPdEvents);
        ev_count--;
        return true;
    }
    void unmapped(uint8_t ch, uint8_t num, uint8_t v) {
        uint32_t &w = unmapped_seen[ch][num >> 5];
        const uint32_t bit = 1u << (num & 31);
        if (w & bit) return;
        w |= bit;
        push_event(PDEV_UNMAPPED, (uint8_t)(ch + 1), num, v);
    }

    // ---- presets and pickup
    void load(const PadPreset &p) {
        for (int g = 0; g < NUM_PDPAGES; g++)
            for (int k = 0; k < 8; k++) knob[g][k] = p.knob[g][k];
        for (int f = 0; f < 8; f++) fader[f] = p.fader[f];
        profile = p.profile; fmode = p.fmode; lfo_wave = p.lfo_wave;
        glide = p.flags & PDP_GLIDE; keytrack = p.flags & PDP_KEYTRACK;
        velocity = p.flags & PDP_VELOCITY; delay_on = p.flags & PDP_DELAY;
        delay_s = pd_delay_s(knob[PDPAGE_FX][PDX_DTIME]);
        dirty = true;
    }
    // Pickup per value (as quartet): a value set by a preset or the dice is
    // anchored where its control physically is.
    uint8_t &val(int id) { return id < PV_ENV ? knob[id >> 3][id & 7] : fader[id - PV_ENV]; }
    void anchor(int id, bool known, uint8_t pos) {
        const int d = (int)pos - (int)val(id);
        picked[id] = known && d >= -2 && d <= 2;
        anchor_phys[id] = known ? pos : -1;
        anchor_val[id] = val(id);
    }
    void reanchor_knobs(int g) {
        for (int k = 0; k < 8; k++) anchor(kPdPanelKnob[g][k], phys_known[k], phys[k]);
    }
    void reanchor_faders() {  // faders 1-8: not the volume, which presets keep
        for (int f = 0; f < 8; f++) anchor(kPdPanelFader[f], fphys_known[f], fphys[f]);
    }
    // Saved presets (preset_store.h): what load() sets, as the panel has it,
    // and the take (NEW TAKE's seed: a preset keeps the take it was saved
    // with; a built-in leaves the current one, as before). Not saved: the
    // volume (as in a preset), a tapped delay time (load() sets the delay
    // from its knob), the performance pads.
    // Tags: 1-3 knob pages SOUND, BUILD, FX; 4 faders 1-8; 5 profile;
    // 6 filter mode; 7 LFO wave; 8 glide; 9 key track; 10 velocity;
    // 11 delay; 12 take (seed, 4 bytes).
    PS_COLD(save_fields) void save_fields(PsWriter &w) const {
        for (int g = 0; g < NUM_PDPAGES; g++) w.raw((uint8_t)(1 + g), knob[g], 8);
        w.raw(4, fader, 8);
        w.u8(5, profile); w.u8(6, fmode); w.u8(7, lfo_wave);
        w.u8(8, glide); w.u8(9, keytrack); w.u8(10, velocity); w.u8(11, delay_on);
        w.raw(12, &seed, 4);
    }
    PS_COLD(recall_fields) void recall_fields(const PsReader &r) {
        for (int g = 0; g < NUM_PDPAGES; g++) r.bytes((uint8_t)(1 + g), knob[g], 8, 128);
        uint8_t f[8];
        if (r.bytes(4, f, 8, 128))
            for (int i = 0; i < 8; i++) fader[i] = f[i];  // not the volume (fader 9)
        r.u8(5, profile, NUM_PADP); r.u8(6, fmode, 3); r.u8(7, lfo_wave, kNumLfoWaves);
        r.flag(8, glide); r.flag(9, keytrack); r.flag(10, velocity); r.flag(11, delay_on);
        r.raw(12, &seed, 4);  // any value is a take
        delay_s = pd_delay_s(knob[PDPAGE_FX][PDX_DTIME]);  // as load()
        dirty = true;
    }
    PS_COLD(recall_saved) void recall_saved(int i) {
        if (ps_saved(i)) recall_fields(ps_reader(i));
    }
    void apply_preset(int i) {
        preset = i;
        load(kPdPresets[i]);
        recall_saved(i);
        reanchor_knobs(page);  // the other pages when they come up
        reanchor_faders();
        push_event(PDEV_PRESET, (uint8_t)i);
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
        for (int f = 0; f < NUM_PDF; f++) { fphys[f] = 0; fphys_known[f] = false; }
        page = PDPAGE_SOUND;
        hold = pedal = false;
        dirty = true;
        lfo_hz = 1.0f;
        seed = 1;
        bend = modwheel = 0.0f;
        for (int i = 0; i < NUM_PDPERF; i++) perf[i] = 0.0f;
        vib_phase = trem_phase = 0.0f;
        lfo.init();
        for (int n = 0; n < 128; n++) down[n] = latched[n] = 0;
        for (int i = 0; i < kPadVoices; i++) { vnote[i] = 60; vgate[i] = false; vtrig[i] = 0; vstamp[i] = 0; vvel[i] = 0.8f; }
        stamp = ticks = last_tap = 0;
        rng = 0x7F4A7C15u;
        ev_head = ev_count = 0;
        for (int c = 0; c < 16; c++)
            for (int w = 0; w < 4; w++) unmapped_seen[c][w] = 0;
        preset = 0;
        load(kPdPresets[0]);
        recall_saved(0);  // before the first build request below
        psg.init();
        fader[PDF_VOL] = kPdVolumeInit;
        // power-on: the faders and the SOUND knobs jump, BUILD and FX pick up
        for (int id = 0; id < NUM_PV; id++) {
            picked[id] = id < PV_BUILD || id >= PV_ENV;
            anchor_phys[id] = -1;
            anchor_val[id] = val(id);
        }
        // the first build is requested at once (no rest to wait for)
        make_spec(seen);
        req = seen;
        seen_tick = 0;
        PadBus &b = pbus();
        b.spec = req;
        __asm__ volatile("" ::: "memory");
        b.spec_gen = b.spec_gen + 1;
        publish();
    }

    void midi(uint8_t s, uint8_t d1, uint8_t d2) {
        const uint8_t next = (uint8_t)((rtail + 1) % kPdRing);
        if (next == rhead) return;  // full: drop
        ring[rtail].s = s; ring[rtail].d1 = d1; ring[rtail].d2 = d2;
        __asm__ volatile("" ::: "memory");
        rtail = next;
    }

    // ---- keys (as dexed: a key sounding takes its voice back; releases
    // wait for HOLD and the pedal)
    void voice_on(int i, int n, float vel) {
        vnote[i] = (uint8_t)n; vgate[i] = true; vtrig[i]++; vstamp[i] = ++stamp; vvel[i] = vel;
    }
    void voice_off(int i) { if (vgate[i]) { vgate[i] = false; vstamp[i] = ++stamp; } }
    void key_on(int n, float vel) {
        down[n] = 1;
        if (hold) latched[n] = 1;
        for (int i = 0; i < kPadVoices; i++)
            if (vgate[i] && vnote[i] == n) { voice_on(i, n, vel); return; }
        int best = -1;
        for (int i = 0; i < kPadVoices; i++)
            if (!vgate[i] && (best < 0 || vstamp[i] < vstamp[best])) best = i;
        if (best < 0)
            for (int i = 0; i < kPadVoices; i++)
                if (best < 0 || vstamp[i] < vstamp[best]) best = i;
        voice_on(best, n, vel);
    }
    void release_free() {
        if (pedal) return;
        for (int i = 0; i < kPadVoices; i++)
            if (vgate[i] && !down[vnote[i]] && !latched[vnote[i]]) voice_off(i);
    }
    void key_off(int n) {
        if (!down[n]) return;
        down[n] = 0;
        release_free();
    }
    void set_hold(bool on) {
        hold = on;
        push_event(PDEV_HOLD, on);
        for (int n = 0; n < 128; n++) latched[n] = on ? down[n] : 0;
        if (!on) release_free();
    }
    void set_pedal(bool on) {
        pedal = on;
        if (!on) release_free();
    }
    void all_off() {
        for (int n = 0; n < 128; n++) down[n] = latched[n] = 0;
        pedal = false;
        for (int i = 0; i < kPadVoices; i++) voice_off(i);
    }

    // ---- controls
    uint32_t rnd() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng;
    }
    uint8_t rnd_in(int lo, int hi) { return (uint8_t)(lo + (int)(rnd() % (uint32_t)(hi - lo + 1))); }
    // DICE: a random profile and BUILD page, within ranges that stay pads;
    // the sound and FX pages, the envelopes and the volume stay.
    void dice() {
        rng ^= ticks * 2654435761u;
        if (rng == 0) rng = 1;
        profile = rnd_in(0, NUM_PADP - 1);
        uint8_t *b = knob[PDPAGE_BUILD];
        b[PDB_BW] = rnd_in(30, 115);
        b[PDB_BWSCALE] = rnd_in(30, 110);
        b[PDB_STRETCH] = (rnd() & 3) == 0 ? rnd_in(0, 60) : 0;
        b[PDB_BRIGHT] = rnd_in(30, 95);
        b[PDB_ODDEVEN] = rnd_in(10, 110);
        b[PDB_FORMANT] = rnd_in(20, 110);
        b[PDB_FDEPTH] = (rnd() & 1) ? rnd_in(0, 90) : 0;
        b[PDB_HARM] = rnd_in(70, 127);
        if (page == PDPAGE_BUILD) reanchor_knobs(PDPAGE_BUILD);
        push_event(PDEV_DICE, (uint8_t)profile, b[PDB_BW], b[PDB_HARM]);
    }
    void set_page(int p) {
        if (p == page) return;
        page = p;
        reanchor_knobs(p);
    }
    void on_knob(int p, int k, uint8_t v) {
        set_page(p);
        const int id = kPdPanelKnob[p][k];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(PDEV_PICKED, (uint8_t)p, (uint8_t)k, val(id));
        phys[k] = v;
        phys_known[k] = true;
        if (id == PV_FX + PDX_DTIME) delay_s = pd_delay_s(knob[PDPAGE_FX][PDX_DTIME]);
    }
    void on_fader(int f, uint8_t v) {
        const int id = kPdPanelFader[f];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(PDEV_PICKED, kPdPickedFader, (uint8_t)f, val(id));
        fphys[f] = v;
        fphys_known[f] = true;
    }
    // Click: two taps 0.05 .. 1.5 s apart set the delay time.
    void on_tap() {
        const uint32_t dt = ticks - last_tap;
        if (last_tap != 0 && dt >= (uint32_t)(0.05f * kControlRate) && dt <= (uint32_t)(1.5f * kControlRate))
            delay_s = (float)dt / kControlRate;
        last_tap = ticks == 0 ? 1 : ticks;
    }
    void on_button(int b) {
        switch (b) {
        case PDBT_FMODE: fmode = (fmode + 1) % 3; push_event(PDEV_TOGGLE, 'F', (uint8_t)fmode); break;
        case PDBT_TAKE: seed++; push_event(PDEV_TAKE, (uint8_t)seed); break;
        case PDBT_LFOWAVE: lfo_wave = (lfo_wave + 1) % kNumLfoWaves; push_event(PDEV_TOGGLE, 'L', (uint8_t)lfo_wave); break;
        case PDBT_GLIDE: glide = !glide; push_event(PDEV_TOGGLE, 'G', glide); break;
        case PDBT_KEYTRACK: keytrack = !keytrack; push_event(PDEV_TOGGLE, 'K', keytrack); break;
        case PDBT_VELOCITY: velocity = !velocity; push_event(PDEV_TOGGLE, 'V', velocity); break;
        case PDBT_DELAY: delay_on = !delay_on; push_event(PDEV_TOGGLE, 'D', delay_on); break;
        case PDBT_PRESET: apply_preset((preset + 1) % kNumPdPresets); break;
        default: break;  // 4 free
        }
    }
    void step_profile(int d) {
        profile = (profile + d + NUM_PADP) % NUM_PADP;
        push_event(PDEV_PROFILE, (uint8_t)profile);
    }
    // Pads, by position (Launchkey::pad_index): top row presets, bottom
    // row the performance pads (strike sets the amount, pressure follows).
    void on_pad(uint8_t note, uint8_t v, bool pressure) {
        const int i = Launchkey::pad_index(note);
        if (i < 0) return;
        if (i < 8) {
            if (!pressure && v > 0) preset_pad(i);
            return;
        }
        perf[i - 8] = unit(v);
    }

    void handle(uint8_t status, uint8_t d1, uint8_t d2) {
        const uint8_t type = status & 0xF0, ch = status & 0x0F;
        dirty = true;
        if (type == 0x90 && ch == 0) {
            if (d2 > 0) key_on(d1 & 127, unit(d2)); else key_off(d1 & 127);
        } else if (type == 0x80 && ch == 0) {
            key_off(d1 & 127);
        } else if (type == 0xB0 && ch == 0) {
            const int pc = pot_cc(d1);
            if (pc >= 0) on_knob(pc >> 3, pc & 7, d2);  // the pot mode is the page
            else if (d1 >= 71 && d1 <= 79) on_fader(d1 - 71, d2);
            else if (d1 >= 11 && d1 <= 19) on_button(d1 - 11);  // each press acts
            else if (d1 == 1) modwheel = unit(d2);
            else if (d1 == 64) set_pedal(d2 >= 64);
            else if (d1 == 123 || d1 == 120) all_off();
            else unmapped(ch, d1, d2);
        } else if (type == 0xE0 && ch == 0) {
            bend = clampf(((float)(((int)d2 << 7) | d1) - 8192.0f) / 8191.0f, -1.0f, 1.0f);
        } else if (type == 0x90 && ch == 9) {
            on_pad(d1, d2, false);  // velocity 0 = release
        } else if (type == 0x80 && ch == 9) {
            on_pad(d1, 0, false);
        } else if (type == 0xA0 && ch == 9) {
            on_pad(d1, d2, true);   // pad pressure
        } else if (type == 0xB0 && ch == 15 && psg.cc(d1, d2, ticks)) {
            // Device Select / Lock, press and release: armed for a preset pad
        } else if (type == 0xB0 && ch == 15 && d2 > 0) {
            switch (d1) {
            case 102: step_profile(-1); break;  // track <
            case 103: step_profile(+1); break;  // track >
            case 74: dice(); break;             // Capture MIDI
            case 76: on_tap(); break;           // Click
            case 77: apply_preset(0); push_event(PDEV_RESET, 0); break;  // Undo
            case 115: set_hold(!hold); break;   // Play
            case 104: case 105: case 106: case 107:
            case 75: case 116: case 117: case 118: break;  // free (106 + 107: the patch switch)
            default: unmapped(ch, d1, d2);
            }
        } else if (type == 0xB0 && ch != 15) {
            unmapped(ch, d1, d2);
        }
    }

    void make_spec(PadSpec &s) const {
        const uint8_t *b = knob[PDPAGE_BUILD];
        s.profile = (uint8_t)profile;
        s.bw = b[PDB_BW]; s.bwscale = b[PDB_BWSCALE]; s.stretch = b[PDB_STRETCH];
        s.bright = b[PDB_BRIGHT]; s.oddeven = b[PDB_ODDEVEN]; s.formant = b[PDB_FORMANT];
        s.fdepth = b[PDB_FDEPTH]; s.harmonics = b[PDB_HARM];
        s.pad_[0] = s.pad_[1] = s.pad_[2] = 0;
        s.seed = seed;
    }

    void tick() {
        ticks++;
        while (rhead != rtail) {
            const PdMidi m = ring[rhead];
            __asm__ volatile("" ::: "memory");
            rhead = (uint8_t)((rhead + 1) % kPdRing);
            handle(m.s, m.d1, m.d2);
        }
        // the build request: once the design has rested kPdDebounce
        PadSpec now;
        make_spec(now);
        if (!pad_spec_equal(now, seen)) { seen = now; seen_tick = ticks; }
        if (ticks - seen_tick >= kPdDebounce && !pad_spec_equal(seen, req)) {
            req = seen;
            PadBus &b = pbus();
            b.spec = req;
            __asm__ volatile("" ::: "memory");
            b.spec_gen = b.spec_gen + 1;
            push_event(PDEV_BUILD, (uint8_t)req.profile, req.bw, req.harmonics);
        }
        publish();
    }

    // What the controls set only changes on a message (or a preset): it is
    // recomputed then (dirty), not every tick; the LFO, vibrato and tremolo,
    // the notes and the effects every tick.
    void publish() {
        PadBus &b = pbus();
        PadParams &P = b.P;
        const uint8_t *s = knob[PDPAGE_SOUND], *x = knob[PDPAGE_FX];
        if (dirty) {
            dirty = false;
            P.amp_a = env_time(fader[PDF_AA]); P.amp_d = env_time(fader[PDF_AD]);
            P.amp_s = unit(fader[PDF_AS]);     P.amp_r = env_time(fader[PDF_AR]);
            P.f_a = env_time(fader[PDF_FA]);   P.f_d = env_time(fader[PDF_FD]);
            P.f_s = unit(fader[PDF_FS]);       P.f_r = env_time(fader[PDF_FR]);
            P.q = pd_q(s[PDK_RESO]);
            P.env_oct = pd_env_oct(s[PDK_ENV]);
            P.fmode = fmode;
            P.keytrack = keytrack;
            P.velocity = velocity;
            P.glide = glide;
            P.glide_t = pd_glide(x[PDX_GLIDE]);
            pad_coefs(P);
            P.width = unit(s[PDK_WIDTH]);
            b.hpf_hz = pd_lowcut(s[PDK_LOWCUT]);
            lfo_hz = pd_lfo_hz(s[PDK_LFORATE]);
            const float m = unit(fader[PDF_VOL]);
            bus().master = m * m;
        }
        const float *pf = perf;
        const float l = lfo.tick(lfo_hz, lfo_wave);
        const float depth = clampf(unit(s[PDK_LFOCUT]) + modwheel, 0.0f, 1.0f);
        vib_phase += kVibratoHz / kControlRate;
        if (vib_phase >= 1.0f) vib_phase -= 1.0f;
        trem_phase += 5.0f / kControlRate;
        if (trem_phase >= 1.0f) trem_phase -= 1.0f;
        P.cutoff_oct = pd_cut_oct(s[PDK_CUTOFF]) + 3.0f * depth * l + 4.0f * pf[PDPERF_SWEEP] - 4.0f * pf[PDPERF_DARK];
        P.pitch_mod = 2.0f * bend + unit(s[PDK_VIB]) * l - 12.0f * pf[PDPERF_DIVE]
                    + (pf[PDPERF_OCTAVE] > 0.0f ? 12.0f : 0.0f);
        if (pf[PDPERF_VIBRATO] > 0.0f) P.pitch_mod += 0.7f * pf[PDPERF_VIBRATO] * fast_sin(2.0f * kPi * vib_phase);
        float trem = 1.0f;
        if (pf[PDPERF_TREMOLO] > 0.0f) trem -= 0.5f * pf[PDPERF_TREMOLO] * (1.0f + fast_sin(2.0f * kPi * trem_phase));
        P.level = kPadLevel * trem;
        for (int i = 0; i < kPadVoices; i++) {
            b.note[i] = vnote[i];
            b.gate[i] = vgate[i];
            b.trig[i] = vtrig[i];
            b.vel[i] = vvel[i];
        }
        // the effects (fx_delay_st, fx_reverb read freak's bus)
        Bus &fx = bus();
        const float th = pf[PDPERF_THROW], sw = pf[PDPERF_SWELL];
        fx.delay_on = delay_on || th > 0.0f;
        fx.delay_t = delay_s;
        fx.delay_fb = clampf(0.95f * unit(x[PDX_DFB]) + 0.4f * th, 0.0f, 0.95f);
        fx.delay_mix = th > 0.0f ? clampf(unit(x[PDX_DMIX]) + 0.6f * th, 0.0f, 1.0f) : unit(x[PDX_DMIX]);
        fx.rev_amount = clampf(unit(x[PDX_REV]) + 0.7f * sw, 0.0f, 1.0f);
        fx.rev_time = clampf(unit(x[PDX_RTIME]) + 0.3f * sw, 0.0f, 1.0f);
        fx.rev_diff = unit(x[PDX_RDIFF]);
        fx.rev_lp = unit(x[PDX_RLP]);
    }
};
#pragma GCC pop_options

}  // namespace freak

#endif
