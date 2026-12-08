// Host tests for the aeolian wind harp (lib/aeolian_harp.h) and its
// Launchkey mapping (lib/aeolian_ctl.h). make test
//
// What is checked, and against what:
//  - String tuning: the measured fundamental of a plucked string, against
//    the note, over the range and the brightness (the loop is tuned with
//    the loss filter's exact phase delay).
//  - Ring time: with a flat loss (BRIGHT full) every harmonic decays by g
//    per period, so the measured T60 must match the setting.
//  - Wake alone (no coupling): the van der Pol limit cycle, amplitude 2,
//    at the Strouhal frequency St U / d, up to 10 kHz.
//  - Lock-in: with coupling, a wake detuned 2 % above the 3rd harmonic is
//    pulled onto it; with the smallest coupling it is not.
//  - Wind: the OU gusts have the set standard deviation; Lorenz stays on
//    its attractor.
//  - Every preset and weather, the loudest wind: finite and bounded.
//  - The mapping the cheat sheet documents.
//  - String buttons: no click at off or on, in every preset under wind; a
//    string switched off rings out, then idles once silent.
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <type_traits>
#include <vector>

#include "../lib/aeolian_ctl.h"
#include "click_metric.h"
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

static_assert(std::is_trivially_destructible<Harp>::value, "POD");
static_assert(std::is_trivially_destructible<AeolianCtl>::value, "POD");

// A bus with one string on, no wind.
static AeoBus quiet_bus(float note) {
    AeoBus b;
    for (int i = 0; i < kHarpStrings; i++) {
        b.note[i] = note; b.d[i] = 1.0f; b.on[i] = (i == 0); b.plucks[i] = 0;
    }
    b.wind = 0.0f; b.sigma = 0.0f; b.tau = 1.0f; b.weather = WX_STEADY; b.freeze = false;
    b.coupling = 0.001f; b.t60 = 5.0f; b.bright = 0.3f;  /* kappa */ b.air = 0.0f; b.body = 0.0f;
    b.glide = 0.0f; b.bend = 0.0f; b.pluck_amt = 1.0f;
    return b;
}

// The raw output of string 0 (before body and level control): n blocks.
static std::vector<float> run_string(Harp &h, AeoBus &b, int blocks) {
    std::vector<float> x;
    for (int k = 0; k < blocks; k++) {
        h.tick(b);
        float l[kBlock] = {0}, r[kBlock] = {0};
        h.st[0].process(l, r, kBlock, h.rng);
        for (int i = 0; i < kBlock; i++) x.push_back(l[i] + r[i]);
    }
    return x;
}

// Magnitude of the Hann-windowed DFT of x[start, start + n) at f Hz.
static double dft_mag(const std::vector<float> &x, size_t start, size_t n, double f) {
    double re = 0, im = 0;
    const double w = 2 * M_PI * f / kSampleRate;
    for (size_t i = 0; i < n; i++) {
        const double win = 0.5 - 0.5 * std::cos(2 * M_PI * i / (n - 1));
        re += win * x[start + i] * std::cos(w * i);
        im -= win * x[start + i] * std::sin(w * i);
    }
    return std::sqrt(re * re + im * im);
}

// The fundamental near `want`: the peak of the DFT magnitude, searched at
// 1 cent steps over +-20 cents, then at 0.02 cent steps around the best.
static double f0_peak(const std::vector<float> &x, size_t start, size_t n, double want) {
    double best = want, bm = -1;
    for (int c = -20; c <= 20; c++) {
        const double f = want * std::pow(2.0, c / 1200.0), m = dft_mag(x, start, n, f);
        if (m > bm) { bm = m; best = f; }
    }
    const double centre = best;
    for (int c = -50; c <= 50; c++) {
        const double f = centre * std::pow(2.0, c * 0.02 / 1200.0), m = dft_mag(x, start, n, f);
        if (m > bm) { bm = m; best = f; }
    }
    return best;
}
static void test_tuning() {
    static Harp h;
    double worst = 0;
    for (float note : {33.0f, 45.0f, 57.0f, 69.0f, 81.0f, 93.0f}) {
        for (float br : {1.0f, 0.2f, 0.02f}) {  // kappa: flat .. darkest
            h.init();
            AeoBus b = quiet_bus(note);
            b.bright = br;
            b.t60 = 20.0f;
            b.plucks[0] = 1;  // one pluck
            std::vector<float> x = run_string(h, b, 4000);
            const double want = 440.0 * std::pow(2.0, (note - 69) / 12.0);
            const double f = f0_peak(x, 4800, 48000, want);  // 1 s from 0.1 s
            const double cents = 1200 * std::log2(f / want);
            worst = std::fmax(worst, std::fabs(cents));
            CHECK(std::fabs(cents) < 3, "note %g bright %g: %.2f Hz, want %.2f (%.2f cents)", note, br, f, want, cents);
        }
    }
    printf("info: string tuning, worst %.2f cents over A1..A6 and the brightness range\n", worst);
}

static void test_ring_time() {
    static Harp h;
    for (float t60 : {0.5f, 2.0f, 8.0f}) {
        h.init();
        AeoBus b = quiet_bus(57);
        b.bright = 1.0f;  // kappa 1: flat loss
        b.t60 = t60;
        b.plucks[0] = 1;
        const int blocks = (int)(std::fmin(3.0f, t60) * kControlRate);
        std::vector<float> x = run_string(h, b, blocks);
        // The fundamental's amplitude (A3, 220 Hz) in 0.1 s windows at 10 %
        // and 60 % of the run: RING sets the fundamental's T60. (The
        // harmonics decay faster: the interpolation is a gentle low-pass.)
        const double f1 = 220.0;
        auto amp = [&](double t) { return dft_mag(x, (size_t)(t * kSampleRate), 4800, f1); };
        const double t1 = 0.1 * blocks / kControlRate, t2 = 0.6 * blocks / kControlRate;
        const double db = 20 * std::log10(amp(t1) / amp(t2));
        const double measured = 60.0 * (t2 - t1) / db;
        CHECK(std::fabs(measured / t60 - 1) < 0.05, "T60 %g s measured %.3f s", t60, measured);
        printf("info: ring time %.1f s: the fundamental's measured %.3f s\n", t60, measured);
    }
}

static void test_wake_free() {
    static Harp h;
    for (float fs_hz : {200.0f, 2000.0f, 10000.0f}) {
        h.init();
        h.local_amt = 0.0f;
        AeoBus b = quiet_bus(45);
        b.coupling = 0.0f;
        b.d[0] = 1.0f;
        b.wind = fs_hz * 1e-3f / kStrouhal;  // U = f d / St
        // let the limit cycle settle, then count rising zero crossings of q
        for (int k = 0; k < 3000; k++) {
            h.tick(b);
            float l[kBlock] = {0}, r[kBlock] = {0};
            h.st[0].process(l, r, kBlock, h.rng);
        }
        int zc = 0;
        double amax = 0;
        float qp = h.st[0].q;
        const int blocks = 6000;  // 2 s: +-1 crossing is 0.25 % at 200 Hz
        for (int k = 0; k < blocks; k++) {
            h.tick(b);
            for (int i = 0; i < kBlock; i++) {
                float l = 0, r = 0;
                h.st[0].process(&l, &r, 1, h.rng);
                const float q = h.st[0].q;
                if (qp < 0 && q >= 0) zc++;
                qp = q;
                amax = std::fmax(amax, std::fabs(q));
            }
        }
        const double f = zc / (blocks / kControlRate);
        printf("info: wake alone at St U/d = %.0f Hz: %.1f Hz, amplitude %.3f\n", fs_hz, f, amax);
        // The linear part is rotated exactly; the van der Pol term shifts the
        // frequency a little (O(eps^2) in continuous time, and the splitting
        // at large W dt): 1 % allowed.
        CHECK(std::fabs(f / fs_hz - 1) < 0.01, "wake frequency %g, want %g", f, fs_hz);
        CHECK(std::fabs(amax - 2.0) < 0.1, "van der Pol amplitude %g, want 2", amax);
    }
}

// Wake frequency / f1 over 2 s after 4 s, string 2 (excited at 0.15 of its
// length) at f1, the wake at ratio * f1; from below: the wind rises into
// the ratio over the 4 s instead of starting there.
static double wake_ratio(float f1, float ratio, float coupling, bool from_below = false) {
    static Harp h;
    const int str = 2;
    h.init();
    h.local_amt = 0.0f;
    const float note = 69.0f + 12.0f * std::log2(f1 / 440.0f);
    AeoBus b = quiet_bus(note);
    for (int i = 0; i < kHarpStrings; i++) b.on[i] = (i == str);
    b.coupling = coupling;
    const int settle = (int)(4 * kControlRate);
    for (int k = 0; k < settle; k++) {
        const float r = from_below ? ratio - 0.3f + 0.3f * (float)k / settle : ratio;
        b.wind = r * f1 * 1e-3f / kStrouhal;
        h.tick(b);
        float l[kBlock] = {0}, rr[kBlock] = {0};
        h.st[str].process(l, rr, kBlock, h.rng);
    }
    int zc = 0;
    float qp = h.st[str].q;
    for (int k = 0; k < (int)(2 * kControlRate); k++) {
        h.tick(b);
        for (int i = 0; i < kBlock; i++) {
            float l = 0, rr = 0;
            h.st[str].process(&l, &rr, 1, h.rng);
            if (qp < 0 && h.st[str].q >= 0) zc++;
            qp = h.st[str].q;
        }
    }
    return zc / 2.0 / f1;
}

static void test_lock_in() {
    const double locked = wake_ratio(110, 3.06f, 0.01f);
    const double free_ = wake_ratio(110, 3.06f, 0.001f);
    printf("info: wake at 3.06 f1: %.3f f1 with coupling 0.01, %.3f f1 with 0.001\n", locked, free_);
    CHECK(std::fabs(locked - 3.0) < 0.01, "not locked to the 3rd harmonic: %g", locked);
    CHECK(std::fabs(free_ - 3.0) > 0.03, "locked at the smallest coupling: %g", free_);
    // the lock-in band widens with coupling, and more so with the wind
    // rising into it (hysteresis, as in vortex-induced vibration)
    int w_lo = 0, w_hi = 0, w_hys = 0;
    for (float r = 2.80f; r <= 3.50f; r += 0.02f) {
        if (std::fabs(wake_ratio(110, r, 0.003f) - 3.0) < 0.01) w_lo++;
        if (std::fabs(wake_ratio(110, r, 0.03f) - 3.0) < 0.01) w_hi++;
        if (std::fabs(wake_ratio(110, r, 0.03f, true) - 3.0) < 0.01) w_hys++;
    }
    printf("info: lock-in band at 3 f1, in steps of 0.02 f1: %d at coupling 0.003, %d at 0.03, %d at 0.03 with the"
           " wind rising\n", w_lo, w_hi, w_hys);
    CHECK(w_hi > w_lo && w_hys > w_hi, "band: %d, %d, %d", w_lo, w_hi, w_hys);
}

static void test_wind() {
    static Harp h;
    h.init();
    AeoBus b = quiet_bus(45);
    b.wind = 5.0f; b.sigma = 0.3f; b.tau = 0.2f; b.weather = WX_GUSTY;
    double s1 = 0, s2 = 0;
    const int n = (int)(200 * kControlRate);  // 1000 correlation times
    for (int k = 0; k < n; k++) {
        h.tick(b);
        s1 += h.g_now;
        s2 += (double)h.g_now * h.g_now;
    }
    const double mean = s1 / n, sd = std::sqrt(s2 / n - mean * mean);
    printf("info: OU gusts: mean %.4f, sd %.4f (set 0.3)\n", mean, sd);
    // Standard error of the mean of an OU process over T: sigma sqrt(2 tau / T)
    // = 0.3 sqrt(0.4 / 200) = 0.013; allow 3 of them.
    CHECK(std::fabs(sd / 0.3 - 1) < 0.1 && std::fabs(mean) < 0.04, "OU mean %g sd %g", mean, sd);
    b.weather = WX_LORENZ; b.tau = 0.2f;
    double xmax = 0;
    for (int k = 0; k < n; k++) {
        h.tick(b);
        xmax = std::fmax(xmax, std::fabs(h.lx));
    }
    printf("info: Lorenz |x| max %.1f\n", xmax);
    CHECK(xmax < 25 && xmax > 10, "Lorenz x max %g", xmax);
    b.freeze = true;
    const float u = h.U;
    for (int k = 0; k < 3000; k++) h.tick(b);
    CHECK(h.U == u, "freeze moved the wind");
}

static void test_presets() {
    static AeolianCtl c;
    static Harp h;
    double worst = 0;
    int nan = 0;
    for (int p = 0; p < kNumAeoPresets; p++)
        for (int wx = 0; wx < NUM_WEATHER; wx++) {
            c.init();
            c.apply_preset(p);
            c.weather = wx;
            c.modwheel = 1.0f;
            c.perf[APERF_GUST] = 1.0f;  // the most wind there is: x2 x2.5
            c.perf[APERF_STORM] = 1.0f;
            h.init();
            for (int k = 0; k < (int)(15 * kControlRate); k++) {
                if (k == 3000) c.key_on(40, 120);
                if (k == 6000) c.key_on(52, 60);
                if (k == 9000) c.pluck_all(1.0f);
                c.tick();
                h.tick(aeobus());
                float l[kBlock], r[kBlock];
                h.render(aeobus(), l, r);
                for (int i = 0; i < kBlock; i++) {
                    if (!std::isfinite(l[i]) || !std::isfinite(r[i])) nan++;
                    worst = std::fmax(worst, std::fmax(std::fabs(l[i]), std::fabs(r[i])));
                }
            }
        }
    printf("info: presets x weathers at the strongest wind: peak %.3f, NaN %d\n", worst, nan);
    CHECK(nan == 0, "NaN: %d", nan);
    CHECK(worst <= 2.0 / 3.0 + 1e-6, "output %g above the soft clip's bound", worst);
}

static void cc16(AeolianCtl &c, uint8_t num) { c.midi(0xBF, num, 127); }

// The controller publishes every other tick: two ticks always publish.
static void pub(AeolianCtl &c) {
    c.tick();
    c.tick();
}

static void test_ctl() {
    static AeolianCtl c;
    c.init();
    pub(c);
    CHECK(c.tuning == TUNE_UNISON && aeobus().weather == WX_GUSTY, "power-on: breeze");
    c.midi(0x90, 50, 100);  // D3
    pub(c);
    for (int i = 0; i < kHarpStrings; i++)
        CHECK(std::fabs(aeobus().note[i] - 50.0f) < 0.1f, "UNISON string %d: %g", i, aeobus().note[i]);
    cc16(c, 103);  // HARMONIC
    pub(c);
    CHECK(c.tuning == TUNE_HARMONIC, "track > : %d", c.tuning);
    CHECK(std::fabs(aeobus().note[2] - (50 + 19.0196f)) < 1e-3f && std::fabs(aeobus().note[7] - 86.0f) < 1e-3f,
          "harmonic series: %g %g", aeobus().note[2], aeobus().note[7]);
    cc16(c, 103); cc16(c, 103);  // CHORD
    c.midi(0x90, 60, 100); c.midi(0x90, 64, 100); c.midi(0x90, 67, 100);
    pub(c);
    // newest first: 67 64 60 50, then an octave up
    CHECK(aeobus().note[0] == 67 && aeobus().note[1] == 64 && aeobus().note[3] == 50 && aeobus().note[4] == 79,
          "chord: %g %g %g %g", aeobus().note[0], aeobus().note[1], aeobus().note[3], aeobus().note[4]);
    c.midi(0x90, 20, 100);  // below A1: raised by octaves
    CHECK(c.root == 44, "low root %g", c.root);
    // faders = diameters, buttons = strings on/off
    c.midi(0xB0, 71, 127); c.midi(0xB0, 71, 0); c.midi(0xB0, 71, 127);
    pub(c);
    CHECK(std::fabs(aeobus().d[0] - 3.0f) < 0.01f, "fader 1 full: %g mm", aeobus().d[0]);
    c.midi(0xB0, 13, 127);
    pub(c);
    CHECK(!aeobus().on[2], "button 3 switches string 3 off");
    c.midi(0xB0, 13, 0);  // the factory button toggles: its next press sends 0, and acts
    pub(c);
    CHECK(aeobus().on[2], "the next press of button 3 (value 0) switches it on again");
    // knob 1 = GUST RATE: turning right shortens the gusts
    c.midi(0xB0, 21, 127); c.midi(0xB0, 21, 0); c.midi(0xB0, 21, 127);
    pub(c);
    CHECK(std::fabs(aeobus().tau - 0.2f) < 1e-3f, "GUST RATE full: gust time %g s", aeobus().tau);
    c.midi(0xB0, 57, 0); c.midi(0xB0, 57, 127);
    CHECK(c.page == APAGE_FX, "pot mode 3 = FX page");
    c.midi(0xB0, 47, 64);
    CHECK(c.page == APAGE_FX, "pot mode 2 = FX page too (no MOD page)");
    c.midi(0xB0, 28, 64);
    CHECK(c.page == APAGE_SOUND, "pot mode 1 = SOUND page");
    {   // PATCH pad mode bottom row (ch 14): patches 9-16 since 2026-12-05, not presets
        const int p0 = c.preset;
        c.midi(0x9D, patch_pad_note(7), 100);
        CHECK(c.preset == p0, "PATCH pad mode bottom pad 8 (ch 14) changed the preset");
    }
    // weather buttons, freeze
    cc16(c, 117); pub(c);
    CHECK(aeobus().weather == WX_LORENZ, "Record = LORENZ");
    cc16(c, 115); pub(c);
    CHECK(aeobus().weather == WX_STEADY, "Play = STEADY");
    cc16(c, 75); pub(c);
    CHECK(aeobus().freeze, "Quantise = freeze");
    // pads: CALM full = no wind; PLUCK counts
    const float w = aeobus().wind;
    c.midi(0x99, 37, 127); pub(c);
    CHECK(aeobus().wind == 0.0f, "CALM full: wind %g", aeobus().wind);
    c.midi(0x99, 37, 0); pub(c);
    CHECK(aeobus().wind == w, "CALM released");
    const uint32_t p0 = aeobus().plucks[0];
    c.midi(0x99, 39, 100); pub(c);
    CHECK(aeobus().plucks[0] == p0 + 1, "PLUCK");
    for (int i = 0; i < 20; i++) {
        c.ticks += 977;
        c.dice();
        pub(c);
        CHECK(c.tuning >= 0 && c.tuning < NUM_TUNINGS && c.weather >= 0 && c.weather < NUM_WEATHER, "dice");
    }
}


// String buttons (2026-12-05, found by the tour render): a string switched
// off was cut dead about 40 ms later, when the harp stopped computing it
// while it still rang, and a string switched on resumed its frozen waves
// at once: steps of 0.08-0.11 of full scale, click measure 7.7-62. Now a
// string switched off rings out on its own decay and is skipped only once
// its whole waveguide is below kHarpSilence (HarpString::listen), cleared,
// so a switch on starts it from rest.
struct AeoRun {
    std::vector<float> L, R;
    void push(const float *l, const float *r) {
        for (int i = 0; i < kBlock; i++) { L.push_back(l[i]); R.push_back(r[i]); }
    }
    // the click measure around a press at t seconds: 10 ms before to 300 ms after
    double click(double t) const {
        const size_t a = (size_t)((t - 0.01) * kSampleRate), b = (size_t)((t + 0.3) * kSampleRate);
        return std::fmax(click_ratio(L.data(), L.size(), a, b), click_ratio(R.data(), R.size(), a, b));
    }
    double rms(double t0, double t1) const {
        double s = 0;
        const size_t a = (size_t)(t0 * kSampleRate), b = (size_t)(t1 * kSampleRate);
        for (size_t i = a; i < b; i++) s += 0.5 * ((double)L[i] * L[i] + (double)R[i] * R[i]);
        return std::sqrt(s / (double)(b - a));
    }
};

// Every preset under its wind: buttons 8, 7, 6, 5 off 0.4 s apart, then on.
static void test_string_buttons() {
    static AeolianCtl c;
    static Harp h;
    double worst = 0.0;
    int worst_p = -1;
    for (int p = 0; p < kNumAeoPresets; p++) {
        c.init();
        c.apply_preset(p);
        c.tick();
        h.init();
        AeoRun run;
        const double ev[8] = {3.0, 3.4, 3.8, 4.2, 6.0, 6.4, 6.8, 7.2};
        const int btn[8] = {7, 6, 5, 4, 7, 6, 5, 4};
        uint8_t tog[8] = {0, 0, 0, 0, 0, 0, 0, 0};  // the factory toggle: 127, then 0; each message acts
        int next = 0;
        for (long k = 0; k < (long)(8.0f * kControlRate); k++) {
            if (next < 8 && k == (long)(ev[next] * kControlRate)) {
                const int b = btn[next++];
                tog[b] ^= 127;
                c.midi(0xB0, (uint8_t)(11 + b), tog[b]);
            }
            c.tick();
            h.tick(aeobus());
            float l[kBlock], r[kBlock];
            h.render(aeobus(), l, r);
            run.push(l, r);
        }
        for (int e = 0; e < 8; e++) {
            const double cr = run.click(ev[e]);
            if (cr > worst) { worst = cr; worst_p = p; }
        }
    }
    printf("string buttons: worst click measure over the presets %.1f (preset %d), 4 off and 4 on each\n", worst, worst_p);
    CHECK(worst < 4.0, "a string button clicks: measure %.1f (preset %d)", worst, worst_p);
}

// Breeze with RING short (T60 1.1 s): all eight strings off at once. They
// ring out (the output 0.3-0.4 s later is the decay, about -18 dB, not
// silence), go idle once silent (the DSP saving), and switched on again
// from idle start from rest: no click.
static void test_string_ringout() {
    static AeolianCtl c;
    static Harp h;
    c.init();
    c.knob[APAGE_SOUND][AK_RING] = 40;  // aeo_ring: 1.08 s
    c.tick();
    h.init();
    AeoRun run;
    double idle_at = -1.0;
    for (long k = 0; k < (long)(8.0f * kControlRate); k++) {
        const double t = (double)k / kControlRate;
        if (k == (long)(3.0f * kControlRate) || k == (long)(7.0f * kControlRate))
            for (int b = 0; b < 8; b++) c.midi(0xB0, (uint8_t)(11 + b), k < 20000 ? 127 : 0);
        c.tick();
        h.tick(aeobus());
        float l[kBlock], r[kBlock];
        h.render(aeobus(), l, r);
        run.push(l, r);
        bool all = true;
        for (int i = 0; i < kHarpStrings; i++) all = all && h.st[i].idle;
        if (all && idle_at < 0.0) idle_at = t;
    }
    const double before = run.rms(2.8, 3.0), after = run.rms(3.3, 3.4), cr_off = run.click(3.0), cr_on = run.click(7.0);
    printf("ring-out: all strings off at 3 s (T60 %.2f s): rms %.4f before, %.4f 0.3 s after (%.1f dB); all idle %.2f s after; "
           "click measure %.1f off, %.1f on from idle\n",
           aeo_ring(40), before, after, 20 * std::log10(after / before), idle_at - 3.0, cr_off, cr_on);
    CHECK(after > 0.05 * before, "the strings did not ring out: rms %.4f after, %.4f before", after, before);
    CHECK(idle_at > 3.5 && idle_at < 6.5, "idle %.2f s after the strings went off (want 0.5-3.5 s)", idle_at - 3.0);
    CHECK(cr_off < 4.0 && cr_on < 4.0, "a click: %.1f off, %.1f on from idle", cr_off, cr_on);
}

// Saved presets (lib/preset_store.h): the gesture over MIDI, the round trip
// of random panels (keys too: they set the root and the CHORD tuning's
// chord), and coverage: the records of preset i laid over preset j give
// preset i's buses, for every pair (a field load() sets but the records miss
// would show). aeolian handles MIDI in the MIDI threads, so a saved preset,
// a save and a restore wait for tick(): the MIDI handler then writes nothing
// but the request.
static AeolianCtl sac;
// The buses, but for the pluck counters and amount (a key plucks: not saved).
struct AeoPub {
    pstest::Snap<AeoBus> a;
    pstest::Snap<Bus> b;
    void take() { sac.publish(); a.take(aeobus()); b.take(bus()); }
    bool same() const {
        sac.publish();
        AeoBus x, s;
        memcpy(&x, &aeobus(), sizeof x);
        memcpy(&s, a.b, sizeof s);
        for (int i = 0; i < kHarpStrings; i++) x.plucks[i] = s.plucks[i];
        x.pluck_amt = s.pluck_amt;
        return memcmp(&x, a.b, sizeof x) == 0 && b.same(bus());
    }
};
static void lock(int v) { sac.midi(0xBF, 52, (uint8_t)v); }
static void select_(int v) { sac.midi(0xBF, 51, (uint8_t)v); }
static uint8_t top_pad_note(int k) { return (uint8_t)(k < 4 ? 40 + k : 44 + k); }
static void top_pad(int k) { sac.midi(0x99, top_pad_note(k), 100); sac.midi(0x89, top_pad_note(k), 0); sac.tick(); }
static bool midi_writes_only_request(uint8_t s, uint8_t d1, uint8_t d2) {
    static uint8_t before[sizeof(AeolianCtl)];
    memcpy(before, &sac, sizeof sac);
    sac.midi(s, d1, d2);
    const uint8_t req = sac.ps_req;
    const PsGesture g = sac.psg;
    memcpy(&sac.psg, before + offsetof(AeolianCtl, psg), sizeof sac.psg);
    sac.ps_req = before[offsetof(AeolianCtl, ps_req)];
    const bool same = memcmp(before, &sac, sizeof sac) == 0;
    sac.ps_req = req;
    sac.psg = g;
    return same;
}
static void test_saved_presets() {
    pstest::ready();
    sac.init();
    const uint32_t nrec = pstest::record_bytes(sac);
    CHECK(nrec <= kPsSlotBytes - 2, "aeolian records %u bytes, slot %u", nrec, kPsSlotBytes - 2);
    printf("aeolian saved preset: %u bytes of records\n", nrec);
    AeoPub want;
    uint8_t buf[kPsSlotBytes];
    sac.midi(0x90, 60, 100); sac.midi(0x90, 64, 100); sac.midi(0x90, 67, 100);  // a chord for CHORD
    for (int i = 0; i < kNumAeoPresets; i++)
        for (int j = 0; j < kNumAeoPresets; j++) {
            sac.apply_preset(i);
            want.take();
            const PsReader r = pstest::records(sac, buf, sizeof buf);
            sac.apply_preset(j);
            sac.recall_fields(r);
            CHECK(want.same(), "preset %d's records over preset %d: another bus", i + 1, j + 1);
        }
    // random panels: save with the gesture, play another preset and keys, recall
    uint32_t seed = 55;
    auto rnd = [&seed]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; };
    // tuning, weather, dice, Undo (not Quantise or Click: the wind freeze and plucks are not saved)
    static const uint8_t cc16s[] = {102, 103, 115, 116, 117, 74, 77};
    int bad = 0, bad_midi = 0;
    for (int it = 0; it < 300; it++) {
        for (int m = 0; m < 12; m++) {
            const uint32_t x = rnd() % 6, v = rnd() % 128;
            if (x == 0) sac.midi(0xB0, (uint8_t)(21 + rnd() % 8), (uint8_t)v);       // SOUND
            else if (x == 1) sac.midi(0xB0, (uint8_t)(41 + rnd() % 8), (uint8_t)v);  // FX (pot mode 2)
            else if (x == 2) sac.midi(0xB0, (uint8_t)(71 + rnd() % 8), (uint8_t)v);  // diameters
            else if (x == 3) sac.midi(0xB0, (uint8_t)(11 + rnd() % 8), 127);         // strings on/off
            else if (x == 4) sac.midi(0x90, (uint8_t)(24 + rnd() % 80), (uint8_t)(1 + v % 127));  // keys
            else { sac.ticks += 977; sac.midi(0xBF, cc16s[rnd() % 7], 127); }
            sac.tick();
        }
        const int k = (int)(rnd() % 8), j = (int)((k + 1 + rnd() % 7) % 8);
        want.take();
        const uint32_t w0 = pstore().want;
        lock(127);
        if (!midi_writes_only_request(0x99, top_pad_note(k), 100) || pstore().want != w0) bad_midi++;
        sac.midi(0x89, top_pad_note(k), 0);
        sac.tick();
        lock(0);
        if (!want.same() || sac.preset != k || pstore().want != w0 + 1 || !ps_saved(k)) bad++;
        top_pad(j);
        for (int n = 0; n < 3; n++) sac.midi(0x90, (uint8_t)(36 + rnd() % 48), 90);  // new keys: root and chord move
        if (!midi_writes_only_request(0x99, top_pad_note(k), 100)) bad_midi++;  // saved: deferred whole
        sac.midi(0x89, top_pad_note(k), 0);
        sac.tick();
        if (!want.same() || sac.preset != k) bad++;
    }
    CHECK(bad == 0, "random panels: %d of 300 saves or recalls differ", bad);
    CHECK(bad_midi == 0, "random panels: the MIDI handler wrote the panel %d times", bad_midi);
    // a released Lock, and one held over 3 s, recall instead
    const uint32_t w0 = pstore().want;
    lock(127); lock(0); top_pad(2);
    CHECK(pstore().want == w0 && sac.preset == 2, "a released Lock saved");
    lock(127);
    for (uint32_t t = 0; t <= kPsArmTicks + 1; t++) sac.tick();
    top_pad(3);
    CHECK(pstore().want == w0 && sac.preset == 3, "Lock armed after 3 s");
    // Select + pad: the built-in back, and heard at once
    AeoPub builtin;
    pstest::absent();
    sac.init();
    sac.apply_preset(4);
    builtin.take();
    pstest::ready();
    sac.init();
    sac.midi(0xB0, 27, 5); sac.tick();     // SOUND knob 7 (BRIGHT) jumps at power-on
    lock(127); top_pad(4); lock(0); sac.tick();
    CHECK(ps_saved(4), "slot 5 not saved");
    top_pad(0);
    select_(127);
    CHECK(midi_writes_only_request(0x99, top_pad_note(4), 100), "Select + pad: the MIDI handler wrote the panel");
    sac.tick();
    select_(0);
    CHECK(!ps_saved(4) && builtin.same() && sac.preset == 4, "Select + pad: not the built-in");
    // power-on, Undo and NEXT PRESET recall a saved preset 1
    sac.midi(0xB0, 27, 9); sac.midi(0x90, 50, 100); sac.tick();
    lock(127); top_pad(0); lock(0); sac.tick();
    want.take();
    sac.init();
    CHECK(want.same(), "power-on is not the saved preset 1");
    top_pad(5);
    cc16(sac, 77); sac.tick();
    CHECK(want.same() && sac.preset == 0, "Undo is not the saved preset 1");
    top_pad(7);
    sac.midi(0xB0, 19, 127); sac.tick();  // fader button 9: next preset, 8 -> 1
    CHECK(want.same() && sac.preset == 0, "NEXT PRESET is not the saved preset 1");
    // no store: the gesture does nothing
    pstest::absent();
    sac.init();
    want.take();
    lock(127); top_pad(6); lock(0); sac.tick();
    CHECK(want.same() && sac.preset == 0 && !ps_saved(6), "without a store the gesture acted");
    pstest::absent();
}

int main() {
    test_tuning();
    test_ring_time();
    test_wake_free();
    test_lock_in();
    test_wind();
    test_presets();
    test_ctl();
    test_saved_presets();
    test_string_buttons();
    test_string_ringout();
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("aeolian: all tests passed\n");
    return 0;
}
