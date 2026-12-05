// Host tests for the prism patch (lib/prism_fft.h, lib/prism_engine.h,
// lib/prism_ctl.h).
//   make test_prism
//
// The transforms against direct sums; the window's constant overlap-add
// (3/2 exactly); the transport (window, transform, inverse, overlap-add)
// returning its input to float precision; the whole engine transparent at
// its neutral settings, with the stated latency; SHIFT and STRETCH moving a
// sine where they should; TUNE putting noise's energy on the comb's
// partials; FREEZE holding a spectrum after its source stops; GATE keeping
// only the loudest bins; the scheduler (every step done within its hop, no
// tick above its share plus the largest step); determinism; bounded output
// under random settings; the controller; every preset sounding.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <vector>

#include "../lib/prism_ctl.h"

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

static uint32_t g_rng = 12345;
static double urand() {  // [-1, 1)
    g_rng = g_rng * 1664525u + 1013904223u;
    return (double)(g_rng >> 8) / 8388608.0 - 1.0;
}

// ---- the transforms
static void test_fft() {
    static PrismFftTables T;
    T.init();
    // the tables
    double ts = 0, tw = 0;
    for (int j = 0; j <= kPN / 4; j++) ts = std::max(ts, std::fabs(T.s[j] - std::sin(2 * kPiD * j / kPN)));
    for (int t = 0; t < kPN; t++) { const double s = std::sin(kPiD * t / kPN); tw = std::max(tw, std::fabs(T.hann(t) - s * s)); }
    CHECK(ts < 2e-7 && tw < 2e-7, "tables: sine %.2g, window %.2g", ts, tw);
    // complex FFT, both signs, against the direct sum (m = 512)
    static PCpx x[kPM], y[kPM];
    std::vector<double> xr(kPM), xi(kPM);
    for (int j = 0; j < kPM; j++) { xr[j] = urand(); xi[j] = urand(); x[j].re = (float)xr[j]; x[j].im = (float)xi[j]; }
    double worst_c = 0, scale = 0;
    for (int sign = -1; sign <= 1; sign += 2) {
        for (int j = 0; j < kPM; j++) y[j] = x[j];
        pf_fft(y, sign, T);
        for (int k = 0; k < kPM; k++) {
            double sr = 0, si = 0;
            for (int j = 0; j < kPM; j++) {
                const double a = sign * 2 * kPiD * (double)((j * k) % kPM) / kPM;
                sr += xr[j] * std::cos(a) - xi[j] * std::sin(a);
                si += xr[j] * std::sin(a) + xi[j] * std::cos(a);
            }
            worst_c = std::max(worst_c, std::hypot(y[k].re - sr, y[k].im - si));
            scale = std::max(scale, std::hypot(sr, si));
        }
    }
    // the real forward transform (n = 1024) against the direct sum
    std::vector<double> r(kPN);
    for (int t = 0; t < kPN; t++) r[t] = urand();
    for (int j = 0; j < kPM; j++) { x[j].re = (float)r[2 * j]; x[j].im = (float)r[2 * j + 1]; }
    pf_fft(x, -1, T);
    pf_split(x, 0, kPM / 2 + 1, T);
    double worst_r = 0, sc_r = 0;
    for (int k = 0; k <= kPM; k++) {
        double sr = 0, si = 0;
        for (int t = 0; t < kPN; t++) {
            const double a = -2 * kPiD * (double)((t * k) % kPN) / kPN;
            sr += r[t] * std::cos(a);
            si += r[t] * std::sin(a);
        }
        double gr, gi;
        if (k == 0) { gr = x[0].re; gi = 0; }
        else if (k == kPM) { gr = x[0].im; gi = 0; }
        else { gr = x[k].re; gi = x[k].im; }
        worst_r = std::max(worst_r, std::hypot(gr - sr, gi - si));
        sc_r = std::max(sc_r, std::hypot(sr, si));
        if (k == 0 || k == kPM) CHECK(std::fabs(si) < 1e-9, "DC / Nyquist not real");
    }
    // the inverse: merge + FFT(+1) returns n times the signal
    pf_merge(x, 0, kPM / 2 + 1, T);
    pf_fft(x, +1, T);
    double worst_i = 0;
    for (int j = 0; j < kPM; j++) {
        worst_i = std::max(worst_i, std::fabs(x[j].re / kPN - r[2 * j]));
        worst_i = std::max(worst_i, std::fabs(x[j].im / kPN - r[2 * j + 1]));
    }
    std::printf("transforms: complex %.2g, real forward %.2g (relative to the largest bin); round trip %.2g\n",
                worst_c / scale, worst_r / sc_r, worst_i);
    CHECK(worst_c / scale < 2e-6 && worst_r / sc_r < 2e-6 && worst_i < 2e-6, "transforms off");
}

// ---- the window's constant overlap-add, and the transport alone
static void test_cola() {
    static PrismFftTables T;
    T.init();
    double worst = 0;
    for (int t = 0; t < kPH; t++) {
        double s = 0;
        for (int k = 0; k < 4; k++) { const double w = T.hann(t + k * kPH); s += w * w; }
        worst = std::max(worst, std::fabs(s - 1.5));
    }
    // window, forward, inverse, window, overlap-add: a random signal back
    const int len = 16 * kPN;
    std::vector<float> in(len), out(len + kPN, 0.0f);
    for (int i = 0; i < len; i++) in[i] = (float)urand();
    static PCpx x[kPM];
    for (int f0 = 0; f0 + kPN <= len; f0 += kPH) {
        for (int j = 0; j < kPM; j++) { x[j].re = in[f0 + 2 * j] * T.hann(2 * j); x[j].im = in[f0 + 2 * j + 1] * T.hann(2 * j + 1); }
        pf_fft(x, -1, T);
        pf_split(x, 0, kPM / 2 + 1, T);
        pf_merge(x, 0, kPM / 2 + 1, T);
        pf_fft(x, +1, T);
        const float sc = 1.0f / (1.5f * kPN);
        for (int j = 0; j < kPM; j++) {
            out[f0 + 2 * j] += x[j].re * T.hann(2 * j) * sc;
            out[f0 + 2 * j + 1] += x[j].im * T.hann(2 * j + 1) * sc;
        }
    }
    double err = 0;
    for (int i = kPN; i < len - kPN; i++) err = std::max(err, (double)std::fabs(out[i] - in[i]));
    std::printf("overlap-add: sum of w^2 over the 4 shifts = 3/2 within %.2g; transport error %.2g (signal +-1)\n", worst, err);
    CHECK(worst < 1e-6 && err < 2e-6, "COLA %.2g, transport %.2g", worst, err);
}

// ---- engine helpers
static PrismParams neutral() {
    PrismParams P = PrismParams();
    P.a = 0.005f; P.d = 0.2f; P.s = 1.0f; P.r = 0.2f;
    P.focus = 1.0f;
    P.stretch = 1.0f;
    P.cut = 1e6f;
    P.blur_c = 1.0f;
    P.level = 1.0f;
    P.dust_hz = 20.0f;
    return P;
}

struct Rig {
    PrismEngine e;
    float inr[kPInLen], outr[kPOutLen];
    void init() { e.init(inr, outr); }
};

// Run nb blocks; in(i) gives the input sample i (both sides), output L/R appended.
template <class In>
static void run(Rig &rig, PrismBus &B, long nb, In in, std::vector<float> &L, std::vector<float> &R, long &t) {
    float il[kBlock], ir[kBlock], l[kBlock], r[kBlock];
    for (long b = 0; b < nb; b++) {
        for (int i = 0; i < kBlock; i++) il[i] = ir[i] = in(t + i);
        rig.e.render(B, il, ir, l, r);
        for (int i = 0; i < kBlock; i++) { L.push_back(l[i]); R.push_back(r[i]); }
        t += kBlock;
    }
}

// power at frequency f (Goertzel) over x[a..b)
static double goertzel(const std::vector<float> &x, long a, long b, double f) {
    const double w = 2 * kPiD * f / kSampleRate, c = 2 * std::cos(w);
    double s1 = 0, s2 = 0;
    for (long i = a; i < b; i++) {
        const double h = 0.5 - 0.5 * std::cos(2 * kPiD * (double)(i - a) / (double)(b - a));
        const double s0 = x[i] * h + c * s1 - s2;
        s2 = s1; s1 = s0;
    }
    return (s1 * s1 + s2 * s2 - c * s1 * s2) / (double)((b - a) * (b - a));
}

// ---- transparency and latency
static void test_transparent() {
    static Rig rig;
    rig.init();
    static PrismBus B;
    B = PrismBus();
    B.P = neutral();
    B.P.input = 1.0f;  // 0.5 (L + R) = the signal
    std::vector<float> L, R;
    long t = 0;
    auto sig = [](long i) {
        return (float)(0.4 * std::sin(2 * kPiD * 440.0 * i / kSampleRate) + 0.2 * std::sin(2 * kPiD * 1234.5 * i / kSampleRate) +
                       0.1 * std::sin(2 * kPiD * 97.0 * i / kSampleRate + 1.0));
    };
    run(rig, B, (long)(2.0f * kControlRate), sig, L, R, t);
    double err = 0, pk = 0;
    for (long i = (long)kSampleRate; i < (long)L.size(); i++) {
        err = std::max(err, (double)std::fabs(L[i] - sig(i - kPLatency)));
        err = std::max(err, (double)std::fabs(R[i] - sig(i - kPLatency)));
        pk = std::max(pk, (double)std::fabs(sig(i)));
    }
    std::printf("neutral engine: output = input delayed by %d samples (%.1f ms), error %.2g of the peak %.2f\n", kPLatency,
                1000.0 * kPLatency / kSampleRate, err / pk, pk);
    CHECK(err / pk < 1e-4, "not transparent: %.3g", err / pk);
    // an impulse: its peak at the latency
    static Rig r2;
    r2.init();
    B.P = neutral();
    B.P.input = 1.0f;
    L.clear(); R.clear(); t = 0;
    run(r2, B, 400, [](long i) { return i == 5000 ? 1.0f : 0.0f; }, L, R, t);
    long at = 0;
    for (long i = 0; i < (long)L.size(); i++) if (std::fabs(L[i]) > std::fabs(L[at])) at = i;
    // bins 1 .. 383 of 512 pass: a band-limited impulse, peak 2 * 383 / 1024
    CHECK(at == 5000 + kPLatency && std::fabs(L[at] - 2.0f * (kPTop - 1) / kPN) < 0.01f, "impulse at %ld (%.4f), want %d (%.4f)", at, L[at],
          5000 + kPLatency, 2.0f * (kPTop - 1) / kPN);
}

// ---- shift and stretch
static void test_warp() {
    auto peak_of = [](float shift_hz, float stretch, double f_in) {
        static Rig rig;
        rig.init();
        static PrismBus B;
        B = PrismBus();
        B.P = neutral();
        B.P.input = 1.0f;
        B.P.shift = shift_hz / kPBinHz;
        B.P.stretch = stretch;
        std::vector<float> L, R;
        long t = 0;
        run(rig, B, (long)(1.0f * kControlRate), [f_in](long i) { return (float)(0.5 * std::sin(2 * kPiD * f_in * i / kSampleRate)); }, L, R, t);
        double best_f = 0, best = 0;
        for (double f = 100; f < 6000; f += 2) {
            const double p = goertzel(L, 24000, 48000, f);
            if (p > best) { best = p; best_f = f; }
        }
        return best_f;
    };
    const double a = peak_of(0, 2.0f, 1000.0), b = peak_of(300, 1.0f, 1000.0), c = peak_of(-250, 0.75f, 2000.0);
    std::printf("warp: 1000 Hz stretched x2 -> %.0f Hz; shifted +300 -> %.0f Hz; 2000 Hz x0.75 - 250 -> %.0f Hz\n", a, b, c);
    CHECK(std::fabs(a - 2000) <= 4 && std::fabs(b - 1300) <= 4 && std::fabs(c - 1250) <= 4, "warp off");
}

// ---- tune: noise onto the comb
static void test_tune() {
    static Rig rig;
    rig.init();
    static PrismBus B;
    B = PrismBus();
    B.P = neutral();
    B.P.noise = 1.0f;
    B.P.tune = 1.0f;
    B.P.focus = 0.4f;
    B.P.comb_type = PCOMB_HARMONIC;
    B.P.comb_count = 1;
    B.P.comb_note[0] = 57.0f;  // A3, 220 Hz
    B.P.comb_f0[0] = p_note_bins(57.0f);
    B.P.comb_version = 1;
    std::vector<float> L, R;
    long t = 0;
    run(rig, B, (long)(2.0f * kControlRate), [](long) { return 0.0f; }, L, R, t);
    double on = 0, off = 0;
    for (int h = 2; h <= 12; h++) {
        on += goertzel(L, 48000, 96000, 220.0 * h);
        off += goertzel(L, 48000, 96000, 220.0 * (h + 0.5));
    }
    const double db = 10 * std::log10(on / off);
    // without tune, the same comparison on plain noise
    static Rig r2;
    r2.init();
    B.P.tune = 0.0f;
    std::vector<float> L2, R2;
    t = 0;
    run(r2, B, (long)(2.0f * kControlRate), [](long) { return 0.0f; }, L2, R2, t);
    double on2 = 0, off2 = 0;
    for (int h = 2; h <= 12; h++) { on2 += goertzel(L2, 48000, 96000, 220.0 * h); off2 += goertzel(L2, 48000, 96000, 220.0 * (h + 0.5)); }
    const double db2 = 10 * std::log10(on2 / off2);
    std::printf("tune: noise on A3's partials vs between them: %+.1f dB (no tune: %+.1f dB)\n", db, db2);
    CHECK(db > 20 && std::fabs(db2) < 6, "tune %.1f dB, plain %.1f dB", db, db2);
}

// ---- freeze: the spectrum holds after the source stops
static void test_freeze() {
    static Rig rig;
    rig.init();
    static PrismBus B;
    B = PrismBus();
    B.P = neutral();
    B.P.input = 1.0f;
    std::vector<float> L, R;
    long t = 0;
    auto sine = [](long i) { return (float)(0.5 * std::sin(2 * kPiD * 523.25 * i / kSampleRate)); };
    run(rig, B, (long)(0.5f * kControlRate), sine, L, R, t);
    const double before = goertzel(L, 12000, 24000, 523.25);
    B.P.freeze = 1.0f;
    B.P.capture = 1;
    run(rig, B, (long)(0.1f * kControlRate), sine, L, R, t);
    run(rig, B, (long)(3.0f * kControlRate), [](long) { return 0.0f; }, L, R, t);  // the source stops
    const long n = (long)L.size();
    const double after = goertzel(L, n - 24000, n, 523.25), side = goertzel(L, n - 24000, n, 700.0);
    std::printf("freeze: 523 Hz %.1f dB after the source stopped (3 s), %.1f dB below it at 700 Hz\n",
                10 * std::log10(after / before), 10 * std::log10(after / side));
    CHECK(std::fabs(10 * std::log10(after / before)) < 1.0 && after / side > 1000, "freeze did not hold");
    // clear lets go
    B.P.freeze = 0.0f;
    B.P.clear = 1;
    run(rig, B, (long)(0.5f * kControlRate), [](long) { return 0.0f; }, L, R, t);
    double pk = 0;
    for (long i = (long)L.size() - 4800; i < (long)L.size(); i++) pk = std::max(pk, (double)std::fabs(L[i]));
    CHECK(pk < 1e-6, "clear left %.3g", pk);
}

// ---- gate: only the loudest bins
static void test_gate() {
    auto quiet_level = [](float gate) {
        static Rig rig;
        rig.init();
        static PrismBus B;
        B = PrismBus();
        B.P = neutral();
        B.P.input = 1.0f;
        B.P.gate = gate;
        std::vector<float> L, R;
        long t = 0;
        run(rig, B, (long)(1.0f * kControlRate), [](long i) {
            return (float)(0.5 * std::sin(2 * kPiD * 1000.0 * i / kSampleRate) + 0.005 * std::sin(2 * kPiD * 3000.0 * i / kSampleRate));
        }, L, R, t);
        return 10 * std::log10(goertzel(L, 24000, 48000, 3000.0) / goertzel(L, 24000, 48000, 1000.0));
    };
    const double g0 = quiet_level(0.0f), g1 = quiet_level(1.0f);
    std::printf("gate: a tone 40 dB below the loudest: %.1f dB with GATE 0, %.1f dB with GATE 1\n", g0, g1);
    CHECK(std::fabs(g0 + 40) < 1.5 && g1 < -80, "gate %.1f / %.1f", g0, g1);
}

// ---- the scheduler
static void test_schedule() {
    static Rig rig;
    rig.init();
    static PrismBus B;
    B = PrismBus();
    B.P = neutral();
    B.P.noise = 0.5f;
    B.P.width = 1.0f;
    B.P.tune = 0.5f;
    B.P.comb_count = 8;
    for (int c = 0; c < 8; c++) { B.P.comb_note[c] = 30.0f + 4 * c; B.P.comb_f0[c] = p_note_bins(B.P.comb_note[c]); }
    float l[kBlock], r[kBlock], z[kBlock] = {0};
    uint32_t worst_excess = 0, max_tick = 0, totals = 0, max_step = 0;
    for (int k = 0; k < NUM_PS; k++) max_step = std::max(max_step, (uint32_t)kPStepCost[k]);
    bool all_done = true;
    for (int b = 0; b < 16 * 40; b++) {
        if (b % 64 == 0) B.P.comb_version++;          // a map rebuild every 4th hop
        B.P.width = (b / 16) % 2 ? 1.0f : 0.0f;       // stereo and mono hops
        rig.e.render(B, z, z, l, r);
        const uint32_t share = rig.e.total / kPHopTicks;
        if (rig.e.last_tick_cost > share + max_step) worst_excess++;
        max_tick = std::max(max_tick, rig.e.last_tick_cost);
        totals = std::max(totals, rig.e.total);
        if (rig.e.tick_in_hop == 0 && rig.e.next != rig.e.nsteps) all_done = false;
    }
    std::printf("schedule: largest hop %u cycles (modelled), %u per tick on average, the largest tick %u (bound %u)\n",
                totals, totals / kPHopTicks, max_tick, totals / kPHopTicks + max_step);
    CHECK(worst_excess == 0 && all_done, "a tick over its bound (%u) or a hop unfinished", worst_excess);
}

// ---- determinism and bounds
static void test_bounds() {
    std::vector<float> a, b, ra, rb;
    for (int pass = 0; pass < 2; pass++) {
        static Rig rig;
        rig.init();
        static PrismBus B;
        B = PrismBus();
        B.P = neutral();
        B.P.noise = 0.6f; B.P.dust = 0.5f; B.P.saws = 0.5f;
        B.P.smear = 0.7f; B.P.scatter = 0.5f; B.P.width = 0.8f; B.P.tune = 0.6f; B.P.comb_count = 2;
        B.P.comb_note[0] = 48; B.P.comb_note[1] = 55;
        B.P.comb_f0[0] = p_note_bins(48); B.P.comb_f0[1] = p_note_bins(55);
        B.P.comb_version = 3;
        B.gate[0] = true; B.note[0] = 60; B.trig[0] = 1; B.vel[0] = 0.8f;
        long t = 0;
        run(rig, B, 600, [](long) { return 0.0f; }, pass ? b : a, pass ? rb : ra, t);
    }
    CHECK(a == b && ra == rb, "not deterministic");
    // random settings
    g_rng = 777;
    double worst = 0;
    bool finite = true;
    for (int trial = 0; trial < 30; trial++) {
        static Rig rig;
        rig.init();
        static PrismBus B;
        B = PrismBus();
        PrismParams &P = B.P;
        P = neutral();
        auto u = []() { return (float)(0.5 + 0.5 * urand()); };
        P.noise = u(); P.dust = u(); P.saws = u(); P.input = u();
        P.noise_keyed = u() < 0.5f; P.saw_square = u() < 0.5f; P.input_dry = u() < 0.5f;
        P.dust_mode = (int)(u() * 2.99f); P.dust_hz = 0.5f + 300.0f * u(); P.detune_ct = 25.0f * u();
        P.tune = u(); P.focus = 0.25f + 4.0f * u(); P.shift = (u() - 0.5f) * 80.0f; P.stretch = 0.5f + 1.5f * u();
        P.cut = 1.0f + 500.0f * u(); P.res = u(); P.tilt = 2.0f * u() - 1.0f;
        P.blur_c = 0.01f + 0.99f * u(); P.sus_g = 0.999f * u();
        P.smear = u(); P.gate = u(); P.width = u(); P.scatter = u();
        P.comb_type = (int)(u() * 5.99f); P.comb_count = 1 + (int)(u() * 7.99f);
        for (int c = 0; c < P.comb_count; c++) { P.comb_note[c] = 24.0f + 70.0f * u(); P.comb_f0[c] = p_note_bins(P.comb_note[c]); }
        P.comb_version = 1;
        P.freeze = u() < 0.3f ? 1.0f : 0.0f;
        P.capture = 1;
        for (int i = 0; i < kPVoices; i++) { B.gate[i] = u() < 0.7f; B.note[i] = (uint8_t)(30 + 60 * u()); B.trig[i] = 1; B.vel[i] = u(); }
        std::vector<float> L, R;
        long t = 0;
        run(rig, B, 6000, [](long i) { return (float)(0.9 * std::sin(0.01 * i) * (i % 977 < 3 ? 1 : 0.3)); }, L, R, t);
        for (size_t i = 0; i < L.size(); i++) {
            if (!std::isfinite(L[i]) || !std::isfinite(R[i])) finite = false;
            worst = std::max(worst, (double)std::max(std::fabs(L[i]), std::fabs(R[i])));
        }
    }
    std::printf("bounds: 30 random settings, 2 s each: finite %s, peak %.2f\n", finite ? "yes" : "NO", worst);
    CHECK(finite && worst < 60.0, "bounds: peak %.2f", worst);
}

// ---- the controller
static PrismCtl pc;
static void cc1(uint8_t c, uint8_t v) { pc.midi(0xB0, c, v); pc.tick(); }
static void cc16(uint8_t c) { pc.midi(0xBF, c, 127); pc.tick(); }
static void key(uint8_t n, uint8_t v) { pc.midi(v ? 0x90 : 0x80, n, v); pc.tick(); }

static void test_ctl() {
    pc.init();
    const PrismParams &P = pbus().P;
    CHECK(pc.preset == 0 && pc.chord_n == 5 && P.comb_count == 5, "power-on is not preset 1 with its chord");
    // a gesture sets the comb; it stays latched
    const uint32_t v0 = P.comb_version;
    key(50, 100); key(54, 100); key(57, 100);
    CHECK(pc.chord_n == 3 && pc.chord[0] == 50 && pc.chord[2] == 57 && P.comb_version != v0, "gesture did not set the comb");
    int voices = 0;
    for (int i = 0; i < kPVoices; i++) voices += pbus().gate[i];
    CHECK(voices == 3, "the keys did not play (%d voices)", voices);
    key(50, 0); key(54, 0); key(57, 0);
    CHECK(pc.chord_n == 3, "the comb did not stay");
    voices = 0;
    for (int i = 0; i < kPVoices; i++) voices += pbus().gate[i];
    CHECK(voices == 0, "voices still held");
    // KEYS: TUNE only (no voice), PLAY only (the comb stays)
    cc1(11, 127);
    key(62, 100);
    voices = 0;
    for (int i = 0; i < kPVoices; i++) voices += pbus().gate[i];
    CHECK(pc.keys_mode == PKEYS_TUNE && voices == 0 && pc.chord_n == 1 && pc.chord[0] == 62, "KEYS TUNE");
    key(62, 0);
    cc1(11, 0);
    key(40, 100);
    voices = 0;
    for (int i = 0; i < kPVoices; i++) voices += pbus().gate[i];
    CHECK(pc.keys_mode == PKEYS_PLAY && pc.chord[0] == 62 && voices == 1, "KEYS PLAY");
    key(40, 0);
    cc1(11, 127);  // back to TUNE + PLAY
    CHECK(pc.keys_mode == PKEYS_BOTH, "KEYS cycle");
    // HOLD and the pedal
    cc16(115);
    key(45, 100); key(45, 0);
    CHECK(pbus().gate[pc.alloc(45)], "HOLD did not keep the key");
    cc16(115);
    voices = 0;
    for (int i = 0; i < kPVoices; i++) voices += pbus().gate[i];
    CHECK(voices == 0, "HOLD off did not release");
    cc1(64, 127); key(47, 100); key(47, 0);
    voices = 0;
    for (int i = 0; i < kPVoices; i++) voices += pbus().gate[i];
    CHECK(voices == 1, "the pedal did not hold");
    cc1(64, 0);
    // pages: pot modes; knobs pick up; the faders
    cc1(41, 0);  // pot mode 2: SPECTRAL page knob 1
    CHECK(pc.page == PPAGE_SPEC, "pot mode 2 is not the SPECTRAL page");
    for (int v : {0, 127}) cc1(41, (uint8_t)v);
    CHECK(pc.knob[PPAGE_SPEC][PG_BLUR] == 127 && P.blur_c < 0.01f, "BLUR knob: %d, coefficient %g", pc.knob[PPAGE_SPEC][PG_BLUR], P.blur_c);
    cc1(21, 64);
    CHECK(pc.page == PPAGE_SOUND, "pot mode 1");
    for (int v : {0, 127, 64}) cc1(25, (uint8_t)v);  // SHIFT knob to the centre (through the top: pickup from an end anchor)
    CHECK(P.shift == 0.0f, "SHIFT centre is not 0 (%g)", P.shift);
    for (int v : {0, 127}) cc1(78, (uint8_t)v);  // fader 8: INPUT
    CHECK(P.input == 1.0f, "fader 8 is not INPUT");
    // buttons under their faders, the comb, freeze, clear
    const bool nk = pc.noise_keyed, sq = pc.saw_square, dry = pc.input_dry;
    const int dm = pc.dust_mode;
    cc1(15, 127); cc1(16, 127); cc1(17, 127); cc1(18, 127);
    CHECK(pc.noise_keyed != nk && pc.dust_mode != dm && pc.saw_square != sq && pc.input_dry != dry, "buttons 5-8");
    const int cb = pc.comb;
    cc16(103);
    CHECK(pc.comb == (cb + 1 < NUM_PCOMB ? cb + 1 : cb), "track > did not step the comb");
    const uint32_t cap0 = pc.capture;
    cc16(75);
    CHECK(pc.freeze_latch && P.freeze == 1.0f && P.capture == cap0 + 1, "Quantise did not freeze and capture");
    cc16(116);
    CHECK(!pc.freeze_latch && P.freeze == 0.0f && P.clear == 1, "Stop did not clear");
    // the INPUT fader is not part of a preset
    pc.midi(0x99, 43, 100); pc.tick();  // top pad 4 (Drum mode note 43)
    CHECK(pc.preset == 3 && P.input == 1.0f, "a preset moved INPUT (%g) or pad 4 is not preset 4 (%d)", P.input, pc.preset);
    // ch 14 (the PATCH pad mode's bottom row) loads patches: not presets here
    pc.midi(0x9D, patch_pad_note(2), 100); pc.tick();
    CHECK(pc.preset == 3, "ch 14 changed the preset");
    // dice changes the spectral page
    uint8_t before[8];
    std::memcpy(before, pc.knob[PPAGE_SPEC], 8);
    cc16(74);
    CHECK(std::memcmp(before, pc.knob[PPAGE_SPEC], 8) != 0, "dice did nothing");
    // a perf pad: DIVE moves the shift down while held
    pc.midi(0x99, 39, 120); pc.tick();  // bottom pads: 36 37 38 39 = FREEZE BLUR SMEAR DIVE
    CHECK(P.shift < -20.0f, "DIVE pad: shift %g", P.shift);
    pc.midi(0x89, 39, 0); pc.tick();
    // the comb glides
    pc.init();
    cc1(51, 127);  // pot mode 3 knob 1: GLIDE at the top (3 s)
    key(60, 100); key(60, 0);
    const float f_start = pc.comb_f0[0];
    key(72, 100); key(72, 0);  // a new chord, one octave up: slot 0 glides
    for (int i = 0; i < 300; i++) pc.tick();
    CHECK(pc.comb_f0[0] > f_start * 1.05f && pc.comb_f0[0] < p_note_bins(72) * 0.99f, "no glide: %g (from %g to %g)",
          pc.comb_f0[0], f_start, p_note_bins(72));
    std::printf("controller: comb gestures, KEYS modes, HOLD, pedal, pages, pickup, buttons, comb, freeze, clear, presets, dice, pads, glide\n");
}

// ---- every preset sounds (dry, no input): a chord, and a soft key
static void test_presets() {
    std::printf("presets (dry, no input): C minor 7 at velocity 100, first 2 s / one soft key (velocity 38):\n");
    for (int p = 0; p < kNumPPresets; p++) {
        double pk[2] = {0, 0}, rms = 0;
        long nr = 0;
        for (int soft = 0; soft < 2; soft++) {
            static PrismCtl c;
            static Rig rig;
            c.init();
            c.apply_preset(p);
            rig.init();
            float z[kBlock] = {0}, l[kBlock], r[kBlock];
            const uint8_t chord[4] = {48, 51, 55, 58};
            for (long b = 0; b < (long)(2.0f * kControlRate); b++) {
                if (b == 300) {
                    if (soft) c.midi(0x90, 60, 38);
                    else for (int i = 0; i < 4; i++) c.midi(0x90, chord[i], 100);
                }
                c.tick();
                rig.e.render(pbus(), z, z, l, r);
                for (int i = 0; i < kBlock; i++) {
                    pk[soft] = std::max(pk[soft], (double)std::max(std::fabs(l[i]), std::fabs(r[i])));
                    if (!soft && b > 3000) { rms += 0.5 * (l[i] * l[i] + r[i] * r[i]); nr++; }
                }
            }
        }
        std::printf("  preset %d %-15s peak %.3f (%.1f dBFS), rms %.3f; soft key %.3f (%.1f dBFS)\n", p + 1, kPPresets[p].name,
                    pk[0], 20 * std::log10(pk[0]), std::sqrt(rms / std::max(nr, 1L)), pk[1], 20 * std::log10(pk[1]));
        CHECK(pk[0] > 0.1 && pk[1] > 0.05, "preset %d (%s): %.3f / %.3f", p + 1, kPPresets[p].name, pk[0], pk[1]);
        CHECK(pk[0] < 1.5, "preset %d (%s) too loud: %.3f", p + 1, kPPresets[p].name, pk[0]);
    }
}

int main() {
    test_fft();
    test_cola();
    test_transparent();
    test_warp();
    test_tune();
    test_freeze();
    test_gate();
    test_schedule();
    test_bounds();
    test_ctl();
    test_presets();
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("prism: all tests passed\n");
    return 0;
}
