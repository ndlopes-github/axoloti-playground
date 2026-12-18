// raw_ctl.h: maps a Launchkey 49 MK3 (standalone mode) onto the raw
// monosynth (raw_voice.h). This file is the single source of truth for
// docs/raw_cheatsheet.tex.
//
// Keys: mono, last-note priority; a key released returns to the one still
// held before it (without a retrigger). LEGATO (fader button 5): keys
// played over a held key do not retrigger the envelopes either. HOLD (Play)
// keeps the last note sounding after the keys are up.
// The sustain pedal (ch 1 CC 64, down at 64 and above) does the same while
// it is down (2026-12-16, Nuno: the pedal in every patch).
// The panel (2026-12-18, the common ground of lib/launchkey_ctl.h: what is
// played on the faders, what is set and left on the knobs; kRawPanelKnob,
// kRawPanelFader):
// Faders 1-8: MG RATE, LPF<MG, LPF CUTOFF, LPF PEAK, VCO2 PITCH, HPF
// CUTOFF, HPF PEAK, INPUT (the audio input into the mixer, so through both
// filters and the VCA: the keys gate it, as the MS-20's external signal
// processor feeds its filters; not part of a preset); fader 9: volume.
// Knobs, three pages, the pot modes (as in every patch):
//   SOUND (pot mode 1):
//     EG2 ATTACK, DECAY, SUSTAIN, RELEASE (the VCA), EG2 HOLD, EG1 ATTACK, EG1 RELEASE, VCO2 LEVEL
//   MOD (pot mode 2):
//     MG SHAPE, PITCH<MG, VCO1 LEVEL, PW, HPF<MG, HPF<EG2, PITCH<EG1, LPF<EG2
//   FX (pot mode 3):
//     GLIDE, DELAY TIME, DELAY FB, DELAY MIX, REVERB, REVERB TIME, DRIVE, NOISE
// (EG1 has no delay control since INPUT took a fader: it stays at 0.)
// Fader buttons (each press acts): 1 MG S&H (under MG RATE), 2 VCO2 wave,
// 3 VCO1 scale, 4 VCO2 scale, 5 LEGATO, 6 KEY TRACK, 7 VELOCITY, 8 DELAY,
// 9 next preset (MG S&H and VCO1 scale swapped 2026-12-18: the LFO's wave
// on button 1, under its rate).
// Track < >: VCO1 wave. Capture MIDI: dice; Click: tap tempo (MG); Undo:
// reset; Play: HOLD. Mod wheel: vibrato (MG on pitch, up to 1 semitone);
// pitch bend +-2 semitones.
// Pads: top = presets 0-7; bottom = SCREAM, OPEN, DIVE, VIBRATO, OCTAVE,
// S&H, THROW, DRIVE (while held, by pressure). The PATCH pad mode's rows
// load patches (lib/patch_switch.h).
//
// Results go on two buses: the RawBus (the voice) and freak's Bus (delay,
// reverb, volume: fx_delay_st and fx_reverb work unchanged).
// Header-only, C++11, no allocation; every type is a POD.
#ifndef RAW_CTL_H
#define RAW_CTL_H

#include <stdint.h>

#include "launchkey_ctl.h"
#include "raw_voice.h"

namespace freak {

enum { RPAGE_SOUND, RPAGE_MOD, RPAGE_FX, NUM_RPAGES };
// The common ground (lib/launchkey_ctl.h): faders 1-2 the MG (LFO) rate
// and its depth on the low-pass, 3-4 the low-pass cutoff and peak, 8
// INPUT; SOUND knobs 1-4 the ADSR that drives the VCA (EG2); FX knobs 1-6
// glide, delay, reverb as in freak; buttons 1 LFO wave (MG S&H, under
// MG RATE), 5 legato, 6 key track, 7 velocity, 8 delay, 9 next preset.
// The values, in four groups: knob[RPAGE_SOUND][RK_*], knob[RPAGE_MOD][RM_*],
// knob[RPAGE_FX][RX_*] and fader[RF_*] (fader[F_MASTER] the volume). The
// groups and their order are the panel's before 2026-12-18, kept so that
// the presets and the saves on the card (records 1-4, raw by group) keep
// their meaning; the panel moved (kRawPanelKnob, kRawPanelFader).
enum { RK_MGRATE, RK_LPMG, RK_PITCH2, RK_LVL2, RK_HPCUT, RK_HPPEAK, RK_LPCUT, RK_LPPEAK };
enum { RM_MGSHAPE, RM_PMG, RM_LVL1, RM_PW, RM_HPMG, RM_HPEG, RM_PEG1, RM_LPEG };
enum { RX_GLIDE, RX_DTIME, RX_DFB, RX_DMIX, RX_RAMOUNT, RX_RTIME, RX_DRIVE, RX_NOISE };
// RF_INPUT took EG1 DELAY's place (Nuno chose it, 2026-12-01): EG1's
// delay stays at 0, where every preset had it.
enum { RF_E2A, RF_E2D, RF_E2S, RF_E2R, RF_E2H, RF_INPUT, RF_E1A, RF_E1R };  // fader[F_MASTER]: the volume
// A value's id: RV_SOUND + RK_*, RV_MOD + RM_*, RV_FX + RX_*, RV_FADER + RF_*
// (RV_FADER + F_MASTER the volume).
enum { RV_SOUND = 0, RV_MOD = 8, RV_FX = 16, RV_FADER = 24, NUM_RV = 24 + NUM_FADERS };
// The panel (2026-12-18): the value each physical control moves. Every id
// appears exactly once (tested), so each value has one control, and its
// pickup state is the value's.
static const uint8_t kRawPanelKnob[NUM_RPAGES][8] = {
    {RV_FADER + RF_E2A, RV_FADER + RF_E2D, RV_FADER + RF_E2S, RV_FADER + RF_E2R,  // SOUND knobs 1-4: EG2, the VCA's ADSR
     RV_FADER + RF_E2H, RV_FADER + RF_E1A, RV_FADER + RF_E1R, RV_SOUND + RK_LVL2},
    {RV_MOD + 0, RV_MOD + 1, RV_MOD + 2, RV_MOD + 3, RV_MOD + 4, RV_MOD + 5, RV_MOD + 6, RV_MOD + 7},
    {RV_FX + 0, RV_FX + 1, RV_FX + 2, RV_FX + 3, RV_FX + 4, RV_FX + 5, RV_FX + 6, RV_FX + 7}};
static const uint8_t kRawPanelFader[NUM_FADERS] = {
    RV_SOUND + RK_MGRATE, RV_SOUND + RK_LPMG, RV_SOUND + RK_LPCUT, RV_SOUND + RK_LPPEAK,  // faders 1-4: played
    RV_SOUND + RK_PITCH2, RV_SOUND + RK_HPCUT, RV_SOUND + RK_HPPEAK, RV_FADER + RF_INPUT, RV_FADER + F_MASTER};
// Not part of a preset: INPUT and the volume.
inline bool raw_in_preset(int id) { return id != RV_FADER + RF_INPUT && id != RV_FADER + F_MASTER; }
enum { RB_SH, RB_WAVE2, RB_SCALE1, RB_SCALE2, RB_LEGATO, RB_KEYTRK, RB_VELO, RB_DELAY, RB_PRESET };  // fader button - 1
enum { RPERF_SCREAM, RPERF_OPEN, RPERF_DIVE, RPERF_VIBRATO, RPERF_OCTAVE, RPERF_SH, RPERF_THROW, RPERF_DRIVE, NUM_RPERF };
// Log events beyond freak's EV_*
enum { EV_WAVE1 = 30, EV_WAVE2, EV_SCALE1, EV_SCALE2, EV_RTOGGLE, EV_HOLD };
enum { RT_SH, RT_KEYTRK, RT_LEGATO, RT_VELO, RT_DELAY };  // EV_RTOGGLE a

static const char *const kWave1Names[NUM_W1] = {"TRIANGLE", "SAW", "PULSE", "NOISE"};
static const char *const kWave2Names[NUM_W2] = {"SAW", "SQUARE", "NARROW PULSE", "RING"};
static const char *const kScale1Names[4] = {"32'", "16'", "8'", "4'"};  // oct1 + 2
static const char *const kScale2Names[4] = {"16'", "8'", "4'", "2'"};   // oct2 + 1
static const char *const kRToggleNames[5] = {"MG S&H", "KEY TRACK", "LEGATO", "VELOCITY", "DELAY"};

// Presets: waves, scales, toggles, the three knob pages, the 8 envelope
// faders. Chosen from the parameter meanings, not tuned by ear.
enum { RP_SH = 1, RP_KEYTRK = 2, RP_LEGATO = 4, RP_VELO = 8, RP_DELAY = 16 };
struct RawPreset {
    const char *name;
    uint8_t wave1, wave2;
    int8_t oct1, oct2;
    uint8_t flags;
    uint8_t knob[NUM_RPAGES][8];
    uint8_t fader[8];
};
// knob[SOUND]: mg rate, lpf<mg, vco2 pitch, vco2 level, hpf cut, hpf peak, lpf cut, lpf peak
// knob[MOD]:   mg shape, pitch<mg, vco1 level, pw, hpf<mg, hpf<eg2, pitch<eg1, lpf<eg2
// knob[FX]:    glide, delay time, fb, mix, reverb, reverb time, drive, noise
// fader:       eg2 attack, decay, sustain, release, hold; (input: not part of a preset; was eg1
//              delay, 0 in every preset), eg1 attack, release
// Round leads (Nuno, 2026-12-03: "round lead type sound, no reverb, no
// delay, some of them with s&h"): reverb at 0 and the delay off in all
// eight (its knobs keep a usable setting, so button 8 or THROW brings it
// in); 3, 5 and 7 step the LPF by the MG's sample and hold. Moderate
// peaks (Q 0.8 to 3), cutoffs a few hundred Hz to 1 kHz at C4 with KEY
// TRACK on, so the tone stays the same up the keyboard; LEGATO and a short
// glide. Values from the parameter meanings (Q = 1/(7/3 - K), cutoff
// 20 Hz 2^(10 v/127), MG 0.1 Hz 2^(9 v/127)), checked in the host render
// (make render_raw), not yet tuned by ear.
static const RawPreset kRawPresets[] = {
    // 0: two saws 5 cents apart, LPF 500 Hz, Q 1.25, EG2 +1.5 octaves
    {"round lead", W1_SAW, W2_SAW, 0, 0, RP_KEYTRK | RP_LEGATO,
     {{82, 0, 68, 70, 13, 0, 59, 76}, {64, 0, 90, 0, 0, 0, 64, 24}, {25, 70, 40, 35, 0, 64, 32, 0}},
     {20, 74, 90, 64, 0, 0, 30, 50}},
    // 1: triangle and a quiet 16' square, LPF 1 kHz, Q 0.8, 11 cents of vibrato
    {"soft triangle", W1_TRI, W2_SQUARE, 0, -1, RP_KEYTRK | RP_LEGATO | RP_VELO,
     {{82, 0, 64, 40, 13, 0, 72, 50}, {64, 12, 110, 0, 0, 0, 64, 16}, {30, 70, 40, 35, 0, 64, 32, 0}},
     {40, 80, 100, 72, 0, 0, 30, 50}},
    // 2: square and square, HPF 230 Hz with a bump, LPF 910 Hz, Q 1.6: hollow
    {"hollow square", W1_PULSE, W2_SQUARE, 0, 0, RP_KEYTRK | RP_LEGATO,
     {{82, 0, 69, 30, 45, 70, 70, 85}, {64, 0, 50, 0, 0, 0, 64, 24}, {30, 70, 40, 35, 0, 64, 32, 0}},
     {25, 70, 95, 66, 0, 0, 30, 50}},
    // 3: S&H at 6.8 Hz steps the LPF +-1.3 octaves around 590 Hz, Q 2.5
    {"s&h bubbles", W1_SAW, W2_SAW, 0, 0, RP_SH | RP_KEYTRK | RP_LEGATO,
     {{86, 64, 70, 60, 13, 0, 62, 96}, {64, 0, 90, 0, 0, 0, 64, 16}, {25, 70, 40, 35, 0, 64, 32, 0}},
     {20, 74, 100, 70, 0, 0, 30, 50}},
    // 4: saw and a saw a fifth up, LPF 530 Hz, EG2 +2.5 octaves decaying
    {"fifth lead", W1_SAW, W2_SAW, 0, 0, RP_KEYTRK | RP_LEGATO | RP_VELO,
     {{82, 0, 112, 70, 13, 0, 60, 70}, {64, 0, 120, 0, 0, 0, 64, 40}, {20, 70, 40, 35, 0, 64, 32, 0}},
     {15, 85, 90, 70, 0, 0, 30, 50}},
    // 5: slow S&H (1.9 Hz) moves the LPF +-0.6 octave around 735 Hz, Q 1.8
    {"s&h drift", W1_PULSE, W2_SAW, 0, 0, RP_SH | RP_KEYTRK | RP_LEGATO,
     {{60, 45, 67, 34, 13, 0, 66, 88}, {64, 0, 62, 30, 0, 0, 64, 16}, {35, 70, 40, 35, 0, 64, 32, 0}},
     {30, 74, 100, 74, 0, 0, 30, 50}},
    // 6: saw over a 16' square, LPF 420 Hz, Q 1.4, EG2 +2.3 octaves, a little drive
    {"sub lead", W1_SAW, W2_SQUARE, 0, -1, RP_KEYTRK | RP_LEGATO | RP_VELO,
     {{82, 0, 64, 85, 13, 0, 56, 80}, {64, 0, 85, 0, 0, 0, 64, 36}, {20, 70, 40, 35, 0, 64, 40, 0}},
     {10, 78, 80, 60, 0, 0, 30, 50}},
    // 7: fast S&H (11 Hz) steps a resonant LPF (Q 3.2) +-0.8 octave around 910 Hz
    {"s&h sparkle", W1_TRI, W2_SAW, 0, 1, RP_SH | RP_KEYTRK | RP_LEGATO,
     {{96, 50, 64, 45, 13, 0, 70, 100}, {64, 0, 100, 0, 0, 0, 64, 16}, {25, 70, 40, 35, 0, 64, 32, 0}},
     {20, 74, 100, 80, 0, 0, 30, 50}},
};
const int kNumRawPresets = sizeof(kRawPresets) / sizeof(kRawPresets[0]);

// Knob value maps (v = 0..127).
inline float raw_bipolar(uint8_t v) { return clampf(((float)v - 64.0f) / 63.0f, -1.0f, 1.0f); }
inline float raw_pitch2(uint8_t v) { const float u = raw_bipolar(v); return 12.0f * u * absf(u); }      // +-12 st, fine near 0
inline float raw_pw(uint8_t v) { return 0.5f - 0.45f * unit(v); }                                        // 0.5 .. 0.05
inline float raw_cut(uint8_t v) { return 10.0f * unit(v); }                                              // 20 Hz .. 20 kHz
inline float raw_peak(uint8_t v) { return kPeakMax * unit(v); }                                          // K 0 .. 2.57, self-oscillates (K = 7/3) from 116
inline float raw_mg_hz(uint8_t v) { return 0.1f * fast_exp2(9.0f * unit(v)); }                           // 0.1 .. 51 Hz
inline float raw_pmg(uint8_t v) { return 12.0f * unit(v) * unit(v); }                                    // 0 .. 12 st
inline float raw_peg1(uint8_t v) { const float u = raw_bipolar(v); return 24.0f * u * absf(u); }        // +-24 st
inline float raw_fmg(uint8_t v) { return 5.0f * unit(v) * unit(v); }                                     // 0 .. 5 octaves
inline float raw_glide(uint8_t v) { return 2.0f * unit(v) * unit(v); }                                   // 0 .. 2 s
inline float raw_drive(uint8_t v) { return 0.5f * fast_exp2(4.0f * unit(v)); }                           // 0.5 .. 8
inline float raw_input(uint8_t v) { return kRawLvlInputMax * unit(v) * unit(v); }                // external input level
inline float raw_dh(uint8_t v) { return 2.0f * unit(v) * unit(v); }                                      // EG1 delay, EG2 hold: 0 .. 2 s

const int kKeyStack = 16;

#pragma GCC push_options
#pragma GCC optimize("Os")
struct RawCtl {
    // The values by group (not by control: kRawPanelKnob, kRawPanelFader say which moves which).
    uint8_t knob[NUM_RPAGES][8];
    uint8_t fader[NUM_FADERS];
    bool picked[NUM_RV];           // pickup (Launchkey::follow), per value: its one control's
    int16_t anchor_phys[NUM_RV];
    uint8_t anchor_val[NUM_RV];
    uint8_t phys[8];               // where each physical knob was last seen (any page)
    bool phys_known[8];
    uint8_t fphys[NUM_FADERS];     // where each physical fader was last seen
    bool fphys_known[NUM_FADERS];
    int page, preset;
    int wave1, wave2, oct1, oct2;
    bool sh, keytrk, legato, velo, delay_on, hold;
    bool pedal;  // the sustain pedal is down: as HOLD while it is
    uint8_t keys[kKeyStack];  // held keys, oldest first
    int nkeys;
    uint8_t note;             // the key that sounds
    float vel;
    bool gate;
    uint32_t trig;
    float bend, modwheel, mg_hz;
    float perf[NUM_RPERF];
    float vib_phase;
    uint32_t ticks, last_tap, rng;
    Event events[kEventQueue];
    uint8_t ev_head, ev_count;
    uint32_t unmapped_seen[16][4];
    PsGesture psg;              // Device Lock / Select + a preset pad (preset_store.h)
    volatile uint8_t ps_req;    // a preset change for tick(): op << 4 | slot (PSR_*)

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

    void load(const RawPreset &p) {
        for (int g = 0; g < NUM_RPAGES; g++)
            for (int k = 0; k < 8; k++) knob[g][k] = p.knob[g][k];
        for (int f = 0; f < 8; f++)
            if (f != RF_INPUT) fader[f] = p.fader[f];  // INPUT, like the volume, is not part of a preset
        wave1 = p.wave1; wave2 = p.wave2; oct1 = p.oct1; oct2 = p.oct2;
        sh = p.flags & RP_SH; keytrk = p.flags & RP_KEYTRK; legato = p.flags & RP_LEGATO;
        velo = p.flags & RP_VELO; delay_on = p.flags & RP_DELAY;
        mg_hz = raw_mg_hz(knob[RPAGE_SOUND][RK_MGRATE]);
    }

    void init() {
        for (int id = 0; id < NUM_RV; id++) {
            picked[id] = id < RV_MOD || id >= RV_FADER;  // the SOUND page and the faders jump at power-on
            anchor_phys[id] = -1;
        }
        for (int k = 0; k < 8; k++) { phys[k] = 0; phys_known[k] = false; }
        for (int f = 0; f < NUM_FADERS; f++) {
            fphys[f] = 0;
            fphys_known[f] = false;
        }
        fader[F_MASTER] = kFaderInit[F_MASTER];
        fader[RF_INPUT] = 0;  // the external input starts closed
        preset = 0;
        load(kRawPresets[0]);
        recall_saved(0);
        psg.init();
        ps_req = 0;
        for (int id = 0; id < NUM_RV; id++) anchor_val[id] = val(id);
        page = RPAGE_SOUND;
        hold = false;
        pedal = false;
        nkeys = 0;
        note = 48;
        vel = 0.8f;
        gate = false;
        trig = 0;
        bend = 0.0f; modwheel = 0.0f;
        for (int i = 0; i < NUM_RPERF; i++) perf[i] = 0.0f;
        vib_phase = 0.0f;
        ticks = 0; last_tap = 0;
        rng = 0x7F4A7C15u;
        ev_head = ev_count = 0;
        for (int c = 0; c < 16; c++)
            for (int w = 0; w < 4; w++) unmapped_seen[c][w] = 0;
        publish();
    }

    // The value with id (RV_*).
    uint8_t &val(int id) { return id < RV_FADER ? knob[id >> 3][id & 7] : fader[id - RV_FADER]; }
    // Value id's pickup from its control's position (known: the control has
    // sent a position): picked within 2 steps, else scaled from there on.
    void anchor(int id, bool known, uint8_t pos) {
        const int d = (int)pos - (int)val(id);
        picked[id] = known && d >= -2 && d <= 2;
        anchor_phys[id] = known ? pos : -1;
        anchor_val[id] = val(id);
    }
    void anchor_knob(int g, int k) { anchor(kRawPanelKnob[g][k], phys_known[k], phys[k]); }
    void anchor_fader(int f) { anchor(kRawPanelFader[f], fphys_known[f], fphys[f]); }
    void reanchor_knobs(int g) {
        for (int k = 0; k < 8; k++) anchor_knob(g, k);
    }
    void reanchor_faders() {  // INPUT and the volume keep theirs: a preset does not set them
        for (int f = 0; f < NUM_FADERS; f++)
            if (raw_in_preset(kRawPanelFader[f])) anchor_fader(f);
    }

    // Saved presets (preset_store.h): what load() sets, as the panel has it.
    // Not saved: the INPUT fader and the volume (as in a preset), a tapped MG
    // rate (the MG RATE knob's value is).
    // Tags: 1-3 knob pages SOUND, MOD, FX; 4 faders 1-8 (INPUT's byte is not
    // recalled); 5 VCO1 wave, 6 VCO2 wave, 7 VCO1 scale (oct1, signed),
    // 8 VCO2 scale (oct2, signed); 9-13 MG S&H, key track, legato,
    // velocity, delay.
    PS_COLD(raw_save_fields) void save_fields(PsWriter &w) const {
        for (int g = 0; g < NUM_RPAGES; g++) w.raw((uint8_t)(1 + g), knob[g], 8);
        w.raw(4, fader, 8);
        w.u8(5, wave1); w.u8(6, wave2); w.u8(7, oct1); w.u8(8, oct2);
        w.u8(9, sh); w.u8(10, keytrk); w.u8(11, legato); w.u8(12, velo); w.u8(13, delay_on);
    }
    PS_COLD(raw_recall_fields) void recall_fields(const PsReader &r) {
        for (int g = 0; g < NUM_RPAGES; g++) r.bytes((uint8_t)(1 + g), knob[g], 8, 128);
        uint8_t f[8];
        if (r.bytes(4, f, 8, 128))
            for (int i = 0; i < 8; i++)
                if (i != RF_INPUT) fader[i] = f[i];
        r.u8(5, wave1, NUM_W1); r.u8(6, wave2, NUM_W2); r.s8(7, oct1, -2, 1); r.s8(8, oct2, -1, 2);
        r.flag(9, sh); r.flag(10, keytrk); r.flag(11, legato); r.flag(12, velo); r.flag(13, delay_on);
        mg_hz = raw_mg_hz(knob[RPAGE_SOUND][RK_MGRATE]);  // as load()
    }
    PS_COLD(raw_recall_saved) void recall_saved(int i) {
        if (ps_saved(i)) recall_fields(ps_reader(i));
    }
    // A preset, now (the DSP thread, or init).
    void apply_now(int i) {
        preset = i;
        load(kRawPresets[i]);
        recall_saved(i);
        reanchor_knobs(page);
        reanchor_faders();
        push_event(EV_PRESET, (uint8_t)i, 0, 0);
    }
    // From the MIDI handler, which the DSP thread can preempt at any point: a
    // saved preset is applied whole by tick() before it publishes, so the
    // built-in it lies over never reaches the bus. A built-in one is applied
    // at once, as before. A request still pending defers this one too (it
    // replaces it: two preset changes within one control tick, 0.33 ms, keep
    // the second only).
    void apply_preset(int i) {
        if (ps_req || ps_saved(i)) { ps_req = (uint8_t)(PSR_APPLY << 4 | i); return; }
        apply_now(i);
    }
    // A preset pad: recall, or with Device Lock held save the panel there,
    // with Device Select give the slot its built-in back (both in tick()).
    enum { PSR_SAVE = 1, PSR_RESTORE, PSR_APPLY };
    PS_COLD(raw_preset_pad) void preset_pad(int i) {
        const int g = psg.take(ticks);
        if (g == PSG_SAVE) ps_req = (uint8_t)(PSR_SAVE << 4 | i);
        else if (g == PSG_RESTORE) ps_req = (uint8_t)(PSR_RESTORE << 4 | i);
        else apply_preset(i);
    }
    // In tick(), before anything is published: the pending request.
    PS_COLD(raw_ps_run) void ps_run() {
        const int r = ps_req, k = r & 15;
        ps_req = 0;
        if (r >> 4 == PSR_SAVE) {
            if (ps_save(*this, k)) preset = k;
        } else if (r >> 4 == PSR_RESTORE) {
            ps_clear(k);
            apply_now(k);
        } else if (r >> 4 == PSR_APPLY) {
            apply_now(k);
        }
    }
    void reset_sound() {
        apply_preset(0);
        push_event(EV_RESET, 0, 0, 0);
    }
    void next_preset() { apply_preset((preset + 1) % kNumRawPresets); }

    uint32_t rnd() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng;
    }
    int rnd_in(int lo, int hi) { return lo + (int)(rnd() % (uint32_t)(hi - lo + 1)); }

    // Dice: waves, scales and the SOUND and MOD pages within playable ranges.
    // Envelopes, FX and volume stay; Undo gets the power-on sound back.
    void dice() {
        rng ^= ticks * 2654435761u;
        if (rng == 0) rng = 1;
        wave1 = rnd_in(0, NUM_W1 - 2);  // no noise: it would leave the keys unpitched
        wave2 = rnd_in(0, NUM_W2 - 1);
        oct1 = rnd_in(-1, 0);
        oct2 = rnd_in(-1, 1);
        uint8_t *s = knob[RPAGE_SOUND], *m = knob[RPAGE_MOD];
        s[RK_PITCH2] = (uint8_t)rnd_in(40, 90);
        m[RM_PW] = (uint8_t)rnd_in(0, 100);
        m[RM_LVL1] = (uint8_t)rnd_in(60, 127);
        s[RK_LVL2] = (uint8_t)rnd_in(0, 127);
        s[RK_HPCUT] = (uint8_t)rnd_in(0, 60);
        s[RK_HPPEAK] = (uint8_t)rnd_in(0, 110);
        s[RK_LPCUT] = (uint8_t)rnd_in(35, 100);
        s[RK_LPPEAK] = (uint8_t)rnd_in(20, 115);
        s[RK_MGRATE] = (uint8_t)rnd_in(20, 100);
        m[RM_MGSHAPE] = (uint8_t)rnd_in(0, 127);
        m[RM_PMG] = (uint8_t)(rnd_in(0, 3) == 0 ? rnd_in(0, 60) : 0);
        m[RM_PEG1] = (uint8_t)(rnd_in(0, 2) == 0 ? rnd_in(20, 108) : 64);
        m[RM_HPMG] = (uint8_t)rnd_in(0, 60);
        m[RM_HPEG] = (uint8_t)rnd_in(0, 60);
        s[RK_LPMG] = (uint8_t)rnd_in(0, 80);
        m[RM_LPEG] = (uint8_t)rnd_in(20, 100);
        sh = rnd_in(0, 4) == 0;
        mg_hz = raw_mg_hz(s[RK_MGRATE]);
        // the diced values (the SOUND and MOD groups) pick up afresh where a
        // control reaches them now: the faders, and the page's knobs
        for (int k = 0; k < 8; k++)
            if (kRawPanelKnob[page][k] < RV_FX) anchor_knob(page, k);
        for (int f = 0; f < NUM_FADERS; f++)
            if (kRawPanelFader[f] < RV_FX) anchor_fader(f);
        push_event(EV_DICE, (uint8_t)wave1, (uint8_t)wave2, 0);
    }

    void set_page(int p, uint8_t src) {
        if (p != page) push_event(EV_PAGE, (uint8_t)p, src, 0);
        page = p;
        reanchor_knobs(p);
    }

    // Value id moved: what follows from it at once.
    void moved(int id) {
        if (id == RV_SOUND + RK_MGRATE) mg_hz = raw_mg_hz(val(id));  // a tapped rate gives way
    }
    void on_knob(int k, uint8_t v) {
        const int id = kRawPanelKnob[page][k];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(EV_PICKED, (uint8_t)page, (uint8_t)k, val(id));
        phys[k] = v;
        phys_known[k] = true;
        moved(id);
    }

    // Knob CC from pot mode p = pc >> 3 (pot_cc): the page is p.
    void on_pot(int pc, uint8_t v, uint8_t cc) {
        const int p = pc >> 3, pg = p;
        if (pg != page) set_page(pg, cc);
        on_knob(pc & 7, v);
    }

    void on_fader(int f, uint8_t v) {
        const int id = kRawPanelFader[f];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(EV_PICKED, kPickedFader, (uint8_t)f, val(id));
        fphys[f] = v;
        fphys_known[f] = true;
        moved(id);
    }

    // Tap tempo (Click): two taps 0.1..10 s apart set the MG period.
    void on_tap() {
        const uint32_t dt = ticks - last_tap;
        if (last_tap != 0 && dt >= (uint32_t)(0.1f * kControlRate) && dt <= (uint32_t)(10.0f * kControlRate))
            mg_hz = kControlRate / (float)dt;
        last_tap = ticks == 0 ? 1 : ticks;
    }

    void toggle(bool &b, int which) {
        b = !b;
        push_event(EV_RTOGGLE, (uint8_t)which, b, 0);
    }

    void on_button(int b) {  // fader buttons, on every message (each press)
        switch (b) {
        case RB_SCALE1: oct1 = oct1 >= 1 ? -2 : oct1 + 1; push_event(EV_SCALE1, (uint8_t)(oct1 + 2), 0, 0); break;
        case RB_WAVE2: wave2 = (wave2 + 1) % NUM_W2; push_event(EV_WAVE2, (uint8_t)wave2, 0, 0); break;
        case RB_SCALE2: oct2 = oct2 >= 2 ? -1 : oct2 + 1; push_event(EV_SCALE2, (uint8_t)(oct2 + 1), 0, 0); break;
        case RB_SH: toggle(sh, RT_SH); break;
        case RB_KEYTRK: toggle(keytrk, RT_KEYTRK); break;
        case RB_LEGATO: toggle(legato, RT_LEGATO); break;
        case RB_VELO: toggle(velo, RT_VELO); break;
        case RB_DELAY: toggle(delay_on, RT_DELAY); break;
        case RB_PRESET: next_preset(); break;
        }
    }

    void step_wave1(int d) {
        wave1 = (wave1 + d + NUM_W1) % NUM_W1;
        push_event(EV_WAVE1, (uint8_t)wave1, 0, 0);
    }

    // Mono keys, last-note priority. A new key retriggers the envelopes
    // unless LEGATO is on and another key is held. Releasing the sounding
    // key falls back to the newest key still held, without a retrigger.
    // With HOLD on or the pedal down the gate stays on after the last key is
    // up; a key pressed then (none held) is a new phrase and retriggers.
    void key_on(uint8_t n, uint8_t v) {
        remove_key(n);
        const bool overlap = nkeys > 0;
        if (nkeys == kKeyStack) remove_at(0);
        keys[nkeys++] = n;
        note = n;
        vel = unit(v);
        if (!(legato && overlap)) trig++;
        gate = true;
    }
    void key_off(uint8_t n) {
        remove_key(n);
        if (nkeys > 0) {
            note = keys[nkeys - 1];
        } else if (!hold && !pedal) {
            gate = false;
        }
    }
    void remove_at(int i) {
        for (int j = i; j + 1 < nkeys; j++) keys[j] = keys[j + 1];
        nkeys--;
    }
    void remove_key(uint8_t n) {
        for (int i = 0; i < nkeys; i++)
            if (keys[i] == n) { remove_at(i); return; }
    }
    void set_hold(bool h) {
        hold = h;
        if (!hold && !pedal && nkeys == 0) gate = false;
        push_event(EV_HOLD, hold, 0, 0);
    }
    // A repeated value changes nothing: the gate closes only when the pedal
    // is up, HOLD off and no key down.
    void set_pedal(bool on) {
        pedal = on;
        if (!pedal && !hold && nkeys == 0) gate = false;
    }

    static int pad_index(uint8_t n) { return Launchkey::pad_index(n); }
    void on_pad(uint8_t n, uint8_t v, bool pressure) {
        const int i = pad_index(n);
        if (i < 0) return;
        if (i < 8) {
            if (!pressure && v > 0) preset_pad(i);
            return;
        }
        perf[i - 8] = unit(v);  // strike sets the amount, pressure then follows
    }

    void midi(uint8_t status, uint8_t d1, uint8_t d2) {
        const uint8_t type = status & 0xF0, ch = status & 0x0F;
        if (type == 0x90 && ch == 0) {
            if (d2 > 0) key_on(d1, d2);
            else key_off(d1);
        } else if (type == 0x80 && ch == 0) {
            key_off(d1);
        } else if (type == 0xB0 && ch == 0) {
            const int pc = pot_cc(d1);
            if (pc >= 0) on_pot(pc, d2, d1);                     // pot mode = page
            else if (d1 >= 71 && d1 <= 79) on_fader(d1 - 71, d2);
            else if (d1 >= 11 && d1 <= 19) on_button(d1 - 11);  // each press acts
            else if (d1 == 1) modwheel = unit(d2);
            else if (d1 == 64) set_pedal(d2 >= 64);            // the sustain pedal
            else if (d1 == 123 || d1 == 120) { nkeys = 0; if (!hold) gate = false; }  // all notes / sound off
            else unmapped(ch, d1, d2);
        } else if (type == 0xB0 && ch != 15) {
            unmapped(ch, d1, d2);
        } else if (type == 0xE0 && ch == 0) {
            bend = (float)(((int)d2 << 7 | d1) - 8192) * (1.0f / 8192.0f);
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
            case 102: step_wave1(-1); break;                      // track <
            case 103: step_wave1(+1); break;                      // track >
            case 74: dice(); break;                               // Capture MIDI
            case 76: on_tap(); break;                             // Click
            case 77: reset_sound(); break;                        // Undo
            case 115: set_hold(!hold); break;                     // Play
            case 104: case 105: case 106: case 107:  // free (106 + 107: the patch switch)
            case 75: case 116: case 117: case 118: break;
            default: unmapped(ch, d1, d2);
            }
        }
    }

    // Every control tick: the vibrato LFO; publish every other tick (1.5 kHz
    // is plenty for knobs and keys; the voice interpolates).
    void tick() {
        if (ps_req) ps_run();  // a deferred preset change, whole, before anything is published
        ticks++;
        vib_phase += 6.0f / kControlRate;
        if (vib_phase >= 1.0f) vib_phase -= 1.0f;
        if ((ticks & 1) == 0) publish();
    }

    void publish() {
        RawBus &r = rawbus();
        Bus &b = bus();
        const uint8_t *s = knob[RPAGE_SOUND], *m = knob[RPAGE_MOD], *x = knob[RPAGE_FX];
        const float *pf = perf;
        r.note = (float)note;
        r.gate = gate;
        r.trig = trig;
        r.vel = vel;
        r.glide = raw_glide(x[RX_GLIDE]);
        const float vib = 0.7f * pf[RPERF_VIBRATO] * fast_sin(2.0f * kPi * vib_phase);
        r.bend = 2.0f * bend - 12.0f * pf[RPERF_DIVE] + (pf[RPERF_OCTAVE] > 0.0f ? 12.0f : 0.0f) + vib;
        r.wave1 = wave1; r.wave2 = wave2; r.oct1 = oct1; r.oct2 = oct2;
        r.pw = raw_pw(m[RM_PW]);
        r.pitch2 = raw_pitch2(s[RK_PITCH2]);
        r.lvl1 = unit(m[RM_LVL1]);
        r.lvl2 = unit(s[RK_LVL2]);
        r.noise = unit(x[RX_NOISE]);
        r.drive = raw_drive(x[RX_DRIVE]) * (1.0f + 3.0f * pf[RPERF_DRIVE]);
        const float scream = pf[RPERF_SCREAM];
        const float khp = raw_peak(s[RK_HPPEAK]), klp = raw_peak(s[RK_LPPEAK]);
        r.hp_k = khp + scream * (kPeakMax - khp);
        r.lp_k = klp + scream * (kPeakMax - klp);
        r.hp_oct = raw_cut(s[RK_HPCUT]);
        r.lp_oct = raw_cut(s[RK_LPCUT]) + 4.0f * pf[RPERF_OPEN];
        r.hp_mg = raw_fmg(m[RM_HPMG]);
        r.lp_mg = raw_fmg(s[RK_LPMG]);
        r.hp_eg = 6.0f * unit(m[RM_HPEG]);
        r.lp_eg = 8.0f * unit(m[RM_LPEG]);
        r.keytrack = keytrk ? 1.0f : 0.0f;
        r.pitch_mg = raw_pmg(m[RM_PMG]) + modwheel;  // mod wheel: up to 1 semitone more
        r.pitch_eg1 = raw_peg1(m[RM_PEG1]);
        r.mg_hz = mg_hz;
        r.mg_shape = raw_bipolar(m[RM_MGSHAPE]);
        r.mg_sh = sh;
        r.sh_lp = 3.0f * pf[RPERF_SH];
        r.e1_d = 0.0f;  // EG1 delay: no control (its old fader slot, RF_INPUT, holds INPUT)
        r.e1_a = env_time(fader[RF_E1A]);
        r.e1_r = env_time(fader[RF_E1R]);
        r.e2_h = raw_dh(fader[RF_E2H]);
        r.e2_a = env_time(fader[RF_E2A]);
        r.e2_d = env_time(fader[RF_E2D]);
        r.e2_s = unit(fader[RF_E2S]);
        r.e2_r = env_time(fader[RF_E2R]);
        r.velamp = velo ? 0.8f : 0.0f;
        r.level = 0.5f;
        r.input = raw_input(fader[RF_INPUT]);
        // freak's Bus: delay, reverb, volume (fx_delay_st, fx_reverb)
        const float th = pf[RPERF_THROW];
        b.delay_on = delay_on || th > 0.0f;
        b.delay_t = 0.01f * fast_exp2(7.22881869f * unit(x[RX_DTIME]));  // 10 ms .. 1.5 s (log2 150)
        b.delay_fb = clampf(0.95f * unit(x[RX_DFB]) + 0.4f * th, 0.0f, 0.95f);
        b.delay_mix = th > 0.0f ? clampf(unit(x[RX_DMIX]) + 0.6f * th, 0.0f, 1.0f) : unit(x[RX_DMIX]);
        b.rev_amount = unit(x[RX_RAMOUNT]);
        b.rev_time = unit(x[RX_RTIME]);
        b.rev_diff = 0.7f;
        b.rev_lp = 0.6f;
        const float mv = unit(fader[F_MASTER]);
        b.master = mv * mv;
    }
};
#pragma GCC pop_options

}  // namespace freak

#endif
