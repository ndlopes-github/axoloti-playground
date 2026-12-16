// quartet_ctl.h: maps a Launchkey 49 MK3 (standalone mode) onto the four
// quartet voices (quartet_voice.h), after the Roland Jupiter-4. This file is
// the single source of truth for the quartet cheat sheet.
//
// Keys: POLY gives each new key the voice released longest ago, or steals
// the oldest note when all four sound; a key already sounding retriggers
// its voice. UNISON 1 puts all four voices on the last key pressed, above
// or below, spread by DETUNE: a solo (Nuno, 2026-12-14; the Jupiter-4's
// UNISON 1 takes the lowest key). A new key retriggers; releasing it glides
// back to the latest key still held, without a new attack. UNISON 2 is the
// same solo in fifths: voices A and B on the key, C and D a fifth up, each
// pair spread by DETUNE (Nuno, 2026-12-14; the JP-4's UNISON 2 shares the
// voices between keys).
// HOLD (Play) keeps the keys played while it is on. The sustain pedal (ch 1
// CC 64, down at 64 and above) keeps them while it is down: the keys down
// when it goes down and every key played until it comes up (Nuno,
// 2026-12-16: "the sustain pedal should work as such"); HOLD and the pedal
// each keep their own keys, so releasing one leaves the other's sounding.
// No arpeggiator (Nuno: the Launchkey has its own) and no delay or reverb
// (an external pedal).
// The layout follows the common ground of every patch (lib/launchkey_ctl.h;
// Nuno, 2026-12-01):
// Knobs, SOUND page (pot mode 1): LFO RATE, VCF<LFO (the LFO's depth on
//   the cutoff), VCO<LFO, VCA<LFO, LFO DELAY, ENV->VCF, LPF CUTOFF,
//   RESONANCE.
// Knobs, MOD page (pot modes 2 and 3): TRIG RATE, S&H DEPTH, FEEDBACK (the
//   loop gain, with bottom pad 2 on; two-way, q_fb), -, BEND->VCO, BEND->VCF, BEND->VCA,
//   VIBRATO (the mod wheel's depth).
// Faders 1-8: ATTACK, DECAY, SUSTAIN, RELEASE, HPF, INPUT (the audio input
// through every sounding voice's filters; not part of a preset), DETUNE
// (UNISON), PORTAMENTO time; fader 9: volume. VOLUME and INPUT (2026-12-11,
// Nuno: "slider at half would be current full volume, from half to top it
// could work as gain for input, and for synth a gain with overdrive", after
// the Jupiter-4's VCA Out Level): the lower half is the old travel (half =
// the old full), the upper half gain, even in dB, up to kQDriveMax (VOLUME:
// +18 dB into the output stage, q_out_stage in lib/quartet_voice.h) or
// kQInGainMax (INPUT: +12 dB).
// Knobs and faders pick up (Launchkey::follow): after a preset or a page
// change, a control moves its value from where it is, without a jump.
// Fader buttons (each press acts): 1 WAVE (triangle, square, pulse 1-4,
// PWM, saw, off: kQWaveNames), 2 SUB (OFF, LOW, MID, HIGH: Nuno asked for
// four levels), 3 LFO WAVE (sine, square, saw, inverted saw), 4 NOISE,
// 5 ENSEMBLE, 6 KYBD FOLLOW (10, 40, 70, 100 %), 7 ENV POLARITY,
// 8 PORTAMENTO on/off (under its time fader: Nuno, 2026-12-05), 9 next preset.
// Track < >: VCO range 32', 16', 8', 4'. Play: HOLD. Stop: VCA GATE.
// Click: tap the trigger rate. Undo: back to the power-on sound (bank 0,
// preset 1).
// Top pads: presets 1-8 of the current bank. The buttons right of the pads
// (ch 16 CC 104 / 105, as dexed's groups): the same pad in the previous /
// next bank, round; bank 0 is the built-ins, then the banks on the card,
// /quartet/*.BIN (lib/preset_banks.h; Nuno, 2026-12-11). Bottom pads:
// 4 POLY 2, 5 UNISON 2 (2026-12-03, the JP-4's other assign modes), 6 POLY
// (POLY 1), 7 UNISON (UNISON 1), 8 S&H on/off (Nuno: a switch), 1 INPUT
// BYPASS on/off (2026-12-11, Nuno: "a bypass button in order to have the
// input only controlled by the volume"; his choices: pad 1, the INPUT fader
// alone sets its level, dry stereo): the audio input skips the voices and
// goes straight out, left and right apart, at q_input(INPUT) (unity at half
// travel, up to +12 dB above), not through the Ensemble; not part of a
// preset, off at power-on. 2 FEEDBACK on/off (2026-12-11, Nuno: "a feedback
// loop ... sending the output to the input (old trick on the block,
// activated with another pad)"): each voice's output back into its own
// filter input at MOD knob 3 (QuartetVoice); part of a preset. The knob is
// two-way (2026-12-11, Nuno: "make the feedback a two-way knob"): the centre
// is off, right the loop adds (fatter, then the voice overloads; it tames
// RES), left it subtracts (thinner; it feeds RES). 3 free.
//
// MIDI arrives in another thread: midi() only queues it (one producer),
// tick() handles it in the DSP thread (one consumer), as groove_ctl.h.
// Header-only, C++11, no allocation; every type is a POD.
#ifndef QUARTET_CTL_H
#define QUARTET_CTL_H

#include <stdint.h>

#include "launchkey_ctl.h"
#include "preset_banks.h"
#include "quartet_voice.h"

namespace freak {

const int kQVoices = 4;

// What quartet_voices reads, once per block.
struct QuartetBus {
    QuartetParams P;
    bool ensemble;
    uint8_t note[kQVoices];
    bool gate[kQVoices];
    uint32_t trig[kQVoices];   // a change retriggers the voice
    float detune[kQVoices];    // semitones
    uint32_t restart;          // counts fresh keys (all keys were up): the LFO delay starts over
    float bypass_gain;         // INPUT BYPASS: the input straight out at this gain (0: off; the voices then get none)
};
static QuartetBus g_qbus;  // one per patch (the patch is one translation unit)
inline QuartetBus &qbus() { return g_qbus; }

// Knob and fader maps (v = 0..127), ranges from the Jupiter-4's spec where
// it gives one; the curves between the ends are my choice.
inline float q_unit(uint8_t v) { return (float)v * (1.0f / 127.0f); }
inline float q_sq(uint8_t v) { const float u = q_unit(v); return u * u; }
inline float q_attack(uint8_t v) { return 0.0006f * fast_exp2(12.2877124f * q_unit(v)); }  // 0.6 ms .. 3 s
inline float q_decay(uint8_t v) { return 0.014f * fast_exp2(9.48044f * q_unit(v)); }       // 14 ms .. 10 s (decay, release)
inline float q_hpf(uint8_t v) { return v == 0 ? 10.0f : 40.0f * fast_exp2(6.9657843f * q_unit(v)); }  // off; 40 Hz .. 5 kHz
inline float q_lpf(uint8_t v) { return 9.9657843f * q_unit(v); }      // lp_oct: 20 Hz .. 20 kHz at C4
inline float q_env(uint8_t v) { return 7.0f * q_unit(v); }            // octaves
// VOLUME and INPUT: the old square law over the lower half (v = 64 is the
// old 127), then even in dB up to 2^top_log2 at the top
inline float q_halfgain(uint8_t v, float top_log2) {
    if (v <= 64) { const float u = (float)v * (1.0f / 64.0f); return u * u; }
    return fast_exp2(top_log2 * (float)(v - 64) * (1.0f / 63.0f));
}
inline float q_level(uint8_t v) { return 0.35f * q_halfgain(v, 3.0f); }  // half: four voices sum to about 1; top: +18 dB (kQDriveMax)
inline float q_detune(uint8_t v) { return 0.2f * q_unit(v); }         // outer voices +-20 cents
inline float q_lfohz(uint8_t v) { return 0.1f * fast_exp2(9.6438562f * q_unit(v)); }  // 0.1 .. 80 Hz
inline float q_trighz(uint8_t v) { return fast_exp2(4.6438562f * q_unit(v)); }        // 1 .. 25 Hz
inline float q_shdepth(uint8_t v) { return 3.0f * q_unit(v); }        // octaves at S&H +-1
inline float q_input(uint8_t v) { return kQLvlInputMax * q_halfgain(v, 2.0f); }  // external input level; top: +12 dB (kQInGainMax)
// FEEDBACK, two-way: 64 (the centre) is 0, the right end +kQFbMax (the loop
// adds), the left end -kQFbMax (it subtracts); linear on each side
inline float q_fb(uint8_t v) {
    return v >= 64 ? kQFbMax * (float)(v - 64) * (1.0f / 63.0f) : -kQFbMax * (float)(64 - v) * (1.0f / 64.0f);
}

enum { QPAGE_SOUND, QPAGE_MOD, NUM_QPAGES };
// The common ground (lib/launchkey_ctl.h): SOUND knobs 1-2 the LFO's rate
// and its depth on the low-pass, 7-8 the low-pass cutoff and resonance;
// faders 1-4 the ADSR; buttons 3 LFO WAVE, 6 KYBD FOLLOW, 9 next preset.
// PORTAMENTO on/off and the effect (ENSEMBLE) swap places: the switch sits
// on button 8, under the PORTAMENTO time fader (Nuno, 2026-12-05).
enum { QK_LFORATE, QK_VCFLFO, QK_VCOLFO, QK_VCALFO, QK_LFODELAY, QK_ENV, QK_LPF, QK_RES };
enum { QM_TRIG, QM_SH, QM_FB, QM_FREE4, QM_BENDVCO, QM_BENDVCF, QM_BENDVCA, QM_VIB };
enum { QF_A, QF_D, QF_S, QF_R, QF_HPF, QF_INPUT, QF_DETUNE, QF_GLIDE, QF_VOL, NUM_QF };
// Assign modes. POLY (the JP-4 manual's POLY-1, p. 12-13: a new key takes
// the voice released longest ago, so a repeated key moves on), POLY2 (its
// POLY-2: voices fill from the first; a repeated key keeps its voice, for
// portamento). UNISON (all four on the last key pressed, up or down: the
// JP-4's UNISON-1 takes the lowest) and UNISON2 (two voices on the last key,
// two a fifth up: not the JP-4's UNISON-2, which shares the voices between
// keys); Nuno, 2026-12-14: both play as a solo, last-note priority.
enum { QMODE_POLY, QMODE_UNISON, QMODE_POLY2, QMODE_UNISON2, NUM_QMODES };
static const char *const kQModeNames[NUM_QMODES] = {"POLY 1", "UNISON 1", "POLY 2", "UNISON 2"};
enum { QEV_PAGE, QEV_WAVE, QEV_SUB, QEV_NOISE, QEV_KYBD, QEV_ENVPOL, QEV_VCAGATE, QEV_LFOWAVE,
       QEV_RANGE, QEV_MODE, QEV_HOLD, QEV_PORTA, QEV_TAP, QEV_RESET, QEV_UNMAPPED, QEV_SH,
       QEV_ENSEMBLE, QEV_PRESET, QEV_PICKED, QEV_BANK, QEV_NOBANKS, QEV_BYPASS, QEV_FEEDBACK };
const int kQName = 16;  // a preset's name, NUL included
const uint8_t kQPickedFader = 2;  // QEV_PICKED a: page 0/1 for knobs, 2 for faders

// WAVE (fader button 1) steps through TRIANGLE (the power-on wave: Nuno
// asked, 2026-12-01), SQUARE, PULSE 1-4 (widths 40, 30, 20, 10 %: the PW
// knob is gone, Nuno chose these steps), PWM (the LFO moves the width, at
// the depth of the old preset 3: kQPwmDepth), SAW, OFF, and round again.
enum { QWS_TRI, QWS_SQUARE, QWS_P1, QWS_P2, QWS_P3, QWS_P4, QWS_PWM, QWS_SAW, QWS_OFF, NUM_QWS };
static const uint8_t kQWsWave[NUM_QWS] = {QW_TRI, QW_SQUARE, QW_PULSE, QW_PULSE, QW_PULSE, QW_PULSE, QW_PWM, QW_SAW, QW_OFF};
static const float kQWsWidth[NUM_QWS] = {0.5f, 0.5f, 0.4f, 0.3f, 0.2f, 0.1f, 0.5f, 0.5f, 0.5f};
const float kQPwmDepth = 0.7f;  // PWM: width 0.5 - 0.225 depth (1 + lfo), so 0.5 .. 0.185
static const char *const kQWaveNames[NUM_QWS] = {"TRIANGLE", "SQUARE", "PULSE 1 (40 %)", "PULSE 2 (30 %)", "PULSE 3 (20 %)", "PULSE 4 (10 %)", "PWM", "SAW", "OFF"};
static const char *const kQLfoNames[NUM_QL] = {"SINE", "SQUARE", "SAW", "INVERTED SAW"};
static const char *const kQRangeNames[4] = {"32'", "16'", "8'", "4'"};
static const char *const kQKybdNames[4] = {"10%", "40%", "70%", "100%"};
static const char *const kQSubNames[4] = {"OFF", "LOW", "MID", "HIGH"};
static const float kQKybd[4] = {0.1f, 0.4f, 0.7f, 1.0f};

// Presets: switches, the two knob pages, faders 1-8 (not the volume).
// 1 is the test sound Nuno liked (2026-11-13); 2-8 are set from the
// parameter meanings, not tuned by ear. 2, sweep pad: a 1.5 s attack opens
// the cutoff 4 octaves from 244 Hz at RESONANCE 0.6, a 0.3 Hz LFO moves it
// half an octave.
enum { QP_SUB = 1 /* sub at MID */, QP_NOISE = 2, QP_ENVINV = 4, QP_VCAGATE = 8, QP_PORTA = 16, QP_ENSEMBLE = 32, QP_SH = 64, QP_FEEDBACK = 128 };
struct QuartetPreset {
    const char *name;
    uint8_t wave, kybd, lfo_wave, range, mode, flags;
    uint8_t knob[NUM_QPAGES][8];
    uint8_t fader[8];
};
// wave: a wave step (QWS_*)
// knob[SOUND]: lfo rate, vcf<lfo, vco<lfo, vca<lfo, lfo delay, env->vcf, lpf cutoff, resonance
// knob[MOD]:   trig rate, s&h depth, feedback (64: off), -, bend->vco, bend->vcf, bend->vca, vibrato
// fader:       attack, decay, sustain, release, hpf, (input: not part of a preset), detune, portamento time
static const QuartetPreset kQPresets[] = {
    {"power-on chord", QWS_TRI, 1, QL_SINE, 2, QMODE_POLY, QP_PORTA,
     {{50, 30, 0, 0, 0, 50, 80, 26}, {60, 64, 64, 0, 21, 0, 0, 60}},
     {10, 70, 90, 60, 0, 0, 40, 30}},
    {"sweep pad", QWS_SAW, 1, QL_SINE, 2, QMODE_POLY, QP_PORTA | QP_SUB | QP_ENSEMBLE,
     {{21, 45, 0, 0, 0, 73, 46, 65}, {60, 64, 64, 0, 21, 0, 0, 60}},
     {117, 96, 76, 90, 0, 0, 40, 30}},
    {"pwm strings", QWS_PWM, 1, QL_SINE, 2, QMODE_POLY, QP_PORTA | QP_ENSEMBLE,
     {{37, 0, 0, 0, 0, 20, 95, 13}, {60, 64, 64, 0, 21, 0, 0, 60}},
     {103, 83, 114, 86, 20, 0, 40, 20}},
    {"unison lead", QWS_SAW, 2, QL_SINE, 2, QMODE_UNISON, QP_PORTA,
     {{76, 0, 18, 0, 31, 45, 70, 49}, {60, 64, 64, 0, 21, 0, 0, 60}},
     {10, 75, 75, 60, 0, 0, 60, 40}},
    {"s&h burble", QWS_SAW, 1, QL_SINE, 2, QMODE_POLY, QP_PORTA | QP_SUB | QP_SH,
     {{70, 0, 0, 0, 0, 30, 70, 86}, {82, 80, 64, 0, 21, 0, 0, 60}},
     {10, 70, 110, 50, 0, 0, 40, 30}},
    {"pluck bass", QWS_SAW, 1, QL_SINE, 1, QMODE_POLY, QP_SUB,
     {{70, 0, 0, 0, 0, 90, 45, 66}, {60, 64, 64, 0, 21, 0, 0, 60}},
     {0, 56, 0, 51, 0, 0, 40, 30}},
    {"resonance keys", QWS_OFF, 3, QL_SINE, 2, QMODE_POLY, QP_PORTA,
     {{70, 0, 0, 0, 0, 0, 47, 110}, {60, 64, 64, 0, 21, 0, 0, 60}},
     {5, 70, 127, 60, 0, 0, 40, 30}},
    {"gate stabs", QWS_SAW, 1, QL_SINE, 2, QMODE_POLY, QP_VCAGATE | QP_ENVINV,
     {{70, 0, 0, 0, 0, 54, 85, 55}, {60, 64, 64, 0, 21, 0, 0, 60}},
     {18, 62, 0, 38, 0, 0, 40, 30}},
};
const int kNumQPresets = sizeof(kQPresets) / sizeof(kQPresets[0]);
const uint8_t kQVolumeInit = 50;  // the old 100's level (-0.14 dB): VOLUME's half is the old full

struct QEvent { uint8_t type, a, b, c; };
struct QMidi { uint8_t s, d1, d2, pad_; };
const int kQRing = 64;
const int kQEvents = 8;

#pragma GCC push_options
#pragma GCC optimize("Os")
struct QuartetCtl {
    QMidi ring[kQRing];
    volatile uint8_t rhead, rtail;
    uint8_t knob[NUM_QPAGES][8];
    bool picked[NUM_QPAGES][8];
    int16_t anchor_phys[NUM_QPAGES][8];
    uint8_t anchor_val[NUM_QPAGES][8];
    uint8_t phys[8];
    bool phys_known[8];
    uint8_t fader[NUM_QF];
    bool fpicked[NUM_QF];
    int16_t fanchor_phys[NUM_QF];
    uint8_t fanchor_val[NUM_QF];
    uint8_t fphys[NUM_QF];
    bool fphys_known[NUM_QF];
    int page, preset, wave, kybd, lfo_wave, range, mode;
    int sub;                    // sub level 0..3 (kQSubLevels)
    bool noise, env_inv, vca_gate, hold, porta, ensemble, sh_on;
    bool pedal;                 // the sustain pedal is down (CC 64 >= 64)
    bool bypass;                // INPUT BYPASS (bottom pad 1): not part of a preset
    bool fb_on;                 // FEEDBACK (bottom pad 2), at MOD knob 3: part of a preset
    float bend, modwheel, tap_hz;
    // A key sounds while it is down, latched (by HOLD) or pedaled (by the
    // pedal). latched is nonzero only while hold, pedaled only while pedal.
    uint8_t down[128], latched[128], pedaled[128];
    uint32_t kstamp[128];       // when each key went down (UNISON modes: the latest held key sounds)
    int held;                   // the keys n with is_held(n)
    uint8_t vnote[kQVoices];
    bool vgate[kQVoices];
    uint32_t vtrig[kQVoices], vstamp[kQVoices];  // stamp: last note-on or release
    int unison_note;            // -1: none
    uint32_t ticks, stamp, restart, last_tap;
    QEvent events[kQEvents];
    uint8_t ev_head, ev_count;
    uint32_t unmapped_seen[16][4];
    PsGesture psg;              // Device Lock / Select + a preset pad (preset_store.h)
    char name[kQName];          // the preset's name (built-in, shipped or saved), NUL-padded
    int bank;                   // the store's bank (lib/preset_banks.h): 0 the built-ins
    int bank_pend, pend_preset; // a switch waiting for the writer (-1: none), and the pad it lands on

    void push_event(uint8_t type, uint8_t a, uint8_t b = 0, uint8_t c = 0) {
        if (ev_count == kQEvents) return;
        QEvent &e = events[(ev_head + ev_count) % kQEvents];
        e.type = type; e.a = a; e.b = b; e.c = c;
        ev_count++;
    }
    bool pop_event(QEvent &e) {
        if (ev_count == 0) return false;
        e = events[ev_head];
        ev_head = (uint8_t)((ev_head + 1) % kQEvents);
        ev_count--;
        return true;
    }

    // ---- presets and pickup
    void load(const QuartetPreset &p) {
        for (int g = 0; g < NUM_QPAGES; g++)
            for (int k = 0; k < 8; k++) knob[g][k] = p.knob[g][k];
        for (int f = 0; f < 8; f++)
            if (f != QF_INPUT) fader[f] = p.fader[f];  // INPUT, like the volume, is not part of a preset
        wave = p.wave; kybd = p.kybd; lfo_wave = p.lfo_wave; range = p.range;
        sub = (p.flags & QP_SUB) ? 2 : 0; noise = p.flags & QP_NOISE; env_inv = p.flags & QP_ENVINV;
        vca_gate = p.flags & QP_VCAGATE; porta = p.flags & QP_PORTA;
        ensemble = p.flags & QP_ENSEMBLE; sh_on = p.flags & QP_SH; fb_on = p.flags & QP_FEEDBACK;
        tap_hz = 0.0f;
        int n = 0;
        for (; p.name[n] && n < kQName - 1; n++) name[n] = p.name[n];
        for (; n < kQName; n++) name[n] = 0;
        set_mode(p.mode);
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
            if (f == QF_INPUT) continue;
            const int d = (int)fphys[f] - (int)fader[f];
            fpicked[f] = fphys_known[f] && d >= -2 && d <= 2;
            fanchor_phys[f] = fphys_known[f] ? fphys[f] : -1;
            fanchor_val[f] = fader[f];
        }
    }
    // Saved presets (preset_store.h): what load() sets, as the panel has it,
    // with the sub at its four levels (a built-in has two). Not saved: the
    // INPUT fader and the volume (as in a preset), a tapped trigger rate.
    // Tags: 1-2 knob pages, 3 faders, 4 wave, 5 kybd, 6 lfo wave, 7 range,
    // 8 mode, 9 sub, 10-15 noise, env inv, vca gate, porta, ensemble, s&h,
    // 16 the name (16 bytes, NUL-padded; 2026-12-11, for the banks: the log
    // names what a pad recalls; a save keeps the name of what was recalled).
    PS_COLD(save_fields) void save_fields(PsWriter &w) const {
        for (int g = 0; g < NUM_QPAGES; g++) w.raw((uint8_t)(1 + g), knob[g], 8);
        w.raw(3, fader, 8);
        w.u8(4, wave); w.u8(5, kybd); w.u8(6, lfo_wave); w.u8(7, range); w.u8(8, mode); w.u8(9, sub);
        w.u8(10, noise); w.u8(11, env_inv); w.u8(12, vca_gate); w.u8(13, porta); w.u8(14, ensemble); w.u8(15, sh_on);
        w.u8(17, fb_on);
        w.raw(16, name, kQName);
    }
    PS_COLD(recall_fields) void recall_fields(const PsReader &r) {
        for (int g = 0; g < NUM_QPAGES; g++) r.bytes((uint8_t)(1 + g), knob[g], 8, 128);
        uint8_t f[8];
        if (r.bytes(3, f, 8, 128))
            for (int i = 0; i < 8; i++)
                if (i != QF_INPUT) fader[i] = f[i];
        r.u8(4, wave, NUM_QWS); r.u8(5, kybd, 4); r.u8(6, lfo_wave, NUM_QL); r.u8(7, range, 4); r.u8(9, sub, 4);
        r.flag(10, noise); r.flag(11, env_inv); r.flag(12, vca_gate); r.flag(13, porta); r.flag(14, ensemble);
        r.flag(15, sh_on);
        // a save without tag 17 (before 2026-12-11) keeps the built-in's
        // FEEDBACK (off), and its MOD knob 3, then free (0), is centred: 0
        // would be the two-way knob's full subtracting loop at the pad
        if (!r.flag(17, fb_on)) knob[QPAGE_MOD][QM_FB] = 64;
        int m = mode;
        if (r.u8(8, m, NUM_QMODES)) set_mode(m);
        char nm[kQName];  // printable ASCII, NUL-padded, else ignored
        if (r.bytes(16, (uint8_t *)nm, kQName, 127)) {
            bool ok = nm[kQName - 1] == 0;
            for (int i = 0; i < kQName && ok; i++) ok = nm[i] == 0 || (nm[i] >= 32 && (i == 0 || nm[i - 1] != 0));
            if (ok)
                for (int i = 0; i < kQName; i++) name[i] = nm[i];
        }
    }
    PS_COLD(recall_saved) void recall_saved(int i) {
        if (ps_saved(i)) recall_fields(ps_reader(i));
    }
    // Slot i of a bank on the card, under its save (lib/preset_banks.h).
    PS_COLD(recall_shipped) void recall_shipped(int i) {
        PsReader r;
        if (pb_shipped(i, r)) recall_fields(r);
    }
    void apply_preset(int i) {
        preset = i;
        load(kQPresets[i]);
        recall_shipped(i);
        recall_saved(i);
        for (int g = 0; g < NUM_QPAGES; g++) reanchor_knobs(g);
        reanchor_faders();
        push_event(QEV_PRESET, (uint8_t)i, (uint8_t)bank);
    }
    // A preset pad: recall, or with Device Lock held save the panel there,
    // with Device Select give the slot its built-in back.
    PS_COLD(preset_pad) void preset_pad(int i) {
        const int g = psg.take(ticks);
        if (bank_pend >= 0) { pend_preset = i; return; }  // a bank switch waits: it lands here
        if (g == PSG_SAVE) {
            if (ps_save(*this, i)) preset = i;
            return;
        }
        if (g == PSG_RESTORE) ps_clear(i);
        apply_preset(i);
    }
    // Banks (lib/preset_banks.h): go to bank b (0 .. count) on pad p. The
    // store switches only when the writer has written every change (about
    // 80 ms after a save): until then the switch waits, and tick() finishes
    // it.
    PS_COLD(go_bank) void go_bank(int b, int p) {
        if (b < 0 || b > pbanks().count) return;
        bank_pend = b;
        pend_preset = p;
        finish_bank();
    }
    PS_COLD(finish_bank) void finish_bank() {
        if (bank_pend < 0 || !pb_select(bank_pend)) return;
        const bool moved = bank != bank_pend;
        bank = bank_pend;
        bank_pend = -1;
        if (moved) push_event(QEV_BANK, (uint8_t)bank);
        apply_preset(pend_preset);
    }
    // The buttons right of the pads: the same pad in the previous / next
    // bank, round (bank 0 the built-ins).
    PS_COLD(step_bank) void step_bank(int dir) {
        const int n = pbanks().count + 1;
        if (n == 1) { push_event(QEV_NOBANKS, 0); return; }
        const int from = bank_pend >= 0 ? bank_pend : bank;
        go_bank(((from + dir) % n + n) % n, bank_pend >= 0 ? pend_preset : preset);
    }

    void init() {
        rhead = rtail = 0;
        for (int k = 0; k < 8; k++) { phys[k] = 0; phys_known[k] = false; }
        for (int f = 0; f < NUM_QF; f++) {
            fphys[f] = 0;
            fphys_known[f] = false;
            fpicked[f] = true;  // power-on: faders jump
            fanchor_phys[f] = -1;
        }
        page = QPAGE_SOUND;
        mode = QMODE_POLY;
        hold = pedal = false;
        bend = modwheel = 0.0f;
        for (int n = 0; n < 128; n++) { down[n] = latched[n] = pedaled[n] = 0; kstamp[n] = 0; }
        held = 0;
        for (int i = 0; i < kQVoices; i++) {
            vnote[i] = 60; vgate[i] = false; vtrig[i] = 0; vstamp[i] = 0;
        }
        unison_note = -1;
        ticks = stamp = restart = last_tap = 0;
        ev_head = ev_count = 0;
        for (int c = 0; c < 16; c++)
            for (int w = 0; w < 4; w++) unmapped_seen[c][w] = 0;
        bank_pend = -1;
        pend_preset = 0;
        pb_select(0);  // power-on is bank 0 (on the board nothing is loaded yet: a no-op)
        bank = pbanks().cur;
        preset = 0;
        load(kQPresets[0]);
        recall_shipped(0);
        recall_saved(0);
        psg.init();
        fader[QF_VOL] = kQVolumeInit;
        fader[QF_INPUT] = 0;  // the external input starts closed
        bypass = false;
        for (int g = 0; g < NUM_QPAGES; g++)
            for (int k = 0; k < 8; k++) {
                picked[g][k] = (g == QPAGE_SOUND);  // power-on page: knobs jump
                anchor_phys[g][k] = -1;
                anchor_val[g][k] = knob[g][k];
            }
        for (int f = 0; f < NUM_QF; f++) fanchor_val[f] = fader[f];
        publish();
    }

    // ---- MIDI in: queued here, handled in tick()
    void midi(uint8_t s, uint8_t d1, uint8_t d2) {
        const uint8_t next = (uint8_t)((rtail + 1) % kQRing);
        if (next == rhead) return;  // full: drop
        ring[rtail].s = s; ring[rtail].d1 = d1; ring[rtail].d2 = d2;
        __asm__ volatile("" ::: "memory");
        rtail = next;
    }

    // ---- keys
    bool is_held(int n) const { return down[n] || latched[n] || pedaled[n]; }
    // The held key (down, latched or pedaled) pressed last, -1 with none: the UNISON
    // modes' note. kstamp grows with every press (++stamp), so the newest
    // press has the largest stamp; ties cannot occur.
    int latest_held() const {
        int best = -1;
        for (int n = 0; n < 128; n++)
            if (is_held(n) && (best < 0 || kstamp[n] > kstamp[best])) best = n;
        return best;
    }
    // UNISON2's upper pair: a fifth (7 semitones, equal-tempered) above n,
    // or a fourth below (n - 5, the same pitch class) where n + 7 > 127.
    static int fifth_of(int n) { return n + 7 <= 127 ? n + 7 : n - 5; }
    void voice_on(int i, int n) {
        vnote[i] = (uint8_t)n; vgate[i] = true; vtrig[i]++; vstamp[i] = ++stamp;
    }
    void voice_off(int i) { if (vgate[i]) { vgate[i] = false; vstamp[i] = ++stamp; } }
    // The UNISON modes: every voice to key n (UNISON2: C and D a fifth up),
    // with a new attack if retrig, else legato (the gates stay on, the pitch
    // glides with PORTA); n < 0 releases them all.
    void unison_to(int n, bool retrig) {
        unison_note = n;
        for (int i = 0; i < kQVoices; i++) {
            if (n < 0) { voice_off(i); continue; }
            vnote[i] = (uint8_t)(mode == QMODE_UNISON2 && i >= kQVoices / 2 ? fifth_of(n) : n);
            vgate[i] = true;
            if (retrig) { vtrig[i]++; vstamp[i] = ++stamp; }
        }
    }
    bool unison_mode() const { return mode == QMODE_UNISON || mode == QMODE_UNISON2; }
    void key_on(int n) {
        if (held == 0) restart++;
        if (!is_held(n)) held++;
        down[n] = 1;
        kstamp[n] = ++stamp;
        if (hold) latched[n] = 1;
        if (pedal) pedaled[n] = 1;
        if (unison_mode()) { unison_to(n, true); return; }  // the last key, up or down, with a new attack
        for (int i = 0; i < kQVoices; i++)
            if (vgate[i] && vnote[i] == n) { voice_on(i, n); return; }
        int best = -1;
        if (mode == QMODE_POLY2) {
            for (int i = 0; i < kQVoices && best < 0; i++)  // the first free voice, from A
                if (!vgate[i]) best = i;
        } else {
            for (int i = 0; i < kQVoices; i++)  // the voice released longest ago
                if (!vgate[i] && (best < 0 || vstamp[i] < vstamp[best])) best = i;
        }
        if (best < 0)
            for (int i = 0; i < kQVoices; i++)  // all sound: the oldest note
                if (best < 0 || vstamp[i] < vstamp[best]) best = i;
        voice_on(best, n);
    }
    void key_off(int n) {
        if (!down[n]) return;
        down[n] = 0;
        if (latched[n] || pedaled[n]) return;  // HOLD or the pedal keeps it
        held--;
        release_unheld();
    }
    void recount_held() {
        held = 0;
        for (int n = 0; n < 128; n++) held += is_held(n);
    }
    // release whatever no longer has a key (or HOLD or the pedal) behind it
    void release_unheld() {
        if (unison_mode()) {  // back to the latest key still held, legato (none: release)
            const int l = latest_held();
            if (l != unison_note) unison_to(l, false);
            return;
        }
        for (int i = 0; i < kQVoices; i++)
            if (vgate[i] && !is_held(vnote[i])) voice_off(i);
    }
    void set_hold(bool on) {
        hold = on;
        push_event(QEV_HOLD, on);
        if (on) {
            for (int n = 0; n < 128; n++) latched[n] = down[n];
            return;
        }
        for (int n = 0; n < 128; n++) latched[n] = 0;
        recount_held();  // the keys down or pedaled
        release_unheld();
    }
    // The sustain pedal. Only a change acts: a continuous pedal sends many
    // values on one side of 64, and re-taking the keys down at each would
    // drop the keys it keeps. Going down it takes the keys down (pedaled was
    // all 0, so held is unchanged); coming up it lets go of what neither a
    // key nor HOLD still holds.
    void set_pedal(bool on) {
        if (on == pedal) return;
        pedal = on;
        for (int n = 0; n < 128; n++) pedaled[n] = on ? down[n] : 0;
        if (on) return;
        recount_held();
        release_unheld();
    }
    void set_mode(int m) {
        if (m == mode) return;
        mode = m;
        push_event(QEV_MODE, (uint8_t)m);
        for (int i = 0; i < kQVoices; i++) voice_off(i);
        unison_note = -1;
        if (unison_mode()) {
            unison_to(latest_held(), true);
        } else {
            int i = 0;
            for (int n = 0; n < 128 && i < kQVoices; n++)
                if (is_held(n)) voice_on(i++, n);
        }
    }
    void all_off() {
        for (int n = 0; n < 128; n++) down[n] = latched[n] = pedaled[n] = 0;
        held = 0;
        release_unheld();
    }

    // ---- controls
    void set_page(int p, uint8_t src) {
        if (p != page) push_event(QEV_PAGE, (uint8_t)p, src);
        page = p;
        reanchor_knobs(p);
    }
    void on_knob(int k, uint8_t v) {
        const int p = page;
        if (Launchkey::follow(knob[p][k], picked[p][k], anchor_phys[p][k], anchor_val[p][k], v))
            push_event(QEV_PICKED, (uint8_t)p, (uint8_t)k, knob[p][k]);
        phys[k] = v;
        phys_known[k] = true;
        if (p == QPAGE_MOD && k == QM_TRIG) tap_hz = 0.0f;
    }
    // Knob CC from pot mode p (pot_cc): 1 = SOUND, 2 and 3 = MOD.
    void on_pot(int pc, uint8_t v, uint8_t cc) {
        const int pg = (pc >> 3) == POT_SOUND ? QPAGE_SOUND : QPAGE_MOD;
        if (pg != page) set_page(pg, cc);
        on_knob(pc & 7, v);
    }
    void on_fader(int f, uint8_t v) {
        if (Launchkey::follow(fader[f], fpicked[f], fanchor_phys[f], fanchor_val[f], v))
            push_event(QEV_PICKED, kQPickedFader, (uint8_t)f, fader[f]);
        fphys[f] = v;
        fphys_known[f] = true;
    }
    void on_button(int b) {  // fader buttons, on every message (each press)
        switch (b) {
        case 0: wave = (wave + 1) % NUM_QWS; push_event(QEV_WAVE, (uint8_t)wave); break;
        case 1: sub = (sub + 1) % 4; push_event(QEV_SUB, (uint8_t)sub); break;
        case 2: lfo_wave = (lfo_wave + 1) % NUM_QL; push_event(QEV_LFOWAVE, (uint8_t)lfo_wave); break;
        case 3: noise = !noise; push_event(QEV_NOISE, noise); break;
        case 4: ensemble = !ensemble; push_event(QEV_ENSEMBLE, ensemble); break;
        case 5: kybd = (kybd + 1) % 4; push_event(QEV_KYBD, (uint8_t)kybd); break;
        case 6: env_inv = !env_inv; push_event(QEV_ENVPOL, env_inv); break;
        case 7: porta = !porta; push_event(QEV_PORTA, porta); break;  // under fader 8, its time
        default: apply_preset((preset + 1) % kNumQPresets); break;  // 9: next preset
        }
    }
    void step_range(int d) {
        const int r = range + d;
        if (r < 0 || r > 3) return;
        range = r;
        push_event(QEV_RANGE, (uint8_t)range);
    }
    void on_tap() {
        // two taps 40 ms .. 1 s apart set the trigger rate (25 .. 1 Hz)
        const uint32_t dt = ticks - last_tap;
        if (last_tap != 0 && dt >= (uint32_t)(0.04f * kControlRate) && dt <= (uint32_t)kControlRate) {
            tap_hz = clampf(kControlRate / (float)dt, 1.0f, 25.0f);
            push_event(QEV_TAP, (uint8_t)(tap_hz + 0.5f));
        }
        last_tap = ticks == 0 ? 1 : ticks;
    }
    void unmapped(uint8_t ch, uint8_t num, uint8_t v) {
        uint32_t &w = unmapped_seen[ch][num >> 5];
        const uint32_t bit = 1u << (num & 31);
        if (w & bit) return;
        w |= bit;
        push_event(QEV_UNMAPPED, (uint8_t)(ch + 1), num, v);
    }

    void handle(uint8_t status, uint8_t d1, uint8_t d2) {
        const uint8_t type = status & 0xF0, ch = status & 0x0F;
        if (type == 0x90 && ch == 0) {
            if (d2 > 0) key_on(d1 & 127); else key_off(d1 & 127);
        } else if (type == 0x80 && ch == 0) {
            key_off(d1 & 127);
        } else if (type == 0xB0 && ch == 0) {
            const int pc = pot_cc(d1);
            if (pc >= 0) on_pot(pc, d2, d1);                     // pot mode = page
            else if (d1 >= 71 && d1 <= 79) on_fader(d1 - 71, d2);
            else if (d1 >= 11 && d1 <= 19) on_button(d1 - 11);  // each press acts
            else if (d1 == 1) modwheel = q_unit(d2);
            else if (d1 == 64) set_pedal(d2 >= 64);            // the sustain pedal
            else if (d1 == 123 || d1 == 120) all_off();
            else unmapped(ch, d1, d2);
        } else if (type == 0xE0 && ch == 0) {
            bend = clampf(((float)(((int)d2 << 7) | d1) - 8192.0f) / 8191.0f, -1.0f, 1.0f);
        } else if (type == 0x90 && ch == 9 && d2 > 0) {
            if (d1 >= 40 && d1 <= 43) preset_pad(d1 - 40);          // top pads 1-4
            else if (d1 >= 48 && d1 <= 51) preset_pad(d1 - 44);     // top pads 5-8
            else if (d1 == 39) set_mode(QMODE_POLY2);               // bottom pad 4
            else if (d1 == 44) set_mode(QMODE_UNISON2);             // bottom pad 5
            else if (d1 == 45) set_mode(QMODE_POLY);                // bottom pad 6
            else if (d1 == 46) set_mode(QMODE_UNISON);              // bottom pad 7
            else if (d1 == 47) { sh_on = !sh_on; push_event(QEV_SH, sh_on); }  // bottom pad 8
            else if (d1 == 36) { bypass = !bypass; push_event(QEV_BYPASS, bypass); }  // bottom pad 1
            else if (d1 == 37) { fb_on = !fb_on; push_event(QEV_FEEDBACK, fb_on); }  // bottom pad 2
        } else if (type == 0xB0 && ch == 15 && psg.cc(d1, d2, ticks)) {
            // Device Select / Lock, press and release: armed for a preset pad
        } else if (type == 0xB0 && ch == 15 && d2 > 0) {
            switch (d1) {
            case 102: step_range(-1); break;   // track <
            case 103: step_range(+1); break;   // track >
            case 115: set_hold(!hold); break;  // Play
            case 116: vca_gate = !vca_gate; push_event(QEV_VCAGATE, vca_gate); break;  // Stop
            case 76: on_tap(); break;          // Click
            case 77: go_bank(0, 0); push_event(QEV_RESET, 0); break;  // Undo: bank 0, preset 1
            case 104: step_bank(-1); break;    // button right of the pads, upper
            case 105: step_bank(+1); break;    // button right of the pads, lower
            case 106: case 107:                // the patch switch
            case 74: case 75: case 117: case 118: break;
            default: unmapped(ch, d1, d2);
            }
        }
    }

    // Once per block: MIDI in, then the bus.
    void tick() {
        ticks++;
        while (rhead != rtail) {
            const QMidi m = ring[rhead];
            __asm__ volatile("" ::: "memory");
            rhead = (uint8_t)((rhead + 1) % kQRing);
            handle(m.s, m.d1, m.d2);
        }
        if (bank_pend >= 0) finish_bank();
        publish();
    }

    void publish() {
        QuartetBus &b = qbus();
        QuartetParams &P = b.P;
        const uint8_t *s = knob[QPAGE_SOUND], *m = knob[QPAGE_MOD];
        P.wave = kQWsWave[wave];
        P.pw = kQWsWidth[wave];
        P.pwm = kQPwmDepth;
        P.sub = kQSubLevels[sub & 3];
        P.noise = noise;
        P.range = range - 2;
        P.hp_hz = q_hpf(fader[QF_HPF]);
        P.lp_oct = q_lpf(s[QK_LPF]);
        P.res = q_unit(s[QK_RES]);
        P.env_vcf = q_env(s[QK_ENV]);
        P.env_inv = env_inv;
        P.kybd = kQKybd[kybd];
        P.vco_lfo = 12.0f * q_sq(s[QK_VCOLFO]);
        P.vcf_lfo = 4.0f * q_sq(s[QK_VCFLFO]);
        P.vca_lfo = q_unit(s[QK_VCALFO]);
        P.sh_vcf = sh_on ? q_shdepth(m[QM_SH]) : 0.0f;
        P.a = q_attack(fader[QF_A]);
        P.d = q_decay(fader[QF_D]);
        P.s = q_unit(fader[QF_S]);
        P.r = q_decay(fader[QF_R]);
        P.vca_gate = vca_gate;
        P.glide = porta ? 2.0f * q_sq(fader[QF_GLIDE]) : 0.0f;
        P.bend_st = bend * 12.0f * q_unit(m[QM_BENDVCO]);
        P.bend_oct = bend * 2.0f * q_unit(m[QM_BENDVCF]);
        P.bend_db = bend * 12.0f * q_unit(m[QM_BENDVCA]);
        P.vib = modwheel * q_unit(m[QM_VIB]);
        P.lfo_hz = q_lfohz(s[QK_LFORATE]);
        P.lfo_wave = lfo_wave;
        P.lfo_delay = 10.0f * q_sq(s[QK_LFODELAY]);
        P.trig_hz = tap_hz > 0.0f ? tap_hz : q_trighz(m[QM_TRIG]);
        P.level = q_level(fader[QF_VOL]);
        P.fb = fb_on ? q_fb(m[QM_FB]) : 0.0f;
        P.input = bypass ? 0.0f : q_input(fader[QF_INPUT]);  // bypassed: the voices get no input
        b.bypass_gain = bypass ? q_input(fader[QF_INPUT]) : 0.0f;
        b.ensemble = ensemble;
        // DETUNE spreads the voices that share a key: UNISON's four, UNISON2's
        // two pairs (the key's and the fifth's, each at +-1/2)
        static const float spread[kQVoices] = {-1.0f, -1.0f / 3.0f, 1.0f / 3.0f, 1.0f};
        static const float pairs[kQVoices] = {-0.5f, 0.5f, -0.5f, 0.5f};
        const bool four = mode == QMODE_UNISON;
        const bool two = mode == QMODE_UNISON2;
        const float d = (four || two) ? q_detune(fader[QF_DETUNE]) : 0.0f;
        for (int i = 0; i < kQVoices; i++) {
            b.note[i] = vnote[i];
            b.gate[i] = vgate[i];
            b.trig[i] = vtrig[i];
            b.detune[i] = d * (two ? pairs[i] : spread[i]);
        }
        b.restart = restart;
    }
};
#pragma GCC pop_options

}  // namespace freak

#endif
