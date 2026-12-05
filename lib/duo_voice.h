// duo_voice.h: the "duo" patch's sound, a duophonic two-oscillator synth
// after the ARP Odyssey (models 2800-2823). User-facing texts do not name it
// (CLAUDE.md); this header cites its engineering sources:
//   [OM] ARP Odyssey Owner's Manual, 2nd ed., March 1976 (archive.org
//        "synthmanual-arp-odyssey-owners-manual", the OCR text);
//   [SM] ARP Odyssey Service Manual, models 2800 through 2823 (archive.org
//        "arp-odyssey-service-manual"): circuit descriptions of boards
//        A-I/II/III, B-I/II, C-I/II, and the specifications (sec. 1.9).
// Every claim below is marked [OM], [SM] (read in those texts), or
// "assumed" (my choice where they say nothing usable).
//
// Signal path [OM p. 9 block diagram, SM 2.3.1, 2.3.2]: VCO1, VCO2, the ring
// modulator and the noise generator through the AUDIO MIXER (three sliders,
// each with a two-way source switch: NOISE/RING MOD, VCO1 SAW/SQUARE, VCO2
// SAW/SQUARE [OM]) into the VCF (low-pass), then the non-voltage-controlled
// high-pass (a passive RC, C3 R13 P3 [SM 2.3.2]: 6 dB/oct, no resonance),
// then the VCA (an OTA [SM]) controlled by the AR or the ADSR (a switch and
// a slider [OM]) plus the VCA GAIN slider, which lets signal through at all
// times [OM experiment 2]. Mono out. The external audio input joins the
// mixer and the VCF [OM p. 37]; the original has a fixed sensitivity, here
// it has a level (INPUT), 0 at power-on (assumed: an open input hums).
//
// Keyboard [SM 2.1.5, 2.1.6, 2.4.1, 2.4.2; OM p. 29]: two control voltages.
// The first, from a memory capacitor fed through the PORTAMENTO slider and a
// FET gated only while a key is down, is the LOWEST key; it goes to VCO1,
// VCO2 and the VCF's KYBD input. The second adds to it, at VCO2 only, the
// difference between the highest and the lowest held key (0 with one key or
// none). So: portamento glides the low CV only; VCO2's interval above it
// changes at once; with every key up the memory holds the last low CV and
// the interval is 0, so VCO2 falls to VCO1's pitch (plus its own tuning)
// during the release. Here: DuoBus::cv_lo (the lowest held key), diff, and
// the memory m in the voice (an RC towards cv_lo while a key is down, frozen
// otherwise). "VCO 1 is low note priority; VCO 2 is high note priority"
// [SM 1.9]. TRANSPOSE: exactly -2, 0, +2 octaves [SM 2.4.5]. Pitch bend
// knob: exactly +-1 octave with a dead zone at the centre [SM 2.4.3, OM
// p. 36]; the later PPC pads: "about 5 semitones" of bend, 1 semitone of
// vibrato [SM 1.9, read as bend 5 and vibrato 1: assumed].
//
// VCOs [SM 2.2.3, 2.5.3]: a capacitor charged to +15 V discharges through
// an exponential current source; a comparator at 7.5 V recharges it: a
// falling ramp, reset upward. Here the saw is 1 - 2p, jumping up by 2 at
// p = 0 (the ramp's polarity at the mixer is not stated: assumed falling).
// The pulse comes from a comparator on the ramp; the pulse-width sliders
// move its threshold, and at minimum it switches in the middle: a square
// [SM]. "Pulse width: 50 % to 5 %"; PWM "ADSR, +-45 %; LFO, +-15 %" [SM 1.9].
// Here the pulse is high on [0, w): w = 0.5 at PW 0, 0.05 at PW 1, the
// modulation clamped to [0.05, 0.95]. SYNC: VCO1's reset pulse resets VCO2
// "regardless of the voltage level" [SM 2.2.3]: hard sync. VCO1 has a
// low-frequency mode, 0.2 to 20 Hz, with the keyboard disconnected [OM
// p. 29, SM 1.9]. FM inputs [SM 2.5.3, OM experiment 5]: VCO1: LFO SINE or
// SQUARE (one slider, a switch), S/H or ADSR (one slider, a switch); VCO2:
// the same two plus the S/H MIXER (or the pedal) [OM p. 33]. "Maximum
// frequency shifts: LFO sine wave, +-1/2 oct.; LFO square wave, +1.5 oct.;
// ADSR +9 oct.; S/H +-2 oct." [SM 1.9]; the square trill keeps its bottom
// note [OM experiment 5]: unipolar. The S/H MIXER into VCO2 has no figure:
// +-2 octaves per unit, as the S/H (assumed).
//
// Ring modulator: "Type: Digital. Input signals: VCO 1 and VCO 2 pulse
// waves" [SM 1.9]; "two CMOS nand gates ... in an exclusive 'or' function"
// [SM 2.2.4, 2.5.4]. Here: +1 where exactly one pulse is high, -1 elsewhere.
//
// Noise [SM 2.1.7, OM experiment 4]: white, and pink from a filter on it. Here
// white from xorshift32 and pink from P. Kellet's three-pole "economy"
// filter (designed for 44.1 kHz, run at 96 kHz: its corners sit an octave
// higher; assumed close enough for a noise colour).
//
// Sample and hold [SM 2.2.1, 2.5.1, 1.9; OM p. 33-34]: the S/H MIXER (two
// sliders with switches: VCO1 SAWTOOTH/SQUARE, PINK NOISE/VCO2 SQUARE) is
// sampled at each trigger from the LFO or the keyboard (a switch), held, and
// smoothed by the LAG slider (an RC, R15 C2 [SM]). The S/H output goes to
// the VCOs' and the VCF's S/H inputs; the S/H mixer itself, unsampled, to
// VCO2 and the VCF (the switches "S/H mixer or pedal") [OM p. 33]. Here the
// mixer runs at the oversampled rate (audio-rate FM), the sampling at the
// control rate (12 kHz).
//
// LFO [SM 2.2.2, 2.5.2]: an integrator and a hysteretic switch, triangle
// and square, about 0.1 to 25 Hz; every key press discharges the integrator
// and so restarts the LFO at zero. The panel and the VCO description call
// the smooth output a sine [OM, SM 2.5.3]; the service text describes the
// integrator's triangle. Here a sine (assumed: the panel's word), restarted
// at 0 (rising) by every key trigger; the square is high on the first half.
//
// VCF [SM 1.3, 1.4.3, 2.3.1, 2.6.1; OM p. 22-25]: a low-pass module (4023 on
// the Odyssey-I: 12 dB/oct; 4035, then 4075, on the Odyssey-II: 24 dB/oct
// [SM 1.3 "Uses 24db/octave filter in place of 12db/octave"]), its output
// fed back to its resonance input through the RESONANCE slider; "Frequency
// range: 16 Hz to 16 KHz. Maximum usable Q: 30. Resonance 1/2 to self
// oscillate" [SM 1.9]. Control inputs: KYBD CV or the S/H mixer (or pedal),
// S/H or LFO sine, ADSR or AR (three sliders with switches [OM]), plus the
// FREQ slider. The modules' circuits are not in these texts; since
// 2026-12-05 they come from [40235]: P. Till's 40235 dual filter (till.com
// /arptech/40235, 1997: schematic and notes), a board that "integrates the
// circuitry of ... the ARP 4023 and 4035": "The 4023 is the filter found in
// early Odyssey synthesizers (model 2800), a 2-pole (12 dB/oct) OTA-based
// biquad design. The 4035 is a 4-pole (24 dB/oct) design built around
// Moog's transistor ladder"; "the signal output levels in the two filter
// modes are equal at low resonance settings ... the 4-pole mode features
// the typical drop in passband gain"; the 2-pole's self-oscillation is
// loud ("care should be taken"); it is trimmed to oscillate where the
// 4-pole does. Its 2-pole schematic: two CA3080 integrators; the input
// through 10k/100R into OTA 1, the output back into OTA 1 through
// 61k9/100R; OTA 1's output into OTA 2 through 15k/100R; damping around
// OTA 2 from the output (R18 15k against R22 61k9), the resonance input
// FBK (R23 22k), and a diode pair through 8k2/470R that adds damping above
// about 10 V. Its 4023 values are taken as the 4023's (assumed: it is a
// re-creation). The 4075, the 4035's successor, is described as a
// transistor ladder buffered by Norton amplifiers (forum and wiki texts;
// not checked against a schematic). Here (lib/ladder_nl.h): TYPE I =
// OtaSvf, the two OTA integrators with the cubic tanh stand-in at each
// input, the damping, the resonance and the diode path, the drives from
// those resistors (OTA 2 driven 4.1 x OTA 1; z = 1.27 at the diode knee);
// pass band 1 at every RESONANCE, Q 1.32 at RESONANCE 0 (R18, R22 against
// R8). At the knee OTA 2 saturates, so the oscillation runs low (0.658 fc
// uncalibrated: kDuoCal1 corrects it at RESONANCE 1, within 1 % from 100 Hz
// to 8 kHz; near the threshold it runs up to 6 % sharp, as a level-
// dependent OTA loop does). TYPE II = TransistorLadder, the ladder's input
// pair (the stage that sees input minus feedback) saturating, four linear
// stages: in tune at every level (a memoryless non-linearity in the loop),
// pass band 1/(1 + k). RESONANCE: the threshold at 1/2 (as the spec);
// beyond it TYPE II's feedback rises to 1.1 x the threshold and TYPE I's
// damping falls to -0.1 q0 (assumed). The modulation depths have no figures: KYBD 0..1 octave per
// octave, S/H and S/H mixer +-3 octaves per unit, LFO +-3 octaves, the
// envelopes 0..+10 octaves (assumed; 10 V at 1 V/oct for a full envelope).
// The ladder's pass band drops with resonance (no compensation), as in a
// ladder.
//
// Envelopes [SM 2.3.3, 2.3.4, 2.6.3, 2.6.4, 1.9]. ADSR: "initiated with a gate
// and trigger voltage"; the attack latch charges the capacitor towards
// +15 V until a peak detector sees about +10 V, so the attack is an RC
// curve aimed at 1.5 and cut at 1 (here exactly that: the attack time is
// the time from 0 to the peak, tau ln 3); the decay discharges it towards
// the sustain level (Q11 stops it there); the release discharges it to
// ground. AR: "requires only the gate": an RC towards 1 while the gate is on
// (no peak detector: here the attack time is to 95 %, assumed), towards 0
// after. Times [SM 1.9]: ADSR attack 5 ms - 5 s, decay 10 ms - 8 s, release
// 15 ms - 10 s; AR attack 5 ms - 5 s, release 10 ms - 8 s (decay and
// release here to 99 %). Triggers [SM 2.4.8]: every key depression drops the
// gate bus further and makes a trigger, so a new key retriggers the ADSR
// while others are held (from its current level: the latch charges from
// where the capacitor is); the AR, gated, does not restart. The LFO can gate
// and trigger the envelopes [OM p. 31; the panel chart: "Repeat Switch ...
// KYBD GATE, Auto Repeat, and KYBD REPEAT"]: here KYBD GATE (keys only), KYBD
// REPEAT (the LFO's square gates and triggers them while a key is down),
// AUTO REPEAT (the LFO's square alone).
//
// Oversampling and rates, as raw (lib/raw_voice.h): the oscillators, the
// mixer and the VCF run at 96 kHz, a 55-tap half-band FIR decimates; the
// HPF, the VCA and the envelopes run at 48 kHz; the LFO, the S/H, the
// portamento and the pitches and cutoff are computed every kDuoSub = 4
// samples (12 kHz) and interpolated (dt, 1/dt, g) over the sub-block,
// except where the S/H mixer modulates VCO2 or the VCF at audio rate (then
// per oversampled sample).
//
// Band limiting: every step of the five naive signals (saw1, pulse1, saw2,
// pulse2, ring) found within a sample is an event (the signal, its height,
// its time); events are ordered in time, so coincident edges (sync, pulse,
// ring) get their right heights, and each adds a 2-point PolyBLEP residual
// (raw's blep_r) to the sample before it and the one after it: the output
// is one sample late. Sync resets VCO2 at VCO1's edge time with the height
// it has there.
//
// The volume (the master gain) is applied inside, and the output passes a
// soft limiter (duo_limit) that keeps it below 0.995: no setting clips.
//
// Header-only, C++11, no libm, every struct a POD (trivially destructible).
#ifndef DUO_VOICE_H
#define DUO_VOICE_H

#include <stdint.h>

#include "freak_dsp.h"
#include "raw_voice.h"      // Halfband, raw_g, raw_G, blep_r, RawRng
#include "quartet_voice.h"  // q_G
#include "ladder_nl.h"      // OtaSvf (TYPE I), TransistorLadder (TYPE II)

namespace freak {

const int kDuoOver = 2;
const float kDuoRate = kSampleRate * kDuoOver;  // 96 kHz
const int kDuoSub = 4;                          // 48 kHz samples per control update
const float kDuoCtlRate = kSampleRate / kDuoSub;  // 12 kHz
const float kDuoMaxDt = 0.45f;                  // phase step per 96 kHz sample (43 kHz)
const float kDuoLvl = 0.5f;                     // mixer: a source at full level
// TYPE I, the two-integrator OTA filter (lib/ladder_nl.h OtaSvf; the values
// from the 40235 schematic's 2-pole section, see the header): q0 the
// damping at RESONANCE 0 (R18/R22 against R8: Q 1.32), the diode knee and
// slope (R17, R9, D1/D2), the OTAs' drives (OTA 2 sees R8/R6 = 4.1 x what
// OTA 1 sees through R3/R1, and z = 1.27 at the knee: 10 V x 0.0066 / 52 mV).
// The knee sits at 1.2 here (about 2.4 x one VCO at full: "care should be
// taken" with the 2-pole's self-oscillation, the 40235 notes). RESONANCE 1
// takes q to -0.1 q0 (assumed). kDuoCal1: the self-oscillation's pitch at
// RESONANCE 1 over the cutoff without calibration (measured, test_duo); the
// coefficient is divided by it, as the 40235's 2-pole is trimmed to
// oscillate where the 4-pole does.
const float kDuoQ0 = 0.757f;
const float kDuoQMin = -0.1f * kDuoQ0;
const float kDuoKnee = 1.2f;
const float kDuoDiode = 1.5f;
const float kDuoOta2 = 1.27f / kDuoKnee;
const float kDuoOta1 = 0.2437f * kDuoOta2;
const float kDuoCal1 = 0.6579f;
// TYPE II, the transistor ladder (TransistorLadder): the input pair's drive
// (assumed: a full source, 0.5, gives z = 0.15; the oscillation at
// RESONANCE 1 peaks near 0.45) and the feedback at RESONANCE 1.
const float kDuoLadDrive = 0.3f;
const float kDuoLadMax = 1.1f * 4.0f;
const float kDuoCutLo = 16.0f;                  // Hz at FREQ 0 [SM 1.9]
const float kLog2_3 = 1.58496250f;              // ADSR attack: aimed at 1.5, cut at 1
const float kLog2_20 = 4.32192809f;             // AR attack: 95 %
const float kLog2_E = 1.44269504f;              // RC time constants

enum { DUO_RING, DUO_WHITE, DUO_PINK, NUM_DUO_NR };      // the mixer's first slider
enum { DUO_KYBD, DUO_KREPEAT, DUO_AREPEAT, NUM_DUO_REP };  // envelope triggers
enum { DUO_TYPE1, DUO_TYPE2, NUM_DUO_TYPES };             // VCF: 12 dB, 24 dB

// What the voice reads, once per block; published by duo_ctl.h.
struct DuoBus {
    // keyboard
    float cv_lo;          // MIDI note of the lowest held key (the last one when none is held)
    float diff;           // semitones from the lowest to the highest held key (0 with fewer than 2)
    bool gate;            // a key is held
    uint32_t trig;        // counts key triggers (every new key press)
    float glide_tau;      // s, the memory's RC time constant (0 = no portamento)
    float transpose;      // semitones, -24 / 0 / 24
    float bend;           // semitones (wheel and PPC pads)
    float vib;            // semitones of LFO sine on both VCOs (PPC vibrato, mod wheel)
    // VCOs
    bool lf1;             // VCO1 in low-frequency mode (keyboard disconnected)
    float lf_hz;          // its frequency there
    float tune1, tune2;   // semitones (coarse + fine)
    float fm1_sin, fm1_sq, fm1_sh, fm1_adsr;           // octaves at full modulator
    float fm2_mix, fm2_sin, fm2_sq, fm2_sh, fm2_adsr;
    float pw1, pw2;       // 0.5 .. 0.05
    float pwm1_lfo, pwm1_adsr, pwm2_lfo, pwm2_adsr;    // width per unit modulator
    bool sync;
    // mixer
    int nr_src;           // DUO_RING, DUO_WHITE, DUO_PINK
    bool sq1, sq2;        // VCO1 / VCO2 square instead of saw
    float lvl_nr, lvl1, lvl2;  // 0..1
    float input;          // external input level, 0 = off
    // sample and hold
    float shm_saw1, shm_sq1, shm_noise, shm_sq2;  // S/H mixer weights
    bool sh_kbd;          // triggered by the keyboard (else the LFO)
    float sh_lag;         // s, RC time constant
    // LFO
    float lfo_hz;
    // VCF
    int vcf_type;
    float vcf_oct;        // cutoff: kDuoCutLo * 2^vcf_oct
    float res;            // 0..1, self-oscillation from 1/2
    float f_kbd;          // octave per octave around C4
    float f_shmix, f_sh, f_lfo, f_adsr, f_ar;  // octaves per unit modulator
    // HPF, VCA
    float hpf_hz;         // <= 16: off
    float vca_adsr, vca_ar, vca_gain;
    // envelopes
    float a_a, a_d, a_s, a_r;  // ADSR: s, s, level, s
    float r_a, r_r;            // AR: s, s
    int repeat;                // DUO_KYBD, DUO_KREPEAT, DUO_AREPEAT
    float level;               // output gain
};

static DuoBus g_duobus;  // one per patch (the patch is one translation unit)
inline DuoBus &duobus() { return g_duobus; }

// ---- the two oscillators and the ring modulator, band-limited (see the
// header). Up to 5 steps within one oversampled sample: VCO1 reset and fall,
// VCO2 natural reset and fall before a sync reset, the reset, a fall after.
enum { DS_SAW1, DS_PUL1, DS_SAW2, DS_PUL2, DS_RING, NUM_DS };
enum { DE_W1, DE_F1, DE_W2, DE_R2, DE_F2 };
const int kDuoMaxEv = 6;
struct DuoEvent {
    float d;      // time since the step, in samples, [0, 1]
    float h;      // saw2's height for a sync reset
    int kind;
};

// a >= b and a < b for non-negative finite floats with no -0: their bit
// patterns order as unsigned integers (sign 0, then exponent, then
// mantissa), so the integer compare is exact and avoids the M4's VMRS stall
// (raw's lesson). DuoOsc's phases and widths qualify: phases are sums of
// +0 or positive values and positive steps, or x - 1 for x >= 1 (+0 at
// x = 1 in round-to-nearest); widths are clamped to [0.05, 0.95].
inline uint32_t duo_bits(float x) { union { float f; uint32_t u; } b; b.f = x; return b.u; }
inline bool duo_ge(float a, float b) { return duo_bits(a) >= duo_bits(b); }
inline bool duo_lt(float a, float b) { return duo_bits(a) < duo_bits(b); }

// The master gain and the output limiter (2026-12-05). audio/out saturates
// at full scale (__SSAT(x, 28), +-1 in Q27, and the firmware's codec copy
// again): a hard clip. TYPE I keeps its pass band at every RESONANCE and
// whistles loudly, so the voice reached 2.0 on the brass preset's mixer at
// RESONANCE 70 and up, and 4.4 with every source and the input at full
// (tests/test_duo.cpp test_output_level), clipped at any volume. So the
// master gain (VOL, duo_ctl's (VOL/127)^2, the `master` argument of
// render) is applied here, inside the VCA's per-sample level ramp, as
// gain/vca ramped it across the block (the patch has no gain/vca since),
// and after it the output passes a memoryless soft limiter:
// y = x for |x| <= k = kDuoLimKnee (bit for bit: every preset at the
// power-on volume stays below it and is unchanged), above it
//     y = sign(x) (L - (L - k)^2 / (|x| + L - 2k)),   L = kDuoLimCeil.
// Continuous with slope 1 at |x| = k (y = k there, dy/dx = (L - k)^2 / D^2
// = 1 with D = |x| + L - 2k = L - k), increasing, and |y| < L for every
// finite x: D > L - k > 0 when |x| > k, so the subtracted term is
// positive. In float y = fl(L - q) with q >= 0, so |y| <= fl(L) = 0.995
// (rounding is monotone and exact at L): below 1 at any VOL, so
// (int32_t)(y 2^27) < 2^27 and audio/out never saturates. (Infinity gives
// L and NaN stays NaN in the host build; the board compiles with
// -ffast-math, where only finite inputs are promised.) TYPE I keeps being
// the louder filter, its peaks above k rounded off; the limiter adds
// harmonics only while it acts (at 48 kHz: aliasing there is accepted).
// Cost: an integer test of the bits per output sample, a division only
// above the knee; the master gain rides on the level ramp at no cost.
const float kDuoLimKnee = 0.8f;      // its bits are 0x3F4CCCCD (the test below)
const float kDuoLimCeil = 0.995f;
const float kDuoLimC = (kDuoLimCeil - kDuoLimKnee) * (kDuoLimCeil - kDuoLimKnee);
const float kDuoLimD = kDuoLimCeil - 2.0f * kDuoLimKnee;
inline float duo_limit(float x) {
    const uint32_t u = raw_fbits(x);
    if ((u & 0x7FFFFFFFu) <= 0x3F4CCCCDu) return x;  // |x| <= 0.8 (+-0, denormals included)
    const float y = kDuoLimCeil - kDuoLimC / (__builtin_fabsf(x) + kDuoLimD);
    return raw_bitsf(raw_fbits(y) | (u & 0x80000000u));  // y > 0: the sign of x
}

struct DuoOsc {
    float p1, p2;      // phases [0, 1)
    bool hi1, hi2;     // pulse states (high on [0, w))
    float dly[NUM_DS]; // the five signals one sample late, with their residuals

    void init() {
        p1 = 0.0f;
        p2 = 0.37f;  // free-running oscillators do not start in phase
        hi1 = hi2 = true;  // p < w for both at these phases and w = 0.5
        for (int i = 0; i < NUM_DS; i++) dly[i] = 0.0f;
    }

    // Insertion into a list kept in time order (the earliest, largest d, first).
    static void ev_add(DuoEvent *ev, int &n, float d, int kind, float h) {
        if (n >= kDuoMaxEv) return;
        d = clampf(d, 0.0f, 1.0f);
        int i = n++;
        while (i > 0 && ev[i - 1].d < d) { ev[i] = ev[i - 1]; i--; }
        ev[i].d = d;
        ev[i].kind = kind;
        ev[i].h = h;
    }

    // One oversampled sample. dt, idt: phase steps and their inverses; w1, w2:
    // pulse widths. out: the five band-limited signals of the PREVIOUS sample
    // (one sample late, complete); naive: the naive signals of this one.
    void step(float dt1, float id1, float dt2, float id2, float w1, float w2, bool sync,
              float *out, float *naive) {
        DuoEvent ev[kDuoMaxEv];
        int ne = 0;
        // VCO1
        float q1 = p1 + dt1;
        const bool wrap1 = duo_ge(q1, 1.0f);
        if (wrap1) {
            q1 -= 1.0f;
            ev_add(ev, ne, q1 * id1, DE_W1, 0.0f);
            if (duo_ge(q1, w1)) ev_add(ev, ne, (q1 - w1) * id1, DE_F1, 0.0f);
        } else if (duo_lt(p1, w1) && duo_ge(q1, w1)) {
            ev_add(ev, ne, (q1 - w1) * id1, DE_F1, 0.0f);
        }
        // VCO2: natural edges, and the sync reset at VCO1's edge
        float q2;
        if (sync && wrap1) {
            const float dw = clampf(q1 * id1, 0.0f, 1.0f);  // VCO1's edge, dw samples ago
            float rph = p2 + (1.0f - dw) * dt2;             // VCO2's phase at that instant
            if (duo_ge(rph, 1.0f)) {                              // a natural edge before it
                rph -= 1.0f;
                ev_add(ev, ne, dw + rph * id2, DE_W2, 0.0f);
                if (duo_ge(rph, w2)) ev_add(ev, ne, dw + (rph - w2) * id2, DE_F2, 0.0f);
            } else if (duo_lt(p2, w2) && duo_ge(rph, w2)) {
                ev_add(ev, ne, dw + (rph - w2) * id2, DE_F2, 0.0f);
            }
            ev_add(ev, ne, dw, DE_R2, 2.0f * rph);  // the saw 1 - 2 rph jumps to 1
            q2 = dw * dt2;
            if (duo_ge(q2, w2)) ev_add(ev, ne, (q2 - w2) * id2, DE_F2, 0.0f);
        } else {
            q2 = p2 + dt2;
            if (duo_ge(q2, 1.0f)) {
                q2 -= 1.0f;
                ev_add(ev, ne, q2 * id2, DE_W2, 0.0f);
                if (duo_ge(q2, w2)) ev_add(ev, ne, (q2 - w2) * id2, DE_F2, 0.0f);
            } else if (duo_lt(p2, w2) && duo_ge(q2, w2)) {
                ev_add(ev, ne, (q2 - w2) * id2, DE_F2, 0.0f);
            }
        }
        p1 = q1;
        p2 = q2;
        // the steps in time order: their heights, and the residuals for this
        // sample (cur) and the one before (dly, still unsent)
        float cur[NUM_DS] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
        for (int e = 0; e < ne; e++) {
            const float d = ev[e].d;
            const float ra = blep_r(d), rb = blep_r(d - 1.0f);  // after, before
            float h[NUM_DS] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
            const bool x0 = hi1 != hi2;
            switch (ev[e].kind) {
            case DE_W1: h[DS_SAW1] = 2.0f; if (!hi1) { hi1 = true; h[DS_PUL1] = 2.0f; } break;
            case DE_F1: if (hi1) { hi1 = false; h[DS_PUL1] = -2.0f; } break;
            case DE_W2: h[DS_SAW2] = 2.0f; if (!hi2) { hi2 = true; h[DS_PUL2] = 2.0f; } break;
            case DE_R2: h[DS_SAW2] = ev[e].h; if (!hi2) { hi2 = true; h[DS_PUL2] = 2.0f; } break;
            default: if (hi2) { hi2 = false; h[DS_PUL2] = -2.0f; } break;
            }
            const bool x1 = hi1 != hi2;
            if (x1 != x0) h[DS_RING] = x1 ? 2.0f : -2.0f;
            for (int s = 0; s < NUM_DS; s++) {
                cur[s] += h[s] * ra;
                dly[s] += h[s] * rb;
            }
        }
        // a width that moved past the phase flips a pulse with no edge in
        // time: a step now (rare under PWM; unsmoothed)
        const bool h1n = duo_lt(p1, w1), h2n = duo_lt(p2, w2);
        if (h1n != hi1 || h2n != hi2) {
            const bool x0 = hi1 != hi2;
            const float r0 = blep_r(0.0f);
            if (h1n != hi1) { cur[DS_PUL1] += (h1n ? 2.0f : -2.0f) * r0; hi1 = h1n; }
            if (h2n != hi2) { cur[DS_PUL2] += (h2n ? 2.0f : -2.0f) * r0; hi2 = h2n; }
            const bool x1 = hi1 != hi2;
            if (x1 != x0) cur[DS_RING] += (x1 ? 2.0f : -2.0f) * r0;
        }
        naive[DS_SAW1] = 1.0f - 2.0f * p1;
        naive[DS_PUL1] = hi1 ? 1.0f : -1.0f;
        naive[DS_SAW2] = 1.0f - 2.0f * p2;
        naive[DS_PUL2] = hi2 ? 1.0f : -1.0f;
        naive[DS_RING] = hi1 != hi2 ? 1.0f : -1.0f;
        for (int s = 0; s < NUM_DS; s++) {
            out[s] = dly[s];
            dly[s] = naive[s] + cur[s];
        }
    }
};

// The envelopes, per 48 kHz sample (see the header).
// The sustain level follows its value in 3 ms, not in one sample (a preset or
// the SUSTAIN fader stepped a held note's VCA: a click, 2026-12-05).
const float kDuoSusSlew = 0.006920f;  // 1 - exp(-1/(3 ms x 48 kHz))
// A filter switch (TYPE I / II, by button or preset) crossfades from the old
// filter to the new one, which starts from rest, in 5 ms at 96 kHz.
const float kDuoXfStep = 1.0f / 480.0f;

struct DuoAdsr {
    enum { IDLE, ATTACK, DECAY, SUSTAIN, RELEASE };
    float x;
    int stage;
    void init() { x = 0.0f; stage = IDLE; }
};

// log2(hz / 440) without libm, for VCO1's low-frequency mode (per sub-block):
// the float's exponent plus ln m for its mantissa m in [1, 2) from the
// series ln m = 2 (s + s^3/3 + s^5/5 + s^7/7 + ...), s = (m - 1)/(m + 1) in
// [0, 1/3): the terms dropped sum to under 2 (1/3)^9/9 / (1 - 1/9) = 1.3e-5
// (proved), 1.8e-5 octave; one division. The tests check it.
inline float duo_log2_ratio(float hz) {
    float x = hz * (1.0f / 440.0f);
    if (x < 1e-9f) x = 1e-9f;
    union { float f; uint32_t u; } v;
    v.f = x;
    const int e = (int)((v.u >> 23) & 255) - 127;
    v.u = (v.u & 0x007FFFFFu) | 0x3F800000u;
    const float s = (v.f - 1.0f) / (v.f + 1.0f), s2 = s * s;
    const float ln = 2.0f * s * (1.0f + s2 * (1.0f / 3.0f + s2 * (1.0f / 5.0f + s2 * (1.0f / 7.0f))));
    return (float)e + 1.44269504f * ln;
}

const float kDuoFloor = 1e-4f;  // -80 dB of noise at the VCF's input: its self-oscillation starts
                                // from silence, as the analog filter's own noise lets it (assumed)

struct DuoVoice {
    HalfbandCoefs hc;
    Halfband dec;
    OtaSvf svf;            // TYPE I
    TransistorLadder lad;  // TYPE II
    DuoOsc osc;
    DuoAdsr adsr;
    float ar;              // the AR's value
    bool gate_prev;        // the envelopes' gate at the last sample
    RawRng rng;
    float pk0, pk1, pk2;   // pink filter states
    float m;               // the CV memory (MIDI note), glided
    bool m_primed;
    uint32_t trig_seen;
    float lfo_ph;          // LFO phase [0, 1)
    float sh_held, sh_out; // S/H value and its lagged output
    float shm;             // the S/H mixer, last oversampled sample
    float dt1, dt2, id1, id2, gv;  // end of the last sub-block (gv: g, or G for the ladder)
    float gvo;             // the fading filter's coefficient, interpolated as gv
    bool gv_new;           // the switched-in filter takes its coefficient at once (it starts from rest)
    int type_prev;
    int type_old;          // the filter fading out after a switch
    float xf;              // the crossfade's position, 1 = done
    // gains at the end of the last block, interpolated per sample (no zipper
    // or step when a knob, a fader or a preset moves them)
    float c_l1, c_l2, c_lnr, c_lin, c_vad, c_var, c_vg, c_lvl, c_ghp;
    bool gains_primed;
    float mix_hp;          // the mixer's coupling high-pass (C1 [SM 2.3.1]), state
    float hp_s;            // HPF state (48 kHz)
    float dc_x, dc_y;      // output DC blocker
    float in_prev;         // the external input's last sample (upsampler)

    void init() {
        raw_halfband_design(hc);
        dec.init();
        svf.init(kDuoOta1, kDuoOta2, kDuoKnee, kDuoDiode);
        lad.init(kDuoLadDrive);
        osc.init();
        adsr.init();
        ar = 0.0f;
        gate_prev = false;
        rng.s = 0x2545F491u;
        pk0 = pk1 = pk2 = 0.0f;
        m = 48.0f;
        m_primed = false;
        trig_seen = 0;
        lfo_ph = 0.0f;
        sh_held = sh_out = shm = 0.0f;
        dt1 = dt2 = 0.0f;
        id1 = id2 = 1.0f;
        gv = gvo = 0.0f;
        gv_new = false;
        type_prev = -1;
        type_old = DUO_TYPE1;
        xf = 1.0f;
        c_l1 = c_l2 = c_lnr = c_lin = c_vad = c_var = c_vg = c_lvl = c_ghp = 0.0f;
        gains_primed = false;
        mix_hp = hp_s = 0.0f;
        dc_x = dc_y = 0.0f;
        in_prev = 0.0f;
    }

    static float note_dt(float note) {
        return clampf(440.0f * fast_exp2((note - 69.0f) * (1.0f / 12.0f)) / kDuoRate, 1e-7f, kDuoMaxDt);
    }

    // The filter coefficient at the oversampled rate: g = tan / kDuoCal1 for
    // TYPE I, G = g/(1 + g) for TYPE II (raw's clamps keep fc in [5 Hz,
    // 22 kHz]).
    static float vcf_coef(int type, float oct) {
        const float fc = kDuoCutLo * fast_exp2(clampf(oct, -2.0f, 10.5f));
        return type == DUO_TYPE1 ? raw_g(fc) * (1.0f / kDuoCal1) : raw_G(fc);
    }
    // RESONANCE r: TYPE II's feedback k, the threshold 4 at r = 1/2, then
    // up to 1.1 x it at r = 1; TYPE I's damping q, from q0 at r = 0 to 0 at
    // r = 1/2 (the threshold: "Resonance 1/2 to self oscillate" [SM 1.9]),
    // then to kDuoQMin at r = 1.
    static float feedback(int type, float r) {
        r = clampf(r, 0.0f, 1.0f);
        if (type == DUO_TYPE1) return r <= 0.5f ? kDuoQ0 * (1.0f - 2.0f * r) : kDuoQMin * (2.0f * r - 1.0f);
        return r <= 0.5f ? 8.0f * r : 4.0f + (kDuoLadMax - 4.0f) * (2.0f * r - 1.0f);
    }

    // One block of kBlock samples at 48 kHz; in: the external input (48 kHz).
    // master: the volume (duo_ctl's bus().master, 0..1), applied before the
    // output limiter (see duo_limit); 1 where no controller sets it
    void render(const DuoBus &b, const float *in, float *out, float master = 1.0f) {
        // ---- per block: triggers, envelope coefficients, constants
        const bool key_trig = b.trig != trig_seen;
        trig_seen = b.trig;
        if (key_trig) lfo_ph = 0.0f;  // the key's trigger discharges the LFO's integrator [SM 2.5.2]
        const float ca = one_pole_coef(b.a_a, kSampleRate, kLog2_3);
        const float cd = one_pole_coef(b.a_d, kSampleRate, kLog2_100);
        const float cr = one_pole_coef(b.a_r, kSampleRate, kLog2_100);
        const float sus = clampf(b.a_s, 0.0f, 1.0f);
        const float cra = one_pole_coef(b.r_a, kSampleRate, kLog2_20);
        const float crr = one_pole_coef(b.r_r, kSampleRate, kLog2_100);
        const float cg = b.glide_tau > 0.0f ? one_pole_coef(b.glide_tau, kDuoCtlRate, kLog2_E) : 1.0f;
        const float cl = b.sh_lag > 0.0f ? one_pole_coef(b.sh_lag, kDuoCtlRate, kLog2_E) : 1.0f;
        const float l1 = kDuoLvl * b.lvl1, l2 = kDuoLvl * b.lvl2, lnr = kDuoLvl * b.lvl_nr;
        const float lin = clampf(b.input, 0.0f, 1.0f);
        const int type = b.vcf_type == DUO_TYPE2 ? DUO_TYPE2 : DUO_TYPE1;
        if (type != type_prev) {  // a filter switched in starts from rest; the old one fades out
            if (type_prev >= 0 && xf < 1.0f && type == type_old) {  // switched back mid-fade: reverse it
                type_old = type_prev;
                xf = 1.0f - xf;
            } else {
                if (type == DUO_TYPE1) svf.init(kDuoOta1, kDuoOta2, kDuoKnee, kDuoDiode);
                else lad.init(kDuoLadDrive);
                if (type_prev >= 0) { type_old = type_prev; xf = 0.0f; }
            }
            gvo = gv;       // the old filter goes on from its coefficient
            gv_new = true;  // the new one takes its own at once (below)
            type_prev = type;
        }
        const float ksvf = feedback(DUO_TYPE1, b.res);
        lad.set_k(feedback(DUO_TYPE2, b.res));
        // The HPF is always in: at FREQ 0 its corner drops to 5 Hz (below the
        // output's own 5 Hz DC blocker) instead of switching the filter out,
        // which stepped the output by the low-passed part of the signal (a
        // click at a preset change, 2026-12-05). Its coefficient is ramped.
        const float Ghp_t = q_G(b.hpf_hz > kDuoCutLo ? clampf(b.hpf_hz, kDuoCutLo, 16000.0f) : 5.0f);  // 48 kHz one-pole
        const float mixc = 2.0f * kPi * 5.0f / kDuoRate;                 // coupling: 5 Hz
        const float dc_r = 1.0f - 2.0f * kPi * 5.0f / kSampleRate;
        const bool audio_fm2 = b.fm2_mix != 0.0f, audio_fv = b.f_shmix != 0.0f;
        const float lvl = clampf(b.level, 0.0f, 4.0f) * clampf(master, 0.0f, 1.0f);  // the volume rides on the level ramp
        if (!gains_primed) {
            c_l1 = l1; c_l2 = l2; c_lnr = lnr; c_lin = lin;
            c_vad = b.vca_adsr; c_var = b.vca_ar; c_vg = b.vca_gain; c_lvl = lvl;
            c_ghp = Ghp_t;
            gains_primed = true;
        }
        const float kI = 1.0f / (float)kBlock;
        const float d_l1 = (l1 - c_l1) * kI, d_l2 = (l2 - c_l2) * kI, d_lnr = (lnr - c_lnr) * kI, d_lin = (lin - c_lin) * kI;
        const float d_vad = (b.vca_adsr - c_vad) * kI, d_var = (b.vca_ar - c_var) * kI, d_vg = (b.vca_gain - c_vg) * kI;
        const float d_lvl = (lvl - c_lvl) * kI;
        const float d_ghp = (Ghp_t - c_ghp) * kI;
        const bool noise_on = lnr > 0.0f || c_lnr > 0.0f;
        float xin = in_prev;

        for (int sb = 0; sb < kBlock; sb += kDuoSub) {
            // ---- control rate: LFO, S/H, the memory, pitches, cutoff
            lfo_ph += b.lfo_hz * (1.0f / kDuoCtlRate);
            bool lfo_rise = false;
            if (lfo_ph >= 1.0f) { lfo_ph -= (float)(int32_t)lfo_ph; lfo_rise = true; }
            if (key_trig && sb == 0) lfo_rise = true;  // restarted at 0: the square rises
            const float lsin = fast_sin(2.0f * kPi * lfo_ph);
            const bool lhigh = lfo_ph < 0.5f;
            const float lsq = lhigh ? 1.0f : 0.0f;
            // S/H: sample the S/H mixer at a trigger, then the lag
            if ((b.sh_kbd && key_trig && sb == 0) || (!b.sh_kbd && lfo_rise)) sh_held = shm;
            sh_out += cl * (sh_held - sh_out);
            // the CV memory: through the portamento RC while a key is down
            if (!m_primed) { m = b.cv_lo; m_primed = true; }
            if (b.gate) m += cg * (b.cv_lo - m);
            const float e_adsr = adsr.x, e_ar = ar;
            const float kcv = m + b.transpose + b.bend;
            const float vib = b.vib * lsin;
            float n1 = b.lf1 ? 69.0f + 12.0f * duo_log2_ratio(b.lf_hz) + b.tune1  // keyboard disconnected
                             : kcv + b.tune1;
            n1 += vib + 12.0f * (b.fm1_sin * lsin + b.fm1_sq * lsq + b.fm1_sh * sh_out + b.fm1_adsr * e_adsr);
            const float n2 = kcv + b.diff + b.tune2 + vib +
                             12.0f * (b.fm2_sin * lsin + b.fm2_sq * lsq + b.fm2_sh * sh_out + b.fm2_adsr * e_adsr);
            const float ndt1 = note_dt(n1), ndt2 = note_dt(n2);
            const float nid1 = 1.0f / ndt1, nid2 = 1.0f / ndt2;
            const float voct = b.vcf_oct + b.f_kbd * (kcv - 60.0f) * (1.0f / 12.0f) + b.f_sh * sh_out +
                               b.f_lfo * lsin + b.f_adsr * e_adsr + b.f_ar * e_ar;
            const float ngv = vcf_coef(type, voct);
            if (gv_new) { gv = ngv; gv_new = false; }
            const float gold = xf < 1.0f ? vcf_coef(type_old, voct) : gvo;
            const float dgvo = (gold - gvo) * (1.0f / (float)(kDuoSub * kDuoOver));
            if (dt1 <= 0.0f) { dt1 = ndt1; dt2 = ndt2; id1 = nid1; id2 = nid2; gv = ngv; }
            const float inv = 1.0f / (float)(kDuoSub * kDuoOver);
            const float ddt1 = (ndt1 - dt1) * inv, ddt2 = (ndt2 - dt2) * inv;
            const float did1 = (nid1 - id1) * inv, did2 = (nid2 - id2) * inv;
            const float dgv = (ngv - gv) * inv;
            const float w1 = clampf(b.pw1 - b.pwm1_lfo * lsin - b.pwm1_adsr * e_adsr, 0.05f, 0.95f);
            const float w2 = clampf(b.pw2 - b.pwm2_lfo * lsin - b.pwm2_adsr * e_adsr, 0.05f, 0.95f);

            for (int i = sb; i < sb + kDuoSub; i++) {
                c_l1 += d_l1; c_l2 += d_l2; c_lnr += d_lnr; c_lin += d_lin;
                c_vad += d_vad; c_var += d_var; c_vg += d_vg; c_lvl += d_lvl; c_ghp += d_ghp;
                // ---- envelopes (48 kHz): gate and trigger from the keys or the LFO
                const bool kg = b.gate;
                bool g, t;
                if (b.repeat == DUO_KYBD) { g = kg; t = key_trig && i == 0; }
                else if (b.repeat == DUO_KREPEAT) { g = kg && lhigh; t = kg && lfo_rise && i == sb; }
                else { g = lhigh; t = lfo_rise && i == sb; }
                if (g && (t || !gate_prev)) adsr.stage = DuoAdsr::ATTACK;  // from where it is
                if (!g && gate_prev) adsr.stage = DuoAdsr::RELEASE;
                gate_prev = g;
                switch (adsr.stage) {
                case DuoAdsr::ATTACK:
                    adsr.x += ca * (1.5f - adsr.x);
                    if (adsr.x >= 1.0f) { adsr.x = 1.0f; adsr.stage = DuoAdsr::DECAY; }
                    break;
                case DuoAdsr::DECAY:
                    adsr.x += cd * (sus - adsr.x);
                    if (absf(adsr.x - sus) < 1e-4f) { adsr.x = sus; adsr.stage = DuoAdsr::SUSTAIN; }
                    break;
                case DuoAdsr::SUSTAIN:
                    adsr.x += kDuoSusSlew * (sus - adsr.x);
                    break;
                case DuoAdsr::RELEASE:
                    adsr.x -= cr * adsr.x;
                    if (adsr.x < 1e-5f) { adsr.x = 0.0f; adsr.stage = DuoAdsr::IDLE; }
                    break;
                default:
                    adsr.x = 0.0f;
                }
                ar += g ? cra * (1.0f - ar) : -crr * ar;

                // ---- the oscillators, the mixer and the VCF (96 kHz)
                float y2[kDuoOver];
                const float xi[kDuoOver] = {0.5f * (xin + in[i]), in[i]};
                xin = in[i];
                for (int o = 0; o < kDuoOver; o++) {
                    dt1 += ddt1; dt2 += ddt2; id1 += did1; id2 += did2; gv += dgv;
                    float d2 = dt2, i2 = id2;
                    if (audio_fm2) {  // the S/H mixer on VCO2, per sample
                        d2 = clampf(dt2 * fast_exp2(b.fm2_mix * shm), 1e-7f, kDuoMaxDt);
                        i2 = 1.0f / d2;
                    }
                    float sg[NUM_DS], nv[NUM_DS];
                    osc.step(dt1, id1, d2, i2, w1, w2, b.sync, sg, nv);
                    // noise: white, and pink (P. Kellet's economy filter)
                    const float wn = rng.uni();
                    pk0 = 0.99765f * pk0 + wn * 0.0990460f;
                    pk1 = 0.96300f * pk1 + wn * 0.2965164f;
                    pk2 = 0.57000f * pk2 + wn * 1.0526913f;
                    const float pink = 0.25f * (pk0 + pk1 + pk2 + wn * 0.1848f);
                    // the S/H mixer (naive values: it modulates)
                    shm = b.shm_saw1 * nv[DS_SAW1] + b.shm_sq1 * nv[DS_PUL1] + b.shm_noise * pink +
                          b.shm_sq2 * nv[DS_PUL2];
                    // the audio mixer (the oscillators one sample late: sg)
                    float x = c_l1 * (b.sq1 ? sg[DS_PUL1] : sg[DS_SAW1]) + c_l2 * (b.sq2 ? sg[DS_PUL2] : sg[DS_SAW2]);
                    if (noise_on) x += c_lnr * (b.nr_src == DUO_RING ? sg[DS_RING] : b.nr_src == DUO_WHITE ? wn : pink);
                    x += c_lin * xi[o];
                    mix_hp += mixc * (x - mix_hp);  // the coupling capacitor
                    x = x - mix_hp + kDuoFloor * wn;
                    // the VCF
                    float gnow = gv;
                    if (audio_fv) gnow = vcf_coef(type, voct + b.f_shmix * shm);
                    float yv = type == DUO_TYPE1 ? svf.process(x, gnow, ksvf) : lad.process(x, gnow);
                    if (xf < 1.0f) {  // the old filter, fading out
                        gvo += dgvo;
                        const float go = audio_fv ? vcf_coef(type_old, voct + b.f_shmix * shm) : gvo;
                        const float yo = type_old == DUO_TYPE1 ? svf.process(x, go, ksvf) : lad.process(x, go);
                        yv = yo + xf * (yv - yo);
                        xf += kDuoXfStep;
                    }
                    y2[o] = yv;
                }
                float y = dec.process(hc, y2[0], y2[1]);
                // HPF (48 kHz, one pole, no resonance)
                const float v = c_ghp * (y - hp_s);
                const float lp = v + hp_s;
                hp_s = lp + v;
                y -= lp;
                // VCA: the envelope it follows, plus GAIN
                const float a = clampf(c_vad * adsr.x + c_var * ar + c_vg, 0.0f, 1.0f);
                y *= a * c_lvl;
                const float oo = y - dc_x + dc_r * dc_y;
                dc_x = y;
                dc_y = oo;
                out[i] = duo_limit(oo);  // below the board's clip at any volume
            }
        }
        in_prev = xin;
    }
};

}  // namespace freak

#endif
