// dexed_ctl.h: maps a Launchkey 49 MK3 (standalone mode) onto the dexed
// patch, a DX7 voice player (msfa, the engine of Dexed: lib/msfa.h), keeping
// the common ground (lib/launchkey_ctl.h) wherever a function carries over.
// This file is the single source of truth for docs/dexed_cheatsheet.tex.
//
// A DX7 voice has no filter and no single envelope: six operators, each with
// its own four-rate / four-level envelope, in one of 32 algorithms. So the
// controls edit the preset's voice data (dx_edit below), and the voices play
// the edited voice; held notes follow the edits, except the algorithm and
// FEEDBACK, which act from the next note (a new routing or feedback step on a
// sounding note is a click), and a voice chosen leaves the notes sounding
// with the voice they started with (lib/dexed_voices.h):
//   Faders (the played controls, the common ground since 2026-12-18): 1 LFO
//     RATE (the voice's LFO speed), 2 LFO DEPTH (its pitch modulation
//     depth; vibrato needs the voice's PMS > 0), 3 CUTOFF and 4 RESONANCE
//     of a low-pass on the output (fully open and 0 = bypassed, the preset
//     as Dexed plays it), 5 BRIGHTNESS (every modulator's output level,
//     +-24 steps around the preset), 6 FEEDBACK (0..7), 7 DETUNE (scales
//     every operator's detune, 0 = none, centre = preset, top = double),
//     8 VELOCITY (scales every operator's velocity sensitivity, centre =
//     preset), 9 volume.
//   SOUND knobs (pot mode 1): 1-4 the carriers' envelope (ATTACK = rate 1,
//     DECAY = rates 2 and 3, SUSTAIN = level 3, RELEASE = rate 4); 5-8 the
//     same for the modulators; centre = the preset, up = longer (rates) or
//     more (level), +-40 steps.
//   FX (pot modes 2 and 3; no MOD page): GLIDE (portamento time), DELAY
//     TIME, FB, MIX, REVERB, REVERB TIME, DIFFUSION, LOWPASS. Global: a
//     preset change keeps them.
//   The values keep their storage (DxEdits: knob[] = DXK_*, fader[] =
//     DXF_*, as before 2026-12-18): kDxPanelKnob / kDxPanelFader say which
//     physical control moves which value, and pickup follows the value.
//   Fader buttons (each press acts): 1 LFO WAVE (the DX7's six), 3 ENGINE
//     (Modern / Mark I, for new notes), 5 GLIDE,
//     7 VELOCITY (off = every key at velocity 100), 8 DELAY, 9 (Arm/Select)
//     next voice, through every voice the patch has.
//   Track < >: algorithm (1..32). Capture MIDI: dice (algorithm, feedback,
//     brightness, detune). Click: tap tempo for the delay. Undo: preset 1.
//     Play: HOLD. Sustain pedal (CC 64). Pitch bend +-2 semitones. Mod wheel:
//     vibrato (the voice's LFO pitch modulation, as on a DX7).
//   Voices (lib/dexed_library.h): the 8 built-in presets, then 32 per
//     cartridge on the SD card (1 e-pianos, 2 Rhodes, 3 Prophets, 4 FM
//     basses), in groups of 8. Top pads: voice 1-8 of the current group;
//     the buttons right of the pads: previous / next group; bottom
//     pads 5-8: the first voice of cartridge 1-4.
//   Pads (Drum mode): top row voices; bottom row SUSTAIN (while held),
//     VIBRATO (pressure), THROW (delay), SWELL (reverb), then the four
//     cartridges. (The PATCH pad mode's bottom row loads patches 9-16.)
//
// Keys: six voices (kDxVoices), allocated here (the voices object follows the bus):
// the quietest voice, a released one first (dxlevel(); ties: the oldest); a key
// already sounding takes its own voice back. A voice taken while still audible
// fades out first (2 ms), then the new note starts (lib/dexed_voices.h). Releases wait for the sustain pedal,
// HOLD and the SUSTAIN pad.
//
// Results go on two buses: freak's Bus (delay, reverb, volume: so fx_delay
// and fx_reverb work unchanged) and the DexedBus.
// Header-only, C++11, no allocation; every type is a POD.
#ifndef DEXED_CTL_H
#define DEXED_CTL_H

#include <stdint.h>
#include <string.h>

#include "launchkey_ctl.h"
#include "dexed_presets.h"
#include "dexed_library.h"

namespace freak {

// Six voices. Measured on the board (2026-12-02, patches/bench_dexed): the
// patch idles at 33 % DSP (Elements reverb 21 %, the rest 12 %) and each
// sounding voice adds about 7.8 %; eight held voices with the delay on
// reached 95.5 %, too near the limit where the firmware mutes.
const int kDxVoices = 6;

// Which operators are carriers, per algorithm: bit op set (op 0 = OP6, as
// the voice data and msfa's FmCore::algorithms; printed from
// FmCore::isCarrier, and tests/test_dexed.cpp checks every entry). E.g.
// algorithm 1: OP1 and OP3 = ops 5 and 3 = 0x28.
static const uint8_t kDxCarriers[32] = {
    0x28, 0x28, 0x24, 0x24, 0x2A, 0x2A, 0x2C, 0x2C, 0x2C, 0x26, 0x26, 0x2E, 0x2E, 0x2A, 0x2A, 0x38,
    0x38, 0x38, 0x26, 0x36, 0x36, 0x2E, 0x36, 0x3E, 0x3E, 0x36, 0x36, 0x29, 0x3A, 0x39, 0x3E, 0x3F,
};

// What the voices object reads besides freak's Bus.
struct DexedBus {
    uint8_t voice[156];            // the edited voice (unpacked)
    uint32_t version;              // bumps whenever voice changes
    uint32_t program;              // bumps when another voice is chosen (not at an edit):
                                   // the notes then sounding keep the voice they started with
    uint8_t vnote[kDxVoices];      // per voice: the key (before the voice's transpose)
    uint8_t vvel[kDxVoices];
    bool vgate[kDxVoices];
    uint32_t vtrig[kDxVoices];     // bumps at each key on of that voice
    int pitch_cc;                  // 0..16383, 8192 = centre
    uint8_t modwheel;              // 0..127: wheel + VIBRATO pad
    bool porta_on;
    uint8_t porta_time;            // 0..127
    bool filter_on;                // false = bypassed
    float cutoff_hz, q;
    uint8_t engine;                // DX_ENGINE_*: the engine new notes start on
};

static DexedBus g_dxbus;  // one per patch, as freak's g_bus
inline DexedBus &dxbus() { return g_dxbus; }

// Each voice's level in its last block, written by the voices
// (lib/dexed_voices.h) and read by the allocator (DexedCtl::key_on): a bound
// of max |sample| in Q24 (1 << 24 = a voice at full scale) within a factor
// of 2 (the OR of the magnitudes), 0 = silent or not playing.
static uint32_t g_dxlevel[kDxVoices];
inline uint32_t *dxlevel() { return g_dxlevel; }

// The edits the controls make to a preset's voice. 64 = the preset as is,
// for the relative ones.
enum { DXK_LFORATE, DXK_LFODEPTH, DXK_BRIGHT, DXK_FEEDBACK, DXK_DETUNE, DXK_VELOCITY, DXK_CUTOFF, DXK_RESO };
enum { DXF_CA, DXF_CD, DXF_CS, DXF_CR, DXF_MA, DXF_MD, DXF_MS, DXF_MR };
enum { DXPAGE_SOUND, DXPAGE_FX, NUM_DXPAGES };
// Fader buttons 1..9 = DXB_* + 1: LFO WAVE under LFO RATE, ENGINE under
// CUTOFF (swapped 2026-12-18, Nuno: "move LFO WAVE to button 1").
enum { DXB_LFOWAVE = 0, DXB_ENGINE = 2, DXB_GLIDE = 4, DXB_VELOCITY = 6, DXB_DELAY = 7, DXB_PRESET = 8 };
// The voices' engines (lib/dexed_voices.h): msfa's "Modern" and Dexed's Mark I.
enum { DX_ENGINE_MODERN, DX_ENGINE_MKI, NUM_DX_ENGINES };
static const char *const kDxEngineNames[NUM_DX_ENGINES] = {"Modern", "Mark I"};
const uint8_t kDxDefaultEngine = DX_ENGINE_MODERN;  // Nuno, 2026-12-05 (Dexed's own default is Mark I)
enum { DXPERF_SUSTAIN, DXPERF_VIBRATO, DXPERF_THROW, DXPERF_SWELL, NUM_DXPERF };
// Log events beyond freak's EV_* (same Event queue)
enum { EV_DX_ALG = 16, EV_DX_HOLD = 17, EV_DX_TOGGLE = 18, EV_DX_NOCART = 19, EV_DX_ENGINE = 20 };

static const char *const kDxLfoWaves[6] = {"triangle", "saw down", "saw up", "square", "sine", "sample & hold"};
static const char *const kDxPresetNames[kNumDexedPresets] = {
    "E.PIANO 1", "E.PIANO 2", "E.PIANO 3", "RHODES---", "RHODES  8", "F.RHODES 2", "PROPHET-1", "PROPHET-1",
};
// FX page power-on values: glide, delay time, fb, mix, reverb, time, diffusion, lowpass
static const uint8_t kDxFxInit[8] = {20, 70, 40, 30, 40, 64, 64, 80};

// The panel (2026-12-18, the common ground): value ids, one per stored value,
// and which physical control moves which. DV_SOUND + DXK_* = ed.knob[],
// DV_FX + K_* = fx[], DV_ENV + DXF_* = ed.fader[], DV_MASTER = master.
// Each id is moved by exactly one control (tests/test_dexed.cpp).
enum { DV_SOUND = 0, DV_FX = 8, DV_ENV = 16, DV_MASTER = 24, NUM_DV = 25 };
static const uint8_t kDxPanelKnob[NUM_DXPAGES][8] = {
    {DV_ENV + DXF_CA, DV_ENV + DXF_CD, DV_ENV + DXF_CS, DV_ENV + DXF_CR,     // SOUND: carriers' A D S R,
     DV_ENV + DXF_MA, DV_ENV + DXF_MD, DV_ENV + DXF_MS, DV_ENV + DXF_MR},    // then the modulators'
    {DV_FX + 0, DV_FX + 1, DV_FX + 2, DV_FX + 3, DV_FX + 4, DV_FX + 5, DV_FX + 6, DV_FX + 7},
};
static const uint8_t kDxPanelFader[9] = {
    DV_SOUND + DXK_LFORATE, DV_SOUND + DXK_LFODEPTH, DV_SOUND + DXK_CUTOFF, DV_SOUND + DXK_RESO,
    DV_SOUND + DXK_BRIGHT, DV_SOUND + DXK_FEEDBACK, DV_SOUND + DXK_DETUNE, DV_SOUND + DXK_VELOCITY,
    DV_MASTER,
};

// 0..99 <-> 0..127, exact round trip for every DX7 value (tests/test_dexed.cpp).
inline int dx_from99(int v) { return (v * 127 + 49) / 99; }
inline int dx_to99(int v) { return (v * 99 + 63) / 127; }
inline int dx_clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
// A relative control: (v - 64) scaled to +-range, truncated toward zero
// (v = 64 is exactly 0; 127 -> +range, 0 -> -range).
inline int dx_rel(int v, int range) {
    const int d = v - 64;
    return d >= 0 ? d * range / 63 : -((-d) * range / 64);
}
// A scale control: x * v / 64, rounded to nearest (v = 64 is exactly x).
inline int dx_scale(int x, int v) {
    const int p = x * v;
    return p >= 0 ? (p + 32) / 64 : -((-p + 32) / 64);
}

struct DxEdits {
    uint8_t knob[8];     // SOUND page, DXK_*
    uint8_t fader[8];    // DXF_*
    uint8_t algorithm;   // 0..31
    uint8_t lfo_wave;    // 0..5
};

// The preset's controls: knobs and faders that leave the voice as it is.
inline void dx_neutral(const uint8_t *u, DxEdits &e) {
    e.knob[DXK_LFORATE] = (uint8_t)dx_from99(u[137]);
    e.knob[DXK_LFODEPTH] = (uint8_t)dx_from99(u[139]);
    e.knob[DXK_BRIGHT] = 64;
    e.knob[DXK_FEEDBACK] = (uint8_t)(u[135] * 16 + 8);
    e.knob[DXK_DETUNE] = 64;
    e.knob[DXK_VELOCITY] = 64;
    e.knob[DXK_CUTOFF] = 127;
    e.knob[DXK_RESO] = 0;
    for (int f = 0; f < 8; f++) e.fader[f] = 64;
    e.algorithm = u[134];
    e.lfo_wave = u[142];
}

// The edited voice: out = the preset u with the edits e. With dx_neutral's
// edits out == u (tests/test_dexed.cpp, every preset).
inline void dx_edit(const uint8_t *u, const DxEdits &e, uint8_t *out) {
    memcpy(out, u, 156);
    out[134] = (uint8_t)(e.algorithm & 31);
    out[135] = (uint8_t)(e.knob[DXK_FEEDBACK] >> 4);
    out[137] = (uint8_t)dx_to99(e.knob[DXK_LFORATE]);
    out[139] = (uint8_t)dx_to99(e.knob[DXK_LFODEPTH]);
    out[142] = (uint8_t)(e.lfo_wave % 6);
    const uint8_t car = kDxCarriers[out[134]];
    const int bright = dx_rel(e.knob[DXK_BRIGHT], 24);
    for (int op = 0; op < 6; op++) {
        uint8_t *o = out + op * 21;
        const bool c = (car >> op) & 1;
        const uint8_t *f = e.fader + (c ? DXF_CA : DXF_MA);
        // envelope: up = longer, i.e. a lower rate; level 3 up = more sustain
        o[0] = (uint8_t)dx_clampi(o[0] - dx_rel(f[0], 40), 0, 99);
        o[1] = (uint8_t)dx_clampi(o[1] - dx_rel(f[1], 40), 0, 99);
        o[2] = (uint8_t)dx_clampi(o[2] - dx_rel(f[1], 40), 0, 99);
        o[3] = (uint8_t)dx_clampi(o[3] - dx_rel(f[3], 40), 0, 99);
        o[6] = (uint8_t)dx_clampi(o[6] + dx_rel(f[2], 40), 0, 99);
        if (!c) o[16] = (uint8_t)dx_clampi(o[16] + bright, 0, 99);
        o[20] = (uint8_t)dx_clampi(7 + dx_scale(o[20] - 7, e.knob[DXK_DETUNE]), 0, 14);
        o[15] = (uint8_t)dx_clampi(dx_scale(o[15], e.knob[DXK_VELOCITY]), 0, 7);
    }
}

// Compiled for size, as the other controllers: runs once per block and on
// MIDI events.
#pragma GCC push_options
#pragma GCC optimize("Os")
struct DexedCtl {
    uint8_t preset_voice[156];   // the current preset, unpacked
    DxEdits ed;
    uint8_t fx[8];               // FX page
    // pickup (Launchkey::follow), per value id (DV_*); where each physical
    // knob and fader last was
    bool picked[NUM_DV];
    int16_t anchor_phys[NUM_DV];
    uint8_t anchor_val[NUM_DV];
    uint8_t phys[8];
    bool phys_known[8];
    uint8_t master;
    uint8_t fphys[NUM_FADERS];
    bool fphys_known[NUM_FADERS];
    int page, preset;
    bool glide, velocity, delay_on, hold, pedal;
    uint8_t engine;              // DX_ENGINE_*, fader button 3
    int pitch_cc;
    uint8_t wheel;
    float delay_s;               // from DELAY TIME, or tap tempo
    uint32_t ticks, last_tap, rng;
    float perf[NUM_DXPERF];
    // keys and voices
    uint8_t down[128], latched[128];
    uint8_t vnote[kDxVoices], vvel[kDxVoices];
    bool vgate[kDxVoices], vsus[kDxVoices];
    uint32_t vtrig[kDxVoices], vstamp[kDxVoices], stamp;
    bool dirty;                  // the voice needs dx_edit again
    uint32_t version;
    uint32_t program;            // +1 at each voice chosen (load): DexedBus::program
    Event events[kEventQueue];
    uint8_t ev_head, ev_count;
    uint32_t unmapped_seen[16][4];

    void push_event(uint8_t type, uint8_t a, uint8_t b, uint8_t c) {
        if (ev_count == kEventQueue) return;
        Event &e = events[(ev_head + ev_count) % kEventQueue];
        e.type = type; e.a = a; e.b = b; e.c = c;
        ev_count++;
    }
    bool pop_event(Event &e) {
        if (ev_count == 0) return false;
        e = events[ev_head];
        ev_head = (uint8_t)((ev_head + 1) % kEventQueue);
        ev_count--;
        return true;
    }
    void unmapped(uint8_t ch, uint8_t num, uint8_t v) {
        uint32_t &w = unmapped_seen[ch][num >> 5];
        const uint32_t bit = 1u << (num & 31);
        if (w & bit) return;
        w |= bit;
        push_event(EV_UNMAPPED, (uint8_t)(ch + 1), num, v);
    }

    static float delay_time(uint8_t v) { return 0.01f * fast_exp2(7.22881869f * unit(v)); }  // 10 ms .. 1.5 s

    void load(int i) {
        preset = i;
        program++;
        dx7_unpack(dx_voice_packed(dxlib(), i), preset_voice);
        dx_neutral(preset_voice, ed);
        dirty = true;
    }

    void init() {
        program = 0;
        for (int k = 0; k < 8; k++) { phys[k] = 0; phys_known[k] = false; fx[k] = kDxFxInit[k]; }
        for (int f = 0; f < NUM_FADERS; f++) { fphys[f] = 0; fphys_known[f] = false; }
        master = kFaderInit[F_MASTER];
        load(0);
        // power-on: the SOUND page and the faders jump, the FX page picks up
        for (int id = 0; id < NUM_DV; id++) {
            picked[id] = id < DV_FX || id >= DV_ENV;
            anchor_phys[id] = -1;
            anchor_val[id] = val(id);
        }
        page = DXPAGE_SOUND;
        glide = false; velocity = true; delay_on = false; hold = false; pedal = false;
        engine = kDxDefaultEngine;
        pitch_cc = 8192; wheel = 0;
        delay_s = delay_time(fx[K_DTIME]);
        ticks = 0; last_tap = 0; rng = 0x3C6EF372u;
        for (int i = 0; i < NUM_DXPERF; i++) perf[i] = 0.0f;
        for (int n = 0; n < 128; n++) down[n] = latched[n] = 0;
        for (int i = 0; i < kDxVoices; i++) {
            vnote[i] = 60; vvel[i] = 100; vgate[i] = false; vsus[i] = false; vtrig[i] = 0; vstamp[i] = 0;
        }
        stamp = 0;
        for (int i = 0; i < kDxVoices; i++) dxlevel()[i] = 0;
        version = 0;
        ev_head = ev_count = 0;
        for (int c = 0; c < 16; c++)
            for (int w = 0; w < 4; w++) unmapped_seen[c][w] = 0;
        publish_voice();
    }

    // Pickup per value (as quartet): a value set by a preset or the dice is
    // anchored where its control physically is.
    uint8_t &val(int id) {
        return id < DV_FX ? ed.knob[id] : id < DV_ENV ? fx[id - DV_FX] : id < DV_MASTER ? ed.fader[id - DV_ENV] : master;
    }
    void anchor(int id, bool known, uint8_t pos) {
        const int d = (int)pos - (int)val(id);
        picked[id] = known && d >= -2 && d <= 2;
        anchor_phys[id] = known ? pos : -1;
        anchor_val[id] = val(id);
    }
    void reanchor_knobs(int g) {
        for (int k = 0; k < 8; k++) anchor(kDxPanelKnob[g][k], phys_known[k], phys[k]);
    }
    void reanchor_faders() {  // faders 1-8: not the volume, which a preset keeps
        for (int f = 0; f < 8; f++) anchor(kDxPanelFader[f], fphys_known[f], fphys[f]);
    }

    // Voice i of the library (0..dx_num_voices - 1; others are ignored).
    void apply_preset(int i) {
        if (i < 0 || i >= dx_num_voices(dxlib())) return;
        load(i);
        if (page == DXPAGE_SOUND) reanchor_knobs(page);
        else
            for (int k = 0; k < 8; k++) { picked[kDxPanelKnob[DXPAGE_SOUND][k]] = false; anchor_phys[kDxPanelKnob[DXPAGE_SOUND][k]] = -1; }
        reanchor_faders();
        push_event(EV_PRESET, (uint8_t)(i & 255), (uint8_t)(i >> 8), 0);
    }
    void reset_sound() {
        apply_preset(0);
        push_event(EV_RESET, 0, 0, 0);
    }
    // Arm/Select: the next voice, through all of them.
    void next_preset() { apply_preset((preset + 1) % dx_num_voices(dxlib())); }
    // The voice on pad p (0..7) of the current group.
    void pad_voice(int p) { apply_preset((preset & ~7) + p); }
    // The buttons right of the pads: the same pad in the previous / next group.
    void step_group(int dir) {
        const int n = dx_num_voices(dxlib());
        apply_preset(((preset + 8 * dir) % n + n) % n);
    }
    // Bottom pads 5-8: the first voice of cartridge c.
    void cart_voice(int c) {
        const int i = dx_cart_first(dxlib(), c);
        if (i >= 0) apply_preset(i);
        else push_event(EV_DX_NOCART, (uint8_t)c, 0, 0);
    }

    uint32_t rnd() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng;
    }
    int rnd_in(int lo, int hi) { return lo + (int)(rnd() % (uint32_t)(hi - lo + 1)); }

    // Dice: a random algorithm, feedback, brightness and detune on the current
    // preset. Undo gets preset 1 back.
    void dice() {
        rng ^= ticks * 2654435761u;
        if (rng == 0) rng = 1;
        ed.algorithm = (uint8_t)rnd_in(0, 31);
        ed.knob[DXK_FEEDBACK] = (uint8_t)rnd_in(0, 127);
        ed.knob[DXK_BRIGHT] = (uint8_t)rnd_in(40, 100);
        ed.knob[DXK_DETUNE] = (uint8_t)rnd_in(32, 110);
        dirty = true;
        reanchor_faders();  // FEEDBACK, BRIGHT, DETUNE are on faders 5-7
        push_event(EV_DICE, ed.algorithm, 0, 0);
    }

    // A value moved by its control: the voice or the delay time follows.
    void moved(int id) {
        if (id < DV_FX || (id >= DV_ENV && id < DV_MASTER)) dirty = true;
        else if (id == DV_FX + K_DTIME) delay_s = delay_time(fx[K_DTIME]);
    }
    void on_knob(int k, uint8_t v) {
        const int g = page, id = kDxPanelKnob[g][k];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(EV_PICKED, (uint8_t)g, (uint8_t)k, val(id));
        phys[k] = v;
        phys_known[k] = true;
        moved(id);
    }
    // Knob CC from pot mode p (pot_cc): mode 1 SOUND, modes 2 and 3 FX.
    void on_pot(int pc, uint8_t v, uint8_t cc) {
        const int g = (pc >> 3) == POT_SOUND ? DXPAGE_SOUND : DXPAGE_FX;
        if (g != page) {
            push_event(EV_PAGE, (uint8_t)g, cc, 0);
            page = g;
            reanchor_knobs(g);
        }
        on_knob(pc & 7, v);
    }
    void on_fader(int f, uint8_t v) {
        const int id = kDxPanelFader[f];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(EV_PICKED, kPickedFader, (uint8_t)f, val(id));
        fphys[f] = v;
        fphys_known[f] = true;
        moved(id);
    }
    void on_tap() {
        const uint32_t dt = ticks - last_tap;
        if (last_tap != 0 && dt >= (uint32_t)(0.05f * kControlRate) && dt <= (uint32_t)(1.5f * kControlRate))
            delay_s = (float)dt / kControlRate;
        last_tap = ticks == 0 ? 1 : ticks;
    }
    void on_button(int b) {
        switch (b) {
        case DXB_ENGINE: engine = (uint8_t)((engine + 1) % NUM_DX_ENGINES);
            push_event(EV_DX_ENGINE, engine, 0, 0); break;
        case DXB_LFOWAVE: ed.lfo_wave = (uint8_t)((ed.lfo_wave + 1) % 6); dirty = true;
            push_event(EV_DX_TOGGLE, 'W', ed.lfo_wave, 0); break;
        case DXB_GLIDE: glide = !glide; push_event(EV_DX_TOGGLE, 'G', glide, 0); break;
        case DXB_VELOCITY: velocity = !velocity; push_event(EV_DX_TOGGLE, 'V', velocity, 0); break;
        case DXB_DELAY: delay_on = !delay_on; push_event(EV_DX_TOGGLE, 'D', delay_on, 0); break;
        case DXB_PRESET: next_preset(); break;
        }
    }
    void step_algorithm(int dir) {
        ed.algorithm = (uint8_t)((ed.algorithm + dir + 32) % 32);
        dirty = true;
        push_event(EV_DX_ALG, ed.algorithm, 0, 0);
    }

    // ---- keys
    bool sustaining() const { return pedal || perf[DXPERF_SUSTAIN] > 0.0f; }
    void voice_on(int i, int n, int vel) {
        vnote[i] = (uint8_t)n; vvel[i] = (uint8_t)vel; vgate[i] = true; vsus[i] = false;
        vtrig[i]++; vstamp[i] = ++stamp;
    }
    void voice_off(int i) { if (vgate[i]) { vgate[i] = false; vsus[i] = false; vstamp[i] = ++stamp; } }
    void key_on(int n, int vel) {
        down[n] = 1;
        if (hold) latched[n] = 1;
        const int v = velocity ? vel : 100;
        for (int i = 0; i < kDxVoices; i++)
            if (vgate[i] && vnote[i] == n) { voice_on(i, n, v); return; }
        // the quietest voice: a released one if any, the lowest level (the
        // voices' last block), then the one released or struck longest ago
        const uint32_t *lev = dxlevel();
        int best = -1;
        for (int i = 0; i < kDxVoices; i++)
            if (!vgate[i] && (best < 0 || lev[i] < lev[best] || (lev[i] == lev[best] && vstamp[i] < vstamp[best]))) best = i;
        if (best < 0)
            for (int i = 0; i < kDxVoices; i++)
                if (best < 0 || lev[i] < lev[best] || (lev[i] == lev[best] && vstamp[i] < vstamp[best])) best = i;
        voice_on(best, n, v);
    }
    // Release the voices whose key is up, unless held by HOLD or sustained.
    void release_free() {
        for (int i = 0; i < kDxVoices; i++) {
            if (!vgate[i]) continue;
            const int n = vnote[i];
            if (down[n] || latched[n]) continue;
            if (sustaining()) vsus[i] = true;
            else voice_off(i);
        }
    }
    void key_off(int n) {
        if (!down[n]) return;
        down[n] = 0;
        release_free();
    }
    void set_hold(bool on) {
        hold = on;
        push_event(EV_DX_HOLD, on, 0, 0);
        for (int n = 0; n < 128; n++) latched[n] = on ? down[n] : 0;
        if (!on) release_free();
    }
    void set_pedal(bool on) {
        pedal = on;
        if (!on) release_free();
    }

    static int pad_index(uint8_t note) { return Launchkey::pad_index(note); }
    void on_pad(uint8_t note, uint8_t v, bool pressure) {
        const int i = pad_index(note);
        if (i < 0) return;
        if (i < 8) {
            if (!pressure && v > 0) pad_voice(i);
            return;
        }
        const int p = i - 8;
        if (p >= NUM_DXPERF) {  // pads 5-8: the cartridges
            if (!pressure && v > 0) cart_voice(p - NUM_DXPERF);
            return;
        }
        const bool was = perf[DXPERF_SUSTAIN] > 0.0f;
        perf[p] = unit(v);
        if (p == DXPERF_SUSTAIN && was && v == 0) release_free();
    }

    // Raw MIDI from the Launchkey's MIDI port.
    void midi(uint8_t status, uint8_t d1, uint8_t d2) {
        const uint8_t type = status & 0xF0, ch = status & 0x0F;
        if (type == 0x90 && ch == 0) {
            if (d2 > 0) key_on(d1, d2); else key_off(d1);
        } else if (type == 0x80 && ch == 0) {
            key_off(d1);
        } else if (type == 0xB0 && ch == 0) {
            const int pc = pot_cc(d1);
            if (pc >= 0) on_pot(pc, d2, d1);
            else if (d1 >= 71 && d1 <= 79) on_fader(d1 - 71, d2);
            else if (d1 >= 11 && d1 <= 19) on_button(d1 - 11);  // each press acts
            else if (d1 == 1) wheel = d2;
            else if (d1 == 64) set_pedal(d2 >= 64);
            else unmapped(ch, d1, d2);
        } else if (type == 0xB0 && ch != 15) {
            unmapped(ch, d1, d2);
        } else if (type == 0xE0 && ch == 0) {
            pitch_cc = (int)d2 << 7 | d1;
        } else if (type == 0x90 && ch == 9) {
            on_pad(d1, d2, false);
        } else if (type == 0x80 && ch == 9) {
            on_pad(d1, 0, false);
        } else if (type == 0xA0 && ch == 9) {
            on_pad(d1, d2, true);
        } else if (type == 0xB0 && ch == 15 && d2 > 0) {
            switch (d1) {
            case 102: step_algorithm(-1); break;  // track <
            case 103: step_algorithm(+1); break;  // track >
            case 115: set_hold(!hold); break;     // Play
            case 74: dice(); break;               // Capture MIDI
            case 76: on_tap(); break;             // Click
            case 77: reset_sound(); break;        // Undo
            case 104: step_group(-1); break;      // button right of the pads, upper
            case 105: step_group(+1); break;      // button right of the pads, lower
            case 51: case 52: case 106: case 107:  // free (106 + 107: the patch switch)
            case 75: case 116: case 117: case 118: break;
            default: unmapped(ch, d1, d2);
            }
        }
    }

    // The edited voice onto the bus (only when it changed).
    void publish_voice() {
        DexedBus &x = dxbus();
        uint8_t v[156];
        dx_edit(preset_voice, ed, v);
        if (version == 0 || memcmp(v, x.voice, 156) != 0) {
            memcpy(x.voice, v, 156);
            x.version = ++version;
        }
        x.program = program;
        dirty = false;
    }

    // Once per control tick: publish to both buses.
    void tick() {
        ticks++;
        if (dirty) publish_voice();
        DexedBus &x = dxbus();
        for (int i = 0; i < kDxVoices; i++) {
            x.vnote[i] = vnote[i]; x.vvel[i] = vvel[i]; x.vgate[i] = vgate[i]; x.vtrig[i] = vtrig[i];
        }
        x.pitch_cc = pitch_cc;
        x.modwheel = (uint8_t)dx_clampi(wheel + (int)(127.0f * perf[DXPERF_VIBRATO]), 0, 127);
        x.porta_on = glide;
        x.porta_time = fx[K_GLIDE];
        const uint8_t *s = ed.knob;
        x.filter_on = !(s[DXK_CUTOFF] == 127 && s[DXK_RESO] == 0);
        x.cutoff_hz = 20.0f * fast_exp2(10.0f * unit(s[DXK_CUTOFF]));
        x.q = 0.5f * fast_exp2(5.32192809f * unit(s[DXK_RESO]));  // 0.5 .. 20
        x.engine = engine;

        Bus &b = bus();
        const float th = perf[DXPERF_THROW];
        b.delay_on = delay_on || th > 0.0f;
        b.delay_t = delay_s;
        b.delay_fb = clampf(0.95f * unit(fx[K_DFB]) + 0.4f * th, 0.0f, 0.95f);
        b.delay_mix = th > 0.0f ? clampf(unit(fx[K_DMIX]) + 0.6f * th, 0.0f, 1.0f) : unit(fx[K_DMIX]);
        const float sw = perf[DXPERF_SWELL];
        b.rev_amount = clampf(unit(fx[K_RAMOUNT]) + 0.7f * sw, 0.0f, 1.0f);
        b.rev_time = clampf(unit(fx[K_RTIME]) + 0.3f * sw, 0.0f, 1.0f);
        b.rev_diff = unit(fx[K_RDIFF]);
        b.rev_lp = unit(fx[K_RLP]);
        const float m = unit(master);
        b.master = m * m;
    }
};
#pragma GCC pop_options

}  // namespace freak

#endif
