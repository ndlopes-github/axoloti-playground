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
// The panel (2026-12-18, Nuno: "Switch sliders with Pots": the ADSR, "which
// I use less", on knobs; "LFO speed, LFO depth, filter cutoff, resonance"
// on faders 1-4, which are played; then "detune slider should become a pot,
// LFO>VCO pot should become a slider"; INPUT and the volume the last two
// faders). It departs from the common ground of lib/launchkey_ctl.h, and is
// meant to become the new common ground of every patch later (Nuno,
// 2026-12-18). Which physical control moves which value: kQPanelKnob,
// kQPanelFader (the values keep the groups they had before, so presets and
// saves keep their meaning).
// Knobs, SOUND page (pot mode 1): ATTACK, DECAY, SUSTAIN, RELEASE, DETUNE
//   (UNISON), VCA<LFO, LFO DELAY, ENV->VCF.
// Knobs, MOD page (pot modes 2 and 3): TRIG RATE, S&H DEPTH, FEEDBACK (the
//   loop gain, with bottom pad 2 on; two-way, q_fb), DRIFT (each voice wanders
//   in pitch, up to +-3 cents; 0 in every preset: 2026-12-28), BEND->VCO,
//   BEND->VCF, BEND->VCA, VIBRATO (the mod wheel's depth).
// Faders 1-9: LFO RATE, VCF<LFO (the LFO's depth on the cutoff), LPF
// CUTOFF, RESONANCE, HPF, VCO<LFO, PORTAMENTO time, INPUT (the audio input;
// not part of a preset), VOLUME.
// Ranges (2026-12-18, Nuno: "small changes in cutoff, resonance or LFO
// depth produce a very big difference in sound, the variation ranges (at
// right end) should be limited"): the cutoff's top is 10 kHz at C4 (was 20
// kHz), the resonance is even in dB of its emphasis below self-oscillation
// over 0-119, and 120-127 self-oscillate (q_resk), VCF<LFO reaches +-1.5 octaves (was 4). The
// measurements behind them: tests/test_quartet.cpp test_ranges.
// VOLUME and INPUT (2026-12-11, after the Jupiter-4's VCA Out Level; the
// split moved 2026-12-18, Nuno: "gain only at 120-127 midi cc range (0-119
// should be volume without gain)"): 0-119 the volume, unity at 119
// (kQUnity), 120-127 gain, even in dB, up to kQDriveMax (VOLUME: +18 dB
// into the output stage, q_out_stage in lib/quartet_voice.h) or
// kQInGainMax (INPUT: +12 dB).
// Knobs and faders pick up (Launchkey::follow): after a preset or a page
// change, a control moves its value from where it is, without a jump.
// Fader buttons (each press acts): 1 LFO WAVE (sine, square, saw, inverted
// saw; under LFO RATE: Nuno, 2026-12-18), 2 SUB (OFF, LOW, MID, HIGH: Nuno
// asked for four levels), 3 WAVE (triangle, square, pulse 40, 20, 10 %, PWM,
// saw, off: kQWaveNames), 4 NOISE,
// 5 ENSEMBLE, 6 KYBD FOLLOW (10, 40, 70, 100 %), 7 PORTAMENTO on/off (under
// its time fader: Nuno, 2026-12-05), 8 ENV POLARITY, 9 next preset.
// Track < >: VCO range 32', 16', 8', 4'. Play: HOLD. Stop: VCA GATE.
// Click: tap the trigger rate. Undo: back to the power-on sound (the start
// bank's preset 1).
// Top pads: presets 1-8 of the current bank. The buttons right of the pads
// (ch 16 CC 104 / 105, as dexed's groups): the same pad in the previous /
// next bank, round; bank 0 is the built-ins, then the banks on the card,
// /quartet/*.BIN (lib/preset_banks.h; Nuno, 2026-12-11). Power-on starts in
// bank kQStartBank, SET1, once the banks have loaded (2026-12-18, Nuno: "the
// second bank should be the default one"). Bottom pads:
// 4 POLY 2, 5 UNISON 2 (2026-12-03, the JP-4's other assign modes), 6 POLY
// (POLY 1), 7 UNISON (UNISON 1), 8 S&H on/off (Nuno: a switch), 1 INPUT
// BYPASS on/off (2026-12-11, Nuno: "a bypass button in order to have the
// input only controlled by the volume"; his choices: pad 1, the INPUT fader
// alone sets its level, dry stereo): the audio input skips the voices and
// goes straight out, left and right apart, at q_input(INPUT) (unity at 119,
// up to +12 dB above), not through the Ensemble; not part of a preset.
// On at power-on, INPUT at unity (2026-12-18, Nuno: "I'm using the audio
// input and axoloti as a mixer for an external sampler (it should always
// be connected without extra processing)"): added after the output stage,
// so at unity, with the voices silent, every 24-bit input sample reaches
// the output unchanged (test_bypass, through the patch's own conversions;
// the codec's 24 bits in the top of its word assumed).
// 2 FEEDBACK on/off (2026-12-11, Nuno: "a feedback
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
// LPF CUTOFF (2026-12-18, limited at the top): lp_oct, 20 Hz .. 10 kHz at
// C4, even in octaves (a step 0.0706 octave; it was 20 kHz, 0.0785). The
// top: with a saw at C3 and C4 (resonance k 1.3), a step of the old law
// above 9.5 kHz moved the output's spectral centroid by at most 0.11 and
// 0.17 semitone, a quarter of its largest step lower down (0.71, near the
// note; test_ranges): the old law spent its top 12 % of travel where little
// changes. Keyboard follow and the envelope still open the filter to
// kQMaxCut. The 10 kHz is my choice, to tune by ear.
const float kQLpfSpan = 8.9657843f;  // log2(10 kHz / 20 Hz)
inline float q_lpf(uint8_t v) { return kQLpfSpan * q_unit(v); }
inline float q_env(uint8_t v) { return 7.0f * q_unit(v); }            // octaves
// RESONANCE (2026-12-18): the emphasis at the cutoff, E = |H(fc)|/|H(0)| =
// (1 + k)/(4 - k) for the ladder's feedback k (exact for four prewarped
// one-poles: each has gain 1/sqrt 2 and phase -45 degrees at fc, so H(fc) =
// (-1/4)/(1 - k/4), and H(0) = 1/(1 + k)), is even in dB over 0..kQResTame,
// from -12.04 dB at 0 (k = 0) to kQResTopDb at kQResTame. The old law, k =
// 5.33 v/127, moved E by 0.46 dB a step at k = 3, 1.9 dB at k = 3.8, and the
// filter self-oscillated from v = 96 (k >= 4) on; now every step up to
// kQResTame moves E by (24 + 12.04)/119 = 0.30 dB, and k = (4E - 1)/(1 + E)
// < 4 there: no self-oscillation. kQResTopDb 24 (k = 3.703, a ring of Q
// about 25): my choice, to tune by ear.
// 120-127 are the self-oscillation zone (2026-12-18, Nuno chose it, as the
// volume's gain zone): k = 4 + (kQResMax - 4)(v - kQResTame)/8, so 4.17 at
// 120 to kQResMax at 127, every step above the threshold k = 4. kQResMax is
// the JP-4's RES 10 (its modules "begin resonating" at RES 7-8, Service
// Notes sec. 11-A: k = 4 at 3/4 of its travel), so the zone is the
// original's travel from its onset to its top, louder with k (Ladder4's
// limiter sets the level).
const float kQResTopDb = 24.0f;
const float kQResSpanLog2 = 2.0f + kQResTopDb * (1.0f / 6.0206f);  // log2(E_top / E_0), E_0 = 1/4
const uint8_t kQResTame = 119;
inline float q_resk_tame(float u) {  // u in [0, 1]: the even-dB law
    const float e = 0.25f * fast_exp2(kQResSpanLog2 * u);
    return (4.0f * e - 1.0f) / (1.0f + e);
}
inline float q_resk(uint8_t v) {
    if (v <= kQResTame) return q_resk_tame((float)v * (1.0f / (float)kQResTame));
    return 4.0f + (kQResMax - 4.0f) * (float)(v - kQResTame) * (1.0f / (float)(127 - kQResTame));
}
// PORTAMENTO time (2026-12-18, Nuno chose the JP-4's): a constant rate in
// seconds an octave, square law up to kQPortaMax, the JP-4's "1 sec/8va"
// (its spec table gives that one figure; that it is the top is assumed): a
// fifth at half travel takes 0.15 s, an octave 0.25 s. Until then a constant
// time, a one-pole reaching 99 % of any interval in 2 q_sq(v) s. The values
// are kept, not converted: the mean pitch lag over a glide of n semitones
// (its area / n) was tau = 2 q_sq(v) / ln 100 and is now n q_sq(v) / 24,
// equal at n = 48 / ln 100 = 10.4: at the same value, intervals below about
// 10 semitones glide faster, above slower.
const float kQPortaMax = 1.0f;
// VCF<LFO, the LFO's depth on the cutoff (2026-12-18): octaves at LFO +-1,
// kQVcfLfoMax at the top (was 4), square law: half travel +-0.375 octave,
// the top step 0.024 octave (the old law's was 0.063).
const float kQVcfLfoMax = 1.5f;
// VOLUME and INPUT (2026-12-18): 0..kQUnity the square law (unity at kQUnity
// exactly), then gain, even in dB, up to 2^top_log2 at 127.
const uint8_t kQUnity = 119;
inline float q_gainlaw(uint8_t v, float top_log2) {
    if (v <= kQUnity) { const float u = (float)v / (float)kQUnity; return u * u; }
    return fast_exp2(top_log2 * (float)(v - kQUnity) * (1.0f / (float)(127 - kQUnity)));
}
inline float q_level(uint8_t v) { return 0.35f * q_gainlaw(v, 3.0f); }  // unity: four voices sum to about 1; top: +18 dB (kQDriveMax)
inline float q_detune(uint8_t v) { return 0.2f * q_unit(v); }         // outer voices +-20 cents
inline float q_drift(uint8_t v) { return kQDriftCents * 0.01f * q_unit(v); }  // DRIFT: the wander's peak in semitones, +-3 cents at the top
inline float q_lfohz(uint8_t v) { return 0.1f * fast_exp2(9.6438562f * q_unit(v)); }  // 0.1 .. 80 Hz
inline float q_trighz(uint8_t v) { return fast_exp2(4.6438562f * q_unit(v)); }        // 1 .. 25 Hz
inline float q_shdepth(uint8_t v) { return 3.0f * q_unit(v); }        // octaves at S&H +-1
inline float q_input(uint8_t v) { return kQLvlInputMax * q_gainlaw(v, 2.0f); }  // external input level; top: +12 dB (kQInGainMax)
// FEEDBACK, two-way: 64 (the centre) is 0, the right end +kQFbMax (the loop
// adds), the left end -kQFbMax (it subtracts); linear on each side
inline float q_fb(uint8_t v) {
    return v >= 64 ? kQFbMax * (float)(v - 64) * (1.0f / 63.0f) : -kQFbMax * (float)(64 - v) * (1.0f / 64.0f);
}

enum { QPAGE_SOUND, QPAGE_MOD, NUM_QPAGES };
// The values, in three groups: knob[QPAGE_SOUND][QK_*], knob[QPAGE_MOD][QM_*]
// and fader[QF_*]. The groups and their order are the panel's before
// 2026-12-18, kept so that the presets, the bank SET1 and the saves on the
// card (records 1-3, raw by group) keep their meaning; the panel moved
// (kQPanelKnob, kQPanelFader).
enum { QK_LFORATE, QK_VCFLFO, QK_VCOLFO, QK_VCALFO, QK_LFODELAY, QK_ENV, QK_LPF, QK_RES };
enum { QM_TRIG, QM_SH, QM_FB, QM_DRIFT, QM_BENDVCO, QM_BENDVCF, QM_BENDVCA, QM_VIB };
enum { QF_A, QF_D, QF_S, QF_R, QF_HPF, QF_INPUT, QF_DETUNE, QF_GLIDE, QF_VOL, NUM_QF };
// A value's id: QV_SOUND + QK_*, QV_MOD + QM_*, QV_FADER + QF_*.
enum { QV_SOUND = 0, QV_MOD = 8, QV_FADER = 16, NUM_QV = 16 + NUM_QF };
// The panel (2026-12-18): the value each physical control moves. Every id
// appears exactly once (tested), so each value has one control, and its
// pickup state is the value's.
static const uint8_t kQPanelKnob[NUM_QPAGES][8] = {
    {QV_FADER + QF_A, QV_FADER + QF_D, QV_FADER + QF_S, QV_FADER + QF_R,  // SOUND knobs 1-4: the ADSR
     QV_FADER + QF_DETUNE, QV_SOUND + QK_VCALFO, QV_SOUND + QK_LFODELAY, QV_SOUND + QK_ENV},
    {QV_MOD + QM_TRIG, QV_MOD + QM_SH, QV_MOD + QM_FB, QV_MOD + QM_DRIFT,
     QV_MOD + QM_BENDVCO, QV_MOD + QM_BENDVCF, QV_MOD + QM_BENDVCA, QV_MOD + QM_VIB}};
static const uint8_t kQPanelFader[NUM_QF] = {
    QV_SOUND + QK_LFORATE, QV_SOUND + QK_VCFLFO, QV_SOUND + QK_LPF, QV_SOUND + QK_RES,  // faders 1-4: played
    QV_FADER + QF_HPF, QV_SOUND + QK_VCOLFO, QV_FADER + QF_GLIDE, QV_FADER + QF_INPUT, QV_FADER + QF_VOL};
// Not part of a preset: INPUT and the volume.
inline bool q_in_preset(int id) { return id != QV_FADER + QF_INPUT && id != QV_FADER + QF_VOL; }

// The laws before 2026-12-18 to the new (saves on the card, kQLaws): the
// new value nearest in the old one's sound, measured as the law measures it
// (LPF in octaves, RESONANCE in dB of emphasis, VCF<LFO in octaves of
// depth); an old value past the new top gives 127; an old RESONANCE that
// self-oscillated (k >= 4, from 96 on) the zone's value nearest in k, and
// one below k = 4 the nearest in dB among 0..kQResTame.
// tests/test_quartet.cpp recomputes them in double.
static const uint8_t kQOldLpf[128] = {
    0, 1, 2, 3, 4, 6, 7, 8, 9, 10, 11, 12, 13, 14, 16, 17,
    18, 19, 20, 21, 22, 23, 24, 26, 27, 28, 29, 30, 31, 32, 33, 34,
    36, 37, 38, 39, 40, 41, 42, 43, 44, 46, 47, 48, 49, 50, 51, 52,
    53, 54, 56, 57, 58, 59, 60, 61, 62, 63, 64, 66, 67, 68, 69, 70,
    71, 72, 73, 74, 76, 77, 78, 79, 80, 81, 82, 83, 84, 86, 87, 88,
    89, 90, 91, 92, 93, 94, 96, 97, 98, 99, 100, 101, 102, 103, 104, 106,
    107, 108, 109, 110, 111, 112, 113, 114, 116, 117, 118, 119, 120, 121, 122, 123,
    124, 126, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127};
static const uint8_t kQOldRes[128] = {
    0, 1, 3, 4, 6, 7, 8, 10, 11, 12, 13, 14, 16, 17, 18, 19,
    20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35,
    36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51,
    52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 65, 66, 67, 68,
    69, 71, 72, 73, 75, 76, 77, 79, 80, 82, 84, 85, 87, 89, 91, 93,
    95, 97, 99, 102, 105, 108, 111, 114, 118, 119, 119, 119, 119, 119, 119, 119,
    120, 120, 120, 120, 120, 120, 121, 121, 121, 121, 122, 122, 122, 122, 123, 123,
    123, 123, 124, 124, 124, 124, 125, 125, 125, 125, 126, 126, 126, 126, 127, 127};
static const uint8_t kQOldVcfLfo[128] = {
    0, 2, 3, 5, 7, 8, 10, 11, 13, 15, 16, 18, 20, 21, 23, 24,
    26, 28, 29, 31, 33, 34, 36, 38, 39, 41, 42, 44, 46, 47, 49, 51,
    52, 54, 56, 57, 59, 60, 62, 64, 65, 67, 69, 70, 72, 73, 75, 77,
    78, 80, 82, 83, 85, 87, 88, 90, 91, 93, 95, 96, 98, 100, 101, 103,
    105, 106, 108, 109, 111, 113, 114, 116, 118, 119, 121, 122, 124, 126, 127, 127,
    127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127,
    127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127,
    127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127};
// Saved records carry the laws they were written under (record 18); none:
// the laws before 2026-12-18 (1). 3 (2026-12-28): MOD knob 4 is DRIFT; it
// was free before, so an older save may hold any value there, and recalls
// it as 0 (Nuno: "set all presets without drift").
const uint8_t kQLaws = 3;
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

// WAVE (fader button 3) steps through TRIANGLE (the power-on wave: Nuno
// asked, 2026-12-01), SQUARE, PULSE 1-3, PWM (the LFO moves the width, at
// the depth of the old preset 3: kQPwmDepth), SAW, OFF, and round again.
// The widths are the JP-4's, 50 (the square), 40, 20, 10 % (its spec table;
// Nuno, 2026-12-18: "set the pulse widths to the original"); from
// 2026-12-01 they were 40, 30, 20, 10 % (Nuno's choice then), so a save
// before kQLaws 2 has its step converted (kQOldWave).
enum { QWS_TRI, QWS_SQUARE, QWS_P1, QWS_P2, QWS_P3, QWS_PWM, QWS_SAW, QWS_OFF, NUM_QWS };
static const uint8_t kQWsWave[NUM_QWS] = {QW_TRI, QW_SQUARE, QW_PULSE, QW_PULSE, QW_PULSE, QW_PWM, QW_SAW, QW_OFF};
static const float kQWsWidth[NUM_QWS] = {0.5f, 0.5f, 0.4f, 0.2f, 0.1f, 0.5f, 0.5f, 0.5f};
// The steps before (9): TRI, SQUARE, 40, 30, 20, 10 %, PWM, SAW, OFF to the
// new; 30 % goes to 40 %, the nearer in log width (log 4/3 < log 3/2).
const int kQOldWaves = 9;
static const uint8_t kQOldWave[kQOldWaves] = {QWS_TRI, QWS_SQUARE, QWS_P1, QWS_P1, QWS_P2, QWS_P3, QWS_PWM, QWS_SAW, QWS_OFF};
const float kQPwmDepth = 0.7f;  // PWM: width 0.5 - 0.225 depth (1 + lfo), so 0.5 .. 0.185
static const char *const kQWaveNames[NUM_QWS] = {"TRIANGLE", "SQUARE", "PULSE 1 (40 %)", "PULSE 2 (20 %)", "PULSE 3 (10 %)", "PWM", "SAW", "OFF"};
static const char *const kQLfoNames[NUM_QL] = {"SINE", "SQUARE", "SAW", "INVERTED SAW"};
static const char *const kQRangeNames[4] = {"32'", "16'", "8'", "4'"};
static const char *const kQKybdNames[4] = {"10%", "40%", "70%", "100%"};
static const char *const kQSubNames[4] = {"OFF", "LOW", "MID", "HIGH"};
static const float kQKybd[4] = {0.1f, 0.4f, 0.7f, 1.0f};

// Presets: switches, the two knob pages, faders 1-8 (not the volume).
// 1 is the test sound Nuno liked (2026-11-13); 2-8 are set from the
// parameter meanings, not tuned by ear. 2, sweep pad: a 1.5 s attack opens
// the cutoff 4 octaves from 244 Hz at resonance k 2.7, a 0.3 Hz LFO moves
// it half an octave. The cutoff, resonance and VCF<LFO values were
// converted to the laws of 2026-12-18 (kQOld*: the same sound, where the new
// range holds it; old self-oscillation into the zone 120-127): 7, resonance
// keys, self-oscillates with its sources off again (k 4.67; 4.62 before).
enum { QP_SUB = 1 /* sub at MID */, QP_NOISE = 2, QP_ENVINV = 4, QP_VCAGATE = 8, QP_PORTA = 16, QP_ENSEMBLE = 32, QP_SH = 64, QP_FEEDBACK = 128 };
struct QuartetPreset {
    const char *name;
    uint8_t wave, kybd, lfo_wave, range, mode, flags;
    uint8_t knob[NUM_QPAGES][8];
    uint8_t fader[8];
};
// The values by group (not by control: kQPanelKnob, kQPanelFader say which moves which).
// wave: a wave step (QWS_*)
// knob[SOUND]: lfo rate, vcf<lfo, vco<lfo, vca<lfo, lfo delay, env->vcf, lpf cutoff, resonance
// knob[MOD]:   trig rate, s&h depth, feedback (64: off), drift (0: none), bend->vco, bend->vcf, bend->vca, vibrato
// fader:       attack, decay, sustain, release, hpf, (input: not part of a preset), detune, portamento time
static const QuartetPreset kQPresets[] = {
    {"power-on chord", QWS_TRI, 1, QL_SINE, 2, QMODE_POLY, QP_PORTA,
     {{50, 49, 0, 0, 0, 50, 89, 30}, {60, 64, 64, 0, 21, 0, 0, 60}},
     {10, 70, 90, 60, 0, 0, 40, 30}},
    {"sweep pad", QWS_SAW, 1, QL_SINE, 2, QMODE_POLY, QP_PORTA | QP_SUB | QP_ENSEMBLE,
     {{21, 73, 0, 0, 0, 73, 51, 71}, {60, 64, 64, 0, 21, 0, 0, 60}},
     {117, 96, 76, 90, 0, 0, 40, 30}},
    {"pwm strings", QWS_PWM, 1, QL_SINE, 2, QMODE_POLY, QP_PORTA | QP_ENSEMBLE,
     {{37, 0, 0, 0, 0, 20, 106, 17}, {60, 64, 64, 0, 21, 0, 0, 60}},
     {103, 83, 114, 86, 20, 0, 40, 20}},
    {"unison lead", QWS_SAW, 2, QL_SINE, 2, QMODE_UNISON, QP_PORTA,
     {{76, 0, 18, 0, 31, 45, 78, 53}, {60, 64, 64, 0, 21, 0, 0, 60}},
     {10, 75, 75, 60, 0, 0, 60, 40}},
    {"s&h burble", QWS_SAW, 1, QL_SINE, 2, QMODE_POLY, QP_PORTA | QP_SUB | QP_SH,
     {{70, 0, 0, 0, 0, 30, 78, 111}, {82, 80, 64, 0, 21, 0, 0, 60}},
     {10, 70, 110, 50, 0, 0, 40, 30}},
    {"pluck bass", QWS_SAW, 1, QL_SINE, 1, QMODE_POLY, QP_SUB,
     {{70, 0, 0, 0, 0, 90, 50, 72}, {60, 64, 64, 0, 21, 0, 0, 60}},
     {0, 56, 0, 51, 0, 0, 40, 30}},
    {"resonance keys", QWS_OFF, 3, QL_SINE, 2, QMODE_POLY, QP_PORTA,
     {{70, 0, 0, 0, 0, 0, 52, 123}, {60, 64, 64, 0, 21, 0, 0, 60}},
     {5, 70, 127, 60, 0, 0, 40, 30}},
    {"gate stabs", QWS_SAW, 1, QL_SINE, 2, QMODE_POLY, QP_VCAGATE | QP_ENVINV,
     {{70, 0, 0, 0, 0, 54, 94, 59}, {60, 64, 64, 0, 21, 0, 0, 60}},
     {18, 62, 0, 38, 0, 0, 40, 30}},
};
const int kNumQPresets = sizeof(kQPresets) / sizeof(kQPresets[0]);
const uint8_t kQVolumeInit = 93;  // the level of 2026-12-11's 50 (+0.006 dB; unity is 119)
const uint8_t kQInputInit = kQUnity;  // the input at unity, bypassed, from power-on (2026-12-18)
// Power-on, and RESET (Undo): the first bank on the card, SET1 (2026-12-18,
// Nuno: "the second bank should be the default one"), once it has loaded;
// bank 0 when the card has none.
const int kQStartBank = 1;

struct QEvent { uint8_t type, a, b, c; };
struct QMidi { uint8_t s, d1, d2, pad_; };
const int kQRing = 64;
const int kQEvents = 8;

#pragma GCC push_options
#pragma GCC optimize("Os")
struct QuartetCtl {
    QMidi ring[kQRing];
    volatile uint8_t rhead, rtail;
    uint8_t knob[NUM_QPAGES][8];   // the values, by group (QV_*)
    uint8_t fader[NUM_QF];
    bool picked[NUM_QV];           // pickup (Launchkey::follow), per value: its one control's
    int16_t anchor_phys[NUM_QV];
    uint8_t anchor_val[NUM_QV];
    uint8_t phys[8];               // where each physical knob was last (one set for both pages)
    bool phys_known[8];
    uint8_t fphys[NUM_QF];         // where each physical fader was last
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
    bool start_wait;            // power-on: waiting for the banks, to start in kQStartBank (no pad, bank or preset chosen yet)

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
    // The value with id (QV_*).
    uint8_t &val(int id) { return id < QV_FADER ? knob[id >> 3][id & 7] : fader[id - QV_FADER]; }
    // Value id's pickup from its control's position (known: the control has
    // sent a position): picked within 2 steps, else scaled from there on.
    void anchor(int id, bool known, uint8_t pos) {
        const int d = (int)pos - (int)val(id);
        picked[id] = known && d >= -2 && d <= 2;
        anchor_phys[id] = known ? pos : -1;
        anchor_val[id] = val(id);
    }
    void reanchor_knobs(int g) {
        for (int k = 0; k < 8; k++) anchor(kQPanelKnob[g][k], phys_known[k], phys[k]);
    }
    void reanchor_faders() {  // INPUT and the volume keep theirs: a preset does not set them
        for (int f = 0; f < NUM_QF; f++)
            if (q_in_preset(kQPanelFader[f])) anchor(kQPanelFader[f], fphys_known[f], fphys[f]);
    }
    // As at power-on: what the SOUND page and the faders move jumps to a
    // control that has not been moved yet (the first message sets it).
    void power_on_pickup() {
        for (int k = 0; k < 8; k++)
            if (!phys_known[k]) picked[kQPanelKnob[QPAGE_SOUND][k]] = true;
        for (int f = 0; f < NUM_QF; f++)
            if (!fphys_known[f]) picked[kQPanelFader[f]] = true;
    }
    // Saved presets (preset_store.h): what load() sets, as the panel has it,
    // with the sub at its four levels (a built-in has two). Not saved: the
    // INPUT fader and the volume (as in a preset), a tapped trigger rate.
    // Tags: 1-2 knob pages, 3 faders, 4 wave, 5 kybd, 6 lfo wave, 7 range,
    // 8 mode, 9 sub, 10-15 noise, env inv, vca gate, porta, ensemble, s&h,
    // 16 the name (16 bytes, NUL-padded; 2026-12-11, for the banks: the log
    // names what a pad recalls; a save keeps the name of what was recalled),
    // 17 FEEDBACK, 18 the laws (kQLaws, 2026-12-18): without it record 1's
    // LPF, RESONANCE and VCF<LFO are the old laws' and are converted
    // (kQOld*), so a save keeps its sound, and record 4 is a step of the
    // old wave list (kQOldWave); below laws 3 (2026-12-28) record 2's MOD
    // knob 4, then free, is read as DRIFT 0.
    PS_COLD(save_fields) void save_fields(PsWriter &w) const {
        for (int g = 0; g < NUM_QPAGES; g++) w.raw((uint8_t)(1 + g), knob[g], 8);
        w.raw(3, fader, 8);
        w.u8(4, wave); w.u8(5, kybd); w.u8(6, lfo_wave); w.u8(7, range); w.u8(8, mode); w.u8(9, sub);
        w.u8(10, noise); w.u8(11, env_inv); w.u8(12, vca_gate); w.u8(13, porta); w.u8(14, ensemble); w.u8(15, sh_on);
        w.u8(17, fb_on);
        w.raw(16, name, kQName);
        w.u8(18, kQLaws);
    }
    PS_COLD(recall_fields) void recall_fields(const PsReader &r) {
        const bool sound = r.bytes(1, knob[QPAGE_SOUND], 8, 128);
        r.bytes(2, knob[QPAGE_MOD], 8, 128);
        int laws = 1;
        r.u8(18, laws, 256);
        if (sound && laws < 2) {  // the laws before 2026-12-18
            uint8_t *s = knob[QPAGE_SOUND];
            s[QK_LPF] = kQOldLpf[s[QK_LPF]];
            s[QK_RES] = kQOldRes[s[QK_RES]];
            s[QK_VCFLFO] = kQOldVcfLfo[s[QK_VCFLFO]];
        }
        uint8_t f[8];
        if (r.bytes(3, f, 8, 128))
            for (int i = 0; i < 8; i++)
                if (i != QF_INPUT) fader[i] = f[i];
        int w = wave;  // a wave step, the old steps before laws 2
        if (r.u8(4, w, laws < 2 ? kQOldWaves : NUM_QWS)) wave = laws < 2 ? kQOldWave[w] : w;
        r.u8(5, kybd, 4); r.u8(6, lfo_wave, NUM_QL); r.u8(7, range, 4); r.u8(9, sub, 4);
        r.flag(10, noise); r.flag(11, env_inv); r.flag(12, vca_gate); r.flag(13, porta); r.flag(14, ensemble);
        r.flag(15, sh_on);
        // a save without tag 17 (before 2026-12-11) keeps the built-in's
        // FEEDBACK (off), and its MOD knob 3, then free (0), is centred: 0
        // would be the two-way knob's full subtracting loop at the pad
        if (!r.flag(17, fb_on)) knob[QPAGE_MOD][QM_FB] = 64;
        // laws before 3 (2026-12-28): MOD knob 4 was free, so whatever it
        // held means no drift (every built-in and SET1 have DRIFT 0)
        if (laws < 3) knob[QPAGE_MOD][QM_DRIFT] = 0;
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
        start_wait = false;  // a pad chosen: the start bank no longer takes over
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
        start_wait = false;
        const int n = pbanks().count + 1;
        if (n == 1) { push_event(QEV_NOBANKS, 0); return; }
        const int from = bank_pend >= 0 ? bank_pend : bank;
        go_bank(((from + dir) % n + n) % n, bank_pend >= 0 ? pend_preset : preset);
    }
    // The power-on bank: kQStartBank if the card has it, else bank 0.
    int start_bank() const { return pbanks().count >= kQStartBank ? kQStartBank : 0; }
    // Power-on: the banks load after the first tick (lib/preset_banks_board.h,
    // about 40 ms); when they are in, and nothing was chosen meanwhile (a pad,
    // a bank, NEXT PRESET, RESET), the start bank takes over on the same pad,
    // its controls as at power-on (they jump at the first move).
    PS_COLD(start_in_bank) void start_in_bank() {
        start_wait = false;
        const int b = start_bank();
        if (b == bank) return;
        go_bank(b, preset);
        if (bank == b) power_on_pickup();
    }

    void init() {
        rhead = rtail = 0;
        for (int k = 0; k < 8; k++) { phys[k] = 0; phys_known[k] = false; }
        for (int f = 0; f < NUM_QF; f++) { fphys[f] = 0; fphys_known[f] = false; }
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
        pb_select(0);  // bank 0 until the start bank has loaded (on the board nothing is loaded yet: a no-op)
        bank = pbanks().cur;
        preset = 0;
        load(kQPresets[0]);
        recall_shipped(0);
        recall_saved(0);
        psg.init();
        fader[QF_VOL] = kQVolumeInit;
        fader[QF_INPUT] = kQInputInit;  // the input at unity, bypassed: the board as a mixer (2026-12-18)
        bypass = true;
        start_wait = true;
        for (int id = 0; id < NUM_QV; id++) {
            picked[id] = id < QV_MOD || id >= QV_FADER;  // the SOUND page and the faders jump at power-on
            anchor_phys[id] = -1;
            anchor_val[id] = val(id);
        }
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
        const int id = kQPanelKnob[page][k];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(QEV_PICKED, (uint8_t)page, (uint8_t)k, val(id));
        phys[k] = v;
        phys_known[k] = true;
        if (id == QV_MOD + QM_TRIG) tap_hz = 0.0f;
    }
    // Knob CC from pot mode p (pot_cc): 1 = SOUND, 2 and 3 = MOD.
    void on_pot(int pc, uint8_t v, uint8_t cc) {
        const int pg = (pc >> 3) == POT_SOUND ? QPAGE_SOUND : QPAGE_MOD;
        if (pg != page) set_page(pg, cc);
        on_knob(pc & 7, v);
    }
    void on_fader(int f, uint8_t v) {
        const int id = kQPanelFader[f];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(QEV_PICKED, kQPickedFader, (uint8_t)f, val(id));
        fphys[f] = v;
        fphys_known[f] = true;
    }
    void on_button(int b) {  // fader buttons, on every message (each press)
        switch (b) {
        case 0: lfo_wave = (lfo_wave + 1) % NUM_QL; push_event(QEV_LFOWAVE, (uint8_t)lfo_wave); break;  // under fader 1, LFO RATE
        case 1: sub = (sub + 1) % 4; push_event(QEV_SUB, (uint8_t)sub); break;
        case 2: wave = (wave + 1) % NUM_QWS; push_event(QEV_WAVE, (uint8_t)wave); break;
        case 3: noise = !noise; push_event(QEV_NOISE, noise); break;
        case 4: ensemble = !ensemble; push_event(QEV_ENSEMBLE, ensemble); break;
        case 5: kybd = (kybd + 1) % 4; push_event(QEV_KYBD, (uint8_t)kybd); break;
        case 6: porta = !porta; push_event(QEV_PORTA, porta); break;  // under fader 7, its time
        case 7: env_inv = !env_inv; push_event(QEV_ENVPOL, env_inv); break;
        default: start_wait = false; apply_preset((preset + 1) % kNumQPresets); break;  // 9: next preset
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
            case 77: start_wait = false; go_bank(start_bank(), 0); push_event(QEV_RESET, 0); break;  // Undo: the start bank, preset 1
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
        if (start_wait && pbanks().state == PB_DONE) start_in_bank();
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
        P.res = q_resk(s[QK_RES]) * (1.0f / kQResMax);  // the voice's k = kQResMax res
        P.env_vcf = q_env(s[QK_ENV]);
        P.env_inv = env_inv;
        P.kybd = kQKybd[kybd];
        P.vco_lfo = 12.0f * q_sq(s[QK_VCOLFO]);
        P.vcf_lfo = kQVcfLfoMax * q_sq(s[QK_VCFLFO]);
        P.vca_lfo = q_unit(s[QK_VCALFO]);
        P.sh_vcf = sh_on ? q_shdepth(m[QM_SH]) : 0.0f;
        P.a = q_attack(fader[QF_A]);
        P.d = q_decay(fader[QF_D]);
        P.s = q_unit(fader[QF_S]);
        P.r = q_decay(fader[QF_R]);
        P.vca_gate = vca_gate;
        P.glide_spo = porta ? kQPortaMax * q_sq(fader[QF_GLIDE]) : 0.0f;
        P.bend_st = bend * 12.0f * q_unit(m[QM_BENDVCO]);
        P.bend_oct = bend * 2.0f * q_unit(m[QM_BENDVCF]);
        P.bend_db = bend * 12.0f * q_unit(m[QM_BENDVCA]);
        P.vib = modwheel * q_unit(m[QM_VIB]);
        P.drift = q_drift(m[QM_DRIFT]);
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
