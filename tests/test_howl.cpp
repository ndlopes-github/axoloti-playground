// Host tests for the howl patch (lib/howl_net.h, lib/howl_ctl.h).
//   make test_howl
//
// Exact or bounded results: the helpers against libm (h_log2, h_atan, the
// fold's sine), every saturator bounded by 1.5 with slope 1 at 0 and NaN
// mapped to a finite value, the band-pass's zero at DC and unit, zero-phase
// gain at its centre, the topologies (zero diagonal, rows summing to 1),
// the Hilbert pair's 90 degrees and the spiral's shift direction. Measured
// and printed: the howl's tuning from C1 to C7 (each loop on its key), the
// output bound and the line bound over random settings, no DC, no dead
// state (noise start, NaN recovery, CHOKE, breathing), determinism, every
// preset's level with a firm and a soft key, FLIP (an octave down, hollow, in
// every preset, without a click), the controller.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <vector>

#include "../lib/howl_ctl.h"
#include "click_metric.h"
#include "howl_ctl_ref.h"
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
static float g_mem[kHCh * kHLen];

static uint32_t g_rng = 12345;
static float urand() {  // [0, 1)
    g_rng ^= g_rng << 13; g_rng ^= g_rng >> 17; g_rng ^= g_rng << 5;
    return (float)(g_rng >> 8) * (1.0f / 16777216.0f);
}

// A plain parameter set: one channel howling at hz, the rest quiet.
static HowlParams plain(float hz, float g0) {
    HowlParams P;
    std::memset(&P, 0, sizeof(P));
    for (int i = 0; i < kHCh; i++) { P.hz[i] = hz; P.g[i] = 0.0f; }
    P.g[0] = g0;
    P.q = 6.0f;
    P.glide = 0.005f;
    P.drive = 1.0f;
    P.sat = HSAT_SOFT;
    P.cut_hz = 20000.0f;
    P.level = 1.0f;
    P.width = 0.0f;
    return P;
}

// Frequency of x by upward zero crossings (linear interpolation), over the
// crossings between the first and the last.
static double zc_freq(const std::vector<float> &x) {
    double first = -1, last = -1;
    long n = 0;
    for (size_t i = 1; i < x.size(); i++)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f) {
            const double t = (double)(i - 1) + x[i - 1] / (double)(x[i - 1] - x[i]);
            if (first < 0) first = t; else n++;
            last = t;
        }
    return n > 0 ? n * 48000.0 / (last - first) : 0.0;
}

static void test_helpers() {
    double el = 0, ea = 0, ef = 0, fmaxv = 0;
    for (int k = 0; k < 200000; k++) {
        const float x = std::ldexp(0.5f + urand(), (int)(urand() * 40) - 20);
        el = std::fmax(el, std::fabs(h_log2(x) - std::log2((double)x)));
        const float t = std::tan(urand() * 1.5f);
        ea = std::fmax(ea, std::fabs(h_atan(t) - std::atan((double)t)));
        const float y = (urand() - 0.5f) * 40.0f;
        ef = std::fmax(ef, std::fabs(h_fold(y) - std::sin((double)y)));
        fmaxv = std::fmax(fmaxv, std::fabs(h_fold((urand() - 0.5f) * 1e5f)));
    }
    std::printf("helpers: h_log2 max error %.2e, h_atan %.2e rad, fold vs sin %.2e (|fold| <= %.5f)\n", el, ea, ef, fmaxv);
    CHECK(el < 2e-5, "h_log2 error %g", el);
    CHECK(ea < 1.2e-5, "h_atan error %g", ea);
    CHECK(ef < 1.6e-3, "fold error %g", ef);
    CHECK(fmaxv <= 1.0011, "fold exceeds its bound: %g", fmaxv);
    // clamps: values, NaN, infinities
    CHECK(h_clamp(0.3f, kHLim15) == 0.3f && h_clamp(-2.0f, kHLim15) == -1.5f && h_clamp(7.0f, kHLim10) == 1.0f, "h_clamp values");
    const float qn = std::nanf(""), inf = INFINITY;
    CHECK(std::fabs(h_clamp(qn, kHLim15)) == 1.5f && h_clamp(inf, kHLim15) == 1.5f && h_clamp(-inf, kHLim15) == -1.5f, "h_clamp of NaN/inf");
    CHECK(std::isfinite(h_fold(qn)) && std::isfinite(h_fold(inf)), "fold of NaN/inf");
    // saturators: bounded, slope 1 at 0, NaN -> finite
    for (int s = 0; s < NUM_HSAT; s++) {
        const HSat st = h_sat_poly(s);
        double mx = 0;
        bool fin = true;
        for (int k = 0; k < 200000; k++) {
            const float x = (urand() - 0.5f) * (k < 100000 ? 6.0f : 1e6f);
            const float y = s == HSAT_FOLD ? h_fold(x) : h_poly(x, st);
            mx = std::fmax(mx, std::fabs(y));
        }
        const float yn = s == HSAT_FOLD ? h_fold(qn) : h_poly(qn, st);
        fin = std::isfinite(yn);
        const float e = 1e-3f;
        const float slope = s == HSAT_FOLD ? (h_fold(e) - h_fold(-e)) / (2 * e) : (h_poly(e, st) - h_poly(-e, st)) / (2 * e);
        std::printf("  saturator %-5s: max |S| %.4f, slope at 0 %.4f\n", kHSatNames[s], mx, slope);
        CHECK(mx <= 1.5, "%s exceeds 1.5: %g", kHSatNames[s], mx);
        CHECK(std::fabs(slope - 1.0f) < (s == HSAT_FOLD ? 0.02f : 0.01f), "%s slope at 0: %g", kHSatNames[s], slope);
        CHECK(fin, "%s lets a NaN through", kHSatNames[s]);
    }
}

// The engine's band-pass alone (the same formulas): zero at DC, unit gain
// and zero phase at the centre.
static void test_bandpass() {
    const float fs = kSampleRate, f0 = 440.0f, q = 6.0f, kq = 1.0f / q;
    const float g = fast_tan_pi(f0 / fs), a1 = 1.0f / (1.0f + g * (g + kq)), a2 = g * a1, a3 = g * a2;
    float s1 = 0, s2 = 0;
    auto step = [&](float x) {
        const float v3 = x - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2 * v1 - s1; s2 = 2 * v2 - s2;
        return kq * v1;
    };
    float y = 0;
    for (int n = 0; n < 200000; n++) y = step(1.0f);
    CHECK(std::fabs(y) < 1e-6f, "band-pass passes DC: %g", y);
    s1 = s2 = 0;
    double zr = 0, zi = 0, xr = 0, xi = 0;
    const int N = 48000;
    for (int n = 0; n < 2 * N; n++) {
        const double ph = 2 * kPiD * f0 * n / fs;
        const float x = (float)std::sin(ph);
        const float yy = step(x);
        if (n >= N) { zr += yy * std::cos(ph); zi -= yy * std::sin(ph); xr += x * std::cos(ph); xi -= x * std::sin(ph); }
    }
    const double gain = std::hypot(zr, zi) / std::hypot(xr, xi), phase = std::atan2(zi, zr) - std::atan2(xi, xr);
    std::printf("band-pass: DC out %.1e, at the centre gain %.6f, phase %.4f deg\n", y, gain, phase * 180 / kPiD);
    CHECK(std::fabs(gain - 1.0) < 1e-3 && std::fabs(phase) < 1e-3, "band-pass at centre: gain %g phase %g", gain, phase);
}

static void test_topologies() {
    static float T[NUM_HTOP][kHCh][kHCh];
    h_topologies(T, 777u);
    bool ok = true;
    for (int t = 0; t < NUM_HTOP; t++)
        for (int i = 0; i < kHCh; i++) {
            double s = 0;
            for (int j = 0; j < kHCh; j++) s += std::fabs(T[t][i][j]);
            if (T[t][i][i] != 0.0f || std::fabs(s - 1.0) > 1e-5) ok = false;
        }
    CHECK(ok, "a topology has a diagonal entry or a row not summing to 1");
    // morphs between neighbours sum to at most 1
    double worst = 0;
    for (int t = 0; t + 1 < NUM_HTOP; t++)
        for (int k = 0; k <= 10; k++)
            for (int i = 0; i < kHCh; i++) {
                double s = 0;
                for (int j = 0; j < kHCh; j++) s += std::fabs(T[t][i][j] + 0.1f * k * (T[t + 1][i][j] - T[t][i][j]));
                worst = std::fmax(worst, s);
            }
    CHECK(worst <= 1.0 + 1e-5, "a morph row sums to %g", worst);
    static float T2[NUM_HTOP][kHCh][kHCh];
    h_topologies(T2, 778u);
    CHECK(std::memcmp(T[HTOP_RANDOM], T2[HTOP_RANDOM], sizeof(T[0])) != 0 && std::memcmp(T[HTOP_ALL], T2[HTOP_ALL], sizeof(T[0])) == 0,
          "seeds: RANDOM should change, ALL not");
    std::printf("topologies: zero diagonals, rows sum to 1, morphs to at most %.6f\n", worst);
}

// The Hilbert pair: q 90 degrees ahead of i; the spiral's shift goes up for
// a positive shift_hz (the engine's formula i cos + q sin).
static void test_hilbert() {
    double worst = 0;
    for (double f : {40.0, 100.0, 300.0, 1000.0, 3000.0, 8000.0, 15000.0}) {
        HHilbert h;
        h.init();
        double ir = 0, ii = 0, qr = 0, qi = 0;
        const int N = 96000;
        for (int n = 0; n < 2 * N; n++) {
            const double ph = 2 * kPiD * f * n / 48000.0;
            float i_, q_;
            h.process((float)std::sin(ph), i_, q_);
            if (n >= N) { ir += i_ * std::cos(ph); ii -= i_ * std::sin(ph); qr += q_ * std::cos(ph); qi -= q_ * std::sin(ph); }
        }
        double d = (std::atan2(qi, qr) - std::atan2(ii, ir)) * 180 / kPiD;
        while (d > 180) d -= 360;
        while (d < -180) d += 360;
        worst = std::fmax(worst, std::fabs(d - 90.0));
    }
    std::printf("Hilbert pair: q - i = +90 deg within %.2f deg from 40 Hz to 15 kHz\n", worst);
    CHECK(worst < 1.0, "Hilbert pair off 90 degrees by %g", worst);
    // shift a 1 kHz sine by +10 Hz: power at 1010 Hz against 990 Hz
    HHilbert h;
    h.init();
    float pr = 1, pi = 0;
    const float dph = 2 * (float)kPiD * 10.0f / 48000.0f, rc = std::cos(dph), rs = std::sin(dph);
    double up_r = 0, up_i = 0, dn_r = 0, dn_i = 0;
    const int N = 48000;
    for (int n = 0; n < 3 * N; n++) {
        float i_, q_;
        h.process((float)std::sin(2 * kPiD * 1000.0 * n / 48000.0), i_, q_);
        const float npr = pr * rc - pi * rs, npi = pr * rs + pi * rc;
        pr = npr; pi = npi;
        if ((n & 1023) == 0) { const float m = 1.5f - 0.5f * (pr * pr + pi * pi); pr *= m; pi *= m; }
        const double y = i_ * pr + q_ * pi;
        if (n >= N) {
            const double a = 2 * kPiD * 1010.0 * n / 48000.0, b = 2 * kPiD * 990.0 * n / 48000.0;
            up_r += y * std::cos(a); up_i += y * std::sin(a);
            dn_r += y * std::cos(b); dn_i += y * std::sin(b);
        }
    }
    const double rej = 20 * std::log10(std::hypot(up_r, up_i) / (std::hypot(dn_r, dn_i) + 1e-12));
    std::printf("spiral: +10 Hz on 1 kHz, 1010 Hz over 990 Hz by %.1f dB\n", rej);
    CHECK(rej > 30.0, "the spiral shifts the wrong way or leaks: %g dB", rej);
}

// Each loop on its key: one channel, LINK 0, from C1 to C7, with and
// without DAMP.
static void test_tuning() {
    double worst[2] = {0, 0};
    for (int dmp = 0; dmp < 2; dmp++) {
        std::printf("tuning (DAMP %.2f), cents:", dmp ? 0.25 : 0.0);
        for (int note = 24; note <= 96; note += 6) {
            const float hz = 440.0f * std::pow(2.0f, (note - 69) / 12.0f);
            static HowlNet n;
            n.init(g_mem);
            // with DAMP the loop low-pass costs gain near the top: more gain there
            HowlParams P = plain(hz, dmp ? 1.3f : 1.06f);
            P.damp = dmp ? 0.25f : 0.0f;
            P.strike[0] = 0.5f;
            P.strikes = 1;
            std::vector<float> x;
            const int settle = (int)(2.0f * kControlRate), meas = (int)(2.0f * kControlRate);
            for (int b = 0; b < settle + meas; b++) {
                float l[kBlock], r[kBlock];
                n.render(P, nullptr, l, r);
                if (b >= settle) for (int i = 0; i < kBlock; i++) x.push_back(l[i]);
            }
            const double f = zc_freq(x), c = 1200 * std::log2(f / hz);
            std::printf(" %d:%+.2f", note, c);
            worst[dmp] = std::fmax(worst[dmp], std::fabs(c));
        }
        std::printf("\n");
    }
    CHECK(worst[0] < 3.0 && worst[1] < 3.0, "a loop is off its key: %.2f / %.2f cents", worst[0], worst[1]);
}

// Random settings, long runs: the output within [-1, 1], everything
// finite, the lines below 11 (the bound in howl_net.h), no NaN fixes.
static void test_bounds() {
    double omax = 0, bmax = 0;
    bool fin = true;
    uint32_t fixes = 0;
    static float T[NUM_HTOP][kHCh][kHCh];
    for (int trial = 0; trial < 24; trial++) {
        static HowlNet n;
        n.init(g_mem);
        HowlParams P;
        std::memset(&P, 0, sizeof(P));
        h_topologies(T, 1000u + trial);
        const int t = trial % NUM_HTOP;
        const float link = 1.5f * urand();
        for (int i = 0; i < kHCh; i++) {
            P.hz[i] = 20.0f * std::pow(200.0f, urand());
            P.g[i] = (urand() * 4.0f - 2.0f);
            P.kick[i] = urand();
            for (int j = 0; j < kHCh; j++) P.M[i][j] = link * T[t][i][j];
        }
        P.skew = urand(); P.glide = 0.005f + urand(); P.q = 0.7f + 19.3f * urand(); P.damp = urand();
        P.drive = 1.0f + 9.0f * urand(); P.sat = trial % NUM_HSAT; P.shift_hz = trial % 3 ? (urand() - 0.5f) * 400.0f : 0.0f;
        P.warp = urand(); P.noise = urand(); P.input = 2.0f * urand(); P.thru = trial & 1; P.breathe = urand();
        P.breathe_fast = trial & 2; P.width = urand(); P.cut_hz = 20.0f * std::pow(1000.0f, urand()); P.level = 4.0f * urand();
        for (int b = 0; b < (int)(3.0f * kControlRate); b++) {
            if (b % 600 == 0) { for (int i = 0; i < kHCh; i++) P.strike[i] = urand(); P.strikes++; }
            if (b % 300 == 0) for (int i = 0; i < kHCh; i++) P.hz[i] = 20.0f * std::pow(200.0f, urand());  // retune under way
            float in[kBlock], l[kBlock], r[kBlock];
            for (int i = 0; i < kBlock; i++) in[i] = 2.0f * (urand() - 0.5f) * 2.0f;  // L + R, each in [-1, 1]
            n.render(P, in, l, r);
            for (int i = 0; i < kBlock; i++) {
                if (!std::isfinite(l[i]) || !std::isfinite(r[i])) fin = false;
                omax = std::fmax(omax, std::fmax(std::fabs(l[i]), std::fabs(r[i])));
            }
        }
        for (int k = 0; k < kHCh * kHLen; k++) bmax = std::fmax(bmax, std::fabs(g_mem[k]));
        fixes += n.nan_fixes;
    }
    std::printf("bounds: 24 random settings x 3 s: output peak %.4f (bound 1), line peak %.3f (bound 11), NaN fixes %u\n", omax, bmax, fixes);
    CHECK(fin && omax <= 1.0, "output out of bounds: %g", omax);
    CHECK(bmax < 11.0, "a line exceeds its bound: %g", bmax);
    CHECK(fixes == 0, "the finite check had to clear %u states", fixes);
}

static double block_rms_db(const float *l, const float *r) {
    double s = 0;
    for (int i = 0; i < kBlock; i++) s += 0.5 * (l[i] * l[i] + r[i] * r[i]);
    return 10 * std::log10(s / kBlock + 1e-20);
}

// No DC, no latch: a diode network driven hard, and a constant input,
// leave no DC at the output (the mean over the last 6 s; a one-pole blocker
// on a signal within 0.5 bounds it by 2 x 0.5 x 0.016 s / 6 s = 2.7e-3) and
// the network keeps oscillating (no saturator latched at a rail).
static void test_no_dc() {
    static float T[NUM_HTOP][kHCh][kHCh];
    h_topologies(T, 42u);
    for (int mode = 0; mode < 2; mode++) {
        static HowlNet n;
        n.init(g_mem);
        HowlParams P = plain(110.0f, 1.3f);
        for (int i = 0; i < kHCh; i++) {
            P.hz[i] = 110.0f * (1 + i);
            P.g[i] = 1.3f;
            for (int j = 0; j < kHCh; j++) P.M[i][j] = 0.7f * T[HTOP_RANDOM][i][j];
        }
        P.sat = HSAT_DIODE;
        P.drive = 10.0f;
        if (mode) { P.input = 1.0f; P.thru = true; }
        double sl = 0, sr = 0;
        long cnt = 0;
        float in[kBlock];
        for (int i = 0; i < kBlock; i++) in[i] = 1.0f;  // a constant on the input
        double s2 = 0;
        for (int b = 0; b < (int)(10.0f * kControlRate); b++) {
            float l[kBlock], r[kBlock];
            n.render(P, mode ? in : nullptr, l, r);
            if (b >= (int)(4.0f * kControlRate))
                for (int i = 0; i < kBlock; i++) { sl += l[i]; sr += r[i]; s2 += l[i] * l[i]; cnt++; }
        }
        const double ml = sl / cnt, mr = sr / cnt, rms = 10 * std::log10(s2 / cnt);
        std::printf("no DC (%s): output mean L %.2e, R %.2e; rms %.1f dB\n", mode ? "constant input 1, thru" : "diode, drive 10", ml, mr, rms);
        CHECK(std::fabs(ml) < 5e-3 && std::fabs(mr) < 5e-3, "DC at the output: %g %g", ml, mr);
        CHECK(rms > -30.0, "the network latched: rms %g dB", rms);
    }
}

// No dead state: the noise floor starts every saturator type; a NaN and an
// infinity injected are cleared and the howl comes back.
static void test_no_dead() {
    for (int s = 0; s < NUM_HSAT; s++) {
        static HowlNet n;
        n.init(g_mem);
        HowlParams P = plain(220.0f, 1.1f);
        for (int i = 0; i < kHCh; i++) P.g[i] = 1.1f;
        P.sat = s;
        double t_on = -1;
        for (int b = 0; b < (int)(4.0f * kControlRate) && t_on < 0; b++) {
            float l[kBlock], r[kBlock];
            n.render(P, nullptr, l, r);
            if (block_rms_db(l, r) > -30.0) t_on = b / kControlRate;
        }
        std::printf("no dead state: %s starts from the -80 dB floor in %.2f s\n", kHSatNames[s], t_on);
        CHECK(t_on >= 0 && t_on < 3.0, "%s did not start from the noise floor", kHSatNames[s]);
    }
    static HowlNet n;
    n.init(g_mem);
    HowlParams P = plain(220.0f, 1.1f);
    for (int i = 0; i < kHCh; i++) P.g[i] = 1.1f;
    float l[kBlock], r[kBlock];
    for (int b = 0; b < (int)(3.0f * kControlRate); b++) n.render(P, nullptr, l, r);
    n.ic1[3] = std::nanf("");
    n.f[2] = INFINITY;
    g_mem[5 * kHLen + 100] = std::nanf("");
    bool fin = true;
    double last = -200;
    for (int b = 0; b < (int)(2.0f * kControlRate); b++) {
        n.render(P, nullptr, l, r);
        for (int i = 0; i < kBlock; i++) if (!std::isfinite(l[i]) || !std::isfinite(r[i])) fin = false;
        last = block_rms_db(l, r);
    }
    std::printf("no dead state: NaN and infinity injected: %u clears, output finite %d, level after 2 s %.1f dB\n", n.nan_fixes, fin, last);
    CHECK(n.nan_fixes > 0 && fin && last > -30.0, "no recovery from a NaN: fixes %u, finite %d, level %g", n.nan_fixes, fin, last);
}

static HowlCtl g_c;
static HowlNet g_n;

static void run(HowlCtl &c, HowlNet &n, int blocks, double *peak = nullptr, std::vector<double> *rms = nullptr) {
    for (int b = 0; b < blocks; b++) {
        c.tick();
        float l[kBlock], r[kBlock];
        n.render(hbus().P, nullptr, l, r);
        if (peak) for (int i = 0; i < kBlock; i++) *peak = std::fmax(*peak, std::fmax(std::fabs(l[i]), std::fabs(r[i])));
        if (rms) rms->push_back(block_rms_db(l, r));
    }
}

// CHOKE silences, releasing it brings the howl back; full breathing never
// stays choked; the same events give the same samples.
static void test_live() {
    HowlCtl &c = g_c;
    HowlNet &n = g_n;
    c.init(); c.apply_preset(2); n.init(g_mem);  // ring of fire: drones by itself
    std::vector<double> lv;
    run(c, n, (int)(3 * kControlRate), nullptr, &lv);
    const double before = lv.back();
    c.midi(0x99, 36, 127);  // bottom pad 1 = CHOKE
    lv.clear();
    run(c, n, (int)(2 * kControlRate), nullptr, &lv);
    const double choked = lv.back();
    c.midi(0x99, 36, 0);
    lv.clear();
    run(c, n, (int)(8 * kControlRate), nullptr, &lv);
    const double after = lv.back();
    std::printf("CHOKE: %.1f dB, held %.1f dB, 8 s after release %.1f dB\n", before, choked, after);
    CHECK(choked < before - 20 && after > before - 10, "CHOKE: %g -> %g -> %g", before, choked, after);
    // breathing at full: the level comes back above -30 dB in every 6 s of a minute
    c.init(); c.apply_preset(4); n.init(g_mem);
    c.fader[HF_BREATHE] = 127;
    lv.clear();
    run(c, n, (int)(60 * kControlRate), nullptr, &lv);
    std::vector<double> win;  // the level in 100 ms windows (300 blocks)
    for (size_t b = 0; b + 300 <= lv.size(); b += 300) {
        double s = 0;
        for (size_t k = b; k < b + 300; k++) s += std::pow(10.0, lv[k] / 10);
        win.push_back(10 * std::log10(s / 300));
    }
    double worst_gap = 0, last_up = 0;
    int cycles = 0;
    bool up = false;
    for (size_t b = 0; b < win.size(); b++) {
        const bool now = win[b] > -30.0;
        if (now) { worst_gap = std::fmax(worst_gap, (b - last_up) * 0.1); last_up = b; }
        if (now && !up) cycles++;
        up = now;
    }
    std::printf("breathing at full: %d swells in 60 s, longest quiet %.2f s\n", cycles, worst_gap);
    CHECK(worst_gap < 6.0 && cycles >= 5, "breathing stuck: %d swells, quiet %g s", cycles, worst_gap);
    // determinism
    std::vector<double> a, b2;
    for (int k = 0; k < 2; k++) {
        c.init(); c.apply_preset(6); n.init(g_mem);
        c.midi(0x90, 50, 90);
        run(c, n, (int)(3 * kControlRate), nullptr, k ? &b2 : &a);
    }
    CHECK(a == b2, "two identical runs differ");
}

// Every preset sounds: a key at velocity 0.8 reaches -20 dBFS within 2 s,
// a soft key (0.3) -26 dBFS.
// FLIP (2026-12-05): an inverted loop (g < 0) of delay fs/h resonates at
// the odd multiples of h/2, where a band-pass left on h passes at most
// 1/sqrt(1 + 2.25 Q^2): every preset fell silent (rms 0.035-0.228 down to
// 0.0003 or less). The flipped band-pass now sits on h/2 and the delay is
// a period of h there (half a period of h/2): the same |g| howls an
// octave down. One loop, DAMP 0 and 0.25, the gains that howl unflipped
// (test_tuning): on h/2 within 3 cents, and hollow: the odd harmonics of
// h/2 only (the even ones, multiples of h, are the comb's zeros).
static double dft_pow(const std::vector<float> &x, double f) {
    double re = 0, im = 0;
    const size_t n = x.size();
    for (size_t i = 0; i < n; i++) {
        const double w = 0.5 - 0.5 * std::cos(2 * kPiD * i / (n - 1));
        re += w * x[i] * std::cos(2 * kPiD * f * i / 48000.0);
        im -= w * x[i] * std::sin(2 * kPiD * f * i / 48000.0);
    }
    return re * re + im * im;
}

static void test_flip_tuning() {
    double worst[2] = {0, 0}, even = 0;
    for (int dmp = 0; dmp < 2; dmp++) {
        std::printf("FLIP tuning, an octave down (DAMP %.2f), cents:", dmp ? 0.25 : 0.0);
        for (int note = 36; note <= 96; note += 6) {
            const float hz = 440.0f * std::pow(2.0f, (note - 69) / 12.0f);
            static HowlNet n;
            n.init(g_mem);
            HowlParams P = plain(hz, dmp ? -1.3f : -1.06f);  // test_tuning's gains, inverted
            P.damp = dmp ? 0.25f : 0.0f;
            P.strike[0] = 0.5f;
            P.strikes = 1;
            std::vector<float> x;
            const int settle = (int)(2.0f * kControlRate), meas = (int)(2.0f * kControlRate);
            for (int b = 0; b < settle + meas; b++) {
                float l[kBlock], r[kBlock];
                n.render(P, nullptr, l, r);
                if (b >= settle) for (int i = 0; i < kBlock; i++) x.push_back(l[i]);
            }
            const double f = zc_freq(x), c = 1200 * std::log2(f / (0.5 * hz));
            std::printf(" %d:%+.2f", note, c);
            worst[dmp] = std::fmax(worst[dmp], std::fabs(c));
            if (note <= 72) {  // hollow: the 2nd harmonic of h/2 (= h) against the 3rd
                x.resize(48000);
                even = std::fmax(even, dft_pow(x, hz) / dft_pow(x, 1.5 * hz));
            }
        }
        std::printf("\n");
    }
    std::printf("FLIP: the even harmonics of h/2 at most %.1f dB under the 3rd (notes 36-72)\n", 10 * std::log10(even));
    CHECK(worst[0] < 3.0 && worst[1] < 3.0, "a flipped loop is off h/2: %.2f / %.2f cents", worst[0], worst[1]);
    CHECK(even < 0.01, "a flipped loop is not hollow: the 2nd harmonic %.1f dB under the 3rd", 10 * std::log10(even));
}

// Every preset with a key held (C3; FEEDBACK at least 100, so struck room
// howls too): FLIP (button 3) on at 3 s, off at 7 s. Flipped (5-7 s: the
// coupled presets take a second or two to settle), the output keeps its
// level (rms between half and twice the unflipped one), every channel that
// sings (at least a quarter of the loudest channel's band-pass level) sits
// on its pitch / 2 within 10 % (h/2 against anything else the network could
// sing, h or a fifth, at least 33 % away; WARP and the coupled presets pull
// by up to about 5 %; the channels' band-pass states read once per block,
// zero crossings), and switching either way does not click (the measure at
// floor 0.002: a howl is too smooth for the tests' 0.01 to see anything).
static void test_flip_presets() {
    double rmin = 1e9, rmax = 0, fworst = 0, cworst = 0;
    int fp = -1, fc = -1;
    for (int p = 0; p < kNumHPresets; p++) {
        static HowlCtl c;
        static HowlNet n;
        c.init();
        c.apply_preset(p);
        n.init(g_mem);
        if (c.fader[HF_FEEDBACK] < 100) c.fader[HF_FEEDBACK] = 100;
        c.midi(0x90, 48, 100);
        std::vector<float> L, R, ch[kHCh];
        float hz[kHCh];
        for (long b = 0; b < (long)(7.5f * kControlRate); b++) {
            if (b == (long)(3 * kControlRate)) c.midi(0xB0, 13, 127);
            if (b == (long)(7 * kControlRate)) c.midi(0xB0, 13, 0);
            c.tick();
            float l[kBlock], r[kBlock];
            n.render(hbus().P, nullptr, l, r);
            for (int i = 0; i < kHCh; i++) ch[i].push_back(n.ic1[i]);
            for (int i = 0; i < kBlock; i++) { L.push_back(l[i]); R.push_back(r[i]); }
            if (b == 100) for (int i = 0; i < kHCh; i++) hz[i] = hbus().P.hz[i];
        }
        auto orms = [&](double t0, double t1) {
            double s = 0;
            for (size_t i = (size_t)(t0 * 48000); i < (size_t)(t1 * 48000); i++) s += 0.5 * ((double)L[i] * L[i] + (double)R[i] * R[i]);
            return std::sqrt(s / ((t1 - t0) * 48000));
        };
        const double ratio = orms(5.0, 7.0) / orms(1.0, 3.0);
        rmin = std::fmin(rmin, ratio);
        rmax = std::fmax(rmax, ratio);
        double crms[kHCh], cf[kHCh], top = 0;
        for (int i = 0; i < kHCh; i++) {
            const size_t a = (size_t)(5.0 * kControlRate), e = (size_t)(7.0 * kControlRate);
            double s = 0;
            int z = 0;
            for (size_t k = a; k < e; k++) {
                s += (double)ch[i][k] * ch[i][k];
                if (k > a && (ch[i][k] >= 0) != (ch[i][k - 1] >= 0)) z++;
            }
            crms[i] = std::sqrt(s / (double)(e - a));
            cf[i] = z / (2.0 * 2.0);
            top = std::fmax(top, crms[i]);
        }
        for (int i = 0; i < kHCh; i++) {
            if (crms[i] < 0.25 * top) continue;
            const double err = std::fabs(cf[i] / (0.5 * hz[i]) - 1.0);
            if (err > fworst) { fworst = err; fp = p; fc = i; }
        }
        for (double t : {3.0, 7.0}) {
            const size_t a = (size_t)((t - 0.01) * 48000), e = (size_t)((t + 0.3) * 48000);
            cworst = std::fmax(cworst, std::fmax(click_ratio(L.data(), L.size(), a, e, 0.002f), click_ratio(R.data(), R.size(), a, e, 0.002f)));
        }
    }
    std::printf("FLIP, every preset: output rms flipped / unflipped %.2f-%.2f; singing channels within %.1f %% of pitch / 2 "
                "(worst: preset %d channel %d); click measure at the switches %.1f\n",
                rmin, rmax, 100 * fworst, fp + 1, fc, cworst);
    CHECK(rmin > 0.5 && rmax < 2.0, "FLIP changed the level: rms ratio %.2f-%.2f", rmin, rmax);
    CHECK(fworst < 0.10, "a flipped channel is off its pitch / 2 by %.1f %% (preset %d channel %d)", 100 * fworst, fp + 1, fc);
    CHECK(cworst < 4.0, "FLIP clicks: %.1f", cworst);
}

static void test_presets() {
    for (float vel : {0.8f, 0.3f}) {
        std::printf("presets, one key (C3) at velocity %.1f, peak in the first 2 s:\n", vel);
        for (int p = 0; p < kNumHPresets; p++) {
            g_c.init(); g_c.apply_preset(p); g_n.init(g_mem);
            g_c.midi(0x90, 48, (uint8_t)(vel * 127));
            double pk = 0;
            run(g_c, g_n, (int)(2 * kControlRate), &pk);
            std::printf("  preset %d %-18s %.3f (%.1f dBFS)\n", p + 1, kHPresets[p].name, pk, 20 * std::log10(pk + 1e-12));
            const double need = vel > 0.5f ? 0.1 : 0.05;
            CHECK(pk > need, "preset %d (%s) at velocity %.1f peaks at %g", p + 1, kHPresets[p].name, vel, pk);
        }
    }
}

// Undo clears every line, one per block, silent meanwhile.
static void test_reset() {
    g_c.init(); g_c.apply_preset(2); g_n.init(g_mem);
    run(g_c, g_n, (int)(2 * kControlRate));
    g_c.midi(0xBF, 77, 127);  // Undo
    bool silent = true;
    for (int b = 0; b < kHCh; b++) {
        g_c.tick();
        float l[kBlock], r[kBlock];
        g_n.render(hbus().P, nullptr, l, r);
        for (int i = 0; i < kBlock; i++) if (l[i] != 0.0f || r[i] != 0.0f) silent = false;
    }
    bool clear = true;
    for (int k = 0; k < kHCh * kHLen; k++) if (g_mem[k] != 0.0f) clear = false;
    CHECK(silent && clear && g_c.preset == 0, "Undo: silent %d, lines clear %d, preset %d", silent, clear, g_c.preset);
    std::printf("Undo: every line cleared in %d blocks, silent meanwhile, back to preset 1\n", kHCh);
}

static void cc(HowlCtl &c, uint8_t ch, uint8_t num, uint8_t v) { c.midi((uint8_t)(0xB0 | ch), num, v); c.tick(); }

static void test_ctl() {
    HowlCtl &c = g_c;
    c.init();
    const HowlParams &P = hbus().P;
    CHECK(c.preset == 0 && c.note[0] == 48 && c.note[1] == 60 && c.note[2] == 67, "power-on notes");
    CHECK(std::fabs(P.hz[0] - 130.8128f) < 0.05f && std::fabs(P.hz[2] - 261.6256f) < 0.1f, "power-on tuning %g %g", P.hz[0], P.hz[2]);
    // gestures
    c.midi(0x90, 50, 100); c.tick();
    CHECK(c.note[0] == 50 && c.note[1] == 62 && c.note[2] == 69, "one key");
    const uint32_t s0 = P.strikes;
    c.midi(0x90, 55, 100); c.tick();
    CHECK(c.note[0] == 50 && c.note[1] == 55 && c.note[2] == 62, "two keys");
    CHECK(P.strikes == s0 + 1 && P.strike[2] > 0.0f && P.strike[3] > 0.0f && P.strike[0] == 0.0f, "the second key strikes its channels");
    c.midi(0x90, 59, 100); c.midi(0x90, 62, 100); c.midi(0x90, 65, 100); c.tick();
    CHECK(c.note[0] == 59 && c.note[1] == 62 && c.note[2] == 65, "five keys: the last three");
    for (int k : {50, 55, 59, 62, 65}) c.midi(0x80, (uint8_t)k, 0);
    c.tick();
    CHECK(c.note[0] == 59, "notes latched after release");
    c.midi(0x90, 45, 100); c.midi(0x90, 52, 100); c.midi(0x90, 57, 100); c.tick();
    CHECK(c.note[0] == 45 && c.note[1] == 52 && c.note[2] == 57, "three keys: a new gesture");
    for (int k : {45, 52, 57}) c.midi(0x80, (uint8_t)k, 0);
    c.tick();
    // spread: channel 1 on note 0 + SPREAD
    c.knob[HPAGE_SOUND][HK_SPREAD] = 127; c.tick();
    CHECK(std::fabs(P.hz[1] / P.hz[0] - std::pow(2.0f, 12.07f / 12.0f)) < 1e-3f, "SPREAD at the top: an octave (and 7 cents)");
    // pages by pot mode
    cc(c, 0, 41, 30); CHECK(c.page == HPAGE_NET, "CC 41 -> NET");
    cc(c, 0, 51, 30); CHECK(c.page == HPAGE_FX, "CC 51 -> FX");
    cc(c, 0, 21, 30); CHECK(c.page == HPAGE_SOUND, "CC 21 -> SOUND");
    // buttons
    const bool fl0 = c.flip;
    cc(c, 0, 13, 127); CHECK(c.flip != fl0, "button 3 FLIP");
    cc(c, 0, 13, 0);
    const uint32_t seed0 = c.seed;
    cc(c, 0, 12, 127); CHECK(c.seed != seed0, "button 2 NEW SEED");
    const int w0 = c.lfo_wave; cc(c, 0, 11, 127); CHECK(c.lfo_wave == (w0 + 1) % 5 && c.flip == fl0, "button 1 MOTION WAVE");
    const bool d0 = c.delay_on; cc(c, 0, 14, 127); CHECK(c.delay_on != d0 && bus().delay_on == c.delay_on, "button 4 DELAY");
    const bool dr0 = c.drone; cc(c, 0, 15, 127); CHECK(c.drone != dr0, "button 5 DRONE");
    const bool b0 = c.bfast; cc(c, 0, 16, 127); CHECK(c.bfast != b0 && P.breathe_fast == c.bfast, "button 6 BREATHE FAST");
    const int sa0 = c.sat; cc(c, 0, 17, 127); CHECK(c.sat == (sa0 + 1) % NUM_HSAT && P.sat == c.sat, "button 7 SATURATOR");
    const bool t0 = c.thru; cc(c, 0, 18, 127); CHECK(c.thru != t0 && P.thru == c.thru, "button 8 THRU");
    cc(c, 0, 19, 127); CHECK(c.preset == 1, "button 9 next preset");
    // FLIP inverts every gain and the coupling
    c.apply_preset(0); c.drone = true; c.flip = true;
    run(c, g_n, 200);
    bool neg = true;
    for (int i = 0; i < kHCh; i++) if (P.g[i] > 0.0f) neg = false;
    CHECK(neg, "FLIP: gains not inverted");
    c.flip = false;
    // the input level stays across presets
    cc(c, 0, 78, 0); cc(c, 0, 78, 100);  // fader 8 (INPUT), from the bottom (pickup)
    c.apply_preset(3); c.tick();
    CHECK(c.fader[HF_INPUT] == 100 && P.input > 1.0f, "INPUT changed by a preset");
    // the PATCH pad rows are not presets
    c.apply_preset(2);
    c.midi(0x9D, patch_pad_note(4), 100); c.midi(0x9E, patch_pad_note(5), 100); c.tick();
    CHECK(c.preset == 2, "a ch 14/15 note changed the preset");
    // top pads: presets; transport
    c.midi(0x99, 49, 100); c.tick(); CHECK(c.preset == 5, "top pad 6 is not preset 6");  // note 49 = top row, pad 6
    cc(c, 15, 103, 127); CHECK(c.octave == kHPresets[5].octave + 1, "track > octave");
    const uint32_t sd = c.seed; cc(c, 15, 74, 127); CHECK(c.seed != sd, "Capture: dice");
    cc(c, 15, 75, 127); CHECK(c.freeze, "Quantise: freeze");
    cc(c, 15, 115, 127); CHECK(c.hold, "Play: HOLD");
    c.drone = true;
    cc(c, 15, 116, 127); CHECK(!c.hold && !c.drone, "Stop: silence");
    const uint32_t rs = P.reset; cc(c, 15, 77, 127); CHECK(P.reset == rs + 1 && c.preset == 0, "Undo: hard reset");
    // the pedal keeps keys
    c.drone = false;
    cc(c, 0, 64, 127);
    c.midi(0x90, 60, 100); c.midi(0x80, 60, 0); c.tick();
    CHECK(c.any_held(), "pedal");
    cc(c, 0, 64, 0);
    CHECK(!c.any_held(), "pedal released");
    std::printf("controller: gestures, strikes, pages, buttons 1-9, FLIP, INPUT, PATCH rows, pads, transport, pedal\n");
}

// The panel (2026-12-18, the common ground: the played controls on the
// faders, the envelope on SOUND knobs 1-4). Each value has exactly one
// control; each control moves its value (an explicit table here, not the
// header's) and nothing else; pickup follows the value: a control's position
// anchors the value it moves after a preset and after DICE.
static uint8_t *h_stored(HowlCtl &c, int g, int i) { return g < 3 ? &c.knob[g][i] : &c.fader[i]; }
static void test_panel() {
    static HowlCtl c;
    int seen[NUM_HV] = {0};
    for (int g = 0; g < NUM_HPAGES; g++)
        for (int k = 0; k < 8; k++) seen[kHPanelKnob[g][k]]++;
    for (int f = 0; f < NUM_HF; f++) seen[kHPanelFader[f]]++;
    int bad = 0;
    for (int id = 0; id < NUM_HV; id++) bad += seen[id] != 1;
    CHECK(bad == 0, "panel: %d values without exactly one control", bad);
    // CC -> the stored value it must move (group 0-2 knob pages, 3 faders)
    struct Lands { uint8_t cc; int g, i; };
    static const Lands L[] = {
        {71, HPAGE_SOUND, HK_RATE}, {72, HPAGE_SOUND, HK_MOTION}, {73, HPAGE_SOUND, HK_CUT}, {74, HPAGE_SOUND, HK_RES},
        {75, 3, HF_FEEDBACK}, {76, 3, HF_BREATHE}, {77, 3, HF_DRIVE}, {78, 3, HF_INPUT}, {79, 3, HF_VOL},
        {21, 3, HF_A}, {22, 3, HF_D}, {23, 3, HF_S}, {24, 3, HF_R},
        {25, HPAGE_SOUND, HK_MATRIX}, {26, HPAGE_SOUND, HK_SPREAD}, {27, HPAGE_SOUND, HK_SPIRAL}, {28, HPAGE_SOUND, HK_WIDTH},
        {41, HPAGE_NET, 0}, {42, HPAGE_NET, 1}, {43, HPAGE_NET, 2}, {44, HPAGE_NET, 3},
        {45, HPAGE_NET, 4}, {46, HPAGE_NET, 5}, {47, HPAGE_NET, 6}, {48, HPAGE_NET, 7},
        {51, HPAGE_FX, 0}, {52, HPAGE_FX, 1}, {53, HPAGE_FX, 2}, {54, HPAGE_FX, 3},
        {55, HPAGE_FX, 4}, {56, HPAGE_FX, 5}, {57, HPAGE_FX, 6}, {58, HPAGE_FX, 7}};
    int wrong = 0;
    for (const Lands &l : L) {
        c.init();
        cc(c, 0, l.cc, 0);  // selects the page; a control not yet picked anchors here
        uint8_t before[NUM_HPAGES * 8 + NUM_HF];
        std::memcpy(before, c.knob, sizeof c.knob);
        std::memcpy(before + sizeof c.knob, c.fader, sizeof c.fader);
        for (uint8_t v : {(uint8_t)127, (uint8_t)5}) {
            cc(c, 0, l.cc, v);  // 127: caught up from any anchor; 5: followed
            const uint8_t got = *h_stored(c, l.g, l.i);
            uint8_t now[sizeof before];  // every value, the target set back to its old one
            std::memcpy(now, c.knob, sizeof c.knob);
            std::memcpy(now + sizeof c.knob, c.fader, sizeof c.fader);
            const size_t at = l.g < 3 ? (size_t)(l.g * 8 + l.i) : sizeof c.knob + (size_t)l.i;
            now[at] = before[at];
            if (got != v || std::memcmp(now, before, sizeof now) != 0) {
                wrong++;
                std::printf("  CC %d at %d: target %d, other values %s\n", l.cc, v, got,
                            std::memcmp(now, before, sizeof now) ? "moved" : "kept");
            }
        }
    }
    CHECK(wrong == 0, "panel: %d CC moves landed wrong", wrong);
    // pickup per value. (a) A fader resting on a preset's value is picked at
    // once: fader 3 (cutoff) and SOUND knob 1 (attack) set to preset 3's,
    // then preset 3, then each moved 20 steps: the values follow at once.
    const HowlPreset &p = kHPresets[2];
    c.init();
    cc(c, 0, 73, p.knob[HPAGE_SOUND][HK_CUT]);
    cc(c, 0, 21, p.fader[HF_A]);
    c.apply_preset(2); c.tick();
    cc(c, 0, 73, (uint8_t)(p.knob[HPAGE_SOUND][HK_CUT] + 20));
    cc(c, 0, 21, (uint8_t)(p.fader[HF_A] + 20));
    CHECK(c.knob[HPAGE_SOUND][HK_CUT] == p.knob[HPAGE_SOUND][HK_CUT] + 20, "pickup: fader 3 on the preset's cutoff did not follow (%d)", c.knob[HPAGE_SOUND][HK_CUT]);
    CHECK(c.fader[HF_A] == p.fader[HF_A] + 20, "pickup: SOUND knob 1 on the preset's attack did not follow (%d)", c.fader[HF_A]);
    // (b) away from it, a step does not jump: fader 4 (resonance) and SOUND
    // knob 4 (release) at 10, preset 3, one step up
    c.init();
    cc(c, 0, 74, 10); cc(c, 0, 24, 10);
    c.apply_preset(2); c.tick();
    cc(c, 0, 74, 11); cc(c, 0, 24, 11);
    CHECK(std::abs(c.knob[HPAGE_SOUND][HK_RES] - p.knob[HPAGE_SOUND][HK_RES]) <= 2, "pickup: fader 4 jumped to %d (preset %d)", c.knob[HPAGE_SOUND][HK_RES], p.knob[HPAGE_SOUND][HK_RES]);
    CHECK(std::abs(c.fader[HF_R] - p.fader[HF_R]) <= 2, "pickup: SOUND knob 4 jumped to %d (preset %d)", c.fader[HF_R], p.fader[HF_R]);
    // (c) DICE sets RESONANCE (fader 4: 30..100): a fader following at 10
    // must pick it up again, not jump back
    c.init();
    cc(c, 0, 74, 10);
    c.midi(0xBF, 74, 127); c.tick();
    const uint8_t rd = c.knob[HPAGE_SOUND][HK_RES];
    cc(c, 0, 74, 11);
    CHECK(rd >= 30 && std::abs(c.knob[HPAGE_SOUND][HK_RES] - rd) <= 2, "pickup: after DICE fader 4 jumped to %d (dice %d)", c.knob[HPAGE_SOUND][HK_RES], rd);
    std::printf("panel: %d values, one control each; %zu controls land on their values; pickup per value after a preset and DICE\n",
                (int)NUM_HV, sizeof L / sizeof L[0]);
}

// Clicks (2026-12-05, Nuno: "they are very click"): a key's strike and a
// preset change while the network sings must not step the output. With the
// code before the fixes these scenes measured (tests/click_metric.h) 192
// (a strike jumped the band-pass state) and 689 (a preset jumped the level,
// Q, drive and saturator); now the strike is spread over a quarter
// period into the low-pass state, the output's level, width, drive, Q and
// cutoff are smoothed and ramped, and a saturator switch dips the output.
static double howl_click_scene(int preset, int change) {
    static HowlCtl c;
    static HowlNet n;
    c.init();
    c.apply_preset(preset);
    n.init(g_mem);
    std::vector<float> X;
    const long blocks = (long)(3.0f * kControlRate), at = (long)(2.0f * kControlRate);
    for (long b = 0; b < blocks; b++) {
        if (b == 30) c.midi(0x90, 48, 100);
        if (change < 0 && b == at) c.midi(0x90, 55, 100);  // a second key: its strike
        if (change >= 0 && b == at) c.apply_preset(change);
        c.tick();
        float l[kBlock], r[kBlock];
        n.render(hbus().P, nullptr, l, r);
        for (int i = 0; i < kBlock; i++) X.push_back(l[i]);
    }
    return click_ratio(X.data(), X.size(), (size_t)(at - 30) * kBlock, (size_t)(at + 300) * kBlock);
}

static void test_clicks() {
    double strike = 0.0, change = 0.0;
    for (int p = 0; p < kNumHPresets; p++) {
        strike = std::fmax(strike, howl_click_scene(p, -1));
        change = std::fmax(change, howl_click_scene(p, (p + 1) % kNumHPresets));
    }
    std::printf("clicks: worst over the presets: a key's strike %.1f, a preset change while sounding %.1f (click measure)\n", strike, change);
    CHECK(strike < 4.0 && change < 4.0, "a click: strike %.1f, preset change %.1f", strike, change);
}

// The controller recomputes its slow values (everything the knobs, faders,
// pads and settings decide) only when one of them changed; the frozen copy
// (tests/howl_ctl_ref.h) recomputed them every tick. Each controller runs
// on its own copy of the buses; after every tick of a random performance
// (knobs on every page, faders, buttons, keys, pads with pressure, wheels,
// transport, presets) the bytes must be equal.
static void test_ctl_equivalence() {
    static HowlCtl cur;
    static HowlCtlRef ref;
    static HowlBus zb, bref, bcur;
    static Bus zf, fref, fcur;
    std::memset(&zb, 0, sizeof zb);
    std::memset(&zf, 0, sizeof zf);
    hbus() = zb; bus() = zf; ref.init(); bref = hbus(); fref = bus();
    hbus() = zb; bus() = zf; cur.init(); bcur = hbus(); fcur = bus();
    uint32_t r = 0x2468ACE1u;
    auto rnd = [&](uint32_t n) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; return r % n; };
    long diffs = 0, first = -1;
    const long ticks = 120000;
    for (long t = 0; t < ticks; t++) {
        const uint32_t roll = rnd(100);
        uint8_t m[3] = {0, 0, 0};
        bool msg = true;
        if (roll < 12) { static const uint8_t base[4] = {21, 41, 51, 21}; m[0] = 0xB0; m[1] = (uint8_t)(base[rnd(4)] + rnd(8)); m[2] = (uint8_t)rnd(128); }
        else if (roll < 16) { m[0] = 0xB0; m[1] = (uint8_t)(71 + rnd(9)); m[2] = (uint8_t)rnd(128); }
        else if (roll < 18) { m[0] = 0xB0; m[1] = (uint8_t)(11 + rnd(9)); m[2] = (uint8_t)(rnd(2) * 127); }
        else if (roll < 22) { m[0] = (uint8_t)(rnd(2) ? 0x90 : 0x80); m[1] = (uint8_t)(36 + rnd(48)); m[2] = (uint8_t)(m[0] == 0x90 ? 1 + rnd(127) : 0); }
        else if (roll < 25) { m[0] = (uint8_t)(rnd(3) ? 0x99 : 0x89); m[1] = (uint8_t)(36 + rnd(16)); m[2] = (uint8_t)(m[0] == 0x99 ? 1 + rnd(127) : 0); }
        else if (roll < 27) { m[0] = 0xA9; m[1] = (uint8_t)(36 + rnd(8)); m[2] = (uint8_t)rnd(128); }
        else if (roll < 28) { m[0] = 0xB0; m[1] = 1; m[2] = (uint8_t)rnd(128); }
        else if (roll < 29) { m[0] = 0xE0; m[1] = (uint8_t)rnd(128); m[2] = (uint8_t)rnd(128); }
        else if (roll < 30) { static const uint8_t tp[10] = {102, 103, 115, 116, 117, 118, 74, 75, 76, 77}; m[0] = 0xBF; m[1] = tp[rnd(10)]; m[2] = (uint8_t)(rnd(2) * 127); }
        else msg = false;
        if (msg) { ref.midi(m[0], m[1], m[2]); cur.midi(m[0], m[1], m[2]); }
        if (rnd(4000) == 0) { const int p = (int)rnd(kNumHPresets); ref.apply_preset(p); cur.apply_preset(p); }
        hbus() = bref; bus() = fref; ref.tick(); bref = hbus(); fref = bus();
        hbus() = bcur; bus() = fcur; cur.tick(); bcur = hbus(); fcur = bus();
        if (std::memcmp(&bref, &bcur, sizeof bref) != 0 || std::memcmp(&fref, &fcur, sizeof fref) != 0) {
            if (first < 0) first = t;
            diffs++;
        }
    }
    std::printf("controller: %ld ticks of a random performance, buses equal to the frozen copy's in all but %ld (first %ld)\n", ticks, diffs, first);
    CHECK(diffs == 0, "the controller's buses differ from the frozen copy's in %ld ticks (first %ld)", diffs, first);
}

// Saved presets (lib/preset_store.h): the gesture over MIDI, the round trip
// of random panels (key gestures, NEW SEED and DICE included), and
// coverage: preset i's records saved in slot j make a pad on j publish what
// preset i publishes, tick for tick over 0.2 s (DRONE, the motion wave and
// the envelope move the buses; a field load() sets but the records miss
// would show).
static void h_lock(HowlCtl &c, int v) { c.midi(0xBF, 52, (uint8_t)v); }
static void h_select(HowlCtl &c, int v) { c.midi(0xBF, 51, (uint8_t)v); }
static void h_top_pad(HowlCtl &c, int k) {
    const uint8_t n = (uint8_t)(k < 4 ? 40 + k : 44 + k);
    c.midi(0x99, n, 100); c.midi(0x89, n, 0); c.tick();
}
static uint64_t h_fnv(uint64_t h, const void *p, size_t n) {
    for (size_t i = 0; i < n; i++) h = (h ^ ((const uint8_t *)p)[i]) * 1099511628211ull;
    return h;
}
static uint64_t h_run(HowlCtl &c, int ticks) {  // the buses, tick by tick
    uint64_t h = 1469598103934665603ull;
    for (int t = 0; t < ticks; t++) {
        c.tick();
        h = h_fnv(h, &hbus(), sizeof(HowlBus));
        h = h_fnv(h, &bus(), sizeof(Bus));
    }
    return h;
}
static std::vector<uint8_t> h_panel(HowlCtl &c) {  // the records, then the tuning and level published
    uint8_t buf[kPsSlotBytes];
    const PsReader r = pstest::records(c, buf, sizeof buf);
    std::vector<uint8_t> v(r.rec, r.rec + r.used);
    c.publish();
    const uint8_t *p = (const uint8_t *)hbus().P.hz;
    v.insert(v.end(), p, p + sizeof(hbus().P.hz));
    p = (const uint8_t *)&hbus().P.level;
    v.insert(v.end(), p, p + sizeof(float));
    return v;
}
static void test_saved_presets() {
    HowlCtl &c = g_c;
    pstest::ready();
    c.init();
    const uint32_t nrec = pstest::record_bytes(c);
    CHECK(nrec <= kPsSlotBytes - 2, "howl records %u bytes, slot %u", nrec, kPsSlotBytes - 2);
    const int T = 600;
    uint64_t want[kNumHPresets];
    for (int i = 0; i < kNumHPresets; i++) {
        pstest::ready();
        c.init();
        c.apply_preset(i);
        want[i] = h_run(c, T);
    }
    int bad = 0;
    for (int i = 0; i < kNumHPresets; i++)
        for (int j = 0; j < kNumHPresets; j++) {
            pstest::ready();
            c.init();
            c.apply_preset(i);
            ps_save(c, j);
            c.init();
            c.apply_preset(j);
            if (h_run(c, T) != want[i]) bad++;
        }
    CHECK(bad == 0, "%d of 64 pairs: preset i's records in slot j do not publish preset i", bad);
    // random panels: save with the gesture, play another preset, recall
    pstest::ready();
    c.init();
    uint32_t seed = 53;
    auto rnd = [&seed]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; };
    static const uint8_t cc16s[] = {102, 103, 74, 77};
    bad = 0;
    int keyed = 0, seeded = 0;
    for (int it = 0; it < 300; it++) {
        for (int m = 0; m < 12; m++) {
            const uint32_t x = rnd() % 7, v = rnd() % 128;
            if (x == 0) c.midi(0xB0, (uint8_t)(21 + rnd() % 8), (uint8_t)v);        // SOUND
            else if (x == 1) c.midi(0xB0, (uint8_t)(41 + rnd() % 8), (uint8_t)v);   // NET
            else if (x == 2) c.midi(0xB0, (uint8_t)(51 + rnd() % 8), (uint8_t)v);   // FX
            else if (x == 3) c.midi(0xB0, (uint8_t)(71 + rnd() % 8), (uint8_t)v);   // faders 1-8
            else if (x == 4) c.midi(0xB0, (uint8_t)(11 + rnd() % 8), 127);          // buttons 1-8
            else if (x == 5) c.midi(0xBF, cc16s[rnd() % 4], 127);
            else {  // a key gesture of 1 to 4 keys
                const int n = 1 + (int)(rnd() % 4);
                int keys[4];
                for (int k = 0; k < n; k++) { keys[k] = 30 + (int)(rnd() % 70); c.midi(0x90, (uint8_t)keys[k], 90); }
                c.tick();
                for (int k = 0; k < n; k++) c.midi(0x80, (uint8_t)keys[k], 0);
            }
            c.tick();
        }
        if (c.nchord > 0) keyed++;
        if (c.seed != 0x5EED0001u) seeded++;
        const int k = (int)(rnd() % 8), j = (int)((k + 1 + rnd() % 7) % 8);
        const std::vector<uint8_t> w = h_panel(c);
        const uint32_t w0 = pstore().want, s0 = c.seed;
        float T0[NUM_HTOP][kHCh][kHCh];
        std::memcpy(T0, c.T, sizeof T0);
        h_lock(c, 127); h_top_pad(c, k); h_lock(c, 0); c.tick();
        if (h_panel(c) != w || c.preset != k || pstore().want != w0 + 1 || !ps_saved(k)) bad++;
        h_top_pad(c, j);
        c.new_seed();  // a later NEW SEED must not reach the save
        h_top_pad(c, k);
        if (h_panel(c) != w || c.preset != k || c.seed != s0 || std::memcmp(T0, c.T, sizeof T0) != 0) bad++;
    }
    CHECK(bad == 0, "random panels: %d of 300 saves or recalls differ", bad);
    CHECK(keyed > 100 && seeded > 100, "random panels: only %d tuned by keys, %d seeded", keyed, seeded);
    // a released Lock, and one held over 3 s, recall instead
    const uint32_t w0 = pstore().want;
    h_lock(c, 127); h_lock(c, 0); h_top_pad(c, 2);
    CHECK(pstore().want == w0 && c.preset == 2, "a released Lock saved");
    h_lock(c, 127);
    for (uint32_t t = 0; t <= kPsArmTicks + 1; t++) c.tick();
    h_top_pad(c, 3);
    CHECK(pstore().want == w0 && c.preset == 3, "Lock armed after 3 s");
    // Select + pad: the built-in back, and heard at once
    std::vector<uint8_t> builtin;
    {
        pstest::absent();
        c.init();
        c.apply_preset(4);
        builtin = h_panel(c);
        pstest::ready();
        c.init();
    }
    cc(c, 0, 73, 5);                      // fader 3 (cutoff) jumps at power-on
    h_lock(c, 127); h_top_pad(c, 4); h_lock(c, 0); c.tick();
    CHECK(ps_saved(4), "slot 5 not saved");
    h_top_pad(c, 0);
    h_select(c, 127); h_top_pad(c, 4); h_select(c, 0); c.tick();
    CHECK(!ps_saved(4) && h_panel(c) == builtin && c.preset == 4, "Select + pad: not the built-in");
    // power-on and Undo (the hard reset) recall a saved preset 1, with its notes and seed
    cc(c, 0, 73, 9);
    c.midi(0x90, 41, 90); c.midi(0x90, 46, 90); c.tick(); c.midi(0x80, 41, 0); c.midi(0x80, 46, 0); c.tick();
    cc(c, 0, 12, 127);                    // NEW SEED
    h_lock(c, 127); h_top_pad(c, 0); h_lock(c, 0); c.tick();
    const std::vector<uint8_t> w = h_panel(c);
    c.init();
    CHECK(h_panel(c) == w && c.note[0] == 41 && c.note[1] == 46 && c.seed != 0x5EED0001u, "power-on is not the saved preset 1");
    h_top_pad(c, 5);
    c.midi(0xBF, 77, 127); c.tick();
    CHECK(h_panel(c) == w, "Undo is not the saved preset 1");
    // no store: the gesture does nothing
    pstest::absent();
    c.init();
    const std::vector<uint8_t> w2 = h_panel(c);
    h_lock(c, 127); h_top_pad(c, 6); h_lock(c, 0); c.tick();
    CHECK(h_panel(c) == w2 && c.preset == 0 && !ps_saved(6), "without a store the gesture acted");
    pstest::absent();
    std::printf("saved presets: records %u bytes; 64 preset pairs publish alike for 0.2 s; 300 random panels (%d keyed, %d seeded) kept\n",
                nrec, keyed, seeded);
}

int main() {
    test_helpers();
    test_clicks();
    test_ctl_equivalence();
    test_bandpass();
    test_topologies();
    test_hilbert();
    test_tuning();
    test_flip_tuning();
    test_flip_presets();
    test_bounds();
    test_no_dc();
    test_no_dead();
    test_live();
    test_presets();
    test_reset();
    test_ctl();
    test_panel();
    test_saved_presets();
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("howl: all tests passed\n");
    return 0;
}
