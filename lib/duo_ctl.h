// duo_ctl.h: maps a Launchkey 49 MK3 (standalone mode) onto the duo engine
// (lib/duo_voice.h), a duophonic two-oscillator synth after the ARP Odyssey
// (its sources and their grades are in duo_voice.h). This file is the single
// source of truth for docs/duo_cheatsheet.tex.
//
// Keys, as the original's keyboard (duo_voice.h): the lowest held key plays
// VCO1, the highest VCO2; one key plays both; every new key retriggers the
// ADSR; with every key up the last low key stays (VCO2 falls to it).
// HOLD (Play) keeps the keys played; the sustain pedal (CC 64) too. No
// velocity (the original has none).
//
// The original is a panel of sliders, most with a two-way source switch
// beside them. Here (Nuno, 2026-12-05: "a switch sits under the slider it
// modifies"):
// - a fader with a switch keeps the switch on the fader's button below it:
//   the AUDIO MIXER (faders 5-7, buttons 5-7) and PORTAMENTO (fader 8, its
//   on/off on button 8, the original's foot switch);
// - a knob with a switch becomes a two-sided knob: the centre is 0, turning
//   left raises the first source, right the second (e.g. FM S/H < > ADSR).
//   One source at a time and its amount, as the slider and its switch, with
//   no hidden switch state;
// - the switches of no slider go on the free buttons, Track, Loop.
// The common ground of every patch (lib/launchkey_ctl.h, since 2026-12-18:
// the played controls on the faders, what is set and left on the knobs)
// where the original has the control: faders 1 the LFO rate, 2 its depth
// on the VCF (S/H < > LFO), 3-4 cutoff and resonance; SOUND knobs 1-4 the
// ADSR; fader 9 volume; button 9
// next preset; Play HOLD; Click tap (the LFO); Undo preset 1; Capture MIDI
// dice; Loop the repeating envelope; top pads presets; bottom pads
// performance pads. Departures, the instrument having no such control: no
// FX page (no delay or reverb on the original; as quartet, an external
// pedal), buttons 5-7 are the mixer's switches (not glide, key track,
// velocity: key track is the VCF's KYBD knob, there is no velocity), button
// 3 is SYNC (the LFO's wave is chosen per destination, on the knobs).
//
// The panel (2026-12-18; kDPanelKnob, kDPanelFader):
// Faders 1-8: LFO FREQ, VCF S/H < > LFO, VCF FREQ, RESONANCE; RING/NOISE,
//   VCO1, VCO2 (the mixer); PORTAMENTO; fader 9: volume.
// Knobs, four pages (the pot modes; mode 4 = Shift + top pad 8, CC 81-88,
// set up for groove's BEAT page, docs/launchkey_custom_modes.md):
//   SOUND (pot 1): ADSR ATTACK, DECAY, SUSTAIN, RELEASE, VCF AR < > ADSR,
//     VCF S/H MIX < > KYBD, VCA AR < > ADSR, VCA GAIN.
//   VCO 1 (pot 2): COARSE, FINE, FM SINE < > SQUARE (the LFO), FM S/H < >
//     ADSR, PULSE WIDTH, PWM LFO < > ADSR, -, -.
//   VCO 2 (pot 3): the same six, FM S/H MIXER, -.
//   MOD (pot 4): S/H MIX A (VCO1 SAW < > SQUARE), S/H MIX B (NOISE < >
//     VCO2 SQUARE), S/H LAG, AR ATTACK, AR RELEASE, HPF, INPUT (the board's
//     audio input; not part of a preset), -.
// Fader buttons (each press acts): 1 VCO1 KYBD / LF, 2 S/H trigger KYBD /
//   LFO, 3 SYNC, 4 VCF TYPE I (12 dB) / II (24 dB), 5 RING / WHITE / PINK
//   (under the RING/NOISE fader), 6 VCO1 SAW / SQUARE, 7 VCO2 SAW / SQUARE,
//   8 PORTAMENTO on/off (under its fader), 9 next preset.
// Track < >: TRANSPOSE -2 / 0 / +2 octaves. Loop: REPEAT (KYBD GATE, KYBD
// REPEAT, AUTO REPEAT). Mod wheel: vibrato (up to a semitone). Pitch bend:
// +-1 octave with a dead zone at the centre (the Odyssey-II knob).
// Bottom pads (Drum mode), while held, harder = more: BEND DOWN, VIBRATO,
// BEND UP (the later PPC pads: 5 semitones, 1 semitone), PEDAL (the foot
// pedal on the VCF: up to 4 octaves), PORTA (portamento on while held: the
// foot switch), DRONE (VCA gain), REPEAT (the LFO retriggers the envelopes
// while held), S/H (the S/H on the VCF, up to 3 octaves).
// The PATCH pad mode is the patch switcher's (lib/patch_switch.h): its
// rows load patches; no controller acts on them.
// Knobs and faders pick up (Launchkey::follow): after a preset or a page
// change, a control moves its value from where it is, without a jump. The
// pickup state is the value's (each value has one control).
//
// MIDI arrives in another thread: midi() only queues it (one producer),
// tick() handles it in the DSP thread (one consumer), as quartet_ctl.h.
// Header-only, C++11, no allocation; every type is a POD.
#ifndef DUO_CTL_H
#define DUO_CTL_H

#include <stdint.h>

#include "launchkey_ctl.h"
#include "duo_voice.h"

namespace freak {

enum { DPAGE_SOUND, DPAGE_VCO1, DPAGE_VCO2, DPAGE_MOD, NUM_DPAGES };
static const char *const kDPageNames[NUM_DPAGES] = {"SOUND", "VCO 1", "VCO 2", "MOD"};
// The values, in five groups: knob[DPAGE_*][...] (DK_*, DV_*, DM_*) and
// fader[DF_*]. The groups and their order are the panel's before
// 2026-12-18, kept so that the presets and the saves on the card (records
// 1-5, raw by group) keep their meaning; the panel moved (kDPanelKnob,
// kDPanelFader).
enum { DK_LFO, DK_FSHLFO, DK_FENV, DK_FKBD, DK_VCAENV, DK_VCAGAIN, DK_FREQ, DK_RES };
enum { DV_COARSE, DV_FINE, DV_FMLFO, DV_FMSH, DV_PW, DV_PWM, DV_FMMIX, DV_FREE8 };  // VCO2; VCO1 has no FMMIX
enum { DM_SHA, DM_SHB, DM_LAG, DM_ARA, DM_ARR, DM_HPF, DM_INPUT, DM_FREE8 };
enum { DF_A, DF_D, DF_S, DF_R, DF_NR, DF_V1, DF_V2, DF_PORTA, DF_VOL, NUM_DF };
// A value's id: DI_SOUND + DK_*, DI_VCO1 / DI_VCO2 + DV_*, DI_MOD + DM_*,
// DI_FADER + DF_*.
enum { DI_SOUND = 0, DI_VCO1 = 8, DI_VCO2 = 16, DI_MOD = 24, DI_FADER = 32, NUM_DI = 32 + NUM_DF };
// The panel (2026-12-18): the value each physical control moves. Every id
// appears exactly once (tested), so each value has one control, and its
// pickup state is the value's.
static const uint8_t kDPanelKnob[NUM_DPAGES][8] = {
    {DI_FADER + DF_A, DI_FADER + DF_D, DI_FADER + DF_S, DI_FADER + DF_R,  // SOUND knobs 1-4: the ADSR
     DI_SOUND + DK_FENV, DI_SOUND + DK_FKBD, DI_SOUND + DK_VCAENV, DI_SOUND + DK_VCAGAIN},
    {DI_VCO1 + 0, DI_VCO1 + 1, DI_VCO1 + 2, DI_VCO1 + 3, DI_VCO1 + 4, DI_VCO1 + 5, DI_VCO1 + 6, DI_VCO1 + 7},
    {DI_VCO2 + 0, DI_VCO2 + 1, DI_VCO2 + 2, DI_VCO2 + 3, DI_VCO2 + 4, DI_VCO2 + 5, DI_VCO2 + 6, DI_VCO2 + 7},
    {DI_MOD + 0, DI_MOD + 1, DI_MOD + 2, DI_MOD + 3, DI_MOD + 4, DI_MOD + 5, DI_MOD + 6, DI_MOD + 7}};
static const uint8_t kDPanelFader[NUM_DF] = {
    DI_SOUND + DK_LFO, DI_SOUND + DK_FSHLFO, DI_SOUND + DK_FREQ, DI_SOUND + DK_RES,  // faders 1-4: played
    DI_FADER + DF_NR, DI_FADER + DF_V1, DI_FADER + DF_V2, DI_FADER + DF_PORTA, DI_FADER + DF_VOL};
enum { DB_LF1, DB_SHTRIG, DB_SYNC, DB_TYPE, DB_NR, DB_SQ1, DB_SQ2, DB_PORTA, DB_PRESET };
enum { DPERF_DOWN, DPERF_VIB, DPERF_UP, DPERF_PEDAL, DPERF_PORTA, DPERF_DRONE, DPERF_REPEAT, DPERF_SH, NUM_DPERF };
static const char *const kDNrNames[NUM_DUO_NR] = {"RING MOD", "WHITE NOISE", "PINK NOISE"};
static const char *const kDRepNames[NUM_DUO_REP] = {"KYBD GATE", "KYBD REPEAT", "AUTO REPEAT"};
static const char *const kDTypeNames[NUM_DUO_TYPES] = {"TYPE I (2-pole, 12 dB)", "TYPE II (4-pole, 24 dB)"};
enum { DT_LF1, DT_SHKBD, DT_SYNC, DT_SQ1, DT_SQ2, DT_PORTA, NUM_DT };
static const char *const kDToggleNames[NUM_DT] = {"VCO1 low frequency", "S/H on the keyboard", "sync",
                                                  "VCO1 square", "VCO2 square", "portamento"};
enum { DEV_PAGE, DEV_PRESET, DEV_RESET, DEV_TOGGLE, DEV_NR, DEV_TYPE, DEV_REPEAT, DEV_TRANSPOSE,
       DEV_HOLD, DEV_TAP, DEV_DICE, DEV_PICKED, DEV_UNMAPPED };
const uint8_t kDPickedFader = 4;  // DEV_PICKED a: page 0-3 for knobs, 4 for faders
const uint8_t kDPot4CC = 81;      // pot mode 4: CC 81-88

// Knob and fader maps (v = 0..127). Ranges from the specifications where
// they give one [SM 1.9]; the curves between the ends are my choice.
inline float d_unit(uint8_t v) { return (float)v * (1.0f / 127.0f); }
inline float d_sq(uint8_t v) { const float u = d_unit(v); return u * u; }
inline float d_bip(uint8_t v) { return clampf(((float)v - 64.0f) / 63.0f, -1.0f, 1.0f); }
inline float d_left(uint8_t v) { const float b = d_bip(v); return b < 0.0f ? -b : 0.0f; }   // 0..1, left of centre
inline float d_right(uint8_t v) { const float b = d_bip(v); return b > 0.0f ? b : 0.0f; }   // 0..1, right of centre
inline float d_exp(uint8_t v, float lo, float log2_ratio) { return lo * fast_exp2(log2_ratio * d_unit(v)); }
inline float d_lfohz(uint8_t v) { return d_exp(v, 0.1f, 7.96578428f); }       // 0.1 .. 25 Hz [SM 2.5.2]
inline float d_lfhz(uint8_t v) { return d_exp(v, 0.2f, 6.64385619f); }        // 0.2 .. 20 Hz [SM 1.9]
inline int d_coarse(uint8_t v) {                                              // -36 .. +36 semitones, in semitones
    const int s = (int)((float)((int)v - 64) * (36.0f / 63.0f) + ((int)v >= 64 ? 0.5f : -0.5f));
    return s < -36 ? -36 : (s > 36 ? 36 : s);
}
inline float d_fine(uint8_t v) { return d_bip(v); }                           // +-1 semitone
inline float d_pw(uint8_t v) { return 0.5f - 0.45f * d_unit(v); }             // 50 % .. 5 % [SM 1.9]
inline float d_freq(uint8_t v) { return 10.0f * d_unit(v); }                  // 16 Hz .. 16.4 kHz [SM 1.9]
inline float d_att_adsr(uint8_t v) { return d_exp(v, 0.005f, 9.96578428f); }  // 5 ms .. 5 s
inline float d_dec_adsr(uint8_t v) { return d_exp(v, 0.010f, 9.64385619f); }  // 10 ms .. 8 s
inline float d_rel_adsr(uint8_t v) { return d_exp(v, 0.015f, 9.38082178f); }  // 15 ms .. 10 s
inline float d_att_ar(uint8_t v) { return d_exp(v, 0.005f, 9.96578428f); }    // 5 ms .. 5 s
inline float d_rel_ar(uint8_t v) { return d_exp(v, 0.010f, 9.64385619f); }    // 10 ms .. 8 s
inline float d_porta(uint8_t v) { return 1.5f * d_sq(v); }                    // RC 0 .. 1.5 s
inline float d_lag(uint8_t v) { return d_sq(v); }                             // RC 0 .. 1 s
inline float d_hpf(uint8_t v) { return v == 0 ? 0.0f : d_exp(v, 16.0f, 9.55074679f); }  // off; 16 Hz .. 12 kHz
inline float d_input(uint8_t v) { return d_sq(v); }

// Presets: the four knob pages (MOD's INPUT is not part of a preset), faders
// 1-8 (not the volume), the switches. Chosen from the parameter meanings,
// after the owner's manual's patch pages [OM p. 43-54: 2-voice, phase-
// synchronized oscillator, trumpet, string chorus, flute, electric bass,
// sample & hold percussion, gong/chime], not tuned by ear.
enum { DP_LF1 = 1, DP_SHKBD = 2, DP_SYNC = 4, DP_SQ1 = 8, DP_SQ2 = 16, DP_PORTA = 32, DP_TYPE2 = 64 };
struct DuoPreset {
    const char *name;
    uint8_t nr_src, repeat, flags;
    int8_t transpose;  // octaves: -2, 0, 2
    uint8_t knob[NUM_DPAGES][8];
    uint8_t fader[8];
};
// knob[SOUND]: lfo freq, vcf s/h<>lfo, vcf ar<>adsr, vcf s/hmix<>kybd, vca ar<>adsr, vca gain, freq, resonance
// knob[VCO1]:  coarse, fine, fm sine<>square, fm s/h<>adsr, pw, pwm lfo<>adsr, -, -
// knob[VCO2]:  coarse, fine, fm sine<>square, fm s/h<>adsr, pw, pwm lfo<>adsr, fm s/h mixer, -
// knob[MOD]:   s/h mix a saw<>square, s/h mix b noise<>sq2, lag, ar attack, ar release, hpf, (input), -
// fader:       attack, decay, sustain, release, ring/noise, vco1, vco2, portamento
static const DuoPreset kDPresets[] = {
    // 1: two voices: VCO1 saw, VCO2 square a few cents up, the 24 dB filter
    //    opened by the ADSR and tracking the keys
    {"two voices", DUO_RING, DUO_KYBD, DP_SQ2 | DP_TYPE2, 0,
     {{70, 64, 100, 108, 127, 0, 62, 30},
      {64, 64, 64, 64, 0, 64, 64, 64},
      {64, 72, 64, 64, 30, 64, 0, 64},
      {64, 64, 0, 10, 40, 0, 0, 64}},
     {8, 60, 85, 40, 0, 100, 90, 0}},
    // 2: sync sweep: VCO2 an octave up, synced to VCO1, swept by the ADSR
    //    (3.6 octaves at the peak, then the sustain)
    {"sync sweep", DUO_RING, DUO_KYBD, DP_SYNC | DP_TYPE2, 0,
     {{70, 64, 84, 100, 127, 0, 96, 10},
      {64, 64, 64, 64, 0, 64, 64, 64},
      {85, 64, 64, 104, 0, 64, 0, 64},
      {64, 64, 0, 10, 40, 0, 0, 64}},
     {0, 72, 85, 40, 0, 0, 115, 0}},
    // 3: brass: two saws, VCO2 detuned, a slow-ish attack, the envelope
    //    opening the filter 5 octaves
    {"brass", DUO_RING, DUO_KYBD, DP_TYPE2, 0,
     {{70, 64, 109, 104, 127, 0, 44, 15},
      {64, 64, 64, 64, 0, 64, 64, 64},
      {64, 76, 64, 64, 0, 64, 0, 64},
      {64, 64, 0, 10, 40, 0, 0, 64}},
     {32, 72, 95, 45, 0, 100, 95, 0}},
    // 4: string chorus: both pulses swept by the LFO (PWM), a slow attack and
    //    release, the high-pass thinning it
    {"string chorus", DUO_RING, DUO_KYBD, DP_SQ1 | DP_SQ2 | DP_TYPE2, 0,
     {{60, 64, 80, 100, 127, 0, 82, 10},
      {64, 64, 64, 64, 10, 20, 64, 64},
      {64, 70, 64, 64, 20, 28, 0, 64},
      {64, 64, 0, 10, 40, 40, 0, 64}},
     {78, 70, 115, 80, 0, 95, 95, 0}},
    // 5: flute: VCO2's square, low-passed, a little pink noise for breath,
    //    a gentle LFO vibrato on both, the 12 dB filter
    {"flute", DUO_PINK, DUO_KYBD, DP_SQ1 | DP_SQ2, 0,
     {{78, 64, 76, 112, 127, 0, 60, 25},
      {64, 64, 49, 64, 0, 64, 64, 64},
      {64, 64, 49, 64, 0, 64, 0, 64},
      {64, 64, 0, 10, 40, 0, 0, 64}},
     {24, 60, 100, 34, 28, 0, 105, 0}},
    // 6: bass: VCO1 saw an octave down, VCO2 square two octaves down, short
    //    decay, resonant 24 dB filter, portamento on
    {"bass", DUO_RING, DUO_KYBD, DP_SQ2 | DP_TYPE2 | DP_PORTA, 0,
     {{70, 64, 104, 96, 127, 0, 42, 38},
      {43, 64, 64, 64, 0, 64, 64, 64},
      {22, 64, 64, 64, 0, 64, 0, 64},
      {64, 64, 0, 10, 40, 0, 0, 64}},
     {0, 56, 40, 26, 0, 110, 90, 26}},
    // 7: S/H percussion: the VCF just past self-oscillation, tracking the
    //    keys, stepped by the S/H of noise on each LFO beat; the LFO
    //    retriggers the envelope while a key is held
    {"S/H percussion", DUO_RING, DUO_KREPEAT, DP_TYPE2, 0,
     {{92, 24, 96, 127, 127, 0, 70, 70},
      {64, 64, 64, 64, 0, 64, 64, 64},
      {64, 64, 64, 64, 0, 64, 0, 64},
      {64, 1, 0, 10, 40, 0, 0, 64}},
     {0, 40, 0, 30, 0, 40, 0, 0}},
    // 8: ring bells: the ring modulator of two pulses tuned apart (a fifth
    //    and a little), the AR's long release on the VCA
    {"ring bells", DUO_RING, DUO_KYBD, DP_SQ1 | DP_SQ2 | DP_TYPE2, 0,
     {{70, 64, 64, 104, 0, 0, 96, 20},
      {64, 64, 64, 64, 30, 64, 64, 64},
      {76, 88, 64, 64, 60, 64, 0, 64},
      {64, 64, 0, 0, 100, 0, 0, 64}},
     {0, 60, 80, 40, 115, 0, 0, 0}},
};
const int kNumDPresets = sizeof(kDPresets) / sizeof(kDPresets[0]);
const uint8_t kDVolumeInit = 100;

struct DEvent { uint8_t type, a, b, c; };
struct DMidi { uint8_t s, d1, d2, pad_; };
const int kDRing = 64;
const int kDEvents = 8;

#pragma GCC push_options
#pragma GCC optimize("Os")
struct DuoCtl {
    DMidi ring[kDRing];
    volatile uint8_t rhead, rtail;
    // The values by group (not by control: kDPanelKnob, kDPanelFader say which moves which).
    uint8_t knob[NUM_DPAGES][8];
    uint8_t fader[NUM_DF];
    bool picked[NUM_DI];           // pickup (Launchkey::follow), per value: its one control's
    int16_t anchor_phys[NUM_DI];
    uint8_t anchor_val[NUM_DI];
    uint8_t phys[8];               // where each physical knob was last seen (any page)
    bool phys_known[8];
    uint8_t fphys[NUM_DF];         // where each physical fader was last seen
    bool fphys_known[NUM_DF];
    int page, preset, nr_src, repeat, vcf_type, transpose;  // transpose in octaves
    bool lf1, sh_kbd, sync, sq1, sq2, porta, hold, pedal;
    float bend, modwheel, tap_hz;
    float perf[NUM_DPERF];
    uint8_t down[128], latched[128], pedaled[128];
    uint8_t last_lo;
    uint32_t trig, ticks, last_tap, dice_seed;
    DEvent events[kDEvents];
    uint8_t ev_head, ev_count;
    // Something publish() reads changed since it last ran. Every mutator
    // sets it (handle() covers every MIDI message); tick() publishes only
    // then. publish() is a function of this state alone (not of time), so
    // skipping it leaves the bus as it would have written it: proved by
    // the frozen-copy test in tests/test_duo.cpp. Code that writes fields
    // directly calls publish() itself (the tests, the cycles bench).
    bool dirty;
    uint32_t unmapped_seen[16][4];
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

    // ---- presets and pickup
    void load(const DuoPreset &p) {
        dirty = true;
        const uint8_t input = knob[DPAGE_MOD][DM_INPUT];  // not part of a preset
        for (int g = 0; g < NUM_DPAGES; g++)
            for (int k = 0; k < 8; k++) knob[g][k] = p.knob[g][k];
        knob[DPAGE_MOD][DM_INPUT] = input;
        for (int f = 0; f < 8; f++) fader[f] = p.fader[f];
        nr_src = p.nr_src;
        repeat = p.repeat;
        transpose = p.transpose / 2;
        lf1 = p.flags & DP_LF1; sh_kbd = p.flags & DP_SHKBD; sync = p.flags & DP_SYNC;
        sq1 = p.flags & DP_SQ1; sq2 = p.flags & DP_SQ2; porta = p.flags & DP_PORTA;
        vcf_type = (p.flags & DP_TYPE2) ? DUO_TYPE2 : DUO_TYPE1;
        tap_hz = 0.0f;
    }
    // The value with id (DI_*).
    uint8_t &val(int id) { return id < DI_FADER ? knob[id >> 3][id & 7] : fader[id - DI_FADER]; }
    // Value id's pickup from its control's position (known: the control has
    // sent a position): picked within 2 steps, else scaled from there on.
    // Pickup state is not on the bus: no dirty flag here.
    void anchor(int id, bool known, uint8_t pos) {
        const int d = (int)pos - (int)val(id);
        picked[id] = known && d >= -2 && d <= 2;
        anchor_phys[id] = known ? pos : -1;
        anchor_val[id] = val(id);
    }
    void reanchor_knobs(int g) {
        for (int k = 0; k < 8; k++) anchor(kDPanelKnob[g][k], phys_known[k], phys[k]);
    }
    void reanchor_faders() {  // the volume keeps its own: a preset does not set it
        for (int f = 0; f < NUM_DF; f++)
            if (kDPanelFader[f] != DI_FADER + DF_VOL) anchor(kDPanelFader[f], fphys_known[f], fphys[f]);
    }
    void reanchor_all() {
        for (int g = 0; g < NUM_DPAGES; g++) reanchor_knobs(g);
        reanchor_faders();
    }
    // Saved presets (preset_store.h): what load() sets, as the panel has it.
    // Not saved: the volume and MOD's INPUT knob (as in a preset: its byte
    // is in the record, a recall leaves the knob where it is), a tapped LFO
    // rate (load() clears it: the LFO follows its knob), the performance
    // pads. Tags: 1-4 knob pages SOUND, VCO 1, VCO 2, MOD; 5 faders 1-8;
    // 6 RING/WHITE/PINK; 7 REPEAT; 8 TRANSPOSE (octaves, -1..1); 9 VCO1
    // KYBD/LF; 10 S/H trigger; 11 SYNC; 12 VCO1 square; 13 VCO2 square;
    // 14 PORTAMENTO; 15 VCF TYPE.
    PS_COLD(save_fields) void save_fields(PsWriter &w) const {
        for (int g = 0; g < NUM_DPAGES; g++) w.raw((uint8_t)(1 + g), knob[g], 8);
        w.raw(5, fader, 8);
        w.u8(6, nr_src); w.u8(7, repeat); w.u8(8, transpose);
        w.u8(9, lf1); w.u8(10, sh_kbd); w.u8(11, sync); w.u8(12, sq1); w.u8(13, sq2); w.u8(14, porta);
        w.u8(15, vcf_type);
    }
    PS_COLD(recall_fields) void recall_fields(const PsReader &r) {
        dirty = true;
        const uint8_t input = knob[DPAGE_MOD][DM_INPUT];  // not part of a preset
        for (int g = 0; g < NUM_DPAGES; g++) r.bytes((uint8_t)(1 + g), knob[g], 8, 128);
        knob[DPAGE_MOD][DM_INPUT] = input;
        uint8_t f[8];
        if (r.bytes(5, f, 8, 128))
            for (int i = 0; i < 8; i++) fader[i] = f[i];  // not the volume (fader 9)
        r.u8(6, nr_src, NUM_DUO_NR); r.u8(7, repeat, NUM_DUO_REP); r.s8(8, transpose, -1, 1);
        r.flag(9, lf1); r.flag(10, sh_kbd); r.flag(11, sync); r.flag(12, sq1); r.flag(13, sq2); r.flag(14, porta);
        r.u8(15, vcf_type, NUM_DUO_TYPES);
        tap_hz = 0.0f;  // as load()
    }
    PS_COLD(recall_saved) void recall_saved(int i) {
        if (ps_saved(i)) recall_fields(ps_reader(i));
    }
    void apply_preset(int i) {
        preset = i;
        load(kDPresets[i]);
        recall_saved(i);
        reanchor_all();
        push_event(DEV_PRESET, (uint8_t)i);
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
        dirty = true;
        rhead = rtail = 0;
        for (int k = 0; k < 8; k++) { phys[k] = 0; phys_known[k] = false; }
        for (int f = 0; f < NUM_DF; f++) {
            fphys[f] = 0;
            fphys_known[f] = false;
        }
        page = DPAGE_SOUND;
        hold = pedal = false;
        bend = modwheel = 0.0f;
        for (int i = 0; i < NUM_DPERF; i++) perf[i] = 0.0f;
        for (int n = 0; n < 128; n++) down[n] = latched[n] = pedaled[n] = 0;
        last_lo = 48;
        trig = ticks = last_tap = 0;
        dice_seed = 0x6D2B79F5u;
        ev_head = ev_count = 0;
        for (int c = 0; c < 16; c++)
            for (int w = 0; w < 4; w++) unmapped_seen[c][w] = 0;
        preset = 0;
        knob[DPAGE_MOD][DM_INPUT] = 0;  // the input is off at power-on
        load(kDPresets[0]);
        recall_saved(0);
        psg.init();
        fader[DF_VOL] = kDVolumeInit;
        for (int id = 0; id < NUM_DI; id++) {
            picked[id] = id < DI_VCO1 || id >= DI_FADER;  // the SOUND page and the faders jump at power-on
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

    // ---- keys: the lowest and the highest held key
    bool is_held(int n) const { return down[n] || latched[n] || pedaled[n]; }
    int lowest() const {
        for (int n = 0; n < 128; n++) if (is_held(n)) return n;
        return -1;
    }
    int highest() const {
        for (int n = 127; n >= 0; n--) if (is_held(n)) return n;
        return -1;
    }
    void key_on(int n) {
        dirty = true;
        down[n] = 1;
        if (hold) latched[n] = 1;
        if (pedal) pedaled[n] = 1;
        trig++;  // every key depression makes a trigger [SM 2.4.8]
    }
    void key_off(int n) { down[n] = 0; dirty = true; }
    void set_hold(bool on) {
        dirty = true;
        hold = on;
        push_event(DEV_HOLD, on);
        for (int n = 0; n < 128; n++) latched[n] = on ? down[n] : 0;
    }
    void set_pedal(bool on) {
        dirty = true;
        if (on == pedal) return;
        pedal = on;
        for (int n = 0; n < 128; n++) pedaled[n] = on ? down[n] : 0;
    }
    void all_off() {
        dirty = true;
        for (int n = 0; n < 128; n++) down[n] = latched[n] = pedaled[n] = 0;
    }

    // ---- controls
    void set_page(int p, uint8_t src) {
        if (p != page) push_event(DEV_PAGE, (uint8_t)p, src);
        page = p;
        reanchor_knobs(p);
    }
    // Value id moved (from handle(), which set dirty): what follows at once.
    void moved(int id) {
        if (id == DI_SOUND + DK_LFO) tap_hz = 0.0f;  // the LFO follows its control again
    }
    void on_knob(int p, int k, uint8_t v, uint8_t cc) {
        if (p != page) set_page(p, cc);
        const int id = kDPanelKnob[p][k];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(DEV_PICKED, (uint8_t)p, (uint8_t)k, val(id));
        phys[k] = v;
        phys_known[k] = true;
        moved(id);
    }
    void on_fader(int f, uint8_t v) {
        const int id = kDPanelFader[f];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(DEV_PICKED, kDPickedFader, (uint8_t)f, val(id));
        fphys[f] = v;
        fphys_known[f] = true;
        moved(id);
    }
    void toggle(bool &x, uint8_t which) { x = !x; push_event(DEV_TOGGLE, which, x); }
    void on_button(int b) {  // fader buttons, on every message (each press)
        switch (b) {
        case DB_LF1: toggle(lf1, DT_LF1); break;
        case DB_SHTRIG: toggle(sh_kbd, DT_SHKBD); break;
        case DB_SYNC: toggle(sync, DT_SYNC); break;
        case DB_TYPE: vcf_type = vcf_type == DUO_TYPE1 ? DUO_TYPE2 : DUO_TYPE1; push_event(DEV_TYPE, (uint8_t)vcf_type); break;
        case DB_NR: nr_src = (nr_src + 1) % NUM_DUO_NR; push_event(DEV_NR, (uint8_t)nr_src); break;  // under its fader
        case DB_SQ1: toggle(sq1, DT_SQ1); break;      // under VCO1's fader
        case DB_SQ2: toggle(sq2, DT_SQ2); break;      // under VCO2's fader
        case DB_PORTA: toggle(porta, DT_PORTA); break;  // under the PORTAMENTO fader
        default: apply_preset((preset + 1) % kNumDPresets); break;  // 9: next preset
        }
    }
    void step_transpose(int d) {
        const int t = transpose + d;
        if (t < -1 || t > 1) return;
        transpose = t;
        push_event(DEV_TRANSPOSE, (uint8_t)(t + 1));
    }
    void on_tap() {
        // two taps 0.04 .. 10 s apart set the LFO's period
        const uint32_t dt = ticks - last_tap;
        if (last_tap != 0 && dt >= (uint32_t)(0.04f * kControlRate) && dt <= (uint32_t)(10.0f * kControlRate)) {
            tap_hz = kControlRate / (float)dt;
            push_event(DEV_TAP, (uint8_t)clampf(tap_hz * 10.0f, 0.0f, 255.0f));
        }
        last_tap = ticks == 0 ? 1 : ticks;
    }
    // Dice (Capture MIDI): the oscillators, the mixer and the VCF at random
    // within playable ranges; the envelopes, the VCA and the volume stay.
    uint32_t rnd() {
        dice_seed ^= dice_seed << 13;
        dice_seed ^= dice_seed >> 17;
        dice_seed ^= dice_seed << 5;
        return dice_seed;
    }
    uint8_t rnd_in(int lo, int hi) { return (uint8_t)(lo + (int)(rnd() % (uint32_t)(hi - lo + 1))); }
    void dice() {
        dirty = true;
        static const int8_t intervals[8] = {0, 0, 7, 12, -12, 5, 19, 24};
        uint8_t *v1 = knob[DPAGE_VCO1], *v2 = knob[DPAGE_VCO2], *s = knob[DPAGE_SOUND];
        v1[DV_COARSE] = 64;
        v2[DV_COARSE] = (uint8_t)(64 + (int)((float)intervals[rnd() & 7] * 63.0f / 36.0f + 0.5f));
        v2[DV_FINE] = rnd_in(54, 74);
        v1[DV_PW] = rnd_in(0, 100); v2[DV_PW] = rnd_in(0, 100);
        v1[DV_PWM] = (rnd() & 1) ? rnd_in(30, 64) : 64;
        v2[DV_FMSH] = (rnd() & 3) == 0 ? rnd_in(64, 110) : 64;
        v2[DV_FMMIX] = (rnd() & 3) == 0 ? rnd_in(0, 50) : 0;
        sync = (rnd() & 3) == 0;
        sq1 = rnd() & 1; sq2 = rnd() & 1;
        nr_src = (int)(rnd() % NUM_DUO_NR);
        fader[DF_NR] = (rnd() & 1) ? rnd_in(0, 90) : 0;
        fader[DF_V1] = rnd_in(40, 115); fader[DF_V2] = rnd_in(40, 115);
        s[DK_FREQ] = rnd_in(35, 100);
        s[DK_RES] = rnd_in(0, 70);
        s[DK_FENV] = rnd_in(64, 115);
        vcf_type = (rnd() & 1) ? DUO_TYPE2 : DUO_TYPE1;
        reanchor_all();
        push_event(DEV_DICE, 0);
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
        dirty = true;
        const uint8_t type = status & 0xF0, ch = status & 0x0F;
        if (type == 0x90 && ch == 0) {
            if (d2 > 0) key_on(d1 & 127); else key_off(d1 & 127);
        } else if (type == 0x80 && ch == 0) {
            key_off(d1 & 127);
        } else if (type == 0xB0 && ch == 0) {
            const int pc = pot_cc(d1);  // pot modes 1-3 (0..23), the page is the mode
            if (pc >= 0) on_knob(pc >> 3, pc & 7, d2, d1);
            else if (d1 >= kDPot4CC && d1 < kDPot4CC + 8) on_knob(DPAGE_MOD, d1 - kDPot4CC, d2, d1);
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
            case 102: step_transpose(-1); break;  // track <
            case 103: step_transpose(+1); break;  // track >
            case 115: set_hold(!hold); break;     // Play
            case 118: repeat = (repeat + 1) % NUM_DUO_REP; push_event(DEV_REPEAT, (uint8_t)repeat); break;  // Loop
            case 74: dice(); break;               // Capture MIDI
            case 76: on_tap(); break;             // Click
            case 77: apply_preset(0); push_event(DEV_RESET, 0); break;  // Undo
            case 104: case 105: case 106: case 107:  // free (106 + 107: the patch switch)
            case 75: case 116: case 117: break;   // Quantise, Stop, Record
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
            const DMidi mm = ring[rhead];
            __asm__ volatile("" ::: "memory");
            rhead = (uint8_t)((rhead + 1) % kDRing);
            handle(mm.s, mm.d1, mm.d2);
        }
        if (dirty) publish();
    }

    // The pitch wheel as the Odyssey-II knob: +-1 octave, a dead zone of 3 %
    // of the travel at the centre [SM 2.4.3], linear beyond it.
    static float bend_st(float w) {
        const float dz = 0.03f;
        if (w > dz) return 12.0f * (w - dz) / (1.0f - dz);
        if (w < -dz) return 12.0f * (w + dz) / (1.0f - dz);
        return 0.0f;
    }

    void publish() {
        dirty = false;
        DuoBus &B = duobus();
        const uint8_t *s = knob[DPAGE_SOUND], *v1 = knob[DPAGE_VCO1], *v2 = knob[DPAGE_VCO2], *md = knob[DPAGE_MOD];
        const float *pf = perf;
        // keys
        const int lo = lowest(), hi = highest();
        if (lo >= 0) last_lo = (uint8_t)lo;
        B.cv_lo = (float)last_lo;
        B.diff = (lo >= 0 && hi > lo) ? (float)(hi - lo) : 0.0f;
        B.gate = lo >= 0;
        B.trig = trig;
        B.glide_tau = (porta || pf[DPERF_PORTA] > 0.0f) ? d_porta(fader[DF_PORTA]) : 0.0f;
        B.transpose = 24.0f * (float)transpose;
        B.bend = bend_st(bend) - 5.0f * pf[DPERF_DOWN] + 5.0f * pf[DPERF_UP];
        B.vib = clampf(modwheel + pf[DPERF_VIB], 0.0f, 1.0f);  // up to 1 semitone
        // VCOs
        B.lf1 = lf1;
        B.lf_hz = d_lfhz(v1[DV_COARSE]);
        B.tune1 = (lf1 ? 0.0f : (float)d_coarse(v1[DV_COARSE])) + d_fine(v1[DV_FINE]);
        B.tune2 = (float)d_coarse(v2[DV_COARSE]) + d_fine(v2[DV_FINE]);
        B.fm1_sin = 0.5f * d_left(v1[DV_FMLFO]) * d_left(v1[DV_FMLFO]);  // +-1/2 octave
        B.fm1_sq = 1.5f * d_right(v1[DV_FMLFO]) * d_right(v1[DV_FMLFO]);  // +1.5 octaves
        B.fm1_sh = 2.0f * d_left(v1[DV_FMSH]) * d_left(v1[DV_FMSH]);      // +-2 octaves
        B.fm1_adsr = 9.0f * d_right(v1[DV_FMSH]) * d_right(v1[DV_FMSH]);  // +9 octaves
        B.fm2_sin = 0.5f * d_left(v2[DV_FMLFO]) * d_left(v2[DV_FMLFO]);
        B.fm2_sq = 1.5f * d_right(v2[DV_FMLFO]) * d_right(v2[DV_FMLFO]);
        B.fm2_sh = 2.0f * d_left(v2[DV_FMSH]) * d_left(v2[DV_FMSH]);
        B.fm2_adsr = 9.0f * d_right(v2[DV_FMSH]) * d_right(v2[DV_FMSH]);
        B.fm2_mix = 2.0f * d_sq(v2[DV_FMMIX]);                            // +-2 octaves per unit (assumed)
        B.pw1 = d_pw(v1[DV_PW]);
        B.pw2 = d_pw(v2[DV_PW]);
        B.pwm1_lfo = 0.15f * d_left(v1[DV_PWM]);   // +-15 %
        B.pwm1_adsr = 0.45f * d_right(v1[DV_PWM]); // 45 %
        B.pwm2_lfo = 0.15f * d_left(v2[DV_PWM]);
        B.pwm2_adsr = 0.45f * d_right(v2[DV_PWM]);
        B.sync = sync;
        // mixer
        B.nr_src = nr_src;
        B.sq1 = sq1;
        B.sq2 = sq2;
        B.lvl_nr = d_unit(fader[DF_NR]);
        B.lvl1 = d_unit(fader[DF_V1]);
        B.lvl2 = d_unit(fader[DF_V2]);
        B.input = d_input(md[DM_INPUT]);
        // S/H
        B.shm_saw1 = d_left(md[DM_SHA]);
        B.shm_sq1 = d_right(md[DM_SHA]);
        B.shm_noise = d_left(md[DM_SHB]);
        B.shm_sq2 = d_right(md[DM_SHB]);
        B.sh_kbd = sh_kbd;
        B.sh_lag = d_lag(md[DM_LAG]);
        // LFO
        B.lfo_hz = tap_hz > 0.0f ? tap_hz : d_lfohz(s[DK_LFO]);
        // VCF
        B.vcf_type = vcf_type;
        B.vcf_oct = d_freq(s[DK_FREQ]) + 4.0f * pf[DPERF_PEDAL];
        B.res = d_unit(s[DK_RES]);
        B.f_kbd = d_right(s[DK_FKBD]);
        B.f_shmix = 3.0f * d_left(s[DK_FKBD]) * d_left(s[DK_FKBD]);
        B.f_sh = 3.0f * d_left(s[DK_FSHLFO]) * d_left(s[DK_FSHLFO]) + 3.0f * pf[DPERF_SH];
        B.f_lfo = 3.0f * d_right(s[DK_FSHLFO]) * d_right(s[DK_FSHLFO]);
        B.f_ar = 10.0f * d_left(s[DK_FENV]) * d_left(s[DK_FENV]);
        B.f_adsr = 10.0f * d_right(s[DK_FENV]) * d_right(s[DK_FENV]);
        // HPF, VCA
        B.hpf_hz = d_hpf(md[DM_HPF]);
        B.vca_ar = d_left(s[DK_VCAENV]);
        B.vca_adsr = d_right(s[DK_VCAENV]);
        B.vca_gain = clampf(d_unit(s[DK_VCAGAIN]) + pf[DPERF_DRONE], 0.0f, 1.0f);
        // envelopes
        B.a_a = d_att_adsr(fader[DF_A]);
        B.a_d = d_dec_adsr(fader[DF_D]);
        B.a_s = d_unit(fader[DF_S]);
        B.a_r = d_rel_adsr(fader[DF_R]);
        B.r_a = d_att_ar(md[DM_ARA]);
        B.r_r = d_rel_ar(md[DM_ARR]);
        B.repeat = pf[DPERF_REPEAT] > 0.0f ? DUO_AREPEAT : repeat;
        B.level = 1.0f;
        // freak's Bus: the master gain (gain/vca), as every patch
        bus().master = d_sq(fader[DF_VOL]);
    }
};
#pragma GCC pop_options

}  // namespace freak

#endif
