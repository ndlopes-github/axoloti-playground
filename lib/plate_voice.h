// plate_voice.h: the "plate" patch's sound engine, a resonant-object
// sculpture by modal synthesis. Each voice is one object: kPlModes modes
// (damped sinusoidal resonators) whose frequencies, decays and coupling
// come from a geometry, a material and the point where the object is
// touched. The modes can be reshaped while they ring.
//
// Resonators. Mode m of a voice is a phasor z = (re, im) advanced every
// sample by a rotation scaled by its decay, with the excitation x added:
//   re' = c re - s im + g x,   im' = s re + c im,   c = r cos w, s = r sin w,
// and im is the mode's sound (its displacement at the listening point).
// The matrix [[c, -s], [s, c]] is r times a rotation, so its 2-norm is
// exactly sqrt(c^2 + s^2) = r: a change of w (a retune, a morph) changes
// only the speed of the phasor, never its amplitude (no click, no
// energy jump: the reason for this form over the direct-form two-pole).
// Stability: r <= kPlRMax = 1 - 1e-6 (T60 <= 143.9 s). c and s come from
// fast_sin (absolute error <= 3.6e-6) and are rescaled by one Newton step
// for 1/sqrt(c0^2 + s0^2), whose error is O((n - 1)^2) < 1e-10 here, so
// |(c, s)| = r (1 + O(1e-10)) up to float rounding (a few 6e-8): below
// 1 - 8e-7 (proved, given IEEE single rounding). Then
//   |z_n| <= r^n |z_0| + |g| sup|x| / (1 - r),
// so every mode is bounded for bounded input (proved).
//
// Geometries (Track < >), each a table of log2 frequency ratios to the
// lowest mode and a mode shape phi_m(pos) at the strike point (graded):
//   STRING   n = 1..20, phi = sin(n pi pos): exact (ideal string).
//   BAR      free-free Euler-Bernoulli beam, (beta_n / beta_1)^2 with the
//            roots of cos b cosh b = 1 (4.7300, 7.8532, 10.9956, 14.1372,
//            17.2788, then (2n + 1) pi / 2): exact ratios; shape the
//            asymptotic sqrt 2 cos(beta x + pi/4) (ignores the e^(-beta x)
//            end term: assumed accurate away from the ends).
//   DRUM     circular membrane, the 20 lowest Bessel zeros j_mn / j_01:
//            exact ratios; shape J_m(j_mn r) on the line theta = 0,
//            r = 1 - 2 pos (pos 0.5 = the centre), tabulated at 33 radii
//            and normalised to max |J| = 1 (linear interpolation).
//   PLATE    simply supported rectangle, sides 1 and 1.25:
//            f ~ m^2 + 0.64 n^2, exact; shape sin(m pi pos) sin(0.37 n pi)
//            (strike on the line y = 0.37: exact on that line).
//   BELL     hum 0.5, prime 1, tierce 1.2, quint 1.5, nominal 2 (the bell
//            founders' "ideal" partials), then 2.5, 2.667, 3, 3.35, 4, ...
//            8 (a stand-in: assumed); shape a stand-in sin.
//   STRETCH  n^1.15 and SQUEEZE n^0.8 (impossible strings), string shapes.
//   CHAOS    random ratios (log-uniform up to 39x, sorted, the first 1),
//            random shapes; Capture (DICE) draws a new set.
// The const tables were computed in double precision (Bessel series,
// bisection; tests/test_plate.cpp recomputes and compares them).
// MORPH blends the selected geometry with the next one in the list: log2
// ratios and shapes are interpolated linearly, so the modes glide from one
// body to the other while they ring. SPREAD scales every log2 ratio by
// 1 + spread (stretch or squeeze any body). CRACK pulls each odd mode
// towards its even neighbour, to within 0.006 octave: detuned pairs that
// beat. BREATH moves every log2 ratio by up to +-0.04 octave, each mode
// with its own phase (smooth sine, drift or steps): the sculpture breathes.
//
// Damping. T60 of mode m = RING / (f_m / f_0)^alpha (modes at or below the
// lowest keep RING), alpha from MATERIAL: 1.8 (wood: the high modes die
// fast) to 0.2 (metal: they ring on). Modes above 20 kHz are muted (no
// input, 30 ms decay). r = 1 - (1 - 2^-q) with q = log2(1000) / (T60 fs),
// the series of one_minus_exp2_neg (fast_exp2 alone would be off by 1.6e-4,
// far more than 1 - r at long decays).
//
// Exciters (each into every mode m with its gain g_m = amp_m phi_m(pos));
// the force is 0.25 + 0.75 velocity, so a soft key still sounds:
//   MALLET   a parabolic pulse 4t(1 - t) of contact time 0.15 .. 8 ms
//            (HARDNESS); its area is the force, so a soft mallet only
//            darkens. SINGLE, BOUNCE (a second strike at 0.4, 30-60 ms
//            later) or ROLL (strikes at the GRIT rate while a key is held).
//   BOW      friction at the contact point: force = pressure psi(u),
//            u = k (v_b - v), psi(u) = 2u / (1 + u^2) (|psi| <= 1, peak at
//            u = 1: sticking, then a falling slope that feeds the
//            oscillation); k = 1.7 / v_b, so a bow on a still object sits
//            on the steepest falling slope (u = 1.7). v is the contact
//            velocity of the kPlInter = 4 lowest modes, sum p_m re_m with
//            p_m = phi_m w_m / w_0 (velocity ~ w times amplitude), from the
//            previous sample. 2 % noise on the force (rosin).
//   SCRAPE   band-passed noise in stick-slip bursts (random onsets at the
//            GRIT rate, 3 ms decays) over a floor.
//   INPUT    the board's audio input (left + right).
//   FEEDBACK the contact velocity, low-passed (FEED TONE), through a soft
//            clip (|out| <= 2/3), back into the exciter: the object sings
//            or screams on its own. A noise floor of 1e-4 FEED starts it.
// Continuous exciters are scaled by the voice's ring factor 1 - r_ring
// (r_ring: the decay at RING, which no mode exceeds), so their loop gain
// and their steady level do not depend on RING: bow and feedback by
// (1 - r_ring) Kb, Kf; noise and input by sqrt(1 - r_ring) Ks, Ki. Hence
// for every mode (r_m <= r_ring): bow |z| <= pressure |g| Kb, feedback
// |z| <= (2/3) |g| Kf (proved from the bound above; the bow's bound is
// loose: its friction holds the motion near the bow speed, observed);
// scrape and input have a finite worst-case bound; the output limiter keeps
// |out| < 1.
//
// Voices and keys (lib/plate_ctl.h): PITCH: every key strikes its own copy
// of the object tuned to the key (kPlVoices copies); PLACE: one object,
// tuned by SIZE, and the key chooses where it is struck.
// Cost (from the compiled loops, not measured): the modes run four at a
// time per block, their state in registers: 44 instructions per four modes
// and sample while something drives them, 36 once a strike is over (the
// input term left out). A voice with bow or feedback runs its 4 lowest
// modes sample by sample, state and coefficients in registers (100
// instructions a sample with the friction and the feedback), the rest per
// block. A silent, untouched voice is skipped; a silent, unexcited group of
// four modes too (so MODES lowers the cost). Mode coefficients are
// recomputed round robin, kPlUpdates per block, and a struck voice in full
// first (its strike waits for it).
//
// Header-only, C++11, no libm, every struct a POD.
#ifndef PLATE_VOICE_H
#define PLATE_VOICE_H

#include <stdint.h>

#include "freak_dsp.h"

namespace freak {

const int kPlVoices = 3;                 // copies of the object (PITCH mode); 4 x 20 modes measured 87-112 % DSP on the board (2026-12-05), 3 x 16 up to 88.5 %: 3 x 12
const int kPlTab = 20;                   // entries in the geometry tables below
const int kPlModes = 12;                 // modes per voice (a multiple of 4: they run in fours, at most kPlTab); 20 x 4 voices overloaded the board (2026-12-05)
const int kPlInter = 4;                  // the lowest modes, heard sample by sample by the bow and the feedback (their state stays in registers)
const int kPlUpdates = 4;                // mode coefficient updates per block, round robin (a full pass in kPlVoices x kPlModes / 4 = 9 blocks, 3 ms)
static_assert(kPlInter == 4 && kPlModes % 4 == 0, "the sample loops are written for 4 interactive modes and modes in fours");
const int kPlDrumPts = 33;               // the drum's shape table: J_m(j r) at r = k/32
const float kPlRMax = 1.0f - 1e-6f;      // decay factor cap: T60 <= 143.9 s
const float kPlQMin = 1.4426951e-6f;     // -log2(kPlRMax)
const float kPlLog2_1000 = 9.96578428f;
const float kPlLog2_440 = 8.78135971f;
const float kPlWMax = 2.0f * 3.14159265f * 20000.0f / 48000.0f;  // modes above 20 kHz are muted
const float kPlQMute = 9.96578428f / (0.03f * 48000.0f);          // muted modes fade in 30 ms
// Gains, set so the presets sit between -20 and -3 dBFS (tests/test_plate.cpp).
const float kPlG = 2.0f;                 // mode input gain (before 1/sqrt(modes))
const float kPlMallet = 1.0f;            // a strike's force at velocity 1, MALLET full
const float kPlKb = 100.0f, kPlKf = 3.0f;  // bow, feedback: times (1 - r_ring)
const float kPlKs = 1.0f, kPlKi = 0.5f;  // scrape, input: times sqrt(1 - r_ring)
const float kPlKnee = 0.6f;              // the output limiter's knee

enum { PG_STRING, PG_BAR, PG_DRUM, PG_PLATE, PG_BELL, PG_STRETCH, PG_SQUEEZE, PG_CHAOS, NUM_PG };
static const char *const kPlGeoNames[NUM_PG] = {"STRING", "BAR", "DRUM", "PLATE", "BELL", "STRETCH", "SQUEEZE", "CHAOS"};
enum { PM_SINGLE, PM_BOUNCE, PM_ROLL, NUM_PM };
static const char *const kPlMalletNames[NUM_PM] = {"SINGLE", "BOUNCE", "ROLL"};
enum { PB_SINE, PB_DRIFT, PB_STEPS, NUM_PB };
static const char *const kPlBreathNames[NUM_PB] = {"SINE", "DRIFT", "STEPS"};

static const float kPlLog2n[kPlTab] = {
    0.0000000f, 1.0000000f, 1.5849625f, 2.0000000f, 2.3219281f, 2.5849625f, 2.8073549f, 3.0000000f,
    3.1699250f, 3.3219281f, 3.4594316f, 3.5849625f, 3.7004397f, 3.8073549f, 3.9068906f, 4.0000000f,
    4.0874628f, 4.1699250f, 4.2479275f, 4.3219281f};
static const float kPlBarLr[kPlTab] = {
    0.0000000f, 1.4628578f, 2.4340057f, 3.1591367f, 3.7381503f, 4.2201665f, 4.6330682f, 4.9942127f,
    5.3151421f, 5.6039219f, 5.8664109f, 6.1069994f, 6.3290620f, 6.5352490f, 6.7276797f, 6.9080753f,
    7.0778531f, 7.2381938f, 7.3900915f, 7.5343910f};
static const float kPlDrumLr[kPlTab] = {
    0.0000000f, 0.6720546f, 1.0946069f, 1.1987564f, 1.4076608f, 1.5446315f, 1.6578525f, 1.8074157f,
    1.8473895f, 1.8668887f, 2.0211001f, 2.0467488f, 2.0808074f, 2.2019614f, 2.2047829f, 2.2725862f,
    2.2937473f, 2.3458412f, 2.3591750f, 2.4361934f};
static const uint8_t kPlDrumM[kPlTab] = {0, 1, 2, 0, 3, 1, 4, 2, 0, 5, 3, 6, 1, 4, 7, 2, 0, 8, 5, 3};
static const float kPlDrumJ[kPlTab][kPlDrumPts] = {
    {1.00000f, 0.99859f, 0.99436f, 0.98733f, 0.97754f, 0.96501f, 0.94981f, 0.93200f, 0.91166f, 0.88886f, 0.86372f, 0.83632f, 0.80679f, 0.77525f, 0.74183f, 0.70668f, 0.66993f, 0.63174f, 0.59227f, 0.55169f, 0.51014f, 0.46782f, 0.42489f, 0.38151f, 0.33788f, 0.29416f, 0.25053f, 0.20715f, 0.16421f, 0.12186f, 0.08027f, 0.03960f, -0.00000f},
    {0.00000f, 0.10271f, 0.20432f, 0.30373f, 0.39989f, 0.49176f, 0.57838f, 0.65883f, 0.73228f, 0.79796f, 0.85522f, 0.90350f, 0.94233f, 0.97137f, 0.99040f, 0.99928f, 0.99804f, 0.98679f, 0.96576f, 0.93531f, 0.89590f, 0.84807f, 0.79248f, 0.72986f, 0.66103f, 0.58686f, 0.50828f, 0.42626f, 0.34180f, 0.25592f, 0.16966f, 0.08402f, 0.00000f},
    {0.00000f, 0.00660f, 0.02624f, 0.05842f, 0.10230f, 0.15674f, 0.22036f, 0.29149f, 0.36828f, 0.44872f, 0.53069f, 0.61203f, 0.69053f, 0.76408f, 0.83063f, 0.88829f, 0.93538f, 0.97044f, 0.99227f, 0.99999f, 0.99305f, 0.97120f, 0.93457f, 0.88362f, 0.81913f, 0.74221f, 0.65425f, 0.55691f, 0.45205f, 0.34172f, 0.22810f, 0.11343f, 0.00000f},
    {1.00000f, 0.99257f, 0.97046f, 0.93416f, 0.88447f, 0.82249f, 0.74959f, 0.66738f, 0.57765f, 0.48234f, 0.38351f, 0.28326f, 0.18368f, 0.08685f, -0.00529f, -0.09092f, -0.16840f, -0.23634f, -0.29358f, -0.33924f, -0.37274f, -0.39382f, -0.40249f, -0.39909f, -0.38424f, -0.35883f, -0.32396f, -0.28098f, -0.23137f, -0.17675f, -0.11883f, -0.05934f, -0.00000f},
    {0.00000f, 0.00038f, 0.00301f, 0.01004f, 0.02338f, 0.04464f, 0.07502f, 0.11526f, 0.16557f, 0.22563f, 0.29456f, 0.37096f, 0.45293f, 0.53818f, 0.62406f, 0.70768f, 0.78605f, 0.85614f, 0.91506f, 0.96014f, 0.98906f, 0.99995f, 0.99148f, 0.96293f, 0.91422f, 0.84596f, 0.75940f, 0.65648f, 0.53969f, 0.41207f, 0.27704f, 0.13838f, -0.00000f},
    {0.00000f, 0.18726f, 0.36780f, 0.53516f, 0.68341f, 0.80738f, 0.90287f, 0.96679f, 0.99731f, 0.99389f, 0.95733f, 0.88968f, 0.79418f, 0.67511f, 0.53757f, 0.38731f, 0.23048f, 0.07334f, -0.07798f, -0.21770f, -0.34067f, -0.44255f, -0.51997f, -0.57064f, -0.59345f, -0.58851f, -0.55705f, -0.50142f, -0.42490f, -0.33162f, -0.22628f, -0.11398f, -0.00000f},
    {0.00000f, 0.00002f, 0.00033f, 0.00163f, 0.00504f, 0.01200f, 0.02411f, 0.04304f, 0.07030f, 0.10717f, 0.15447f, 0.21248f, 0.28082f, 0.35841f, 0.44343f, 0.53339f, 0.62514f, 0.71506f, 0.79919f, 0.87342f, 0.93369f, 0.97624f, 0.99783f, 0.99590f, 0.96880f, 0.91589f, 0.83765f, 0.73571f, 0.61281f, 0.47276f, 0.32025f, 0.16070f, 0.00000f},
    {0.00000f, 0.01768f, 0.06948f, 0.15185f, 0.25909f, 0.38374f, 0.51707f, 0.64964f, 0.77191f, 0.87486f, 0.95055f, 0.99269f, 0.99700f, 0.96152f, 0.88673f, 0.77557f, 0.63321f, 0.46680f, 0.28497f, 0.09732f, -0.08614f, -0.25568f, -0.40236f, -0.51866f, -0.59887f, -0.63947f, -0.63931f, -0.59968f, -0.52419f, -0.41852f, -0.29007f, -0.14746f, 0.00000f},
    {1.00000f, 0.98180f, 0.92819f, 0.84210f, 0.72818f, 0.59258f, 0.44251f, 0.28589f, 0.13078f, -0.01498f, -0.14434f, -0.25136f, -0.33158f, -0.38222f, -0.40234f, -0.39282f, -0.35628f, -0.29683f, -0.21982f, -0.13142f, -0.03825f, 0.05309f, 0.13641f, 0.20633f, 0.25859f, 0.29030f, 0.30008f, 0.28809f, 0.25597f, 0.20669f, 0.14432f, 0.07367f, 0.00000f},
    {0.00000f, 0.00000f, 0.00003f, 0.00025f, 0.00105f, 0.00311f, 0.00748f, 0.01550f, 0.02880f, 0.04913f, 0.07819f, 0.11749f, 0.16811f, 0.23051f, 0.30437f, 0.38843f, 0.48049f, 0.57735f, 0.67496f, 0.76853f, 0.85284f, 0.92250f, 0.97230f, 0.99761f, 0.99470f, 0.96110f, 0.89585f, 0.79969f, 0.67512f, 0.52640f, 0.35936f, 0.18119f, 0.00000f},
    {0.00000f, 0.00135f, 0.01064f, 0.03487f, 0.07930f, 0.14680f, 0.23738f, 0.34808f, 0.47312f, 0.60432f, 0.73181f, 0.84487f, 0.93296f, 0.98670f, 0.99882f, 0.96490f, 0.88394f, 0.75861f, 0.59516f, 0.40306f, 0.19430f, -0.01748f, -0.21811f, -0.39399f, -0.53321f, -0.62655f, -0.66821f, -0.65638f, -0.59332f, -0.48526f, -0.34186f, -0.17546f, -0.00000f},
    {0.00000f, 0.00000f, 0.00000f, 0.00004f, 0.00021f, 0.00079f, 0.00226f, 0.00545f, 0.01151f, 0.02197f, 0.03862f, 0.06340f, 0.09823f, 0.14473f, 0.20398f, 0.27624f, 0.36073f, 0.45543f, 0.55703f, 0.66097f, 0.76159f, 0.85246f, 0.92675f, 0.97778f, 0.99957f, 0.98738f, 0.93826f, 0.85148f, 0.72877f, 0.57445f, 0.39531f, 0.20030f, 0.00000f},
    {0.00000f, 0.26975f, 0.51923f, 0.72985f, 0.88626f, 0.97762f, 0.99845f, 0.94905f, 0.83538f, 0.66848f, 0.46346f, 0.23817f, 0.01155f, -0.19791f, -0.37381f, -0.50318f, -0.57750f, -0.59333f, -0.55242f, -0.46149f, -0.33137f, -0.17600f, -0.01102f, 0.14769f, 0.28541f, 0.38996f, 0.45269f, 0.46917f, 0.43951f, 0.36814f, 0.26335f, 0.13631f, 0.00000f},
    {0.00000f, 0.00009f, 0.00145f, 0.00715f, 0.02165f, 0.05004f, 0.09695f, 0.16559f, 0.25682f, 0.36851f, 0.49530f, 0.62873f, 0.75789f, 0.87039f, 0.95364f, 0.99633f, 0.98979f, 0.92925f, 0.81467f, 0.65113f, 0.44871f, 0.22171f, -0.01250f, -0.23514f, -0.42781f, -0.57438f, -0.66266f, -0.68575f, -0.64282f, -0.53930f, -0.38647f, -0.20032f, 0.00000f},
    {0.00000f, 0.00000f, 0.00000f, 0.00001f, 0.00004f, 0.00020f, 0.00067f, 0.00188f, 0.00452f, 0.00965f, 0.01873f, 0.03360f, 0.05638f, 0.08927f, 0.13431f, 0.19305f, 0.26616f, 0.35313f, 0.45196f, 0.55899f, 0.66892f, 0.77494f, 0.86918f, 0.94321f, 0.98883f, 0.99883f, 0.96786f, 0.89317f, 0.77519f, 0.61786f, 0.42867f, 0.21831f, 0.00000f},
    {0.00000f, 0.03351f, 0.12966f, 0.27585f, 0.45283f, 0.63700f, 0.80336f, 0.92854f, 0.99370f, 0.98683f, 0.90431f, 0.75136f, 0.54149f, 0.29498f, 0.03644f, -0.20803f, -0.41387f, -0.56097f, -0.63594f, -0.63362f, -0.55761f, -0.41969f, -0.23838f, -0.03665f, 0.16089f, 0.33087f, 0.45388f, 0.51675f, 0.51388f, 0.44778f, 0.32857f, 0.17253f, 0.00000f},
    {1.00000f, 0.96634f, 0.86876f, 0.71705f, 0.52632f, 0.31530f, 0.10430f, -0.08705f, -0.24188f, -0.34785f, -0.39837f, -0.39309f, -0.33776f, -0.24331f, -0.12439f, 0.00245f, 0.12078f, 0.21621f, 0.27798f, 0.30008f, 0.28180f, 0.22748f, 0.14586f, 0.04872f, -0.05069f, -0.13938f, -0.20623f, -0.24340f, -0.24713f, -0.21813f, -0.16132f, -0.08507f, -0.00000f},
    {0.00000f, 0.00000f, 0.00000f, 0.00000f, 0.00001f, 0.00005f, 0.00020f, 0.00064f, 0.00175f, 0.00418f, 0.00896f, 0.01756f, 0.03191f, 0.05431f, 0.08724f, 0.13309f, 0.19377f, 0.27021f, 0.36194f, 0.46667f, 0.58006f, 0.69566f, 0.80513f, 0.89882f, 0.96653f, 0.99856f, 0.98689f, 0.92630f, 0.81540f, 0.65730f, 0.45985f, 0.23541f, 0.00000f},
    {0.00000f, 0.00001f, 0.00019f, 0.00136f, 0.00550f, 0.01585f, 0.03678f, 0.07310f, 0.12921f, 0.20798f, 0.30968f, 0.43119f, 0.56561f, 0.70242f, 0.82830f, 0.92846f, 0.98845f, 0.99614f, 0.94366f, 0.82892f, 0.65656f, 0.43802f, 0.19082f, -0.06315f, -0.29993f, -0.49626f, -0.63241f, -0.69471f, -0.67747f, -0.58388f, -0.42590f, -0.22302f, 0.00000f},
    {0.00000f, 0.00319f, 0.02476f, 0.07931f, 0.17453f, 0.30928f, 0.47316f, 0.64780f, 0.80949f, 0.93299f, 0.99566f, 0.98143f, 0.88387f, 0.70785f, 0.46944f, 0.19414f, -0.08646f, -0.33905f, -0.53332f, -0.64640f, -0.66619f, -0.59322f, -0.44066f, -0.23244f, 0.00022f, 0.22329f, 0.40493f, 0.52002f, 0.55373f, 0.50358f, 0.37952f, 0.20227f, 0.00000f},
};
static const float kPlPlateLr[kPlTab] = {
    0.0000000f, 1.1181814f, 1.5004290f, 2.0000000f, 2.0433274f, 2.5553373f, 2.5731853f, 2.7768743f,
    2.8173737f, 3.1181814f, 3.1699250f, 3.3428877f, 3.3737670f, 3.5004290f, 3.5523411f, 3.6082323f,
    3.7299108f, 3.8736692f, 3.9301604f, 3.9666285f};
static const uint8_t kPlPlateMN[kPlTab][2] = {{1, 1}, {1, 2}, {2, 1}, {2, 2}, {1, 3}, {3, 1}, {2, 3}, {1, 4}, {3, 2}, {2, 4}, {3, 3}, {4, 1}, {1, 5}, {4, 2}, {3, 4}, {2, 5}, {4, 3}, {1, 6}, {3, 5}, {5, 1}};
static const float kPlBellLr[kPlTab] = {
    -1.0000000f, 0.0000000f, 0.2630344f, 0.5849625f, 1.0000000f, 1.3219281f, 1.4152178f, 1.5849625f,
    1.7441611f, 2.0000000f, 2.0874628f, 2.1699250f, 2.3219281f, 2.4141355f, 2.5033487f, 2.5849625f,
    2.7004397f, 2.8073549f, 2.9068906f, 3.0000000f};

// What the controller publishes, once per block.
struct PlateParams {
    int geo;              // PG_*; MORPH blends it with geo + 1
    float morph;          // 0..1
    float spread;         // -0.3..0.3: log2 ratios times 1 + spread
    float crack;          // 0..1
    float alpha;          // material: T60 ~ (f / f0)^-alpha
    float ring_s;         // T60 of the lowest mode, s
    float tilt;           // input gain ~ (f / f0)^-tilt (BRIGHT)
    float modes;          // sounding modes, 4..kPlModes (fractional: the last fades)
    float gnorm;          // 1 / sqrt(modes): the input gain normaliser (the controller computes it)
    float breath_hz, breath_depth;
    int breath_wave;      // PB_*
    float size_st;        // object pitch offset, semitones
    float pitch_st;       // bend and pads, semitones
    float contact_s;      // mallet contact time
    int mallet_mode;      // PM_*
    float grit_hz;        // scrape bursts and the roll, per second
    float mallet, input, bow, feed;   // exciter levels (faders 5-8), 0..1
    bool scrape;          // fader 7 drives SCRAPE instead of BOW
    bool input_open;      // the input reaches every object, keys or not
    bool feed_neg;        // feedback polarity
    bool damp_release;    // a released key damps its object
    bool freeze;          // decays stop (T60 143 s) unless damped
    float bow_speed, bow_press;
    float feed_tone_hz;
    float damp;           // 0..1: a hand on every object (pads, Stop)
    float scrape_add, bow_add;  // pads: on every object
    float a, d, s, r;     // the continuous exciters' envelope (faders 1-4)
    float width;          // 0..1
    uint32_t seed;        // CHAOS ratios
};

struct PlateBus {
    PlateParams P;
    float note[kPlVoices];     // MIDI note (with SIZE applied by the engine)
    float pos[kPlVoices];      // strike point 0..0.5
    bool gate[kPlVoices];
    uint32_t trig[kPlVoices];  // a change strikes the voice
    float vel[kPlVoices];      // 0..1
    float energy[kPlVoices];   // written back by the engine: sum |re| + |im| (voice allocation)
};
static PlateBus g_plbus;  // one per patch (the patch is one translation unit)
inline PlateBus &plbus() { return g_plbus; }

// Parabolic sine of a phase in turns: 4 t (1 - |t|), t in [-1, 1): within
// 0.056 of sin(pi t); enough for a breathing modulation.
inline float pl_psin(float ph) {
    float t = ph - (float)(int32_t)ph;
    if (t < 0.0f) t += 1.0f;
    t = 2.0f * t - 1.0f;
    return 4.0f * t * (1.0f - absf(t));
}
// Hash of (a, b) to [-1, 1).
inline float pl_hash(uint32_t a, uint32_t b) {
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return (float)(int32_t)h * (1.0f / 2147483648.0f);
}
inline uint32_t pl_rand(uint32_t &s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
inline float pl_noise(uint32_t &s) { return (float)(int32_t)pl_rand(s) * (1.0f / 2147483648.0f); }

// log2 ratio of mode m in geometry g (CHAOS from the engine's table).
inline float pl_lr(int g, int m, const float *chaos_lr) {
    switch (g) {
    case PG_STRING: return kPlLog2n[m];
    case PG_BAR: return kPlBarLr[m];
    case PG_DRUM: return kPlDrumLr[m];
    case PG_PLATE: return kPlPlateLr[m];
    case PG_BELL: return kPlBellLr[m];
    case PG_STRETCH: return 1.15f * kPlLog2n[m];
    case PG_SQUEEZE: return 0.8f * kPlLog2n[m];
    default: return chaos_lr[m];
    }
}
// Mode shape phi_m(pos), pos in [0, 0.5] (0.5 = the middle, or the drum's centre).
// Not inlined: it runs only when a shape changes, and inlined twice it cost 3 KB.
__attribute__((noinline)) static float pl_shape(int g, int m, float pos, const float *chaos_kx) {
    const float pi = 3.14159265f;
    switch (g) {
    case PG_STRING: case PG_STRETCH: case PG_SQUEEZE:
        return fast_sin(pi * (float)(m + 1) * pos);
    case PG_BAR: {
        // beta_m / pi = sqrt(ratio) beta_1 / pi, beta_1 / pi = 1.50562
        const float kx = 1.50562f * fast_exp2(0.5f * kPlBarLr[m]);
        return fast_sin(pi * kx * pos + 0.75f * pi);  // cos(beta x + pi/4)
    }
    case PG_DRUM: {
        const float rr = clampf(1.0f - 2.0f * pos, 0.0f, 1.0f) * 32.0f;
        int k = (int)rr;
        if (k > 31) k = 31;
        const float f = rr - (float)k;
        return kPlDrumJ[m][k] + f * (kPlDrumJ[m][k + 1] - kPlDrumJ[m][k]);
    }
    case PG_PLATE:
        return fast_sin(pi * (float)kPlPlateMN[m][0] * pos) * fast_sin(0.37f * pi * (float)kPlPlateMN[m][1]);
    case PG_BELL:
        return fast_sin(pi * (1.0f + 0.75f * (float)m) * pos + 0.4f);  // a stand-in
    default:
        return fast_sin(pi * chaos_kx[m] * pos + 0.5f * (float)(m & 3));
    }
}

struct PlateVoice {
    // modes (arrays: the block loop keeps a pair's state in registers)
    float c[kPlModes], s[kPlModes], g[kPlModes], p[kPlModes], re[kPlModes], im[kPlModes];
    float shape[kPlModes];
    // the shape cache: recomputed when these change
    int sh_geo;
    float sh_morph, sh_pos;
    uint32_t sh_seed;
    // derived per tick
    float lf0;            // log2 of the object's lowest frequency (Hz)
    float w0;             // its angular frequency per sample
    float kd;             // q at RING (per sample, before the material)
    float kring;          // 1 - r_ring
    float note, pos, vel;
    bool gate;
    uint32_t trig_seen;
    bool full_pending, strike_pending, damped;
    Env env;
    float el;             // the envelope, this block
    // mallet: phase t (>= 1: idle), step, force; bounce and roll timers (samples)
    float mt, mdt, ma;
    int32_t bounce_n, roll_n;
    // scrape and the bow/feedback loop
    float s_lp, s_hp, s_burst;
    uint32_t rng;
    float vc, fb_lp;
    float energy;

    void init(uint32_t seed) {
        for (int m = 0; m < kPlModes; m++) { c[m] = 0.0f; s[m] = 0.0f; g[m] = 0.0f; p[m] = 0.0f; re[m] = 0.0f; im[m] = 0.0f; shape[m] = 0.0f; }
        sh_geo = -1; sh_morph = -1.0f; sh_pos = -1.0f; sh_seed = 0;
        lf0 = kPlLog2_440; kd = 1e-4f; kring = 1e-4f;
        note = 60.0f; pos = 0.2f; vel = 0.8f; gate = false; trig_seen = 0;
        full_pending = true; strike_pending = false; damped = false;
        env.init(); el = 0.0f;
        mt = 1.0f; mdt = 0.0f; ma = 0.0f; bounce_n = -1; roll_n = -1;
        s_lp = s_hp = s_burst = 0.0f;
        rng = 0x1234567u + seed * 0x9E3779B9u;
        vc = 0.0f; fb_lp = 0.0f; energy = 0.0f;
    }
};

// No optimize pragma here: the patch is built at -O3, and an optimize
// attribute that differs from the helpers' stops GCC inlining them (absf,
// fast_sin ... became calls in the sample loops).
struct PlateEngine {
    PlateVoice v[kPlVoices];
    float chaos_lr[kPlModes], chaos_kx[kPlModes];
    uint32_t chaos_seed;
    float breath_t;        // breath phase, turns (wrapped at 1024)
    int rr;                // round robin: voice * kPlModes + mode
    float bl[kBlock], br[kBlock], e[kBlock];

    __attribute__((noinline)) void make_chaos(uint32_t seed) {
        uint32_t s = seed * 2654435761u + 0x5bd1e995u;
        if (s == 0) s = 1;
        chaos_lr[0] = 0.0f;
        for (int m = 1; m < kPlModes; m++) chaos_lr[m] = 0.1f + 5.2f * (0.5f + 0.5f * pl_noise(s));
        for (int i = 2; i < kPlModes; i++) {  // insertion sort, ascending
            const float x = chaos_lr[i];
            int j = i - 1;
            while (j >= 1 && chaos_lr[j] > x) { chaos_lr[j + 1] = chaos_lr[j]; j--; }
            chaos_lr[j + 1] = x;
        }
        for (int m = 1; m < kPlModes; m++)
            if (chaos_lr[m] < chaos_lr[m - 1] + 0.01f) chaos_lr[m] = chaos_lr[m - 1] + 0.01f;
        for (int m = 0; m < kPlModes; m++) chaos_kx[m] = 1.0f + 8.0f * (0.5f + 0.5f * pl_noise(s));
        chaos_seed = seed;
    }

    void init() {
        for (int i = 0; i < kPlVoices; i++) v[i].init((uint32_t)i + 1);
        make_chaos(1);
        breath_t = 0.0f;
        rr = 0;
    }

    // The breath of mode m, in [-1, 1].
    float breath(int wave, int m) const {
        const float t = breath_t + 0.61803399f * (float)m;
        if (wave == PB_SINE) return pl_psin(t);
        const float fl = (float)(int32_t)t;
        const uint32_t k = (uint32_t)(int32_t)fl;
        if (wave == PB_STEPS) return pl_hash((uint32_t)m, k);
        const float f = t - fl, w = f * f * (3.0f - 2.0f * f);  // smoothstep between random knots
        const float a = pl_hash((uint32_t)m, k), b = pl_hash((uint32_t)m, k + 1);
        return a + w * (b - a);
    }

    // The voice's per-tick values: pitch, decay at RING.
    void derive(PlateVoice &V, const PlateParams &P) {
        V.lf0 = kPlLog2_440 + (V.note + P.size_st + P.pitch_st - 69.0f) * (1.0f / 12.0f);
        V.w0 = 6.28318531f / kSampleRate * fast_exp2(V.lf0);
        float t = P.ring_s;
        if (P.freeze && P.damp <= 0.0f && !V.damped) t = 1e9f;
        t *= 1.0f - 0.97f * clampf(P.damp, 0.0f, 1.0f);
        if (V.damped) t *= 0.03f;
        if (t < 0.03f) t = 0.03f;
        float q = kPlLog2_1000 / (t * kSampleRate);
        if (q < kPlQMin) q = kPlQMin;
        V.kd = q;
        V.kring = one_minus_exp2_neg(q);  // 1 - r_ring
    }

    // Recompute mode m of voice V.
    __attribute__((noinline)) void update_mode(PlateVoice &V, int m, const PlateParams &P) {
        const int ga = P.geo, gb = (P.geo + 1) % NUM_PG;
        const float mo = P.morph;
        float lr = pl_lr(ga, m, chaos_lr);
        lr += mo * (pl_lr(gb, m, chaos_lr) - lr);
        lr *= 1.0f + P.spread;
        if ((m & 1) && P.crack > 0.0f) {  // pull towards the even neighbour + 0.006 octave
            float lp = pl_lr(ga, m - 1, chaos_lr);
            lp += mo * (pl_lr(gb, m - 1, chaos_lr) - lp);
            lp *= 1.0f + P.spread;
            lr += P.crack * (lp + 0.006f - lr);
        }
        if (P.breath_depth > 0.0f) lr += 0.04f * P.breath_depth * breath(P.breath_wave, m);
        const float w = 6.28318531f / kSampleRate * fast_exp2(V.lf0 + lr);
        const float lrp = lr > 0.0f ? lr : 0.0f;
        float q, gain;
        const float fade = clampf(P.modes - (float)m, 0.0f, 1.0f);
        if (w >= kPlWMax) {
            q = kPlQMute;
            gain = 0.0f;
        } else {
            const bool frozen = V.kd <= kPlQMin;
            q = frozen ? kPlQMin : V.kd * fast_exp2(P.alpha * lrp);
            if (q < kPlQMin) q = kPlQMin;
            gain = kPlG * fast_exp2(-P.tilt * lrp) * fade * P.gnorm;
        }
        const float r = 1.0f - one_minus_exp2_neg(q);
        const float s0 = fast_sin(w), c0 = fast_sin(1.57079633f - w);
        const float n = c0 * c0 + s0 * s0;
        const float k = r * (1.5f - 0.5f * n);  // r / sqrt(n), one Newton step from 1
        V.c[m] = k * c0;
        V.s[m] = k * s0;
        const float ph = V.shape[m];
        V.g[m] = gain * ph;
        // contact velocity weight: phi times w / w0 (velocity ~ w amplitude), capped
        V.p[m] = ph * clampf(w / V.w0, 0.0f, 16.0f);
    }

    // The shapes, when the geometry, the morph or the strike point changed.
    __attribute__((noinline)) void update_shapes(PlateVoice &V, const PlateParams &P) {
        if (V.sh_geo == P.geo && V.sh_morph == P.morph && V.sh_pos == V.pos && (P.geo < PG_SQUEEZE || V.sh_seed == chaos_seed)) return;
        const int ga = P.geo, gb = (P.geo + 1) % NUM_PG;
        for (int m = 0; m < kPlModes; m++) {
            const float a = pl_shape(ga, m, V.pos, chaos_kx), b = pl_shape(gb, m, V.pos, chaos_kx);
            V.shape[m] = a + P.morph * (b - a);
        }
        V.sh_geo = P.geo; V.sh_morph = P.morph; V.sh_pos = V.pos; V.sh_seed = chaos_seed;
    }

    static bool busy(const PlateVoice &V, const PlateParams &P) {
        return V.gate || V.el > 0.0f || V.mt < 1.0f || V.bounce_n >= 0 || V.strike_pending ||
               V.energy > 1e-6f || (P.input_open && P.input > 0.0f) || P.scrape_add > 0.0f || P.bow_add > 0.0f;
    }

    // Once per block, before the voices run: keys, envelopes, coefficients.
    __attribute__((noinline)) void tick(const PlateBus &B, const float *ext) {
        const PlateParams &P = B.P;
        (void)ext;
        if (P.seed != chaos_seed) make_chaos(P.seed);
        breath_t += P.breath_hz * (1.0f / kControlRate);
        if (breath_t >= 1024.0f) breath_t -= 1024.0f;
        int full = -1;
        for (int i = 0; i < kPlVoices; i++) {
            PlateVoice &V = v[i];
            if (B.trig[i] != V.trig_seen) {
                V.trig_seen = B.trig[i];
                V.note = B.note[i];
                V.pos = B.pos[i];
                V.vel = B.vel[i];
                V.damped = false;
                V.full_pending = true;
                V.strike_pending = true;
            }
            if (B.gate[i] != V.gate) {
                V.gate = B.gate[i];
                if (!V.gate && P.damp_release) { V.damped = true; V.full_pending = true; }
            }
            V.pos = B.pos[i];
            V.el = V.env.tick(V.gate, P.a, P.d, P.s, P.r, false);
            derive(V, P);
            if (V.full_pending && full < 0) full = i;
        }
        if (full >= 0) {  // one voice in full per block: a struck one first
            PlateVoice &V = v[full];
            update_shapes(V, P);
            for (int m = 0; m < kPlModes; m++) update_mode(V, m, P);
            V.full_pending = false;
        }
        // round robin over the voices that sound
        for (int u = 0; u < kPlUpdates; u++) {
            const int vi = rr / kPlModes, m = rr % kPlModes;
            rr = (rr + 1) % (kPlVoices * kPlModes);
            PlateVoice &V = v[vi];
            if (vi == full || !busy(V, P)) continue;
            if (m == 0) update_shapes(V, P);
            update_mode(V, m, P);
        }
    }

    // Modes m0.. of V, four at a time (their state in registers, the buffers
    // read and written once per four modes), driven by e[] for the whole
    // block (driven = false: e[] is all zero, so the input term is left out:
    // 7 operations per mode and sample instead of 9, the common case once a
    // strike is over); even modes to L, odd to R. Returns sum |re| + |im|.
    static float run_block(PlateVoice &V, int m0, const float *ex, float *L, float *R, bool driven) {
        float en = 0.0f;
        for (int m = m0; m < kPlModes; m += 4) {
            float re0 = V.re[m], im0 = V.im[m], re1 = V.re[m + 1], im1 = V.im[m + 1];
            float re2 = V.re[m + 2], im2 = V.im[m + 2], re3 = V.re[m + 3], im3 = V.im[m + 3];
            const float g0 = V.g[m], g1 = V.g[m + 1], g2 = V.g[m + 2], g3 = V.g[m + 3];
            const float a = absf(re0) + absf(im0) + absf(re1) + absf(im1) + absf(re2) + absf(im2) + absf(re3) + absf(im3);
            if (a < 1e-9f && (!driven || (g0 == 0.0f && g1 == 0.0f && g2 == 0.0f && g3 == 0.0f))) {  // silent and unexcited
                for (int k = 0; k < 4; k++) V.re[m + k] = V.im[m + k] = 0.0f;
                continue;
            }
            const float c0 = V.c[m], s0 = V.s[m], c1 = V.c[m + 1], s1 = V.s[m + 1];
            const float c2 = V.c[m + 2], s2 = V.s[m + 2], c3 = V.c[m + 3], s3 = V.s[m + 3];
            if (driven) {
                for (int i = 0; i < kBlock; i++) {
                    const float x = ex[i];
                    const float n0 = c0 * re0 - s0 * im0 + g0 * x;
                    im0 = s0 * re0 + c0 * im0;
                    re0 = n0;
                    const float n1 = c1 * re1 - s1 * im1 + g1 * x;
                    im1 = s1 * re1 + c1 * im1;
                    re1 = n1;
                    const float n2 = c2 * re2 - s2 * im2 + g2 * x;
                    im2 = s2 * re2 + c2 * im2;
                    re2 = n2;
                    const float n3 = c3 * re3 - s3 * im3 + g3 * x;
                    im3 = s3 * re3 + c3 * im3;
                    re3 = n3;
                    L[i] += im0 + im2;
                    R[i] += im1 + im3;
                }
            } else {
                for (int i = 0; i < kBlock; i++) {
                    const float n0 = c0 * re0 - s0 * im0;
                    im0 = s0 * re0 + c0 * im0;
                    re0 = n0;
                    const float n1 = c1 * re1 - s1 * im1;
                    im1 = s1 * re1 + c1 * im1;
                    re1 = n1;
                    const float n2 = c2 * re2 - s2 * im2;
                    im2 = s2 * re2 + c2 * im2;
                    re2 = n2;
                    const float n3 = c3 * re3 - s3 * im3;
                    im3 = s3 * re3 + c3 * im3;
                    re3 = n3;
                    L[i] += im0 + im2;
                    R[i] += im1 + im3;
                }
            }
            V.re[m] = re0; V.im[m] = im0; V.re[m + 1] = re1; V.im[m + 1] = im1;
            V.re[m + 2] = re2; V.im[m + 2] = im2; V.re[m + 3] = re3; V.im[m + 3] = im3;
            en += absf(re0) + absf(im0) + absf(re1) + absf(im1) + absf(re2) + absf(im2) + absf(re3) + absf(im3);
        }
        return en;
    }

    // One voice into bl, br.
    __attribute__((noinline)) void render_voice(PlateVoice &V, const PlateParams &P, const float *ext) {
        if (!busy(V, P)) {
            V.energy = 0.0f;
            return;
        }
        float *ex = e;
        const float el = V.el;
        const float vf = 0.25f + 0.75f * V.vel;  // force: a soft key still sounds
        // ---- the mallet (and its bounce or roll)
        if (V.strike_pending && !V.full_pending) {
            V.strike_pending = false;
            if (P.mallet > 0.0f) {
                V.mt = 0.0f;
                V.mdt = 1.0f / (P.contact_s * kSampleRate);
                if (V.mdt > 1.0f) V.mdt = 1.0f;
                V.ma = kPlMallet * P.mallet * vf * 1.5f * V.mdt;  // pulse area = force (sum 4t(1-t) dt = 2/3)
                V.bounce_n = P.mallet_mode == PM_BOUNCE ? (int32_t)((0.03f + 0.03f * clampf(P.contact_s * 125.0f, 0.0f, 1.0f)) * kSampleRate) : -1;
                V.roll_n = P.mallet_mode == PM_ROLL ? (int32_t)(kSampleRate / P.grit_hz) : -1;
            }
        }
        bool driven = V.mt < 1.0f;  // e[] holds something this block
        if (driven) {
            for (int i = 0; i < kBlock; i++) {
                float x = 0.0f;
                if (V.mt < 1.0f) {
                    x = V.ma * 4.0f * V.mt * (1.0f - V.mt);
                    V.mt += V.mdt;
                }
                ex[i] = x;
            }
        } else {
            for (int i = 0; i < kBlock; i++) ex[i] = 0.0f;
        }
        if (V.bounce_n >= 0) {
            V.bounce_n -= kBlock;
            if (V.bounce_n < 0) { V.mt = 0.0f; V.ma *= 0.4f; }
        }
        if (V.roll_n >= 0 && P.mallet_mode == PM_ROLL && V.gate && P.mallet > 0.0f) {
            V.roll_n -= kBlock;
            if (V.roll_n < 0) {
                V.mt = 0.0f;
                V.mdt = clampf(1.0f / (P.contact_s * kSampleRate), 0.0f, 1.0f);
                V.ma = kPlMallet * P.mallet * vf * 1.5f * V.mdt * (0.7f + 0.3f * (0.5f + 0.5f * pl_noise(V.rng)));
                V.roll_n = (int32_t)(kSampleRate / P.grit_hz);
            }
        } else {
            V.roll_n = -1;
        }
        const float sk = sqrtf_fast(V.kring);
        // ---- scrape: band-passed noise in stick-slip bursts
        const float scr = (P.scrape ? el * P.bow * vf : 0.0f) + P.scrape_add;
        if (scr > 0.0f) {
            driven = true;
            const float amt = scr * kPlKs * sk;
            // one random word per sample: its value is the noise, its low 16
            // bits decide a burst onset (an integer compare: no VMRS stall)
            const uint32_t pb = (uint32_t)clampf(P.grit_hz * (65536.0f / kSampleRate), 0.0f, 65535.0f);
            uint32_t rs = V.rng;
            float lp = V.s_lp, hp = V.s_hp, bu = V.s_burst;
            for (int i = 0; i < kBlock; i++) {
                const uint32_t w = pl_rand(rs);
                const float n = (float)(int32_t)w * (1.0f / 2147483648.0f);
                lp += 0.35f * (n - lp);
                hp += 0.02f * (lp - hp);
                if ((w & 0xFFFFu) < pb) bu = 0.5f + (float)(w >> 24) * (1.0f / 512.0f);  // 0.5 .. 1
                bu *= 0.9931f;  // 3 ms
                ex[i] += amt * (lp - hp) * (0.25f + 3.0f * bu);
            }
            V.rng = rs; V.s_lp = lp; V.s_hp = hp; V.s_burst = bu;
        }
        // ---- the input
        const float inl = P.input * (P.input_open ? 1.0f : el);
        if (inl > 0.0f && ext) {
            driven = true;
            const float amt = inl * kPlKi * sk;
            for (int i = 0; i < kBlock; i++) ex[i] += amt * ext[i];
        }
        // ---- bow and feedback need the contact velocity sample by sample
        const float bowamt = (P.scrape ? 0.0f : el * P.bow * vf) + P.bow_add;
        const float feedamt = el * P.feed;
        float en = 0.0f;
        int m0 = 0;
        if (bowamt > 0.0f || feedamt > 0.0f) {
            driven = true;
            const float vb = P.bow_speed * bowamt;
            const float kf = 1.7f / (vb + 1e-4f);  // the bow sits on the steepest falling slope of psi (u = 1.7)
            const float fpress = bowamt > 0.0f ? P.bow_press * kPlKb * V.kring : 0.0f;
            const float gf = 12.0f * feedamt;
            const float ffeed = (P.feed_neg ? -1.0f : 1.0f) * kPlKf * V.kring;
            const float af = one_pole_coef(1.0f / (6.28318531f * P.feed_tone_hz), kSampleRate, 1.44269504f);
            // the kPlInter = 4 lowest modes, their state and coefficients in
            // registers for the whole block (24 floats)
            float re0 = V.re[0], im0 = V.im[0], re1 = V.re[1], im1 = V.im[1];
            float re2 = V.re[2], im2 = V.im[2], re3 = V.re[3], im3 = V.im[3];
            const float c0 = V.c[0], s0 = V.s[0], g0 = V.g[0], p0 = V.p[0];
            const float c1 = V.c[1], s1 = V.s[1], g1 = V.g[1], p1 = V.p[1];
            const float c2 = V.c[2], s2 = V.s[2], g2 = V.g[2], p2 = V.p[2];
            const float c3 = V.c[3], s3 = V.s[3], g3 = V.g[3], p3 = V.p[3];
            const float seedn = 1e-4f * feedamt;
            uint32_t rs = V.rng;
            float vc = V.vc, lp = V.fb_lp;
            for (int i = 0; i < kBlock; i++) {
                const float nz = (float)(int32_t)pl_rand(rs) * (1.0f / 2147483648.0f);
                const float du = kf * (vb - vc);
                float x = ex[i] + fpress * 2.0f * du / (1.0f + du * du) * (1.0f + 0.02f * nz);  // 2 % rosin noise
                lp += af * (vc - lp);
                x += ffeed * soft_clip(gf * lp) + seedn * nz;  // gf = 0: no feedback
                ex[i] = x;
                const float n0 = c0 * re0 - s0 * im0 + g0 * x;
                im0 = s0 * re0 + c0 * im0;
                re0 = n0;
                const float n1 = c1 * re1 - s1 * im1 + g1 * x;
                im1 = s1 * re1 + c1 * im1;
                re1 = n1;
                const float n2 = c2 * re2 - s2 * im2 + g2 * x;
                im2 = s2 * re2 + c2 * im2;
                re2 = n2;
                const float n3 = c3 * re3 - s3 * im3 + g3 * x;
                im3 = s3 * re3 + c3 * im3;
                re3 = n3;
                vc = p0 * re0 + p1 * re1 + p2 * re2 + p3 * re3;
                bl[i] += im0 + im2;
                br[i] += im1 + im3;
            }
            V.re[0] = re0; V.im[0] = im0; V.re[1] = re1; V.im[1] = im1;
            V.re[2] = re2; V.im[2] = im2; V.re[3] = re3; V.im[3] = im3;
            V.rng = rs; V.vc = vc; V.fb_lp = lp;
            en = absf(re0) + absf(im0) + absf(re1) + absf(im1) + absf(re2) + absf(im2) + absf(re3) + absf(im3);
            m0 = kPlInter;
        } else {
            V.vc = 0.0f;
        }
        en += run_block(V, m0, ex, bl, br, driven);
        V.energy = en;
    }

    // One block: tick (keys, coefficients), then every voice, the width
    // and the limiter. ext: the input (left + right), may be 0.
    void render(PlateBus &B, const float *ext, float *outl, float *outr) {
        tick(B, ext);
        for (int i = 0; i < kBlock; i++) { bl[i] = 0.0f; br[i] = 0.0f; }
        for (int i = 0; i < kPlVoices; i++) {
            render_voice(v[i], B.P, ext);
            B.energy[i] = v[i].energy;
        }
        const float wa = 0.5f + 0.5f * B.P.width, wb = 0.5f - 0.5f * B.P.width;
        for (int i = 0; i < kBlock; i++) {
            const float l = wa * bl[i] + wb * br[i], r = wa * br[i] + wb * bl[i];
            outl[i] = pl_limit(l);
            outr[i] = pl_limit(r);
        }
    }

    // |x| <= knee: x; above, knee + (1 - knee) t / (1 + t), t = (|x| - knee) / (1 - knee):
    // continuous with slope 1 at the knee, |out| < 1.
    static float pl_limit(float x) {
        const float a = absf(x);
        if (a <= kPlKnee) return x;
        const float t = (a - kPlKnee) * (1.0f / (1.0f - kPlKnee));
        const float y = kPlKnee + (1.0f - kPlKnee) * t / (1.0f + t);
        return x < 0.0f ? -y : y;
    }
    static float sqrtf_fast(float x) { return fast_sqrt(x); }
};

}  // namespace freak

#endif
