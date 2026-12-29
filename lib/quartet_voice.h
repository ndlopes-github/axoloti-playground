// quartet_voice.h: the "quartet" patch's voice, after the Roland Jupiter-4.
//
// Signal path (the Jupiter-4 owner's manual; Nuno's unit where the manual's
// scan is unclear): VCO (saw, square, pulse in four widths, pulse with PWM
// from the LFO, or off; and a triangle, which the Jupiter-4 lacks: Nuno
// asked for it as the power-on wave) + a square sub-oscillator an octave
// down + noise + the external audio input (INPUT; each sounding voice
// filters its own copy, so the keys gate it and set its cutoff) ->
// high-pass (1-pole, no resonance) -> low-pass (4-pole OTA cascade,
// resonance up to self-oscillation) -> VCA. One ADSR per voice, with
// settings shared by all voices, drives the low-pass (either polarity) and
// the VCA; VCA GATE gives the VCA the key's gate instead (Nuno's
// simplification: the Jupiter-4 has two ADSRs). Shared modulators
// (QuartetMod): the LFO (sine, square, saw, inverted saw, 0.1-80 Hz, fading
// in over the delay time after a fresh key) and the S&H: noise sampled at
// the trigger generator's rate (1-25 Hz) moves the low-pass cutoff, as the
// manual's "SAMPLE AND HOLD with NOISE as the sample source".
//
// Low-pass. The Jupiter-4's is a cascade of four OTA one-poles with
// resonance feedback, limited by diodes (AMSynths, who sell a clone; BA662
// OTAs on early voice cards, the IR3109 on later ones). Model, per stage i,
// with y_0 = u:
//   dy_i/dt = wc T(c (y_{i-1} - y_i)) / c,   u = x - F(y_4),
// where T is the OTA's tanh-shaped transfer, c sets how hard the stages are
// driven, and F(y) = L f(k y / L) is the resonance feedback k y limited at
// +-2L/3 (f the cubic soft clip x - x^3/3, +-2/3 outside [-1, 1]: odd,
// nondecreasing, C^1). T here is the rational stand-in
//   T(z) = z (27 + z^2) / (27 + 9 z^2) on |z| <= 3, sign(z) outside,
// odd, C^1, nondecreasing (T'(z) = 9 (z^2 - 9)^2 / (27 + 9 z^2)^2 >= 0)
// and bounded by 1; sigma(z) = T(z)/z is in (0, 1]. For small signals
// (c -> 0, L -> inf) the model is the linear ladder Y/X = P/(1 + k P),
// P = (wc/(s + wc))^4, which self-oscillates at wc from k = 4.
//
// Discretisation. The trapezoidal rule (TPT) gives, per stage with input v
// and state s, the implicit equation y = s + (g/c) T(c (v - y)), i.e.
// y = s + g sigma(z) (v - y) with z = c (v - y), g = tan(pi fc/fs)
// prewarped; then s' = 2y - s. For a given sigma the stage is the linear
// one-pole y = G v + (1 - G) s with G = a/(1 + a), a = g sigma. Each sample
// takes two passes over the cascade with sigma fixed:
//  - predictor: sigma_i at the previous sample's differences z_i (each OTA
//    at the gain its last input difference allowed it: the "cheap
//    non-linear zero-delay filters" shortcut, Teemu Voipio, KVR forum);
//  - corrector: sigma_i at the differences the predictor gives for this
//    sample, i.e. one fixed-point step on the implicit equations.
// The lag-one predictor alone drifts with frequency: self-oscillating at
// RESONANCE 1 it ran at 0.88 fc at 300 Hz but 0.96 fc at 4 kHz, where the
// exact implicit solve runs at 0.866-0.870 fc (and 0.878 at 10 kHz) with a
// steady level. With the corrector: 0.866-0.877 fc to 4 kHz, 0.898 fc at
// 10 kHz, and waveforms within 0.3 % rms of the exact solve (measured
// against a double-precision implicit solve, tests/test_quartet.cpp; not
// a proof of convergence of the fixed-point step).
// With the sigma_i fixed the cascade is linear: y_4 = Gm u + S, Gm = prod
// G_i, S its output for u = 0. The feedback u = x - F(y_4) leaves one
// scalar equation per pass,
//   r(y) = y + Gm F(y) - Gm x - S = 0.
// F is nondecreasing, so r' = 1 + Gm F' >= 1: r is strictly increasing and
// onto R, and the root exists and is unique for every setting (proved).
// Solve. With w = k y/L, b = k A/L (A = Gm x + S) and beta = k Gm, the
// equation is h(w) = w + beta f(w) = b, h odd and increasing; beta <=
// kQResMax Gmax^4 < 1.8. (i) If |b| >= h(1) = 1 + 2 beta/3, then |w| >= 1,
// f(w) = +-2/3 and w = b -+ 2 beta/3 exactly. (ii) Otherwise |w| < 1, where
// h(w) = (1 + beta) w - beta w^3/3 is concave on [0, 1] (convex on
// [-1, 0]); so for b > 0 (the case b < 0 is symmetric)
// (1 + 2 beta/3) w <= h(w) <= (1 + beta) w there, and the root is
// w = b/(1 + beta s) with s = f(w)/w in [2/3, 1]. The start takes s from
// a nearby w (the previous sample's for the predictor, the predictor's for
// the corrector), clamped to [2/3, 1], so it lies in that bracket. Newton on
// the concave increasing cubic rises monotonically to the root from a start
// left of it; from a start right of it the first step lands left of the
// root but at or above b (1 - beta/3)/(1 + 2 beta/3) > 0 (f' >= 1 bounds
// the step by h(w0) - b <= b (beta/3)/(1 + 2 beta/3)), and the monotone
// case follows. So the iterates stay in [0, 1], where the cubic form holds
// (proved). The predictor takes the start alone (its root only places the
// corrector's sigma); the corrector takes kQNewton = 2 steps, which leave
// at most 6e-6 in y on a saw swept 50 Hz - 18 kHz at RESONANCE 1, at 1x
// and 2x the voice's level (measured). Divisions per sample: 2 for the
// stage gains, 1 + 1 + 2 for the solves.
//
// Stability. sigma <= 1 and the cutoff is clamped to kQMaxCut, so every
// stage has G in (0, Gmax], Gmax = gmax/(1 + gmax), gmax = tan(pi kQMaxCut
// / fs) = 3.73. For one stage with input |v| <= V and |s| <= rho V, where
// rho = max(1, Gmax/(1 - Gmax)) = 3.73: s' = 2 G v + (1 - 2G) s, so for
// G <= 1/2 |s'| <= 2GV + (1 - 2G) rho V <= rho V, and for G > 1/2
// |s'| <= 2GV + (2G - 1) rho V <= rho V because rho >= G/(1 - G); and
// |y| <= G V + (1 - G) rho V <= rho V. Whatever the solve returns, the
// fed-back F is bounded by 2L/3, so |u| <= |x| + 2L/3 and, stage by stage,
// |y_4| <= rho^4 (sup|x| + 2L/3), for every setting and every time-varying
// sigma_i and cutoff (proved, exact arithmetic; the bound is loose).
//
// The board's low-pass (2026-12-05; OtaCascade in lib/ladder_nl.h). From
// the JP-4 Service Notes (2nd ed., archive.org roland_JP-4_SERVICE_NOTES):
// "IC11 is the high-pass filter. IC12-IC15 are the low-pass filters. IC17
// is the circuit for setting Q" (the resonance through an OTA, so the
// feedback is voltage-controlled); BA662 OTAs on module boards 181-020C/D,
// the IR3109 (four OTAs with buffers) on 181-020E ("VCFs configurations
// are simplified and leveled by using IR3109"); the four modules "begin
// resonating simultaneously when RES is raised to 7-8" (sec. 11-A); the
// level in resonance "depends greatly on RES knob position", 200-300 mVp-p
// near the onset (sec. 11) against 450 mVp-p for a note at the output
// (sec. 28); the resonating filters are scaled against the keyboard and
// "will never track as well as the oscillators" (sec. 12). The scan's
// schematics do not show the attenuators, so the drive is assumed. Here:
// the OtaLadder model above with stage 1 alone saturating (its input
// difference carries the whole input minus the feedback; stages 2-4 see
// low-passed signals), solved exactly with the limited feedback, so
// loud edges slew at low cutoffs as an OTA does (a saw + sub at C3 through
// a 300 Hz cutoff: 8 % rms from linear stages, the full four-stage model
// 11.5 %); resonance onset at RESONANCE 0.75; the pass band falls with
// the resonance as in any such ladder (no compensation shown or known:
// assumed). Ladder4 (below) is the 2026-12-03 board filter, kept behind
// kQOtaFilter until the board's DSP load is measured.
//
// Oscillators, at 48 kHz without oversampling (4 voices; raw's 2x would not
// fit): the saw 2p - 1, the pulse saw(p) - saw(p - w) (zero mean for every
// width w), the square as the pulse at w = 1/2, the triangle 1 - 4 |p - 1/2|
// with a 4-point BLAMP (the integral of the BLEP below) at its two corners
// (measured alias-to-signal ratio to 20 kHz: -89 dB at C4, -78 at C6, -76
// at C7; a naive triangle: -69, -50, -42), and the sub as a flip-flop
// that toggles at each saw reset, so it is phase-locked an octave down as
// on the Jupiter-4. Every edge gets a 4-point BLEP residual (integrated
// cubic B-spline, two samples each side); the sub's edges fall where the
// saw's do. Measured alias-to-signal ratio of the saw to 20 kHz: -57 dB at
// C4, -50 dB at C6, -48 dB at C7 (the 2-point PolyBLEP of raw_voice.h at
// 48 kHz: -43, -36, -34 dB). The B-spline also rolls the top octave off
// a little (sinc^4: -6.6 dB at 16 kHz, against sinc^2's -3.3 dB).
//
// Additions, for the character of an analog voice (Nuno can veto them):
// DRIFT (MOD knob 4, 0 in every preset) lets each voice wander in pitch, up
// to kQDriftCents, as analog oscillators do; the allocator can offset each
// voice (DETUNE, for unison). The drift was always on until 2026-12-28 (+-3
// cents, a new target every 1.5 s in step for voices struck together);
// Nuno heard it as going out of tune in cycles in UNISON at DETUNE 0: voices
// a few cents apart drift in and out of phase.
//
// Rates. The envelope and the gate ramp run per sample. Pitch and the
// low-pass cutoff are computed every kQSub = 4 samples (12 kHz) and
// interpolated linearly in between (dt, 1/dt and g; an interpolated g
// stays within (0, gmax], so the bounds above hold at every sample). The
// LFO and the S&H are computed per sub-block, once for all voices.
//
// Header-only, C++11, no libm, every struct a POD.
#ifndef QUARTET_VOICE_H
#define QUARTET_VOICE_H

#include <stdint.h>

#include "freak_dsp.h"
#include "ladder_nl.h"

namespace freak {

const int kQSub = 4;                     // samples per pitch/cutoff update
const int kQSubs = kBlock / kQSub;       // sub-blocks per block
const float kQMaxCut = 20000.0f;         // Hz, low-pass cutoff clamp
const float kQMaxDt = 0.24f;             // oscillator: < 1/4 for the 4-point BLEP (11.5 kHz)
// Feedback at RESONANCE 1. The Service Notes' calibration (sec. 11-A) has
// every module "begin resonating simultaneously when RES is raised to
// 7-8" (of 10): k = 4 at RESONANCE 0.75, so kQResMax = 4/0.75 (it was 4.6,
// onset at 0.87, before 2026-12-05; the presets' RESONANCE values were
// scaled by 4.6/5.333 so their feedback stayed the same).
const float kQResMax = 5.3333f;
// The board's low-pass since 2026-12-05 (OtaCascade, lib/ladder_nl.h): the
// four OTA stages with stage 1 saturating, solved with the limited
// feedback. kQDrive: stage 1's OTA drive c (a full saw + sub edge, about
// 1.8, puts z = 0.9 into the OTA: the edge slews at about 3/4 of the
// linear rate). kQFbLim: the feedback limiter's L. Self-oscillation at
// RESONANCE 1 then peaks at 0.38 (0.46 of a saw + sub through the open
// filter; the Service Notes calibrate the resonating modules to 200-300
// mVp-p near the onset against a 450 mVp-p note at the output, sec. 11,
// 28, and say the level "depends greatly on RES"). Stage 1's saturation
// lowers the oscillation by the factor kQCal at RESONANCE 1 (measured,
// tests/test_quartet.cpp); the cutoff coefficient is divided by kQCal so
// the resonating filter sits on its cutoff (the Service Notes, sec. 12,
// scale the resonating filter against the keyboard the same way). Both
// constants assumed (the scan does not show the attenuators), chosen by
// measurement within the 1 % tuning the tests check.
const float kQDrive = 0.75f;
const float kQFbLim = 1.5f;
const float kQCal = 0.9672f;
// true: OtaCascade on the board; false: the 2026-12-03 Ladder4 (linear
// stages, the limiter only). The board said no (2026-12-05, one 1 s reading
// each, four voices): OtaCascade 90.5 % (chord) and 93.5 % (every source,
// full resonance, Ensemble), Ladder4 75 % and 76 %. OtaCascade costs 268
// cycles a sample against 179 on a steady input and more on a hot one (its
// start divides once more per sample when stage 1 saturates); near 100 %
// the firmware mutes, which Nuno heard as clicks. So Ladder4 plays; set
// true to hear the OTA stage (fewer voices held, or a later cheaper solve).
const bool kQOtaFilter = false;
// c: OTA drive. With c = 1 a saw + sub at C3 through the low-pass (no
// resonance) differs from the same filter with linear stages by 12 % rms
// at a 300 Hz cutoff, 3.7 % at 2 kHz and 1.2 % at 8 kHz: the stages
// slew-limit at low cutoffs, as OTAs do. L: the resonance limiter's level;
// with L = 3 self-oscillation at RESONANCE 1 peaks at ~0.45, 0.87-0.90 of
// the cutoff in pitch (a saw + sub through the open filter peaks at 0.82).
// Both chosen by measurement (tests/test_quartet.cpp), not from the circuit.
const float kQOta = 1.0f;
const float kQLim = 3.0f;
const int kQNewton = 2;                  // the corrector's Newton steps after the bracketed start
// DRIFT (2026-12-28, Nuno: "add the drift knob, set all presets without
// drift"). Each voice keeps a wander x in [-1, 1] and a target in [-1, 1);
// its pitch moves by P.drift x, so DRIFT 0 puts every voice exactly on its
// note at once (0 x = 0), and turning the knob scales the wander smoothly
// (3/127 cents a step at most). x follows the target by a one-pole with time
// constant kQDriftTau (per block, coefficient 1/(tau x control rate): the
// exact 1 - e^(-1/(tau fc)) to 6e-5 relative); a new target every
// kQDriftHoldMin to kQDriftHoldMax seconds, each hold drawn per voice, so
// voices struck together do not move in step. x is a convex combination of
// values in [-1, 1], so |pitch offset| <= P.drift, and it moves at most
// 2 / kQDriftTau per second: 2 cents a second at the top. My choices (the
// sources give no drift): +-3 cents at the top, 10-20 s, 3 s.
const float kQDriftCents = 3.0f;         // DRIFT at the top: the wander's peak
const float kQDriftHoldMin = 10.0f;      // s between targets, at least
const float kQDriftHoldMax = 20.0f;      // s, at most
const float kQDriftTau = 3.0f;           // s
const float kQDriftCoef = 1.0f / (kQDriftTau * kControlRate);
// Voice cards (2026-12-03, from the JP-4 Service Notes, 2nd ed., 1981): the
// four voices are not identical. Envelope times: "the other voices may be
// 0 to +40 % slower" than the fastest, which is calibrated; the filters
// "will never track as well as the oscillators" (up to 10 beats per
// second between self-oscillating voices counts as in tolerance). The
// values below lie inside those tolerances; which value each card gets is
// my choice. Cutoff offsets of at most 0.012 octave (0.8 %): at 1 kHz,
// at most 8 beats per second between two voices.
const int kQCards = 4;
static const float kQEnvCard[kQCards] = {1.00f, 1.11f, 1.23f, 1.35f};      // time factors
static const float kQCutCard[kQCards] = {0.010f, -0.007f, 0.004f, -0.012f};  // octaves
const float kQGateTime = 0.002f;         // VCA GATE: 99 % of the edge in 2 ms
const float kQMinAttack = 0.0006f;       // the Jupiter-4's shortest attack
// mix into the filter: the oscillator and noise are switched, as on the
// Jupiter-4; the sub has four levels (Nuno asked), kQLvlSub is the third
const float kQLvlWave = 0.5f, kQLvlSub = 0.4f, kQLvlNoise = 0.35f;
static const float kQSubLevels[4] = {0.0f, 0.2f, kQLvlSub, 0.6f};  // OFF, LOW, MID, HIGH
// External input (line level, +-1 at the codec's full scale) at INPUT 1:
// twice the oscillator's level, so a quiet source can still drive the
// filter; each voice filters its own copy, so four held keys sum four.
const float kQLvlInputMax = 1.0f;
// Above unity (INPUT at 120-127; 2026-12-11 above half travel, 2026-12-18
// Nuno: "gain only at 120-127") the INPUT fader is gain, up to kQInGainMax
// (+12 dB) at the top; unity (119) is kQLvlInputMax.
const float kQInGainMax = 4.0f;
// Above unity (VOLUME at 120-127) the VOLUME fader drives the output stage,
// up to kQDriveMax (+18 dB) over unity (Nuno, 2026-12-11, after the
// Jupiter-4's "VCA Out Level with an Overload Indicator"; no indicator here,
// he asked for none). +18 dB takes a chord that peaks at the knee (below)
// to 5.6 times the knee: deep in the clipping region.
const float kQDriveMax = 8.0f;
// The output stage (q_out_stage): linear up to kQOutKnee, then a soft knee to
// the ceiling kQOutCeil, the codec's full scale, so the voices never clip
// hard. 0.7 (-3.1 dB): the built-in presets' four-note chords at VOLUME
// unity peak below it (tests/test_quartet.cpp test_drive), so up to unity
// the stage leaves what they play alone.
const float kQOutKnee = 0.7f, kQOutCeil = 1.0f;
// FEEDBACK (QuartetVoice): each voice's output after its VCA envelope (not
// its level), DC-blocked, back into its own filter input one sample later:
// the old output-to-input trick, inside each voice (Nuno, 2026-12-11). With
// the loop on, the mixer overloads: the filter input passes q_knee(kQMixKnee,
// kQMixCeil), so the loop stays bounded at any amount (Ladder4's stages are
// linear). kQMixKnee 1.0: a saw + MID sub (0.9) passes linearly; a HIGH sub
// or the noise touches the knee once the loop is on. The loop gain is
// two-way, -kQFbMax .. kQFbMax (Nuno, 2026-12-11: "make the feedback a
// two-way knob"). kQFbMax: the loop gain at either end of the knob, in the
// pass band with RESONANCE 0 and the envelope at 1, where the filters' gain
// is at most 1; inside the ends the linear loop gain is then < 1 in size
// (no self-oscillation without resonance, by the small-gain theorem, either
// sign). A positive loop adds in the pass band (fatter, then the mixer
// overloads) and subtracts at the cutoff, where the 4-pole low-pass turns
// the phase by 180 degrees, so it tames the resonance; a negative loop does
// the opposite: thinner, and it feeds the ring (measured, one voice, A2 saw,
// cutoff 80, 2026-12-11: at RESONANCE 0, +1 adds +10.7 dB rms, -1 takes
// 5.3 dB off; at RESONANCE 0.8 the ring at 1.1 kHz is gone at +0.5, and -1
// doubles the rms). kQFbDc: the DC blocker's one-pole,
// 1 - exp(-2 pi 5 Hz / 48 kHz), below every note's fundamental.
const float kQMixKnee = 1.0f, kQMixCeil = 2.0f;
const float kQFbMax = 1.0f;
const float kQFbDc = 6.5428e-4f;
// The loop gain moves at most kQFbSlew a block, linearly within it: off to
// either end in 15 blocks (5 ms). It moved within one block (0.33 ms) until
// 2026-12-28, when the voices lost their drift and the click test's switch
// (FEEDBACK -1 on at exactly 1 s) landed on an A2 triangle's corner: ratio
// 7.7 against the limit 4; swept over 64 switch moments, +1 reached 4.4 even
// with the drift (the test had passed by its timing).
const float kQFbSlew = kQFbMax / 15.0f;
// A noise floor at -80 dB re 1 at the filter input, always on: as circuit
// noise does, it lets the low-pass start self-oscillating with every
// source switched off.
const float kQFloor = 1e-4f;

enum { QW_SAW, QW_SQUARE, QW_PULSE, QW_PWM, QW_OFF, QW_TRI, NUM_QW };
enum { QL_SINE, QL_SQUARE, QL_SAW, QL_INVSAW, NUM_QL };

// What the voices read, set by the controller once per block.
struct QuartetParams {
    int wave;            // QW_*
    float pw;            // QW_PULSE: width, 0.1 .. 0.5
    float pwm;           // QW_PWM: depth 0..1, width = 0.5 - 0.45 pwm (1 + lfo)/2
    float sub;           // sub-oscillator level into the filter (0 = off; the saw is kQLvlWave)
    bool noise;
    int range;           // octaves from 8': -2 (32') .. +1 (4')
    float hp_hz;         // high-pass cutoff
    float lp_oct;        // low-pass cutoff = 20 Hz 2^lp_oct at note 60, before modulation
    float res;           // 0..1: feedback k = kQResMax res
    float env_vcf;       // octaves at envelope 1
    bool env_inv;        // envelope polarity on the low-pass
    float kybd;          // keyboard follow: 0.1, 0.4, 0.7, 1.0
    float vco_lfo;       // semitones at LFO +-1
    float vcf_lfo;       // octaves at LFO +-1
    float vca_lfo;       // 0..1: gain dips to 1 - vca_lfo
    float sh_vcf;        // octaves at S&H +-1
    float a, d, s, r;    // ADSR: s, s, level, s
    bool vca_gate;       // VCA follows the gate, not the ADSR
    float glide_spo;     // portamento, s an octave (a constant rate), 0 = off
    float bend_st;       // pitch wheel: semitones
    float bend_oct;      // pitch wheel: octaves on the low-pass
    float bend_db;       // pitch wheel: dB on the VCA
    float vib;           // mod wheel: extra semitones of LFO on pitch
    float lfo_hz;
    int lfo_wave;        // QL_*
    float lfo_delay;     // s: the LFO fades in over this time after a fresh key
    float trig_hz;       // trigger generator (S&H; the arpeggiator)
    float level;         // output gain
    float input;         // external audio input into each voice's high-pass, 0 = off
    float fb;            // FEEDBACK: the loop gain, -kQFbMax .. kQFbMax (0 = off: the voice as without it; < 0 subtracts)
    float drift;         // DRIFT: each voice's pitch wander, semitones at its peak (0 = none: every voice exactly on its note)
};

// A silent block, for voices rendered without the external input.
static const float kQSilence[kBlock] = {0.0f};

struct QRng {
    uint32_t s;
    float uni() {  // xorshift32, uniform in [-1, 1)
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return (float)(s >> 8) * (2.0f / 16777216.0f) - 1.0f;
    }
};

// tan(pi fc / 48 kHz) for fc in [5, kQMaxCut], so x = pi fc/fs <= 1.309.
// Taylor polynomials of degree 11 (sin) and 12 (cos); for x <= 1.309 their
// remainders are below x^13/13! < 5.3e-9 and x^14/14! < 5e-10, and
// sin x >= 0.714 x, cos x >= 0.258 there, so the relative error of
// g = s/c is below 8e-9 (proved; float rounding adds ~1e-7).
inline void q_sincos(float fc, float &s, float &c) {
    fc = clampf(fc, 5.0f, kQMaxCut);
    const float x = fc * (kPi / kSampleRate), x2 = x * x;
    s = x * (1.0f + x2 * (-1.0f / 6 + x2 * (1.0f / 120 + x2 * (-1.0f / 5040 +
        x2 * (1.0f / 362880 + x2 * (-1.0f / 39916800))))));
    c = 1.0f + x2 * (-0.5f + x2 * (1.0f / 24 + x2 * (-1.0f / 720 + x2 * (1.0f / 40320 +
        x2 * (-1.0f / 3628800 + x2 * (1.0f / 479001600))))));
}
inline float q_g(float fc) {
    float s, c;
    q_sincos(fc, s, c);
    return s / c;
}
// G = g/(1 + g) = s/(s + c), with s + c = sqrt(2) sin(x + pi/4) >= 1 on
// [0, pi/2], so G is within ~1e-8 (proved) and in (0, Gmax].
inline float q_G(float fc) {
    float s, c;
    q_sincos(fc, s, c);
    return s / (s + c);
}
// The board low-pass's two coefficients, calibrated: g = tan(pi fc/fs)/kQCal
// and G = g/(1 + g) = s/(s + kQCal c), from one sine and cosine.
inline void q_gG(float fc, float &g, float &G) {
    float s, c;
    q_sincos(fc, s, c);
    const float cc = kQCal * c;
    g = s / cc;
    G = s / (s + cc);
}

// The tanh stand-in T (see the header) and sigma = T(z)/z as N/D.
inline float q_tanh(float z) {
    if (z >= 3.0f) return 1.0f;
    if (z <= -3.0f) return -1.0f;
    const float z2 = z * z;
    return z * (27.0f + z2) / (27.0f + 9.0f * z2);
}
// A soft knee: x for |x| <= T, else sign(x) (T + W q_tanh((|x| - T) / W)),
// so |q_knee| <= T + W, reached for |x| >= T + 3 W. q_tanh is monotone (its
// derivative is 9 (z^2 - 9)^2 / (27 + 9 z^2)^2 >= 0) with q_tanh'(0) = 1,
// q_tanh''(0) = 0 and q_tanh'(3) = q_tanh''(3) = 0, so q_knee is monotone
// and twice continuously differentiable. In float, within rounding: where
// q_tanh flattens (near 3) it wobbles by an ulp (6e-8, measured), so
// q_knee may step back or pass T + W by that much. iW = 1 / W.
inline float q_knee(float x, float T, float W, float iW) {
    const float a = x < 0.0f ? -x : x;
    if (a <= T) return x;
    const float y = T + W * q_tanh((a - T) * iW);
    return x < 0.0f ? -y : y;
}
inline void q_sigma(float z, float &N, float &D) {
    const float a = z < 0.0f ? -z : z;
    if (a >= 3.0f) { N = 1.0f; D = a; return; }
    const float z2 = z * z;
    N = 27.0f + z2;
    D = 27.0f + 9.0f * z2;
}

// Cubic soft clip and its derivative.
inline float q_clip3(float x) {
    if (x >= 1.0f) return 2.0f / 3.0f;
    if (x <= -1.0f) return -2.0f / 3.0f;
    return x - x * x * x * (1.0f / 3.0f);
}
inline float q_clip3d(float x) {
    if (x >= 1.0f || x <= -1.0f) return 0.0f;
    return 1.0f - x * x;
}

// The 4-pole OTA low-pass (see the header).
struct OtaLadder {
    float s1, s2, s3, s4;  // TPT states
    float z1, z2, z3, z4;  // c (stage input - stage output), last sample
    float w;               // last k y / L (the solve's start)
    float c, lim;          // kQOta, kQLim (the tests linearise with c -> 0, lim -> inf)
    float k, kl, lk;       // feedback, k/L, L/k (set_k, once per block)

    void init() {
        s1 = s2 = s3 = s4 = 0.0f;
        z1 = z2 = z3 = z4 = 0.0f;
        w = 0.0f;
        c = kQOta;
        lim = kQLim;
        set_k(0.0f);
    }

    void set_k(float kk) {
        k = kk > 0.0f ? kk : 0.0f;
        kl = k / lim;
        lk = k > 0.0f ? lim / k : 0.0f;
    }

    // Stage gains for the differences e1..e4, and Gm = prod G_i, S (the
    // cascade's output for u = 0). One division for the four: with
    // d_i = D_i + a_i, 1/d_1 = d_2 d_3 d_4 / (d_1 d_2 d_3 d_4), etc.
    void gains(float g, float e1, float e2, float e3, float e4, float G[4], float &Gm, float &S) const {
        float N1, D1, N2, D2, N3, D3, N4, D4;
        q_sigma(e1, N1, D1);
        q_sigma(e2, N2, D2);
        q_sigma(e3, N3, D3);
        q_sigma(e4, N4, D4);
        const float a1 = g * N1, a2 = g * N2, a3 = g * N3, a4 = g * N4;
        const float d1 = D1 + a1, d2 = D2 + a2, d3 = D3 + a3, d4 = D4 + a4;
        const float d12 = d1 * d2, d34 = d3 * d4;
        const float inv = 1.0f / (d12 * d34);
        G[0] = a1 * d2 * d34 * inv;
        G[1] = a2 * d1 * d34 * inv;
        G[2] = a3 * d4 * d12 * inv;
        G[3] = a4 * d3 * d12 * inv;
        Gm = (a1 * a2) * (a3 * a4) * inv;
        S = (((1.0f - G[0]) * s1 * G[1] + (1.0f - G[1]) * s2) * G[2] + (1.0f - G[2]) * s3) * G[3] +
            (1.0f - G[3]) * s4;
    }

    // The root w of w + beta f(w) = b (see the header), by n Newton steps
    // from the bracketed start at the previous root wp.
    static float solve(float wp, float b, float beta, int n) {
        const float sat = beta * (2.0f / 3.0f);
        if (b >= 1.0f + sat) return b - sat;
        if (b <= -1.0f - sat) return b + sat;
        const float ap = wp < 0.0f ? -wp : wp;
        float s = ap <= 1.0f ? 1.0f - wp * wp * (1.0f / 3.0f) : (2.0f / 3.0f) / ap;
        if (s < 2.0f / 3.0f) s = 2.0f / 3.0f;
        float w = b / (1.0f + beta * s);
        for (int i = 0; i < n; i++) {
            const float w2 = w * w;
            w -= ((1.0f + beta) * w - beta * (1.0f / 3.0f) * w2 * w - b) / (1.0f + beta - beta * w2);
        }
        return w;
    }

    // The predictor pass (gains at the last sample's differences, the
    // solve's start alone): this sample's predicted differences e[] and root.
    void predict(float x, float g, float e[4], float &w0) const {
        float G[4], Gm, S;
        gains(g, z1, z2, z3, z4, G, Gm, S);
        w0 = solve(w, kl * (Gm * x + S), k * Gm, 0);
        const float u = x - lim * q_clip3(w0);  // u = x - F(y4), F(y4) = lim f(w)
        const float y1 = G[0] * (u - s1) + s1;
        const float y2 = G[1] * (y1 - s2) + s2;
        const float y3 = G[2] * (y2 - s3) + s3;
        const float y4 = G[3] * (y3 - s4) + s4;
        e[0] = c * (u - y1);
        e[1] = c * (y1 - y2);
        e[2] = c * (y2 - y3);
        e[3] = c * (y3 - y4);
    }

    float process(float x, float g) {
        float e[4], w0;
        predict(x, g, e, w0);
        // the corrector pass, which advances the states
        float G[4], Gm, S;
        gains(g, e[0], e[1], e[2], e[3], G, Gm, S);
        w = solve(w0, kl * (Gm * x + S), k * Gm, kQNewton);
        const float u = x - lim * q_clip3(w);
        const float y1 = G[0] * (u - s1) + s1;
        s1 = 2.0f * y1 - s1;
        const float y2 = G[1] * (y1 - s2) + s2;
        s2 = 2.0f * y2 - s2;
        const float y3 = G[2] * (y2 - s3) + s3;
        s3 = 2.0f * y3 - s3;
        const float y4 = G[3] * (y3 - s4) + s4;
        s4 = 2.0f * y4 - s4;
        z1 = c * (u - y1);
        z2 = c * (y1 - y2);
        z3 = c * (y2 - y3);
        z4 = c * (y3 - y4);
        return y4;
    }
};

// The board's low-pass: the same cascade and limiter with linear stages
// (sigma = 1). Per sample one scalar solve (start + kQNewton steps, as in
// OtaLadder) and no stage gains to compute: G is the same for the four
// stages and comes interpolated from the sub-block. The limiter is
// memoryless, so the loop's phase condition is the linear ladder's and the
// self-oscillation sits at fc for every fc (measured: within 0.1 %).
struct Ladder4 {
    float s1, s2, s3, s4;  // TPT states
    float w;               // last k y / L (the solve's start)
    float lim, k, kl;      // kQLim, feedback, k/L

    void init() {
        s1 = s2 = s3 = s4 = 0.0f;
        w = 0.0f;
        lim = kQLim;
        set_k(0.0f);
    }
    void set_k(float kk) {
        k = kk > 0.0f ? kk : 0.0f;
        kl = k / lim;
    }
    // G = g/(1 + g) of the four stages
    float process(float x, float G) {
        const float H = 1.0f - G, G2 = G * G, Gm = G2 * G2;
        const float S = H * (((s1 * G + s2) * G + s3) * G + s4);
        w = OtaLadder::solve(w, kl * (Gm * x + S), k * Gm, kQNewton);
        const float u = x - lim * q_clip3(w);
        const float y1 = G * (u - s1) + s1;
        s1 = 2.0f * y1 - s1;
        const float y2 = G * (y1 - s2) + s2;
        s2 = 2.0f * y2 - s2;
        const float y3 = G * (y2 - s3) + s3;
        s3 = 2.0f * y3 - s3;
        const float y4 = G * (y3 - s4) + s4;
        s4 = 2.0f * y4 - s4;
        return y4;
    }
};

// 4-point BLEP: the residual R = S - H of a unit upward step H at t = 0,
// where S is the integral of the cubic B-spline (Valimaki, Pekonen, Nam,
// JASA 2012); t in samples from the step, support (-2, 2). With a = |t|:
// R = sign(-t) tail(a), tail(a) = 1/2 - (2a/3 - a^3/3 + a^4/8) on [0, 1)
// and (2 - a)^4/24 on [1, 2): continuous, R(0-) = 1/2, R(0+) = -1/2.
inline float q_blep4(float t) {
    const float a = t < 0.0f ? -t : t;
    float r;
    if (a < 1.0f) {
        r = 0.5f - a * (2.0f / 3.0f - a * a * (1.0f / 3.0f - a * (1.0f / 8.0f)));
    } else {
        const float u = 2.0f - a, u2 = u * u;
        r = u2 * u2 * (1.0f / 24.0f);
    }
    return t < 0.0f ? r : -r;
}
// The residuals of the steps at phase 0 within two samples: the one just
// passed (t = p/dt in [0, 2)) and the next (t = (p - 1)/dt in (-2, 0)).
// They are different steps because dt <= kQMaxDt < 1/4.
inline float q_edge(float p, float idt) {
    const float ta = p * idt, tb = (p - 1.0f) * idt;
    float r = 0.0f;
    if (ta < 2.0f) r += q_blep4(ta);
    if (tb > -2.0f) r += q_blep4(tb);
    return r;
}
// Band-limited saw 2p - 1 (falls by 2 at p = 0) and pulse of width w,
// saw(p) - saw(p - w): 2w - 2 on [0, w), 2w after, zero mean for every w.
inline float q_saw(float p, float idt) { return 2.0f * p - 1.0f - 2.0f * q_edge(p, idt); }
inline float q_pulse(float p, float w, float idt) {
    float q = p - w;
    if (q < 0.0f) q += 1.0f;
    return q_saw(p, idt) - q_saw(q, idt);
}

// 4-point BLAMP: the residual of a unit slope change (a ramp max(t, 0)),
// Q(t) = integral of q_blep4 from -inf to t. q_blep4 is odd with support
// (-2, 2), so Q is even with the same support: for a = |t|,
// Q = integral from a to 2 of tail, i.e. 7/30 - a/2 + a^2/3 - a^4/12 + a^5/40
// on [0, 1) and (2 - a)^5/120 on [1, 2) (both 1/120 at a = 1, Q(2) = 0).
inline float q_blamp4(float t) {
    const float a = t < 0.0f ? -t : t;
    if (a < 1.0f) return 7.0f / 30.0f + a * (-0.5f + a * (1.0f / 3.0f + a * a * (-1.0f / 12.0f + a * (1.0f / 40.0f))));
    const float u = 2.0f - a, u2 = u * u;
    return u2 * u2 * u * (1.0f / 120.0f);
}
// The residuals of the corners at phase 0 within two samples (as q_edge).
inline float q_corner(float p, float idt) {
    const float ta = p * idt, tb = (p - 1.0f) * idt;
    float r = 0.0f;
    if (ta < 2.0f) r += q_blamp4(ta);
    if (tb > -2.0f) r += q_blamp4(tb);
    return r;
}
// Band-limited triangle 1 - 4 |p - 1/2|: -1 at p = 0, +1 at p = 1/2, slope
// +-4 per cycle, i.e. +-4 dt per sample. Its slope jumps by +8 dt at p = 0
// and by -8 dt at p = 1/2, and each corner gets 8 dt times its BLAMP
// residual. The corners are half a period apart, more than 2 samples
// (dt <= kQMaxDt), so the two q_corner calls see distinct corners.
inline float q_tri(float p, float dt, float idt) {
    float q = p - 0.5f;
    if (q < 0.0f) q += 1.0f;
    const float d = p - 0.5f;
    return 1.0f - 4.0f * (d < 0.0f ? -d : d) + 8.0f * dt * (q_corner(p, idt) - q_corner(q, idt));
}

// The shared modulators and the per-block values every voice reads.
struct QuartetMod {
    float lfo_phase, trig_phase, sh_val, fade_t;
    uint32_t trig_count;  // trigger pulses so far (the arpeggiator's clock)
    QRng rng;
    float lfo[kQSubs];    // LFO after the delay fade, -1..1, per sub-block
    float sh[kQSubs];     // S&H, -1..1, per sub-block
    float ca, cd, cr, cg, sus;  // ADSR and gate-ramp coefficients
    float vca[kQCards], vcd[kQCards], vcr[kQCards];  // the same per voice card (kQEnvCard)
    float ghp0, ghp1;     // high-pass G at the start and end of the block

    void init() {
        lfo_phase = trig_phase = sh_val = 0.0f;
        fade_t = 1e6f;
        trig_count = 0;
        rng.s = 0x85EBCA6Bu;
        for (int i = 0; i < kQSubs; i++) lfo[i] = sh[i] = 0.0f;
        ca = cd = cr = cg = 1.0f;
        for (int i = 0; i < kQCards; i++) vca[i] = vcd[i] = vcr[i] = 1.0f;
        sus = 1.0f;
        const float g = q_g(10.0f);
        ghp0 = ghp1 = g / (1.0f + g);
    }

    // A key played after all keys were up: the LFO delay starts over.
    void restart() { fade_t = 0.0f; }

    static float wave(float p, int w) {
        switch (w) {
        case QL_SINE: return fast_sin(2.0f * kPi * p);
        case QL_SQUARE: return p < 0.5f ? 1.0f : -1.0f;
        case QL_SAW: return 2.0f * p - 1.0f;
        default: return 1.0f - 2.0f * p;  // inverted saw
        }
    }

    void block(const QuartetParams &p) {
        ca = one_pole_coef(p.a < kQMinAttack ? kQMinAttack : p.a, kSampleRate, kLog2_6);
        cd = one_pole_coef(p.d, kSampleRate, kLog2_100);
        cr = one_pole_coef(p.r, kSampleRate, kLog2_100);
        for (int i = 0; i < kQCards; i++) {
            const float k = kQEnvCard[i];
            vca[i] = one_pole_coef(k * (p.a < kQMinAttack ? kQMinAttack : p.a), kSampleRate, kLog2_6);
            vcd[i] = one_pole_coef(k * p.d, kSampleRate, kLog2_100);
            vcr[i] = one_pole_coef(k * p.r, kSampleRate, kLog2_100);
        }
        cg = one_pole_coef(kQGateTime, kSampleRate, kLog2_100);
        sus = clampf(p.s, 0.0f, 1.0f);
        ghp0 = ghp1;
        const float gh = q_g(p.hp_hz);
        ghp1 = gh / (1.0f + gh);
        const float step = (float)kQSub / kSampleRate;
        const float dl = clampf(p.lfo_hz, 0.0f, 200.0f) * step;
        const float dg = clampf(p.trig_hz, 0.0f, 100.0f) * step;
        const float idelay = p.lfo_delay > 0.0f ? 1.0f / p.lfo_delay : 1e9f;
        for (int i = 0; i < kQSubs; i++) {
            lfo_phase += dl;
            if (lfo_phase >= 1.0f) lfo_phase -= (float)(int32_t)lfo_phase;
            trig_phase += dg;
            if (trig_phase >= 1.0f) {
                trig_phase -= (float)(int32_t)trig_phase;
                sh_val = rng.uni();
                trig_count++;
            }
            if (fade_t < 1e6f) fade_t += step;
            const float fade = clampf(fade_t * idelay, 0.0f, 1.0f);
            lfo[i] = fade * wave(lfo_phase, p.lfo_wave);
            sh[i] = sh_val;
        }
    }
};

// The Ensemble: the Jupiter-4's is a stereo chorus on two MN3004
// bucket-brigade delays with LFO-modulated delay times (G-Storm Electro's
// clone; no rates are published). Here: one delay line fed by the mono
// voice sum, read twice by a triangle LFO in opposite phase for left and
// right, the wet signal low-passed as a BBD's filters do (one pole at ~7 kHz
// before the line and one after each tap: 12 dB/oct on the wet path), mixed
// with the dry signal: on, L = 0.7 (dry + wet L), R = 0.7 (dry + wet R).
// Switching crossfades over 20 ms. Rate and depth are guesses (a clone
// maker calls the original's swirl "lazy"): 0.6 Hz, 4 ms +- 2.2 ms, so the
// wet taps are detuned by at most +-9 cents (delay slope 4 depth rate =
// 5.3e-3); Nuno can tune them by ear against his unit. Output bounded:
// |L|, |R| <= 0.7 (sup|in| + sup|in|) = 1.4 sup|in| (the one-poles have gain
// <= 1 and the crossfade is convex).
const int kQEnsLen = 512;                             // 10.7 ms
const float kQEnsHz = 0.6f;
const float kQEnsCentre = 4.0e-3f * kSampleRate;      // samples
const float kQEnsDepth = 2.2e-3f * kSampleRate;       // samples, so 86 .. 298 of 512
const float kQEnsLp = 0.600f;                         // 1 - exp(-2 pi 7 kHz / 48 kHz)
const float kQEnsFadeStep = 1.0f / 60.0f;             // per block: 20 ms

struct QEnsemble {
    float buf[kQEnsLen];
    int w;
    float phase, wg, lpi, lpl, lpr;  // LFO phase, wet gain, the three one-poles

    void init() {
        for (int i = 0; i < kQEnsLen; i++) buf[i] = 0.0f;
        w = 0;
        phase = wg = lpi = lpl = lpr = 0.0f;
    }
    float read(float d) const {  // d samples ago, 1 <= d <= kQEnsLen - 2
        float rp = (float)w - d;
        if (rp < 0.0f) rp += (float)kQEnsLen;
        int i = (int)rp;
        const float f = rp - (float)i;
        if (i >= kQEnsLen) i = 0;  // rp + kQEnsLen rounds to kQEnsLen when -rp < 2^-15 (2026-12-14: buf[kQEnsLen], the next member, was read); f = 0 there
        const int j = i + 1 < kQEnsLen ? i + 1 : 0;
        return buf[i] + f * (buf[j] - buf[i]);
    }
    void process(bool on, const float *in, float *l, float *r) {
        const float target = on ? 1.0f : 0.0f;
        const float g0 = wg;
        wg += clampf(target - wg, -kQEnsFadeStep, kQEnsFadeStep);
        const float dg = (wg - g0) * (1.0f / kBlock);
        const float dp = kQEnsHz / kSampleRate;
        float g = g0, ph = phase, li = lpi, ll = lpl, lr = lpr;
        int wp = w;
        if (g0 == 0.0f && wg == 0.0f) {  // off: keep the line fed, no reads
            for (int i = 0; i < kBlock; i++) {
                li += kQEnsLp * (in[i] - li);
                buf[wp] = li;
                if (++wp >= kQEnsLen) wp = 0;
                l[i] = r[i] = in[i];
            }
            ph += dp * kBlock;
            if (ph >= 1.0f) ph -= 1.0f;
        } else {
            for (int i = 0; i < kBlock; i++) {
                li += kQEnsLp * (in[i] - li);
                buf[wp] = li;
                w = wp;
                const float tri = 4.0f * absf(ph - 0.5f) - 1.0f;
                ll += kQEnsLp * (read(kQEnsCentre + kQEnsDepth * tri) - ll);
                lr += kQEnsLp * (read(kQEnsCentre - kQEnsDepth * tri) - lr);
                g += dg;
                const float dry = in[i] * (1.0f - 0.3f * g);
                l[i] = dry + 0.7f * g * ll;
                r[i] = dry + 0.7f * g * lr;
                ph += dp;
                if (ph >= 1.0f) ph -= 1.0f;
                if (++wp >= kQEnsLen) wp = 0;
            }
        }
        w = wp; phase = ph; lpi = li; lpl = ll; lpr = lr;
    }
};

// The sustain level follows its value in 3 ms (1 - exp(-1/(3 ms x 48 kHz))),
// not in one sample: a preset or the SUSTAIN fader moving a held note's
// level stepped the VCA (from 0 to 1 at a preset change: a loud click,
// 2026-12-05; tests/test_quartet.cpp test_clicks).
const float kQSusSlew = 0.006920f;

// One ADSR step (shared by env_tick and the render loop, where the state
// lives in locals).
inline void q_adsr(int &stage, float &x, float ca, float cd, float cr, float sus) {
    enum { IDLE, ATTACK, DECAY, SUSTAIN, RELEASE };
    switch (stage) {
    case ATTACK:
        x += ca * (1.2f - x);
        if (x >= 1.0f) { x = 1.0f; stage = DECAY; }
        break;
    case DECAY:
        x += cd * (sus - x);
        if (absf(x - sus) < 1e-4f) { x = sus; stage = SUSTAIN; }
        break;
    case SUSTAIN:
        x += kQSusSlew * (sus - x);
        break;
    case RELEASE:
        x -= cr * x;
        if (x < 1e-5f) { x = 0.0f; stage = IDLE; }
        break;
    default:
        x = 0.0f;
    }
}

struct QuartetVoice {
    enum { IDLE, ATTACK, DECAY, SUSTAIN, RELEASE };  // as q_adsr
    OtaCascade lpf;         // the board low-pass (kQOtaFilter)
    Ladder4 lpf4;           // the 2026-12-03 low-pass (kQOtaFilter false)
    float hs;               // high-pass state
    float env;              // ADSR output
    int stage;
    bool env_gate;
    float gate_x;           // VCA GATE ramp
    float vgm;              // 0 = the VCA follows the ADSR, 1 = the gate; moves in 3 ms (VCA GATE switched with a note sounding stepped the level)
    QRng rng, drift_rng;
    float p;                // oscillator phase
    float sub_sign;         // the flip-flop
    float pitch;            // glided note, semitones
    bool primed;
    float dt, idt, g, G;    // values at the end of the last sub-block (g, G: the low-pass)
    float drift, drift_target;  // DRIFT's wander x and its target, both in [-1, 1] (kQDriftCents)
    uint32_t drift_n;           // blocks until the next target
    float amp_prev;
    float fb_h, fb_l, fb_prev;  // FEEDBACK: the DC-blocked tap of the last sample, the blocker's low-pass, the last block's loop gain
    // set by the allocator
    uint8_t note;
    bool gate;
    uint32_t trig, trig_seen;  // a new trig retriggers the ADSR
    float detune;           // semitones (unison spread)
    int card;               // voice card 0..kQCards-1 (kQEnvCard, kQCutCard)

    void init(uint32_t seed) {
        lpf.init(kQDrive, kQFbLim);
        lpf4.init();
        hs = 0.0f;
        env = 0.0f;
        stage = IDLE;
        env_gate = false;
        gate_x = 0.0f;
        vgm = 0.0f;
        rng.s = 0x9E3779B9u ^ (seed * 0x85EBCA6Bu);
        drift_rng.s = 0x27D4EB2Fu + seed * 0x165667B1u;
        if (!rng.s) rng.s = 1;
        p = 0.0f;
        sub_sign = 1.0f;
        pitch = 60.0f;
        primed = false;
        dt = 0.0f;
        idt = 1.0f;
        g = G = 0.0f;
        // the wander starts somewhere, and the first hold anywhere in
        // [0, kQDriftHoldMax): each voice on its own schedule from power-on
        drift = drift_target = drift_rng.uni();
        drift_n = (uint32_t)(kControlRate * kQDriftHoldMax * 0.5f * (drift_rng.uni() + 1.0f));
        amp_prev = 0.0f;
        fb_h = fb_l = fb_prev = 0.0f;
        note = 60;
        gate = false;
        trig = trig_seen = 0;
        detune = 0.0f;
        card = (int)((seed + kQCards - 1) % kQCards);  // voices are seeded 1..4: card 0 is the first
    }

    bool idle() const { return !gate && stage == IDLE && gate_x < 1e-5f; }

    static float note_dt(float n) {
        const float f = 440.0f * fast_exp2((n - 69.0f) * (1.0f / 12.0f));
        return clampf(f * (1.0f / kSampleRate), 1e-6f, kQMaxDt);
    }

    float env_tick(const QuartetMod &m) {
        if (!gate && env_gate && stage != IDLE) stage = RELEASE;
        env_gate = gate;
        q_adsr(stage, env, m.vca[card], m.vcd[card], m.vcr[card], m.sus);
        return env;
    }

    // Add one block (kBlock samples) of this voice to out; in: the external
    // input's block (mixed in at P.input). The state the sample loop
    // touches is copied to locals and back: stores to out[] would otherwise
    // force the compiler to reload every member.
    void render(const QuartetParams &P, const QuartetMod &m, float *out) { render(P, m, kQSilence, out); }
    void render(const QuartetParams &P, const QuartetMod &m, const float *in, float *out) {
        // a new note: attack from the current level (no click). A key that
        // went up within the same block still gets its attack, then release.
        if (trig != trig_seen) {
            trig_seen = trig;
            stage = ATTACK;
            env_gate = true;
        }
        const float fbk1 = clampf(P.fb, -kQFbMax, kQFbMax);  // two-way: < 0 subtracts
        if (idle()) {
            amp_prev = 0.0f;
            vgm = P.vca_gate ? 1.0f : 0.0f;
            fb_h = fb_l = 0.0f;  // silent: the loop holds nothing
            fb_prev = fbk1;
            return;
        }
        // the gate is constant over the block
        if (!gate && env_gate && stage != IDLE) stage = RELEASE;
        env_gate = gate;

        // glide and drift, per block. The glide moves at a constant rate,
        // 12 / glide_spo semitones a second (the JP-4's portamento: "1
        // sec/8va" in its spec table, C0 to C4 steady in 4-5 s in its
        // Service Notes, sec. 3), so an interval of n octaves takes n
        // glide_spo seconds; the sample loop interpolates pitch0 -> pitch,
        // so the pitch is linear in time and lands on the note exactly.
        const float target = (float)note;
        if (!primed || P.glide_spo <= 0.0f) { pitch = target; primed = true; }
        const float pitch0 = pitch;
        if (P.glide_spo > 0.0f) {
            const float step = 12.0f / (P.glide_spo * kControlRate), d = target - pitch;
            pitch = d > step ? pitch + step : d < -step ? pitch - step : target;
        }
        // DRIFT's wander (kQDriftCents): it runs whatever the knob, so
        // turning DRIFT up finds the voices already apart
        if (drift_n == 0) {
            drift_target = drift_rng.uni();
            drift_n = (uint32_t)(kControlRate * (kQDriftHoldMin + (kQDriftHoldMax - kQDriftHoldMin) * 0.5f * (drift_rng.uni() + 1.0f)));
        }
        drift_n--;
        drift += kQDriftCoef * (drift_target - drift);

        const int wave = P.wave;
        const float lw = wave == QW_OFF ? 0.0f : kQLvlWave;
        const float ls = clampf(P.sub, 0.0f, 1.0f), ln = (P.noise ? kQLvlNoise : 0.0f) + kQFloor;
        const float lin = clampf(P.input, 0.0f, kQLvlInputMax * kQInGainMax);
        // FEEDBACK: the loop gain moves toward its target at most kQFbSlew
        // a block, linearly within it, and lands on it exactly (no step when
        // the pad or the knob moves; it stays between its old value and the
        // target, so within +-kQFbMax); off at both ends, the loop is skipped
        // and the voice computes exactly what it did without it
        float fbk = fb_prev;
        const float dfe = fbk1 - fbk;
        const float fbe = dfe > kQFbSlew ? fbk + kQFbSlew : dfe < -kQFbSlew ? fbk - kQFbSlew : fbk1;  // at the block's end
        const float dfb = (fbe - fbk) * (1.0f / kBlock);
        const bool fbon = fbe != 0.0f || fbk != 0.0f;
        float fh = fb_h, fl = fb_l;
        lpf.set_k(kQResMax * clampf(P.res, 0.0f, 1.0f));
        lpf4.set_k(kQResMax * clampf(P.res, 0.0f, 1.0f));
        const float poff = 12.0f * (float)P.range + P.bend_st + P.drift * drift + detune;
        const float coff = P.lp_oct + P.bend_oct + kQCutCard[card];
        const float evcf = P.env_inv ? -P.env_vcf : P.env_vcf;
        const float level = clampf(P.level, 0.0f, 4.0f) * fast_exp2(clampf(P.bend_db, -24.0f, 24.0f) * (1.0f / 6.0206f));
        const float vib = P.vco_lfo + P.vib;
        const float vca_lfo = 0.5f * clampf(P.vca_lfo, 0.0f, 1.0f);
        const float pwm = 0.225f * clampf(P.pwm, 0.0f, 1.0f), pw = clampf(P.pw, 0.05f, 0.5f);
        const bool vgate = P.vca_gate;
        const float ca = m.vca[card], cd = m.vcd[card], cr = m.vcr[card], sus = m.sus, cg = m.cg;
        const float gtarget = gate ? 1.0f : 0.0f;
        const float dgh = (m.ghp1 - m.ghp0) * (1.0f / kBlock);
        const float inv = 1.0f / (float)kQSub;

        // locals
        float ph = p, sgn = sub_sign, h = hs, e = env, gx = gate_x, gh = m.ghp0, amp = amp_prev, vm = vgm;
        const float vmt = vgate ? 1.0f : 0.0f;
        float cdt = dt, cidt = idt, cgv = g, cG = G;
        int st = stage;
        OtaCascade L = lpf;
        Ladder4 L4 = lpf4;
        QRng r = rng;

        for (int sb = 0; sb < kQSubs; sb++) {
            const float lfo = m.lfo[sb], sh = m.sh[sb];
            const float frac = (float)(sb + 1) * (1.0f / kQSubs);
            const float pg = pitch0 + frac * (pitch - pitch0);
            const float ndt = note_dt(pg + poff + vib * lfo);
            const float nid = 1.0f / ndt;
            const float oct = coff + P.kybd * (pg - 60.0f) * (1.0f / 12.0f) + evcf * e +
                              P.vcf_lfo * lfo + P.sh_vcf * sh;
            float ng, nG;
            if (kQOtaFilter) q_gG(20.0f * fast_exp2(oct), ng, nG);
            else { nG = q_G(20.0f * fast_exp2(oct)); ng = 0.0f; }
            if (cdt <= 0.0f) { cdt = ndt; cidt = nid; cgv = ng; cG = nG; }
            const float ddt = (ndt - cdt) * inv, did = (nid - cidt) * inv, dG = (nG - cG) * inv;
            const float dg = (ng - cgv) * inv;
            const float w = wave == QW_PWM ? 0.5f - pwm * (1.0f + lfo) : pw;
            const float amp1 = level * (1.0f - vca_lfo * (1.0f - lfo));
            const float damp = (amp1 - amp) * inv;

            for (int i = sb * kQSub; i < (sb + 1) * kQSub; i++) {
                cdt += ddt; cidt += did; cgv += dg; cG += dG; gh += dgh; amp += damp;
                q_adsr(st, e, ca, cd, cr, sus);
                gx += cg * (gtarget - gx);
                float v = 0.0f;
                switch (wave) {
                case QW_SAW: v = q_saw(ph, cidt); break;
                case QW_SQUARE: v = q_pulse(ph, 0.5f, cidt); break;
                case QW_PULSE:
                case QW_PWM: v = q_pulse(ph, w, cidt); break;
                case QW_TRI: v = q_tri(ph, cdt, cidt); break;
                default: break;
                }
                float x = lw * v + lin * in[i];
                if (ls > 0.0f) {
                    // the flip-flop stepped by 2 sgn at the last reset and
                    // steps by -2 sgn at the next one
                    const float ta = ph * cidt, tb = (ph - 1.0f) * cidt;
                    float sq = sgn;
                    if (ta < 2.0f) sq += 2.0f * sgn * q_blep4(ta);
                    if (tb > -2.0f) sq -= 2.0f * sgn * q_blep4(tb);
                    x += ls * sq;
                }
                x += ln * r.uni();  // noise, or the circuit's own floor
                if (fbon) {  // the loop, into the mixer, which overloads
                    fbk += dfb;
                    x = q_knee(x + fbk * fh, kQMixKnee, kQMixCeil - kQMixKnee, 1.0f / (kQMixCeil - kQMixKnee));
                }
                ph += cdt;
                if (ph >= 1.0f) { ph -= 1.0f; sgn = -sgn; }
                // high-pass: x minus the TPT one-pole low-pass
                const float lp1 = gh * (x - h) + h;
                h = 2.0f * lp1 - h;
                const float y = kQOtaFilter ? L.process(x - lp1, cgv, cG) : L4.process(x - lp1, cG);
                vm += kQSusSlew * (vmt - vm);
                const float vca = e + vm * (gx - e);
                out[i] += y * amp * vca;
                if (fbon) {  // the tap: after the VCA's envelope, before the level; DC-blocked
                    const float t = y * vca;
                    fl += kQFbDc * (t - fl);
                    fh = t - fl;
                }
            }
        }
        // the loop off at both ends: its state cleared, for a clean start
        fb_h = fbe != 0.0f ? fh : 0.0f;
        fb_l = fbe != 0.0f ? fl : 0.0f;
        fb_prev = fbe;
        p = ph; sub_sign = sgn; hs = h; env = e; gate_x = gx; amp_prev = amp; vgm = vm;
        dt = cdt; idt = cidt; g = cgv; G = cG;
        stage = st;
        lpf = L;
        lpf4 = L4;
        rng = r;
    }
};

// INPUT BYPASS (quartet_ctl.h): the external input, left and right apart,
// added to the output at a gain that follows its target in 3 ms, as the
// sustain level does (kQSusSlew, per sample): neither the switch nor the
// INPUT fader steps the output; with a full-scale input no sample moves more
// than kQSusSlew (0.7 %) of full scale because of the gain. Within 2e-5 of
// its target (-94 dB) the gain lands on it exactly, so at unity (INPUT at
// kQUnity) each input sample is added exactly as it came (2026-12-18: the
// geometric approach alone stalled about 4e-6 below 1, a float rounding).
// It comes after the output stage (objects/quartet_voices.axo): the input is
// never shaped by it.
struct QBypass {
    float g;  // the gain now
    void init() { g = 0.0f; }
    // target: the bus's bypass_gain (0 = off); in*: the input in units of the
    // codec's full scale (+-1).
    void add(float target, const float *inl, const float *inr, float *outl, float *outr, int n) {
        if (g == target) {  // settled: the gain is exact (0: nothing to add)
            if (g == 0.0f) return;
            for (int i = 0; i < n; i++) {
                outl[i] += g * inl[i];
                outr[i] += g * inr[i];
            }
            return;
        }
        float x = g;
        for (int i = 0; i < n; i++) {
            x += (target - x) * kQSusSlew;
            outl[i] += x * inl[i];
            outr[i] += x * inr[i];
        }
        const float d = target - x;
        g = (d < 2e-5f && d > -2e-5f) ? target : x;  // a last step of at most 2e-5: below -94 dB
    }
};

// The output stage, after the Ensemble, per channel: the soft knee
// kQOutKnee -> kQOutCeil (q_knee), so whatever VOLUME (above unity: drive)
// pushes into it, the voices stay within the codec's full scale and never
// clip hard. The Ensemble can raise a peak 1.4 times (QEnsemble), so the
// stage comes after it; the bypassed input is added after the stage (since
// 2026-12-18). Below the knee it passes every sample unchanged; it returns
// whether one went over.
inline bool q_out_stage(float *l, float *r, int n) {
    const float W = kQOutCeil - kQOutKnee, iW = 1.0f / (kQOutCeil - kQOutKnee);
    bool over = false;
    for (int i = 0; i < n; i++) {
        if (l[i] > kQOutKnee || l[i] < -kQOutKnee) { l[i] = q_knee(l[i], kQOutKnee, W, iW); over = true; }
        if (r[i] > kQOutKnee || r[i] < -kQOutKnee) { r[i] = q_knee(r[i], kQOutKnee, W, iW); over = true; }
    }
    return over;
}

}  // namespace freak

#endif
