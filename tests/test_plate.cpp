// Host tests for the plate patch (lib/plate_voice.h, lib/plate_ctl.h).
//   make test_plate
//
// Exact or bounded: the geometry tables against their formulas recomputed
// in double precision (free-free beam roots, Bessel zeros and J_m values,
// plate modes); every mode's tuning (the rotation angle) against f0 times
// its ratio; every mode's decay factor against T60 = RING (f/f0)^-alpha;
// the contraction |(c, s)| < 1 for random settings; a retune leaves a
// ringing mode's amplitude unchanged; the undriven block loop equals the
// driven one with zero input, bit for bit; determinism. Measured and
// printed: a mode's simulated T60, the bow's and the feedback's
// self-sustained oscillation, every preset's level at a firm and a soft key
// (each must reach -20 and -26 dBFS within 2 s), bounds under random
// settings with every exciter at full (the output limiter: |out| < 1).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <vector>

#include "../lib/plate_ctl.h"
#include "preset_test.h"

using namespace freak;

static int failures = 0;
#define CHECK(cond, ...)                                    \
    do {                                                    \
        if (!(cond)) {                                      \
            failures++;                                     \
            std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            std::printf(__VA_ARGS__);                       \
            std::printf("\n");                              \
        }                                                   \
    } while (0)

static const double kPiD = 3.14159265358979323846;

static double besselJ(int m, double x) {  // power series, double: fine for x <= 20
    double t = 1.0;
    for (int i = 1; i <= m; i++) t *= x / 2.0 / i;
    double s = t;
    for (int k = 1; k < 100; k++) { t *= -(x / 2.0) * (x / 2.0) / (k * (double)(k + m)); s += t; }
    return s;
}

// ---- the tables
static void test_tables() {
    double worst = 0;
    for (int n = 0; n < kPlModes; n++) worst = std::fmax(worst, std::fabs(kPlLog2n[n] - std::log2(n + 1.0)));
    // free-free beam: roots of cos b cosh b = 1 by bisection near (2n + 1) pi / 2
    std::vector<double> beta;
    for (int n = 1; n <= kPlModes; n++) {
        double a = (2 * n + 1) * kPiD / 2 - 0.3, b = (2 * n + 1) * kPiD / 2 + 0.3;
        auto f = [](double x) { return std::cos(x) * std::cosh(x) - 1.0; };
        for (int it = 0; it < 200; it++) { const double c = 0.5 * (a + b); if ((f(a) < 0) != (f(c) < 0)) b = c; else a = c; }
        beta.push_back(0.5 * (a + b));
    }
    double wbar = 0;
    for (int n = 0; n < kPlModes; n++) wbar = std::fmax(wbar, std::fabs(kPlBarLr[n] - 2.0 * std::log2(beta[n] / beta[0])));
    // membrane: J_m(j) = 0 at each tabulated zero, and the zeros are the lowest (sorted, none missing)
    const double j01 = 2.404825557695773;
    double wz = 0, wj = 0;
    for (int i = 0; i < kPlModes; i++) {
        const double j = j01 * std::pow(2.0, (double)kPlDrumLr[i]);
        wz = std::fmax(wz, std::fabs(besselJ(kPlDrumM[i], j)));
        double mx = 0;
        for (int k = 0; k <= 3200; k++) mx = std::fmax(mx, std::fabs(besselJ(kPlDrumM[i], j * k / 3200.0)));
        for (int k = 0; k < kPlDrumPts; k++) wj = std::fmax(wj, std::fabs(kPlDrumJ[i][k] - besselJ(kPlDrumM[i], j * k / 32.0) / mx));
    }
    // count the zeros of J_0 .. J_12 below the largest tabulated one: must be exactly kPlModes
    const double jmax = j01 * std::pow(2.0, (double)kPlDrumLr[kPlModes - 1]) + 1e-6;
    int nz = 0;
    for (int m = 0; m <= 12; m++)
        for (double x = 0.01; x < jmax + 0.0015; x += 0.001)  // the next zero (j_62 = 13.589) is far above
            if ((besselJ(m, x) < 0) != (besselJ(m, x + 0.001) < 0)) nz++;
    // plate: m^2 + 0.64 n^2, sorted
    double wp = 0;
    for (int i = 0; i < kPlModes; i++) {
        const double f = kPlPlateMN[i][0] * kPlPlateMN[i][0] + 0.64 * kPlPlateMN[i][1] * kPlPlateMN[i][1];
        wp = std::fmax(wp, std::fabs(kPlPlateLr[i] - std::log2(f / 1.64)));
    }
    bool sorted = true;
    for (int i = 1; i < kPlModes; i++)
        if (kPlBarLr[i] <= kPlBarLr[i - 1] || kPlDrumLr[i] < kPlDrumLr[i - 1] || kPlPlateLr[i] < kPlPlateLr[i - 1] || kPlBellLr[i] <= kPlBellLr[i - 1]) sorted = false;
    std::printf("tables: log2 n %.1e, bar %.1e, |J_m(zero)| %.1e, J table %.1e, plate %.1e (octaves); %d drum zeros below the top one\n",
                worst, wbar, wz, wj, wp, nz);
    CHECK(worst < 1e-6 && wbar < 1e-6 && wp < 1e-6, "ratio tables off");
    CHECK(wz < 1e-5, "a drum ratio is not a Bessel zero: %g", wz);
    CHECK(wj < 2e-5, "the drum shape table is off by %g", wj);
    CHECK(nz == kPlModes, "the drum's %d modes are not the lowest zeros (%d found)", kPlModes, nz);
    CHECK(sorted, "a geometry's ratios are not ascending");
    CHECK(std::fabs(kPlBellLr[0] + 1.0f) < 1e-6f && std::fabs(kPlBellLr[1]) < 1e-6f, "the bell's hum and prime are not 0.5 and 1");
}

// A voice set up for coefficient checks.
static PlateParams base_params() {
    PlateParams P;
    std::memset(&P, 0, sizeof P);
    P.geo = PG_STRING; P.morph = 0; P.spread = 0; P.crack = 0; P.alpha = 1.0f; P.ring_s = 2.0f; P.tilt = 0.5f;
    P.modes = (float)kPlModes; P.gnorm = 1.0f / std::sqrt((float)kPlModes); P.breath_hz = 0.5f; P.breath_depth = 0;
    P.size_st = 0; P.pitch_st = 0; P.contact_s = 0.002f; P.mallet_mode = PM_SINGLE; P.grit_hz = 20;
    P.mallet = 1; P.bow_speed = 0.1f; P.bow_press = 0.5f; P.feed_tone_hz = 2000; P.a = 0.01f; P.d = 0.5f; P.s = 1; P.r = 0.5f;
    P.width = 1; P.seed = 1;
    return P;
}

// ---- tuning and decay of every mode, every geometry
static void test_tuning() {
    static PlateEngine E;
    E.init();
    double wc = 0, wt = 0;
    int checked = 0, muted = 0;
    for (int g = 0; g < NUM_PG; g++)
        for (int note : {36, 60, 84}) {
            PlateParams P = base_params();
            P.geo = g;
            PlateVoice &V = E.v[0];
            V.note = (float)note; V.pos = 0.21f; V.damped = false;
            E.derive(V, P);
            E.update_shapes(V, P);
            for (int m = 0; m < kPlModes; m++) {
                E.update_mode(V, m, P);
                const double lr = pl_lr(g, m, E.chaos_lr);
                const double f = 440.0 * std::pow(2.0, (note - 69) / 12.0) * std::pow(2.0, lr);
                const double r = std::hypot((double)V.c[m], (double)V.s[m]);
                if (f >= 20000.0) { muted++; CHECK(V.g[m] == 0.0f, "geo %d note %d mode %d above 20 kHz not muted", g, note, m); continue; }
                const double w = std::atan2((double)V.s[m], (double)V.c[m]);
                const double cents = 1200.0 * std::log2(w * 48000.0 / (2 * kPiD) / f);
                wc = std::fmax(wc, std::fabs(cents));
                const double t60 = -3.0 / (48000.0 * std::log10(r));
                const double want = 2.0 / std::pow(f / (440.0 * std::pow(2.0, (note - 69) / 12.0)), lr > 0 ? 1.0 : 0.0);
                wt = std::fmax(wt, std::fabs(t60 / want - 1.0));
                checked++;
            }
        }
    std::printf("tuning: %d modes, worst %.3f cent; T60 against RING (f/f0)^-alpha worst %.2f %%; %d modes above 20 kHz muted\n",
                checked, wc, 100 * wt, muted);
    CHECK(wc < 0.5, "a mode is %.3f cent off", wc);
    CHECK(wt < 0.005, "a mode's T60 is %.3f %% off", 100 * wt);
}

// ---- the contraction, for random settings (and freeze)
static void test_contraction() {
    static PlateEngine E;
    E.init();
    uint32_t s = 12345;
    double worst = 0;
    for (int t = 0; t < 4000; t++) {
        PlateParams P = base_params();
        P.geo = (int)(pl_rand(s) % NUM_PG);
        P.morph = 0.5f + 0.5f * pl_noise(s);
        P.spread = 0.3f * pl_noise(s);
        P.crack = 0.5f + 0.5f * pl_noise(s);
        P.alpha = 1.0f + 0.8f * pl_noise(s);
        P.ring_s = std::pow(10.0f, 1.5f * pl_noise(s) + 0.5f);
        P.freeze = (t % 7) == 0;
        P.damp = (t % 11) == 0 ? 0.5f : 0.0f;
        P.breath_depth = 0.5f + 0.5f * pl_noise(s);
        P.breath_wave = t % NUM_PB;
        P.seed = 1 + (pl_rand(s) % 50);
        if (P.seed != E.chaos_seed) E.make_chaos(P.seed);
        PlateVoice &V = E.v[t % kPlVoices];
        V.note = 24.0f + (float)(pl_rand(s) % 90); V.pos = 0.25f + 0.25f * pl_noise(s);
        E.derive(V, P);
        E.update_shapes(V, P);
        for (int m = 0; m < kPlModes; m++) {
            E.update_mode(V, m, P);
            worst = std::fmax(worst, std::hypot((double)V.c[m], (double)V.s[m]));
        }
    }
    std::printf("contraction: max |(c, s)| over 4000 random settings %.9f (1 - %.2e)\n", worst, 1 - worst);
    CHECK(worst < 1.0 - 5e-7, "a mode's |(c, s)| = %.9f", worst);
}

// ---- a retune keeps the amplitude; the undriven loop equals the driven one with zero input
static void test_phasor() {
    static PlateEngine E;
    E.init();
    PlateParams P = base_params();
    P.ring_s = 1e9f;  // r = kPlRMax
    PlateVoice &V = E.v[0];
    V.note = 60; V.pos = 0.2f;
    E.derive(V, P); E.update_shapes(V, P);
    for (int m = 0; m < kPlModes; m++) E.update_mode(V, m, P);
    V.re[0] = 0.3f; V.im[0] = -0.4f;  // |z| = 0.5
    float L[kBlock] = {0}, R[kBlock] = {0}, ex[kBlock] = {0};
    PlateEngine::run_block(V, 0, ex, L, R, false);
    const double a0 = std::hypot((double)V.re[0], (double)V.im[0]);
    V.note = 73;  // retune by 13 semitones while ringing
    E.derive(V, P);
    for (int m = 0; m < kPlModes; m++) E.update_mode(V, m, P);
    PlateEngine::run_block(V, 0, ex, L, R, false);
    const double a1 = std::hypot((double)V.re[0], (double)V.im[0]);
    const double rr = std::pow((double)kPlRMax, 16.0);
    std::printf("phasor: a retune while ringing: amplitude ratio %.9f (decay over 16 samples %.9f)\n", a1 / a0, rr);
    CHECK(std::fabs(a1 / a0 - rr) < 1e-5, "a retune changed the amplitude: %.9f", a1 / a0);
    // driven with zeros == undriven, bit for bit
    PlateVoice A = V, B = V;
    float La[kBlock] = {0}, Ra[kBlock] = {0}, Lb[kBlock] = {0}, Rb[kBlock] = {0};
    for (int m = 0; m < kPlModes; m++) { A.re[m] = B.re[m] = 0.01f * (float)(m + 1); A.im[m] = B.im[m] = -0.007f * (float)m; }
    for (int k = 0; k < 50; k++) {
        PlateEngine::run_block(A, 0, ex, La, Ra, true);
        PlateEngine::run_block(B, 0, ex, Lb, Rb, false);
    }
    bool same = std::memcmp(A.re, B.re, sizeof A.re) == 0 && std::memcmp(A.im, B.im, sizeof A.im) == 0 &&
                std::memcmp(La, Lb, sizeof La) == 0 && std::memcmp(Ra, Rb, sizeof Ra) == 0;
    CHECK(same, "the undriven loop differs from the driven one with zero input");
}

// ---- the controller and an engine, run together
static PlateCtl pc;
static PlateEngine pe;
static void kon(int n, int v = 100) { pc.midi(0x90, (uint8_t)n, (uint8_t)v); }
static void koff(int n) { pc.midi(0x80, (uint8_t)n, 0); }
static void run(long blocks, std::vector<float> *L = 0, std::vector<float> *R = 0, const float *ext = 0) {
    for (long b = 0; b < blocks; b++) {
        pc.tick();
        float l[kBlock], r[kBlock];
        pe.render(plbus(), ext, l, r);
        if (L) for (int i = 0; i < kBlock; i++) { L->push_back(l[i]); R->push_back(r[i]); }
    }
}
static double peak(const std::vector<float> &L, const std::vector<float> &R, size_t from = 0, size_t to = (size_t)-1) {
    double p = 0;
    for (size_t i = from; i < std::min(to, L.size()); i++) p = std::fmax(p, std::fmax(std::fabs(L[i]), std::fabs(R[i])));
    return p;
}
static double rms(const std::vector<float> &L, size_t from, size_t to) {
    double s = 0;
    for (size_t i = from; i < to; i++) s += 0.5 * (L[i] * L[i]);
    return std::sqrt(s / (double)(to - from));
}

// Simulated decays: modes 0 and 5 of a string, alone, run for 2 s: the
// amplitude falls by 60 dB in T60 = RING (f/f0)^-alpha.
static void test_decay() {
    static PlateEngine E;
    E.init();
    PlateParams P = base_params();
    P.ring_s = pl_ring(64);  // 2.5 s
    P.alpha = 0.6f;
    PlateVoice &V = E.v[0];
    V.note = 48; V.pos = 0.2f;
    E.derive(V, P); E.update_shapes(V, P);
    for (int m = 0; m < kPlModes; m++) E.update_mode(V, m, P);
    double worst = 0;
    for (int m : {0, 5}) {
        for (int k = 0; k < kPlModes; k++) { V.re[k] = 0.0f; V.im[k] = 0.0f; }
        V.re[m] = 1.0f;
        float L[kBlock], R[kBlock], ex[kBlock] = {0};
        const int blocks = (int)(2.0f * kControlRate);
        for (int b = 0; b < blocks; b++) {
            for (int i = 0; i < kBlock; i++) L[i] = R[i] = 0.0f;
            PlateEngine::run_block(V, 0, ex, L, R, false);
        }
        const double a = std::hypot((double)V.re[m], (double)V.im[m]), t = blocks * kBlock / 48000.0;
        const double t60 = -60.0 * t / (20.0 * std::log10(a));
        const double want = P.ring_s / std::pow((double)(m + 1), (double)P.alpha);
        worst = std::fmax(worst, std::fabs(t60 / want - 1));
        std::printf("decay: mode %d simulated T60 %.4f s, formula %.4f s\n", m, t60, want);
    }
    CHECK(worst < 0.005, "a simulated T60 is %.2f %% off", 100 * worst);
}

// The bow and the feedback sustain an oscillation; without them a mode decays.
static void test_bow_feed() {
    // bow alone (no mallet): RMS steady over the last two seconds of four
    pc.init(); pe.init();
    pc.apply_preset(3);  // bowed bowl
    pc.fader[PF_MALLET] = 0; pc.fader[PF_BOW] = 110; pc.fader[PF_A] = 30;
    pc.knob[PLPAGE_SOUND][PK_BREATH] = 0;  // no slow motion: a steady regime
    kon(60);
    std::vector<float> L, R;
    run((long)(4.0f * kControlRate), &L, &R);
    const double b1 = rms(L, 96000, 144000), b2 = rms(L, 144000, 192000);
    // feedback alone: grows from silence (the noise seed) and holds, bounded
    pc.init(); pe.init();
    pc.apply_preset(5);  // feedback gong
    pc.fader[PF_MALLET] = 0; pc.fader[PF_FEED] = 110; pc.fader[PF_A] = 0;
    kon(60);
    std::vector<float> L2, R2;
    run((long)(6.0f * kControlRate), &L2, &R2);
    const double f1 = rms(L2, 0, 24000), f2 = rms(L2, 240000, 288000);
    // feedback off: a struck gong decays
    pc.init(); pe.init();
    pc.apply_preset(5);
    pc.fader[PF_FEED] = 0;
    kon(60);
    std::vector<float> L3, R3;
    run((long)(6.0f * kControlRate), &L3, &R3);
    const double d1 = rms(L3, 24000, 48000), d2 = rms(L3, 240000, 288000);
    std::printf("bow: rms %.4f then %.4f (steady); feedback: rms %.2e at start, %.4f after 5 s; struck, no feedback: %.4f -> %.4f\n",
                b1, b2, f1, f2, d1, d2);
    CHECK(b1 > 0.01 && std::fabs(b2 / b1 - 1) < 0.1, "the bow does not sustain: %.4f, %.4f", b1, b2);
    CHECK(f1 < 0.01 && f2 > 0.05, "the feedback does not sing on its own: %.2e, %.4f", f1, f2);
    CHECK(d2 < 0.5 * d1, "without feedback the gong does not decay: %.4f -> %.4f", d1, d2);
}

// Keys, pages, pickup, buttons, PLACE, HOLD, pedal, transport, pads.
static void test_ctl() {
    pc.init(); pe.init();
    run(2);
    CHECK(pc.preset == 0 && pc.geo == PG_PLATE, "power-on is not preset 1 (glass plate)");
    // PITCH: kPlVoices keys take kPlVoices voices; one more takes the quietest released one
    kon(48); kon(52); kon(55); run(2);
    int gated = 0;
    for (int i = 0; i < kPlVoices; i++) gated += plbus().gate[i];
    CHECK(gated == kPlVoices, "%d keys did not gate %d voices (%d)", kPlVoices, kPlVoices, gated);
    koff(52); run(2000);  // its voice rings down while the others ring on (struck at the same force)
    kon(64); run(2);
    bool on64 = false;
    for (int i = 0; i < kPlVoices; i++) on64 |= plbus().gate[i] && (int)plbus().note[i] == 64;
    CHECK(on64, "key 64 got no voice");
    pc.midi(0xB0, 123, 0); run(2);
    // PLACE: every key on voice 0, the key choosing the strike point
    pc.midi(0xB0, 13, 127); run(2);  // button 3
    CHECK(pc.place, "button 3 did not switch to PLACE");
    kon(36); run(2);
    const float p36 = plbus().pos[0];
    kon(84); run(2);
    const float p84 = plbus().pos[0];
    CHECK(plbus().gate[0] && std::fabs(p36 - 0.03f) < 1e-6f && std::fabs(p84 - 0.5f) < 1e-6f && plbus().note[0] == 48.0f,
          "PLACE: pos %.3f, %.3f, note %.1f", p36, p84, plbus().note[0]);
    koff(36); run(2);
    CHECK(plbus().gate[0], "PLACE: one key up released the object while another is held");
    koff(84); run(2);
    CHECK(!plbus().gate[0], "PLACE: all keys up, still gated");
    pc.midi(0xB0, 13, 0); run(2);
    CHECK(!pc.place, "button 3 did not switch back to PITCH");
    // pot modes are the pages; pickup from an anchor mid-travel
    pc.midi(0xB0, 41, 64); run(1);
    CHECK(pc.page == PLPAGE_OBJECT, "pot mode 2 is not the OBJECT page");
    pc.midi(0xB0, 51, 64); run(1);
    CHECK(pc.page == PLPAGE_FX, "pot mode 3 is not the FX page");
    pc.midi(0xB0, 21, 30); run(1);
    CHECK(pc.page == PLPAGE_SOUND, "pot mode 1 is not the SOUND page");
    // buttons 2-8
    const bool d0 = pc.damp_rel, i0 = pc.in_open, s0 = pc.scrape, f0 = pc.feed_neg;
    const int b0 = pc.breath_wave, m0 = pc.mallet_mode;
    for (int b : {11, 12, 15, 16, 17, 18}) { pc.midi(0xB0, (uint8_t)b, 127); }  // not 13 (KEYS: all keys off)
    run(1);
    CHECK(pc.damp_rel != d0 && pc.breath_wave == (b0 + 1) % NUM_PB && pc.mallet_mode == (m0 + 1) % NUM_PM &&
          pc.in_open != i0 && pc.scrape != s0 && pc.feed_neg != f0 && !pc.place, "a fader button does not act");
    pc.midi(0xB0, 19, 127); run(1);
    CHECK(pc.preset == 1, "button 9 did not step to preset 2");
    // ch 14 (the PATCH pad mode's bottom row) loads patches now: no preset change here
    pc.midi(0x9D, patch_pad_note(4), 100); run(1);
    CHECK(pc.preset == 1, "a ch 14 note changed the preset");
    // top pad 5 = preset 5; Undo = preset 1
    pc.midi(0x99, 48, 100); pc.midi(0x89, 48, 0); run(1);
    CHECK(pc.preset == 4, "top pad 5 is not preset 5 (%d)", pc.preset);
    pc.midi(0xBF, 77, 127); run(1);
    CHECK(pc.preset == 0, "Undo did not return to preset 1");
    // Track < > steps the geometry; Capture rolls the dice
    pc.midi(0xBF, 103, 127); run(1);
    CHECK(pc.geo == PG_BELL, "Track > did not step to BELL (%d)", pc.geo);
    const uint32_t seed0 = pc.seed;
    pc.midi(0xBF, 74, 127); run(1);
    CHECK(pc.seed != seed0 && plbus().P.seed == pc.seed, "DICE did not change the seed");
    // Quantise = freeze; Stop damps for a quarter second
    pc.midi(0xBF, 75, 127); run(1);
    CHECK(pc.freeze && plbus().P.freeze, "Quantise did not freeze");
    pc.midi(0xBF, 116, 127); run(1);
    CHECK(plbus().P.damp == 1.0f, "Stop did not damp");
    run((long)(0.3f * kControlRate));
    CHECK(plbus().P.damp == 0.0f, "Stop's damping did not end");
    // HOLD keeps a key; the pedal too
    pc.midi(0xBF, 115, 127); run(1);
    kon(60); run(1); koff(60); run(1);
    bool held = false;
    for (int i = 0; i < kPlVoices; i++) held |= plbus().gate[i] && (int)plbus().note[i] == 60;
    CHECK(held, "HOLD did not keep the key");
    pc.midi(0xBF, 115, 127); run(1);
    pc.midi(0xB0, 64, 127); kon(62); run(1); koff(62); run(1);
    held = false;
    for (int i = 0; i < kPlVoices; i++) held |= plbus().gate[i] && (int)plbus().note[i] == 62;
    CHECK(held, "the pedal did not keep the key");
    pc.midi(0xB0, 64, 0); run(1);
    // bottom pad 1 (DAMP) by pressure; mod wheel adds MORPH
    pc.midi(0x99, 36, 100); run(1);
    CHECK(plbus().P.damp > 0.7f, "the DAMP pad does not damp");
    pc.midi(0x89, 36, 0); run(1);
    pc.midi(0xB0, 1, 127); run(1);
    CHECK(plbus().P.morph == 1.0f, "the mod wheel does not add MORPH");
    std::printf("controller: keys, PLACE, pages, buttons, presets, track, dice, freeze, stop, hold, pedal, pads checked\n");
}

// The panel (2026-12-18, the common ground: the played controls on the
// faders, the envelope on SOUND knobs 1-4). Each value has exactly one
// control; each control moves its value (an explicit table here, not the
// header's) and nothing else; the buttons under faders 6 and 8 switch what
// those faders drive; pickup follows the value: a control's position
// anchors the value it moves after a preset and after DICE.
static void pl_cc(uint8_t num, uint8_t v) { pc.midi(0xB0, num, v); pc.tick(); }
static void test_panel() {
    int seen[NUM_PV] = {0};
    for (int g = 0; g < NUM_PLPAGES; g++)
        for (int k = 0; k < 8; k++) seen[kPlPanelKnob[g][k]]++;
    for (int f = 0; f < NUM_PF; f++) seen[kPlPanelFader[f]]++;
    int bad = 0;
    for (int id = 0; id < NUM_PV; id++) bad += seen[id] != 1;
    CHECK(bad == 0, "panel: %d values without exactly one control", bad);
    // CC -> the stored value it must move (group 0-2 knob pages, 3 faders)
    struct Lands { uint8_t cc; int g, i; };
    static const Lands L[] = {
        {71, PLPAGE_SOUND, PK_BRATE}, {72, PLPAGE_SOUND, PK_BREATH}, {73, PLPAGE_SOUND, PK_BRIGHT}, {74, PLPAGE_SOUND, PK_RING},
        {75, 3, PF_MALLET}, {76, 3, PF_FEED}, {77, 3, PF_BOW}, {78, 3, PF_INPUT}, {79, 3, PF_VOL},
        {21, 3, PF_A}, {22, 3, PF_D}, {23, 3, PF_S}, {24, 3, PF_R},
        {25, PLPAGE_SOUND, PK_MORPH}, {26, PLPAGE_SOUND, PK_MATERIAL}, {27, PLPAGE_SOUND, PK_POS}, {28, PLPAGE_SOUND, PK_CRACK},
        {41, PLPAGE_OBJECT, 0}, {42, PLPAGE_OBJECT, 1}, {43, PLPAGE_OBJECT, 2}, {44, PLPAGE_OBJECT, 3},
        {45, PLPAGE_OBJECT, 4}, {46, PLPAGE_OBJECT, 5}, {47, PLPAGE_OBJECT, 6}, {48, PLPAGE_OBJECT, 7},
        {51, PLPAGE_FX, 0}, {52, PLPAGE_FX, 1}, {53, PLPAGE_FX, 2}, {54, PLPAGE_FX, 3},
        {55, PLPAGE_FX, 4}, {56, PLPAGE_FX, 5}, {57, PLPAGE_FX, 6}, {58, PLPAGE_FX, 7}};
    int wrong = 0;
    for (const Lands &l : L) {
        pc.init();
        pl_cc(l.cc, 0);  // selects the page; a control not yet picked anchors here
        uint8_t before[NUM_PLPAGES * 8 + NUM_PF];
        std::memcpy(before, pc.knob, sizeof pc.knob);
        std::memcpy(before + sizeof pc.knob, pc.fader, sizeof pc.fader);
        const size_t at = l.g < 3 ? (size_t)(l.g * 8 + l.i) : sizeof pc.knob + (size_t)l.i;
        for (uint8_t v : {(uint8_t)127, (uint8_t)5}) {
            pl_cc(l.cc, v);  // 127: caught up from any anchor; 5: followed
            uint8_t now[sizeof before];  // every value, the target set back to its old one
            std::memcpy(now, pc.knob, sizeof pc.knob);
            std::memcpy(now + sizeof pc.knob, pc.fader, sizeof pc.fader);
            const uint8_t got = now[at];
            now[at] = before[at];
            if (got != v || std::memcmp(now, before, sizeof now) != 0) {
                wrong++;
                std::printf("  CC %d at %d: target %d, other values %s\n", l.cc, v, got,
                            std::memcmp(now, before, sizeof now) ? "moved" : "kept");
            }
        }
    }
    CHECK(wrong == 0, "panel: %d CC moves landed wrong", wrong);
    // buttons 6 and 8 under FEED and INPUT
    pc.init();
    const bool f0 = pc.feed_neg, i0 = pc.in_open;
    pl_cc(16, 127);
    CHECK(pc.feed_neg != f0 && pc.in_open == i0, "button 6 is not FEED + / -");
    pl_cc(18, 127);
    CHECK(pc.feed_neg != f0 && pc.in_open != i0, "button 8 is not INPUT keys / open");
    // pickup per value. (a) A control resting on a preset's value is picked
    // at once: fader 4 (ring) and SOUND knob 1 (attack) set to preset 4's,
    // then preset 4, then each moved 20 steps: the values follow at once.
    const PlatePreset &p = kPlPresets[3];
    pc.init();
    pl_cc(74, p.knob[PLPAGE_SOUND][PK_RING]);
    pl_cc(21, p.fader[PF_A]);
    pc.apply_preset(3); pc.tick();
    pl_cc(74, (uint8_t)(p.knob[PLPAGE_SOUND][PK_RING] + 20));
    pl_cc(21, (uint8_t)(p.fader[PF_A] + 20));
    CHECK(pc.knob[PLPAGE_SOUND][PK_RING] == p.knob[PLPAGE_SOUND][PK_RING] + 20, "pickup: fader 4 on the preset's ring did not follow (%d)", pc.knob[PLPAGE_SOUND][PK_RING]);
    CHECK(pc.fader[PF_A] == p.fader[PF_A] + 20, "pickup: SOUND knob 1 on the preset's attack did not follow (%d)", pc.fader[PF_A]);
    // (b) away from it, a step does not jump: fader 3 (bright) and SOUND
    // knob 4 (release) at 10, preset 4, one step up
    pc.init();
    pl_cc(73, 10); pl_cc(24, 10);
    pc.apply_preset(3); pc.tick();
    pl_cc(73, 11); pl_cc(24, 11);
    CHECK(std::abs(pc.knob[PLPAGE_SOUND][PK_BRIGHT] - p.knob[PLPAGE_SOUND][PK_BRIGHT]) <= 2, "pickup: fader 3 jumped to %d (preset %d)", pc.knob[PLPAGE_SOUND][PK_BRIGHT], p.knob[PLPAGE_SOUND][PK_BRIGHT]);
    CHECK(std::abs(pc.fader[PF_R] - p.fader[PF_R]) <= 2, "pickup: SOUND knob 4 jumped to %d (preset %d)", pc.fader[PF_R], p.fader[PF_R]);
    // (c) DICE sets BRIGHT (fader 3: 45..110) and RING (fader 4: 60..110):
    // faders following at 10 must pick them up again, not jump back
    pc.init();
    pl_cc(73, 10); pl_cc(74, 10);
    pc.midi(0xBF, 74, 127); pc.tick();
    const uint8_t bd = pc.knob[PLPAGE_SOUND][PK_BRIGHT], rd = pc.knob[PLPAGE_SOUND][PK_RING];
    pl_cc(73, 11); pl_cc(74, 11);
    CHECK(std::abs(pc.knob[PLPAGE_SOUND][PK_BRIGHT] - bd) <= 2 && std::abs(pc.knob[PLPAGE_SOUND][PK_RING] - rd) <= 2,
          "pickup: after DICE faders 3, 4 jumped to %d, %d (dice %d, %d)", pc.knob[PLPAGE_SOUND][PK_BRIGHT], pc.knob[PLPAGE_SOUND][PK_RING], bd, rd);
    std::printf("panel: %d values, one control each; %zu controls land on their values; buttons 6, 8; pickup per value after a preset and DICE\n",
                (int)NUM_PV, sizeof L / sizeof L[0]);
}

// Every preset at a firm and at a soft key.
static void test_presets() {
    std::printf("presets, one key (C4) for 2 s:\n");
    for (int p = 0; p < kNumPlPresets; p++)
        for (float vel : {0.8f, 0.3f}) {
            pc.init(); pe.init();
            pc.apply_preset(p);
            run(4);
            kon(60, (int)(vel * 127));
            std::vector<float> L, R;
            run((long)(2.0f * kControlRate), &L, &R);
            koff(60);
            run((long)(1.0f * kControlRate), &L, &R);
            const double pk = peak(L, R, 0, (size_t)(2 * 48000)), pk2 = peak(L, R);
            bool finite = true;
            for (size_t i = 0; i < L.size(); i++) finite &= std::isfinite(L[i]) && std::isfinite(R[i]);
            std::printf("  %d %-16s vel %.1f: peak %.3f (%.1f dBFS)\n", p + 1, kPlPresets[p].name, vel, pk, 20 * std::log10(pk + 1e-12));
            CHECK(finite && pk2 < 1.0, "preset %d: not finite or over full scale", p + 1);
            CHECK(pk > (vel > 0.5f ? 0.1 : 0.05), "preset %d (%s) at velocity %.1f peaks at %.3f", p + 1, kPlPresets[p].name, vel, pk);
        }
}

// Random settings, every exciter at full, white noise in: finite, |out| < 1.
static void test_bounds() {
    uint32_t s = 777;
    double worst = 0, zmax = 0;
    for (int t = 0; t < 24; t++) {
        pc.init(); pe.init();
        pc.apply_preset(t % kNumPlPresets);
        for (int g = 0; g < NUM_PLPAGES; g++)
            for (int k = 0; k < 8; k++) pc.knob[g][k] = (uint8_t)(pl_rand(s) % 128);
        for (int f = 0; f < 8; f++) pc.fader[f] = 127;
        pc.knob[PLPAGE_OBJECT][PO_PRESS] = 127;
        pc.geo = (int)(pl_rand(s) % NUM_PG);
        pc.in_open = true; pc.feed_neg = t & 1; pc.freeze = (t % 5) == 0; pc.mallet_mode = PM_ROLL;
        pc.perf[PPERF_SCRAPE] = 1.0f; pc.perf[PPERF_BOW] = 1.0f; pc.perf[PPERF_SWELL] = 1.0f;
        for (int k = 0; k < kPlVoices; k++) kon(30 + (int)(pl_rand(s) % 70));
        float ext[kBlock];
        for (long b = 0; b < (long)(3.0f * kControlRate); b++) {
            for (int i = 0; i < kBlock; i++) ext[i] = 2.0f * pl_noise(s);  // full scale, both sides
            pc.tick();
            float l[kBlock], r[kBlock];
            pe.render(plbus(), ext, l, r);
            for (int i = 0; i < kBlock; i++) {
                const double a = std::fmax(std::fabs(l[i]), std::fabs(r[i]));
                if (!std::isfinite(a)) worst = 1e9;
                worst = std::fmax(worst, a);
            }
        }
        for (int v = 0; v < kPlVoices; v++)
            for (int m = 0; m < kPlModes; m++) zmax = std::fmax(zmax, std::hypot((double)pe.v[v].re[m], (double)pe.v[v].im[m]));
    }
    std::printf("bounds: 24 random settings, every exciter at full, noise in: output peak %.4f, largest mode |z| %.3f\n", worst, zmax);
    CHECK(worst < 1.0, "the output reached %.4f", worst);
    CHECK(zmax < 1e3, "a mode reached |z| = %.3g", zmax);
}

// Same input, same output.
static void test_determinism() {
    std::vector<float> a, b, ra, rb;
    for (int k = 0; k < 2; k++) {
        pc.init(); pe.init();
        pc.apply_preset(7);  // chaos sculpture: roll, drift
        kon(60); kon(67);
        run((long)(1.0f * kControlRate), k ? &b : &a, k ? &rb : &ra);
    }
    CHECK(a == b && ra == rb, "two runs differ");
}

// Saved presets (lib/preset_store.h): the gesture over MIDI, the round trip
// of random panels (DICE included: the object's seed is kept), and
// coverage: preset i's records saved in slot j make a pad on j publish
// preset i's buses (a field load() sets but the records miss would show).
static void pl_lock(int v) { pc.midi(0xBF, 52, (uint8_t)v); }
static void pl_select(int v) { pc.midi(0xBF, 51, (uint8_t)v); }
static void pl_top_pad(int k) {
    const uint8_t n = (uint8_t)(k < 4 ? 40 + k : 44 + k);
    pc.midi(0x99, n, 100); pc.midi(0x89, n, 0); pc.tick();
}
static std::vector<uint8_t> pl_panel() {  // the records, then the buses
    uint8_t buf[kPsSlotBytes];
    const PsReader r = pstest::records(pc, buf, sizeof buf);
    std::vector<uint8_t> v(r.rec, r.rec + r.used);
    pc.publish();
    const uint8_t *p = (const uint8_t *)&plbus();
    v.insert(v.end(), p, p + sizeof(PlateBus));
    p = (const uint8_t *)&bus();
    v.insert(v.end(), p, p + sizeof(Bus));
    return v;
}
static std::vector<uint8_t> pl_buses() {
    std::vector<uint8_t> v;
    const uint8_t *p = (const uint8_t *)&plbus();
    v.insert(v.end(), p, p + sizeof(PlateBus));
    p = (const uint8_t *)&bus();
    v.insert(v.end(), p, p + sizeof(Bus));
    return v;
}
static void test_saved_presets() {
    pstest::ready();
    pc.init();
    const uint32_t nrec = pstest::record_bytes(pc);
    CHECK(nrec <= kPsSlotBytes - 2, "plate records %u bytes, slot %u", nrec, kPsSlotBytes - 2);
    std::vector<uint8_t> want[kNumPlPresets];
    for (int i = 0; i < kNumPlPresets; i++) {
        pstest::ready();
        pc.init();
        pc.apply_preset(i);
        pc.tick();
        want[i] = pl_buses();
    }
    int bad = 0;
    for (int i = 0; i < kNumPlPresets; i++)
        for (int j = 0; j < kNumPlPresets; j++) {
            pstest::ready();
            pc.init();
            pc.apply_preset(i);
            ps_save(pc, j);
            pc.init();
            pc.apply_preset(j);
            pc.tick();
            if (pl_buses() != want[i]) bad++;
        }
    CHECK(bad == 0, "%d of 64 pairs: preset i's records in slot j do not publish preset i", bad);
    // random panels: save with the gesture, play another preset, recall
    pstest::ready();
    pc.init();
    uint32_t seed = 31;
    auto rnd = [&seed]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; };
    static const uint8_t cc16s[] = {102, 103, 74, 77};
    bad = 0;
    int diced = 0;
    for (int it = 0; it < 300; it++) {
        for (int m = 0; m < 12; m++) {
            const uint32_t x = rnd() % 6, v = rnd() % 128;
            if (x == 0) pc.midi(0xB0, (uint8_t)(21 + rnd() % 8), (uint8_t)v);        // SOUND
            else if (x == 1) pc.midi(0xB0, (uint8_t)(41 + rnd() % 8), (uint8_t)v);   // OBJECT
            else if (x == 2) pc.midi(0xB0, (uint8_t)(51 + rnd() % 8), (uint8_t)v);   // FX
            else if (x == 3) { static const uint8_t fs[7] = {71, 72, 73, 74, 75, 76, 77}; pc.midi(0xB0, fs[rnd() % 7], (uint8_t)v); }  // faders 1-8 but INPUT (fader 8)
            else if (x == 4) pc.midi(0xB0, (uint8_t)(11 + rnd() % 8), 127);          // buttons 1-8
            else pc.midi(0xBF, cc16s[rnd() % 4], 127);
            pc.tick();
        }
        if (pc.seed != 1) diced++;
        const int k = (int)(rnd() % 8), j = (int)((k + 1 + rnd() % 7) % 8);
        const std::vector<uint8_t> w = pl_panel();
        const uint32_t w0 = pstore().want;
        pl_lock(127); pl_top_pad(k); pl_lock(0); pc.tick();
        if (pl_panel() != w || pc.preset != k || pstore().want != w0 + 1 || !ps_saved(k)) bad++;
        pl_top_pad(j);
        pl_top_pad(k);
        if (pl_panel() != w || pc.preset != k) bad++;
    }
    CHECK(bad == 0, "random panels: %d of 300 saves or recalls differ", bad);
    CHECK(diced > 100, "random panels: only %d with a diced seed", diced);
    // INPUT is not saved: a recall closes it, as every preset here does
    pc.midi(0xB0, 78, 0); pc.midi(0xB0, 78, 127); pc.tick();  // fader 8, through the pickup
    CHECK(pc.fader[PF_INPUT] == 127, "the INPUT fader did not move");
    pl_lock(127); pl_top_pad(1); pl_lock(0); pc.tick();
    pl_top_pad(1);
    CHECK(pc.fader[PF_INPUT] == kPlPresets[1].fader[PF_INPUT], "a saved preset kept the INPUT fader");
    // a released Lock, and one held over 3 s, recall instead
    const uint32_t w0 = pstore().want;
    pl_lock(127); pl_lock(0); pl_top_pad(2);
    CHECK(pstore().want == w0 && pc.preset == 2, "a released Lock saved");
    pl_lock(127);
    for (uint32_t t = 0; t <= kPsArmTicks + 1; t++) pc.tick();
    pl_top_pad(3);
    CHECK(pstore().want == w0 && pc.preset == 3, "Lock armed after 3 s");
    // Select + pad: the built-in back, and heard at once
    std::vector<uint8_t> builtin;
    {
        pstest::absent();
        pc.init();
        pc.apply_preset(4);
        builtin = pl_panel();
        pstest::ready();
        pc.init();
    }
    pc.midi(0xB0, 73, 5); pc.tick();     // fader 3 (bright) jumps at power-on
    pl_lock(127); pl_top_pad(4); pl_lock(0); pc.tick();
    CHECK(ps_saved(4), "slot 5 not saved");
    pl_top_pad(0);
    pl_select(127); pl_top_pad(4); pl_select(0); pc.tick();
    CHECK(!ps_saved(4) && pl_panel() == builtin && pc.preset == 4, "Select + pad: not the built-in");
    // power-on and Undo recall a saved preset 1
    pc.midi(0xB0, 73, 9); pc.midi(0xBF, 74, 127); pc.tick();  // and a diced object
    pl_lock(127); pl_top_pad(0); pl_lock(0); pc.tick();
    const std::vector<uint8_t> w = pl_panel();
    pc.init();
    CHECK(pl_panel() == w && pc.seed != 1, "power-on is not the saved preset 1");
    pl_top_pad(5);
    pc.midi(0xBF, 77, 127); pc.tick();
    CHECK(pl_panel() == w, "Undo is not the saved preset 1");
    // no store: the gesture does nothing
    pstest::absent();
    pc.init();
    const std::vector<uint8_t> w2 = pl_panel();
    pl_lock(127); pl_top_pad(6); pl_lock(0); pc.tick();
    CHECK(pl_panel() == w2 && pc.preset == 0 && !ps_saved(6), "without a store the gesture acted");
    pstest::absent();
    std::printf("saved presets: records %u bytes; 64 preset pairs publish alike; 300 random panels (%d diced) kept\n", nrec, diced);
}

int main() {
    test_tables();
    test_tuning();
    test_contraction();
    test_phasor();
    test_decay();
    test_bow_feed();
    test_ctl();
    test_panel();
    test_saved_presets();
    test_presets();
    test_bounds();
    test_determinism();
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("plate: all tests passed\n");
    return 0;
}
