// Host tests for the raw patch (lib/raw_voice.h, lib/raw_ctl.h). make test
//
// Checked against exact results where there are any: the diode table
// against the gain stage's exact curve, the filters' linear response
// against the bilinear transform of the Korg-35's transfer functions (the
// high-pass's 6 dB/oct), the self-oscillation threshold K = 7/3 and its
// frequency, the Newton solve against a converged one, the decimator's
// pass and stop bands, zero-mean pulses, envelope timing; and bounds (no
// NaN, bounded output) over random settings. Measured numbers (aliasing,
// solver error, distortion against level) are printed.
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <vector>
#include <initializer_list>

#include "../lib/raw_ctl.h"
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

// Amplitude of the component at frequency f (Hz, rate fs) in x[n0..n1), by
// least squares on sin and cos over a whole number of samples.
static double amp_at(const std::vector<float> &x, size_t n0, size_t n1, double f, double fs) {
    double ss = 0, cc = 0, sc = 0, xs = 0, xc = 0;
    for (size_t n = n0; n < n1; n++) {
        const double s = std::sin(2 * kPiD * f * n / fs), c = std::cos(2 * kPiD * f * n / fs);
        ss += s * s; cc += c * c; sc += s * c; xs += x[n] * s; xc += x[n] * c;
    }
    const double det = ss * cc - sc * sc;
    const double a = (xs * cc - xc * sc) / det, b = (xc * ss - xs * sc) / det;
    return std::sqrt(a * a + b * b);
}

// Exact response of the trapezoidal (bilinear, prewarped at fc) Korg-35 with
// loop gain K (linear: phi = id), S = jW:
//   LPF 1 / (S^2 + (7/3 - K) S + 1),  HPF (S^2 + (4/3) S) / (same).
static double k35_mag(bool hp, double f, double fc, double fs, double K) {
    const double W = std::tan(kPiD * f / fs) / std::tan(kPiD * fc / fs);
    const double re = 1 - W * W, im = (7.0 / 3.0 - K) * W;
    const double num = hp ? W * std::sqrt(W * W + 16.0 / 9.0) : 1.0;
    return num / std::sqrt(re * re + im * im);
}

// The gain stage, exactly (double, glibc): solve u = p t + q sinh t by
// bisection, phi = u / g0 + r t (the parametrisation in raw_voice.h, from
// the same component values).
static double phi_exact(double u) {
    const double Rf = 270e3, Rg = 4.7e3, Is = 2.52e-9, nvt = 1.752 * 0.025852, Vk = 0.2;
    const double g0 = 1 + 1 / (Rg * (1 / Rf + 2 * Is / nvt));
    const double p = g0 * Rg * nvt / (Rf * Vk), q = 2 * g0 * Rg * Is / Vk, r = nvt / Vk;
    const double a = std::fabs(u);
    double lo = 0, hi = 40;
    for (int i = 0; i < 200; i++) {
        const double t = 0.5 * (lo + hi);
        (p * t + q * std::sinh(t) > a ? hi : lo) = t;
    }
    return std::copysign(a / g0 + r * 0.5 * (lo + hi), u);
}

// The table raw_diode_build makes: against the exact curve at its nodes and
// between them; slopes in (0, 1] (the solve's uniqueness argument needs it).
static void test_diode_table() {
    raw_diode_build();
    double node = 0, mid = 0, mmax = 0, mmin = 1;
    int nonconcave = 0, negb = 0;
    for (int j = 0; j < kDiN; j++) {
        const double u0 = j / 32.0, u1 = (j + 1) / 32.0;
        const double m = g_raw_diode.s[j].m, b = g_raw_diode.s[j].b;
        if (b < 0) negb++;
        node = std::fmax(node, std::fabs(m * u0 + b - phi_exact(u0)));
        node = std::fmax(node, std::fabs(m * u1 + b - phi_exact(u1)));
        mid = std::fmax(mid, std::fabs(raw_phi((float)(0.5 * (u0 + u1))) - phi_exact(0.5 * (u0 + u1))));
        mmax = std::fmax(mmax, m);
        mmin = std::fmin(mmin, m);
        if (j && m > g_raw_diode.s[j - 1].m) nonconcave++;
    }
    std::printf("diode table: nodes within %.1e of the exact curve, segment midpoints %.1e; slopes %.4f .. %.6f "
                "(%d increase, float noise); phi(1) %.4f phi(2) %.4f phi(32) %.4f phi(64) %.4f (exact %.4f)\n",
                node, mid, mmin, mmax, nonconcave, raw_phi(1.0f), raw_phi(2.0f), raw_phi(32.0f), raw_phi(64.0f), phi_exact(64));
    CHECK(node < 2e-5, "diode table nodes off by %.2e", node);
    CHECK(mid < 1.2e-4, "diode table interpolation error %.2e", mid);
    CHECK(mmin > 0 && mmax <= 1, "diode slopes %.6f .. %.6f outside (0, 1]", mmin, mmax);
    CHECK(negb == 0, "%d segments with b < 0 (raw_seg copies the sign bit into b)", negb);
    CHECK(raw_phi(-1.5f) == -raw_phi(1.5f) && raw_phi(0.0f) == 0.0f, "phi odd");
    // the tail: past kDiU, inf and NaN take the extended last segment
    float m, bs;
    raw_seg(1e30f, m, bs);
    CHECK(m == g_raw_diode.s[kDiN].m && bs == g_raw_diode.s[kDiN].b, "tail for 1e30");
    raw_seg(-kDiU, m, bs);
    CHECK(m == g_raw_diode.s[kDiN].m && bs == -g_raw_diode.s[kDiN].b, "tail at -kDiU");
    raw_seg(std::nanf(""), m, bs);
    CHECK(m == g_raw_diode.s[kDiN].m, "NaN takes the tail");
    raw_seg(kDiU - 1e-5f, m, bs);
    CHECK(m == g_raw_diode.s[kDiN - 1].m, "the last regular segment");
}

// raw_G against the exact g/(1+g), raw_g against g = tan(pi fc/fs): the
// bounds in raw_voice.h.
static void test_raw_G() {
    double worst = 0, worst_g = 0;
    for (double fc = 5; fc <= kRawMaxCut; fc *= 1.01) {
        const double g = std::tan(kPiD * fc / kRawRate), want = g / (1 + g);
        worst = std::fmax(worst, std::fabs(raw_G((float)fc) - want));
        worst_g = std::fmax(worst_g, std::fabs(raw_g((float)fc) - g));
    }
    std::printf("raw_G: max |error| %.2e (bound 4e-7 + rounding); raw_g %.2e (bound 5e-7 + rounding)\n", worst, worst_g);
    CHECK(worst < 6e-7, "raw_G error %.2e", worst);
    CHECK(worst_g < 7e-7, "raw_g error %.2e", worst_g);
}

static float k35_run(K35 &s, bool hp, float x, float g, float K) {
    K35Coef c;
    k35_coef(c, g);
    return hp ? s.hp(x, c, K) : s.lp(x, c, K);
}

// Small signals (1e-3: the table's first segment, phi = m0 u, m0 = 0.99991)
// against the bilinear transform: V3 sees the loop gain K m0, y = m0 V3.
static void test_filter_linear() {
    raw_diode_build();
    const double fs = kRawRate, m0 = g_raw_diode.s[0].m;
    const double fcs[3] = {200, 2000, 12000};
    const double ks[3] = {0.0, 1.0, 2.1};
    const double fr[5] = {0.25, 0.7, 1.0, 1.4, 4.0};
    double worst = 0;
    for (int hp = 0; hp < 2; hp++)
        for (double fc : fcs)
            for (double k : ks)
                for (double r : fr) {
                    const double f = fc * r;
                    if (f > 0.45 * fs / 2) continue;
                    K35 s;
                    s.init();
                    const float g = raw_g((float)fc);
                    const size_t n = 96000;
                    std::vector<float> y(n);
                    for (size_t i = 0; i < n; i++)
                        y[i] = k35_run(s, hp, (float)(1e-3 * std::sin(2 * kPiD * f * i / fs)), g, (float)k);
                    const double got = amp_at(y, n / 2, n, f, fs) / 1e-3;
                    // compare with the filter raw_g actually built
                    const double fc_eff = std::atan((double)g) * fs / kPiD;
                    const double want = m0 * k35_mag(hp, f, fc_eff, fs, k * m0);
                    const double rel = std::fabs(got - want) / want;
                    if (rel > worst) worst = rel;
                    CHECK(rel < 1e-3, "%s fc %.0f K %.1f f %.0f: |H| %.6f, exact %.6f", hp ? "HPF" : "LPF", fc, k, f, got, want);
                }
    std::printf("filters, linear: worst relative error of |H| vs the bilinear transform %.2e\n", worst);
    // the high-pass slope below the cutoff (sec. 7): 6 dB/oct, not 12
    const double fc = 4000, fe = std::atan((double)raw_g((float)fc)) * fs / kPiD;
    const double db = 20 * std::log10(k35_mag(true, fc / 8, fe, fs, 0) / k35_mag(true, fc / 16, fe, fs, 0));
    K35 s;
    s.init();
    std::vector<float> y(96000);
    double amp[2];
    for (int o = 0; o < 2; o++) {
        s.init();
        const double f = fc / (o ? 8 : 16);
        for (size_t i = 0; i < y.size(); i++)
            y[i] = k35_run(s, true, (float)(1e-3 * std::sin(2 * kPiD * f * i / fs)), raw_g((float)fc), 0.0f);
        amp[o] = amp_at(y, y.size() / 2, y.size(), f, fs);
    }
    const double got = 20 * std::log10(amp[1] / amp[0]);
    std::printf("HPF below the cutoff (fc/16 -> fc/8): %.2f dB per octave (exact %.2f)\n", got, db);
    CHECK(got > 5.5 && got < 6.5, "HPF slope %.2f dB/oct", got);
}

// Zero crossings per second of x[n0..n1) / 2 = frequency.
static double freq_zc(const std::vector<float> &x, size_t n0, size_t n1, double fs) {
    int zc = 0;
    for (size_t i = n0 + 1; i < n1; i++)
        if ((x[i] >= 0) != (x[i - 1] >= 0)) zc++;
    return zc * fs / (2.0 * (n1 - n0));
}
static double rms(const std::vector<float> &x, size_t n0, size_t n1) {
    double s = 0;
    for (size_t i = n0; i < n1; i++) s += (double)x[i] * x[i];
    return std::sqrt(s / (n1 - n0));
}

// Describing function of the table's phi: N(A) = (2 / (pi A)) int_0^pi
// phi(A sin t) sin t dt.
static double phi_df(double A) {
    double s = 0;
    const int n = 2000;
    for (int i = 0; i < n; i++) {
        const double t = (i + 0.5) * kPiD / n;
        s += raw_phi((float)(A * std::sin(t))) * std::sin(t);
    }
    return 2.0 / (kPiD * A) * s * kPiD / n;
}

static void test_self_oscillation() {
    const double fs = kRawRate;
    for (int hp = 0; hp < 2; hp++)
        for (double fc : {150.0, 1000.0, 5000.0}) {
            for (double k : {2.25, 2.45, (double)kPeakMax}) {
                K35 s;
                s.init();
                const float g = raw_g((float)fc);
                const size_t n = 96000;
                std::vector<float> y(n);
                for (size_t i = 0; i < n; i++) y[i] = k35_run(s, hp, i == 0 ? 0.1f : 0.0f, g, (float)k);
                const double r1 = rms(y, n / 2, 3 * n / 4), r2 = rms(y, 3 * n / 4, n);
                if (k < 7.0 / 3.0) {
                    CHECK(r2 < 1e-6, "%s fc %.0f K %.2f should decay: rms %.2e", hp ? "HPF" : "LPF", fc, k, r2);
                } else {
                    const double f = freq_zc(y, n / 2, n, fs);
                    CHECK(std::fabs(f / fc - 1) < 0.03, "%s fc %.0f K %.2f oscillates at %.1f Hz", hp ? "HPF" : "LPF", fc, k, f);
                    CHECK(r2 > 0.05 && std::fabs(r2 / r1 - 1) < 0.02, "%s fc %.0f K %.2f: rms %.4f then %.4f (steady?)",
                          hp ? "HPF" : "LPF", fc, k, r1, r2);
                    // describing function: K N(A) = 7/3 gives V3's amplitude A,
                    // the output's fundamental N(A) A; printed, not checked (the
                    // loop also filters phi's harmonics)
                    if (fc == 1000.0) {
                        double lo = 1e-3, hi = 20;
                        for (int i = 0; i < 60; i++) {
                            const double A = 0.5 * (lo + hi);
                            (k * phi_df(A) > 7.0 / 3.0 ? lo : hi) = A;
                        }
                        const double fund = amp_at(y, n / 2, n / 2 + 4800, f, fs);  // 50 ms: f from zero crossings is +-1 Hz
                        std::printf("self-oscillation %s K %.3f at fc %.0f: %.1f Hz, fundamental %.3f (describing function %.3f)\n",
                                    hp ? "HPF" : "LPF", k, fc, f, fund, phi_df(lo) * lo);
                    }
                }
            }
        }
}

// The Korg-35's diodes are in the forward path (sec. 5): a loud sine well
// inside the LPF's passband is distorted (an OTA filter's feedback diodes
// would leave it nearly clean). 200 Hz into an LPF at 8 kHz, K = 1: the
// third harmonic against the fundamental, at rising levels.
static void test_forward_distortion() {
    const double fs = kRawRate, f = 200;
    double prev = -1e9;
    for (double a : {0.1, 0.5, 1.0, 2.0, 4.0}) {
        K35 s;
        s.init();
        const float g = raw_g(8000.0f);
        const size_t n = 96000;
        std::vector<float> y(n);
        for (size_t i = 0; i < n; i++) y[i] = k35_run(s, false, (float)(a * std::sin(2 * kPiD * f * i / fs)), g, 1.0f);
        const double h3 = 20 * std::log10(amp_at(y, n / 2, n, 3 * f, fs) / amp_at(y, n / 2, n, f, fs));
        std::printf("LPF 8 kHz, K 1, 200 Hz sine at %.1f: H3 %.1f dB\n", a, h3);
        CHECK(h3 > prev, "distortion does not grow with level (%.1f dB at %.1f)", h3, a);
        if (a == 0.1) CHECK(h3 < -60, "a small signal is distorted: %.1f dB", h3);
        if (a == 2.0) CHECK(h3 > -30, "a loud passband signal is clean: %.1f dB", h3);
        prev = h3;
    }
}

// The Newton solve. Two filters that differ only in the solve cannot be
// compared over time once they self-oscillate: their phases drift apart
// although both are right. So: (1) the local error, at every sample from
// the same state, of kNewton steps against a converged solve (r is
// strictly increasing with r' >= 0.407, so |V - V*| <= |r(V)| / 0.407);
// (2) whole trajectories below self-oscillation (K <= 2.2).
static float solve_conv(float A, float beta) {
    float V = A;
    for (int i = 0; i < 60; i++) {
        float m, bs;
        raw_seg(V, m, bs);
        V = (A + beta * bs) / (1.0f - beta * m);
    }
    return V;
}
struct K35Conv : K35 {
    float lp_conv(float x, const K35Coef &c, float K) {
        const float a = 1.0f + c.g * (4.0f / 3.0f);
        const float A = c.invD * (c.g * (c.g * x + s1) + a * s2);
        v = solve_conv(A, K * c.g * c.invD);
        const float y = raw_phi(v), w = K * y;
        const float V2 = c.inva * (c.g * x + c.g * (1.0f / 3.0f) * v + s1 + w);
        s1 = 2.0f * (V2 - w) - s1;
        s2 = 2.0f * v - s2;
        return y;
    }
};
static void solve_sweep(float kmax, float amp, double *local, double *resid, double *traj, double *peak) {
    K35 b;
    b.init();
    *local = *resid = *traj = *peak = 0;
    float p = 0;
    const size_t n = 4 * 96000;
    for (size_t i = 0; i < n; i++) {
        const double t = (double)i / n;
        const float fc = (float)(50.0 * std::pow(300.0, 0.5 - 0.5 * std::cos(6 * kPiD * t)));  // 50 Hz .. 15 kHz, 3 sweeps
        K35Coef c;
        k35_coef(c, raw_g(fc));
        const float k = (float)(kmax * std::fmin(1.0, 1.2 * t));
        p += 110.0f / kRawRate;
        if (p >= 1) p -= 1;
        const float x = amp * (2 * p - 1);  // naive saw: steps every period
        // local: the solve that b.lp is about to do, and a converged one
        const float a = 1.0f + c.g * (4.0f / 3.0f);
        const float A = c.invD * (c.g * (c.g * x + b.s1) + a * b.s2), beta = k * c.g * c.invD;
        K35 trial = b;
        trial.solve(A, beta);
        const float Vc = solve_conv(A, beta);
        *local = std::fmax(*local, std::fabs(trial.v - Vc));
        *resid = std::fmax(*resid, std::fabs(Vc - beta * raw_phi(Vc) - A));
        const float yb = b.lp(x, c, k);
        *peak = std::fmax(*peak, std::fabs(yb));
        CHECK(std::isfinite(yb), "NaN in the solve");
    }
    // trajectories: a with kNewton steps, cv converged at every sample
    K35 a;
    K35Conv cv;
    a.init();
    cv.init();
    p = 0;
    for (size_t i = 0; i < n; i++) {
        const double t = (double)i / n;
        const float fc = (float)(50.0 * std::pow(300.0, 0.5 - 0.5 * std::cos(6 * kPiD * t)));
        K35Coef c;
        k35_coef(c, raw_g(fc));
        const float k = (float)(std::fmin(kmax, 2.2f) * std::fmin(1.0, 1.2 * t));
        p += 110.0f / kRawRate;
        if (p >= 1) p -= 1;
        const float x = amp * (2 * p - 1);
        *traj = std::fmax(*traj, std::fabs(a.lp(x, c, k) - cv.lp_conv(x, c, k)));
    }
}

static void test_solver() {
    for (float amp : {1.0f, 4.0f, 16.0f}) {
        double local, resid, traj, peak;
        solve_sweep(kPeakMax, amp, &local, &resid, &traj, &peak);
        std::printf("solver, saw at %.0f: %d Newton steps, local error max %.2e (converged residual %.1e, output peak %.3f); "
                    "trajectory to K 2.2 max difference %.2e\n", amp, kNewton, local, resid, peak, traj);
        CHECK(resid < 1e-5 * amp, "the converged solve is not converged: %.2e", resid);
        CHECK(local < 1e-4, "Newton local error %.2e", local);
        CHECK(traj < 1e-3, "trajectory difference %.2e", traj);
        CHECK(peak < 8, "output peak %.3f", peak);
    }
}

static void test_halfband() {
    HalfbandCoefs hc;
    raw_halfband_design(hc);
    double dc = 0.5;
    for (int i = 0; i < kHbPairs; i++) dc += 2 * hc.c[i];
    std::printf("half-band: DC gain %.6f\n", dc);
    double pass = 0, stop = 0;
    for (double f = 100; f < 48000; f += 997) {
        if (f > 20000 && f < 28000) continue;
        Halfband d;
        d.init();
        const size_t n = 9600;
        std::vector<float> y(n);
        for (size_t i = 0; i < n; i++) {
            const float a = (float)std::sin(2 * kPiD * f * (2 * i) / 96000.0);
            const float b = (float)std::sin(2 * kPiD * f * (2 * i + 1) / 96000.0);
            y[i] = d.process(hc, a, b);
        }
        const double fo = f < 24000 ? f : 48000 - f;  // where it lands at 48 kHz
        const double g = amp_at(y, 200, n, fo, 48000.0);
        if (f <= 20000) pass = std::fmax(pass, std::fabs(20 * std::log10(g)));
        else stop = std::fmax(stop, g);
    }
    std::printf("half-band: pass band (to 20 kHz) within %.4f dB, stop band (from 28 kHz) %.1f dB\n", pass,
                20 * std::log10(stop));
    CHECK(pass < 0.01, "pass-band ripple %.4f dB", pass);
    CHECK(20 * std::log10(stop) < -65, "stop band only %.1f dB", 20 * std::log10(stop));
}

// Alias-to-signal ratio (dB) up to 20 kHz of a periodic waveform rendered
// at 96 kHz and decimated: energy outside +-6 bins of the harmonics of f0,
// over a Blackman-Harris window.
template <class F>
static double alias_db(F wave, double f0) {
    HalfbandCoefs hc;
    raw_halfband_design(hc);
    Halfband d;
    d.init();
    const int n = 16384;
    std::vector<float> y(n + 100);
    float p = 0;
    const float dt = (float)(f0 / 96000.0), idt = 1 / dt;
    for (int i = 0; i < n + 100; i++) {
        float s[2];
        for (int o = 0; o < 2; o++) {
            s[o] = wave(p, dt, idt);
            p += dt;
            if (p >= 1) p -= 1;
        }
        y[i] = d.process(hc, s[0], s[1]);
    }
    double sig = 0, alias = 0;
    for (int b = 1; b * 48000.0 / n < 20000; b++) {
        double re = 0, im = 0;
        for (int i = 0; i < n; i++) {
            const double t = 2 * kPiD * i / (n - 1);
            const double w = 0.35875 - 0.48829 * std::cos(t) + 0.14128 * std::cos(2 * t) - 0.01168 * std::cos(3 * t);
            re += w * y[100 + i] * std::cos(2 * kPiD * b * i / n);
            im -= w * y[100 + i] * std::sin(2 * kPiD * b * i / n);
        }
        const double pw = re * re + im * im, f = b * 48000.0 / n;
        const double h = f / f0, dist = std::fabs(h - std::round(h)) * f0 / (48000.0 / n);
        if (dist <= 6 && std::round(h) >= 1) sig += pw;  // Blackman-Harris main lobe: +-4 bins
        else alias += pw;
    }
    return 10 * std::log10(alias / sig);
}

static void test_oscillators() {
    // pulses: zero mean for every width (exactly, for the naive pulse; the
    // BLEP corrections are odd about each edge, so they add none either)
    for (float w : {0.5f, 0.25f, 0.05f}) {
        const float dt = 311.13f / 96000.0f, idt = 1 / dt;
        double s = 0;
        float p = 0;
        const int n = 96000 * 3;
        for (int i = 0; i < n; i++) {
            s += raw_pulse(p, w, dt, idt);
            p += dt;
            if (p >= 1) p -= 1;
        }
        CHECK(std::fabs(s / n) < 2e-3, "pulse w %.2f mean %.2e", w, s / n);
    }
    const double f0 = 2793.83;  // F7, not a divisor of the rates
    const double saw = alias_db([](float p, float dt, float idt) { return raw_saw(p, dt, idt); }, f0);
    const double saw_naive = alias_db([](float p, float, float) { return 2 * p - 1; }, f0);
    const double tri = alias_db([](float p, float dt, float idt) { return raw_tri(p, dt, idt); }, f0);
    const double tri_naive = alias_db([](float p, float, float) { return 4 * (p < 0.5f ? 0.5f - p : p - 0.5f) - 1; }, f0);
    const double sq = alias_db([](float p, float dt, float idt) { return raw_pulse(p, 0.5f, dt, idt); }, f0);
    std::printf("aliasing at %.0f Hz (to 20 kHz, after 2x decimation): saw %.1f dB (naive %.1f), triangle %.1f dB (naive %.1f), square %.1f dB\n",
                f0, saw, saw_naive, tri, tri_naive, sq);
    CHECK(saw < saw_naive - 10, "PolyBLEP saw no better than naive");
    CHECK(tri < tri_naive - 10, "PolyBLAMP triangle no better than naive");
}

static void test_envelopes() {
    // EG2 attack from 0 reaches 1 after the attack time
    EnvCoefs c;
    env_coefs(c, 0.0f, 0.1f, 0.2f, 0.5f, 0.3f);
    RawEnv e;
    e.init();
    e.trigger(false);
    int n = 0;
    while (e.stage == RawEnv::ATTACK && n < 100000) { eg2_tick(e, c, true); n++; }
    CHECK(std::fabs(n / 4800.0 - 1) < 0.01, "EG2 attack 0.1 s took %d samples", n);
    // decay: 99 % of the way to the sustain level in 0.2 s
    int m = 0;
    while (e.x - 0.5f > 0.005f && m < 100000) { eg2_tick(e, c, true); m++; }
    CHECK(std::fabs(m / 9600.0 - 1) < 0.01, "EG2 decay 0.2 s took %d samples", m);
    // hold: after the key goes up the level stays for the hold time
    env_coefs(c, 0.25f, 0.001f, 0.001f, 0.7f, 0.05f);
    e.init();
    e.trigger(false);
    for (int i = 0; i < 4800; i++) eg2_tick(e, c, true);
    int h = 0;
    while (e.stage != RawEnv::RELEASE && h < 100000) { eg2_tick(e, c, false); h++; }
    CHECK(std::abs(h - 12000) <= 1, "EG2 hold 0.25 s: release after %d samples", h);
    // EG1: nothing during the delay, then attack
    EnvCoefs c1;
    env_coefs(c1, 0.1f, 0.05f, 0.0f, 1.0f, 0.1f);
    RawEnv g;
    g.init();
    g.trigger(true);
    int d = 0;
    while (g.x == 0.0f && d < 100000) { eg1_tick(g, c1, true); d++; }
    CHECK(std::abs(d - 4801) <= 1, "EG1 delay 0.1 s: rose after %d samples", d);
    int a = 0;
    while (g.stage == RawEnv::ATTACK && a < 100000) { eg1_tick(g, c1, true); a++; }
    CHECK(std::fabs((a + 1) / 2400.0 - 1) < 0.01, "EG1 attack 0.05 s took %d samples", a + 1);
}

// PITCH<EG1 sweeps into the note: a held note ends in tune whatever the
// amount, and starts off by it. Pitch from zero crossings of a saw through
// an open LPF (A3 = 220 Hz), counted over the last half second.
static double voice_freq(float peg1, double t0, double t1) {
    static RawVoice v;
    static RawCtl rc;
    v.init();
    rc.init();  // publishes preset 0; the fields below override it
    RawBus b = rawbus();
    b.note = 57; b.gate = true; b.trig = 1;
    b.wave1 = W1_SAW; b.lvl1 = 1; b.lvl2 = 0; b.noise = 0;
    b.lp_oct = 10; b.lp_k = 0; b.hp_oct = 0; b.hp_k = 0; b.lp_eg = b.hp_eg = 0; b.lp_mg = b.hp_mg = 0;
    b.pitch_mg = 0; b.bend = 0; b.glide = 0; b.keytrack = 0;
    b.pitch_eg1 = peg1; b.e1_d = 0; b.e1_a = 0.05f; b.e1_r = 0.1f;
    b.e2_a = 0.001f; b.e2_s = 1; b.e2_h = 0;
    std::vector<float> y;
    for (int k = 0; k < (int)(t1 * kControlRate) + 1; k++) {
        float o[kBlock];
        v.render(b, o);
        for (float s : o) y.push_back(s);
    }
    return freq_zc(y, (size_t)(t0 * 48000), (size_t)(t1 * 48000), 48000.0);
}

static void test_pitch_eg1() {
    for (float a : {0.0f, 12.0f, -12.0f}) {
        const double f = voice_freq(a, 0.5, 1.0);
        CHECK(std::fabs(1200 * std::log2(f / 220.0)) < 5, "PITCH<EG1 %.0f: held note at %.2f Hz, not 220", a, f);
    }
    // in the first 10 ms (EG1 attack 50 ms) the pitch is near the start offset
    const double hi = voice_freq(12.0f, 0.0, 0.01);
    CHECK(hi > 330.0, "PITCH<EG1 +12: starts at %.0f Hz, should start near 440", hi);
}

// The voice: random settings, loud, no NaN, bounded output.
static void test_voice_bounds() {
    static RawVoice v;
    v.init();
    RawBus b = RawBus();
    uint32_t r = 12345;
    auto rnd = [&]() { r ^= r << 13; r ^= r >> 17; r ^= r << 5; return (r >> 8) * (1.0f / 16777216.0f); };
    double peak = 0;
    int bad = 0;
    for (int round = 0; round < 60; round++) {
        b.note = 24 + 72 * rnd();
        b.gate = rnd() < 0.8f;
        b.trig++;
        b.vel = rnd();
        b.glide = rnd() < 0.5f ? 0.0f : rnd();
        b.bend = 4 * rnd() - 2;
        b.wave1 = (int)(4 * rnd()) % 4;
        b.wave2 = (int)(4 * rnd()) % 4;
        b.oct1 = (int)(4 * rnd()) % 4 - 2;
        b.oct2 = (int)(4 * rnd()) % 4 - 1;
        b.pw = 0.05f + 0.45f * rnd();
        b.pitch2 = 24 * rnd() - 12;
        b.lvl1 = rnd(); b.lvl2 = rnd(); b.noise = rnd();
        b.drive = 0.5f * fast_exp2(4 * rnd());
        b.hp_oct = 10 * rnd(); b.lp_oct = 10 * rnd();
        b.hp_k = kPeakMax * rnd(); b.lp_k = kPeakMax * rnd();
        b.hp_mg = 4 * rnd(); b.lp_mg = 4 * rnd(); b.hp_eg = 6 * rnd(); b.lp_eg = 8 * rnd();
        b.keytrack = rnd() < 0.5f ? 0.0f : 1.0f;
        b.pitch_mg = 12 * rnd(); b.pitch_eg1 = 48 * rnd() - 24;
        b.mg_hz = 0.1f * fast_exp2(9 * rnd()); b.mg_shape = 2 * rnd() - 1; b.mg_sh = rnd() < 0.3f;
        b.sh_lp = 3 * rnd();
        b.e1_d = rnd(); b.e1_a = rnd(); b.e1_r = rnd();
        b.e2_h = rnd(); b.e2_a = 0.5f * rnd(); b.e2_d = rnd(); b.e2_s = rnd(); b.e2_r = rnd();
        b.velamp = rnd();
        b.level = 1.0f;
        for (int k = 0; k < 600; k++) {
            float out[kBlock];
            v.render(b, out);
            for (int i = 0; i < kBlock; i++) {
                if (!std::isfinite(out[i])) bad++;
                else peak = std::fmax(peak, std::fabs(out[i]));
            }
        }
    }
    std::printf("voice, 60 random settings: peak %.3f, non-finite %d\n", peak, bad);
    CHECK(bad == 0, "non-finite output");
    CHECK(peak < 4.0, "output peak %.3f", peak);
}

// The external input: a 440 Hz sine at 0.1 through the voice, oscillators
// and noise off, filters open (HPF 20 Hz, LPF 20 kHz, no peak), drive 0.5,
// EG2 at full sustain. While the key is held the output is the input times
// INPUT times the small-signal gain u / phi(u), u = kRawStage d (the
// filters' input level, the output divided by phi of it), times the level;
// the 2x linear interpolator takes cos^2(pi 440 / 96000), 0.9998, the open
// filters < 1 % at 440 Hz, and the diodes at u = 0.1 0.1 % per filter
// (describing function 0.9993). After the release
// has run out the VCA is closed and the output is 0; INPUT 0 passes nothing.
static void test_raw_input() {
    for (float lin : {1.0f, 0.25f, 0.0f}) {
        static RawVoice v;
        v.init();
        RawBus b = RawBus();
        b.note = 57; b.gate = true; b.trig = 1; b.vel = 1;
        b.wave1 = W1_SAW; b.wave2 = W2_SAW; b.lvl1 = b.lvl2 = b.noise = 0;
        b.drive = 0.5f;
        b.hp_oct = 0; b.lp_oct = 10; b.hp_k = b.lp_k = 0;
        b.mg_hz = 1;
        b.e1_a = 0.01f; b.e1_r = 0.01f;
        b.e2_a = 0.001f; b.e2_d = 0.1f; b.e2_s = 1; b.e2_r = 0.01f;
        b.level = 0.5f;
        b.input = lin;
        const int n = 48000;
        std::vector<float> in(n), y(n, 0.0f);
        for (int i = 0; i < n; i++) in[i] = 0.1f * (float)std::sin(2 * kPiD * 440.0 * i / 48000.0);
        for (int k = 0; k + kBlock <= n; k += kBlock) {
            if (k >= n / 2) b.gate = false;
            v.render(b, &in[k], &y[k]);
        }
        const double u = kRawStage * 0.5, want = lin * u / raw_phi((float)u) * b.level;
        const double g = rms(y, 4800, n / 2) / rms(in, 4800, n / 2);
        double tail = 0;
        for (int i = n / 2 + 9600; i < n; i++) tail = std::max(tail, (double)std::fabs(y[i]));
        std::printf("raw input %.2f: gain %.4f (want %.4f), after release peak %.1e\n", lin, g, want, tail);
        if (lin > 0) CHECK(std::fabs(g / want - 1) < 0.02, "raw input %.2f: gain %.4f, want %.4f", lin, g, want);
        else CHECK(g == 0.0, "raw input 0 passes the input: gain %.2e", g);
        CHECK(tail < 1e-6, "raw input %.2f: sound after the release (%.1e)", lin, tail);
    }
}

// The controller: mono keys, legato, hold, pages, presets, dice.
static RawCtl c;
static void key(uint8_t n, uint8_t v = 100) { c.midi(0x90, n, v); }
static void off(uint8_t n) { c.midi(0x80, n, 0); }
static void cc16(uint8_t n) { c.midi(0xBF, n, 127); c.midi(0xBF, n, 0); }

static void test_keys() {
    c.init();
    c.legato = false;
    key(60);
    CHECK(c.gate && c.note == 60 && c.trig == 1, "first key");
    key(64);
    CHECK(c.note == 64 && c.trig == 2, "second key retriggers (legato off)");
    off(64);
    CHECK(c.gate && c.note == 60 && c.trig == 2, "release falls back to the held key, no retrigger");
    off(60);
    CHECK(!c.gate, "all keys up: gate off");
    c.midi(0x90, 62, 0);  // note on, velocity 0 = release of a key not held
    CHECK(!c.gate && c.nkeys == 0, "stray release");
    // legato: overlapping keys do not retrigger; a detached key does
    c.legato = true;
    key(60);
    const uint32_t t0 = c.trig;
    key(67);
    CHECK(c.trig == t0 && c.note == 67, "legato: no retrigger");
    off(60);
    CHECK(c.note == 67 && c.gate, "releasing a key that is not sounding changes nothing");
    off(67);
    key(65);
    CHECK(c.trig == t0 + 1, "legato: a detached key retriggers");
    off(65);
    // hold: gate stays on; a new key is a new phrase; hold off releases
    cc16(115);
    CHECK(c.hold, "Play turns HOLD on");
    key(48);
    off(48);
    CHECK(c.gate && c.note == 48, "hold keeps the note");
    const uint32_t t1 = c.trig;
    key(50);
    CHECK(c.trig == t1 + 1 && c.note == 50, "a key after all are up retriggers, even with legato");
    off(50);
    cc16(115);
    CHECK(!c.hold && !c.gate, "hold off releases");
    // the sustain pedal (CC 64, 2026-12-16): as HOLD while it is down; a
    // repeated value changes nothing; HOLD and the pedal each keep the gate
    c.midi(0xB0, 64, 127);
    key(48);
    off(48);
    CHECK(c.gate && c.note == 48, "the pedal keeps the note");
    c.midi(0xB0, 64, 100);
    CHECK(c.gate, "a repeated pedal value released the note");
    const uint32_t t2 = c.trig;
    key(50);
    CHECK(c.trig == t2 + 1 && c.note == 50, "a key under the pedal after all are up retriggers, even with legato");
    off(50);
    c.midi(0xB0, 64, 0);
    CHECK(!c.gate, "pedal up releases");
    key(52);  // a key still down when the pedal comes up keeps sounding
    c.midi(0xB0, 64, 127);
    c.midi(0xB0, 64, 0);
    CHECK(c.gate && c.note == 52, "pedal up released a key still down");
    off(52);
    CHECK(!c.gate, "pedal: the last key up did not release");
    cc16(115);  // HOLD on, then the pedal: the gate stays until both are off
    c.midi(0xB0, 64, 127);
    key(55);
    off(55);
    c.midi(0xB0, 64, 0);
    CHECK(c.gate, "pedal up under HOLD released the note");
    c.midi(0xB0, 64, 127);
    cc16(115);
    CHECK(c.gate, "HOLD off under the pedal released the note");
    c.midi(0xB0, 64, 0);
    CHECK(!c.gate && !c.hold && !c.pedal, "both off: the note did not release");
    // the key stack keeps the newest kKeyStack keys
    c.legato = false;
    for (int i = 0; i < 20; i++) key((uint8_t)(40 + i));
    CHECK(c.nkeys == kKeyStack && c.note == 59, "stack overflow handled");
    for (int i = 19; i >= 0; i--) off((uint8_t)(40 + i));
    CHECK(c.nkeys == 0 && !c.gate, "stack emptied");
    // the bus follows (published every other tick)
    key(72, 127);
    c.tick(); c.tick();
    CHECK(rawbus().note == 72.0f && rawbus().gate && rawbus().vel == 1.0f, "bus");
    off(72);
}

static void test_mapping() {
    c.init();
    // pages: the pot modes, 1 SOUND (CC 21-28), 2 MOD (41-48), 3 FX (51-58)
    c.midi(0xB0, 41, 64);
    CHECK(c.page == RPAGE_MOD, "pot mode 2 -> MOD");
    c.midi(0xB0, 51, 64);
    CHECK(c.page == RPAGE_FX, "pot mode 3 -> FX");
    cc16(104); cc16(107); cc16(51);
    CHECK(c.page == RPAGE_FX, "the old page buttons do nothing");
    c.midi(0xB0, 21, 64);
    CHECK(c.page == RPAGE_SOUND, "pot mode 1 -> SOUND");
    // the common ground: faders 1 MG rate, 2 LPF<MG, 3-4 LPF cutoff and peak
    for (int n : {71, 72, 73, 74}) { c.midi(0xB0, (uint8_t)n, 127); c.midi(0xB0, (uint8_t)n, 0); c.midi(0xB0, (uint8_t)n, 127); }  // catch up
    c.midi(0xB0, 73, 0);
    c.publish();
    CHECK(std::fabs(rawbus().mg_hz - raw_mg_hz(127)) < 1e-4f && rawbus().lp_mg == raw_fmg(127) && rawbus().lp_oct == 0.0f && rawbus().lp_k == kPeakMax,
          "faders 1-4");
    // SOUND knobs 1-4: EG2 attack, decay, sustain, release (the VCA's envelope)
    c.midi(0xB0, 23, 127); c.midi(0xB0, 23, 0); c.midi(0xB0, 23, 127);
    c.publish();
    CHECK(rawbus().e2_s == 1.0f, "SOUND knob 3 = EG2 sustain");
    {   // PATCH pad mode bottom row (ch 14): patches 9-16 since 2026-12-05, not presets
        const int p0 = c.preset;
        c.midi(0x9D, patch_pad_note(3), 100);
        CHECK(c.preset == p0, "PATCH pad mode bottom pad 4 (ch 14) changed the preset");
    }
    // fader 8 = INPUT (as in quartet): not part of a preset; EG1 delay stays 0
    for (int v : {0, 127, 90}) c.midi(0xB0, 78, (uint8_t)v);
    c.publish();
    CHECK(rawbus().input == raw_input(90) && rawbus().input > 0, "fader 8 is not INPUT: %g", rawbus().input);
    c.apply_preset(5);
    c.publish();
    CHECK(c.fader[RF_INPUT] == 90 && rawbus().input == raw_input(90) && rawbus().e1_d == 0.0f, "a preset moved INPUT, or EG1 delay is not 0");
    c.apply_preset(0);
    // waves and scales cycle through every value
    for (int i = 0; i < NUM_W1; i++) cc16(103);
    CHECK(c.wave1 == kRawPresets[0].wave1, "track > cycles VCO1's waves");
    cc16(102);
    CHECK(c.wave1 == (kRawPresets[0].wave1 + NUM_W1 - 1) % NUM_W1, "track < steps back");
    int seen = 0;
    for (int i = 0; i < 4; i++) { c.midi(0xB0, 13, (uint8_t)(i % 2 ? 0 : 127)); seen |= 1 << (c.oct1 + 2); }  // button 3; each press acts, 127 or 0
    CHECK(seen == 15, "VCO1 scale (fader button 3) takes 32' 16' 8' 4'");
    {   // fader button 1 (under MG RATE): MG S&H, the LFO's wave (2026-12-18); it moves nothing else
        const bool sh0 = c.sh; const int o1 = c.oct1, o2 = c.oct2, w2 = c.wave2;
        c.midi(0xB0, 11, 127);
        CHECK(c.sh == !sh0 && c.oct1 == o1 && c.oct2 == o2 && c.wave2 == w2, "fader button 1 toggles MG S&H only");
        c.midi(0xB0, 11, 0);
        CHECK(c.sh == sh0, "fader button 1: the release message toggles MG S&H back (each press acts)");
        c.midi(0xB0, 13, 127);
        CHECK(c.sh == sh0 && c.oct1 != o1, "fader button 3 steps VCO1 scale, not MG S&H");
    }
    seen = 0;
    for (int i = 0; i < 4; i++) { c.midi(0xB0, 14, (uint8_t)(i % 2 ? 0 : 127)); seen |= 1 << (c.oct2 + 1); }  // button 4
    CHECK(seen == 15, "VCO2 scale takes 16' 8' 4' 2'");
    // value maps at the ends of travel
    CHECK(std::fabs(raw_pitch2(64)) < 1e-6f && std::fabs(raw_pitch2(127) - 12) < 1e-4f && std::fabs(raw_pitch2(1) + 12) < 1e-4f,
          "VCO2 pitch: 0 at the centre, +-12");
    CHECK(raw_peak(127) == kPeakMax && raw_peak(115) < 7.0f / 3 && raw_peak(117) > 7.0f / 3, "PEAK: self-oscillation from 116");
    CHECK(std::fabs(raw_mg_hz(0) - 0.1f) < 1e-4f && std::fabs(raw_mg_hz(127) - 51.2f) < 0.05f, "MG 0.1 .. 51 Hz");
    // every preset publishes finite values within the voice's ranges
    for (int p = 0; p < kNumRawPresets; p++) {
        c.apply_preset(p);
        c.publish();
        const RawBus &r = rawbus();
        CHECK(r.wave1 >= 0 && r.wave1 < NUM_W1 && r.wave2 >= 0 && r.wave2 < NUM_W2, "preset %d waves", p);
        CHECK(r.oct1 >= -2 && r.oct1 <= 1 && r.oct2 >= -1 && r.oct2 <= 2, "preset %d scales", p);
        CHECK(r.hp_k >= 0 && r.hp_k <= kPeakMax && r.lp_k >= 0 && r.lp_k <= kPeakMax, "preset %d peaks", p);
        CHECK(r.pw >= 0.05f && r.pw <= 0.5f && r.drive >= 0.5f && r.drive <= 8.0f, "preset %d pw/drive", p);
    }
    // dice: within its ranges, and Undo restores preset 0
    for (int i = 0; i < 50; i++) {
        c.ticks += 977;
        cc16(74);
        CHECK(c.wave1 != W1_NOISE && c.knob[RPAGE_MOD][RM_LVL1] >= 60, "dice keeps a pitched VCO1");
    }
    cc16(77);
    CHECK(c.preset == 0 && c.knob[RPAGE_SOUND][RK_LPCUT] == kRawPresets[0].knob[RPAGE_SOUND][RK_LPCUT], "Undo resets");
    // SCREAM pad at full pressure: both peaks at the maximum
    c.midi(0x99, 36, 127);
    c.publish();
    CHECK(rawbus().hp_k == kPeakMax && rawbus().lp_k == kPeakMax, "SCREAM");
    c.midi(0x99, 36, 0);
    c.publish();
    CHECK(rawbus().lp_k == raw_peak(kRawPresets[0].knob[RPAGE_SOUND][RK_LPPEAK]), "SCREAM released");
}

// The panel (2026-12-18, the common ground): written out here from the
// layout's description, not from kRawPanel*: each control CC moves its own
// value and nothing else; every value has exactly one control; pickup is
// the value's, anchored where its own control stands.
static void test_panel() {
    struct CV { uint8_t cc; int id; };
    static const CV want[] = {
        {71, RV_SOUND + RK_MGRATE}, {72, RV_SOUND + RK_LPMG}, {73, RV_SOUND + RK_LPCUT}, {74, RV_SOUND + RK_LPPEAK},
        {75, RV_SOUND + RK_PITCH2}, {76, RV_SOUND + RK_HPCUT}, {77, RV_SOUND + RK_HPPEAK}, {78, RV_FADER + RF_INPUT},
        {79, RV_FADER + F_MASTER},
        {21, RV_FADER + RF_E2A}, {22, RV_FADER + RF_E2D}, {23, RV_FADER + RF_E2S}, {24, RV_FADER + RF_E2R},
        {25, RV_FADER + RF_E2H}, {26, RV_FADER + RF_E1A}, {27, RV_FADER + RF_E1R}, {28, RV_SOUND + RK_LVL2},
        {41, RV_MOD + RM_MGSHAPE}, {42, RV_MOD + RM_PMG}, {43, RV_MOD + RM_LVL1}, {44, RV_MOD + RM_PW},
        {45, RV_MOD + RM_HPMG}, {46, RV_MOD + RM_HPEG}, {47, RV_MOD + RM_PEG1}, {48, RV_MOD + RM_LPEG},
        {51, RV_FX + RX_GLIDE}, {52, RV_FX + RX_DTIME}, {53, RV_FX + RX_DFB}, {54, RV_FX + RX_DMIX},
        {55, RV_FX + RX_RAMOUNT}, {56, RV_FX + RX_RTIME}, {57, RV_FX + RX_DRIVE}, {58, RV_FX + RX_NOISE}};
    const int n = sizeof(want) / sizeof(want[0]);
    CHECK(n == NUM_RV, "the layout lists %d controls for %d values", n, NUM_RV);
    // every value exactly once on the panel tables
    int seen[NUM_RV] = {0};
    for (int g = 0; g < NUM_RPAGES; g++)
        for (int k = 0; k < 8; k++) seen[kRawPanelKnob[g][k]]++;
    for (int f = 0; f < NUM_FADERS; f++) seen[kRawPanelFader[f]]++;
    for (int id = 0; id < NUM_RV; id++) CHECK(seen[id] == 1, "value %d has %d controls", id, seen[id]);
    // each CC moves its value alone (caught up first: 127, 0 always catches)
    int bad = 0;
    for (int i = 0; i < n; i++) {
        c.init();
        uint8_t before[NUM_RV];
        for (int id = 0; id < NUM_RV; id++) before[id] = c.val(id);
        for (int v : {127, 0, 127, 0, 37}) c.midi(0xB0, want[i].cc, (uint8_t)v);
        for (int id = 0; id < NUM_RV; id++) {
            const int w = id == want[i].id ? 37 : before[id];
            if (c.val(id) != w) { bad++; std::printf("  CC %d: value %d is %d, want %d\n", want[i].cc, id, c.val(id), w); }
        }
    }
    CHECK(bad == 0, "the panel: %d values wrong after their controls", bad);
    // MG RATE on fader 1 sets the MG's rate at once (a tapped rate gives way)
    c.init();
    for (int v : {127, 0, 99}) c.midi(0xB0, 71, (uint8_t)v);
    c.publish();
    CHECK(std::fabs(rawbus().mg_hz - raw_mg_hz(99)) < 1e-4f, "fader 1 did not set the MG rate: %g", rawbus().mg_hz);
    // pickup after a preset: fader 3 left at 100, a preset with another
    // cutoff: the fader moves its value from there, scaled, until it meets it
    c.init();
    for (int v : {127, 0, 100}) c.midi(0xB0, 73, (uint8_t)v);
    int p = 1;
    while (p + 1 < kNumRawPresets && std::abs((int)kRawPresets[p].knob[RPAGE_SOUND][RK_LPCUT] - 100) <= 10) p++;
    CHECK(std::abs((int)kRawPresets[p].knob[RPAGE_SOUND][RK_LPCUT] - 100) > 10, "no preset with a cutoff far from 100");
    c.apply_now(p);
    const int s = kRawPresets[p].knob[RPAGE_SOUND][RK_LPCUT];
    c.midi(0xB0, 73, 101);
    CHECK(c.knob[RPAGE_SOUND][RK_LPCUT] == Launchkey::scaled(101, 100, s), "fader 3 after a preset: %d, want %d (scaled from 100)",
          c.knob[RPAGE_SOUND][RK_LPCUT], Launchkey::scaled(101, 100, s));
    for (int v = 101; v >= 0 && !c.picked[RV_SOUND + RK_LPCUT]; v--) c.midi(0xB0, 73, (uint8_t)v);
    c.midi(0xB0, 73, 64);
    CHECK(c.picked[RV_SOUND + RK_LPCUT] && c.knob[RPAGE_SOUND][RK_LPCUT] == 64, "fader 3 did not catch up");
    // INPUT and the volume are not part of a preset: a preset leaves their
    // pickup alone, so faders 8 and 9, not moved since power-on, still jump
    c.init();
    c.apply_now(3);
    c.midi(0xB0, 78, 90);
    c.midi(0xB0, 79, 33);
    CHECK(c.fader[RF_INPUT] == 90 && c.fader[F_MASTER] == 33, "a preset took INPUT's or the volume's pickup: %d %d",
          c.fader[RF_INPUT], c.fader[F_MASTER]);
    // a fader within 2 steps of the preset's value is picked at once
    c.init();
    const int s2 = kRawPresets[2].knob[RPAGE_SOUND][RK_HPPEAK], sg = s2 < 64 ? 1 : -1;
    for (int v : {127, 0, s2 + 2 * sg}) c.midi(0xB0, 77, (uint8_t)v);
    c.apply_now(2);
    c.midi(0xB0, 77, (uint8_t)(s2 + 20 * sg));
    CHECK(c.knob[RPAGE_SOUND][RK_HPPEAK] == s2 + 20 * sg, "fader 7 two steps from the preset's value did not follow");
    // a SOUND knob's value anchors where that physical knob stands, whichever
    // page moved it: MOD knob 1 to 10, then SOUND knob 1 (EG2 attack) to 11
    c.init();
    c.apply_now(3);
    const int a = c.fader[RF_E2A];
    c.midi(0xB0, 41, 10);
    c.midi(0xB0, 21, 11);
    CHECK(std::abs(a - 10) <= 2 || c.fader[RF_E2A] == Launchkey::scaled(11, 10, a), "SOUND knob 1 not anchored at its knob: %d (from %d)",
          c.fader[RF_E2A], a);
    // the faders' values do not reanchor at a page change: fader 1 keeps
    // following after the pot mode changes
    c.init();
    for (int v : {127, 0, 50}) c.midi(0xB0, 71, (uint8_t)v);
    c.midi(0xB0, 51, 64);
    c.midi(0xB0, 41, 64);
    c.midi(0xB0, 71, 52);
    CHECK(c.knob[RPAGE_SOUND][RK_MGRATE] == 52, "fader 1 lost its pickup at a page change");
    // dice: a fader whose value it changed picks up afresh (no jump)
    c.init();
    for (int v : {127, 0, 0}) c.midi(0xB0, 73, (uint8_t)v);  // LPF cutoff at 0, below the dice's range
    c.ticks += 977;
    cc16(74);
    const int d = c.knob[RPAGE_SOUND][RK_LPCUT];
    c.midi(0xB0, 73, 1);
    CHECK(d >= 35 && c.knob[RPAGE_SOUND][RK_LPCUT] == Launchkey::scaled(1, 0, d), "after dice fader 3 jumped: %d (diced %d)",
          c.knob[RPAGE_SOUND][RK_LPCUT], d);
    c.init();
}

// Saved presets (lib/preset_store.h): the gesture over MIDI, the round trip
// of random panels, and coverage: the records of preset i laid over preset j
// give preset i's buses, for every pair (a field load() sets but the records
// miss would show; LEGATO is not on a bus and is compared itself). raw
// handles MIDI in the MIDI threads, so a saved preset, a save and a restore
// wait for tick(): the MIDI handler then writes nothing but the request.
struct RawPub {
    pstest::Snap<RawBus> r;
    pstest::Snap<Bus> b;
    bool legato;
    void take(const RawCtl &x) { r.take(rawbus()); b.take(bus()); legato = x.legato; }
    bool same(const RawCtl &x) const { return r.same(rawbus()) && b.same(bus()) && legato == x.legato; }
};
static void lock(int v) { c.midi(0xBF, 52, (uint8_t)v); }
static void select_(int v) { c.midi(0xBF, 51, (uint8_t)v); }
static uint8_t top_pad_note(int k) { return (uint8_t)(k < 4 ? 40 + k : 44 + k); }
static void top_pad(int k) { c.midi(0x99, top_pad_note(k), 100); c.midi(0x89, top_pad_note(k), 0); c.tick(); c.publish(); }
// The MIDI handler on message (s, d1, d2) changes nothing but the request
// and the gesture: what a preempting tick() could publish stays as it was.
static bool midi_writes_only_request(uint8_t s, uint8_t d1, uint8_t d2) {
    static uint8_t before[sizeof(RawCtl)];
    memcpy(before, &c, sizeof c);
    c.midi(s, d1, d2);
    const uint8_t req = c.ps_req;
    const PsGesture g = c.psg;
    memcpy(&c.psg, before + offsetof(RawCtl, psg), sizeof c.psg);
    c.ps_req = before[offsetof(RawCtl, ps_req)];
    const bool same = memcmp(before, &c, sizeof c) == 0;
    c.ps_req = req;
    c.psg = g;
    return same;
}
static void test_saved_presets() {
    pstest::ready();
    c.init();
    const uint32_t nrec = pstest::record_bytes(c);
    CHECK(nrec <= kPsSlotBytes - 2, "raw records %u bytes, slot %u", nrec, kPsSlotBytes - 2);
    std::printf("raw saved preset: %u bytes of records\n", nrec);
    RawPub want;
    uint8_t buf[kPsSlotBytes];
    for (int i = 0; i < kNumRawPresets; i++)
        for (int j = 0; j < kNumRawPresets; j++) {
            c.apply_preset(i);
            c.publish();
            want.take(c);
            const PsReader r = pstest::records(c, buf, sizeof buf);
            c.apply_preset(j);
            c.recall_fields(r);
            c.publish();
            CHECK(want.same(c), "preset %d's records over preset %d: another bus", i + 1, j + 1);
        }
    // random panels: save with the gesture, play another preset, recall
    uint32_t seed = 77;
    auto rnd = [&seed]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; };
    static const uint8_t cc16s[] = {102, 103, 74, 77};  // VCO1 wave, dice, Undo (not Click: a tapped rate is not saved)
    int bad = 0, bad_midi = 0;
    for (int it = 0; it < 300; it++) {
        for (int m = 0; m < 12; m++) {
            const uint32_t x = rnd() % 5, v = rnd() % 128;
            if (x == 0) c.midi(0xB0, (uint8_t)(21 + rnd() % 8), (uint8_t)v);        // SOUND
            else if (x == 1) c.midi(0xB0, (uint8_t)(41 + rnd() % 8), (uint8_t)v);   // MOD
            else if (x == 2) c.midi(0xB0, (uint8_t)(51 + rnd() % 8), (uint8_t)v);   // FX
            else if (x == 3) c.midi(0xB0, (uint8_t)(rnd() % 2 ? 71 + rnd() % 8 : 11 + rnd() % 8), (uint8_t)v);  // faders, buttons 1-8
            else { c.ticks += 977; c.midi(0xBF, cc16s[rnd() % 4], 127); }
            c.tick();
        }
        const int k = (int)(rnd() % 8), j = (int)((k + 1 + rnd() % 7) % 8);
        c.publish();
        want.take(c);
        const uint32_t w0 = pstore().want;
        lock(127);
        if (!midi_writes_only_request(0x99, top_pad_note(k), 100) || pstore().want != w0) bad_midi++;
        c.midi(0x89, top_pad_note(k), 0);
        c.tick(); c.publish();
        lock(0);
        if (!want.same(c) || c.preset != k || pstore().want != w0 + 1 || !ps_saved(k)) bad++;
        top_pad(j);
        if (!midi_writes_only_request(0x99, top_pad_note(k), 100)) bad_midi++;  // saved: deferred whole
        c.midi(0x89, top_pad_note(k), 0);
        c.tick(); c.publish();
        if (!want.same(c) || c.preset != k) bad++;
    }
    CHECK(bad == 0, "random panels: %d of 300 saves or recalls differ", bad);
    CHECK(bad_midi == 0, "random panels: the MIDI handler wrote the panel %d times", bad_midi);
    // a released Lock, and one held over 3 s, recall instead
    const uint32_t w0 = pstore().want;
    lock(127); lock(0); top_pad(2);
    CHECK(pstore().want == w0 && c.preset == 2, "a released Lock saved");
    lock(127);
    for (uint32_t t = 0; t <= kPsArmTicks + 1; t++) c.tick();
    top_pad(3);
    CHECK(pstore().want == w0 && c.preset == 3, "Lock armed after 3 s");
    // Select + pad: the built-in back, and heard at once
    RawPub builtin;
    pstest::absent();
    c.init();
    c.apply_preset(4);
    c.publish();
    builtin.take(c);
    pstest::ready();
    c.init();
    c.midi(0xB0, 27, 5); c.tick();     // SOUND knob 7 (LPF cutoff) jumps at power-on
    lock(127); top_pad(4); lock(0); c.tick();
    CHECK(ps_saved(4), "slot 5 not saved");
    top_pad(0);
    select_(127);
    CHECK(midi_writes_only_request(0x99, top_pad_note(4), 100), "Select + pad: the MIDI handler wrote the panel");
    c.tick(); c.publish();
    select_(0);
    CHECK(!ps_saved(4) && builtin.same(c) && c.preset == 4, "Select + pad: not the built-in");
    // power-on, Undo and NEXT PRESET recall a saved preset 1
    c.midi(0xB0, 27, 9); c.tick();
    lock(127); top_pad(0); lock(0); c.tick();
    c.publish();
    want.take(c);
    c.init();
    CHECK(want.same(c), "power-on is not the saved preset 1");
    top_pad(5);
    cc16(77); c.tick(); c.publish();
    CHECK(want.same(c) && c.preset == 0, "Undo is not the saved preset 1");
    top_pad(7);
    c.midi(0xB0, 19, 127); c.tick(); c.publish();  // fader button 9: next preset, 8 -> 1
    CHECK(want.same(c) && c.preset == 0, "NEXT PRESET is not the saved preset 1");
    // no store: the gesture does nothing
    pstest::absent();
    c.init();
    c.publish();
    want.take(c);
    lock(127); top_pad(6); lock(0); c.tick(); c.publish();
    CHECK(want.same(c) && c.preset == 0 && !ps_saved(6), "without a store the gesture acted");
    pstest::absent();
}

int main() {
    test_keys();
    test_mapping();
    test_panel();
    test_saved_presets();
    test_diode_table();
    test_raw_G();
    test_filter_linear();
    test_self_oscillation();
    test_forward_distortion();
    test_solver();
    test_halfband();
    test_oscillators();
    test_envelopes();
    test_pitch_eg1();
    test_voice_bounds();
    test_raw_input();
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("raw: all tests passed\n");
    return 0;
}
