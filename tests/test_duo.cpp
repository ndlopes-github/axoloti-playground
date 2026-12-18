// Host tests for the duo patch (lib/duo_voice.h, lib/duo_ctl.h).
//   make test_duo
//
// Exact results: the keyboard's two voltages (lowest key, interval to the
// highest; memory after release), the sync reset (VCO2's phase after every
// VCO1 edge is VCO1's time since its edge times VCO2's step), the ring as
// the XOR of the two pulses, the controller's pages, buttons, pickup and
// presets. Measured and printed: tuning, duophony, transpose and bend,
// the portamento's RC, the envelopes' times, the LFO restart and the repeat
// modes, the S/H, the filters' slopes and their self-oscillation from
// RESONANCE 1/2, aliasing, every preset's level (each must reach -20 dBFS),
// bounds over random settings.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <vector>

#include "../lib/duo_ctl.h"
#include "click_metric.h"
#include "duo_ctl_ref.h"
#include "duo_osc_ref.h"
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

static void fft(std::vector<double> &re, std::vector<double> &im) {
    const size_t n = re.size();
    for (size_t i = 1, j = 0; i < n; i++) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double a = -2.0 * kPiD / (double)len;
        for (size_t i = 0; i < n; i += len)
            for (size_t k = 0; k < len / 2; k++) {
                const double c = std::cos(a * k), s = std::sin(a * k);
                const double xr = re[i + k + len / 2] * c - im[i + k + len / 2] * s;
                const double xi = re[i + k + len / 2] * s + im[i + k + len / 2] * c;
                re[i + k + len / 2] = re[i + k] - xr; im[i + k + len / 2] = im[i + k] - xi;
                re[i + k] += xr; im[i + k] += xi;
            }
    }
}

// Power spectrum (Hann window) of x, n a power of two.
static std::vector<double> spectrum(const std::vector<float> &x, size_t n) {
    std::vector<double> re(n), im(n, 0.0);
    for (size_t i = 0; i < n; i++) re[i] = (i < x.size() ? x[i] : 0.0) * (0.5 - 0.5 * std::cos(2.0 * kPiD * i / (n - 1)));
    fft(re, im);
    std::vector<double> p(n / 2);
    for (size_t i = 0; i < n / 2; i++) p[i] = re[i] * re[i] + im[i] * im[i];
    return p;
}

// The frequency of the strongest bin above lo Hz, refined by a parabola
// through the log powers of its neighbours.
static double peak_hz(const std::vector<float> &x, double fs, double lo = 15.0) {
    const size_t n = 1 << 16;
    std::vector<double> p = spectrum(x, n);
    size_t k = (size_t)(lo * n / fs) + 1, best = k;
    for (; k + 1 < p.size(); k++) if (p[k] > p[best]) best = k;
    const double a = std::log(p[best - 1] + 1e-30), b = std::log(p[best] + 1e-30), c = std::log(p[best + 1] + 1e-30);
    const double d = 0.5 * (a - c) / (a - 2 * b + c);
    return (best + d) * fs / n;
}

static double rms(const std::vector<float> &x, size_t from = 0) {
    double s = 0;
    for (size_t i = from; i < x.size(); i++) s += (double)x[i] * x[i];
    return std::sqrt(s / (double)(x.size() - from));
}

// A plain bus: VCO1 saw at full, filter open, VCA on the ADSR, sustain 1.
static DuoBus plain_bus() {
    DuoBus b;
    std::memset(&b, 0, sizeof(b));
    b.cv_lo = 60.0f;
    b.pw1 = b.pw2 = 0.5f;
    b.lvl1 = 1.0f;
    b.lfo_hz = 2.0f;
    b.vcf_type = DUO_TYPE2;
    b.vcf_oct = 10.0f;
    b.vca_adsr = 1.0f;
    b.a_a = 0.005f; b.a_d = 0.1f; b.a_s = 1.0f; b.a_r = 0.05f;
    b.r_a = 0.005f; b.r_r = 0.05f;
    b.level = 1.0f;
    return b;
}

static void render_bus(DuoVoice &v, const DuoBus &b, std::vector<float> &out, int blocks) {
    static const float in[kBlock] = {0.0f};
    float o[kBlock];
    for (int k = 0; k < blocks; k++) {
        v.render(b, in, o);
        for (int i = 0; i < kBlock; i++) out.push_back(o[i]);
    }
}

static void test_log2() {
    double worst = 0;
    for (double hz = 0.05; hz < 30000; hz *= 1.0137) {
        const double e = std::fabs((double)duo_log2_ratio((float)hz) - std::log2(hz / 440.0));
        worst = std::max(worst, e);
    }
    std::printf("duo_log2_ratio: max error %.2e octave\n", worst);
    CHECK(worst < 2e-4, "log2 error %.2e", worst);
}

static void test_keyboard() {
    static DuoCtl c;
    c.init();
    DuoBus &B = duobus();
    CHECK(!B.gate, "a gate at power-on");
    auto on = [&](int n) { c.midi(0x90, (uint8_t)n, 100); c.tick(); };
    auto off = [&](int n) { c.midi(0x80, (uint8_t)n, 0); c.tick(); };
    on(60);
    CHECK(B.gate && B.cv_lo == 60 && B.diff == 0 && B.trig == 1, "one key: lo %g diff %g trig %u", B.cv_lo, B.diff, B.trig);
    on(67);
    CHECK(B.cv_lo == 60 && B.diff == 7 && B.trig == 2, "two keys: lo %g diff %g trig %u", B.cv_lo, B.diff, B.trig);
    on(55);
    CHECK(B.cv_lo == 55 && B.diff == 12 && B.trig == 3, "three keys: lo %g diff %g", B.cv_lo, B.diff);
    off(55);
    CHECK(B.cv_lo == 60 && B.diff == 7 && B.trig == 3, "release the low key: lo %g diff %g trig %u", B.cv_lo, B.diff, B.trig);
    off(67);
    CHECK(B.cv_lo == 60 && B.diff == 0, "one left: lo %g diff %g", B.cv_lo, B.diff);
    off(60);
    CHECK(!B.gate && B.cv_lo == 60 && B.diff == 0, "all up: gate %d lo %g diff %g", B.gate, B.cv_lo, B.diff);
    // HOLD and the pedal keep keys
    c.midi(0xBF, 115, 127); c.tick();
    on(50); off(50);
    CHECK(B.gate && B.cv_lo == 50, "HOLD did not keep the key");
    c.midi(0xBF, 115, 127); c.tick();
    CHECK(!B.gate, "HOLD off did not release");
    c.midi(0xB0, 64, 127); c.tick();
    on(52); off(52);
    CHECK(B.gate, "the pedal did not keep the key");
    c.midi(0xB0, 64, 0); c.tick();
    CHECK(!B.gate, "pedal up did not release");
}

// DuoOsc: the sync reset, the ring as XOR, the pulse widths.
static void test_osc() {
    DuoOsc o;
    o.init();
    const float dt1 = 261.6256f / kDuoRate, dt2 = 1.37f * 659.2551f / kDuoRate, w1 = 0.3f, w2 = 0.5f;
    float sg[NUM_DS], nv[NUM_DS];
    int bad_sync = 0, bad_xor = 0, resets = 0;
    double worst = 0;
    float p1prev = o.p1;
    for (int n = 0; n < 200000; n++) {
        o.step(dt1, 1.0f / dt1, dt2, 1.0f / dt2, w1, w2, true, sg, nv);
        if (o.p1 < p1prev) {  // VCO1 wrapped in this sample: VCO2 restarted at its edge
            resets++;
            const double want = (double)(o.p1 / dt1) * dt2;
            const double e = std::fabs((double)o.p2 - want);
            worst = std::max(worst, e);
            if (e > 1e-6) bad_sync++;
        }
        p1prev = o.p1;
        const bool x = (nv[DS_PUL1] > 0) != (nv[DS_PUL2] > 0);
        if ((nv[DS_RING] > 0) != x) bad_xor++;
    }
    std::printf("sync: %d resets, VCO2 phase after each within %.1e of (time since VCO1's edge) x dt2\n", resets, worst);
    CHECK(resets > 500 && bad_sync == 0, "sync resets: %d bad of %d", bad_sync, resets);
    CHECK(bad_xor == 0, "ring is not the XOR of the pulses in %d samples", bad_xor);
    // duty cycles
    o.init();
    long hi1 = 0, hi2 = 0, n = 960000;
    for (long k = 0; k < n; k++) {
        o.step(dt1, 1.0f / dt1, dt2, 1.0f / dt2, w1, 0.05f, false, sg, nv);
        hi1 += nv[DS_PUL1] > 0; hi2 += nv[DS_PUL2] > 0;
    }
    const double r1 = (double)hi1 / n, r2 = (double)hi2 / n;
    std::printf("pulse duty: %.4f (w 0.30), %.4f (w 0.05)\n", r1, r2);
    CHECK(std::fabs(r1 - 0.3) < 0.002 && std::fabs(r2 - 0.05) < 0.002, "duty %.4f %.4f", r1, r2);
    // the band-limited signals follow the naive ones one sample late, away
    // from the edges (residuals only within a sample of a step)
    o.init();
    float prev[NUM_DS] = {0, 0, 0, 0, 0};
    int far = 0;
    for (int k = 0; k < 20000; k++) {
        o.step(dt1, 1.0f / dt1, dt2, 1.0f / dt2, w1, w2, false, sg, nv);
        if (k > 2)
            for (int s = 0; s < NUM_DS; s++)
                if (std::fabs(sg[s] - prev[s]) > (s == DS_RING ? 2.0001f : 1.0001f)) far++;  // a residual is at most 1 per step (the ring can step twice)
        for (int s = 0; s < NUM_DS; s++) prev[s] = nv[s];
    }
    CHECK(far == 0, "band-limited signals off the naive ones by more than a residual: %d", far);
}

// Alias-to-signal ratio to 20 kHz of a signal of the oscillator core after
// the half-band decimator: the energy off the harmonics of f.
static double alias_db(int sig, float f, bool sync = false, float f2 = 0) {
    DuoOsc o;
    o.init();
    HalfbandCoefs hc;
    raw_halfband_design(hc);
    Halfband dec;
    dec.init();
    const float dt1 = f / kDuoRate, dt2 = (sync ? f2 : f) / kDuoRate;
    std::vector<float> y;
    float sg[NUM_DS], nv[NUM_DS];
    for (int n = 0; n < 2 * 70000; n += 2) {
        float a[2];
        for (int k = 0; k < 2; k++) {
            o.step(dt1, 1.0f / dt1, dt2, 1.0f / dt2, 0.5f, 0.3f, sync, sg, nv);
            a[k] = sg[sig];
        }
        y.push_back(dec.process(hc, a[0], a[1]));
    }
    y.erase(y.begin(), y.begin() + 4000);
    const size_t N = 1 << 16;
    std::vector<double> p = spectrum(y, N);
    double sig_e = 0, alias = 0;
    for (size_t k = 1; k < p.size(); k++) {
        const double hz = (double)k * kSampleRate / N;
        if (hz > 20000) break;
        const double h = hz / f, frac = std::fabs(h - std::round(h));
        if (frac * f < 25.0) sig_e += p[k]; else alias += p[k];
    }
    return 10.0 * std::log10(alias / sig_e);
}

static void test_alias() {
    const float c4 = 261.6256f, c6 = 1046.502f, c7 = 2093.005f;
    const double s4 = alias_db(DS_SAW1, c4), s6 = alias_db(DS_SAW1, c6), s7 = alias_db(DS_SAW1, c7);
    const double q7 = alias_db(DS_PUL1, c7);
    const double y = alias_db(DS_SAW2, c4, true, c4 * 2.71f);
    std::printf("aliasing (alias/signal to 20 kHz, 96 kHz + half-band): saw C4 %.1f dB, C6 %.1f, C7 %.1f; square C7 %.1f; "
                "synced saw (C4, VCO2 x2.71) %.1f dB\n", s4, s6, s7, q7, y);
    CHECK(s7 < -40.0 && q7 < -40.0, "aliasing at C7: saw %.1f, square %.1f dB", s7, q7);
}

static void test_tuning() {
    DuoVoice v;
    v.init();
    DuoBus b = plain_bus();
    b.gate = true; b.trig = 1; b.cv_lo = 69.0f;
    std::vector<float> y;
    render_bus(v, b, y, 600);
    y.erase(y.begin(), y.begin() + 2000);
    const double f = peak_hz(y, kSampleRate);
    std::printf("tuning: key 69 -> %.3f Hz\n", f);
    CHECK(std::fabs(f - 440.0) < 0.3, "key 69 at %.3f Hz", f);
    // duophony: keys 57 and 69: VCO1 on the low, VCO2 on the high key
    v.init();
    b.cv_lo = 57.0f; b.diff = 12.0f;
    y.clear();
    render_bus(v, b, y, 600);
    y.erase(y.begin(), y.begin() + 2000);
    const double f1 = peak_hz(y, kSampleRate);
    v.init();
    b.lvl1 = 0.0f; b.lvl2 = 1.0f;
    y.clear();
    render_bus(v, b, y, 600);
    y.erase(y.begin(), y.begin() + 2000);
    const double f2 = peak_hz(y, kSampleRate);
    std::printf("duophony: keys 57 + 69: VCO1 %.2f Hz, VCO2 %.2f Hz\n", f1, f2);
    CHECK(std::fabs(f1 - 220.0) < 0.2 && std::fabs(f2 - 440.0) < 0.3, "VCO1 %.2f VCO2 %.2f", f1, f2);
    // release: the interval is 0, VCO2 falls to VCO1's pitch (VCA GAIN to hear it)
    v.init();
    b.gate = false; b.diff = 0.0f; b.vca_gain = 1.0f;
    y.clear();
    render_bus(v, b, y, 600);
    y.erase(y.begin(), y.begin() + 2000);
    const double fr = peak_hz(y, kSampleRate);
    CHECK(std::fabs(fr - 220.0) < 0.2, "VCO2 after release at %.2f Hz, not VCO1's 220", fr);
    // transpose, the bend, VCO1's low-frequency mode does not follow the keys
    static DuoCtl c;
    c.init();
    c.midi(0xBF, 103, 127); c.midi(0xBF, 103, 127); c.midi(0xBF, 103, 127); c.tick();
    CHECK(duobus().transpose == 24.0f, "transpose up: %g", duobus().transpose);
    c.midi(0xBF, 102, 127); c.midi(0xBF, 102, 127); c.midi(0xBF, 102, 127); c.tick();
    CHECK(duobus().transpose == -24.0f, "transpose down: %g", duobus().transpose);
    c.midi(0xE0, 127, 127); c.tick();
    CHECK(std::fabs(duobus().bend - 12.0f) < 1e-4f, "bend top %g", duobus().bend);
    c.midi(0xE0, 0, 0); c.tick();
    CHECK(std::fabs(duobus().bend + 12.0f) < 2e-3f, "bend bottom %g", duobus().bend);
    c.midi(0xE0, (uint8_t)(100 & 127), (uint8_t)((8192 + 100) >> 7)); c.tick();
    CHECK(duobus().bend == 0.0f, "bend in the dead zone %g", duobus().bend);
}

static void test_portamento() {
    DuoVoice v;
    v.init();
    DuoBus b = plain_bus();
    b.gate = true; b.trig = 1; b.cv_lo = 48.0f;
    std::vector<float> y;
    render_bus(v, b, y, 10);
    b.cv_lo = 60.0f; b.glide_tau = 0.5f; b.diff = 7.0f;
    render_bus(v, b, y, 1);
    // VCO2's interval applies at once: dt2 / dt1 is 2^(7/12) though m glides
    const double ratio = (double)v.dt2 / v.dt1;
    CHECK(std::fabs(ratio - std::pow(2.0, 7.0 / 12.0)) < 1e-3, "the interval glided: ratio %.5f", ratio);
    render_bus(v, b, y, (int)(0.5f * kControlRate) - 1);
    const double want = 60.0 - 12.0 / std::exp(1.0);
    std::printf("portamento: RC 0.5 s, after 0.5 s the memory is at %.3f (expected %.3f)\n", v.m, want);
    CHECK(std::fabs(v.m - want) < 0.02, "glide memory %.3f vs %.3f", v.m, want);
    b.gate = false;
    const float m0 = v.m;
    render_bus(v, b, y, 300);
    CHECK(v.m == m0, "the memory moved with no key held");
}

static void test_envelopes() {
    DuoVoice v;
    v.init();
    DuoBus b = plain_bus();
    b.a_a = 0.1f; b.a_d = 0.2f; b.a_s = 0.5f; b.a_r = 0.3f;
    b.r_a = 0.2f; b.r_r = 0.4f;
    b.gate = true; b.trig = 1;
    std::vector<float> y;
    double t_peak = -1, t_dec = -1, t_ar = -1;
    for (int k = 0; k < 3000; k++) {
        render_bus(v, b, y, 1);
        const double t = (k + 1) / (double)kControlRate;
        if (t_peak < 0 && v.adsr.stage == DuoAdsr::DECAY) t_peak = t;
        if (t_peak > 0 && t_dec < 0 && v.adsr.x - 0.5f <= 0.01f * 0.5f) t_dec = t - t_peak;
        if (t_ar < 0 && v.ar >= 0.95f) t_ar = t;
    }
    b.gate = false;
    double t_rel = -1, t_arr = -1;
    const float x0 = v.adsr.x, a0 = v.ar;
    for (int k = 0; k < 6000; k++) {
        render_bus(v, b, y, 1);
        const double t = (k + 1) / (double)kControlRate;
        if (t_rel < 0 && v.adsr.x <= 0.01f * x0) t_rel = t;
        if (t_arr < 0 && v.ar <= 0.01f * a0) t_arr = t;
    }
    std::printf("envelopes: ADSR attack to the peak %.4f s (0.1), decay 99 %% %.4f s (0.2), release 99 %% %.4f s (0.3); "
                "AR attack 95 %% %.4f s (0.2), release 99 %% %.4f s (0.4)\n", t_peak, t_dec, t_rel, t_ar, t_arr);
    const double tol = 2.0 / kControlRate;
    CHECK(std::fabs(t_peak - 0.1) < tol && std::fabs(t_dec - 0.2) < tol && std::fabs(t_rel - 0.3) < tol,
          "ADSR times %.4f %.4f %.4f", t_peak, t_dec, t_rel);
    CHECK(std::fabs(t_ar - 0.2) < tol && std::fabs(t_arr - 0.4) < tol, "AR times %.4f %.4f", t_ar, t_arr);
    // a second key retriggers the ADSR from where it is, not the AR
    v.init();
    b.gate = true; b.trig = 1; b.a_d = 0.05f; b.a_s = 0.3f;
    render_bus(v, b, y, 3000);
    const float s0 = v.adsr.x, r0 = v.ar;
    b.trig = 2;
    render_bus(v, b, y, 1);
    std::printf("retrigger: ADSR %.3f -> %.3f (attack), AR %.4f -> %.4f\n", s0, v.adsr.x, r0, v.ar);
    CHECK(std::fabs(s0 - 0.3f) < 1e-3f && v.adsr.stage == DuoAdsr::ATTACK && v.adsr.x > s0 && v.adsr.x < s0 + 0.2f,
          "ADSR retrigger %.3f -> %.3f stage %d", s0, v.adsr.x, v.adsr.stage);
    CHECK(v.ar >= r0 - 1e-6f && r0 > 0.99f, "the AR restarted");
}

static void test_lfo_repeat_sh() {
    DuoVoice v;
    v.init();
    DuoBus b = plain_bus();
    b.lfo_hz = 10.0f;
    std::vector<float> y;
    render_bus(v, b, y, 777);
    b.gate = true; b.trig = 1;
    render_bus(v, b, y, 1);
    CHECK(v.lfo_ph < 4.0f * 10.0f / kDuoCtlRate + 1e-6f, "the LFO did not restart at the key: phase %g", v.lfo_ph);
    // repeat modes: attacks per second at 10 Hz
    auto attacks = [&](int rep, bool gate) {
        DuoVoice w;
        w.init();
        DuoBus bb = b;
        bb.repeat = rep; bb.gate = gate; bb.trig = gate ? 1 : 0;
        bb.a_a = 0.005f; bb.a_d = 0.01f; bb.a_s = 0.0f;
        int n = 0, prev = DuoAdsr::IDLE;
        std::vector<float> yy;
        for (int k = 0; k < (int)kControlRate; k++) {
            render_bus(w, bb, yy, 1);
            if (w.adsr.stage == DuoAdsr::ATTACK && prev != DuoAdsr::ATTACK) n++;
            prev = w.adsr.stage;
        }
        return n;
    };
    const int kg = attacks(DUO_KYBD, true), kr = attacks(DUO_KREPEAT, true), kr0 = attacks(DUO_KREPEAT, false);
    const int ar = attacks(DUO_AREPEAT, false);
    std::printf("repeat at 10 Hz, attacks in 1 s: KYBD GATE %d, KYBD REPEAT %d (no key: %d), AUTO REPEAT %d\n", kg, kr, kr0, ar);
    CHECK(kg == 1 && kr >= 9 && kr <= 11 && kr0 == 0 && ar >= 9 && ar <= 11, "repeat counts %d %d %d %d", kg, kr, kr0, ar);
    // S/H from the keyboard: a new value at each key, held in between
    v.init();
    b = plain_bus();
    b.sh_kbd = true; b.shm_noise = 1.0f;
    b.gate = true;
    float last = 0;
    int changed = 0, steady = 1;
    for (int k = 1; k <= 20; k++) {
        b.trig = k;
        render_bus(v, b, y, 1);
        if (v.sh_held != last) changed++;
        const float h = v.sh_held;
        render_bus(v, b, y, 50);
        if (v.sh_held != h) steady = 0;
        last = v.sh_held;
    }
    CHECK(changed >= 19 && steady, "S/H on the keys: %d changes, held %d", changed, steady);
    // lag: after one time constant 63 % of a step
    v.init();
    b.sh_lag = 0.1f;
    b.trig = 0;
    render_bus(v, b, y, 10);  // the S/H mixer carries noise
    b.trig = 1;
    render_bus(v, b, y, 1);
    const float target = v.sh_held, start = 0.0f;
    render_bus(v, b, y, (int)(0.1f * kControlRate) - 1);
    const float frac = (v.sh_out - start) / (target - start);
    std::printf("S/H lag: RC 0.1 s, after 0.1 s %.3f of the step (0.632)\n", frac);
    CHECK(std::fabs(frac - 0.632f) < 0.01f, "lag %.3f", frac);
}

// Amplitude of the component at f in x[n0..n1) (least squares on cos, sin).
static double amp_at(const std::vector<float> &x, size_t n0, size_t n1, double f, double fs) {
    double cc = 0, ss = 0, sc = 0, xc = 0, xs = 0;
    for (size_t n = n0; n < n1; n++) {
        const double c = std::cos(2 * kPiD * f * n / fs), s = std::sin(2 * kPiD * f * n / fs);
        cc += c * c; ss += s * s; sc += s * c; xc += x[n] * c; xs += x[n] * s;
    }
    const double det = ss * cc - sc * sc;
    const double a = (xs * cc - xc * sc) / det, b = (xc * ss - xs * sc) / det;
    return std::sqrt(a * a + b * b);
}
// Frequency from upward zero crossings (linearly interpolated) in x[n0..n1).
static double freq_zc(const std::vector<float> &x, size_t n0, size_t n1, double fs) {
    double first = -1, last = -1;
    int count = 0;
    for (size_t n = n0 + 1; n < n1; n++)
        if (x[n - 1] < 0 && x[n] >= 0) {
            const double t = (n - 1) + x[n - 1] / (x[n - 1] - x[n]);
            if (first < 0) first = t;
            last = t;
            count++;
        }
    return count > 1 ? (count - 1) * fs / (last - first) : 0;
}
static double peak(const std::vector<float> &x, size_t n0, size_t n1) {
    double p = 0;
    for (size_t n = n0; n < n1; n++) p = std::fmax(p, std::fabs(x[n]));
    return p;
}
// |H| of the bilinear (prewarped) 2-pole low-pass 1/(s^2 + q s + 1) and the
// 4-pole ladder H1^4/(1 + k H1^4), at 96 kHz, cutoff fc (g = tan pi fc/fs).
static double svf_mag(double f, double fc, double q, double cal) {
    const double g = std::tan(kPiD * fc / kDuoRate) / cal, w = 2 * kPiD * f / kDuoRate;
    // s = (1/g) (1 - z^-1)/(1 + z^-1) = (1/g) j tan(w/2)
    const double s = std::tan(w / 2) / g;  // s = j s
    const double re = 1 - s * s, im = q * s;
    return 1 / std::sqrt(re * re + im * im);
}
static double lad_mag(double f, double fc, double k) {
    const double g = std::tan(kPiD * fc / kDuoRate), t = std::tan(kPiD * f / kDuoRate) / g;
    // H1 = 1/(1 + j t)
    const double h1r = 1 / (1 + t * t), h1i = -t / (1 + t * t);
    const double h2r = h1r * h1r - h1i * h1i, h2i = 2 * h1r * h1i;
    const double h4r = h2r * h2r - h2i * h2i, h4i = 2 * h2r * h2i;
    const double er = 1 + k * h4r, ei = k * h4i;
    return std::sqrt((h4r * h4r + h4i * h4i) / (er * er + ei * ei));
}
// The filters (lib/ladder_nl.h): the linear limits against the bilinear
// responses (slopes 12 and 24 dB/oct follow), TYPE I's pass band whatever
// the resonance and TYPE II's bass loss, self-oscillation on the cutoff at
// RESONANCE 1 (TYPE I through kDuoCal1, TYPE II exactly), its level, and
// bounds; then the voice's own self-oscillation from RESONANCE 1/2.
static void test_filters() {
    double wi = 0, wii = 0;
    for (double fc : {200.0, 2000.0, 12000.0})
        for (double r : {0.25, 1.0, 4.0}) {
            const double f = r * fc;
            if (f > 40000) continue;
            for (double q : {(double)kDuoQ0, 0.2}) {
                OtaSvf s;
                s.init(1e-5f, 1e-5f, 1e6f, 0.0f);
                const float g = raw_g((float)fc) / kDuoCal1;
                const int n = 96000;
                std::vector<float> y(n);
                for (int i = 0; i < n; i++) y[i] = s.process(0.01f * (float)std::sin(2 * kPiD * f * i / kDuoRate), g, (float)q);
                wi = std::fmax(wi, std::fabs(amp_at(y, 48000, n, f, kDuoRate) / 0.01 / svf_mag(f, fc, q, kDuoCal1) - 1));
            }
            for (double k : {0.0, 2.0, 3.8}) {
                TransistorLadder l;
                l.init(1e-5f);
                l.set_k((float)k);
                const float G = raw_G((float)fc);
                const int n = 96000;
                std::vector<float> y(n);
                for (int i = 0; i < n; i++) y[i] = l.process(0.01f * (float)std::sin(2 * kPiD * f * i / kDuoRate), G);
                wii = std::fmax(wii, std::fabs(amp_at(y, 48000, n, f, kDuoRate) / 0.01 / lad_mag(f, fc, k) - 1));
            }
        }
    std::printf("filters, linear |H| vs bilinear: TYPE I max relative error %.1e, TYPE II %.1e\n", wi, wii);
    CHECK(wi < 2e-3 && wii < 2e-3, "linear responses: TYPE I %.1e, TYPE II %.1e", wi, wii);
    // pass band (40 Hz, cutoff 2 kHz) with resonance: TYPE I keeps it, TYPE II loses it
    {
        auto dc = [](int type, float res) {
            OtaSvf s;
            s.init(kDuoOta1, kDuoOta2, kDuoKnee, kDuoDiode);
            TransistorLadder l;
            l.init(kDuoLadDrive);
            l.set_k(DuoVoice::feedback(DUO_TYPE2, res));
            const float q = DuoVoice::feedback(DUO_TYPE1, res);
            const float c = DuoVoice::vcf_coef(type, std::log2(2000.0f / kDuoCutLo));
            const int n = 96000;
            std::vector<float> y(n);
            for (int i = 0; i < n; i++) {
                const float x = 0.1f * (float)std::sin(2 * kPiD * 40.0 * i / kDuoRate);
                y[i] = type == DUO_TYPE1 ? s.process(x, c, q) : l.process(x, c);
            }
            return amp_at(y, 48000, n, 40.0, kDuoRate) / 0.1;
        };
        const double i0 = dc(DUO_TYPE1, 0), i4 = dc(DUO_TYPE1, 0.45f), ii0 = dc(DUO_TYPE2, 0), ii4 = dc(DUO_TYPE2, 0.45f);
        std::printf("pass band at 40 Hz, RESONANCE 0 / 0.45: TYPE I %.3f / %.3f, TYPE II %.3f / %.3f\n", i0, i4, ii0, ii4);
        CHECK(std::fabs(i0 - 1) < 0.01 && std::fabs(i4 - 1) < 0.01, "TYPE I pass band %.3f / %.3f", i0, i4);
        CHECK(std::fabs(ii0 - 1) < 0.01 && std::fabs(ii4 - 1 / 4.6) < 0.01, "TYPE II pass band %.3f / %.3f (1/(1+k) = %.3f)", ii0, ii4, 1 / 4.6);
    }
    // self-oscillation at RESONANCE 1, from a kick
    for (int type = 0; type < 2; type++) {
        std::printf("%s self-oscillation at RESONANCE 1:", type ? "TYPE II" : "TYPE I");
        for (double fc : {100.0, 440.0, 1000.0, 4000.0, 8000.0, 12000.0, 16000.0}) {
            OtaSvf s;
            s.init(kDuoOta1, kDuoOta2, kDuoKnee, kDuoDiode);
            TransistorLadder l;
            l.init(kDuoLadDrive);
            l.set_k(DuoVoice::feedback(DUO_TYPE2, 1.0f));
            const float q = DuoVoice::feedback(DUO_TYPE1, 1.0f);
            const float c = DuoVoice::vcf_coef(type, std::log2((float)fc / kDuoCutLo));
            const int n = 192000;
            std::vector<float> y(n);
            for (int i = 0; i < n; i++) {
                const float x = i == 0 ? 0.1f : 0.0f;
                y[i] = type == DUO_TYPE1 ? s.process(x, c, q) : l.process(x, c);
            }
            const double fr = freq_zc(y, 96000, n, kDuoRate) / fc, p = peak(y, 144000, n);
            std::printf(" %.0f Hz -> %.4f fc %.2f;", fc, fr, p);
            if (fc <= 8000) CHECK(std::fabs(fr - 1) < 0.01, "type %d fc %.0f: oscillates at %.4f fc", type, fc, fr);
            CHECK(p > 0.2 && p < 2.0, "type %d fc %.0f: oscillation peak %.2f", type, fc, p);
        }
        std::printf("\n");
    }
    std::printf("TYPE I at 1 kHz by RESONANCE:");
    for (float r : {0.55f, 0.7f, 0.85f, 1.0f}) {
        OtaSvf s;
        s.init(kDuoOta1, kDuoOta2, kDuoKnee, kDuoDiode);
        const float c = DuoVoice::vcf_coef(DUO_TYPE1, std::log2(1000.0f / kDuoCutLo)), q = DuoVoice::feedback(DUO_TYPE1, r);
        const int n = 192000;
        std::vector<float> y(n);
        for (int i = 0; i < n; i++) y[i] = s.process(i == 0 ? 0.1f : 0.0f, c, q);
        std::printf(" %.2f: %.4f fc %.2f;", r, freq_zc(y, 96000, n, kDuoRate) / 1000, peak(y, 144000, n));
    }
    std::printf("\n");
    // bounds: a +-20 square, RESONANCE 1, cutoff swept to the top
    for (int type = 0; type < 2; type++) {
        OtaSvf s;
        s.init(kDuoOta1, kDuoOta2, kDuoKnee, kDuoDiode);
        TransistorLadder l;
        l.init(kDuoLadDrive);
        l.set_k(DuoVoice::feedback(DUO_TYPE2, 1.0f));
        const float q = DuoVoice::feedback(DUO_TYPE1, 1.0f);
        double pk = 0;
        bool fin = true;
        for (int i = 0; i < 192000; i++) {
            const float c = DuoVoice::vcf_coef(type, 10.5f * (i % 9600) / 9600.0f);
            const float x = (i % 11 < 5 ? 20.0f : -20.0f);
            const float y = type == DUO_TYPE1 ? s.process(x, c, q) : l.process(x, c);
            fin = fin && std::isfinite(y);
            pk = std::fmax(pk, std::fabs(y));
        }
        std::printf("%s, a +-20 square at RESONANCE 1, cutoff swept: max |y| %.1f\n", type ? "TYPE II" : "TYPE I", pk);
        CHECK(fin && pk < 100, "type %d: bounds (max %.1f)", type, pk);
    }
    // the voice: self-oscillation from RESONANCE 1/2, no source (the floor starts it)
    const float fc = 1000.0f;
    for (int type = 0; type < 2; type++) {
        for (float r : {0.45f, 0.55f}) {
            DuoVoice v;
            v.init();
            DuoBus b = plain_bus();
            b.lvl1 = 0.0f;
            b.vca_gain = 1.0f;
            b.vcf_type = type;
            b.res = r;
            b.vcf_oct = std::log2(fc / kDuoCutLo);
            std::vector<float> y;
            render_bus(v, b, y, 9000);  // 3 s
            const double e = rms(y, y.size() - 48000);
            const double f = e > 1e-3 ? peak_hz(std::vector<float>(y.end() - 65536, y.end()), kSampleRate) : 0.0;
            std::printf("VCF %s, RESONANCE %.2f, no source: rms %.4f%s", type ? "TYPE II" : "TYPE I", r, e,
                        f > 0 ? "" : "\n");
            if (f > 0) std::printf(", oscillating at %.1f Hz (fc %.0f)\n", f, fc);
            if (r < 0.5f) CHECK(e < 1e-3, "VCF type %d oscillates below RESONANCE 1/2: rms %.4f", type, e);
            else CHECK(e > 0.02 && std::fabs(f - fc) < 0.08 * fc, "VCF type %d at RESONANCE %.2f: rms %.4f f %.1f", type, r, e, f);
        }
    }
}

static void test_ctl() {
    static DuoCtl c;
    c.init();
    DuoBus &B = duobus();
    auto cc = [&](int n, int v, int ch = 0) { c.midi((uint8_t)(0xB0 | ch), (uint8_t)n, (uint8_t)v); c.tick(); };
    cc(41, 10);
    CHECK(c.page == DPAGE_VCO1, "CC 41 is not the VCO 1 page");
    cc(51, 10);
    CHECK(c.page == DPAGE_VCO2, "CC 51 is not the VCO 2 page");
    cc(81, 10);
    CHECK(c.page == DPAGE_MOD, "CC 81 is not the MOD page");
    cc(21, 10);
    CHECK(c.page == DPAGE_SOUND, "CC 21 is not the SOUND page");
    // buttons
    const int nr0 = c.nr_src;
    cc(15, 127);
    CHECK(c.nr_src == (nr0 + 1) % NUM_DUO_NR, "button 5 did not step the noise/ring source");
    cc(15, 0); cc(15, 127);
    CHECK(c.nr_src == nr0, "button 5 did not cycle back: %d", c.nr_src);
    const bool sq1 = c.sq1, sq2 = c.sq2, po = c.porta, sy = c.sync, lf = c.lf1, sk = c.sh_kbd;
    const int ty = c.vcf_type;
    cc(16, 127); cc(17, 127); cc(18, 127); cc(13, 127); cc(11, 127); cc(12, 127); cc(14, 127);
    CHECK(c.sq1 != sq1 && c.sq2 != sq2 && c.porta != po && c.sync != sy && c.lf1 != lf && c.sh_kbd != sk && c.vcf_type != ty,
          "buttons 1-8 did not toggle");
    CHECK(B.sync == c.sync && B.sq1 == c.sq1 && B.vcf_type == c.vcf_type, "the bus does not follow the buttons");
    cc(19, 127);
    CHECK(c.preset == 1, "button 9 did not step to preset 2");
    // Loop cycles the repeat mode
    const int r0 = c.repeat;
    cc(118, 127, 15);
    CHECK(c.repeat == (r0 + 1) % NUM_DUO_REP && B.repeat == c.repeat, "Loop did not step the repeat");
    // INPUT is not part of a preset
    c.knob[DPAGE_MOD][DM_INPUT] = 100;
    c.apply_preset(3);
    CHECK(c.knob[DPAGE_MOD][DM_INPUT] == 100, "a preset moved the INPUT");
    // the PATCH pad mode is the switcher's: no preset change here
    c.midi(0x9D, 60, 100); c.midi(0x9E, 62, 100); c.tick();
    CHECK(c.preset == 3, "a PATCH pad changed the preset");
    // Drum pads: top row presets, bottom row performance pads
    c.midi(0x99, 41, 100); c.tick();
    CHECK(c.preset == 1, "top pad 2 is not preset 2: %d", c.preset);
    c.midi(0x99, 38, 127); c.tick();  // bottom pad 3: BEND UP
    CHECK(std::fabs(B.bend - 5.0f) < 1e-4f, "PPC up: bend %g", B.bend);
    c.midi(0x99, 38, 0); c.tick();
    CHECK(B.bend == 0.0f, "PPC up released: bend %g", B.bend);
    // the two-sided knobs: centre 0, one source per side
    c.knob[DPAGE_VCO1][DV_FMSH] = 64; c.publish();
    CHECK(B.fm1_sh == 0.0f && B.fm1_adsr == 0.0f, "FM S/H<>ADSR centre is not 0");
    c.knob[DPAGE_VCO1][DV_FMSH] = 0; c.publish();
    CHECK(std::fabs(B.fm1_sh - 2.0f) < 1e-3f && B.fm1_adsr == 0.0f, "FM S/H full left: %g %g", B.fm1_sh, B.fm1_adsr);
    c.knob[DPAGE_VCO1][DV_FMSH] = 127; c.publish();
    CHECK(B.fm1_sh == 0.0f && std::fabs(B.fm1_adsr - 9.0f) < 1e-3f, "FM S/H full right: %g %g", B.fm1_sh, B.fm1_adsr);
    // coarse tune in semitones, exact at the presets' values
    CHECK(d_coarse(64) == 0 && d_coarse(85) == 12 && d_coarse(43) == -12 && d_coarse(22) == -24 && d_coarse(76) == 7 &&
          d_coarse(127) == 36 && d_coarse(0) == -36, "coarse map");
    // pickup: after a preset a knob moves from where it is, without a jump
    c.init();
    cc(73, 100);  // fader 3 (FREQ) seen at 100: the faders jump at power-on
    c.apply_preset(0);  // FREQ 62
    cc(73, 90);   // turned down: the value goes down from 62, no jump to 90
    CHECK(c.knob[DPAGE_SOUND][DK_FREQ] < 62 && c.knob[DPAGE_SOUND][DK_FREQ] > 0, "pickup: FREQ %d", c.knob[DPAGE_SOUND][DK_FREQ]);
    // tap: two Clicks 0.5 s apart set the LFO to 2 Hz
    c.init();
    cc(76, 127, 15);
    for (int k = 0; k < (int)(0.5f * kControlRate) - 1; k++) c.tick();
    cc(76, 127, 15);
    CHECK(std::fabs(B.lfo_hz - 2.0f) < 0.01f, "tap: %g Hz", B.lfo_hz);
    // dice leaves every control in range and publishes finite values
    for (int k = 0; k < 50; k++) {
        c.dice();
        c.publish();
        CHECK(std::isfinite(B.tune2) && std::isfinite(B.vcf_oct) && B.lvl1 <= 1.0f, "dice");
    }
}

// The panel (2026-12-18, the common ground): written out here from the
// layout's description, not from kDPanel*: each control CC moves its own
// value and nothing else, and the bus shows it after the next tick (the
// dirty flag); every value has exactly one control; pickup is the value's,
// anchored where its own control stands.
static void test_panel() {
    static DuoCtl c;
    DuoBus &B = duobus();
    auto cc = [&](int n, int v) { c.midi(0xB0, (uint8_t)n, (uint8_t)v); c.tick(); };
    struct CV { uint8_t cc; int id; };
    static const CV want[] = {
        {71, DI_SOUND + DK_LFO}, {72, DI_SOUND + DK_FSHLFO}, {73, DI_SOUND + DK_FREQ}, {74, DI_SOUND + DK_RES},
        {75, DI_FADER + DF_NR}, {76, DI_FADER + DF_V1}, {77, DI_FADER + DF_V2}, {78, DI_FADER + DF_PORTA}, {79, DI_FADER + DF_VOL},
        {21, DI_FADER + DF_A}, {22, DI_FADER + DF_D}, {23, DI_FADER + DF_S}, {24, DI_FADER + DF_R},
        {25, DI_SOUND + DK_FENV}, {26, DI_SOUND + DK_FKBD}, {27, DI_SOUND + DK_VCAENV}, {28, DI_SOUND + DK_VCAGAIN},
        {41, DI_VCO1 + 0}, {42, DI_VCO1 + 1}, {43, DI_VCO1 + 2}, {44, DI_VCO1 + 3},
        {45, DI_VCO1 + 4}, {46, DI_VCO1 + 5}, {47, DI_VCO1 + 6}, {48, DI_VCO1 + 7},
        {51, DI_VCO2 + 0}, {52, DI_VCO2 + 1}, {53, DI_VCO2 + 2}, {54, DI_VCO2 + 3},
        {55, DI_VCO2 + 4}, {56, DI_VCO2 + 5}, {57, DI_VCO2 + 6}, {58, DI_VCO2 + 7},
        {81, DI_MOD + 0}, {82, DI_MOD + 1}, {83, DI_MOD + 2}, {84, DI_MOD + 3},
        {85, DI_MOD + 4}, {86, DI_MOD + 5}, {87, DI_MOD + 6}, {88, DI_MOD + 7}};
    const int n = sizeof(want) / sizeof(want[0]);
    CHECK(n == NUM_DI, "the layout lists %d controls for %d values", n, NUM_DI);
    int seen[NUM_DI] = {0};
    for (int g = 0; g < NUM_DPAGES; g++)
        for (int k = 0; k < 8; k++) seen[kDPanelKnob[g][k]]++;
    for (int f = 0; f < NUM_DF; f++) seen[kDPanelFader[f]]++;
    for (int id = 0; id < NUM_DI; id++) CHECK(seen[id] == 1, "value %d has %d controls", id, seen[id]);
    // each CC moves its value alone (caught up first: 127, 0 always catches)
    int bad = 0;
    for (int i = 0; i < n; i++) {
        c.init();
        uint8_t before[NUM_DI];
        for (int id = 0; id < NUM_DI; id++) before[id] = c.val(id);
        for (int v : {127, 0, 127, 0, 37}) cc(want[i].cc, v);
        for (int id = 0; id < NUM_DI; id++) {
            const int w = id == want[i].id ? 37 : before[id];
            if (c.val(id) != w) { bad++; std::printf("  CC %d: value %d is %d, want %d\n", want[i].cc, id, c.val(id), w); }
        }
    }
    CHECK(bad == 0, "the panel: %d values wrong after their controls", bad);
    // the bus after a tick: faders 1-4 and SOUND knobs 1-4 (dirty set by each)
    c.init();
    for (int v : {127, 0, 99}) cc(71, v);
    for (int v : {127, 0, 30}) cc(73, v);
    for (int v : {127, 0, 80}) cc(74, v);
    for (int v : {127, 0, 50}) cc(23, v);
    CHECK(B.lfo_hz == d_lfohz(99) && B.vcf_oct == d_freq(30) && B.res == d_unit(80) && B.a_s == d_unit(50),
          "the bus after faders 1, 3, 4 and SOUND knob 3: %g %g %g %g", B.lfo_hz, B.vcf_oct, B.res, B.a_s);
    // a tapped LFO rate gives way to fader 1
    c.init();
    c.midi(0xBF, 76, 127); c.tick();
    for (int k = 0; k < (int)(0.5f * kControlRate) - 1; k++) c.tick();
    c.midi(0xBF, 76, 127); c.tick();
    CHECK(std::fabs(B.lfo_hz - 2.0f) < 0.01f, "tap: %g Hz", B.lfo_hz);
    cc(71, 40);
    CHECK(c.tap_hz == 0.0f && B.lfo_hz == d_lfohz(40), "fader 1 did not take the LFO back from the tap: %g", B.lfo_hz);
    // pickup after a preset: fader 4 left at 100, a preset with another
    // resonance: the fader moves its value from there, scaled, until it meets it
    c.init();
    for (int v : {127, 0, 100}) cc(74, v);
    int p = 0;
    while (p + 1 < kNumDPresets && std::abs((int)kDPresets[p].knob[DPAGE_SOUND][DK_RES] - 100) <= 10) p++;
    c.apply_preset(p);
    const int s = kDPresets[p].knob[DPAGE_SOUND][DK_RES];
    cc(74, 101);
    CHECK(c.knob[DPAGE_SOUND][DK_RES] == Launchkey::scaled(101, 100, s), "fader 4 after a preset: %d, want %d (scaled from 100)",
          c.knob[DPAGE_SOUND][DK_RES], Launchkey::scaled(101, 100, s));
    for (int v = 101; v >= 0 && !c.picked[DI_SOUND + DK_RES]; v--) cc(74, v);
    cc(74, 64);
    CHECK(c.picked[DI_SOUND + DK_RES] && c.knob[DPAGE_SOUND][DK_RES] == 64, "fader 4 did not catch up");
    // the volume is not part of a preset: fader 9, not moved since power-on, still jumps
    c.init();
    c.apply_preset(3);
    cc(79, 33);
    CHECK(c.fader[DF_VOL] == 33, "a preset took the volume's pickup: %d", c.fader[DF_VOL]);
    // a SOUND knob's value anchors where that physical knob stands, whichever
    // page moved it: VCO 1 knob 1 to 10, then SOUND knob 1 (ATTACK) to 11
    c.init();
    c.apply_preset(2);
    const int a = c.fader[DF_A];
    cc(41, 10);
    cc(21, 11);
    CHECK(std::abs(a - 10) > 2 && c.fader[DF_A] == Launchkey::scaled(11, 10, a), "SOUND knob 1 not anchored at its knob: %d (from %d)",
          c.fader[DF_A], a);
    // the faders' values do not reanchor at a page change
    c.init();
    for (int v : {127, 0, 50}) cc(71, v);
    cc(41, 64);
    cc(81, 64);
    cc(71, 52);
    CHECK(c.knob[DPAGE_SOUND][DK_LFO] == 52, "fader 1 lost its pickup at a page change");
}

// The demo phrase per preset: C minor 7, F minor 7, a four-note line.
// The controller publishes only after a change (DuoCtl::dirty): against the
// frozen copy that published every tick (tests/duo_ctl_ref.h), the same
// random MIDI (keys, knobs on every pot mode, faders, buttons, transport,
// pads with pressure, wheels, pedal) and direct calls must leave the same
// bytes on the bus after every tick. Each controller sees its own last bus
// (restored before its tick), so a skipped publish shows.
static void test_ctl_frozen() {
    static DuoCtlRef ref;
    static DuoCtl cur;
    ref.init();
    const DuoBus b0 = duobus();
    const float m0 = bus().master;
    cur.init();
    DuoBus cb = duobus();
    float cm = bus().master;
    CHECK(std::memcmp(&b0, &cb, sizeof(DuoBus)) == 0 && m0 == cm, "init: the buses differ");
    srand(5);
    long ticks = 0, differ = 0, quiet = 0;
    for (int t = 0; t < 200000; t++) {
        const int r = rand() % 100;
        if (r < 30) {
            uint8_t s, d1, d2;
            switch (rand() % 9) {
            case 0: s = 0x90; d1 = (uint8_t)(36 + rand() % 48); d2 = (uint8_t)(rand() % 128); break;  // keys (vel 0 = off)
            case 1: s = 0x80; d1 = (uint8_t)(36 + rand() % 48); d2 = 0; break;
            case 2: { static const uint8_t cc[] = {21, 22, 23, 24, 25, 26, 27, 28, 41, 45, 48, 51, 55, 58, 81, 84, 88};
                      s = 0xB0; d1 = cc[rand() % 17]; d2 = (uint8_t)(rand() % 128); break; }  // knobs, pot modes 1-4
            case 3: s = 0xB0; d1 = (uint8_t)(71 + rand() % 9); d2 = (uint8_t)(rand() % 128); break;   // faders
            case 4: s = 0xB0; d1 = (uint8_t)(11 + rand() % 9); d2 = (uint8_t)(rand() % 2 ? 127 : 0); break;  // fader buttons
            case 5: { static const uint8_t tr[] = {74, 75, 76, 77, 102, 103, 115, 116, 117, 118};
                      s = 0xBF; d1 = tr[rand() % 10]; d2 = (uint8_t)(rand() % 2 ? 127 : 0); break; }  // transport, track
            case 6: s = (uint8_t)(rand() % 2 ? 0x99 : 0xA9); d1 = (uint8_t)(36 + rand() % 16); d2 = (uint8_t)(rand() % 128); break;  // pads
            case 7: s = 0xE0; d1 = (uint8_t)(rand() % 128); d2 = (uint8_t)(rand() % 128); break;  // bend
            default: s = 0xB0; d1 = (uint8_t)(rand() % 2 ? 1 : 64); d2 = (uint8_t)(rand() % 128); break;  // mod wheel, pedal
            }
            ref.midi(s, d1, d2);
            cur.midi(s, d1, d2);
        } else if (r < 31) {
            const int n = 36 + rand() % 48;
            ref.key_on(n);
            cur.key_on(n);
        } else if (r == 31) {
            ref.all_off();
            cur.all_off();
        } else if (r == 32 && rand() % 10 == 0) {
            const int p = rand() % kNumDPresets;
            ref.apply_preset(p);
            cur.apply_preset(p);
        }
        if (rand() % 3 == 0) {  // a tick (several messages may wait for one)
            const bool would = cur.dirty || cur.rhead != cur.rtail;
            ref.tick();
            const DuoBus rb = duobus();
            const float rm = bus().master;
            duobus() = cb;
            bus().master = cm;
            cur.tick();
            cb = duobus();
            cm = bus().master;
            ticks++;
            if (!would) quiet++;
            if (std::memcmp(&rb, &cb, sizeof(DuoBus)) != 0 || rm != cm) differ++;
        }
    }
    std::printf("controller vs its frozen copy: %ld ticks (%ld with nothing to publish), %ld with a different bus\n", ticks, quiet, differ);
    CHECK(differ == 0 && quiet > 0, "the controller's bus differs from the frozen copy's after %ld of %ld ticks", differ, ticks);
}

// Saved presets (lib/preset_store.h): the gesture over MIDI, the round trip
// of random panels, and coverage: the records of preset i laid over preset j
// give preset i's bus, for every pair (a field load() sets but the records
// miss would show). Published by tick(), which publishes only when dirty, so
// a recall that left the flag down would show too.
struct DView {
    uint8_t b[sizeof(DuoBus)];
    float master;
    void take() { std::memcpy(b, &duobus(), sizeof b); master = bus().master; }
    bool same() const { return std::memcmp(b, &duobus(), sizeof b) == 0 && master == bus().master; }
};
static DuoCtl g_dc;
static void d_lock(int v) { g_dc.midi(0xBF, 52, (uint8_t)v); }
static void d_select(int v) { g_dc.midi(0xBF, 51, (uint8_t)v); }
static void d_top_pad(int k) {
    const uint8_t n = (uint8_t)(k < 4 ? 40 + k : 44 + k);
    g_dc.midi(0x99, n, 100); g_dc.midi(0x89, n, 0); g_dc.tick();
}
static void test_saved_presets() {
    DuoCtl &c = g_dc;
    pstest::ready();
    c.init();
    const uint32_t nrec = pstest::record_bytes(c);
    CHECK(nrec <= kPsSlotBytes - 2, "duo records %u bytes, slot %u", nrec, kPsSlotBytes - 2);
    std::printf("duo: saved preset records %u bytes\n", nrec);
    DView want;
    uint8_t buf[kPsSlotBytes];
    for (int i = 0; i < kNumDPresets; i++)
        for (int j = 0; j < kNumDPresets; j++) {
            c.apply_preset(i);
            c.tick();
            want.take();
            const PsReader r = pstest::records(c, buf, sizeof buf);
            c.apply_preset(j);
            c.tick();  // published: the recall must raise dirty again
            c.recall_fields(r);
            c.tick();
            CHECK(want.same(), "preset %d's records over preset %d: another bus", i + 1, j + 1);
        }
    // MOD's INPUT is not part of a saved preset either
    c.knob[DPAGE_MOD][DM_INPUT] = 50;
    {
        const PsReader r = pstest::records(c, buf, sizeof buf);
        c.knob[DPAGE_MOD][DM_INPUT] = 0;
        c.recall_fields(r);
        CHECK(c.knob[DPAGE_MOD][DM_INPUT] == 0, "a recall moved the INPUT");
    }
    // random panels: save with the gesture, play another preset, recall
    uint32_t seed = 99;
    auto rnd = [&seed]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; };
    static const uint8_t pots[4] = {21, 41, 51, 81};
    static const uint8_t cc16s[] = {102, 103, 118, 74, 77};  // transpose, REPEAT, dice, Undo (not Click: a tap is not saved)
    int bad = 0;
    for (int it = 0; it < 300; it++) {
        for (int m = 0; m < 12; m++) {
            const uint32_t x = rnd() % 4, v = rnd() % 128;
            if (x == 0) c.midi(0xB0, (uint8_t)(pots[rnd() % 4] + rnd() % 8), (uint8_t)v);  // the four pages
            else if (x == 1) c.midi(0xB0, (uint8_t)(71 + rnd() % 8), (uint8_t)v);      // faders 1-8
            else if (x == 2) c.midi(0xB0, (uint8_t)(11 + rnd() % 8), 127);             // buttons 1-8
            else c.midi(0xBF, cc16s[rnd() % 5], 127);
            c.tick();
        }
        const int k = (int)(rnd() % 8), j = (int)((k + 1 + rnd() % 7) % 8);
        want.take();
        const uint32_t w0 = pstore().want;
        d_lock(127); d_top_pad(k); d_lock(0); c.tick();
        if (!want.same() || c.preset != k || pstore().want != w0 + 1 || !ps_saved(k)) bad++;
        d_top_pad(j);
        d_top_pad(k);
        if (!want.same()) bad++;
    }
    CHECK(bad == 0, "random panels: %d of 300 saves or recalls differ", bad);
    // a released Lock, and one held over 3 s, recall instead
    const uint32_t w0 = pstore().want;
    d_lock(127); d_lock(0); d_top_pad(2);
    CHECK(pstore().want == w0 && c.preset == 2, "a released Lock saved");
    d_lock(127);
    for (uint32_t t = 0; t <= kPsArmTicks + 1; t++) c.tick();
    d_top_pad(3);
    CHECK(pstore().want == w0 && c.preset == 3, "Lock armed after 3 s");
    // Select + pad: the built-in back, and heard at once
    DView builtin;
    pstest::absent();
    c.init();
    c.apply_preset(4);
    c.tick();
    builtin.take();
    pstest::ready();
    c.init();
    c.midi(0xB0, 73, 5); c.tick();  // fader 3 (VCF FREQ) jumps at power-on
    d_lock(127); d_top_pad(4); d_lock(0); c.tick();
    CHECK(ps_saved(4), "slot 5 not saved");
    d_top_pad(0);
    d_select(127); d_top_pad(4); d_select(0); c.tick();
    CHECK(!ps_saved(4) && builtin.same() && c.preset == 4, "Select + pad: not the built-in");
    // power-on and Undo recall a saved preset 1
    c.midi(0xB0, 73, 9); c.tick();
    c.midi(0xB0, 13, 127); c.tick();  // and button 3 (SYNC)
    d_lock(127); d_top_pad(0); d_lock(0); c.tick();
    want.take();
    c.init();
    CHECK(want.same(), "power-on is not the saved preset 1");
    d_top_pad(5);
    c.midi(0xBF, 77, 127); c.midi(0xBF, 77, 0); c.tick();
    CHECK(want.same(), "Undo is not the saved preset 1");
    // no store: the gesture does nothing
    pstest::absent();
    c.init();
    want.take();
    d_lock(127); d_top_pad(6); d_lock(0); c.tick();
    CHECK(want.same() && c.preset == 0 && !ps_saved(6), "without a store the gesture acted");
    pstest::absent();
}

// DuoOsc's compares on the bits (duo_ge, duo_lt) against the frozen float
// version (tests/duo_osc_ref.h): every output bit equal over 2 M samples of
// random pitches (to the top, 0.45 per sample), widths (PWM sweeping past
// the phase), sync on and off.
static void test_osc_frozen() {
    DuoOscRef a;
    DuoOsc b;
    a.init();
    b.init();
    srand(9);
    auto u = [] { return rand() / (float)RAND_MAX; };
    float dt1 = 0.01f, dt2 = 0.013f, w1 = 0.5f, w2 = 0.3f;
    bool sync = false;
    long differ = 0;
    for (long i = 0; i < 2000000; i++) {
        if (i % 997 == 0) { dt1 = 1e-7f + 0.45f * u() * u() * u(); dt2 = 1e-7f + 0.45f * u() * u() * u(); }
        if (i % 4801 == 0) sync = !sync;
        w1 = clampf(w1 + 0.02f * (u() - 0.5f), 0.05f, 0.95f);
        w2 = clampf(w2 + 0.02f * (u() - 0.5f), 0.05f, 0.95f);
        float oa[NUM_DS], na[NUM_DS], ob[NUM_DS], nb[NUM_DS];
        a.step(dt1, 1.0f / dt1, dt2, 1.0f / dt2, w1, w2, sync, oa, na);
        b.step(dt1, 1.0f / dt1, dt2, 1.0f / dt2, w1, w2, sync, ob, nb);
        if (std::memcmp(oa, ob, sizeof oa) != 0 || std::memcmp(na, nb, sizeof na) != 0 || a.p1 != b.p1 || a.p2 != b.p2) differ++;
    }
    std::printf("oscillators vs the frozen float compares: %ld of 2000000 samples differ\n", differ);
    CHECK(differ == 0, "DuoOsc differs from the frozen copy in %ld samples", differ);
}

static void test_presets() {
    struct Ev { float t; uint8_t s, n, v; };
    std::vector<Ev> ph;
    const uint8_t c1[4] = {48, 51, 55, 58}, c2[4] = {53, 56, 60, 63}, line[4] = {67, 70, 72, 75};
    for (int i = 0; i < 4; i++) {
        ph.push_back({0.0f, 0x90, c1[i], 96}); ph.push_back({1.6f, 0x80, c1[i], 0});
        ph.push_back({1.6f, 0x90, c2[i], 92}); ph.push_back({3.2f, 0x80, c2[i], 0});
        ph.push_back({3.2f + 0.3f * i, 0x90, line[i], 100}); ph.push_back({3.2f + 0.3f * i + 0.28f, 0x80, line[i], 0});
    }
    std::sort(ph.begin(), ph.end(), [](const Ev &a, const Ev &b) { return a.t < b.t || (a.t == b.t && a.s < b.s); });
    for (int p = 0; p < kNumDPresets; p++) {
        static DuoCtl c;
        static DuoVoice v;
        c.init();
        c.apply_preset(p);
        v.init();
        static const float in[kBlock] = {0.0f};
        size_t next = 0;
        float pk = 0;
        double s2 = 0;
        long n = 0;
        int bad = 0;
        for (long k = 0; k < (long)(5.0f * kControlRate); k++) {
            const float t = (float)k / kControlRate;
            while (next < ph.size() && ph[next].t <= t) { c.midi(ph[next].s, ph[next].n, ph[next].v); next++; }
            c.tick();
            float o[kBlock];
            v.render(duobus(), in, o);
            for (int i = 0; i < kBlock; i++) {
                if (!std::isfinite(o[i])) { bad++; continue; }
                pk = std::max(pk, std::fabs(o[i]));
                s2 += (double)o[i] * o[i];
                n++;
            }
        }
        std::printf("preset %d %-15s peak %.3f (%.1f dBFS), rms %.3f\n", p + 1, kDPresets[p].name, pk,
                    20.0 * std::log10(pk + 1e-12), std::sqrt(s2 / n));
        CHECK(bad == 0 && pk > 0.1f, "preset %d: peak %.3f, %d non-finite", p + 1, pk, bad);
    }
}

// Random settings, random keys: finite and bounded.
static void test_bounds() {
    srand(7);
    float worst = 0;
    int bad = 0;
    for (int trial = 0; trial < 40; trial++) {
        static DuoCtl c;
        static DuoVoice v;
        c.init();
        v.init();
        for (int g = 0; g < NUM_DPAGES; g++)
            for (int k = 0; k < 8; k++) c.knob[g][k] = (uint8_t)(rand() & 127);
        for (int f = 0; f < 8; f++) c.fader[f] = (uint8_t)(rand() & 127);
        c.knob[DPAGE_MOD][DM_INPUT] = 0;
        c.sync = rand() & 1; c.sq1 = rand() & 1; c.sq2 = rand() & 1; c.lf1 = rand() & 1; c.porta = rand() & 1;
        c.nr_src = rand() % NUM_DUO_NR; c.vcf_type = rand() & 1; c.repeat = rand() % NUM_DUO_REP; c.sh_kbd = rand() & 1;
        c.transpose = rand() % 3 - 1;
        c.knob[DPAGE_SOUND][DK_RES] = 127;  // the worst case for the filters
        static const float in[kBlock] = {0.0f};
        for (int k = 0; k < (int)kControlRate; k++) {
            if (k % 300 == 0) c.key_on(36 + rand() % 48);
            if (k % 300 == 150) c.all_off();
            if (k % 100 == 0) { c.bend = (float)(rand() % 2001 - 1000) / 1000.0f; }
            c.tick();
            float o[kBlock];
            v.render(duobus(), in, o);
            for (int i = 0; i < kBlock; i++) {
                if (!std::isfinite(o[i])) bad++;
                else worst = std::max(worst, std::fabs(o[i]));
            }
        }
    }
    std::printf("bounds: 40 random settings, RESONANCE 1, random keys and bends: peak %.2f, %d non-finite\n", worst, bad);
    CHECK(bad == 0 && worst < 8.0f, "bounds: peak %.2f, %d non-finite", worst, bad);
}

// The output against the board's clip (2026-12-05). audio/out saturates at
// full scale (__SSAT(x, 28) in Q27): a hard clip. TYPE I keeps its pass band
// at every RESONANCE and whistles loudly: at the brass preset's mixer it
// peaked at 2.0 (RESONANCE 70 and up), with every source and the input at
// full at 4.4, clipped at any volume through the patch's gain/vca. Now the
// volume is applied inside the voice and a soft limiter follows it
// (duo_limit, below 0.995), and the patch wires the voice straight to
// audio/out. Here the worst case at audio/out (the voice's float output
// converted to Q27 as objects/duo_voice.axo does, against 2^27) over VOL
// 64, 100 (power-on) and 127, both TYPEs, RESONANCE, VCF FREQ and three
// mixers (the brass preset's, every source at full on the ring modulator,
// the audio input at full with a full-scale square), fifths struck and
// held: below full scale. And TYPE I keeps its character: at RESONANCE 100
// on the brass mixer, at the power-on volume, it is still louder than TYPE
// II. The code before: worst 4.38 at VOL 127 (2.72 of full scale at the
// power-on volume); now below 0.995 at every VOL.
static double duo_level_scene(int type, int res, int freq, int mix, int vol, double *rms, int32_t *q27) {
    static DuoCtl c;
    static DuoVoice v;
    c.init();
    c.apply_preset(2);  // brass
    v.init();
    c.vcf_type = type;
    c.knob[DPAGE_SOUND][DK_RES] = (uint8_t)res;
    c.knob[DPAGE_SOUND][DK_FREQ] = (uint8_t)freq;
    if (mix >= 1) { c.fader[DF_NR] = 127; c.fader[DF_V1] = 127; c.fader[DF_V2] = 127; c.nr_src = DUO_RING; }
    if (mix == 2) c.knob[DPAGE_MOD][DM_INPUT] = 127;
    c.fader[DF_VOL] = (uint8_t)vol;
    c.publish();
    float in[kBlock];
    double pk = 0.0, s2 = 0.0;
    int32_t qmax = 0;
    long n = 0;
    for (long b = 0; b < (long)(0.4 * kControlRate); b++) {
        if (b % 600 == 0) { c.key_on(48); c.key_on(55); }
        if (b % 600 == 450) c.all_off();
        c.tick();
        for (int i = 0; i < kBlock; i++) in[i] = ((b * kBlock + i) / 55) % 2 ? 1.0f : -1.0f;  // L + R at full: 2 x 436 Hz square
        float o[kBlock];
        v.render(duobus(), mix == 2 ? in : kRawSilence, o, bus().master);
        for (int i = 0; i < kBlock; i++) {
            pk = std::max(pk, (double)std::fabs(o[i]));
            s2 += (double)o[i] * o[i];
            const int32_t q = (int32_t)(clampf(o[i], -15.9f, 15.9f) * (1 << 27));  // objects/duo_voice.axo
            qmax = std::max(qmax, q < 0 ? -q : q);
            n++;
        }
    }
    if (rms) *rms = std::sqrt(s2 / n);
    if (q27) *q27 = qmax;
    return pk;
}
static void test_output_level() {
    // the limiter itself (duo_limit): x itself up to the knee, bit for bit;
    // odd, increasing and within the ceiling (below 1) above it; slope 1 at
    // the knee
    bool same = true, odd = true, rising = true, within = true;
    for (int k = 0; k <= 100000; k++) {  // |x| <= 0.8, the denormals and +-0 among them
        const float x = k == 0 ? 0.0f : k == 1 ? 1e-40f : kDuoLimKnee * ((float)k / 100000.0f);
        same = same && duo_bits(duo_limit(x)) == duo_bits(x) && duo_bits(duo_limit(-x)) == duo_bits(-x);
    }
    float prev = kDuoLimKnee;
    for (int k = 1; k <= 4000; k++) {  // 0.8 .. 1e38, logarithmically
        const float x = kDuoLimKnee * std::pow(10.0f, (float)k * (38.0f / 4000.0f)), y = duo_limit(x);
        odd = odd && duo_limit(-x) == -y;
        rising = rising && y >= prev;
        within = within && y <= kDuoLimCeil && y < 1.0f;
        prev = y;
    }
    prev = kDuoLimKnee;
    for (uint32_t u = 0x3F4CCCCEu; u < 0x3F4CCCCEu + 100000u; u++) {  // the first 100000 floats past the knee: increasing, below x
        const float y = duo_limit(raw_bitsf(u));
        rising = rising && y >= prev && y <= raw_bitsf(u);
        prev = y;
    }
    const float inf = 1e38f * 10.0f, d = 1e-4f;  // the curvature at the knee is -2/(L - k): 1e-4 takes 5e-4 off the slope
    const double slope = ((double)duo_limit(kDuoLimKnee + d) - kDuoLimKnee) / d;
    std::printf("output limiter: identity to the knee %s, odd %s, increasing %s, within %.3f (< 1) %s (at infinity %.4f), slope %.4f just past the knee\n",
                same ? "yes" : "NO", odd ? "yes" : "NO", rising ? "yes" : "NO", kDuoLimCeil, within ? "yes" : "NO",
                duo_limit(inf), slope);
    CHECK(same && odd && rising && within, "the limiter: identity %d odd %d increasing %d within %d", same, odd, rising, within);
    CHECK(duo_limit(inf) == kDuoLimCeil && std::isnan(duo_limit(std::nanf(""))), "the limiter at infinity or NaN");
    CHECK(std::fabs(slope - 1.0) < 2e-3, "the limiter's slope past the knee %.4f", slope);
    double worst = 0.0;
    int32_t qworst = 0;
    int wt = 0, wr = 0, wf = 0, wm = 0, wv = 0;
    for (int vol : {64, 100, 127})
        for (int type = 0; type < NUM_DUO_TYPES; type++)
            for (int res : {0, 40, 64, 90, 127})
                for (int freq : {30, 70, 110, 127})
                    for (int mix = 0; mix < 3; mix++) {
                        int32_t q;
                        const double p = duo_level_scene(type, res, freq, mix, vol, nullptr, &q);
                        qworst = std::max(qworst, q);
                        if (p > worst) { worst = p; wt = type; wr = res; wf = freq; wm = mix; wv = vol; }
                    }
    double r1, r2;
    const double p1 = duo_level_scene(DUO_TYPE1, 100, 44, 0, kDVolumeInit, &r1, nullptr);
    const double p2 = duo_level_scene(DUO_TYPE2, 100, 44, 0, kDVolumeInit, &r2, nullptr);
    std::printf("output: worst peak at audio/out %.4f (VOL %d, TYPE %s, RES %d, FREQ %d, mixer %d), Q27 %d of %d (full scale);"
                " brass at RES 100, power-on volume: TYPE I peak %.3f rms %.3f, TYPE II peak %.3f rms %.3f\n",
                worst, wv, wt == DUO_TYPE1 ? "I" : "II", wr, wf, wm, (int)qworst, 1 << 27, p1, r1, p2, r2);
    CHECK(worst < 1.0 && qworst < (1 << 27), "the output reaches %.4f of full scale (Q27 %d)", worst, (int)qworst);
    CHECK(r1 > 1.5 * r2 && p1 > p2, "TYPE I is no longer louder than TYPE II at high RESONANCE: rms %.3f vs %.3f", r1, r2);
}

// Clicks (2026-12-05, Nuno: "they are very click"): with two keys held, a
// preset change, the filter-type switch (button 4) and a sweep of the VCA
// source knob over its centre must not step the output. The code before the
// fixes measured in these scenes (tests/click_metric.h) 309 at bass -> S/H
// percussion, 72 at string chorus -> flute (the HPF switched out at once),
// 90 at the filter switch on flute (the new filter started from rest, the
// old one cut) and 6 on the VCA knob (its weights stepped per block). Now: gains ramped per
// sample, the sustain level and the HPF corner smoothed, the filters
// crossfaded in 5 ms.
static double duo_click_scene(int preset, int change, int kind) {
    static DuoCtl c;
    static DuoVoice v;
    static const float in[kBlock] = {0.0f};
    c.init();
    c.apply_preset(preset);
    v.init();
    std::vector<float> X;
    const long blocks = (long)(2.0f * kControlRate), at = (long)(1.0f * kControlRate);
    for (long b = 0; b < blocks; b++) {
        if (b == 10) { c.midi(0x90, 48, 100); c.midi(0x90, 63, 100); }
        if (kind == 0 && b == at) c.apply_preset(change);
        if (kind == 1 && b == at) c.midi(0xB0, 14, 127);  // button 4: VCF TYPE
        if (kind == 2 && b >= at && (b - at) % 60 == 0 && (b - at) / 60 <= 30) {  // CC 27 (VCA AR<>ADSR) 64 -> 0 -> 127 -> 64, a step every 20 ms
            const long k = (b - at) / 60;
            const long val = k <= 10 ? 64 - 64 * k / 10 : k <= 20 ? 127 * (k - 10) / 10 : 127 - 63 * (k - 20) / 10;
            c.midi(0xB0, 27, (uint8_t)val);
        }
        c.tick();
        float o[kBlock];
        v.render(duobus(), in, o);
        for (int i = 0; i < kBlock; i++) X.push_back(o[i]);
    }
    const long span = kind == 2 ? 31 * 60 + 300 : 300;
    return click_ratio(X.data(), X.size(), (size_t)(at - 30) * kBlock, (size_t)(at + span) * kBlock);
}

static void test_clicks() {
    const double r1 = duo_click_scene(5, 6, 0), r2 = duo_click_scene(3, 4, 0);
    const double r3 = duo_click_scene(4, 0, 1), r4 = duo_click_scene(0, 0, 2);
    std::printf("clicks: preset changes %.1f and %.1f, filter switch %.1f, VCA knob sweep %.1f (click measure)\n", r1, r2, r3, r4);
    CHECK(r1 < 4.0 && r2 < 4.0 && r3 < 4.0 && r4 < 4.0, "a click: presets %.1f %.1f, filter switch %.1f, VCA knob %.1f", r1, r2, r3, r4);
}

int main() {
    test_log2();
    test_clicks();
    test_keyboard();
    test_osc();
    test_alias();
    test_tuning();
    test_portamento();
    test_envelopes();
    test_lfo_repeat_sh();
    test_filters();
    test_ctl();
    test_panel();
    test_ctl_frozen();
    test_saved_presets();
    test_osc_frozen();
    test_presets();
    test_bounds();
    test_output_level();
    if (failures) {
        std::printf("duo: %d FAILED\n", failures);
        return 1;
    }
    std::printf("duo: all tests passed\n");
    return 0;
}
