// Host tests for the quartet voice (lib/quartet_voice.h). make test
//
// Exact results where there are any: q_g against tan; the four stage gains
// against direct division; the linearised low-pass (c -> 0, L -> inf)
// against the bilinear transform of the analog ladder, and its
// self-oscillation threshold k = 4. Measured and printed: self-oscillation
// frequency and level, the Newton solve's error, the distance of the
// lag-one stage gains from the exact implicit trapezoidal solve, aliasing,
// envelope timing, LFO/S&H behaviour, and bounds over random settings.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>

#include "../lib/quartet_ctl.h"
#include "click_metric.h"
#include "preset_test.h"
#include "quartet_set1.h"

using namespace freak;

// The reference model (OtaLadder, the full four-stage OTA solve) keeps the
// feedback its tests were written for; the board filter uses kQResMax.
const float kQResRef = 4.6f;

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
static const double kFs = 48000.0;

// Amplitude of the component at f in x[n0..n1), by least squares on sin, cos.
static double amp_at(const std::vector<float> &x, size_t n0, size_t n1, double f) {
    double ss = 0, cc = 0, sc = 0, xs = 0, xc = 0;
    for (size_t n = n0; n < n1; n++) {
        const double s = std::sin(2 * kPiD * f * n / kFs), c = std::cos(2 * kPiD * f * n / kFs);
        ss += s * s; cc += c * c; sc += s * c; xs += x[n] * s; xc += x[n] * c;
    }
    const double det = ss * cc - sc * sc;
    const double a = (xs * cc - xc * sc) / det, b = (xc * ss - xs * sc) / det;
    return std::sqrt(a * a + b * b);
}

// Frequency from upward zero crossings (linearly interpolated) in x[n0..n1).
static double freq_zc(const std::vector<float> &x, size_t n0, size_t n1) {
    double first = -1, last = -1;
    int count = 0;
    for (size_t n = n0 + 1; n < n1; n++) {
        if (x[n - 1] < 0 && x[n] >= 0) {
            const double t = (n - 1) + x[n - 1] / (x[n - 1] - x[n]);
            if (first < 0) first = t;
            last = t;
            count++;
        }
    }
    return count > 1 ? (count - 1) * kFs / (last - first) : 0;
}

static double peak(const std::vector<float> &x, size_t n0, size_t n1) {
    double p = 0;
    for (size_t n = n0; n < n1; n++) p = std::fmax(p, std::fabs(x[n]));
    return p;
}

// |H| of the linearised ladder: the bilinear one-pole (prewarped at fc)
// H1 = g (1 + z^-1) / ((1 + g) - (1 - g) z^-1), and H = H1^4 / (1 + k H1^4).
static double ladder_mag(double f, double fc, double k) {
    const double g = std::tan(kPiD * fc / kFs), w = 2 * kPiD * f / kFs;
    const double zr = std::cos(w), zi = -std::sin(w);  // z^-1
    const double nr = g * (1 + zr), ni = g * zi;
    const double dr = (1 + g) - (1 - g) * zr, di = -(1 - g) * zi;
    const double den = dr * dr + di * di;
    const double hr = (nr * dr + ni * di) / den, hi = (ni * dr - nr * di) / den;
    // H1^2, H1^4
    const double h2r = hr * hr - hi * hi, h2i = 2 * hr * hi;
    const double h4r = h2r * h2r - h2i * h2i, h4i = 2 * h2r * h2i;
    const double er = 1 + k * h4r, ei = k * h4i;
    return std::sqrt((h4r * h4r + h4i * h4i) / (er * er + ei * ei));
}

static void test_q_g() {
    double worst = 0;
    for (double fc = 5; fc <= kQMaxCut; fc *= 1.01) {
        const double want = std::tan(kPiD * fc / kFs);
        worst = std::fmax(worst, std::fabs(q_g((float)fc) / want - 1));
    }
    std::printf("q_g: max relative error %.2e (bound 8e-9 + float rounding)\n", worst);
    CHECK(worst < 1e-6, "q_g relative error %.2e", worst);
}

static void test_tanh() {
    double worst = 0, prev = -2;
    bool mono = true, odd = true, sig = true;
    for (int i = -6000; i <= 6000; i++) {
        const float z = i * 0.001f;
        const double t = q_tanh(z);
        worst = std::fmax(worst, std::fabs(t - std::tanh((double)z)));
        if (t < prev - 2.5e-7) mono = false;  // 2 ulp near 1: float rounding
        prev = t;
        if (std::fabs(q_tanh(-z) + t) > 1e-7) odd = false;
        float N, D;
        q_sigma(z, N, D);
        const double s = N / D;
        if (!(s > 0 && s <= 1 + 1e-7)) sig = false;
        if (z != 0 && std::fabs(s - t / z) > 1e-6) sig = false;
    }
    std::printf("tanh stand-in: max |T - tanh| %.4f\n", worst);
    CHECK(mono && odd, "T not odd and nondecreasing");
    CHECK(sig, "sigma = T(z)/z not in (0, 1] or not N/D");
    CHECK(worst < 0.03, "T far from tanh: %.4f", worst);
}

// gains(): one division for four stages, against a_i/(D_i + a_i) directly.
static void test_gains() {
    OtaLadder f;
    f.init();
    srand(7);
    double worst = 0;
    for (int t = 0; t < 10000; t++) {
        f.z1 = (rand() / (float)RAND_MAX - 0.5f) * 10;
        f.z2 = (rand() / (float)RAND_MAX - 0.5f) * 10;
        f.z3 = (rand() / (float)RAND_MAX - 0.5f) * 1;
        f.z4 = (rand() / (float)RAND_MAX - 0.5f) * 0.1f;
        const float g = q_g(5 + 19995 * (rand() / (float)RAND_MAX));
        float G[4], Gm, S;
        f.gains(g, f.z1, f.z2, f.z3, f.z4, G, Gm, S);
        const float z[4] = {f.z1, f.z2, f.z3, f.z4};
        double prod = 1;
        for (int i = 0; i < 4; i++) {
            float N, D;
            q_sigma(z[i], N, D);
            const double want = (double)g * N / (D + (double)g * N);
            worst = std::fmax(worst, std::fabs(G[i] / want - 1));
            prod *= want;
        }
        worst = std::fmax(worst, std::fabs(Gm / prod - 1));
    }
    std::printf("stage gains: max relative error %.2e\n", worst);
    CHECK(worst < 2e-6, "stage gains relative error %.2e", worst);
}

static void linearise(OtaLadder &f) {
    f.init();
    f.c = 1e-6f;   // sigma = 1 - O(c^2)
    f.lim = 1e6f;  // F(y) = k y - O(1/lim^2)
}

static void test_ladder_linear() {
    double worst = 0;
    for (double fc : {200.0, 2000.0, 12000.0})
        for (double k : {0.0, 1.0, 2.0, 3.0, 3.8})
            for (double r : {0.25, 0.5, 1.0, 2.0, 4.0}) {
                const double f = r * fc;
                if (f > 20000) continue;
                OtaLadder lf;
                linearise(lf);
                lf.set_k((float)k);
                const float g = q_g((float)fc);
                const int n = 72000;
                std::vector<float> y(n);
                for (int i = 0; i < n; i++)
                    y[i] = lf.process(0.01f * (float)std::sin(2 * kPiD * f * i / kFs), g);
                const double got = amp_at(y, 48000, n, f) / 0.01, want = ladder_mag(f, fc, k);
                worst = std::fmax(worst, std::fabs(got / want - 1));
                CHECK(std::fabs(got / want - 1) < 2e-3, "linear |H| fc %.0f k %.1f f %.0f: %.5f vs %.5f",
                      fc, k, f, got, want);
            }
    std::printf("linearised low-pass vs bilinear ladder: max relative |H| error %.2e\n", worst);
}

// Linearised: k = 4 is the exact threshold (the bilinear map keeps the
// analog stability boundary). Below it a kick dies out, above it grows.
static void test_threshold() {
    for (double k : {3.95, 4.05}) {
        OtaLadder lf;
        linearise(lf);
        lf.set_k((float)k);
        const float g = q_g(1000);
        std::vector<float> y(96000);
        for (int i = 0; i < 96000; i++) y[i] = lf.process(i == 0 ? 1e-3f : 0.0f, g);
        const double a = peak(y, 4800, 9600), b = peak(y, 86400, 96000);
        CHECK(k < 4 ? b < 0.5 * a : b > 2 * a, "k %.2f: peak %.3g then %.3g", k, a, b);
    }
}

// The full model at RESONANCE 1 (k = kQResRef): it settles to a steady
// oscillation; its frequency falls below fc as the stages saturate.
static void test_self_oscillation() {
    std::printf("self-oscillation at k %.1f (c %.1f, L %.1f):", kQResRef, kQOta, kQLim);
    for (double fc : {100.0, 440.0, 1000.0, 4000.0, 10000.0}) {
        OtaLadder f;
        f.init();
        f.set_k(kQResRef);
        const float g = q_g((float)fc);
        const int n = 144000;
        std::vector<float> y(n);
        for (int i = 0; i < n; i++) y[i] = f.process(i == 0 ? 0.1f : 0.0f, g);
        const double fr = freq_zc(y, 96000, n), p1 = peak(y, 96000, 120000), p2 = peak(y, 120000, n);
        std::printf(" %.0f Hz -> %.3f fc peak %.2f;", fc, fr / fc, p2);
        CHECK(fr / fc > 0.8 && fr / fc < 1.01, "fc %.0f: oscillates at %.3f fc", fc, fr / fc);
        CHECK(p2 > 0.2 && p2 < 0.8, "fc %.0f: peak %.3f", fc, p2);
        CHECK(std::fabs(p1 / p2 - 1) < 0.02, "fc %.0f: not steady (%.3f, %.3f)", fc, p1, p2);
    }
    std::printf("\n");
}

// A voice-like input: saw 0.5 + sub 0.4 (dt for C3 by default).
struct SawSub {
    float p = 0, ss = 1, dt, idt;
    explicit SawSub(double hz = 130.81) : dt((float)(hz / kFs)), idt(1 / dt) {}
    float next() {
        const float v = kQLvlWave * q_saw(p, idt) + kQLvlSub * ss;
        p += dt;
        if (p >= 1) { p -= 1; ss = -ss; }
        return v;
    }
};

// The solve's error: at every sample of a saw through a swept cutoff at
// full resonance, n Newton steps against a converged root (double), in y.
static void test_solver() {
    double worst[3] = {0, 0, 0};
    for (float drive : {1.0f, 2.0f}) {  // the voice's level, and twice it
        OtaLadder f;
        f.init();
        f.set_k(kQResRef);
        SawSub src;
        const int n = 4 * 48000;
        for (int i = 0; i < n; i++) {
            const double t = (double)i / n;
            const float g = q_g((float)(50 * std::pow(360.0, t < 0.5 ? 2 * t : 2 - 2 * t)));  // 50 Hz .. 18 kHz .. 50 Hz
            const float x = drive * src.next();
            float e[4], w0;
            f.predict(x, g, e, w0);
            float G[4], Gm, S;
            f.gains(g, e[0], e[1], e[2], e[3], G, Gm, S);
            const double A = (double)Gm * x + S;
            // converged root of y + Gm F(y) = A
            double y = A;
            for (int it = 0; it < 60; it++) {
                const double z = kQResRef * y / f.lim;
                const double F = z >= 1 ? 2.0 / 3 : (z <= -1 ? -2.0 / 3 : z - z * z * z / 3);
                const double Fd = (z >= 1 || z <= -1) ? 0 : 1 - z * z;
                y -= (y + Gm * f.lim * F - A) / (1 + Gm * kQResRef * Fd);
            }
            for (int s = 0; s < 3; s++) {
                const float w = OtaLadder::solve(w0, f.kl * (Gm * x + S), kQResRef * Gm, s);
                worst[s] = std::fmax(worst[s], std::fabs(f.lk * w - y));
            }
            f.process(x, g);
        }
    }
    std::printf("solve error in y (max over a swept saw, k %.1f, 1x and 2x level): corrector from the predictor: start %.1e, +1 Newton %.1e, +2 %.1e (kQNewton = %d)\n",
                kQResRef, worst[0], worst[1], worst[2], kQNewton);
    CHECK(worst[kQNewton] < 5e-5, "solve error %.2e", worst[kQNewton]);
}

// The exact implicit trapezoidal solve of the same model, in double. Per
// stage y = s + (g/c) T(c (v - y)): the residual is increasing in y
// (slope 1 + g T' >= 1) with the root in [s - g/c, s + g/c] since |T| <= 1;
// Newton safeguarded by bisection. Then y4 = cascade(x - F(y4)): cascade is
// nondecreasing in its input and F nondecreasing, so y4 - cascade(x - F(y4))
// is increasing; regula falsi (Illinois) on [-40, 40].
struct RefLadder {
    double s[4] = {0, 0, 0, 0};
    double c = kQOta, L = kQLim;
    static double T(double z) {
        if (z >= 3) return 1;
        if (z <= -3) return -1;
        return z * (27 + z * z) / (27 + 9 * z * z);
    }
    static double Td(double z) {
        if (z >= 3 || z <= -3) return 0;
        const double a = z * z - 9, b = 27 + 9 * z * z;
        return 9 * a * a / (b * b);
    }
    double F(double y, double k) const {
        const double z = k * y / L;
        return z >= 1 ? L * 2 / 3 : (z <= -1 ? -L * 2 / 3 : L * (z - z * z * z / 3));
    }
    double stage(double v, double st, double g) const {
        double lo = st - g / c, hi = st + g / c;
        double y = (g * v + st) / (1 + g);  // the linear stage's answer
        if (!(y > lo && y < hi)) y = 0.5 * (lo + hi);
        for (int i = 0; i < 60; i++) {
            const double r = y - st - (g / c) * T(c * (v - y));
            if (r > 0) hi = y; else lo = y;
            if (std::fabs(r) < 1e-15 || hi - lo < 1e-15) break;
            double yn = y - r / (1 + g * Td(c * (v - y)));
            if (!(yn > lo && yn < hi)) yn = 0.5 * (lo + hi);
            y = yn;
        }
        return y;
    }
    double cascade(double u, double g, double ys[4]) const {
        double v = u;
        for (int i = 0; i < 4; i++) v = ys[i] = stage(v, s[i], g);
        return v;
    }
    double process(double x, double g, double k) {
        double ys[4];
        double a = -40, b = 40;
        double fa = a - cascade(x - F(a, k), g, ys), fb = b - cascade(x - F(b, k), g, ys);
        int side = 0;
        double m = 0;
        for (int i = 0; i < 200; i++) {
            m = (a * fb - b * fa) / (fb - fa);
            const double fm = m - cascade(x - F(m, k), g, ys);
            if (std::fabs(fm) < 1e-13 || b - a < 1e-13) break;
            if (fm > 0) { b = m; fb = fm; if (side == 1) fa *= 0.5; side = 1; }
            else { a = m; fa = fm; if (side == -1) fb *= 0.5; side = -1; }
        }
        cascade(x - F(m, k), g, ys);
        for (int i = 0; i < 4; i++) s[i] = 2 * ys[i] - s[i];
        return ys[3];
    }
};

// Below self-oscillation the waveforms are compared; at RESONANCE 1 the
// oscillation's frequency and level (two self-oscillating runs drift apart
// in phase, so their waveforms are not comparable).
static void test_lag_vs_implicit() {
    std::printf("predictor-corrector vs the exact implicit solve (saw + sub, C3; rms difference / rms):\n");
    for (double k : {0.0, 3.0})
        for (double fc : {300.0, 2000.0, 8000.0}) {
            OtaLadder f, lin;
            f.init();
            lin.init();
            lin.c = 1e-6f;  // the stages linear, the limiter kept
            f.set_k((float)k);
            lin.set_k((float)k);
            RefLadder ref;
            SawSub a;
            const float g = q_g((float)fc);
            const int n = 9600;
            double d2 = 0, dl2 = 0, r2 = 0;
            for (int i = 0; i < n; i++) {
                const float x = a.next();
                const double yr = ref.process(x, g, k);
                const double yf = f.process(x, g), yl = lin.process(x, g);
                if (i >= n / 2) { d2 += (yf - yr) * (yf - yr); dl2 += (yl - yr) * (yl - yr); r2 += yr * yr; }
            }
            const double lag = std::sqrt(d2 / r2), nl = std::sqrt(dl2 / r2);
            std::printf("  k %.1f fc %4.0f: pred-corr %.4f; linear stages %.4f\n", k, fc, lag, nl);
            CHECK(lag < 0.005, "k %.1f fc %.0f: pred-corr %.4f rms from the exact solve (nonlinearity %.4f)", k, fc, lag, nl);
        }
    std::printf("  self-oscillation at k %.1f, pred-corr / implicit:", kQResRef);
    for (double fc : {300.0, 1000.0, 4000.0, 10000.0}) {
        OtaLadder f;
        f.init();
        f.set_k(kQResRef);
        RefLadder ref;
        const float g = q_g((float)fc);
        const int n = 48000;
        std::vector<float> yf(n), yr(n);
        for (int i = 0; i < n; i++) {
            const float x = i == 0 ? 0.1f : 0.0f;
            yf[i] = f.process(x, g);
            yr[i] = (float)ref.process(x, g, kQResRef);
        }
        const double ff = freq_zc(yf, 24000, n), fr = freq_zc(yr, 24000, n);
        const double pf = peak(yf, 24000, n), pr = peak(yr, 24000, n);
        std::printf(" %.0f Hz: f %.3f/%.3f fc, peak %.3f/%.3f;", fc, ff / fc, fr / fc, pf, pr);
        CHECK(std::fabs(ff / fr - 1) < 0.03, "fc %.0f: pred-corr oscillates at %.4g Hz, implicit at %.4g Hz", fc, ff, fr);
        CHECK(std::fabs(pf / pr - 1) < 0.15, "fc %.0f: pred-corr peak %.3f, implicit %.3f", fc, pf, pr);
    }
    std::printf("\n");
}

// In-place radix-2 FFT (n a power of 2), for the alias measure.
static void fft(std::vector<double> &re, std::vector<double> &im) {
    const size_t n = re.size();
    for (size_t i = 1, j = 0; i < n; i++) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double a = -2 * kPiD / len;
        for (size_t i = 0; i < n; i += len)
            for (size_t k = 0; k < len / 2; k++) {
                const double wr = std::cos(a * k), wi = std::sin(a * k);
                const double xr = re[i + k + len / 2] * wr - im[i + k + len / 2] * wi;
                const double xi = re[i + k + len / 2] * wi + im[i + k + len / 2] * wr;
                re[i + k + len / 2] = re[i + k] - xr;
                im[i + k + len / 2] = im[i + k] - xi;
                re[i + k] += xr;
                im[i + k] += xi;
            }
    }
}


// The board's low-pass (Ladder4, linear stages + limiter): the exact linear
// response with the limiter out of reach, the threshold k = 4, the
// self-oscillation at fc, the solve's error, and its distance from the
// full model (what dropping the stage saturation changes).
static void test_ladder4() {
    double worst = 0;
    for (double fc : {200.0, 2000.0, 12000.0})
        for (double k : {0.0, 2.0, 3.8})
            for (double r : {0.25, 1.0, 4.0}) {
                const double f = r * fc;
                if (f > 20000) continue;
                Ladder4 lf;
                lf.init();
                lf.lim = 1e6f;
                lf.set_k((float)k);
                const float G = q_G((float)fc);
                const int n = 72000;
                std::vector<float> y(n);
                for (int i = 0; i < n; i++) y[i] = lf.process(0.01f * (float)std::sin(2 * kPiD * f * i / kFs), G);
                const double got = amp_at(y, 48000, n, f) / 0.01, want = ladder_mag(f, fc, k);
                worst = std::fmax(worst, std::fabs(got / want - 1));
            }
    std::printf("Ladder4: linear |H| vs bilinear ladder, max relative error %.2e\n", worst);
    CHECK(worst < 2e-3, "Ladder4 linear response error %.2e", worst);
    for (double k : {3.95, 4.05}) {
        Ladder4 lf;
        lf.init();
        lf.lim = 1e6f;
        lf.set_k((float)k);
        std::vector<float> y(96000);
        for (int i = 0; i < 96000; i++) y[i] = lf.process(i == 0 ? 1e-3f : 0.0f, q_G(1000));
        const double a = peak(y, 4800, 9600), b = peak(y, 86400, 96000);
        CHECK(k < 4 ? b < 0.5 * a : b > 2 * a, "Ladder4 k %.2f: peak %.3g then %.3g", k, a, b);
    }
    std::printf("Ladder4 self-oscillation at k %.1f:", kQResMax);
    for (double fc : {100.0, 440.0, 1000.0, 4000.0, 10000.0}) {
        Ladder4 lf;
        lf.init();
        lf.set_k(kQResMax);
        const int n = 96000;
        std::vector<float> y(n);
        for (int i = 0; i < n; i++) y[i] = lf.process(i == 0 ? 0.1f : 0.0f, q_G((float)fc));
        const double fr = freq_zc(y, 48000, n), p1 = peak(y, 48000, 72000), p2 = peak(y, 72000, n);
        std::printf(" %.0f Hz -> %.4f fc peak %.3f;", fc, fr / fc, p2);
        CHECK(std::fabs(fr / fc - 1) < 1e-3, "Ladder4 fc %.0f: oscillates at %.4f fc", fc, fr / fc);
        CHECK(std::fabs(p1 / p2 - 1) < 0.02 && p2 > 0.3 && p2 < 0.7, "Ladder4 fc %.0f: peak %.3f / %.3f", fc, p1, p2);
    }
    std::printf("\n");
    // solve error, swept saw at full resonance, 1x and 2x level
    double err[3] = {0, 0, 0};
    for (float drive : {1.0f, 2.0f}) {
        Ladder4 lf;
        lf.init();
        lf.set_k(kQResMax);
        SawSub src;
        const int n = 4 * 48000;
        for (int i = 0; i < n; i++) {
            const double t = (double)i / n;
            const float G = q_G((float)(50 * std::pow(360.0, t < 0.5 ? 2 * t : 2 - 2 * t)));
            const float x = drive * src.next();
            const float H = 1 - G, Gm = G * G * G * G;
            const float S = H * (((lf.s1 * G + lf.s2) * G + lf.s3) * G + lf.s4);
            const double A = (double)Gm * x + S;
            double y = A;
            for (int it = 0; it < 60; it++) {
                const double z = kQResMax * y / lf.lim;
                const double F = z >= 1 ? 2.0 / 3 : (z <= -1 ? -2.0 / 3 : z - z * z * z / 3);
                const double Fd = (z >= 1 || z <= -1) ? 0 : 1 - z * z;
                y -= (y + Gm * lf.lim * F - A) / (1 + Gm * kQResMax * Fd);
            }
            for (int s = 0; s < 3; s++)
                err[s] = std::fmax(err[s], std::fabs(lf.lim / kQResMax * OtaLadder::solve(lf.w, lf.kl * (Gm * x + S), kQResMax * Gm, s) - y));
            lf.process(x, G);
        }
    }
    std::printf("Ladder4 solve error in y: start %.1e, +1 Newton %.1e, +2 %.1e (kQNewton = %d)\n", err[0], err[1], err[2], kQNewton);
    CHECK(err[kQNewton] < 5e-4, "Ladder4 solve error %.2e", err[kQNewton]);
    // what dropping the stage saturation changes (rms difference / rms from the full model)
    std::printf("Ladder4 vs the full model (OtaLadder), saw + sub at C3:");
    for (double k : {0.0, 3.0})
        for (double fc : {300.0, 2000.0, 8000.0}) {
            Ladder4 a;
            a.init();
            a.set_k((float)k);
            OtaLadder b;
            b.init();
            b.set_k((float)k);
            SawSub src;
            double d2 = 0, r2 = 0;
            for (int i = 0; i < 9600; i++) {
                const float x = src.next();
                const double ya = a.process(x, q_G((float)fc)), yb = b.process(x, q_g((float)fc));
                if (i >= 4800) { d2 += (ya - yb) * (ya - yb); r2 += yb * yb; }
            }
            std::printf(" k%.0f/%.0f Hz %.3f;", k, fc, std::sqrt(d2 / r2));
        }
    std::printf("\n");
}

// Alias-to-signal ratio (dB) to 20 kHz of a waveform at f0, rendered at
// 48 kHz: energy outside +-6 bins of the harmonics of f0, Blackman-Harris.
static double alias_db(const std::vector<float> &y, double f0) {
    const int n = 16384;
    std::vector<double> re(n), im(n, 0.0);
    for (int i = 0; i < n; i++) {
        const double t = 2 * kPiD * i / (n - 1);
        const double w = 0.35875 - 0.48829 * std::cos(t) + 0.14128 * std::cos(2 * t) - 0.01168 * std::cos(3 * t);
        re[i] = w * y[2000 + i];
    }
    fft(re, im);
    double sig = 0, alias = 0;
    for (int b = 1; b * kFs / n < 20000; b++) {
        const double pw = re[b] * re[b] + im[b] * im[b], f = b * kFs / n;
        const double h = f / f0, dist = std::fabs(h - std::round(h)) * f0 / (kFs / n);
        if (dist <= 6 && std::round(h) >= 1) sig += pw;
        else alias += pw;
    }
    return 10 * std::log10(alias / sig);
}

// The board's low-pass since 2026-12-05 (OtaCascade, lib/ladder_nl.h:
// stage 1 an OTA solved with the limited feedback, stages 2-4 linear).
// Exact: the linear limit (c -> 0, L -> inf) against the bilinear ladder,
// and its threshold k = 4. Measured: self-oscillation at RESONANCE 1 on
// its cutoff (kQCal) within 1 % from 100 Hz to 8 kHz, its level rising with
// RESONANCE, the Newton solve against a bisection root, the slew of a loud
// saw at low cutoffs (its distance from the linear stages), aliasing of a
// loud sine, and bounds under a huge input.
static double ota_root(const OtaCascade &f, double x, double g, double G) {
    const double H = 1 - G, G3 = G * G * G, B = H * ((G * (double)f.s2 + f.s3) * G + f.s4);
    auto ff = [](double z) { return z >= 1 ? 2.0 / 3 : (z <= -1 ? -2.0 / 3 : z - z * z * z / 3); };
    double lo = f.s1 - g / f.c, hi = f.s1 + g / f.c, y = 0;
    for (int it = 0; it < 200; it++) {
        y = 0.5 * (lo + hi);
        const double w = f.k / f.lim * (G3 * y + B), z = f.c * (x - f.lim * ff(w) - y);
        if (y - f.s1 - g / f.c * ff(z) > 0) hi = y; else lo = y;
    }
    return y;
}
static void test_ota_cascade() {
    // linear limit, uncalibrated coefficients
    double worst = 0;
    for (double fc : {200.0, 2000.0, 12000.0})
        for (double k : {0.0, 2.0, 3.8})
            for (double r : {0.25, 1.0, 4.0}) {
                const double f = r * fc;
                if (f > 20000) continue;
                OtaCascade lf;
                lf.init(1e-4f, 1e6f);
                lf.set_k((float)k);
                const float g = q_g((float)fc), G = q_G((float)fc);
                const int n = 72000;
                std::vector<float> y(n);
                for (int i = 0; i < n; i++) y[i] = lf.process(0.01f * (float)std::sin(2 * kPiD * f * i / kFs), g, G);
                worst = std::fmax(worst, std::fabs(amp_at(y, 48000, n, f) / 0.01 / ladder_mag(f, fc, k) - 1));
            }
    std::printf("OtaCascade: linear |H| vs bilinear ladder, max relative error %.2e\n", worst);
    CHECK(worst < 2e-3, "OtaCascade linear response error %.2e", worst);
    for (double k : {3.95, 4.05}) {
        OtaCascade lf;
        lf.init(1e-4f, 1e6f);
        lf.set_k((float)k);
        std::vector<float> y(96000);
        for (int i = 0; i < 96000; i++) y[i] = lf.process(i == 0 ? 1e-3f : 0.0f, q_g(1000), q_G(1000));
        const double a = peak(y, 4800, 9600), b = peak(y, 86400, 96000);
        CHECK(k < 4 ? b < 0.5 * a : b > 2 * a, "OtaCascade k %.2f: peak %.3g then %.3g", k, a, b);
    }
    // self-oscillation at RESONANCE 1 with the board's calibrated coefficients
    std::printf("OtaCascade self-oscillation at RESONANCE 1 (k %.2f, c %.2f, L %.1f, kQCal %.4f):", kQResMax, kQDrive, kQFbLim, kQCal);
    for (double fc : {100.0, 440.0, 1000.0, 4000.0, 8000.0, 14000.0}) {
        OtaCascade lf;
        lf.init(kQDrive, kQFbLim);
        lf.set_k(kQResMax);
        float g, G;
        q_gG((float)fc, g, G);
        const int n = 96000;
        std::vector<float> y(n);
        for (int i = 0; i < n; i++) y[i] = lf.process(i == 0 ? 0.1f : 0.0f, g, G);
        const double fr = freq_zc(y, 48000, n), p1 = peak(y, 48000, 72000), p2 = peak(y, 72000, n);
        std::printf(" %.0f Hz -> %.4f fc peak %.3f;", fc, fr / fc, p2);
        if (fc <= 8000) CHECK(std::fabs(fr / fc - 1) < 0.01, "OtaCascade fc %.0f: oscillates at %.4f fc", fc, fr / fc);
        CHECK(std::fabs(p1 / p2 - 1) < 0.02 && p2 > 0.2 && p2 < 0.6, "OtaCascade fc %.0f: peak %.3f / %.3f", fc, p1, p2);
    }
    std::printf("\n");
    // the level and pitch with RESONANCE (onset at 0.75)
    std::printf("OtaCascade at 1 kHz by RESONANCE:");
    double last = 0;
    for (double res : {0.8, 0.9, 1.0}) {
        OtaCascade lf;
        lf.init(kQDrive, kQFbLim);
        lf.set_k((float)(kQResMax * res));
        float g, G;
        q_gG(1000, g, G);
        const int n = 96000;
        std::vector<float> y(n);
        for (int i = 0; i < n; i++) y[i] = lf.process(i == 0 ? 0.1f : 0.0f, g, G);
        const double fr = freq_zc(y, 48000, n), p = peak(y, 72000, n);
        std::printf(" %.1f: %.4f fc peak %.3f;", res, fr / 1000, p);
        CHECK(p > last, "OtaCascade: level at RESONANCE %.1f (%.3f) not above the last (%.3f)", res, p, last);
        last = p;
    }
    std::printf("\n");
    // the solve against a bisection root: a swept saw + sub at RESONANCE 1, 1x and 2x
    double err = 0;
    for (float drive : {1.0f, 2.0f}) {
        OtaCascade lf;
        lf.init(kQDrive, kQFbLim);
        lf.set_k(kQResMax);
        SawSub src;
        const int n = 4 * 48000;
        for (int i = 0; i < n; i++) {
            const double t = (double)i / n;
            float g, G;
            q_gG((float)(50 * std::pow(360.0, t < 0.5 ? 2 * t : 2 - 2 * t)), g, G);
            const float x = drive * src.next();
            const double root = ota_root(lf, x, g, G);
            const float s1 = lf.s1;
            lf.process(x, g, G);
            err = std::fmax(err, std::fabs(0.5 * (lf.s1 + s1) - root));
        }
    }
    std::printf("OtaCascade solve: max |y1 - root| %.2e (kNlNewton = %d; isolated samples at saw edges)\n", err, kNlNewton);
    CHECK(err < 0.2, "OtaCascade solve error %.2e", err);
    // what that does to the output: the same filter with the exact root at
    // every sample (bisection, double), a swept saw + sub at 1x
    std::printf("OtaCascade vs the exact-root filter, output rms difference / rms:");
    for (double kk : {0.0, 3.0, (double)kQResMax}) {
        OtaCascade lf;
        lf.init(kQDrive, kQFbLim);
        lf.set_k((float)kk);
        OtaCascade ex = lf;  // its states, advanced with the exact root
        double es[4] = {0, 0, 0, 0};
        SawSub src;
        double d2 = 0, r2 = 0;
        const int n = 2 * 48000;
        for (int i = 0; i < n; i++) {
            const double t = (double)i / n;
            float g, G;
            q_gG((float)(50 * std::pow(360.0, t < 0.5 ? 2 * t : 2 - 2 * t)), g, G);
            const float x = src.next();
            const double y = lf.process(x, g, G);
            ex.s1 = (float)es[0]; ex.s2 = (float)es[1]; ex.s3 = (float)es[2]; ex.s4 = (float)es[3];
            const double r = ota_root(ex, x, g, G), H = 1.0 - G;
            es[0] = 2 * r - es[0];
            const double y2 = G * r + H * es[1]; es[1] = 2 * y2 - es[1];
            const double y3 = G * y2 + H * es[2]; es[2] = 2 * y3 - es[2];
            const double y4 = G * y3 + H * es[3]; es[3] = 2 * y4 - es[3];
            d2 += (y - y4) * (y - y4);
            r2 += y4 * y4;
        }
        const double rel = std::sqrt(d2 / r2);
        std::printf(" k %.1f %.1e;", kk, rel);
        CHECK(rel < (kk < 4 ? 1e-4 : 5e-3), "OtaCascade k %.1f: output %.1e from the exact-root filter", kk, rel);
    }
    std::printf("\n");
    // the OTA's slew: a saw + sub (C3) through the stage-1 OTA vs linear stages
    std::printf("OtaCascade vs linear stages, saw + sub at C3 (rms difference / rms):");
    for (double k : {0.0, 3.0})
        for (double fc : {300.0, 2000.0, 8000.0}) {
            OtaCascade a, b;
            a.init(kQDrive, kQFbLim);
            b.init(1e-4f, kQFbLim);
            a.set_k((float)k);
            b.set_k((float)k);
            SawSub s;
            float g, G;
            q_gG((float)fc, g, G);
            double d2 = 0, r2 = 0;
            for (int i = 0; i < 9600; i++) {
                const float x = s.next();
                const double ya = a.process(x, g, G), yb = b.process(x, g, G);
                if (i >= 4800) { d2 += (ya - yb) * (ya - yb); r2 += yb * yb; }
            }
            std::printf(" k%.0f/%.0f Hz %.3f;", k, fc, std::sqrt(d2 / r2));
        }
    std::printf("\n");
    // aliasing: a sine of 4.1 kHz at 2x the voice's level, cutoff 16 kHz: power
    // off the harmonic grid below 20 kHz, relative to the fundamental
    {
        OtaCascade lf;
        lf.init(kQDrive, kQFbLim);
        float g, G;
        q_gG(16000, g, G);
        const int n = 65536;
        std::vector<double> re(n), im(n, 0.0);
        for (int i = 0; i < 2 * n; i++) {
            const float y = lf.process(2.0f * (float)std::sin(2 * kPiD * 4100.0 * i / kFs), g, G);
            if (i >= n) {
                const double w = 0.5 - 0.5 * std::cos(2 * kPiD * (i - n) / n);  // Hann
                re[i - n] = y * w;
            }
        }
        fft(re, im);
        double sig = 0, ali = 0;
        for (int b = 1; b < n / 2; b++) {
            const double f = (double)b * kFs / n, p = re[b] * re[b] + im[b] * im[b];
            if (f > 20000) continue;
            const double h = f / 4100.0, d = std::fabs(h - std::floor(h + 0.5));
            if (d * 4100.0 < 30.0) { if (std::floor(h + 0.5) == 1) sig += p; }
            else ali += p;
        }
        std::printf("OtaCascade aliasing, 4.1 kHz sine at 2x level: %.1f dB\n", 10 * std::log10(ali / sig));
        CHECK(ali / sig < 1e-4, "OtaCascade aliasing %.1f dB", 10 * std::log10(ali / sig));
    }
    // bounds: a huge input at RESONANCE 1, cutoff swept to the top
    {
        OtaCascade lf;
        lf.init(kQDrive, kQFbLim);
        lf.set_k(kQResMax);
        double pk = 0;
        for (int i = 0; i < 96000; i++) {
            float g, G;
            q_gG((float)(20 + 19980 * (i % 4800) / 4800.0), g, G);
            const float x = (i % 7 < 3 ? 1.0f : -1.0f) * 50.0f;
            const float y = lf.process(x, g, G);
            CHECK(std::isfinite(y), "OtaCascade: non-finite output");
            if (!std::isfinite(y)) break;
            pk = std::fmax(pk, std::fabs(y));
        }
        std::printf("OtaCascade, a +-50 square at RESONANCE 1, cutoff swept: max |y| %.1f\n", pk);
    }
}

static void test_oscillators() {
    // pulses: zero mean
    for (float w : {0.5f, 0.2f, 0.1f}) {
        const float dt = 311.13f / 48000.0f, idt = 1 / dt;
        double s = 0;
        float p = 0;
        for (int i = 0; i < 48000 * 3; i++) {
            s += q_pulse(p, w, idt);
            p += dt;
            if (p >= 1) p -= 1;
        }
        CHECK(std::fabs(s / (48000 * 3)) < 2e-3, "pulse w %.2f mean %.2e", w, s / (48000 * 3));
    }
    // the 4-point residual: +-1/2 at the step, continuous at |t| = 1, 0 at 2
    CHECK(std::fabs(q_blep4(-1e-7f) - 0.5f) < 1e-6 && std::fabs(q_blep4(1e-7f) + 0.5f) < 1e-6, "blep4 at 0");
    CHECK(std::fabs(q_blep4(0.99999f) - q_blep4(1.00001f)) < 1e-5 && std::fabs(q_blep4(1.99999f)) < 1e-6, "blep4 continuity");
    std::printf("saw aliasing (48 kHz, to 20 kHz):");
    for (double f0 : {261.63, 1046.5, 2093.0, 2793.83}) {  // C4, C6, C7, F7
        const float dt = (float)(f0 / kFs), idt = 1 / dt;
        std::vector<float> saw(20000), sq(20000), filt(20000);
        Ladder4 f;
        f.init();
        float p = 0;
        for (int i = 0; i < 20000; i++) {
            saw[i] = q_saw(p, idt);
            sq[i] = q_pulse(p, 0.5f, idt);
            filt[i] = f.process(kQLvlWave * saw[i], q_G(kQMaxCut));
            p += dt;
            if (p >= 1) p -= 1;
        }
        const double a = alias_db(saw, f0);
        std::printf(" %.0f Hz %.1f dB (square %.1f, through the open low-pass %.1f);", f0, a, alias_db(sq, f0), alias_db(filt, f0));
        CHECK(a < (f0 < 500 ? -55 : -46), "saw at %.0f Hz aliases at %.1f dB", f0, a);
    }
    std::printf("\n");

    // the BLAMP residual: Q' = q_blep4 (central differences off the
    // corner), Q(0) = 7/30, continuous at |t| = 1, 0 from |t| = 2, even
    double dworst = 0;
    for (float t = -1.95f; t < 1.95f; t += 0.01f) {
        if (std::fabs(t) < 0.02f) continue;
        const float h = 1e-3f;
        const double d = (q_blamp4(t + h) - q_blamp4(t - h)) / (2 * h);
        dworst = std::max(dworst, std::fabs(d - q_blep4(t)));
    }
    CHECK(dworst < 2e-3, "blamp4' differs from blep4 by %.2e", dworst);
    CHECK(std::fabs(q_blamp4(0) - 7.0f / 30) < 1e-7 && std::fabs(q_blamp4(0.5f) - q_blamp4(-0.5f)) < 1e-7, "blamp4 at 0 / not even");
    CHECK(std::fabs(q_blamp4(0.99999f) - q_blamp4(1.00001f)) < 1e-6 && std::fabs(q_blamp4(1.99999f)) < 1e-9, "blamp4 continuity");
    // triangle: zero mean, within +-1 (the corners are rounded inwards),
    // and it aliases less than the naive one
    std::printf("triangle aliasing (48 kHz, to 20 kHz), band-limited vs naive:");
    for (double f0 : {261.63, 1046.5, 2093.0, 2793.83}) {
        const float dt = (float)(f0 / kFs), idt = 1 / dt;
        std::vector<float> tri(20000), naive(20000);
        float p = 0;
        double s = 0, pk = 0;
        for (int i = 0; i < 20000; i++) {
            tri[i] = q_tri(p, dt, idt);
            naive[i] = 1 - 4 * std::fabs(p - 0.5f);
            s += tri[i];
            pk = std::max(pk, (double)std::fabs(tri[i]));
            p += dt;
            if (p >= 1) p -= 1;
        }
        const double a = alias_db(tri, f0), an = alias_db(naive, f0);
        std::printf(" %.0f Hz %.1f dB (naive %.1f);", f0, a, an);
        CHECK(std::fabs(s / 20000) < 2e-3, "triangle at %.0f Hz mean %.2e", f0, s / 20000);
        CHECK(pk <= 1.0 + 1e-4, "triangle at %.0f Hz peaks at %.4f", f0, pk);
        CHECK(a < an - 10, "triangle at %.0f Hz: %.1f dB, naive %.1f dB", f0, a, an);
    }
    std::printf("\n");
}

static QuartetParams base_params() {
    QuartetParams P = QuartetParams();
    P.wave = QW_SAW;
    P.pw = 0.5f;
    P.pwm = 0.0f;
    P.sub = 0;
    P.noise = false;
    P.range = 0;
    P.hp_hz = 10;
    P.lp_oct = 10;  // 20 kHz
    P.res = 0;
    P.env_vcf = 0;
    P.env_inv = false;
    P.kybd = 0.1f;
    P.a = 0.001f; P.d = 0.5f; P.s = 1; P.r = 0.2f;
    P.vca_gate = false;
    P.lfo_hz = 5;
    P.lfo_wave = QL_SINE;
    P.trig_hz = 8;
    P.level = 1;
    return P;
}

// Render one voice for n samples; gate_off: the sample the key goes up.
static std::vector<float> render(const QuartetParams &P, int note, int n, int gate_off, QuartetVoice *pv = nullptr) {
    QuartetMod m;
    m.init();
    m.restart();
    QuartetVoice local;
    QuartetVoice &v = pv ? *pv : local;
    if (!pv) v.init(1);
    v.note = (uint8_t)note;
    v.gate = true;
    v.trig++;
    std::vector<float> y(n + kBlock, 0.0f);
    for (int b = 0; b + kBlock <= n; b += kBlock) {
        if (b >= gate_off) v.gate = false;
        m.block(P);
        v.render(P, m, &y[b]);
    }
    y.resize(n);
    return y;
}

static void test_pitch() {
    QuartetParams P = base_params();
    std::vector<float> y = render(P, 69, 48000, 1 << 30);
    const double f = freq_zc(y, 9600, 48000);
    std::printf("A4 saw: %.4f Hz (DRIFT 0: on the note)\n", f);
    CHECK(std::fabs(f / 440 - 1) < 2e-4, "A4 at %.4f Hz", f);
    P.wave = QW_OFF;
    P.sub = kQLvlSub;
    y = render(P, 69, 48000, 1 << 30);
    const double fs = freq_zc(y, 9600, 48000);
    CHECK(std::fabs(fs / 220 - 1) < 2e-4, "sub of A4 at %.4f Hz", fs);
    double mean = 0;
    for (int i = 9600; i < 48000; i++) mean += y[i];
    CHECK(std::fabs(mean / 38400) < 2e-3, "sub mean %.2e", mean / 38400);
    P.wave = QW_SAW;
    P.sub = 0;
    P.range = -2;  // 32'
    y = render(P, 69, 48000, 1 << 30);
    CHECK(std::fabs(freq_zc(y, 9600, 48000) / 110 - 1) < 2e-4, "32' A4 not at 110 Hz");
}

// ADSR timing per the conventions: attack reaches 1 in a; decay and
// release cover 99 % in d, r; VCA GATE edges 99 % in 2 ms.
static void test_envelope() {
    QuartetParams P = base_params();
    P.a = 0.25f; P.d = 0.5f; P.s = 0.3f; P.r = 1.0f;
    QuartetMod m;
    m.init();
    m.block(P);
    QuartetVoice v;
    v.init(1);
    v.gate = true;
    v.stage = QuartetVoice::ATTACK;
    v.env_gate = true;
    int n = 0;
    while (v.stage == QuartetVoice::ATTACK && n < 200000) { v.env_tick(m); n++; }
    CHECK(std::fabs(n / (P.a * kFs) - 1) < 0.01, "attack took %d samples, want %.0f", n, P.a * kFs);
    int nd = 0;
    while (v.env > P.s + 0.01 * (1 - P.s) && nd < 200000) { v.env_tick(m); nd++; }
    CHECK(std::fabs(nd / (P.d * kFs) - 1) < 0.01, "decay 99 %% in %d samples, want %.0f", nd, P.d * kFs);
    v.gate = false;
    int nr = 0;
    while (v.env > 0.01 * P.s && nr < 200000) { v.env_tick(m); nr++; }
    CHECK(std::fabs(nr / (P.r * kFs) - 1) < 0.01, "release 99 %% in %d samples, want %.0f", nr, P.r * kFs);
    // the shortest attack, 0.6 ms
    P.a = 0;
    m.block(P);
    v.init(1);
    v.gate = true;
    v.stage = QuartetVoice::ATTACK;
    v.env_gate = true;
    n = 0;
    while (v.stage == QuartetVoice::ATTACK && n < 1000) { v.env_tick(m); n++; }
    CHECK(std::abs(n - 29) <= 1, "shortest attack %d samples, want 29 (0.6 ms)", n);
    // VCA GATE: the output follows the key within 2 ms, with the ADSR slow
    P = base_params();
    P.vca_gate = true;
    P.a = 2.0f;
    std::vector<float> y = render(P, 57, 9600, 4800);
    CHECK(peak(y, 96, 4800) > 0.3, "VCA GATE: no sound in the first 2 ms of a slow attack");
    CHECK(peak(y, 4800 + 192, 9600) < 1e-3, "VCA GATE: sound after the key went up");
}

static void test_mod() {
    QuartetParams P = base_params();
    P.trig_hz = 8;
    P.lfo_hz = 1;
    P.lfo_delay = 2;
    QuartetMod m;
    m.init();
    m.restart();
    int changes = 0;
    float last = m.sh_val;
    const uint32_t c0 = m.trig_count;
    double amp_early = 0, amp_late = 0;
    for (int b = 0; b < 3000 * 4 + 150; b++) {  // 4.05 s
        m.block(P);
        for (int i = 0; i < kQSubs; i++) {
            if (m.sh[i] != last) { changes++; last = m.sh[i]; }
            const double t = (b * kQSubs + i) * kQSub / kFs;
            if (t < 0.5) amp_early = std::fmax(amp_early, std::fabs(m.lfo[i]));
            if (t > 2.5) amp_late = std::fmax(amp_late, std::fabs(m.lfo[i]));
        }
    }
    CHECK(m.trig_count - c0 == 32, "8 Hz trigger gave %u pulses in 4.05 s", m.trig_count - c0);
    CHECK(changes >= 31, "S&H changed %d times", changes);
    CHECK(amp_early <= 0.25 + 1e-3, "LFO delay: |lfo| %.3f in the first 0.5 s of a 2 s fade", amp_early);
    CHECK(amp_late > 0.99, "LFO after the delay: %.3f", amp_late);
    // waves at known phases
    CHECK(std::fabs(QuartetMod::wave(0.25f, QL_SINE) - 1) < 1e-5, "sine");
    CHECK(QuartetMod::wave(0.25f, QL_SQUARE) == 1 && QuartetMod::wave(0.75f, QL_SQUARE) == -1, "square");
    CHECK(std::fabs(QuartetMod::wave(0.75f, QL_SAW) - 0.5f) < 1e-6 && std::fabs(QuartetMod::wave(0.75f, QL_INVSAW) + 0.5f) < 1e-6, "saws");
}

// Random settings, notes and modulation: finite, bounded output.
static void test_bounds() {
    srand(11);
    double worst = 0;
    auto u = [] { return rand() / (float)RAND_MAX; };
    for (int t = 0; t < 300; t++) {
        QuartetParams P = base_params();
        P.wave = rand() % NUM_QW;
        P.pw = 0.1f + 0.4f * u();
        P.pwm = u();
        P.sub = kQSubLevels[rand() % 4];
        P.noise = rand() % 2;
        P.range = rand() % 4 - 2;
        P.hp_hz = 10 + 5000 * u();
        P.lp_oct = 11 * u();
        P.res = u();
        P.env_vcf = 8 * u();
        P.env_inv = rand() % 2;
        P.kybd = u();
        P.vco_lfo = 12 * u();
        P.vcf_lfo = 4 * u();
        P.vca_lfo = u();
        P.sh_vcf = 4 * u();
        P.a = 0.001f + u(); P.d = 0.01f + u(); P.s = u(); P.r = 0.01f + u();
        P.vca_gate = rand() % 2;
        P.bend_st = 24 * u() - 12;
        P.bend_oct = 4 * u() - 2;
        P.bend_db = 24 * u() - 12;
        P.lfo_hz = 0.1f + 80 * u();
        P.lfo_wave = rand() % NUM_QL;
        P.trig_hz = 1 + 24 * u();
        std::vector<float> y = render(P, 24 + rand() % 72, 9600, 4800);
        for (float s : y) {
            CHECK(std::isfinite(s), "non-finite output, trial %d", t);
            if (!std::isfinite(s)) return;
            worst = std::fmax(worst, std::fabs(s));
        }
    }
    std::printf("random settings: max |out| %.2f (gain up to +12 dB)\n", worst);
    CHECK(worst < 8, "output %.2f", worst);
}



// The Ensemble: off passes the dry signal through exactly; on, an impulse
// comes back on each side within the swept delay (86 .. 298 samples);
// output bounded by 1.4 sup|in|; the two sides decorrelate.
static void test_ensemble() {
    static QEnsemble e;
    e.init();
    float in[kBlock], l[kBlock], r[kBlock];
    // off: identity
    bool same = true;
    for (int b = 0; b < 100; b++) {
        for (int i = 0; i < kBlock; i++) in[i] = (float)std::sin(0.01 * (b * kBlock + i));
        e.process(false, in, l, r);
        for (int i = 0; i < kBlock; i++) same = same && l[i] == in[i] && r[i] == in[i];
    }
    CHECK(same, "Ensemble off is not the dry signal");
    // on, after the fade: an impulse returns within the swept delay on both sides
    e.init();
    for (int b = 0; b < 80; b++) {
        for (int i = 0; i < kBlock; i++) in[i] = 0;
        e.process(true, in, l, r);
    }
    int first_l = -1, first_r = -1;
    double peak_l = 0, peak_r = 0;
    for (int b = 0; b < 40; b++) {
        for (int i = 0; i < kBlock; i++) in[i] = (b == 0 && i == 0) ? 1.0f : 0.0f;
        e.process(true, in, l, r);
        for (int i = 0; i < kBlock; i++) {
            const int n = b * kBlock + i;
            if (n == 0) continue;
            if (std::fabs(l[i]) > peak_l) { peak_l = std::fabs(l[i]); first_l = n; }
            if (std::fabs(r[i]) > peak_r) { peak_r = std::fabs(r[i]); first_r = n; }
        }
    }
    CHECK(first_l >= 86 && first_l <= 300 && first_r >= 86 && first_r <= 300, "wet taps at %d and %d samples", first_l, first_r);
    // bounds and decorrelation on a sustained saw + sub
    e.init();
    SawSub src;
    double worst = 0, sll = 0, srr = 0, slr = 0;
    for (int b = 0; b < 3000 * 4; b++) {
        for (int i = 0; i < kBlock; i++) in[i] = src.next();
        e.process(true, in, l, r);
        for (int i = 0; i < kBlock; i++) {
            worst = std::fmax(worst, std::fmax(std::fabs(l[i]), std::fabs(r[i])));
            if (b > 3000) { sll += l[i] * l[i]; srr += r[i] * r[i]; slr += l[i] * r[i]; }
        }
    }
    const double corr = slr / std::sqrt(sll * srr);
    std::printf("Ensemble: wet taps at %d / %d samples, saw + sub: peak %.2f (input peak 0.9), L/R correlation %.2f\n",
                first_l, first_r, worst, corr);
    CHECK(worst <= 1.4 * 0.9 + 1e-3, "Ensemble output %.3f above its bound", worst);
}

// The controller's key assignment (lib/quartet_ctl.h).
static QuartetCtl qc;
static void kon(int n) { qc.midi(0x90, (uint8_t)n, 100); qc.tick(); }
static void koff(int n) { qc.midi(0x80, (uint8_t)n, 0); qc.tick(); }
static void cc16(int n) { qc.midi(0xBF, (uint8_t)n, 127); qc.midi(0xBF, (uint8_t)n, 0); qc.tick(); }
static void pad(int n) { qc.midi(0x99, (uint8_t)n, 100); qc.midi(0x89, (uint8_t)n, 0); qc.tick(); }
static int sounding(int n) {  // voices with gate on note n
    int c = 0;
    for (int i = 0; i < kQVoices; i++) c += qbus().gate[i] && qbus().note[i] == n;
    return c;
}
static void test_keys() {
    qc.init();
    // POLY: four keys on four voices; a fifth steals the oldest (48)
    const uint32_t r0 = qbus().restart;
    kon(48); kon(52); kon(55); kon(59);
    CHECK(qbus().restart == r0 + 1, "one fresh key, restart %u", qbus().restart - r0);
    CHECK(sounding(48) == 1 && sounding(52) == 1 && sounding(55) == 1 && sounding(59) == 1, "chord not on four voices");
    kon(62);
    CHECK(sounding(62) == 1 && sounding(48) == 0, "fifth key did not steal the oldest");
    koff(52);
    CHECK(sounding(52) == 0, "released key still sounds");
    kon(64);  // takes the voice just freed (52's)
    CHECK(sounding(64) == 1 && sounding(55) == 1 && sounding(59) == 1 && sounding(62) == 1, "free voice not reused");
    for (int n : {48, 55, 59, 62, 64}) koff(n);
    for (int i = 0; i < kQVoices; i++) CHECK(!qbus().gate[i], "voice %d still on", i);
    // UNISON 1 (bottom pad 7): all four on the last key pressed, up or down,
    // spread by DETUNE (Nuno, 2026-12-14: a solo; it took the lowest before)
    pad(46);
    kon(60);
    CHECK(sounding(60) == 4, "unison: %d voices on 60", sounding(60));
    CHECK(qbus().detune[0] < 0 && qbus().detune[3] > 0, "unison: no spread");
    const uint32_t t0 = qbus().trig[0];
    kon(67);  // higher: takes all four, with a new attack
    CHECK(sounding(67) == 4 && qbus().trig[0] == t0 + 1, "unison: a higher key did not take over");
    kon(55);  // lower: the same
    CHECK(sounding(55) == 4 && qbus().trig[0] == t0 + 2, "unison: a lower key did not take over");
    koff(55);  // back to the latest key still held (67, not the lowest 60), legato
    CHECK(sounding(67) == 4 && qbus().trig[0] == t0 + 2, "unison: release did not return to 67 legato");
    koff(60);  // a held key that does not sound: nothing changes
    CHECK(sounding(67) == 4 && qbus().trig[0] == t0 + 2, "unison: releasing a silent key moved the voices");
    kon(62); kon(64); koff(64);  // a trill: back to 62, then 67 when 62 goes
    CHECK(sounding(62) == 4 && qbus().trig[0] == t0 + 4, "unison: trill did not return to 62 legato");
    koff(62);
    CHECK(sounding(67) == 4 && qbus().trig[0] == t0 + 4, "unison: did not return to 67");
    koff(67);
    CHECK(sounding(60) + sounding(67) == 0, "unison: still sounding");
    // HOLD (Play) in POLY: keys stay after release until HOLD goes off
    pad(45);
    cc16(115);
    kon(48); kon(52); koff(48); koff(52);
    CHECK(sounding(48) == 1 && sounding(52) == 1, "hold: released keys stopped");
    kon(55);
    cc16(115);  // hold off: 48, 52 stop; 55 is still down
    CHECK(sounding(48) == 0 && sounding(52) == 0 && sounding(55) == 1, "hold off: wrong voices");
    koff(55);
    // range and wave buttons: LFO WAVE is fader button 1 (CC 11, under LFO
    // RATE), the VCO's WAVE button 3 (CC 13) (Nuno, 2026-12-18)
    {
        const int w0 = qbus().P.wave, l0 = qbus().P.lfo_wave;
        qc.midi(0xB0, 11, 0); qc.tick();
        CHECK(qbus().P.lfo_wave == (l0 + 1) % NUM_QL && qbus().P.wave == w0, "button 1: LFO WAVE only");
        for (int i = 1; i < NUM_QL; i++) { qc.midi(0xB0, 11, (uint8_t)(i % 2 ? 127 : 0)); qc.tick(); }
        CHECK(qbus().P.lfo_wave == l0, "button 1: LFO WAVE round");
    }
    qc.midi(0xB0, 13, 127); qc.tick();
    CHECK(qbus().P.wave == QW_SQUARE, "wave button");
    cc16(103);
    CHECK(qbus().P.range == 1, "track > to 4'");
    cc16(103);
    CHECK(qbus().P.range == 1, "range above 4'");
}

// The sustain pedal (ch 1 CC 64, down at 64 and above; Nuno, 2026-12-16):
// it keeps the keys down when it goes down and every key played until it
// comes up; only a change across 64 acts; HOLD and the pedal keep their own
// keys; in UNISON its release returns to the latest key still down,
// legato; a key it keeps is held, so a key under it is not fresh (no
// LFO-delay restart) and the next key after it is.
static void ped(int v) { qc.midi(0xB0, 64, (uint8_t)v); qc.tick(); }
static int gates() {
    int c = 0;
    for (int i = 0; i < kQVoices; i++) c += qbus().gate[i];
    return c;
}
static void test_pedal() {
    qc.init();
    // POLY: a key down before the pedal and a key played during it both stay
    kon(60);
    const uint32_t r0 = qbus().restart;
    ped(127);
    koff(60);
    kon(48); koff(48);  // 60 still sounds: 48 is not a fresh key
    CHECK(sounding(60) == 1 && sounding(48) == 1, "pedal: released keys stopped");
    CHECK(qbus().restart == r0, "pedal: a key under a kept key restarted the LFO delay");
    ped(100); ped(127);  // a continuous pedal: values on one side change nothing
    cc16(115); cc16(115);  // HOLD on and off: whatever is no longer held goes
    CHECK(sounding(60) == 1 && sounding(48) == 1, "pedal: a repeated value dropped the kept keys");
    kon(52);  // still down when the pedal comes up: keeps sounding
    const uint32_t tr0 = qbus().trig[1];  // 48 is on voice B (POLY 1 from init: A 60, B 48, C 52)
    kon(48);  // a kept key struck again restarts its own voice; not a fresh key
    CHECK(sounding(48) == 1 && qbus().note[1] == 48 && qbus().trig[1] == tr0 + 1 && qbus().restart == r0,
          "pedal: a kept key struck again");
    koff(48);
    ped(0);
    CHECK(sounding(60) == 0 && sounding(48) == 0 && sounding(52) == 1, "pedal up: wrong voices");
    koff(52);
    CHECK(gates() == 0, "pedal: %d voices left on", gates());
    // HOLD and the pedal keep their own keys
    ped(127);
    kon(52); koff(52);  // the pedal's alone
    cc16(115);          // HOLD on
    kon(48); koff(48);  // HOLD's (and the pedal's)
    ped(0);             // 52 goes, 48 stays
    CHECK(sounding(48) == 1 && sounding(52) == 0, "pedal up under HOLD: wrong voices");
    cc16(115);          // HOLD off
    CHECK(gates() == 0, "HOLD off: %d voices left on", gates());
    ped(127);
    kon(55); koff(55);
    cc16(115); cc16(115);  // HOLD on and off: 55 stays (the pedal's)
    CHECK(sounding(55) == 1, "HOLD off dropped a pedaled key");
    const uint32_t r1 = qbus().restart;
    kon(57);  // 55 still sounds: not a fresh key
    CHECK(qbus().restart == r1, "pedal: a key under a kept key restarted the LFO delay");
    koff(57);
    ped(0);
    CHECK(gates() == 0, "pedal up: %d voices left on", gates());
    kon(59);  // all up: fresh
    CHECK(qbus().restart == r1 + 1, "pedal: the first key after it did not restart the LFO delay");
    koff(59);
    // UNISON 1: kept keys count as held; on release, back to the latest key
    // still down, without a new attack
    pad(46);
    kon(60);
    ped(127);
    kon(67); koff(67);
    CHECK(sounding(67) == 4, "unison pedal: 67 not kept");
    const uint32_t t0 = qbus().trig[0];
    ped(0);
    CHECK(sounding(60) == 4 && qbus().trig[0] == t0, "unison pedal up: not back to 60 legato");
    koff(60);
    CHECK(gates() == 0, "unison pedal: %d voices left on", gates());
    // all notes off (CC 123) clears what the pedal keeps; the pedal, still
    // down, keeps the next keys
    pad(45);
    ped(127);
    kon(48); koff(48);
    qc.midi(0xB0, 123, 0); qc.tick();
    CHECK(gates() == 0, "all notes off left the pedal's keys");
    kon(50); koff(50);
    CHECK(sounding(50) == 1, "pedal after all notes off");
    ped(0);
    CHECK(gates() == 0, "pedal up after all notes off");
}


static void cc1(int n, int v) { qc.midi(0xB0, (uint8_t)n, (uint8_t)v); qc.tick(); }

// Presets, pickup, the panel (2026-12-18: the ADSR and DETUNE on SOUND
// knobs, LFO RATE, VCF<LFO, cutoff, resonance, HPF, VCO<LFO, PORTAMENTO,
// INPUT, VOLUME on faders 1-9), pages, the S&H switch.
static void test_controls() {
    pstest::absent();
    pb_init(pbanks());
    qc.init();
    const QuartetParams &P = qbus().P;
    CHECK(P.wave == QW_TRI && P.sub == 0 && std::fabs(P.res * kQResMax - q_resk(kQPresets[0].knob[QPAGE_SOUND][QK_RES])) < 1e-5f,
          "power-on is not preset 1 (a triangle)");
    CHECK(qc.bypass && qc.fader[QF_INPUT] == kQUnity && qbus().bypass_gain == 1.0f && P.input == 0.0f,
          "power-on: the input not bypassed at unity (bypass %d, INPUT %d, gain %g)", qc.bypass, qc.fader[QF_INPUT],
          qbus().bypass_gain);
    CHECK(P.sh_vcf == 0, "S&H on at power-on");
    // each value has exactly one control
    {
        int seen[NUM_QV] = {0};
        for (int g = 0; g < NUM_QPAGES; g++)
            for (int k = 0; k < 8; k++) seen[kQPanelKnob[g][k]]++;
        for (int f = 0; f < NUM_QF; f++) seen[kQPanelFader[f]]++;
        int bad = 0;
        for (int id = 0; id < NUM_QV; id++) bad += seen[id] != 1;
        CHECK(bad == 0, "the panel: %d values without exactly one control", bad);
    }
    // top pad 2 (note 41): sweep pad
    pad(41);
    CHECK(P.sub == kQLvlSub && !P.noise && P.wave == QW_SAW && qc.knob[QPAGE_SOUND][QK_RES] == 71 && P.a > 1.0f &&
              qbus().ensemble, "preset 2 not loaded");
    // pickup: the cutoff (fader 3, CC 73) stored at 51, physically at 20: no jump
    cc1(73, 20);
    CHECK(qc.knob[QPAGE_SOUND][QK_LPF] == 51, "LPF jumped to %d on the first move", qc.knob[QPAGE_SOUND][QK_LPF]);
    cc1(73, 19);
    CHECK(qc.knob[QPAGE_SOUND][QK_LPF] < 51 && qc.knob[QPAGE_SOUND][QK_LPF] > 30, "LPF did not move smoothly down: %d", qc.knob[QPAGE_SOUND][QK_LPF]);
    cc1(73, 0);
    CHECK(qc.knob[QPAGE_SOUND][QK_LPF] == 0 && qc.picked[QV_SOUND + QK_LPF], "LPF did not catch up at the end of travel");
    cc1(73, 33);
    CHECK(qc.knob[QPAGE_SOUND][QK_LPF] == 33 && std::fabs(P.lp_oct - q_lpf(33)) < 1e-6, "LPF does not follow after catching up");
    // the panel, control by control, after power-on (where the SOUND knobs
    // and the faders jump): each moves its value and no other
    {
        struct { uint8_t cc; int id; } panel[] = {
            {21, QV_FADER + QF_A}, {22, QV_FADER + QF_D}, {23, QV_FADER + QF_S}, {24, QV_FADER + QF_R},
            {25, QV_FADER + QF_DETUNE}, {26, QV_SOUND + QK_VCALFO}, {27, QV_SOUND + QK_LFODELAY}, {28, QV_SOUND + QK_ENV},
            {71, QV_SOUND + QK_LFORATE}, {72, QV_SOUND + QK_VCFLFO}, {73, QV_SOUND + QK_LPF}, {74, QV_SOUND + QK_RES},
            {75, QV_FADER + QF_HPF}, {76, QV_SOUND + QK_VCOLFO}, {77, QV_FADER + QF_GLIDE}, {78, QV_FADER + QF_INPUT},
            {79, QV_FADER + QF_VOL}};
        int bad = 0;
        for (auto &c : panel) {
            qc.init();
            uint8_t before[NUM_QV];
            for (int id = 0; id < NUM_QV; id++) before[id] = qc.val(id);
            const uint8_t v = before[c.id] == 37 ? 38 : 37;
            cc1(c.cc, v);
            for (int id = 0; id < NUM_QV; id++)
                if (qc.val(id) != (id == c.id ? v : before[id])) {
                    bad++;
                    std::printf("  CC %d moved value %d (want %d only)\n", c.cc, id, c.id);
                }
        }
        CHECK(bad == 0, "the panel: %d wrong moves", bad);
        qc.init();
        for (int v : {0, 127}) { cc1(71, v); cc1(72, v); cc1(73, v); cc1(74, v); cc1(76, v); cc1(21, v); }
        CHECK(std::fabs(P.lfo_hz - q_lfohz(127)) < 1e-4f && std::fabs(P.vcf_lfo - kQVcfLfoMax) < 1e-6f &&
                  std::fabs(P.lp_oct - kQLpfSpan) < 1e-6f && std::fabs(P.res * kQResMax - q_resk(127)) < 1e-5f &&
                  std::fabs(P.vco_lfo - 12.0f) < 1e-5f && std::fabs(P.a - q_attack(127)) < 1e-6f,
              "faders 1-4 and 6, SOUND knob 1 at the top");
    }
    // pages are the pot modes: MOD knob 2 (S&H depth, CC 42) leaves SOUND
    // knob 2 (DECAY) alone; the old page buttons do nothing
    qc.init();
    pad(41);
    cc16(104); cc16(107); cc16(51);
    CHECK(qc.page == QPAGE_SOUND, "an old page button changed the page");
    const uint8_t d2 = qc.fader[QF_D];
    cc1(42, 64);  // knob 2 in pot mode 2: the MOD page; first move anchors (not picked: no jump)
    CHECK(qc.page == QPAGE_MOD, "pot mode 2 is not the MOD page");
    cc1(42, 0); cc1(42, 127);  // the knob was last at 127 (anchor): down to 0 catches up
    CHECK(qc.fader[QF_D] == d2, "a MOD knob moved a SOUND value");
    CHECK(qc.knob[QPAGE_MOD][QM_SH] > 64, "MOD knob 2 did not move the S&H depth");
    cc1(52, 127);
    CHECK(qc.page == QPAGE_MOD, "pot mode 3 is not the MOD page too");
    // the S&H switch (bottom pad 8): on at the knob's depth, off again
    pad(47);
    CHECK(std::fabs(P.sh_vcf - q_shdepth(qc.knob[QPAGE_MOD][QM_SH])) < 1e-6 && P.sh_vcf > 0, "S&H pad did not switch on");
    pad(47);
    CHECK(P.sh_vcf == 0, "S&H pad did not switch off");
    // presets set the mode; Undo is preset 1 (no banks: bank 0's); fader button 9 steps on
    pad(43);  // top pad 4: unison lead
    CHECK(qc.mode == QMODE_UNISON, "unison lead not in UNISON");
    cc16(77);
    CHECK(qc.preset == 0 && qc.mode == QMODE_POLY, "Undo did not reset to preset 1");
    qc.midi(0xB0, 19, 127); qc.tick();
    CHECK(qc.preset == 1, "fader button 9 did not step to preset 2");
    pad(48);  // top pad 5: s&h burble, with the S&H on
    CHECK(P.sh_vcf > 0, "s&h burble without S&H");
    // fader button 2: the sub cycles OFF, LOW, MID, HIGH, OFF (preset 5 has
    // it at MID); each press acts, whether it sends 127 or 0
    for (int i = 0; i < 4; i++) {
        qc.midi(0xB0, 12, (uint8_t)(i % 2 ? 0 : 127)); qc.tick();
        CHECK(P.sub == kQSubLevels[(3 + i) % 4], "sub press %d: level %.2f", i + 1, P.sub);
    }
    // fader button 3 (WAVE): triangle, square, pulse 40 20 10 %, PWM, saw,
    // off, triangle (Nuno, 2026-12-01: the PW knob is gone)
    qc.apply_preset(0);
    qc.publish();
    CHECK(P.wave == QW_TRI, "preset 1 is not a triangle");
    // the JP-4's widths, 50 (the square), 40, 20, 10 % (2026-12-18)
    static const int want_w[NUM_QWS] = {QW_SQUARE, QW_PULSE, QW_PULSE, QW_PULSE, QW_PWM, QW_SAW, QW_OFF, QW_TRI};
    static const float want_pw[NUM_QWS] = {0.5f, 0.4f, 0.2f, 0.1f, 0.5f, 0.5f, 0.5f, 0.5f};
    for (int i = 0; i < NUM_QWS; i++) {
        qc.midi(0xB0, 13, (uint8_t)(i % 2 ? 0 : 127)); qc.tick();
        CHECK(P.wave == want_w[i] && P.pw == want_pw[i], "WAVE press %d: wave %d width %.2f", i + 1, P.wave, P.pw);
    }
    CHECK(P.pwm == kQPwmDepth, "PWM depth");
    // fader 8: INPUT (not part of a preset), bypassed at power-on; DETUNE
    // (SOUND knob 5) and PORTAMENTO time (fader 7)
    for (int v : {0, 127, 100}) cc1(78, v);
    CHECK(qbus().bypass_gain == q_input(100) && P.input == 0.0f, "fader 8 is not INPUT: %g", qbus().bypass_gain);
    pad(36);  // the bypass off: the input into the voices
    CHECK(P.input == q_input(100) && P.input > 0, "fader 8 is not INPUT into the voices: %g", P.input);
    pad(43);  // unison lead
    CHECK(qc.fader[QF_INPUT] == 100 && P.input == q_input(100), "a preset moved the INPUT");
    for (int v : {0, 127}) { cc1(25, v); cc1(77, v); }
    CHECK(std::fabs(qbus().detune[3] - 0.2f) < 1e-6f && P.glide_spo == kQPortaMax, "knob 5 and fader 7: detune %g, glide %g", qbus().detune[3], P.glide_spo);
    // buttons 5 ENSEMBLE, 7 PORTAMENTO (under its time fader), 8 ENV POLARITY; Stop = VCA GATE
    {
        const bool ens0 = qbus().ensemble, porta0 = qc.porta, inv0 = P.env_inv, gate0 = P.vca_gate;
        cc1(15, 127);
        CHECK(qbus().ensemble != ens0 && qc.porta == porta0 && P.env_inv == inv0, "button 5 is not ENSEMBLE alone");
        cc1(17, 127);
        CHECK(qc.porta != porta0 && P.env_inv == inv0 && P.glide_spo == (qc.porta ? kQPortaMax : 0.0f),
              "button 7 is not PORTAMENTO alone: glide %g", P.glide_spo);
        cc1(18, 127);
        CHECK(P.env_inv != inv0 && qc.porta != porta0, "button 8 is not ENV POLARITY alone");
        cc16(116);
        CHECK(P.vca_gate != gate0, "Stop is not VCA GATE");
    }
    // PATCH pad mode, bottom row (ch 14): patches 9-16 since 2026-12-05, not presets
    {
        const int p0 = qc.preset;
        qc.midi(0x9D, patch_pad_note(6), 100); qc.tick();
        CHECK(qc.preset == p0 && qc.fader[QF_INPUT] == 100, "PATCH bottom pad 7 (ch 14) changed the preset");
    }
    // every preset publishes finite, in-range values
    for (int i = 0; i < kNumQPresets; i++) {
        qc.apply_preset(i);
        qc.publish();
        CHECK(P.a > 0 && P.d > 0 && P.r > 0 && P.s >= 0 && P.s <= 1 && P.lp_oct >= 0 && P.res >= 0 && P.res <= 1.0f,
              "preset %d out of range", i + 1);
    }
}

// The external input: a 440 Hz sine at 0.5 through one voice, oscillator
// off, filters open (HPF 10 Hz, LPF 20 kHz), ADSR at full sustain. While
// the key is held the output is the input times INPUT times the level (the
// open 4-pole low-pass at 20 kHz takes < 0.1 dB at 440 Hz); after the
// release has run out the voice is idle and silent; INPUT 0 leaves only the
// -80 dB circuit floor.
// The JP-4's assign modes beyond POLY 1 and UNISON 1 (manual p. 12-13), and
// the voice cards' envelope timing (Service Notes: 0 to +40 %).
static void test_assign_cards() {
    qc.init();
    qc.tick();
    auto voice_of = [](int n) { for (int i = 0; i < kQVoices; i++) if (qbus().gate[i] && qbus().note[i] == n) return i; return -1; };
    // POLY 1: a repeated key moves on to another voice
    kon(60); const int a = voice_of(60); koff(60);
    kon(60); const int b = voice_of(60); koff(60);
    CHECK(a >= 0 && b >= 0 && a != b, "POLY 1: a repeated key moves on (%d, %d)", a, b);
    // POLY 2 (bottom pad 4): fills from voice A; a tapped key keeps its voice
    pad(39);
    CHECK(qc.mode == QMODE_POLY2, "bottom pad 4: POLY 2");
    kon(60); const int c = voice_of(60); koff(60);
    kon(62); const int d = voice_of(62); koff(62);
    CHECK(c == 0 && d == 0, "POLY 2: tapped keys stay on voice A (%d, %d)", c, d);
    kon(60); kon(64); kon(67);
    CHECK(voice_of(60) == 0 && voice_of(64) == 1 && voice_of(67) == 2, "POLY 2: a chord fills A, B, C");
    koff(64); kon(65);
    CHECK(voice_of(65) == 1, "POLY 2: the first free voice (B) again");
    koff(60); koff(65); koff(67);
    // UNISON 2 (bottom pad 5; Nuno, 2026-12-14): a solo in fifths, voices A
    // and B on the last key, C and D a fifth up, each pair spread by DETUNE
    pad(44);
    CHECK(qc.mode == QMODE_UNISON2, "bottom pad 5: UNISON 2");
    cc1(25, 100);  // DETUNE (SOUND knob 5, since 2026-12-18) up
    kon(60);
    CHECK(sounding(60) == 2 && sounding(67) == 2 && qbus().note[0] == 60 && qbus().note[1] == 60 &&
          qbus().note[2] == 67 && qbus().note[3] == 67, "UNISON 2: A, B on the key, C, D a fifth up");
    CHECK(qbus().detune[0] < 0 && qbus().detune[0] == -qbus().detune[1] && qbus().detune[2] == qbus().detune[0] &&
          qbus().detune[3] == qbus().detune[1], "UNISON 2: each pair spread by DETUNE");
    const uint32_t t0 = qbus().trig[0], t3 = qbus().trig[3];
    kon(55);  // lower: all four move, with a new attack
    CHECK(sounding(55) == 2 && sounding(62) == 2 && qbus().trig[0] == t0 + 1 && qbus().trig[3] == t3 + 1,
          "UNISON 2: a lower key did not take all four");
    kon(64);  // higher: the same
    CHECK(sounding(64) == 2 && sounding(71) == 2 && qbus().trig[0] == t0 + 2, "UNISON 2: a higher key did not take all four");
    koff(64);  // back to 55 (the latest held), legato
    CHECK(sounding(55) == 2 && sounding(62) == 2 && qbus().trig[0] == t0 + 2, "UNISON 2: release did not return to 55 legato");
    koff(55); koff(60);
    for (int i = 0; i < kQVoices; i++) CHECK(!qbus().gate[i], "UNISON 2: voice %d still on", i);
    kon(125);  // no fifth above 127: a fourth below, the same pitch class
    CHECK(sounding(125) == 2 && sounding(120) == 2, "UNISON 2: 125's upper pair not on 120");
    koff(125);
    // a mode change moves the held keys' voices at once: UNISON 1 to UNISON 2
    pad(46); kon(60); pad(44);
    CHECK(sounding(60) == 2 && sounding(67) == 2, "UNISON 1 -> 2 with a key held: not in fifths");
    pad(46);
    CHECK(sounding(60) == 4, "UNISON 2 -> 1 with a key held: not four on 60");
    koff(60);
    for (int i = 0; i < kQVoices; i++) CHECK(!qbus().gate[i], "UNISON: voice %d still on after the mode changes", i);
    // voice cards: the same decay, card k times kQEnvCard[k]
    QuartetParams P = base_params();
    P.a = 0.001f; P.d = 0.2f; P.s = 0.0f;
    QuartetMod m;
    m.init();
    m.block(P);
    int nd[kQCards];
    for (int k = 0; k < kQCards; k++) {
        QuartetVoice v;
        v.init((uint32_t)k + 1);
        v.gate = true;
        v.stage = QuartetVoice::ATTACK;
        v.env_gate = true;
        int n = 0;
        while (v.stage != QuartetVoice::SUSTAIN && n < 400000) { v.env_tick(m); n++; }
        nd[k] = n;
    }
    std::printf("voice cards: attack + decay %d %d %d %d samples (factors %.2f %.2f %.2f %.2f)\n", nd[0], nd[1], nd[2], nd[3],
                kQEnvCard[0], kQEnvCard[1], kQEnvCard[2], kQEnvCard[3]);
    for (int k = 1; k < kQCards; k++)
        CHECK(std::fabs((double)nd[k] / nd[0] / kQEnvCard[k] - 1) < 0.03, "card %d: %d samples, card 0 %d", k, nd[k], nd[0]);
    qc.init();
}

static void test_input() {
    QuartetParams P = base_params();
    P.wave = QW_OFF;
    P.a = 0.001f; P.s = 1; P.r = 0.01f;
    P.level = 0.35f;
    for (float lin : {1.0f, 0.25f, 0.0f}) {
        P.input = lin;
        QuartetMod m;
        m.init();
        QuartetVoice v;
        v.init(1);
        v.note = 60; v.gate = true; v.trig++;
        const int n = 48000;
        std::vector<float> in(n), y(n, 0.0f);
        for (int i = 0; i < n; i++) in[i] = 0.5f * (float)std::sin(2 * kPiD * 440.0 * i / kFs);
        for (int b = 0; b + kBlock <= n; b += kBlock) {
            if (b >= n / 2) v.gate = false;
            m.block(P);
            v.render(P, m, &in[b], &y[b]);
        }
        double si = 0, so = 0, tail = 0;
        for (int i = 4800; i < n / 2; i++) { si += in[i] * in[i]; so += y[i] * y[i]; }
        for (int i = n / 2 + 4800; i < n; i++) tail = std::max(tail, (double)std::fabs(y[i]));
        const double g = std::sqrt(so / si);
        std::printf("input %.2f: gain %.4f (want %.4f), after release peak %.1e\n", lin, g, lin * P.level, tail);
        if (lin > 0) CHECK(std::fabs(g / (lin * P.level) - 1) < 0.01, "input %.2f: gain %.4f, want %.4f", lin, g, lin * P.level);
        else CHECK(g < 1e-3, "input 0 still passes the input: gain %.2e", g);
        CHECK(tail == 0.0, "input %.2f: the idle voice still sounds (%.1e)", lin, tail);
    }
}

// Saved presets (lib/preset_store.h): the gesture over MIDI, the round trip
// of random panels, and coverage: the records of preset i laid over preset j
// give preset i's bus, for every pair (a field load() sets but the records
// miss would show).
static void lock(int v) { qc.midi(0xBF, 52, (uint8_t)v); }
static void select_(int v) { qc.midi(0xBF, 51, (uint8_t)v); }
static int top_pad_note(int k) { return k < 4 ? 40 + k : 44 + k; }
static void top_pad(int k) { pad(top_pad_note(k)); }
static void test_saved_presets() {
    pstest::ready();
    qc.init();
    const uint32_t nrec = pstest::record_bytes(qc);
    CHECK(nrec <= kPsSlotBytes - 2, "quartet records %u bytes, slot %u", nrec, kPsSlotBytes - 2);
    pstest::Snap<QuartetBus> want;
    uint8_t buf[kPsSlotBytes];
    for (int i = 0; i < kNumQPresets; i++)
        for (int j = 0; j < kNumQPresets; j++) {
            qc.apply_preset(i);
            qc.publish();
            want.take(qbus());
            const PsReader r = pstest::records(qc, buf, sizeof buf);
            qc.apply_preset(j);
            qc.recall_fields(r);
            qc.publish();
            CHECK(want.same(qbus()), "preset %d's records over preset %d: another bus", i + 1, j + 1);
        }
    // random panels: save with the gesture, play another preset, recall
    uint32_t seed = 99;
    auto rnd = [&seed]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; };
    static const uint8_t cc16s[] = {102, 103, 116, 77};
    static const uint8_t bottom[] = {39, 44, 45, 46, 47};
    int bad = 0;
    for (int it = 0; it < 300; it++) {
        for (int m = 0; m < 12; m++) {
            const uint32_t x = rnd() % 6, v = rnd() % 128;
            if (x == 0) qc.midi(0xB0, (uint8_t)(21 + rnd() % 8), (uint8_t)v);        // SOUND
            else if (x == 1) qc.midi(0xB0, (uint8_t)(41 + rnd() % 8), (uint8_t)v);   // MOD
            else if (x == 2) qc.midi(0xB0, (uint8_t)(71 + rnd() % 8), (uint8_t)v);   // faders 1-8
            else if (x == 3) qc.midi(0xB0, (uint8_t)(11 + rnd() % 8), 127);          // buttons 1-8
            else if (x == 4) qc.midi(0xBF, cc16s[rnd() % 4], 127);
            else qc.midi(0x99, bottom[rnd() % 5], 100);
            qc.tick();
        }
        const int k = (int)(rnd() % 8), j = (int)((k + 1 + rnd() % 7) % 8);
        qc.publish();
        want.take(qbus());
        const uint32_t w0 = pstore().want;
        lock(127); top_pad(k); lock(0); qc.tick();
        if (!want.same(qbus()) || qc.preset != k || pstore().want != w0 + 1 || !ps_saved(k)) bad++;
        top_pad(j);
        top_pad(k);
        if (!want.same(qbus())) bad++;
    }
    CHECK(bad == 0, "random panels: %d of 300 saves or recalls differ", bad);
    // a released Lock, and one held over 3 s, recall instead
    const uint32_t w0 = pstore().want;
    lock(127); lock(0); top_pad(2);
    CHECK(pstore().want == w0 && qc.preset == 2, "a released Lock saved");
    lock(127);
    for (uint32_t t = 0; t <= kPsArmTicks + 1; t++) qc.tick();
    top_pad(3);
    CHECK(pstore().want == w0 && qc.preset == 3, "Lock armed after 3 s");
    // Select + pad: the built-in back, and heard at once
    pstest::Snap<QuartetBus> builtin;
    {
        pstest::absent();
        qc.init();
        qc.apply_preset(4);
        qc.publish();
        builtin.take(qbus());
        pstest::ready();
        qc.init();
    }
    qc.midi(0xB0, 27, 5); qc.tick();     // SOUND knob 7 (LFO DELAY) jumps at power-on
    lock(127); top_pad(4); lock(0); qc.tick();
    CHECK(ps_saved(4), "slot 5 not saved");
    top_pad(0);
    select_(127); top_pad(4); select_(0); qc.tick();
    CHECK(!ps_saved(4) && builtin.same(qbus()) && qc.preset == 4, "Select + pad: not the built-in");
    // power-on and Undo recall a saved preset 1
    qc.midi(0xB0, 27, 9); qc.tick();
    lock(127); top_pad(0); lock(0); qc.tick();
    qc.publish();
    want.take(qbus());
    qc.init();
    CHECK(want.same(qbus()), "power-on is not the saved preset 1");
    top_pad(5);
    cc16(77);
    CHECK(want.same(qbus()), "Undo is not the saved preset 1");
    // no store: the gesture does nothing
    pstest::absent();
    qc.init();
    qc.publish();
    want.take(qbus());
    lock(127); top_pad(6); lock(0); qc.tick();
    CHECK(want.same(qbus()) && qc.preset == 0 && !ps_saved(6), "without a store the gesture acted");
    pstest::absent();
}

// INPUT BYPASS (bottom pad 1): on at power-on with INPUT at unity
// (2026-12-18: the board as a mixer); on, the voices get no input and the
// bus carries q_input(INPUT) as the bypass gain; off, the input goes into
// the voices; presets leave it alone and saves do not hold it. QBypass:
// left and right kept apart, the gain follows its target by kQSusSlew a
// sample (never a bigger step) and lands on it exactly; off it settles to
// exactly 0. At unity, after the output stage, the board's own conversions
// (objects/quartet_voices.axo; the generated patch: in = codec word >> 4,
// out = SSAT(x, 28) << 4) give back every 24-bit input word exactly.
static void test_bypass() {
    pstest::absent();
    pb_init(pbanks());
    qc.init();
    QuartetBus &b = qbus();
    CHECK(qc.bypass && b.bypass_gain == 1.0f && b.P.input == 0.0f, "power-on: bypass %d, gain %g, voices' input %g",
          qc.bypass, b.bypass_gain, b.P.input);
    uint8_t rec0[kPsSlotBytes], rec1[kPsSlotBytes];
    const PsReader r0 = pstest::records(qc, rec0, sizeof rec0);
    pad(36);
    CHECK(!qc.bypass && b.bypass_gain == 0.0f && b.P.input == q_input(kQUnity) && b.P.input == 1.0f,
          "bypass off: input %g, gain %g", b.P.input, b.bypass_gain);
    const PsReader r1 = pstest::records(qc, rec1, sizeof rec1);
    CHECK(r0.used == r1.used && std::memcmp(rec0, rec1, r0.used) == 0, "a save holds the bypass");
    cc1(78, 100);  // INPUT fader (fader 8, since 2026-12-18)
    CHECK(b.P.input == q_input(100) && b.bypass_gain == 0.0f, "INPUT without bypass: not into the voices");
    pad(36);
    CHECK(qc.bypass && b.P.input == 0.0f && b.bypass_gain == q_input(100), "bypass on: input %g, gain %g", b.P.input,
          b.bypass_gain);
    top_pad(3);
    CHECK(qc.bypass && b.bypass_gain == q_input(100), "a preset turned the bypass off");
    cc1(78, kQUnity);
    CHECK(b.bypass_gain == 1.0f, "bypass at INPUT %d: gain %g, want 1", kQUnity, b.bypass_gain);
    cc1(78, 127);
    CHECK(b.bypass_gain == kQInGainMax, "bypass at the top of INPUT: gain %g, want %g", b.bypass_gain, kQInGainMax);
    pad(36);
    CHECK(!qc.bypass && b.bypass_gain == 0.0f && b.P.input == q_input(127), "bypass off: not back to the voices");
    // QBypass
    QBypass y;
    y.init();
    const int n = 16, blocks = 300;
    float il[n], ir[n], ol[n], orr[n];
    for (int i = 0; i < n; i++) { il[i] = 0.5f; ir[i] = -0.25f; }
    float prev = 0.0f, maxstep = 0.0f;
    bool apart = true, mono = true;
    int settle = -1;
    for (int k = 0; k < blocks; k++) {
        for (int i = 0; i < n; i++) ol[i] = orr[i] = 0.0f;
        y.add(1.0f, il, ir, ol, orr, n);
        for (int i = 0; i < n; i++) {
            const float g = ol[i] / 0.5f;
            apart = apart && std::fabs(orr[i] + 0.5f * ol[i]) < 1e-6f;
            maxstep = std::max(maxstep, g - prev);
            mono = mono && g >= prev;
            prev = g;
            if (settle < 0 && g > 0.999f) settle = k * n + i;
        }
    }
    CHECK(apart, "the bypass mixed left and right");
    CHECK(mono && maxstep <= kQSusSlew * 1.0001f, "the gain stepped: %g a sample (want <= %g)", maxstep, kQSusSlew);
    const int want = (int)std::ceil(std::log(1000.0) / -std::log(1.0 - kQSusSlew));  // 1 - (1-a)^N >= 0.999
    CHECK(settle == want - 1 || settle == want, "the gain within 0.1 %% after %d samples, want %d (3 ms time constant)", settle + 1, want);
    CHECK(y.g == 1.0f && prev == 1.0f, "unity: the gain settled at %.9g, not exactly 1", y.g);
    // settled at unity: every 24-bit input word comes out as it went in,
    // through the board's conversions and with the voices silent (all 2^24)
    {
        long bad = 0;
        float xl[n], xr[n], bl[n], br[n];
        for (int32_t s = -(1 << 23); s < (1 << 23); s += n) {
            for (int i = 0; i < n; i++) {
                const int32_t word = (int32_t)((uint32_t)(s + i) << 8);  // the codec's 24 bits, left-justified (assumed: a 24-bit codec)
                const int32_t q27 = word >> 4;                              // the patch's input (PatchProcess)
                xl[i] = (float)q27 * (1.0f / (1 << 27));
                xr[i] = -xl[i];
                bl[i] = br[i] = 0.0f;                                       // the voices, silent, after the stage
            }
            q_out_stage(bl, br, n);
            y.add(1.0f, xl, xr, bl, br, n);
            for (int i = 0; i < n; i++) {
                const int32_t word = (int32_t)((uint32_t)(s + i) << 8);
                const int32_t ol27 = (int32_t)(clampf(bl[i], -1.0f, 1.0f) * (1 << 27));  // objects/quartet_voices.axo
                const int32_t out = (ol27 > (1 << 27) - 1 ? (1 << 27) - 1 : ol27 < -(1 << 27) ? -(1 << 27) : ol27) * 16;  // SSAT(28) << 4
                const int32_t q27r = (int32_t)(clampf(br[i], -1.0f, 1.0f) * (1 << 27));
                if (out != word || q27r != -(word >> 4)) bad++;
            }
        }
        CHECK(bad == 0, "the bypass at unity changed %ld of 2^24 input words", bad);
    }
    for (int k = 0; k < 2000 && y.g != 0.0f; k++) {
        for (int i = 0; i < n; i++) ol[i] = orr[i] = 0.0f;
        y.add(0.0f, il, ir, ol, orr, n);
    }
    CHECK(y.g == 0.0f, "off: the gain did not settle to 0");
    for (int i = 0; i < n; i++) ol[i] = orr[i] = 0.0f;
    y.add(0.0f, il, ir, ol, orr, n);
    CHECK(ol[0] == 0.0f && orr[n - 1] == 0.0f, "off: the bypass still adds");
}

static double chord_peak(int p, int vol, bool stage, bool *over = nullptr);

// VOLUME and INPUT (2026-12-11; the split moved to 119 on 2026-12-18): 0-119
// the square law with unity exactly at 119 (kQUnity), 120-127 gain, even in
// dB, to kQDriveMax / kQInGainMax; the power-on volume sounds as the old
// one. The output stage: q_knee is the identity up to the knee, odd,
// monotone, bounded by the ceiling and smooth at the knee; the stage leaves
// samples below the knee exactly alone. Every built-in's chord at VOLUME
// unity stays below the knee (the stage does nothing); at the top the stage
// works and the output stays within full scale.
static void test_drive() {
    // the laws
    CHECK(q_level(kQUnity) == 0.35f && std::fabs(q_level(127) - 0.35f * kQDriveMax) < 1e-4f,
          "VOLUME: unity %g (want 0.35), top %g (want %g)", q_level(kQUnity), q_level(127), 0.35f * kQDriveMax);
    CHECK(q_input(kQUnity) == kQLvlInputMax && std::fabs(q_input(127) - kQLvlInputMax * kQInGainMax) < 1e-5f,
          "INPUT: unity %g, top %g", q_input(kQUnity), q_input(127));
    bool mono = true, under = true;
    double jump = 0;
    for (int v = 1; v < 128; v++) {
        mono = mono && q_level((uint8_t)v) > q_level((uint8_t)(v - 1)) && q_input((uint8_t)v) > q_input((uint8_t)(v - 1));
        if (v <= kQUnity) under = under && q_level((uint8_t)v) <= 0.35f && q_input((uint8_t)v) <= kQLvlInputMax;
        if (v > kQUnity) jump = std::max(jump, (double)(20 * std::log10(q_level((uint8_t)v) / q_level((uint8_t)(v - 1)))));
    }
    CHECK(mono, "VOLUME or INPUT not increasing");
    CHECK(under, "a gain above unity below %d", kQUnity);
    CHECK(jump < 2.27, "a VOLUME step above unity: %.2f dB (want 18/8 = 2.26)", jump);
    const double old100 = 0.35 * (100.0 / 127) * (100.0 / 127);
    CHECK(std::fabs(20 * std::log10(q_level(kQVolumeInit) / old100)) < 0.2, "power-on volume: %.2f dB from the old",
          20 * std::log10(q_level(kQVolumeInit) / old100));
    // q_knee
    const float T = kQOutKnee, W = kQOutCeil - kQOutKnee, iW = 1.0f / W;
    bool ident = true, odd = true, mono2 = true, bounded = true;
    float prev = -10.0f, dmax = 0.0f;
    for (int k = -100000; k <= 100000; k++) {
        const float x = 1e-4f * (float)k;  // -10 .. 10
        const float y = q_knee(x, T, W, iW);
        ident = ident && (std::fabs(x) > T || y == x);
        odd = odd && q_knee(-x, T, W, iW) == -y;
        mono2 = mono2 && y >= prev - 1e-6f;  // float rounding: q_tanh wobbles by an ulp where it flattens, near 3
        bounded = bounded && std::fabs(y) <= kQOutCeil + 1e-6f;
        if (k > -100000) dmax = std::max(dmax, (y - prev) / 1e-4f);
        prev = y;
    }
    CHECK(ident && odd && mono2 && bounded, "q_knee: identity %d, odd %d, monotone %d, bounded %d", ident, odd, mono2, bounded);
    CHECK(dmax <= 1.001f, "q_knee steeper than 1: %g", dmax);
    // the slope is continuous at the knee: just above it, 1 - O(h^2) (q_tanh''(0) = 0)
    const float h = 1e-3f, s_above = (q_knee(T + 2 * h, T, W, iW) - q_knee(T + h, T, W, iW)) / h;
    CHECK(std::fabs(s_above - 1.0f) < 1e-3f, "q_knee's slope just above the knee: %g", s_above);
    CHECK(q_knee(T + 3 * W, T, W, iW) == kQOutCeil && q_knee(100.0f, T, W, iW) == kQOutCeil, "q_knee does not reach the ceiling");
    // the stage leaves samples below the knee alone
    float l[kBlock], r[kBlock], l0[kBlock], r0[kBlock];
    for (int i = 0; i < kBlock; i++) { l[i] = l0[i] = 0.69f * std::sin(0.7f * i); r[i] = r0[i] = -0.5f * std::cos(1.3f * i); }
    CHECK(!q_out_stage(l, r, kBlock) && std::memcmp(l, l0, sizeof l) == 0 && std::memcmp(r, r0, sizeof r) == 0,
          "the output stage changed a block below its knee");
    for (int i = 0; i < kBlock; i++) { l[i] = 3.0f * std::sin(0.7f * i); r[i] = -0.71f; }
    CHECK(q_out_stage(l, r, kBlock), "the output stage missed a block over its knee");
    bool within = true;
    for (int i = 0; i < kBlock; i++) within = within && std::fabs(l[i]) <= kQOutCeil && std::fabs(r[i]) <= kQOutCeil;
    CHECK(within, "the output stage let a sample past full scale");
    // the built-ins at VOLUME half: below the knee; at the top: driven, within full scale
    std::printf("presets, C minor 7 at VOLUME unity, peak (knee %.1f dB):", 20 * std::log10(kQOutKnee));
    for (int p = 0; p < kNumQPresets; p++) {
        bool over = true;
        const double pk = chord_peak(p, kQUnity, true, &over);
        std::printf(" %d %.1f dB;", p + 1, 20 * std::log10(pk));
        CHECK(!over && pk < kQOutKnee, "preset %d (%s) at VOLUME unity reaches the knee: %.3f", p + 1, kQPresets[p].name, pk);
    }
    std::printf("\n");
    bool over = false;
    const double pk = chord_peak(1, 127, true, &over);
    CHECK(over && pk <= kQOutCeil && pk > 0.9, "sweep pad at the top of VOLUME: stage %d, peak %.3f", over, pk);
}

// The rms of a voice's render over its second half, the peak over all of
// it, and whether every sample is finite.
struct RenderStats { double rms, peak; bool finite; };
static RenderStats render_stats(const std::vector<float> &y) {
    RenderStats s = {0.0, 0.0, true};
    const size_t n = y.size();
    for (size_t i = 0; i < n; i++) {
        s.finite = s.finite && std::isfinite(y[i]);
        s.peak = std::max(s.peak, (double)std::fabs(y[i]));
        if (i >= n / 2) s.rms += (double)y[i] * y[i];
    }
    s.rms = std::sqrt(s.rms / (double)(n - n / 2));
    return s;
}

// FEEDBACK (2026-12-11): bottom pad 2 switches it, MOD knob 3 sets the loop
// gain, two-way (q_fb: the centre off, the ends -1 and +1); it is saved with
// a preset (tag 17); every built-in has it off with the knob centred, and a
// save without tag 17 (older) leaves it off and centres the knob, which was
// free. In the voice, either sign at its end, RESONANCE 0 and 1, a held note
// for 4 s: the output stays finite and bounded; without resonance + raises
// the level (it adds in the pass band) and - lowers it; at RESONANCE 0.8 +
// tames the ring and - feeds it; the mixer overloads; toggled mid-note,
// either sign, no click.
static void test_feedback() {
    pstest::absent();
    pb_init(pbanks());
    qc.init();
    QuartetBus &b = qbus();
    bool any = false, centred = true;
    for (int p = 0; p < kNumQPresets; p++) {
        any = any || (kQPresets[p].flags & QP_FEEDBACK);
        centred = centred && kQPresets[p].knob[QPAGE_MOD][QM_FB] == 64;
    }
    CHECK(!qc.fb_on && b.P.fb == 0.0f && !any, "feedback on at power-on or in a built-in");
    CHECK(centred, "a built-in's FEEDBACK knob is off centre");
    CHECK(q_fb(64) == 0.0f && q_fb(127) == kQFbMax && q_fb(0) == -kQFbMax, "q_fb: centre %g, right %g, left %g", q_fb(64),
          q_fb(127), q_fb(0));
    bool mono = true;
    for (int v = 1; v < 128; v++) mono = mono && q_fb((uint8_t)v) > q_fb((uint8_t)(v - 1));
    CHECK(mono, "q_fb not increasing");
    qc.knob[QPAGE_MOD][QM_FB] = 100;
    qc.publish();
    CHECK(b.P.fb == 0.0f, "MOD knob 3 acts with feedback off");
    pad(37);
    CHECK(qc.fb_on && b.P.fb == q_fb(100) && b.P.fb > 0.0f, "pad 2: feedback %d, loop gain %g", qc.fb_on, b.P.fb);
    qc.knob[QPAGE_MOD][QM_FB] = 20;
    qc.publish();
    CHECK(b.P.fb == q_fb(20) && b.P.fb < 0.0f, "knob left of centre: loop gain %g", b.P.fb);
    uint8_t rec[kPsSlotBytes];
    const PsReader r = pstest::records(qc, rec, sizeof rec);
    pad(37);
    CHECK(!qc.fb_on && b.P.fb == 0.0f, "pad 2 again: still on");
    qc.knob[QPAGE_MOD][QM_FB] = 64;
    qc.recall_fields(r);
    CHECK(qc.fb_on && qc.knob[QPAGE_MOD][QM_FB] == 20, "a save does not keep the feedback (%d, knob %d)", qc.fb_on,
          qc.knob[QPAGE_MOD][QM_FB]);
    {   // a save from before: no tag 17, MOD knob 3 (then free) at 0
        uint8_t buf[kPsSlotBytes];
        PsWriter w = {buf, (uint32_t)sizeof buf, true};
        const uint8_t mod[8] = {60, 64, 0, 0, 21, 0, 0, 60};
        w.raw(1 + QPAGE_MOD, mod, 8);
        w.u8(15, 0);
        const PsReader old = {buf, (uint32_t)(sizeof buf - w.room)};
        qc.apply_preset(1);
        qc.recall_fields(old);
        CHECK(!qc.fb_on && qc.knob[QPAGE_MOD][QM_FB] == 64, "an old save: feedback %d, knob 3 at %d (want off, 64)",
              qc.fb_on, qc.knob[QPAGE_MOD][QM_FB]);
    }
    // the voice: both signs, without and with resonance
    QuartetParams P = base_params();
    P.level = 0.35f;
    P.lp_oct = q_lpf(80);
    const int n = 4 * 48000;
    RenderStats st[2][3];  // [RESONANCE 0, 0.8][-1, 0, +1]
    for (int k = 0; k < 2; k++)
        for (int j = 0; j < 3; j++) {
            P.res = k ? 0.8f : 0.0f;
            P.fb = (float)(j - 1) * kQFbMax;
            st[k][j] = render_stats(render(P, 45, n, 1 << 30));
            CHECK(st[k][j].finite && st[k][j].peak < 0.35 * 4, "feedback %+g, RESONANCE %g: peak %.2f (finite %d)", P.fb,
                  P.res, st[k][j].peak, st[k][j].finite);
        }
    const double up0 = 20 * std::log10(st[0][2].rms / st[0][1].rms), dn0 = 20 * std::log10(st[0][0].rms / st[0][1].rms);
    const double up8 = 20 * std::log10(st[1][2].rms / st[1][1].rms), dn8 = 20 * std::log10(st[1][0].rms / st[1][1].rms);
    std::printf("feedback, A2 saw, rms from off: RESONANCE 0: +1 %+.1f dB, -1 %+.1f dB; RESONANCE 0.8: +1 %+.1f dB, -1 %+.1f dB\n",
                up0, dn0, up8, dn8);
    CHECK(up0 > 3 && dn0 < -2, "without resonance: +1 %+.1f dB (want louder), -1 %+.1f dB (want thinner)", up0, dn0);
    CHECK(up8 < -2 && dn8 > 2, "RESONANCE 0.8: +1 %+.1f dB (want the ring tamed), -1 %+.1f dB (want it fed)", up8, dn8);
    P.res = 1.0f;
    for (float s : {-1.0f, 1.0f}) {
        P.fb = s * kQFbMax;
        const RenderStats h = render_stats(render(P, 45, n, 1 << 30));
        CHECK(h.finite && h.peak < 0.35 * 4, "feedback %+g at RESONANCE 1: peak %.2f (finite %d)", P.fb, h.peak, h.finite);
    }
    {   // the mixer overloads: a full-scale 110 Hz input at the top of INPUT
        // (x4) with the loop at the top. Linear, the input alone would peak
        // at 4 x the level; the mixer's ceiling (2) holds the filter input,
        // so the voice stays near 2 x the level.
        QuartetParams Q = base_params();
        Q.level = 0.35f;
        Q.wave = QW_OFF;
        Q.input = kQLvlInputMax * kQInGainMax;
        Q.fb = kQFbMax;
        QuartetMod mq;
        mq.init();
        mq.restart();
        QuartetVoice vq;
        vq.init(1);
        vq.note = 45;
        vq.gate = true;
        vq.trig++;
        double pk_in = 0;
        float in[kBlock], out[kBlock];
        for (int k = 0; k < 48000 / kBlock; k++) {
            for (int i = 0; i < kBlock; i++) in[i] = std::sin(2.0f * (float)M_PI * 110.0f * (float)(k * kBlock + i) / 48000.0f);
            for (int i = 0; i < kBlock; i++) out[i] = 0.0f;
            mq.block(Q);
            vq.render(Q, mq, in, out);
            for (int i = 0; i < kBlock; i++) pk_in = std::max(pk_in, (double)std::fabs(out[i]));
        }
        std::printf("feedback at the top, a full-scale input at INPUT's top: peak %.2f (the level 0.35)\n", pk_in);
        CHECK(pk_in < 0.35 * 3, "the mixer did not overload: peak %.2f, linear would pass 1.4", pk_in);
    }
    // toggled mid-note (on near 1 s, off near 2 s), a triangle through the
    // open filter with the loop at either end: no click (the loop gain moves
    // over 5 ms, kQFbSlew; without a ramp, switching off steps the filter
    // input: 17.6). Swept over 64 switch moments, a block apart (more than
    // the A2 triangle's period, 27.3 blocks): with the one-block ramp of
    // 2026-12-11 one moment scored 4.4 (+1) and, once the drift had gone,
    // the moment at exactly 1 s scored 7.7 (-1), the switch on the corner.
    for (float s : {1.0f, -1.0f}) {
        double w_on = 0, w_off = 0;
        for (int d = 0; d < 64; d++) {
            P.res = 0.0f;
            P.wave = QW_TRI;
            P.lp_oct = 10.0f;
            P.fb = 0.0f;
            QuartetMod m;
            m.init();
            m.restart();
            QuartetVoice v;
            v.init(1);
            v.note = 45;
            v.gate = true;
            v.trig++;
            std::vector<float> y(n, 0.0f);
            const int t_on = n / 4 + d * kBlock, t_off = n / 2 + d * kBlock;
            for (int k = 0; k * kBlock < n; k++) {
                const int b0 = k * kBlock;
                if (b0 == t_on || b0 == t_off) P.fb = P.fb != 0.0f ? 0.0f : s * kQFbMax;
                m.block(P);
                v.render(P, m, &y[b0]);
            }
            w_on = std::max(w_on, click_ratio(y.data(), y.size(), t_on - 480, t_on + 480));
            w_off = std::max(w_off, click_ratio(y.data(), y.size(), t_off - 480, t_off + 480));
        }
        std::printf("feedback %+g toggled on a triangle, open filter, 64 moments: worst click ratio on %.1f, off %.1f\n", s, w_on, w_off);
        CHECK(w_on < 4.0 && w_off < 4.0, "feedback %+g toggled: a click (on %.1f, off %.1f)", s, w_on, w_off);
    }
}

// Banks (lib/preset_banks.h): the bank file set1.bin is what its table gives,
// byte for byte; the buttons right of the pads step banks on the same pad,
// round; a pad recalls the table's preset (empty slots the built-ins); a
// save goes to the bank's own saves and never shows in bank 0; Select + the
// pad gives the shipped preset back; a switch waits for the writer and lands
// on the pad struck meanwhile; Undo is bank 0's preset 1; the name record.
static uint8_t g_ship[kPsImageBytes], g_over[kPsImageBytes];
// SET1 as the loader leaves it, with no saves, over a fresh store.
static void set1_loaded(const uint8_t *file) {
    pstest::ready();
    PresetBanks &b = pbanks();
    pb_init(b);
    ps_adopt(file, g_ship);
    ps_empty(g_over, 0);
    PbBank &e = b.bank[1];
    std::strcpy(e.name, "SET1");
    std::strcpy(e.store, "test_SET1");
    e.ship = g_ship;
    e.over = g_over;
    e.state = PS_READY;
    e.saves = 0;
    b.count = 1;
}
static void test_banks() {
    static uint8_t file[kPsImageBytes + 1], made[kPsImageBytes];
    FILE *f = std::fopen("objects/quartet_banks/set1.bin", "rb");
    const size_t n = f ? std::fread(file, 1, sizeof file, f) : 0;
    if (f) std::fclose(f);
    qset1_image(made);
    CHECK(n == kPsImageBytes && std::memcmp(file, made, kPsImageBytes) == 0,
          "objects/quartet_banks/set1.bin is not tests/quartet_set1.h's bank (make quartet_banks)");
    CHECK(ps_validate(file, (uint32_t)n) == PSV_OK, "the bank SET1 is not a valid image");
    // what each pad of SET1 should give: the table's panel, or the built-in
    PresetBanks &b = pbanks();
    pb_init(b);
    pstest::Snap<QuartetBus> want[8];
    char names[8][kQName];
    {
        static QuartetCtl ref;
        pstest::absent();
        ref.init();
        for (int k = 0; k < 8; k++) {
            ref.apply_preset(k);
            if (k < kNumQSet1) qset1_panel(ref, k);
            ref.publish();
            want[k].take(qbus());
            std::memcpy(names[k], ref.name, kQName);
        }
    }
    CHECK(std::strcmp(names[0], "unison thin") == 0 && std::strcmp(names[4], "unison sq LFO") == 0 &&
              std::strcmp(names[6], kQPresets[6].name) == 0,
          "SET1's names");
    set1_loaded(file);
    qc.init();
    CHECK(qc.bank == 0 && b.cur == 0, "power-on is not bank 0");
    top_pad(3);
    cc16(105);  // next bank: SET1, the same pad
    CHECK(qc.bank == 1 && b.cur == 1 && qc.preset == 3 && std::strcmp(pstore().name, "test_SET1") == 0,
          "button 105: not SET1 pad 4");
    int bad = 0;
    for (int k = 0; k < 8; k++) {
        top_pad(k);
        qc.publish();
        if (!want[k].same(qbus()) || std::strcmp(qc.name, names[k]) != 0) {
            bad++;
            std::printf("  SET1 pad %d: %s, want %s\n", k + 1, qc.name, names[k]);
        }
    }
    CHECK(bad == 0, "SET1: %d of 8 pads differ from the table (or the built-ins)", bad);
    cc16(105);
    CHECK(qc.bank == 0 && b.cur == 0 && qc.preset == 7, "button 105 from the last bank: not round to bank 0");
    cc16(104);
    CHECK(qc.bank == 1 && b.cur == 1, "button 104 from bank 0: not round to the last bank");
    // a save in SET1 pad 1: the bank's own saves, not bank 0's
    top_pad(0);
    qc.knob[QPAGE_SOUND][QK_LPF] = 90;  // a tweak (the panel, as a knob would leave it)
    qc.publish();
    pstest::Snap<QuartetBus> saved;
    saved.take(qbus());
    lock(127); top_pad(0); lock(0); qc.tick();
    CHECK(ps_saved(0) && pstore().image == g_over && qc.bank == 1, "the save did not go to SET1's saves");
    // a switch now waits for the writer; a pad struck meanwhile is where it lands
    cc16(104);
    CHECK(qc.bank == 1 && qc.bank_pend == 0, "a switch did not wait for the writer");
    top_pad(5);
    CHECK(qc.bank == 1 && qc.pend_preset == 5, "a pad during the wait did not set where the switch lands");
    pstore().written = pstore().want;  // the writer's pass
    qc.tick();
    CHECK(qc.bank == 0 && b.cur == 0 && qc.preset == 5 && qc.bank_pend < 0 && !ps_saved(0),
          "the waiting switch: bank %d preset %d", qc.bank, qc.preset + 1);
    cc16(105);
    CHECK(qc.bank == 1 && qc.preset == 5, "back to SET1");
    top_pad(0);
    qc.publish();
    CHECK(saved.same(qbus()) && std::strcmp(qc.name, "unison thin") == 0, "SET1 pad 1: not the save, or its name lost");
    // Select + pad: the shipped preset back
    select_(127); top_pad(0); select_(0); qc.tick();
    qc.publish();
    CHECK(!ps_saved(0) && want[0].same(qbus()), "Select + pad in SET1: not the shipped preset");
    pstore().written = pstore().want;
    // Undo: the start bank's preset 1 (SET1 since 2026-12-18), from either bank
    top_pad(6);
    cc16(77);
    CHECK(qc.bank == 1 && qc.preset == 0 && b.cur == 1 && want[0].same(qbus()), "Undo: bank %d preset %d", qc.bank,
          qc.preset + 1);
    cc16(104);
    top_pad(3);
    cc16(77);
    CHECK(qc.bank == 1 && qc.preset == 0 && b.cur == 1, "Undo from bank 0: bank %d preset %d", qc.bank, qc.preset + 1);
    // a name record that is not a name is ignored
    {
        uint8_t buf[64];
        PsWriter w = {buf, sizeof buf, true};
        char junk[kQName] = "ab\x01" "cd";
        w.raw(16, junk, kQName);
        const PsReader r = {buf, (uint32_t)(sizeof buf - w.room)};
        qc.apply_preset(1);
        char nm0[kQName];
        std::memcpy(nm0, qc.name, kQName);
        qc.recall_fields(r);
        CHECK(std::memcmp(qc.name, nm0, kQName) == 0, "a control character in a name was taken");
    }
    // no banks: the buttons change nothing
    pb_init(b);
    qc.init();
    qc.publish();
    pstest::Snap<QuartetBus> before;
    before.take(qbus());
    cc16(105);
    cc16(104);
    qc.publish();
    CHECK(qc.bank == 0 && before.same(qbus()), "a bank button without banks changed something");
    // Power-on (2026-12-18, Nuno: "the second bank should be the default
    // one"): bank 0 until the banks have loaded, then SET1 on the same pad,
    // with the controls jumping at their first move as at power-on; the
    // bypass and INPUT stay. Without banks: bank 0. A pad, a bank button or
    // NEXT PRESET before the banks are in: no take-over.
    set1_loaded(file);
    qc.init();
    b.state = PB_LOADING;
    qc.tick();
    CHECK(qc.bank == 0 && qc.preset == 0, "power-on: not bank 0 while the banks load");
    b.state = PB_DONE;
    qc.tick();
    qc.publish();
    CHECK(qc.bank == 1 && b.cur == 1 && qc.preset == 0 && want[0].same(qbus()) && std::strcmp(qc.name, "unison thin") == 0,
          "power-on: not SET1 pad 1 once the banks are in (bank %d, preset %d)", qc.bank, qc.preset + 1);
    CHECK(qc.bypass && qc.fader[QF_INPUT] == kQUnity && qc.fader[QF_VOL] == kQVolumeInit, "the start bank moved the bypass or a level");
    cc1(73, 10);  // the cutoff fader's first move: it jumps
    cc1(21, 11);  // SOUND knob 1 (ATTACK)
    CHECK(qc.knob[QPAGE_SOUND][QK_LPF] == 10 && qc.fader[QF_A] == 11, "after the start bank: no jump at the first move (%d, %d)",
          qc.knob[QPAGE_SOUND][QK_LPF], qc.fader[QF_A]);
    for (int how = 0; how < 3; how++) {
        set1_loaded(file);
        qc.init();
        b.state = PB_LOADING;
        if (how == 0) top_pad(2);
        else if (how == 1) cc16(105);
        else { qc.midi(0xB0, 19, 127); qc.tick(); }
        const int bk = qc.bank, pr = qc.preset;
        b.state = PB_DONE;
        qc.tick();
        CHECK(qc.bank == bk && qc.preset == pr && !qc.start_wait, "a choice before the banks (%d): taken over (bank %d preset %d)",
              how, qc.bank, qc.preset + 1);
    }
    pb_init(b);
    qc.init();
    qc.tick();
    CHECK(qc.bank == 0 && qc.preset == 0 && !qc.start_wait, "power-on without banks: not bank 0 preset 1");
    pstest::absent();
}

// ---- the ranges (2026-12-18; Nuno: "small changes in cutoff, resonance or
// LFO depth produce a very big difference in sound, the variation ranges
// (at right end) should be limited. make tests on the ranges")

// The laws before 2026-12-18, frozen: what the old values meant.
static float old_lp_oct(int v) { return 9.9657843f * (float)v / 127.0f; }
static float old_res(int v) { return (float)v / 127.0f; }            // P.res: k = kQResMax res
static float old_vcf_lfo(int v) { const float u = (float)v / 127.0f; return 4.0f * u * u; }
// The emphasis at the cutoff, |H(fc)|/|H(0)| = (1 + k)/(4 - k), in dB.
static double emph_db(double k) { return 20 * std::log10((1 + k) / (4 - k)); }

// The output's level (dB rms) and spectral centroid (octaves above 1 Hz) of
// one voice holding note n for 0.5 s, analysed over 8192 samples from 0.25 s
// (Hann window); a voice made afresh each time.
struct RangeFeat { double db, cent; };
static RangeFeat range_feat(const QuartetParams &P, int note) {
    const int N = 8192, from = 12000;
    static std::vector<double> cw, sw;  // twiddles, once
    if (cw.empty())
        for (int k = 0; k < N / 2; k++) { cw.push_back(std::cos(2 * kPiD * k / N)); sw.push_back(-std::sin(2 * kPiD * k / N)); }
    static QuartetMod m;
    static QuartetVoice v;
    m.init();
    v.init(1);
    std::vector<float> y;
    for (long b = 0; b < (long)(0.5 * kControlRate) + 1; b++) {
        m.block(P);
        float buf[kBlock] = {0};
        v.note = (uint8_t)note; v.gate = true; v.trig = 1; v.detune = 0.0f;
        v.render(P, m, buf);
        y.insert(y.end(), buf, buf + kBlock);
    }
    std::vector<double> re(N), im(N, 0.0);
    double s2 = 0;
    for (int i = 0; i < N; i++) {
        s2 += (double)y[from + i] * y[from + i];
        re[i] = y[from + i] * (0.5 - 0.5 * std::cos(2 * kPiD * i / N));
    }
    for (int i = 1, j = 0; i < N; i++) {  // radix-2 with the table
        int bit = N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
    }
    for (int len = 2; len <= N; len <<= 1)
        for (int i = 0; i < N; i += len)
            for (int k = 0; k < len / 2; k++) {
                const double wr = cw[k * (N / len)], wi = sw[k * (N / len)];
                const double xr = re[i + k + len / 2] * wr - im[i + k + len / 2] * wi;
                const double xi = re[i + k + len / 2] * wi + im[i + k + len / 2] * wr;
                re[i + k + len / 2] = re[i + k] - xr;
                im[i + k + len / 2] = im[i + k] - xi;
                re[i + k] += xr;
                im[i + k] += xi;
            }
    double num = 0, den = 0;
    for (int k = 1; k < N / 2; k++) {
        const double p = re[k] * re[k] + im[k] * im[k];
        num += p * (k * kSampleRate / N);
        den += p;
    }
    return {10 * std::log10(s2 / N + 1e-30), std::log2(num / (den + 1e-300) + 1e-9)};
}
// A saw, sub off, KYBD 40 %, the filters' modulation off, sustain full, HPF off.
static QuartetParams range_base() {
    static QuartetCtl c;
    pstest::absent();
    pb_init(pbanks());
    c.init();
    c.wave = QWS_SAW; c.sub = 0; c.kybd = 1; c.porta = false;
    c.fader[QF_A] = 0; c.fader[QF_S] = 127; c.fader[QF_HPF] = 0;
    uint8_t *s = c.knob[QPAGE_SOUND];
    s[QK_ENV] = s[QK_VCFLFO] = s[QK_VCOLFO] = s[QK_VCALFO] = 0;
    c.publish();
    return qbus().P;
}
// The largest change from one control step to the next over v = 0..127: in
// level (dB) and in centroid (semitones); set(P, v) sets the value.
struct StepMax { double db, st; int at_db, at_st; };
template <class Set> static StepMax range_steps(int note, Set set, int v0 = 0, int v1 = 127) {
    StepMax s = {0, 0, -1, -1};
    RangeFeat prev = {0, 0};
    for (int v = v0; v <= v1; v++) {
        QuartetParams P = range_base();
        set(P, v);
        const RangeFeat f = range_feat(P, note);
        if (v > v0) {
            const double d = std::fabs(f.db - prev.db), c = 12 * std::fabs(f.cent - prev.cent);
            if (d > s.db) { s.db = d; s.at_db = v; }
            if (c > s.st) { s.st = c; s.at_st = v; }
        }
        prev = f;
    }
    return s;
}

static void test_ranges() {
    // the laws: ends, monotone, even
    CHECK(q_lpf(0) == 0.0f && std::fabs(20.0f * std::exp2(q_lpf(127)) - 10000.0f) < 1.0f, "LPF: %g .. %g Hz at C4",
          20.0 * std::exp2(q_lpf(0)), 20.0 * std::exp2(q_lpf(127)));
    // RESONANCE: even in dB of emphasis below k = 4 over 0..kQResTame, then
    // the zone 120-127, k linear from just above 4 to kQResMax
    bool mono = true, below = true, zone = true;
    double emin = 1e9, emax = 0;
    for (int v = 0; v < 128; v++) {
        const float k = q_resk((uint8_t)v);
        if (v <= kQResTame) below = below && k < 4.0f;
        else zone = zone && k > 4.0f && std::fabs(k - (4.0f + (kQResMax - 4.0f) * (float)(v - kQResTame) / 8.0f)) < 1e-5f;
        if (v > 0) {
            mono = mono && k > q_resk((uint8_t)(v - 1)) && q_lpf((uint8_t)v) > q_lpf((uint8_t)(v - 1));
            if (v <= kQResTame) {
                const double e = emph_db(k) - emph_db(q_resk((uint8_t)(v - 1)));
                emin = std::min(emin, e);
                emax = std::max(emax, e);
            }
        }
    }
    const double step = (kQResTopDb - 20 * std::log10(0.25)) / kQResTame;
    CHECK(kQResTame == 119 && q_resk(0) == 0.0f && std::fabs(emph_db(q_resk(kQResTame)) - kQResTopDb) < 0.05 && below &&
              zone && mono && std::fabs(q_resk(127) - kQResMax) < 1e-5f,
          "RESONANCE: k %g .. %g (emphasis %.2f dB at %d, want %g), below 4 to %d %d, the zone %d, increasing %d, top %g",
          q_resk(0), q_resk(kQResTame), emph_db(q_resk(kQResTame)), kQResTame, kQResTopDb, kQResTame, below, zone, mono,
          q_resk(127));
    CHECK(emin > step - 0.01 && emax < step + 0.01, "RESONANCE: emphasis steps %.3f .. %.3f dB, want %.3f each", emin, emax, step);
    double old_top = 0;  // the old law's largest emphasis step below self-oscillation (k < 4)
    for (int v = 1; old_res(v) * kQResMax < 4.0f; v++)  // to 95: k(96) > 4
        old_top = std::max(old_top, emph_db(old_res(v) * kQResMax) - emph_db(old_res(v - 1) * kQResMax));
    const double vcf_top_new = kQVcfLfoMax * (1.0 - (126.0 / 127) * (126.0 / 127)), vcf_top_old = old_vcf_lfo(127) - old_vcf_lfo(126);
    std::printf("ranges: LPF 20 Hz .. %.0f Hz at C4, %.4f octave a step (was 0.0785); RESONANCE %.3f dB of emphasis a step, "
                "k up to %.3f at %d, self-oscillation 120-127, k %.3f .. %.3f (the old law: up to %.2f dB a step below k = 4, "
                "then self-oscillation from 96); VCF<LFO +-%.1f octaves, top step %.4f octave (was %.4f)\n",
                20.0 * std::exp2(q_lpf(127)), kQLpfSpan / 127, step, q_resk(kQResTame), kQResTame, q_resk(120), q_resk(127),
                old_top, kQVcfLfoMax, vcf_top_new, vcf_top_old);
    CHECK(vcf_top_new < 0.5 * vcf_top_old, "VCF<LFO: the top step %.4f is not under half the old %.4f", vcf_top_new, vcf_top_old);

    // the conversion tables, recomputed in double: the new value nearest the
    // old one's, in octaves (LPF), dB of emphasis (RES below k = 4, among
    // 0..kQResTame), k (RES from k = 4, among the zone) and octaves of depth
    // (VCF<LFO); ties to the lower value
    {
        int bad = 0;
        const double bot = 20 * std::log10(0.25);
        for (int v = 0; v < 128; v++) {
            int bl = 0, br = 0, bv = 0;
            double dl = 1e9, dr = 1e9, dv = 1e9;
            const double o = 9.9657843 * v / 127, k = 5.3333 * v / 127, D = 4.0 * (v / 127.0) * (v / 127.0);
            for (int n = 0; n < 128; n++) {
                const double a = std::fabs(std::log2(10000.0 / 20.0) * n / 127 - o);
                if (a < dl - 1e-12) { dl = a; bl = n; }
                if (k < 4.0 && n <= kQResTame) {
                    const double b = std::fabs(bot + (kQResTopDb - bot) * n / kQResTame - emph_db(k));
                    if (b < dr - 1e-12) { dr = b; br = n; }
                }
                if (k >= 4.0 && n > kQResTame) {
                    const double b = std::fabs(4.0 + ((double)kQResMax - 4.0) * (n - kQResTame) / 8 - k);
                    if (b < dr - 1e-12) { dr = b; br = n; }
                }
                const double c = std::fabs(kQVcfLfoMax * (n / 127.0) * (n / 127.0) - D);
                if (c < dv - 1e-12) { dv = c; bv = n; }
            }
            bad += (kQOldLpf[v] != bl) + (kQOldRes[v] != br) + (kQOldVcfLfo[v] != bv);
        }
        CHECK(bad == 0, "the conversion tables: %d entries differ from the double-precision nearest", bad);
    }
    // the built-ins and SET1 kept their sound: each converted value is the
    // table's for the old one (frozen here); preset 7 self-oscillates with
    // its sources off, as it did before the laws of 2026-12-18
    {
        static const uint8_t old_builtin[8][3] = {{30, 80, 26}, {45, 46, 65}, {0, 95, 13}, {0, 70, 49},
                                                  {0, 70, 86}, {0, 45, 66}, {0, 47, 110}, {0, 85, 55}};  // VCF<LFO, LPF, RES
        static const uint8_t old_set1[6][2] = {{102, 31}, {86, 48}, {102, 31}, {102, 31}, {102, 31}, {102, 31}};  // LPF, RES
        int bad = 0;
        for (int p = 0; p < kNumQPresets; p++) {
            const uint8_t *s = kQPresets[p].knob[QPAGE_SOUND];
            bad += s[QK_VCFLFO] != kQOldVcfLfo[old_builtin[p][0]] || s[QK_LPF] != kQOldLpf[old_builtin[p][1]] ||
                   s[QK_RES] != kQOldRes[old_builtin[p][2]];
        }
        for (int p = 0; p < kNumQSet1; p++) {
            const uint8_t *s = kQSet1[p].p.knob[QPAGE_SOUND];
            bad += s[QK_LPF] != kQOldLpf[old_set1[p][0]] || s[QK_RES] != kQOldRes[old_set1[p][1]] || s[QK_VCFLFO] != 0;
        }
        CHECK(bad == 0, "%d presets not converted by the tables", bad);
        CHECK(kQPresets[6].wave == QWS_OFF && q_resk(kQPresets[6].knob[QPAGE_SOUND][QK_RES]) > 4.0f,
              "preset 7 does not self-oscillate with its sources off");
        // what the conversion keeps: SET1 pad 1, Nuno's by ear
        const double dl = 12 * std::fabs(q_lpf(kQSet1[0].p.knob[QPAGE_SOUND][QK_LPF]) - old_lp_oct(102));
        const double de = std::fabs(emph_db(q_resk(kQSet1[0].p.knob[QPAGE_SOUND][QK_RES])) - emph_db(old_res(31) * kQResMax));
        std::printf("ranges: SET1 pad 1 converted: cutoff %.2f semitones, emphasis %.2f dB from the old\n", dl, de);
        CHECK(dl <= 6 * kQLpfSpan / 127 + 1e-4 && de <= step / 2 + 0.01, "SET1 pad 1: cutoff %.2f st, emphasis %.2f dB off", dl, de);
    }
    // a save from before (no record 18) is converted; a new one is not
    {
        pstest::absent();
        pb_init(pbanks());
        static QuartetCtl c;
        c.init();
        uint8_t buf[64];
        PsWriter w = {buf, sizeof buf, true};
        uint8_t s[8] = {50, 45, 0, 0, 0, 73, 102, 86};  // old: VCF<LFO 45, LPF 102, RES 86
        w.raw(1, s, 8);
        w.u8(4, 3);  // the old wave list's PULSE 2 (30 %)
        const PsReader r = {buf, (uint32_t)(sizeof buf - w.room)};
        c.recall_fields(r);
        CHECK(c.wave == QWS_P1, "an old save's PULSE 30 %% is step %d, not PULSE 40 %%", c.wave);
        const uint8_t *k = c.knob[QPAGE_SOUND];
        CHECK(k[QK_VCFLFO] == kQOldVcfLfo[45] && k[QK_LPF] == kQOldLpf[102] && k[QK_RES] == kQOldRes[86] && k[QK_ENV] == 73,
              "an old save not converted: %d %d %d", k[QK_VCFLFO], k[QK_LPF], k[QK_RES]);
        w.u8(18, kQLaws);
        const PsReader r2 = {buf, (uint32_t)(sizeof buf - w.room)};
        c.recall_fields(r2);
        CHECK(k[QK_VCFLFO] == 45 && k[QK_LPF] == 102 && k[QK_RES] == 86 && c.wave == 3, "a new save converted: %d %d %d, wave %d",
              k[QK_VCFLFO], k[QK_LPF], k[QK_RES], c.wave);
        // the old wave list, step by step: the same kind of wave, the width
        // nearest in log (old 40, 30, 20, 10 % pulses; new 40, 20, 10 %), and
        // the old OFF (8, past the new list) read as OFF
        static const int old_w[9] = {QW_TRI, QW_SQUARE, QW_PULSE, QW_PULSE, QW_PULSE, QW_PULSE, QW_PWM, QW_SAW, QW_OFF};
        static const float old_pw[9] = {0.5f, 0.5f, 0.4f, 0.3f, 0.2f, 0.1f, 0.5f, 0.5f, 0.5f};
        int bad = 0;
        for (int i = 0; i < kQOldWaves; i++) {
            int best = -1;
            for (int n = 0; n < NUM_QWS; n++)
                if (kQWsWave[n] == old_w[i] &&
                    (best < 0 || std::fabs(std::log(kQWsWidth[n] / old_pw[i])) < std::fabs(std::log(kQWsWidth[best] / old_pw[i]))))
                    best = n;
            bad += kQOldWave[i] != best;
            uint8_t b2[16];
            PsWriter w2 = {b2, sizeof b2, true};
            w2.u8(4, (uint8_t)i);
            const PsReader r3 = {b2, (uint32_t)(sizeof b2 - w2.room)};
            c.wave = QWS_SAW;
            c.recall_fields(r3);
            bad += c.wave != best;
        }
        CHECK(bad == 0, "the old wave steps: %d converted wrong", bad);
    }

    // Measured, one voice, a saw (range_base): the largest change a single
    // step makes, the old law against the new.
    // The cutoff, at C3 and C4, resonance k 1.3 (SET1 pad 1's).
    for (int note : {48, 60}) {
        const StepMax o = range_steps(note, [](QuartetParams &P, int v) { P.lp_oct = old_lp_oct(v); P.res = old_res(31); });
        const StepMax n = range_steps(note, [](QuartetParams &P, int v) { P.lp_oct = q_lpf((uint8_t)v); P.res = old_res(31); });
        const StepMax t = range_steps(note, [](QuartetParams &P, int v) { P.lp_oct = old_lp_oct(v); P.res = old_res(31); }, 113, 127);
        std::printf("ranges: cutoff at note %d, a step: old %.2f dB (at %d), %.2f st (at %d); new %.2f dB (at %d), %.2f st (at %d); "
                    "old above 9.5 kHz %.3f st\n", note, o.db, o.at_db, o.st, o.at_st, n.db, n.at_db, n.st, n.at_st, t.st);
        CHECK(n.db < o.db && n.st < o.st, "the cutoff's steps did not shrink at note %d", note);
        CHECK(t.st < 0.25 * o.st, "the old cutoff above 9.5 kHz: %.3f st a step, not under a quarter of its largest (%.3f) at note %d", t.st, o.st, note);
    }
    // The resonance, at C3, cutoff 1.55 kHz at C4, below self-oscillation:
    // the old law to 95 (k(96) > 4), the new to kQResTame.
    {
        const StepMax o = range_steps(48, [](QuartetParams &P, int v) { P.lp_oct = old_lp_oct(80); P.res = old_res(v); }, 0, 95);
        const StepMax n = range_steps(48, [](QuartetParams &P, int v) {
            P.lp_oct = old_lp_oct(80);
            P.res = q_resk((uint8_t)v) / kQResMax;
        }, 0, kQResTame);
        std::printf("ranges: resonance at C3 below self-oscillation, a step: old %.2f dB (at %d), %.2f st (at %d); new %.2f dB "
                    "(at %d), %.2f st (at %d)\n", o.db, o.at_db, o.st, o.at_st, n.db, n.at_db, n.st, n.at_st);
        CHECK(n.db < 0.5 * o.db && n.st < 0.5 * o.st, "the resonance's steps did not halve");
    }
    // Self-oscillation: every source off (the -80 dB floor only), C3 held,
    // cutoff 1.55 kHz at C4: silent at kQResTame, then every step of the
    // zone oscillates, louder with k; the old law's top as loud as the new.
    {
        QuartetParams P = range_base();
        P.wave = QW_OFF;
        P.lp_oct = old_lp_oct(80);
        P.res = old_res(127);
        const double o = range_feat(P, 48).db;
        double lv[128];
        bool up = true;
        for (int v = kQResTame; v < 128; v++) {
            P.res = q_resk((uint8_t)v) / kQResMax;
            lv[v] = range_feat(P, 48).db;
            if (v > kQResTame + 1) up = up && lv[v] > lv[v - 1];
        }
        std::printf("ranges: sources off: RES %d %.1f dB rms, 120 %.1f, 127 %.1f (the old top %.1f)\n", kQResTame,
                    lv[kQResTame], lv[120], lv[127], o);
        CHECK(lv[kQResTame] < -70 && lv[120] > -30 && up && std::fabs(lv[127] - o) < 0.5,
              "self-oscillation: %d %.1f dB, 120 %.1f, 127 %.1f, rising %d, old top %.1f", kQResTame, lv[kQResTame], lv[120],
              lv[127], up, o);
    }
    // from the floor alone a low resonance swells slowly (the growth is per
    // cycle): C3, cutoff 130 Hz, the time to 6 dB below the final level
    {
        QuartetParams P = range_base();
        P.wave = QW_OFF;
        P.lp_oct = old_lp_oct(40);
        double t[2];
        const int vs[2] = {120, 127};
        for (int j = 0; j < 2; j++) {
            P.res = q_resk((uint8_t)vs[j]) / kQResMax;
            static QuartetMod m;
            static QuartetVoice v;
            m.init();
            v.init(1);
            std::vector<float> y;
            for (long b = 0; b < 2 * (long)kControlRate; b++) {
                m.block(P);
                float buf[kBlock] = {0};
                v.note = 48; v.gate = true; v.trig = 1; v.detune = 0.0f;
                v.render(P, m, buf);
                y.insert(y.end(), buf, buf + kBlock);
            }
            const size_t W = 960, n = y.size();
            double fin = 0;
            for (size_t i = n - 24000; i < n; i++) fin += (double)y[i] * y[i];
            fin = std::sqrt(fin / 24000);
            t[j] = -1;
            for (size_t s = 0; s + W <= n && t[j] < 0; s += W) {
                double e = 0;
                for (size_t i = s; i < s + W; i++) e += (double)y[i] * y[i];
                if (std::sqrt(e / W) > 0.5 * fin) t[j] = (double)s / kSampleRate;
            }
        }
        std::printf("ranges: sources off, cutoff 130 Hz: -6 dB of the final level at %.2f s (120), %.2f s (127)\n", t[0], t[1]);
        CHECK(t[0] > 0 && t[0] < 1.5 && t[1] > 0 && t[1] < t[0], "the zone's onset from the floor: %.2f s, %.2f s", t[0], t[1]);
    }
}

// PORTAMENTO (2026-12-18, the JP-4's "1 sec/8va"): a constant rate. The
// controller publishes kQPortaMax q_sq(v) seconds an octave (0 with PORTA
// off); the voice moves 12 / (T kControlRate) semitones a block toward the
// note, never past it, and lands on it exactly, so n octaves take n T
// seconds (to a block), up or down, whatever the interval.
static void test_porta() {
    {
        static QuartetCtl c;
        pstest::absent();
        pb_init(pbanks());
        c.init();
        int bad = 0;
        for (int v = 0; v < 128; v++) {
            c.fader[QF_GLIDE] = (uint8_t)v;
            c.porta = true;
            c.publish();
            bad += qbus().P.glide_spo != kQPortaMax * q_sq((uint8_t)v);
            c.porta = false;
            c.publish();
            bad += qbus().P.glide_spo != 0.0f;
        }
        CHECK(bad == 0 && kQPortaMax == 1.0f, "PORTA time: %d values off the law", bad);
    }
    static QuartetMod m;
    static QuartetVoice v;
    QuartetParams P = range_base();
    // from 48 to 72 (2 octaves), back to 60 (1), up to 67 (a fifth), at T
    // seconds an octave; the pitch at each block's end
    for (float T : {1.0f, 0.25f, 0.05f}) {
        P.glide_spo = T;
        m.init();
        v.init(1);
        const float step = 12.0f / (T * kControlRate);
        const int seq[4] = {48, 72, 60, 67};
        int bad = 0, worst_blocks = 0;
        for (int k = 0; k < 4; k++) {
            const float from = k ? v.pitch : (float)seq[0], to = (float)seq[k];
            const long want = k ? (long)std::ceil(std::fabs(to - from) / step - 1e-4f) : 0;  // blocks to land
            long landed = -1;
            float prev = from;
            for (long b = 0; b < want + 10; b++) {
                m.block(P);
                float buf[kBlock] = {0};
                v.note = (uint8_t)seq[k]; v.gate = true; v.trig = 1; v.detune = 0.0f;
                v.render(P, m, buf);
                const float d = std::fabs(v.pitch - prev);
                // each block moves by the step (the last by the rest), toward the note
                if (v.pitch != to && std::fabs(d - step) > 1e-4f) bad++;
                if (std::fabs(to - v.pitch) > std::fabs(to - prev) + 1e-6f) bad++;
                if (landed < 0 && v.pitch == to) landed = b + 1;
                prev = v.pitch;
            }
            if (k == 0) { bad += landed != 1; continue; }  // the first note is not glided to
            bad += landed < 0 || std::labs(landed - want) > 1;
            worst_blocks = std::max(worst_blocks, (int)std::labs(landed - want));
            const double secs = landed / (double)kControlRate, oct = std::fabs(to - from) / 12.0;
            if (std::fabs(secs - oct * T) > 1.5 / kControlRate) bad++;
        }
        CHECK(bad == 0, "PORTA at %g s an octave: %d blocks off the constant rate (landing off by %d blocks)", T, bad, worst_blocks);
    }
    // PORTA off (glide_spo 0): the voice jumps to a new note in its first block
    {
        P.glide_spo = 0.0f;
        m.init();
        v.init(1);
        int bad = 0;
        for (int note : {48, 72, 41}) {
            m.block(P);
            float buf[kBlock] = {0};
            v.note = (uint8_t)note; v.gate = true; v.trig = 1; v.detune = 0.0f;
            v.render(P, m, buf);
            bad += v.pitch != (float)note;
        }
        CHECK(bad == 0, "PORTA off: the pitch did not jump");
    }
    std::printf("porta: constant rate, n octaves in n x %.2f s at the top, %.3f s at half travel\n", kQPortaMax,
                kQPortaMax * q_sq(64));
}

// A C minor 7 chord (velocity 96) for 2 s through the controller (preset p,
// VOLUME vol: <0 keeps the power-on volume), the four voices, the Ensemble
// and, with stage, the output stage: the peak, and whether the stage acted.
static double chord_peak(int p, int vol, bool stage, bool *over) {
    static QuartetCtl c;
    static QuartetMod qm;
    static QuartetVoice qv[kQVoices];
    static QEnsemble ens;
    c.init();
    c.apply_preset(p);
    if (vol >= 0) c.fader[QF_VOL] = (uint8_t)vol;
    qm.init();
    for (int i = 0; i < kQVoices; i++) qv[i].init((uint32_t)i + 1);
    ens.init();
    uint32_t restart_seen = qbus().restart;
    for (uint8_t n : {48, 51, 55, 58}) c.midi(0x90, n, 96);
    double pk = 0;
    bool ov = false;
    for (long b = 0; b < (long)(2 * kControlRate); b++) {
        c.tick();
        QuartetBus &B = qbus();
        if (B.restart != restart_seen) { restart_seen = B.restart; qm.restart(); }
        qm.block(B.P);
        float buf[kBlock] = {0}, ext[kBlock] = {0}, bl[kBlock], br[kBlock];
        for (int i = 0; i < kQVoices; i++) {
            qv[i].note = B.note[i];
            qv[i].gate = B.gate[i];
            qv[i].trig = B.trig[i];
            qv[i].detune = B.detune[i];
            qv[i].render(B.P, qm, ext, buf);
        }
        ens.process(B.ensemble, buf, bl, br);
        if (stage && q_out_stage(bl, br, kBlock)) ov = true;
        for (int i = 0; i < kBlock; i++) pk = std::fmax(pk, std::fmax(std::fabs(bl[i]), std::fabs(br[i])));
    }
    if (over) *over = ov;
    return pk;
}

// Every preset sounds: a C minor 7 chord (velocity 96) through the
// controller, the four voices and the Ensemble reaches -20 dBFS within 2 s.
static void test_presets_audible() {
    std::printf("presets, C minor 7 for 2 s, peak:");
    for (int p = 0; p < kNumQPresets; p++) {
        const double pk = chord_peak(p, -1, false);
        std::printf(" %d %.1f dB;", p + 1, 20 * std::log10(pk));
        CHECK(pk > 0.1, "preset %d (%s) peaks at %.3f", p + 1, kQPresets[p].name, pk);
    }
    std::printf("\n");
}

// Clicks (2026-12-05, Nuno: "they are very click"): a preset change and the
// VCA GATE switch while a chord sounds must not step the output. Before the
// fixes this scene measured 352 (tests/click_metric.h) at the change from
// pluck bass (sustain 0, decayed) to resonance keys (sustain 1: the VCA
// jumped from 0 to 1) and 24 at VCA GATE; now the sustain level and the
// VCA's source move in 3 ms and both measure 0.
static double q_click_scene(int preset, int change_preset, bool vca_gate_switch) {
    static QuartetCtl c;
    static QuartetMod m;
    static QuartetVoice v[kQVoices];
    static QEnsemble ens;
    c.init();
    c.apply_preset(preset);
    m.init();
    for (int i = 0; i < kQVoices; i++) v[i].init((uint32_t)i + 1);
    ens.init();
    uint32_t rs = qbus().restart;
    const uint8_t chord[4] = {48, 55, 60, 63};
    std::vector<float> L;
    const long blocks = (long)(2.0f * kControlRate), at = (long)(1.5f * kControlRate);
    for (long b = 0; b < blocks; b++) {
        if (b == 10) for (uint8_t n : chord) c.midi(0x90, n, 100);
        if (b == at) {
            if (vca_gate_switch) c.midi(0xBF, 116, 127);
            else c.apply_preset(change_preset);
        }
        c.tick();
        QuartetBus &B = qbus();
        if (B.restart != rs) { rs = B.restart; m.restart(); }
        m.block(B.P);
        float buf[kBlock] = {0}, ext[kBlock] = {0}, l[kBlock], r[kBlock];
        for (int i = 0; i < kQVoices; i++) {
            v[i].note = B.note[i]; v[i].gate = B.gate[i]; v[i].trig = B.trig[i]; v[i].detune = B.detune[i];
            v[i].render(B.P, m, ext, buf);
        }
        ens.process(B.ensemble, buf, l, r);
        for (int i = 0; i < kBlock; i++) L.push_back(l[i]);
    }
    const size_t c0 = (size_t)(at - 30) * kBlock, c1 = (size_t)(at + 300) * kBlock;
    return click_ratio(L.data(), L.size(), c0, c1);
}

static void test_clicks() {
    const double r1 = q_click_scene(5, 6, false);  // pluck bass -> resonance keys
    const double r2 = q_click_scene(0, 0, true);   // power-on chord, VCA GATE on
    std::printf("clicks: preset change with a chord held %.1f, VCA GATE switch %.1f (click measure; 352 and 24 with the code before the fixes)\n", r1, r2);
    CHECK(r1 < 4.0 && r2 < 4.0, "a click: preset change %.1f, VCA GATE %.1f", r1, r2);
}

// The ensemble's read point just behind the write point (2026-12-14, after
// freak::Delay's overrun): rp = w - d in (-2^-15, 0) wraps to rp + kQEnsLen,
// which rounds to kQEnsLen exactly, and buf[kQEnsLen] (the next member, w) was read
// as a float. Position kQEnsLen is position 0 with f = 0: the read gives buf[0].
static void test_ensemble_wrap() {
    static QEnsemble e;
    e.init();
    e.buf[0] = 0.25f;
    e.w = 5;
    const float d = 5.00001f;
    const float rp = (float)e.w - d + (float)kQEnsLen;
    const float y = e.read(d);
    CHECK(rp == (float)kQEnsLen && y == 0.25f, "quartet ensemble: read point just behind the write point: rp + kQEnsLen = %.6f, read %g (want buf[0] = 0.25)", rp, y);
}

// DRIFT (2026-12-28; Nuno: "sometimes it feels out of tune ... it comes in
// cycles", in UNISON at DETUNE 0, PORTA off, VCO<LFO 0, Ensemble off; then
// "add the drift knob, set all presets without drift"). Until then every
// voice wandered +-3 cents, a new target every 1.5 s, voices struck
// together in step: four voices on one key a few cents apart drift in and
// out of phase. Now MOD knob 4, 0 in every preset.
static void test_drift() {
    // every preset, built-in and SET1, without drift; power-on too
    {
        int bad = 0;
        for (int p = 0; p < kNumQPresets; p++) bad += kQPresets[p].knob[QPAGE_MOD][QM_DRIFT] != 0;
        for (int k = 0; k < kNumQSet1; k++) bad += kQSet1[k].p.knob[QPAGE_MOD][QM_DRIFT] != 0;
        CHECK(bad == 0, "drift: %d presets with DRIFT", bad);
        pstest::absent();
        pb_init(pbanks());
        qc.init();
        CHECK(qbus().P.drift == 0.0f, "drift: on at power-on (%g)", qbus().P.drift);
        CHECK(q_drift(0) == 0.0f && std::fabs(q_drift(127) - kQDriftCents * 0.01f) < 1e-9f, "drift: the law's ends");
    }
    // MOD knob 4 (CC 44) moves DRIFT and nothing else
    {
        qc.init();
        uint8_t before[NUM_QV];
        for (int id = 0; id < NUM_QV; id++) before[id] = qc.val(id);
        cc1(44, 64);  // the MOD page: the first move anchors
        cc1(44, 0);
        cc1(44, 127);  // caught up at the end of travel
        int bad = 0;
        for (int id = 0; id < NUM_QV; id++)
            if (id != QV_MOD + QM_DRIFT) bad += qc.val(id) != before[id];
        CHECK(qc.knob[QPAGE_MOD][QM_DRIFT] == 127 && bad == 0 && qbus().P.drift == q_drift(127),
              "drift: MOD knob 4 at %d, %d other values moved, P.drift %g", qc.knob[QPAGE_MOD][QM_DRIFT], bad, qbus().P.drift);
    }
    // saves: before laws 3 MOD knob 4 was free, so any value there is no
    // drift; a laws-3 save keeps it
    for (int laws : {0, 2, 3}) {
        uint8_t buf[64];
        PsWriter w = {buf, sizeof buf, true};
        const uint8_t mod[8] = {60, 64, 64, 99, 21, 0, 0, 60};
        w.raw(1 + QPAGE_MOD, mod, 8);
        w.u8(17, 0);
        if (laws) w.u8(18, (uint8_t)laws);
        const PsReader r = {buf, (uint32_t)(sizeof buf - w.room)};
        qc.apply_preset(0);
        qc.recall_fields(r);
        const int want = laws >= 3 ? 99 : 0;
        CHECK(qc.knob[QPAGE_MOD][QM_DRIFT] == want, "drift: a save under laws %d recalls DRIFT %d, not %d", laws ? laws : 1,
              qc.knob[QPAGE_MOD][QM_DRIFT], want);
    }
    {   // and a save written now keeps it
        qc.apply_preset(0);
        qc.knob[QPAGE_MOD][QM_DRIFT] = 77;
        uint8_t buf[kPsSlotBytes];
        const PsReader r = pstest::records(qc, buf, sizeof buf);
        qc.apply_preset(1);
        qc.recall_fields(r);
        CHECK(qc.knob[QPAGE_MOD][QM_DRIFT] == 77, "drift: a new save recalls DRIFT %d, not 77", qc.knob[QPAGE_MOD][QM_DRIFT]);
    }
    // DRIFT 0: every voice exactly on its note, block after block, whatever
    // its wander (which runs regardless): dt is note_dt of the note alone
    {
        QuartetParams P = base_params();
        P.drift = 0.0f;
        int bad = 0;
        for (int range : {-2, 0, 1})
            for (int note : {33, 48, 60, 69, 84}) {
                P.range = range;
                QuartetMod m;
                m.init();
                m.restart();
                QuartetVoice v[kQVoices];
                float out[kBlock];
                for (int i = 0; i < kQVoices; i++) { v[i].init((uint32_t)i + 1); v[i].note = (uint8_t)note; v[i].gate = true; v[i].trig++; }
                const float want = QuartetVoice::note_dt((float)note + 12.0f * (float)range);
                for (int b = 0; b < 30 * 3000; b++) {
                    m.block(P);
                    for (int i = 0; i < kQVoices; i++) {
                        v[i].render(P, m, out);
                        bad += v[i].dt != want;
                    }
                }
            }
        CHECK(bad == 0, "drift 0: %d blocks off the note", bad);
    }
    // DRIFT at the top: within +-kQDriftCents, at most 2 cents a second,
    // new targets 10-20 s apart and never in the same block for two voices
    // struck together; back to 0, on the note at the next block within the
    // oscillator's own grain: its increment moves to a new value in four
    // quarter-steps a sub-block and can stop short by less than 2 ulps
    // (2.4e-7 relative, 4e-4 cents), the same for voices that move alike
    // (UNISON, below: identical to the bit)
    {
        QuartetParams P = base_params();
        P.drift = q_drift(127);
        QuartetMod m;
        m.init();
        m.restart();
        QuartetVoice v[kQVoices];
        float out[kBlock];
        for (int i = 0; i < kQVoices; i++) { v[i].init((uint32_t)i + 1); v[i].note = 60; v[i].gate = true; v[i].trig++; }
        const double base = QuartetVoice::note_dt(60.0f);
        // rate: from the wander itself, per block (the model), and from the
        // pitch over 0.1 s (per block, dt moves 7e-4 cents, near the float
        // grain of a pitch near 60, 4e-4 cents: block-to-block differences
        // measure rounding)
        double worst = 0, rate = 0, rate_dt = 0, spread = 0, prevx[kQVoices];
        std::vector<double> hist[kQVoices];
        for (int i = 0; i < kQVoices; i++) prevx[i] = v[i].drift;
        float tgt[kQVoices];
        long last[kQVoices], same = 0, short_hold = 0, long_hold = 0, changes = 0;
        for (int i = 0; i < kQVoices; i++) { tgt[i] = v[i].drift_target; last[i] = -1; }
        const long nb = 120L * 3000;
        for (long b = 0; b < nb; b++) {
            m.block(P);
            double c[kQVoices];
            int changed = 0;
            for (int i = 0; i < kQVoices; i++) {
                v[i].render(P, m, out);
                c[i] = 1200.0 * std::log2((double)v[i].dt / base);
                worst = std::max(worst, std::fabs(c[i]));
                rate = std::max(rate, std::fabs((double)v[i].drift - prevx[i]) * kQDriftCents * 3000.0);
                prevx[i] = v[i].drift;
                hist[i].push_back(c[i]);
                if (b >= 300) rate_dt = std::max(rate_dt, std::fabs(c[i] - hist[i][b - 300]) * 10.0);
                if (v[i].drift_target != tgt[i]) {
                    tgt[i] = v[i].drift_target;
                    changed++;
                    changes++;
                    if (last[i] >= 0) {
                        short_hold += b - last[i] < (long)(kQDriftHoldMin * 3000) - 1;
                        long_hold += b - last[i] > (long)(kQDriftHoldMax * 3000) + 1;
                    }
                    last[i] = b;
                }
            }
            same += changed > 1;
            spread = std::max(spread, *std::max_element(c, c + kQVoices) - *std::min_element(c, c + kQVoices));
        }
        std::printf("drift at the top, 4 voices on C4, 120 s: |offset| <= %.2f cents, spread up to %.2f, at most %.3f cents/s "
                    "(%.3f over 0.1 s), %ld new targets\n", worst, spread, rate, rate_dt, changes);
        CHECK(worst <= kQDriftCents + 0.05, "drift: %.2f cents off at the top", worst);
        CHECK(rate <= 2.0 * kQDriftCents / kQDriftTau * 1.001 && rate_dt <= 2.0 * kQDriftCents / kQDriftTau * 1.02,
              "drift: %.3f cents a second (%.3f over 0.1 s)", rate, rate_dt);
        CHECK(spread > 2.0, "drift at the top: the voices stay within %.2f cents", spread);
        CHECK(short_hold == 0 && long_hold == 0 && changes >= 4 * 5, "drift: holds out of 10-20 s (%ld short, %ld long, %ld changes)",
              short_hold, long_hold, changes);
        CHECK(same == 0, "drift: voices struck together take new targets in the same block (%ld times)", same);
        P.drift = 0.0f;
        m.block(P);
        int bad = 0;
        for (int i = 0; i < kQVoices; i++) {
            v[i].render(P, m, out);
            bad += std::fabs((double)v[i].dt / QuartetVoice::note_dt(60.0f) - 1.0) > 2.4e-7;
        }
        CHECK(bad == 0, "drift: back at 0, %d voices still off the note", bad);
    }
    // Nuno's case, through the controller: SET1 pad 1 (UNISON), DETUNE 0,
    // PORTA off, Ensemble off, VCO<LFO 0. The four voices identical in pitch
    // at every block, and the level steady (the old drift: 0.5-5.6 cents
    // apart, the level swinging 2.9 dB at C3 and 6.6 dB at C4)
    {
        pstest::absent();
        pb_init(pbanks());
        qc.init();
        qset1_panel(qc, 0);
        qc.fader[QF_DETUNE] = 0;
        qc.tick();
        CHECK(qc.mode == QMODE_UNISON && !qc.porta && !qc.ensemble && qc.knob[QPAGE_SOUND][QK_VCOLFO] == 0,
              "drift: SET1 pad 1 is not UNISON without PORTA, Ensemble or VCO<LFO");
        QuartetMod m;
        m.init();
        QuartetVoice v[kQVoices];
        for (int i = 0; i < kQVoices; i++) v[i].init((uint32_t)i + 1);
        uint32_t restart_seen = qbus().restart;
        for (int note : {48, 60}) {
            qc.midi(0x90, (uint8_t)note, 100);
            std::vector<float> y;
            long apart = 0;
            for (int b = 0; b < 6 * 3000; b++) {
                qc.tick();
                QuartetBus &B = qbus();
                if (B.restart != restart_seen) { restart_seen = B.restart; m.restart(); }
                m.block(B.P);
                float buf[kBlock] = {0};
                for (int i = 0; i < kQVoices; i++) {
                    v[i].note = B.note[i]; v[i].gate = B.gate[i]; v[i].trig = B.trig[i]; v[i].detune = B.detune[i];
                    v[i].render(B.P, m, buf);
                }
                for (int i = 1; i < kQVoices; i++) apart += v[i].dt != v[0].dt;
                y.insert(y.end(), buf, buf + kBlock);
            }
            qc.midi(0x80, (uint8_t)note, 0);
            double lo = 1e9, hi = -1e9;
            for (size_t w = 24000; w + 2400 <= y.size(); w += 2400) {
                double s2 = 0;
                for (size_t i = w; i < w + 2400; i++) s2 += (double)y[i] * y[i];
                const double db = 10.0 * std::log10(s2 / 2400 + 1e-30);
                lo = std::min(lo, db);
                hi = std::max(hi, db);
            }
            std::printf("drift: UNISON at DETUNE 0, note %d: voices apart in %ld blocks, the level swings %.2f dB\n", note, apart, hi - lo);
            CHECK(apart == 0 && hi - lo < 1.0, "drift: UNISON at DETUNE 0, note %d: %ld blocks apart, %.2f dB of swing", note, apart, hi - lo);
        }
    }
}

int main() {
    test_ensemble_wrap();
    test_q_g();
    test_clicks();
    test_tanh();
    test_gains();
    test_ladder_linear();
    test_threshold();
    test_self_oscillation();
    test_solver();
    test_lag_vs_implicit();
    test_ladder4();
    test_ota_cascade();
    test_oscillators();
    test_pitch();
    test_envelope();
    test_mod();
    test_bounds();
    test_ensemble();
    test_input();
    test_assign_cards();
    test_keys();
    test_pedal();
    test_controls();
    test_saved_presets();
    test_banks();
    test_bypass();
    test_drive();
    test_feedback();
    test_presets_audible();
    test_ranges();
    test_porta();
    test_drift();
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("quartet: all tests passed\n");
    return 0;
}
