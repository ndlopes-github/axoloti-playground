// Host tests for the pads patch (lib/pad_fft.h, lib/pads_build.h,
// lib/pads_voice.h, lib/pads_ctl.h). make test_pads (or make test)
//
// Exact results where there are any: the FFTs against direct sums in double
// (small sizes) and by Parseval and a single cosine at the full size; a
// built table's spectrum against its design (random phases leave the
// magnitudes exact up to 16-bit rounding); its band limit; the pitch of the
// voices against the keys. Measured and printed: build time on this host,
// levels, the crossfades' largest step.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <type_traits>
#include <vector>

#include "../lib/pads_ctl.h"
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

static_assert(std::is_trivially_destructible<PadVoice>::value, "PadVoice");
static_assert(std::is_trivially_destructible<PadMix>::value, "PadMix");
static_assert(std::is_trivially_destructible<PadsCtl>::value, "PadsCtl");
static_assert(std::is_trivially_destructible<PadTables>::value, "PadTables");
static_assert(std::is_trivially_destructible<PadBus>::value, "PadBus");
static_assert(sizeof(PadSpec) == 16, "PadSpec has no padding");

// The voice as first written (per-voice Env, Glide and Svf, three loops,
// the reads into a block buffer): the reference the faster PadVoice must
// reproduce sample for sample (test_voice_ref).
// Adds g * the source to l, r over n samples, g from g0 in steps dg.
// Left reads at the phase, right half a table further.
inline void ref_read_add(PadSrc &s, float *l, float *r, int n, float g0, float dg) {
    if (!s.t) {
        s.ph += s.inc * (uint32_t)n;
        return;
    }
    const int16_t *t = s.t;
    uint32_t ph = s.ph;
    const uint32_t inc = s.inc, mask = kPadN - 1, half = kPadN / 2;
    float g = g0;
    for (int i = 0; i < n; i++) {
        const uint32_t i0 = ph >> 15, i1 = (i0 + 1) & mask;
        const float fr = (float)(ph & 0x7FFF) * (1.0f / 32768.0f);
        const float a0 = (float)t[i0], a1 = (float)t[i1];
        const float b0 = (float)t[i0 ^ half], b1 = (float)t[i1 ^ half];
        l[i] += g * (a0 + fr * (a1 - a0));
        r[i] += g * (b0 + fr * (b1 - b0));
        g += dg;
        ph += inc;
    }
    s.ph = ph;
}

struct RefVoice {
    PadSrc cur, old;
    int32_t xf;            // crossfade samples left (old -> cur)
    uint32_t gen_seen;
    Env amp, fenv;
    Glide gl;
    Svf fl, fr;
    float vel, g;          // velocity 0..1; the gain at the end of the last block
    uint8_t note;
    bool gate;
    uint32_t trig, trig_seen, rng;

    void init(uint32_t seed) {
        cur.t = old.t = 0;
        cur.ph = old.ph = 0;
        cur.inc = old.inc = 1u << 15;
        cur.oct = old.oct = 2;
        xf = 0;
        gen_seen = 0;
        amp.init();
        fenv.init();
        gl.init();
        fl.init();
        fr.init();
        vel = 0.8f;
        g = 0.0f;
        note = 60;
        gate = false;
        trig = trig_seen = 0;
        rng = seed * 2654435761u + 0x6D2B79F5u;
        if (rng == 0) rng = 1;
    }
    uint32_t rnd() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng;
    }
    // Crossfade from what plays now to table o (from the same phase, or a
    // new one). From no table yet (cur.t = 0) that is a fade-in from silence.
    void switch_to(const PadTables &T, int o, bool new_phase) {
        if (g > 0.0f || amp.x > 0.0f) { old = cur; xf = kPadXf; } else { old.t = 0; xf = 0; }
        gen_seen = T.gen[o];
        __asm__ volatile("" ::: "memory");  // the generation before the pointer (see pad_publish)
        cur.t = pad_front(T, o);
        cur.oct = o;
        if (new_phase) cur.ph = rnd();
    }

    // Adds one block (kBlock samples) to L, R.
    void render(const PadParams &P, const PadTables &T, float *L, float *R) {
        // The pitch first (glide moves it), then the table for it: a key
        // starts a new random place in its table; past +-kPadSwitchSt from the
        // table's base, the next table; a rebuilt table, a crossfade into it.
        const float pitch = gl.tick((float)note, P.glide ? P.glide_t : 0.0f) + P.pitch_mod;
        const float base = T.base[cur.oct];
        if (trig != trig_seen) {
            trig_seen = trig;
            switch_to(T, pad_oct_for(pitch), true);
        } else if ((pitch > base + kPadSwitchSt && cur.oct < kPadOct - 1) || (pitch < base - kPadSwitchSt && cur.oct > 0))
            switch_to(T, pad_oct_for(pitch), false);
        else if (T.gen[cur.oct] != gen_seen)
            switch_to(T, cur.oct, false);  // a new table for this octave
        const float a = amp.tick(gate, P.amp_a, P.amp_d, P.amp_s, P.amp_r, false);
        const float fe = fenv.tick(gate, P.f_a, P.f_d, P.f_s, P.f_r, false);
        const float vg = P.velocity ? 0.3f + 0.7f * vel : 1.0f;
        const float g1 = a * P.level * vg * (1.0f / 32768.0f);
        if (g1 == 0.0f && g == 0.0f) {  // silent: keep the phases moving only
            cur.ph += cur.inc * (uint32_t)kBlock;
            xf = 0;
            return;
        }
        cur.inc = (uint32_t)(fast_exp2((pitch - T.base[cur.oct]) * (1.0f / 12.0f)) * 32768.0f + 0.5f);
        if (xf > 0) old.inc = (uint32_t)(fast_exp2((pitch - T.base[old.oct]) * (1.0f / 12.0f)) * 32768.0f + 0.5f);
        float l[kBlock], r[kBlock];
        for (int i = 0; i < kBlock; i++) l[i] = r[i] = 0.0f;
        if (xf > 0) {  // crossfade: cur from 1 - xf/K up, old from xf/K down
            const float k0 = (float)xf * (1.0f / kPadXf), dk = -1.0f / kPadXf;
            ref_read_add(cur, l, r, kBlock, 1.0f - k0, -dk);
            ref_read_add(old, l, r, kBlock, k0, dk);
            xf -= kBlock;
            if (xf <= 0) { xf = 0; old.t = 0; }
        } else {
            ref_read_add(cur, l, r, kBlock, 1.0f, 0.0f);
        }
        // width: a, b -> ((1+w) a + (1-w) b) / 2 and its mirror
        const float wp = 0.5f * (1.0f + P.width), wm = 0.5f * (1.0f - P.width);
        float oct = P.cutoff_oct + P.env_oct * fe;
        if (P.keytrack) oct += ((float)note - 60.0f) * (1.0f / 12.0f);
        if (P.velocity) oct += 2.0f * (vel - 0.7f);
        fl.set(20.0f * fast_exp2(clampf(oct, 0.0f, 10.2f)), P.q);
        fr.a1 = fl.a1; fr.a2 = fl.a2; fr.a3 = fl.a3; fr.k = fl.k;
        const float dg = (g1 - g) * (1.0f / kBlock);
        float gg = g;
        switch (P.fmode) {  // one plain loop per mode
        case 1:
            for (int i = 0; i < kBlock; i++) {
                gg += dg;
                const float xl = wp * l[i] + wm * r[i], xr = wm * l[i] + wp * r[i];
                L[i] += gg * fl.process(xl, 1);
                R[i] += gg * fr.process(xr, 1);
            }
            break;
        case 2:
            for (int i = 0; i < kBlock; i++) {
                gg += dg;
                const float xl = wp * l[i] + wm * r[i], xr = wm * l[i] + wp * r[i];
                L[i] += gg * fl.process(xl, 2);
                R[i] += gg * fr.process(xr, 2);
            }
            break;
        default:
            for (int i = 0; i < kBlock; i++) {
                gg += dg;
                const float xl = wp * l[i] + wm * r[i], xr = wm * l[i] + wp * r[i];
                L[i] += gg * fl.process(xl, 0);
                R[i] += gg * fr.process(xr, 0);
            }
        }
        g = g1;
    }
};

static const double kPiD = 3.14159265358979323846;

static uint32_t lcg = 12345;
static float frand() {  // uniform [-1, 1)
    lcg = lcg * 1664525u + 1013904223u;
    return (float)(lcg >> 8) * (2.0f / 16777216.0f) - 1.0f;
}

// One sine table for every transform here: n = kPadN covers all sizes.
static std::vector<float> g_sin(kPadN / 4 + 1);

static void test_fft() {
    // complex FFT against the direct DFT, both directions
    double worst = 0;
    for (uint32_t m = 2; m <= 1024; m <<= 1) {
        for (int sign = -1; sign <= 1; sign += 2) {
            std::vector<Cpx> x(m);
            std::vector<double> xr(m), xi(m);
            for (uint32_t j = 0; j < m; j++) { x[j].re = frand(); x[j].im = frand(); xr[j] = x[j].re; xi[j] = x[j].im; }
            CHECK(pad_fft(x.data(), m, sign, g_sin.data(), kPadN, PadNoStop()), "fft stopped");
            double e2 = 0, r2 = 0;
            for (uint32_t k = 0; k < m; k++) {
                double sr = 0, si = 0;
                for (uint32_t j = 0; j < m; j++) {
                    const double a = sign * 2 * kPiD * (double)((uint64_t)j * k % m) / m;
                    sr += xr[j] * std::cos(a) - xi[j] * std::sin(a);
                    si += xr[j] * std::sin(a) + xi[j] * std::cos(a);
                }
                e2 += (x[k].re - sr) * (x[k].re - sr) + (x[k].im - si) * (x[k].im - si);
                r2 += sr * sr + si * si;
            }
            worst = std::fmax(worst, std::sqrt(e2 / r2));
        }
    }
    std::printf("complex FFT, m = 2 .. 1024, both signs: worst relative rms error %.2e\n", worst);
    CHECK(worst < 1e-5, "complex FFT error %.2e", worst);

    // real inverse transform against the direct sum
    worst = 0;
    for (uint32_t n = 4; n <= 2048; n <<= 1) {
        const uint32_t m = n / 2;
        std::vector<Cpx> x(m);
        std::vector<double> Xr(n, 0.0), Xi(n, 0.0);
        for (uint32_t k = 0; k < m; k++) {
            x[k].re = frand(); x[k].im = k == 0 ? 0.0f : frand();
            Xr[k] = x[k].re; Xi[k] = x[k].im;
        }
        for (uint32_t k = 1; k < m; k++) { Xr[n - k] = Xr[k]; Xi[n - k] = -Xi[k]; }  // X[m] = 0
        CHECK(pad_real_ifft(x.data(), n, g_sin.data(), kPadN, PadNoStop()), "real ifft stopped");
        double e2 = 0, r2 = 0;
        for (uint32_t t = 0; t < n; t++) {
            double y = 0;
            for (uint32_t k = 0; k < n; k++) {
                const double a = 2 * kPiD * (double)((uint64_t)k * t % n) / n;
                y += Xr[k] * std::cos(a) - Xi[k] * std::sin(a);
            }
            const double got = (t & 1) ? x[t / 2].im : x[t / 2].re;
            e2 += (got - y) * (got - y);
            r2 += y * y;
        }
        worst = std::fmax(worst, std::sqrt(e2 / r2));
    }
    std::printf("real inverse FFT, n = 4 .. 2048: worst relative rms error %.2e\n", worst);
    CHECK(worst < 1e-5, "real inverse FFT error %.2e", worst);

    // full size: one cosine, and Parseval for a random spectrum
    std::vector<Cpx> x(kPadM);
    for (uint32_t k = 0; k < kPadM; k++) x[k].re = x[k].im = 0.0f;
    const uint32_t kb = 1000;
    x[kb].re = 1.0f;  // y[t] = 2 cos(2 pi kb t / n)
    CHECK(pad_real_ifft(x.data(), kPadN, g_sin.data(), kPadN, PadNoStop()), "stopped");
    double e = 0;
    for (uint32_t t = 0; t < kPadN; t++) {
        const double y = 2 * std::cos(2 * kPiD * (double)((uint64_t)kb * t % kPadN) / kPadN);
        const double got = (t & 1) ? x[t / 2].im : x[t / 2].re;
        e = std::fmax(e, std::fabs(got - y));
    }
    std::printf("real inverse FFT, n = 2^17, one cosine of amplitude 2: max error %.2e\n", e);
    CHECK(e < 2e-4, "full-size cosine error %.2e", e);
    double sx = 0;
    for (uint32_t k = 0; k < kPadM; k++) {
        x[k].re = frand(); x[k].im = k == 0 ? 0.0f : frand();
        sx += (k == 0 ? 1.0 : 2.0) * ((double)x[k].re * x[k].re + (double)x[k].im * x[k].im);
    }
    CHECK(pad_real_ifft(x.data(), kPadN, g_sin.data(), kPadN, PadNoStop()), "stopped");
    double sy = 0;
    for (uint32_t j = 0; j < kPadM; j++) sy += (double)x[j].re * x[j].re + (double)x[j].im * x[j].im;
    const double pe = std::fabs(sy / (kPadN * sx) - 1.0);
    std::printf("Parseval at n = 2^17 (sum y^2 = n sum |X|^2): relative error %.2e\n", pe);
    CHECK(pe < 1e-4, "Parseval %.2e", pe);

    // stop() abandons the transform
    int polls = 0;
    auto stop = [&polls]() { return ++polls >= 3; };
    CHECK(!pad_fft(x.data(), kPadM, 1, g_sin.data(), kPadN, stop) && polls == 3, "stop not honoured");
}

static void test_math() {
    double w = 0;
    for (int i = 0; i < 200000; i++) {
        const float v = std::exp(-20.0 + 40.0 * i / 200000.0);
        w = std::fmax(w, std::fabs(pad_log2f(v) - std::log2((double)v)));
    }
    std::printf("pad_log2f: max error %.2e (bound 2e-5)\n", w);
    CHECK(w < 2e-5, "pad_log2f error %.2e", w);
    double tw = 0;
    for (uint32_t a = 0; a < kPadN; a += 7) {
        const Cpx t = pad_twiddle(g_sin.data(), kPadN, a);
        tw = std::fmax(tw, std::fabs(t.re - std::cos(2 * kPiD * a / kPadN)));
        tw = std::fmax(tw, std::fabs(t.im - std::sin(2 * kPiD * a / kPadN)));
    }
    std::printf("twiddles: max error %.2e (bound 3.6e-6)\n", tw);
    CHECK(tw < 3.7e-6, "twiddle error %.2e", tw);
    for (int o = 0; o < kPadOct; o++) {
        const float f = pad_base_hz(o), want = 440.0f * std::pow(2.0f, (29.5f + 12 * o - 69) / 12.0f);
        const double bins = f / kPadBinHz;
        CHECK(std::fabs(bins - std::round(bins)) < 1e-3 && std::fabs(f - want) <= 0.5f * kPadBinHz + 0.02f,
              "table %d base %.4f Hz (%.3f bins), wanted %.4f", o, f, bins, want);
        const double p = 69 + 12 * std::log2(f / 440.0);
        CHECK(std::fabs(pad_base_pitch(o) - p) < 1e-3, "table %d base pitch %.5f, exact %.5f", o, pad_base_pitch(o), p);
    }
}

static PadSpec spec_of(const PadPreset &p, uint32_t seed = 1) {
    PadSpec s;
    std::memset(&s, 0, sizeof s);
    s.profile = p.profile;
    const uint8_t *b = p.knob[PDPAGE_BUILD];
    s.bw = b[0]; s.bwscale = b[1]; s.stretch = b[2]; s.bright = b[3];
    s.oddeven = b[4]; s.formant = b[5]; s.fdepth = b[6]; s.harmonics = b[7];
    s.seed = seed;
    return s;
}

// A table's magnitudes against the design: |Y_k| / sqrt(P_k) is the same
// for every bin (the scale), up to 16-bit rounding.
static void test_tables() {
    std::vector<Cpx> work(kPadM), des(kPadM), y(kPadM);
    std::vector<int16_t> t(kPadN), t2(kPadN);
    const uint32_t lim = (uint32_t)(kPadTopHz * std::pow(2.0, -kPadSwitchSt / 12.0) / kPadBinHz);
    for (int p = 0; p < kNumPdPresets; p++) {
        const PadSpec sp = spec_of(kPdPresets[p]);
        for (int o : {0, 2, 5}) {
            pad_spectrum(sp, o, des.data());
            CHECK(pad_build_table(sp, o, work.data(), g_sin.data(), t.data(), PadNoStop()), "build stopped");
            // forward transform of the table (as complex: y_j = t[2j] + i t[2j+1] is not
            // the table's spectrum, so take the real signal through a full complex FFT)
            std::vector<Cpx> full(kPadN);
            for (uint32_t i = 0; i < kPadN; i++) { full[i].re = t[i]; full[i].im = 0.0f; }
            pad_fft(full.data(), kPadN, -1, g_sin.data(), kPadN, PadNoStop());
            // the scale from the strongest bins, then the worst deviation
            double num = 0, den = 0, pmax = 0;
            for (uint32_t k = 1; k < kPadM; k++) pmax = std::fmax(pmax, des[k].re);
            for (uint32_t k = 1; k < kPadM; k++)
                if (des[k].re > 0.01 * pmax) {
                    const double m = std::hypot(full[k].re, full[k].im);
                    num += m * std::sqrt(des[k].re);
                    den += des[k].re;
                }
            const double scale = num / den;
            double worst = 0, above = 0, total = 0;
            for (uint32_t k = 1; k < kPadM; k++) {
                const double m = std::hypot(full[k].re, full[k].im);
                total += m * m;
                if (k > lim) above += m * m;
                if (des[k].re > 0.01 * pmax) worst = std::fmax(worst, std::fabs(m / (scale * std::sqrt(des[k].re)) - 1.0));
            }
            double s2 = 0;
            int pk = 0;
            for (uint32_t i = 0; i < kPadN; i++) { s2 += (double)t[i] * t[i]; pk = std::max(pk, std::abs((int)t[i])); }
            const double rms = std::sqrt(s2 / kPadN) / 32767.0;
            if (o == 2)
                std::printf("preset %d %-11s table %d: rms %.3f peak %.3f, |Y|/design within %.1e, above %d Hz %.1f dB\n",
                            p + 1, kPdPresets[p].name, o, rms, pk / 32767.0, worst,
                            (int)(lim * kPadBinHz), 10 * std::log10(above / total + 1e-30));
            CHECK(worst < 0.02, "preset %d table %d: magnitude off the design by %.3f", p + 1, o, worst);
            CHECK(above < 1e-7 * total, "preset %d table %d: energy above the limit %.2e", p + 1, o, above / total);
            CHECK(pk <= 32000 && rms > 0.05 && rms <= kPadRms + 1e-3, "preset %d table %d: rms %.3f peak %d", p + 1, o, rms, pk);
        }
        // determinism, and a new take differs
        pad_build_table(sp, 3, work.data(), g_sin.data(), t.data(), PadNoStop());
        pad_build_table(sp, 3, work.data(), g_sin.data(), t2.data(), PadNoStop());
        CHECK(std::memcmp(t.data(), t2.data(), kPadN * 2) == 0, "preset %d: the same spec built two tables", p + 1);
        pad_build_table(spec_of(kPdPresets[p], 2), 3, work.data(), g_sin.data(), t2.data(), PadNoStop());
        CHECK(std::memcmp(t.data(), t2.data(), kPadN * 2) != 0, "preset %d: a new seed changed nothing", p + 1);
    }
    // seamless loop: the step across the wrap is no larger than the largest inside
    const PadSpec sp = spec_of(kPdPresets[0]);
    pad_build_table(sp, 2, work.data(), g_sin.data(), t.data(), PadNoStop());
    int dmax = 0;
    for (uint32_t i = 0; i + 1 < kPadN; i++) dmax = std::max(dmax, std::abs(t[i + 1] - t[i]));
    const int dwrap = std::abs(t[0] - t[kPadN - 1]);
    std::printf("loop: step across the wrap %d, largest step inside %d\n", dwrap, dmax);
    CHECK(dwrap <= dmax, "the loop is not seamless (%d > %d)", dwrap, dmax);
    // a band narrower than a bin: still one partial, all the power in its bin
    PadSpec one;
    std::memset(&one, 0, sizeof one);
    one.profile = PADP_SAW; one.bw = 0; one.bwscale = 64; one.bright = 64; one.oddeven = 64; one.harmonics = 0;
    pad_spectrum(one, 1, des.data());
    int nz = 0;
    for (uint32_t k = 0; k < kPadM; k++) nz += des[k].re > 0.0f;
    const uint32_t kf = (uint32_t)std::lround(pad_base_hz(1) / kPadBinHz);
    CHECK(nz == 1 && des[kf].re > 0.99f, "one narrow partial: %d bins, %.3f in bin %u", nz, des[kf].re, kf);
    // host build time (the board is much slower: lib/pads_build.h)
    std::printf("(host: one table builds in about the time the tests above take per table)\n");
}

// Tables for a spec on the host (all octaves), into T's front buffers.
struct HostTables {
    std::vector<int16_t> mem;
    std::vector<Cpx> work;
    void build(PadTables &T, const PadSpec &sp) {
        if (mem.empty()) {
            mem.assign((size_t)2 * kPadOct * kPadN, 0);
            work.resize(kPadM);
            pad_tables_init(T);
            for (int b = 0; b < 2; b++)
                for (int o = 0; o < kPadOct; o++) T.tab[b][o] = mem.data() + ((size_t)b * kPadOct + o) * kPadN;
            T.work = work.data();
            T.sintab = g_sin.data();
        }
        for (int o = 0; o < kPadOct; o++) {
            const int b = pad_back(T, o);
            pad_build_table(sp, o, T.work, T.sintab, T.tab[b][o], PadNoStop());
            pad_publish(T, o, b);
        }
    }
};
static HostTables g_host;

// Frequency of a block of samples by linear-interpolated rising zero crossings.
static double freq_of(const std::vector<float> &x) {
    double first = -1, last = -1;
    int n = 0;
    for (size_t i = 1; i < x.size(); i++)
        if (x[i - 1] < 0 && x[i] >= 0) {
            const double t = (i - 1) + x[i - 1] / (x[i - 1] - x[i]);
            if (first < 0) first = t;
            last = t;
            n++;
        }
    return n > 1 ? (n - 1) * kSampleRate / (last - first) : 0;
}

static PadParams plain_params() {
    PadParams P;
    std::memset(&P, 0, sizeof P);
    P.amp_a = 0.001f; P.amp_d = 0.1f; P.amp_s = 1.0f; P.amp_r = 0.1f;
    P.f_a = 0.001f; P.f_d = 0.1f; P.f_s = 1.0f; P.f_r = 0.1f;
    P.cutoff_oct = 10.2f; P.q = 0.5f; P.env_oct = 0; P.fmode = 0;
    P.width = 1.0f; P.level = 1.0f;
    pad_coefs(P);
    return P;
}

static void test_voice() {
    PadTables &T = padtab();
    // one narrow partial: the voices' pitch against the keys
    PadSpec one;
    std::memset(&one, 0, sizeof one);
    one.profile = PADP_SAW; one.bw = 0; one.bwscale = 64; one.bright = 64; one.oddeven = 64; one.harmonics = 0;
    one.seed = 7;
    g_host.build(T, one);
    PadParams P = plain_params();
    double worst = 0;
    for (int note = 24; note <= 108; note += 7) {
        PadVoice v;
        v.init(3);
        v.note = (uint8_t)note; v.gate = true; v.trig = 1;
        std::vector<float> l;
        for (int b = 0; b < 3000; b++) {  // 1 s
            float L[kBlock] = {0}, R[kBlock] = {0};
            v.render(P, T, L, R);
            if (b >= 100) l.insert(l.end(), L, L + kBlock);
        }
        const double f = freq_of(l), want = 440.0 * std::pow(2.0, (note - 69) / 12.0);
        worst = std::fmax(worst, std::fabs(1200 * std::log2(f / want)));
    }
    std::printf("voice pitch, one narrow partial, keys 24 .. 108: worst %.3f cents\n", worst);
    CHECK(worst < 0.5, "voice pitch off by %.3f cents", worst);

    // a new table under a held note: the crossfade keeps the steps small
    const PadSpec warm = spec_of(kPdPresets[0]);
    g_host.build(T, warm);
    PadVoice v;
    v.init(5);
    v.note = 57; v.gate = true; v.trig = 1;
    P.width = 0.0f;
    std::vector<float> out;
    float step_before = 0, step_after = 0, prev = 0;
    for (int b = 0; b < 1200; b++) {
        if (b == 600) {  // republish octave 2 with another take
            PadSpec w2 = warm;
            w2.seed = 99;
            const int bb = pad_back(T, 2);
            pad_build_table(w2, 2, T.work, T.sintab, T.tab[bb][2], PadNoStop());
            pad_publish(T, 2, bb);
        }
        float L[kBlock] = {0}, R[kBlock] = {0};
        v.render(P, T, L, R);
        for (int i = 0; i < kBlock; i++) {
            const float d = std::fabs(L[i] - prev);
            prev = L[i];
            if (b > 100 && b < 600) step_before = std::fmax(step_before, d);
            if (b >= 600 && b < 760) step_after = std::fmax(step_after, d);
        }
    }
    std::printf("new table under a held note: largest step %.4f (before %.4f)\n", step_after, step_before);
    CHECK(step_after < 1.5f * step_before, "crossfade step %.4f vs %.4f", step_after, step_before);
    CHECK(v.gen_seen == T.gen[2] && v.xf == 0, "the voice did not move to the new table");

    // bending past the table's range moves to the next table, smoothly
    g_host.build(T, warm);
    PadVoice w;
    w.init(9);
    w.note = 50; w.gate = true; w.trig = 1;
    step_before = step_after = prev = 0;
    for (int b = 0; b < 1500; b++) {
        P.pitch_mod = b < 600 ? 0.0f : clampf((b - 600) * 0.02f, 0.0f, 12.0f);  // up an octave in 0.2 s
        float L[kBlock] = {0}, R[kBlock] = {0};
        w.render(P, T, L, R);
        for (int i = 0; i < kBlock; i++) {
            const float d = std::fabs(L[i] - prev);
            prev = L[i];
            if (b > 100 && b < 600) step_before = std::fmax(step_before, d);
            if (b >= 600) step_after = std::fmax(step_after, d);
        }
    }
    std::printf("bend up an octave: table %d -> %d, largest step %.4f (before %.4f)\n", 2, w.cur.oct, step_after, step_before);
    CHECK(w.cur.oct == 3, "after the bend the voice plays table %d", w.cur.oct);
    CHECK(step_after < 2.5f * step_before, "bend step %.4f vs %.4f", step_after, step_before);
    P.pitch_mod = 0;

    // no table yet: silence, no reads
    PadTables empty;
    std::memset(&empty, 0, sizeof empty);
    pad_tables_init(empty);
    PadVoice s;
    s.init(1);
    s.note = 60; s.gate = true; s.trig = 1;
    float mx = 0;
    for (int b = 0; b < 100; b++) {
        float L[kBlock] = {0}, R[kBlock] = {0};
        s.render(P, empty, L, R);
        for (int i = 0; i < kBlock; i++) mx = std::fmax(mx, std::fabs(L[i]) + std::fabs(R[i]));
    }
    CHECK(mx == 0.0f, "a voice without a table sounded (%g)", mx);
}

// A rebuild under every voice held in one octave: at most kPadMaxFades
// crossfades run in any block (the board's budget: a crossfading voice
// costs 4914 cycles a block, a plain one 2919), every voice is on the new
// table within kPadMaxWait + 1 blocks of the publication, its crossfade over
// 128 blocks later (inside kPadRewriteMs), and no step is larger than the
// voices' own (as for one voice above).
static void test_fade_cap() {
    PadTables &T = padtab();
    const PadSpec warm = spec_of(kPdPresets[0]);
    g_host.build(T, warm);
    PadParams P = plain_params();
    P.width = 0.0f;
    static PadVoice v[kPadVoices];
    for (int i = 0; i < kPadVoices; i++) {
        v[i].init((uint32_t)i + 1);
        v[i].note = (uint8_t)(50 + i); v[i].gate = true; v[i].trig = 1;  // all in table 2 (keys 48-59)
    }
    int most = 0, last_switch = -1;
    float prev = 0, step_before = 0, step_after = 0;
    const int pub = 600;
    for (int b = 0; b < 1400; b++) {
        if (b == pub) {
            PadSpec w2 = warm;
            w2.seed = 77;
            const int bb = pad_back(T, 2);
            pad_build_table(w2, 2, T.work, T.sintab, T.tab[bb][2], PadNoStop());
            pad_publish(T, 2, bb);
        }
        float L[kBlock] = {0}, R[kBlock] = {0};
        int fades = 0;
        for (int i = 0; i < kPadVoices; i++) fades += v[i].xf > 0;
        for (int i = 0; i < kPadVoices; i++) v[i].render(P, T, L, R, &fades);
        int running = 0;
        bool all_new = true;
        for (int i = 0; i < kPadVoices; i++) { running += v[i].xf > 0; all_new = all_new && v[i].gen_seen == T.gen[2]; }
        most = std::max(most, running);
        if (b >= pub && all_new && last_switch < 0) last_switch = b - pub;
        for (int i = 0; i < kBlock; i++) {
            const float d = std::fabs(L[i] - prev);
            prev = L[i];
            if (b > 100 && b < pub) step_before = std::fmax(step_before, d);
            if (b >= pub) step_after = std::fmax(step_after, d);
        }
    }
    bool done = true;
    for (int i = 0; i < kPadVoices; i++) done = done && v[i].xf == 0 && v[i].gen_seen == T.gen[2];
    std::printf("rebuild under %d held voices: at most %d crossfades at once, all on the new table %d blocks after it, largest step %.4f (before %.4f)\n",
                kPadVoices, most, last_switch, step_after, step_before);
    CHECK(most <= kPadMaxFades, "%d crossfades ran at once (limit %d)", most, kPadMaxFades);
    CHECK(last_switch >= 0 && last_switch <= kPadMaxWait + 1, "the last voice switched after %d blocks", last_switch);
    CHECK(last_switch + kPadXf / kBlock + 1 < (int)(kPadRewriteMs * kControlRate / 1000), "the old buffer would be rewritten while read");
    CHECK(done, "a voice did not finish on the new table");
    CHECK(step_after < 1.5f * step_before, "rebuild step %.4f vs %.4f", step_after, step_before);
}

// The faster voice against the first one: a phrase with glide, retriggers, a
// bend across a table boundary, a rebuilt table (crossfade) and all three
// filter modes; the outputs must agree sample for sample.
static void test_voice_ref() {
    PadTables &T = padtab();
    g_host.build(T, spec_of(kPdPresets[0]));
    PadVoice v;
    RefVoice r;
    v.init(11);
    r.init(11);
    PadParams P = plain_params();
    P.cutoff_oct = 7.0f; P.q = 3.0f; P.env_oct = 1.5f; P.width = 0.6f; P.keytrack = true; P.velocity = true;
    P.glide = true; P.glide_t = 0.3f; P.amp_a = 0.2f; P.amp_r = 0.4f; P.f_a = 0.5f; P.f_d = 0.3f; P.f_s = 0.4f;
    double worst = 0, peak = 0;
    for (int b = 0; b < 9000; b++) {
        P.fmode = (b / 1500) % 3;
        if (b % 1500 == 0) {  // a new key (retrigger), alternating gates
            v.note = r.note = (uint8_t)(45 + (b / 1500) * 5);
            v.trig++; r.trig++;
            v.vel = r.vel = 0.5f + 0.08f * (b / 1500);
        }
        v.gate = r.gate = (b % 1500) < 1100;
        P.pitch_mod = (b >= 3000 && b < 4500) ? clampf((b - 3000) * 0.01f, 0.0f, 9.0f) : 0.0f;
        pad_coefs(P);
        if (b == 6200) {  // rebuild octave of the held note
            PadSpec w = spec_of(kPdPresets[0], 5);
            const int o = v.cur.oct, bb = pad_back(T, o);
            pad_build_table(w, o, T.work, T.sintab, T.tab[bb][o], PadNoStop());
            pad_publish(T, o, bb);
        }
        float L1[kBlock] = {0}, R1[kBlock] = {0}, L2[kBlock] = {0}, R2[kBlock] = {0};
        v.render(P, T, L1, R1);
        r.render(P, T, L2, R2);
        for (int i = 0; i < kBlock; i++) {
            worst = std::fmax(worst, std::fmax(std::fabs(L1[i] - L2[i]), std::fabs(R1[i] - R2[i])));
            peak = std::fmax(peak, std::fabs(L2[i]));
        }
    }
    std::printf("faster voice against the first: max difference %.2e (peak %.3f)\n", worst, peak);
    CHECK(peak > 0.05 && worst <= 1e-6 * peak, "the faster voice differs by %.2e (peak %.3f)", worst, peak);
}

static void cc1(PadsCtl &c, int cc, int v) { c.midi(0xB0, (uint8_t)cc, (uint8_t)v); c.tick(); }
static void cc16(PadsCtl &c, int cc) { c.midi(0xBF, (uint8_t)cc, 127); c.tick(); }

static void test_ctl() {
    static PadsCtl c;
    PadBus &b = pbus();
    const uint32_t g0 = b.spec_gen;
    c.init();
    CHECK(b.spec_gen == g0 + 1 && pad_spec_equal(b.spec, spec_of(kPdPresets[0])), "init did not request the first build");
    // the faders and the SOUND knobs jump at power-on; the pot modes are the pages
    cc1(c, 71 + 2, 30);  // fader 3: CUTOFF
    CHECK(c.knob[PDPAGE_SOUND][PDK_CUTOFF] == 30 && c.page == PDPAGE_SOUND, "fader 3 CUTOFF");
    cc1(c, 41 + PDB_BW, kPdPresets[0].knob[PDPAGE_BUILD][PDB_BW]);  // at its value: caught up
    CHECK(c.page == PDPAGE_BUILD, "pot mode 2 is BUILD");
    cc1(c, 51 + PDX_DTIME, kPdPresets[0].knob[PDPAGE_FX][PDX_DTIME]);
    CHECK(c.page == PDPAGE_FX, "pot mode 3 is FX");
    // a BUILD knob: one request, a quarter second after it rests
    const uint32_t g1 = b.spec_gen;
    for (int v = 80; v <= 100; v += 2) cc1(c, 41 + PDB_BW, v);
    for (uint32_t i = 0; i + 2 < kPdDebounce; i++) c.tick();
    CHECK(b.spec_gen == g1, "a build was requested before the knob rested");
    for (int i = 0; i < 4; i++) c.tick();
    CHECK(b.spec_gen == g1 + 1 && b.spec.bw == c.knob[PDPAGE_BUILD][PDB_BW], "no build after the knob rested (bw %d)", b.spec.bw);
    for (uint32_t i = 0; i < 2 * kPdDebounce; i++) c.tick();
    CHECK(b.spec_gen == g1 + 1, "a second request without a change");
    PadSpec got;
    CHECK(pad_read_spec(b, got) == b.spec_gen && pad_spec_equal(got, b.spec), "pad_read_spec");
    // Track > : the profile; button 2: a new take; both rebuild
    const int prof = c.profile;
    cc16(c, 103);
    CHECK(c.profile == (prof + 1) % NUM_PADP, "track > did not step the profile");
    const uint32_t seed = c.seed;
    cc1(c, 12, 127);
    CHECK(c.seed == seed + 1, "button 2 did not make a new take");
    for (uint32_t i = 0; i < kPdDebounce + 2; i++) c.tick();
    CHECK(b.spec_gen == g1 + 2 && b.spec.seed == seed + 1 && b.spec.profile == c.profile, "profile + take: one request");
    // the amp envelope on SOUND knobs 1 and 4, faders, buttons
    cc1(c, 21, 0);  // knob 1 where BANDWIDTH left it (100): down to 0 meets the value
    cc1(c, 24, c.fader[PDF_AR]); cc1(c, 24, 127);  // knob 4 not seen yet: met at its value, then up
    CHECK(c.page == PDPAGE_SOUND && b.P.amp_a == env_time(0) && b.P.amp_r == env_time(127), "SOUND knobs 1, 4: amp A, R");
    cc1(c, 71, 127); cc1(c, 71 + 3, 0);
    CHECK(c.lfo_hz == pd_lfo_hz(127) && b.P.q == pd_q(0), "faders 1, 4: LFO RATE, RESONANCE");
    cc1(c, 79, 127);
    CHECK(bus().master == 1.0f, "fader 9 volume");
    const bool gl = c.glide, kt = c.keytrack, ve = c.velocity, de = c.delay_on;
    cc1(c, 15, 127); cc1(c, 16, 0); cc1(c, 17, 127); cc1(c, 18, 0);
    CHECK(c.glide != gl && c.keytrack != kt && c.velocity != ve && c.delay_on != de, "buttons 5-8");
    CHECK(bus().delay_on == c.delay_on && b.P.glide == c.glide, "published toggles");
    const int fm = c.fmode, lw = c.lfo_wave;
    cc1(c, 11, 127);  // button 1, under LFO RATE
    CHECK(c.lfo_wave == (lw + 1) % kNumLfoWaves && c.fmode == fm, "button 1 LFO wave: %d -> %d, filter mode %d -> %d",
          lw, c.lfo_wave, fm, c.fmode);
    cc1(c, 13, 127);  // button 3, under CUTOFF
    CHECK(c.fmode == (fm + 1) % 3 && b.P.fmode == c.fmode && c.lfo_wave == (lw + 1) % kNumLfoWaves,
          "button 3 filter mode: %d -> %d, LFO wave %d", fm, c.fmode, c.lfo_wave);
    cc1(c, 19, 127);
    CHECK(c.preset == 1, "button 9 next preset");
    // PATCH pad mode bottom row (ch 14: patches 9-16, not presets), Drum-mode top pads, Undo
    c.midi(0x9D, patch_pad_note(6), 100); c.tick();
    CHECK(c.preset == 1, "PATCH bottom pad 7 (ch 14) changed the preset: %d", c.preset);
    c.midi(0x99, 41, 100); c.tick();
    CHECK(c.preset == 1, "top pad 2");
    cc16(c, 77);
    CHECK(c.preset == 0, "Undo");
    // keys, HOLD, pedal
    c.midi(0x90, 60, 100); c.midi(0x90, 64, 90); c.tick();
    int on = 0;
    for (int i = 0; i < kPadVoices; i++) on += b.gate[i];
    CHECK(on == 2, "two keys, %d gates", on);
    cc1(c, 64, 127);
    c.midi(0x80, 60, 0); c.midi(0x80, 64, 0); c.tick();
    on = 0;
    for (int i = 0; i < kPadVoices; i++) on += b.gate[i];
    CHECK(on == 2, "the pedal did not sustain (%d)", on);
    cc1(c, 64, 0);
    on = 0;
    for (int i = 0; i < kPadVoices; i++) on += b.gate[i];
    CHECK(on == 0, "pedal up left %d gates", on);
    cc16(c, 115);
    c.midi(0x90, 62, 100); c.tick(); c.midi(0x80, 62, 0); c.tick();
    on = 0;
    for (int i = 0; i < kPadVoices; i++) on += b.gate[i];
    CHECK(on == 1 && c.hold, "HOLD did not keep the key");
    cc16(c, 115);
    on = 0;
    for (int i = 0; i < kPadVoices; i++) on += b.gate[i];
    CHECK(on == 0, "HOLD off left %d gates", on);
    // nine keys on eight voices: the oldest goes
    for (int n = 0; n < 9; n++) c.midi(0x90, (uint8_t)(48 + n), 100);
    c.tick();
    bool has48 = false, has56 = false;
    for (int i = 0; i < kPadVoices; i++) { has48 |= b.gate[i] && b.note[i] == 48; has56 |= b.gate[i] && b.note[i] == 56; }
    CHECK(!has48 && has56, "voice stealing");
    c.midi(0xB0, 123, 0); c.tick();
    // dice
    cc16(c, 74);
    CHECK(c.knob[PDPAGE_BUILD][PDB_HARM] >= 70, "dice");
    // every preset publishes finite, in-range values
    for (int p = 0; p < kNumPdPresets; p++) {
        c.apply_preset(p);
        c.tick();
        const PadParams &P = b.P;
        const bool ok = std::isfinite(P.cutoff_oct) && P.q >= 0.5f && P.q <= 20.0f && P.amp_a > 0 && P.amp_r > 0 &&
                        P.amp_s >= 0 && P.amp_s <= 1 && P.width >= 0 && P.width <= 1 && P.level > 0 &&
                        bus().delay_fb <= 0.95f && bus().rev_amount <= 1.0f;
        CHECK(ok, "preset %d publishes out-of-range values", p + 1);
    }
}

// The panel (2026-12-18): every value has exactly one control; each CC lands
// on the value the sheet says (an explicit table here, not kPdPanel*); the
// pickup follows the value, not the control.
static void test_panel() {
    static PadsCtl c;
    int seen[NUM_PV] = {0};
    for (int g = 0; g < NUM_PDPAGES; g++)
        for (int k = 0; k < 8; k++) seen[kPdPanelKnob[g][k]]++;
    for (int f = 0; f < 9; f++) seen[kPdPanelFader[f]]++;
    int bad = 0;
    for (int id = 0; id < NUM_PV; id++) bad += seen[id] != 1;
    CHECK(bad == 0, "panel: %d value(s) without exactly one control", bad);
    struct Where { uint8_t cc; uint8_t *v; const char *name; };
    uint8_t *const S = c.knob[PDPAGE_SOUND];
    std::vector<Where> w = {
        {71, &S[PDK_LFORATE], "fader 1 LFO RATE"}, {72, &S[PDK_LFOCUT], "fader 2 LFO>CUTOFF"},
        {73, &S[PDK_CUTOFF], "fader 3 CUTOFF"}, {74, &S[PDK_RESO], "fader 4 RESONANCE"},
        {75, &S[PDK_VIB], "fader 5 VIBRATO"}, {76, &S[PDK_WIDTH], "fader 6 WIDTH"},
        {77, &S[PDK_ENV], "fader 7 ENV>CUTOFF"}, {78, &S[PDK_LOWCUT], "fader 8 LOW CUT"},
        {79, &c.fader[PDF_VOL], "fader 9 volume"},
        {21, &c.fader[PDF_AA], "knob 1 amp A"}, {22, &c.fader[PDF_AD], "knob 2 amp D"},
        {23, &c.fader[PDF_AS], "knob 3 amp S"}, {24, &c.fader[PDF_AR], "knob 4 amp R"},
        {25, &c.fader[PDF_FA], "knob 5 filter A"}, {26, &c.fader[PDF_FD], "knob 6 filter D"},
        {27, &c.fader[PDF_FS], "knob 7 filter S"}, {28, &c.fader[PDF_FR], "knob 8 filter R"},
    };
    for (int k = 0; k < 8; k++) {
        w.push_back(Where{(uint8_t)(41 + k), &c.knob[PDPAGE_BUILD][k], "a BUILD knob"});
        w.push_back(Where{(uint8_t)(51 + k), &c.knob[PDPAGE_FX][k], "an FX knob"});
    }
    for (const Where &x : w) {
        c.init();
        const bool jumps = x.cc < 41 || x.cc > 58;  // power-on: SOUND knobs and faders jump; BUILD, FX pick up
        uint8_t before[NUM_PV];
        for (int id = 0; id < NUM_PV; id++) before[id] = c.val(id);
        const uint8_t to = (uint8_t)(*x.v == 30 ? 31 : 30);
        if (!jumps) cc1(c, x.cc, *x.v);  // meet the value first
        cc1(c, x.cc, to);
        int others = 0;
        for (int id = 0; id < NUM_PV; id++) others += &c.val(id) != x.v && c.val(id) != before[id];
        CHECK(*x.v == to && others == 0, "CC %d is not %s (value %d, %d other value(s) moved)", x.cc, x.name, *x.v, others);
    }
    // what they set
    c.init();
    cc1(c, 21, 127); cc1(c, 28, 0); cc1(c, 76, 127); cc1(c, 78, 0);
    CHECK(pbus().P.amp_a == env_time(127) && pbus().P.f_r == env_time(0) && pbus().P.width == 1.0f && pbus().hpf_hz == 0.0f,
          "knobs 1, 8 and faders 6, 8 do not set amp A, filter R, WIDTH, LOW CUT");
    cc1(c, 52, c.knob[PDPAGE_FX][PDX_DTIME]); cc1(c, 52, 127);
    CHECK(c.delay_s == pd_delay_s(127), "FX knob 2 did not set the delay time");

    // pickup after a preset follows the value: CUTOFF (fader 3) left at 0; a
    // preset puts its own value back; the fader moves it from there, scaled,
    // and catches it at the bottom (no jump to 1)
    c.init();
    cc1(c, 73, 0);
    c.apply_preset(7);
    const int cut = kPdPresets[7].knob[PDPAGE_SOUND][PDK_CUTOFF];
    CHECK(cut > 20 && S[PDK_CUTOFF] == cut && !c.picked[PV_SOUND + PDK_CUTOFF], "a preset: CUTOFF %d (preset %d)", S[PDK_CUTOFF], cut);
    cc1(c, 73, 1);
    CHECK(S[PDK_CUTOFF] >= cut - 1 && S[PDK_CUTOFF] <= cut + 1, "fader 3 after a preset jumped to %d (preset %d)", S[PDK_CUTOFF], cut);
    cc1(c, 73, 64);
    const int mid = S[PDK_CUTOFF];
    cc1(c, 73, 127);
    CHECK(mid > 64 && mid < 127 && S[PDK_CUTOFF] == 127 && c.picked[PV_SOUND + PDK_CUTOFF], "fader 3's pickup: %d at 64, %d at the top", mid, S[PDK_CUTOFF]);
    // a SOUND knob shares its physical knob with a BUILD and an FX knob: each
    // value keeps its own pickup. Knob 1 to 0 (amp A), then BUILD's knob 1
    // (BANDWIDTH) from there does not jump; back on SOUND, amp A follows at once
    c.init();
    cc1(c, 21, 0);
    const uint8_t bw = c.knob[PDPAGE_BUILD][PDB_BW];
    cc1(c, 41, 1);
    CHECK(bw > 10 && c.knob[PDPAGE_BUILD][PDB_BW] >= bw - 1 && c.knob[PDPAGE_BUILD][PDB_BW] <= bw + 1 && c.fader[PDF_AA] == 0,
          "BUILD knob 1 at 1: BANDWIDTH %d (was %d), amp A %d", c.knob[PDPAGE_BUILD][PDB_BW], bw, c.fader[PDF_AA]);
    cc1(c, 21, 1);
    CHECK(c.page == PDPAGE_SOUND && c.fader[PDF_AA] == 1, "back on SOUND, knob 1 at 1: amp A %d", c.fader[PDF_AA]);
    // a preset on the BUILD page: the SOUND knobs re-anchor when their page comes up
    c.init();
    cc1(c, 22, 0);   // amp D to 0 (jumps)
    const uint8_t pos = c.knob[PDPAGE_BUILD][PDB_BWSCALE];
    cc1(c, 42, pos);  // BUILD page, knob 2 met at BW SCALE
    c.apply_preset(4);
    const uint8_t ad = c.fader[PDF_AD];
    cc1(c, 22, (uint8_t)(pos - 1));  // knob 2 one step down from where BW SCALE left it: amp D moves from its value
    CHECK(ad == kPdPresets[4].fader[PDF_AD] && ad > pos + 10 && c.page == PDPAGE_SOUND && c.fader[PDF_AD] >= ad - 3 &&
          c.fader[PDF_AD] <= ad && !c.picked[PV_ENV + PDF_AD], "a preset on BUILD: amp D %d -> %d (knob at %d)", ad, c.fader[PDF_AD], pos - 1);
}

// Saved presets (lib/preset_store.h): the gesture over MIDI, the round trip
// of random panels, and coverage: the records of preset i laid over preset j
// give preset i's state, for every pair (a field load() sets but the records
// miss would show). The state compared: both buses as publish() leaves them
// from one LFO, vibrato and tremolo phase (publish advances them), and the
// spec the controller would request (the bus's waits for the knobs to rest).
struct PdView {
    uint8_t pb[sizeof(PadBus)];
    uint8_t fx[sizeof(Bus)];
    PadSpec spec;
    bool same(const PdView &o) const { return std::memcmp(this, &o, sizeof *this) == 0; }
};
static void pd_view(PadsCtl &c, PdView &v) {
    std::memset(&v, 0, sizeof v);
    c.lfo.init();
    c.vib_phase = c.trem_phase = 0.0f;
    c.publish();
    PadBus &b = pbus();
    const uint32_t g = b.spec_gen;
    const PadSpec s = b.spec;
    b.spec_gen = 0;
    std::memset(&b.spec, 0, sizeof b.spec);
    std::memcpy(v.pb, &b, sizeof b);
    b.spec_gen = g;
    b.spec = s;
    std::memcpy(v.fx, &bus(), sizeof(Bus));
    c.make_spec(v.spec);
}
static PadsCtl g_pc;
static void pd_lock(int v) { g_pc.midi(0xBF, 52, (uint8_t)v); }
static void pd_select(int v) { g_pc.midi(0xBF, 51, (uint8_t)v); }
static void pd_top_pad(int k) {
    const uint8_t n = (uint8_t)(k < 4 ? 40 + k : 44 + k);
    g_pc.midi(0x99, n, 100); g_pc.midi(0x89, n, 0); g_pc.tick();
}
static void test_saved_presets() {
    PadsCtl &c = g_pc;
    pstest::ready();
    c.init();
    const uint32_t nrec = pstest::record_bytes(c);
    CHECK(nrec <= kPsSlotBytes - 2, "pads records %u bytes, slot %u", nrec, kPsSlotBytes - 2);
    std::printf("pads: saved preset records %u bytes\n", nrec);
    PdView want, got;
    uint8_t buf[kPsSlotBytes];
    for (int i = 0; i < kNumPdPresets; i++)
        for (int j = 0; j < kNumPdPresets; j++) {
            c.apply_preset(i);
            c.seed = 7 + (uint32_t)i;  // a take of its own
            pd_view(c, want);
            const PsReader r = pstest::records(c, buf, sizeof buf);
            c.apply_preset(j);
            c.seed = 1000 + (uint32_t)j;  // another take: the recall must set it
            c.publish();  // clears dirty: the recall must set it
            c.recall_fields(r);
            pd_view(c, got);
            CHECK(want.same(got), "preset %d's records over preset %d: another state", i + 1, j + 1);
        }
    // random panels: save with the gesture, play another preset, recall
    uint32_t seed = 99;
    auto rnd = [&seed]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; };
    static const uint8_t pots[3] = {21, 41, 51};
    static const uint8_t cc16s[] = {102, 103, 74, 77};  // profile, dice, Undo (not Click: a tap is not saved)
    int bad = 0;
    for (int it = 0; it < 300; it++) {
        for (int m = 0; m < 12; m++) {
            const uint32_t x = rnd() % 4, v = rnd() % 128;
            if (x == 0) c.midi(0xB0, (uint8_t)(pots[rnd() % 3] + rnd() % 8), (uint8_t)v);  // the three pages
            else if (x == 1) c.midi(0xB0, (uint8_t)(71 + rnd() % 8), (uint8_t)v);      // faders 1-8
            else if (x == 2) c.midi(0xB0, (uint8_t)(11 + rnd() % 8), 127);             // buttons 1-8
            else c.midi(0xBF, cc16s[rnd() % 4], 127);
            c.tick();
        }
        const int k = (int)(rnd() % 8), j = (int)((k + 1 + rnd() % 7) % 8);
        pd_view(c, want);
        const uint32_t w0 = pstore().want;
        pd_lock(127); pd_top_pad(k); pd_lock(0); c.tick();
        pd_view(c, got);
        if (!want.same(got) || c.preset != k || pstore().want != w0 + 1 || !ps_saved(k)) bad++;
        pd_top_pad(j);
        pd_top_pad(k);
        pd_view(c, got);
        if (!want.same(got)) bad++;
    }
    CHECK(bad == 0, "random panels: %d of 300 saves or recalls differ", bad);
    // a released Lock, and one held over 3 s, recall instead
    const uint32_t w0 = pstore().want;
    pd_lock(127); pd_lock(0); pd_top_pad(2);
    CHECK(pstore().want == w0 && c.preset == 2, "a released Lock saved");
    pd_lock(127);
    for (uint32_t t = 0; t <= kPsArmTicks + 1; t++) c.tick();
    pd_top_pad(3);
    CHECK(pstore().want == w0 && c.preset == 3, "Lock armed after 3 s");
    // Select + pad: the built-in back, and heard at once
    PdView builtin;
    pstest::absent();
    c.init();
    c.apply_preset(4);
    pd_view(c, builtin);
    pstest::ready();
    c.init();
    cc1(c, 71 + 2, 5);  // CUTOFF (fader 3) jumps at power-on
    pd_lock(127); pd_top_pad(4); pd_lock(0); c.tick();
    CHECK(ps_saved(4), "slot 5 not saved");
    pd_top_pad(0);
    pd_select(127); pd_top_pad(4); pd_select(0); c.tick();
    pd_view(c, got);
    CHECK(!ps_saved(4) && builtin.same(got) && c.preset == 4, "Select + pad: not the built-in");
    // power-on and Undo recall a saved preset 1, and its first build is the saved spec
    cc1(c, 71 + 2, 9);  // fader 3, CUTOFF
    cc1(c, 12, 127);  // a new take
    cc1(c, 16, 127);  // and button 6 (key track)
    pd_lock(127); pd_top_pad(0); pd_lock(0); c.tick();
    pd_view(c, want);
    c.init();
    pd_view(c, got);
    CHECK(want.same(got), "power-on is not the saved preset 1");
    CHECK(pad_spec_equal(pbus().spec, got.spec), "power-on's first build is not the saved preset 1's");
    pd_top_pad(5);
    cc16(c, 77);
    pd_view(c, got);
    CHECK(want.same(got), "Undo is not the saved preset 1");
    // no store: the gesture does nothing
    pstest::absent();
    c.init();
    pd_view(c, want);
    pd_lock(127); pd_top_pad(6); pd_lock(0); c.tick();
    pd_view(c, got);
    CHECK(want.same(got) && c.preset == 0 && !ps_saved(6), "without a store the gesture acted");
    pstest::absent();
}

// Every preset through the controller and the voices (C minor 7 for 2 s):
// it must make sound (peak above -20 dBFS), as test_west asks of its presets.
static void test_presets_sound() {
    PadTables &T = padtab();
    static PadsCtl c;
    for (int p = 0; p < kNumPdPresets; p++) {
        c.init();
        c.apply_preset(p);
        c.tick();
        PadSpec sp;
        c.make_spec(sp);  // the request itself waits for the knobs to rest
        g_host.build(T, sp);
        PadVoice v[kPadVoices];
        for (int i = 0; i < kPadVoices; i++) v[i].init((uint32_t)i + 1);
        PadMix mix;
        mix.init();
        const uint8_t chord[4] = {48, 51, 55, 58};
        for (int i = 0; i < 4; i++) c.midi(0x90, chord[i], 96);
        float pk = 0;
        double s2 = 0;
        long n = 0;
        for (int blk = 0; blk < (int)(3.0f * kControlRate); blk++) {
            if (blk == (int)(2.0f * kControlRate))
                for (int i = 0; i < 4; i++) c.midi(0x80, chord[i], 0);
            c.tick();
            const PadBus &B = pbus();
            float L[kBlock] = {0}, R[kBlock] = {0};
            for (int i = 0; i < kPadVoices; i++) {
                v[i].note = B.note[i]; v[i].gate = B.gate[i]; v[i].trig = B.trig[i]; v[i].vel = B.vel[i];
                v[i].render(B.P, T, L, R);
            }
            mix.process(B.hpf_hz, L, R);
            for (int i = 0; i < kBlock; i++) {
                pk = std::fmax(pk, std::fmax(std::fabs(L[i]), std::fabs(R[i])));
                s2 += 0.5 * (L[i] * L[i] + R[i] * R[i]);
                n++;
            }
        }
        const double db = 20 * std::log10(pk + 1e-12);
        std::printf("preset %d %-11s C minor 7: peak %.3f (%.1f dBFS), rms %.3f\n", p + 1, kPdPresets[p].name, pk, db, std::sqrt(s2 / n));
        CHECK(db > -20.0 && std::isfinite(pk), "preset %d is too quiet or not finite (%.1f dBFS)", p + 1, db);
        CHECK(pk < 1.0f, "preset %d clips (%.3f)", p + 1, pk);
    }
}

int main() {
    pad_sin_table(g_sin.data(), kPadN);
    test_math();
    test_fft();
    test_tables();
    test_voice();
    test_fade_cap();
    test_voice_ref();
    test_ctl();
    test_panel();
    test_presets_sound();
    test_saved_presets();
    if (failures) {
        std::printf("pads: %d FAILED\n", failures);
        return 1;
    }
    std::printf("pads: all tests passed\n");
    return 0;
}
