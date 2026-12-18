// Host tests for the strings patch (lib/strings_voice.h, lib/strings_ctl.h).
//   make test_strings
//
// Exact results: the divide-down phases (every key's phase is its pitch
// class accumulator shifted by its octave, equal to an independent
// accumulator started with the clock, so a key press resets nothing; the
// octave above is twice the phase), the tuning of every footage note, the
// saw against quartet's q_saw, the ensemble's three taps 120 degrees apart
// and its pass-through when off. Measured and printed: aliasing, envelope
// timing, every preset's level (each must reach -20 dBFS), bounds over
// random settings.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <utility>
#include <vector>

#include "../lib/quartet_voice.h"  // q_saw, the reference for s_saw
#include "../lib/strings_ctl.h"
#include "strings_ref.h"     // the engine before the 2026-12-05 speed-ups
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

static const double kPiD = 3.14159265358979323846;
static const double kFs = 48000.0;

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
// Power outside the harmonics of f0 (below 20 kHz) relative to the
// harmonics, Blackman-Harris window, as tests/test_quartet.cpp.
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

// ---- the divide-down clock
static void test_clock() {
    // the base increments: round(f 2^32 / fs), f = 440 2^((c - 69)/12)
    for (int c = 0; c < 12; c++) {
        const double f = 440.0 * std::pow(2.0, (c - 69) / 12.0), r = f * 4294967296.0 / kFs;
        CHECK(std::fabs((double)kSBaseInc[c] - r) <= 0.5, "base increment %d: %u vs %.3f", c, kSBaseInc[c], r);
    }
    // every footage note within 0.002 cent of equal temperament (A4 = 440)
    double worst = 0;
    for (int n = 0; n < 128; n++)
        for (int f = 0; f < NUM_FOOT; f++) {
            const int m = s_foot_note(n, f), o = s_foot_oct(m, kSBaseInc[m % 12]);
            CHECK(o == m / 12, "note %d footage %d: octave %d lowered unmodulated", n, f, o);
            const double hz = (double)(kSBaseInc[m % 12] << o) * kFs / 4294967296.0;
            const double want = 440.0 * std::pow(2.0, (m - 69) / 12.0);
            worst = std::max(worst, std::fabs(1200.0 * std::log2(hz / want)));
            CHECK(m >= 0 && m <= kSMaxNote, "footage note %d out of range", m);
        }
    std::printf("tuning: every footage note within %.4f cent of 440 Hz equal temperament\n", worst);
    CHECK(worst < 0.002, "tuning off by %.4f cent", worst);

    // The phases: run the engine's clock with a modulated master (bend,
    // vibrato) and compare every octave's phase with an independent
    // accumulator of increment inc << o; and the octave above with twice it.
    static StringsEngine e;
    e.init();
    static StringsBus B;
    B = sbus();
    B.P.a = 0.002f; B.P.d = 0.1f; B.P.s = 1.0f; B.P.r = 0.1f;
    for (int s = 0; s < NUM_SEC; s++) B.P.sec[s] = 0.0f;
    B.P.lfo_hz = 5.0f; B.P.lfo_wave = 0; B.P.vib_st = 0.8f; B.P.pitch_st = 0.0f;
    B.P.cut_oct = 10.0f; B.P.q = 0.7f; B.P.env_oct = 0; B.P.track = 0; B.P.ensemble = false;
    B.P.ens_mode = ENS_FULL; B.P.ens_depth = 1; B.P.ens_speed = 1; B.P.width = 1; B.P.level = 1;
    uint32_t ind[12][10];
    for (int c = 0; c < 12; c++)
        for (int o = 0; o < 10; o++) ind[c][o] = 0;
    float l[kBlock], r[kBlock];
    int bad = 0, bad2 = 0;
    for (int blk = 0; blk < 3000; blk++) {
        B.P.pitch_st = 1.5f * std::sin(blk * 0.01);
        e.render(B, l, r);
        for (int c = 0; c < 12; c++)
            for (int o = 0; o < 10; o++) {
                ind[c][o] += (e.inc[c] << o) * (uint32_t)kBlock;
                if ((e.acc[c] << o) != ind[c][o]) bad++;
                if (o < 9 && (e.acc[c] << (o + 1)) != (uint32_t)(2u * (e.acc[c] << o))) bad2++;
            }
    }
    CHECK(bad == 0 && bad2 == 0, "octave phases: %d differ from their accumulators, %d not twice the octave below", bad, bad2);
}

// ---- the saw
static void test_saw() {
    double worst = 0, peak = 0;
    for (double f0 : {32.7, 261.63, 1046.5, 2093.0, 4186.0, 6271.9}) {
        const uint32_t inc = (uint32_t)(f0 * 4294967296.0 / kFs);
        const float idt = 4294967296.0f / (float)inc;
        uint32_t ph = 12345u;
        for (int i = 0; i < 40000; i++) {
            const float p = (float)(ph >> 8) * (1.0f / 16777216.0f);
            const float a = s_saw(ph, inc, idt), b = q_saw(p, idt);
            worst = std::max(worst, (double)std::fabs(a - b));
            peak = std::max(peak, (double)std::fabs(a));
            ph += inc;
        }
    }
    std::printf("saw: max |s_saw - q_saw| %.2e, peak %.3f\n", worst, peak);
    CHECK(worst < 2e-5, "s_saw differs from q_saw by %.2e", worst);
    CHECK(peak <= 1.2, "saw peak %.3f", peak);
    std::printf("footage saw aliasing (48 kHz, to 20 kHz):");
    for (double f0 : {261.63, 1046.5, 2093.0, 2793.83, 4186.0}) {  // C4, C6, C7, F7, C8
        const uint32_t inc = (uint32_t)(f0 * 4294967296.0 / kFs + 0.5);
        const float idt = 4294967296.0f / (float)inc;
        std::vector<float> y(20000);
        uint32_t ph = 0;
        for (int i = 0; i < 20000; i++) { y[i] = s_saw(ph, inc, idt); ph += inc; }
        const double a = alias_db(y, f0);
        std::printf(" %.0f Hz %.1f dB;", f0, a);
        CHECK(a < (f0 < 500 ? -55 : f0 < 3000 ? -46 : -40), "saw at %.0f Hz aliases at %.1f dB", f0, a);
    }
    std::printf("\n");
}

// A bus with every section silent but the one asked for, sustain 1.
static StringsBus quiet_bus() {
    StringsBus B;
    B = sbus();
    StringsParams &P = B.P;
    P.a = 0.002f; P.d = 0.05f; P.s = 1.0f; P.r = 0.2f;
    for (int s = 0; s < NUM_SEC; s++) P.sec[s] = 0.0f;
    P.split = 48; P.bass_all = false; P.velocity = false;
    P.pitch_st = 0; P.vib_st = 0; P.lfo_hz = 1; P.lfo_wave = 0;
    P.cut_oct = 10.4f; P.q = 0.707f; P.env_oct = 0; P.track = 0;
    P.ensemble = false; P.ens_mode = ENS_FULL; P.ens_depth = 1; P.ens_speed = 1; P.width = 1; P.level = 1;
    for (int k = 0; k < kSSlots; k++) { B.note[k] = 60; B.gate[k] = false; B.trig[k] = 0; B.vel[k] = 1; }
    B.last_note = 60;
    return B;
}

// ---- a key pressed at any time has the clock's phase (nothing resets)
static void test_no_reset() {
    static StringsEngine e;
    e.init();
    StringsBus B = quiet_bus();
    B.P.sec[SEC_VIOLA] = 1.0f;  // 8': the key itself
    float l[kBlock], r[kBlock];
    for (int b = 0; b < 37; b++) e.render(B, l, r);  // the clock runs with no key
    B.note[3] = 69; B.gate[3] = true; B.trig[3] = 1;
    double worst = 0;
    const uint32_t inc = kSBaseInc[9] << 5;  // A4
    const float idt = 4294967296.0f / (float)inc;
    for (int b = 37; b < 400; b++) {
        e.render(B, l, r);
        if (b < 60) continue;  // the attack is over (2 ms = 6 blocks)
        for (int i = 0; i < kBlock; i++) {
            const uint32_t ph = (uint32_t)((uint64_t)(b * kBlock + i) * inc);  // an accumulator from sample 0
            const double want = kSKeyGain * s_saw(ph, inc, idt);
            worst = std::max(worst, std::fabs(e.bus[SEC_VIOLA][i] - want));
        }
    }
    std::printf("no reset: a key pressed at block 37 follows the clock's saw within %.2e\n", worst);
    CHECK(worst < 1e-6, "the key's phase is not the clock's: %.2e", worst);
}

// ---- envelopes
static void test_envelope() {
    static StringsEngine e;
    e.init();
    StringsBus B = quiet_bus();
    B.P.sec[SEC_VIOLA] = 1.0f;
    B.P.a = 0.5f; B.P.d = 0.3f; B.P.s = 0.6f; B.P.r = 1.0f;
    float l[kBlock], r[kBlock];
    B.note[0] = 60; B.gate[0] = true; B.trig[0] = 1;
    int b = 0, reached = -1;
    for (; b < 3000 && reached < 0; b++) { e.render(B, l, r); if (e.slot[0].x >= 1.0f) reached = b + 1; }
    const double ta = reached / kControlRate;
    std::printf("envelope: attack 0.5 s reaches 1 after %.4f s;", ta);
    CHECK(std::fabs(ta - 0.5) < 2.0 / kControlRate, "attack took %.4f s", ta);
    for (int i = 0; i < 6000; i++) e.render(B, l, r);
    CHECK(e.slot[0].st == SSlot::SUSTAIN && std::fabs(e.slot[0].x - 0.6f) < 1e-6, "sustain %g", e.slot[0].x);
    B.gate[0] = false;
    int n = 0;
    while (e.slot[0].x > 0.006f && n < 10000) { e.render(B, l, r); n++; }
    const double tr = n / kControlRate;
    std::printf(" release 1 s falls 99 %% in %.4f s\n", tr);
    CHECK(std::fabs(tr - 1.0) < 0.01, "release took %.4f s", tr);
    // a key pressed again while releasing restarts its attack from its level
    const float lvl = e.slot[0].x;
    B.gate[0] = true; B.trig[0] = 2;
    e.render(B, l, r);
    CHECK(e.slot[0].st == SSlot::ATTACK && e.slot[0].x >= lvl, "retrigger from %g gave %g", lvl, e.slot[0].x);
}

// ---- sections and the bass split
static double bus_energy(StringsEngine &e, int s) {
    double a = 0;
    for (int i = 0; i < kBlock; i++) a += e.bus[s][i] * e.bus[s][i];
    return a;
}
static void test_sections() {
    static StringsEngine e;
    float l[kBlock], r[kBlock];
    for (int n : {40, 60}) {
        for (int all = 0; all < 2; all++) {
            e.init();
            StringsBus B = quiet_bus();
            for (int s = 0; s < NUM_SEC; s++) B.P.sec[s] = 1.0f;
            B.P.bass_all = all;
            B.note[0] = (uint8_t)n; B.gate[0] = true; B.trig[0] = 1;
            for (int b = 0; b < 50; b++) e.render(B, l, r);
            const bool bass = bus_energy(e, SEC_BASS) > 0;
            CHECK(bass == (all || n < 48), "key %d bass_all %d: bass %s", n, all, bass ? "on" : "off");
            CHECK(bus_energy(e, SEC_CELLO) > 0 && bus_energy(e, SEC_VIOLA) > 0 && bus_energy(e, SEC_VIOLIN) > 0,
                  "key %d: a section is silent", n);
        }
    }
    // a section at 0 renders nothing (and the others still sound)
    e.init();
    StringsBus B = quiet_bus();
    B.P.sec[SEC_VIOLIN] = 1.0f;
    B.note[0] = 60; B.gate[0] = true; B.trig[0] = 1;
    for (int b = 0; b < 50; b++) e.render(B, l, r);
    CHECK(bus_energy(e, SEC_CELLO) == 0 && bus_energy(e, SEC_VIOLA) == 0 && bus_energy(e, SEC_BASS) == 0 &&
          bus_energy(e, SEC_VIOLIN) > 0, "silent sections rendered");
    double out = 0;
    for (int i = 0; i < kBlock; i++) out += l[i] * l[i];
    CHECK(out > 0, "violin alone is silent");
}

// ---- the ensemble
static void test_ensemble() {
    static SEnsemble en;
    StringsParams P = quiet_bus().P;
    // off from power-on: the output is the input, exactly
    en.init();
    P.ensemble = false;
    float in[kBlock], l[kBlock], r[kBlock];
    uint32_t rng = 7;
    auto uni = [&]() { rng = rng * 1664525u + 1013904223u; return (float)(rng >> 8) * (2.0f / 16777216.0f) - 1.0f; };
    bool same = true;
    for (int b = 0; b < 300; b++) {
        for (int i = 0; i < kBlock; i++) in[i] = uni();
        en.process(P, in, l, r);
        for (int i = 0; i < kBlock; i++) same = same && l[i] == in[i] && r[i] == in[i];
    }
    CHECK(same, "ensemble off is not the dry signal");
    // the taps 120 degrees apart: the slow offsets sum to 0 (SLOW mode)
    double sum = 0, lo = 1e9, hi = -1e9;
    static SEnsemble em[NUM_ENS];  // one per mode at the deepest and fastest: its depths stay at that mode's
    en.init();
    for (int m = 0; m < NUM_ENS; m++) em[m].init();
    for (int b = 0; b < 20000; b++) {
        float d[3];
        en.step_lfos(ENS_SLOW, 1.0f, 1.0f, d);
        sum = std::max(sum, std::fabs((double)(d[0] - kSEnsCentre) + (d[1] - kSEnsCentre) + (d[2] - kSEnsCentre)));
        for (int m = 0; m < NUM_ENS; m++) {
            em[m].step_lfos(m, kSEnsMaxDepth, 4.0f, d);
            for (int t = 0; t < 3; t++) { lo = std::min(lo, (double)d[t]); hi = std::max(hi, (double)d[t]); }
        }
    }
    std::printf("ensemble: slow taps' offsets sum to at most %.2e samples; delays %.1f .. %.1f samples of %d\n",
                sum, lo, hi, kSEnsLen);
    CHECK(sum < 1e-3, "the taps are not 120 degrees apart: %.3e", sum);
    CHECK(lo >= 1 && hi <= kSEnsLen - 2, "delays out of the line: %.1f .. %.1f", lo, hi);
    // bounded by 0.975 sup|in| in every mode, depth, speed, width, through the crossfade
    double worst = 0, worst_on = 0;
    for (int m = 0; m < NUM_ENS; m++) {
        en.init();
        P.ens_mode = m;
        for (int b = 0; b < 4000; b++) {
            P.ensemble = (b / 300) % 2 == 0;
            P.ens_depth = kSEnsMaxDepth * (0.5f + 0.5f * uni());
            P.ens_speed = 1.0f + 0.9f * uni();
            P.width = 0.5f + 0.5f * uni();
            for (int i = 0; i < kBlock; i++) in[i] = uni();
            en.process(P, in, l, r);
            for (int i = 0; i < kBlock; i++) {
                const double a = std::max(std::fabs(l[i]), std::fabs(r[i]));
                worst = std::max(worst, a);
                if (en.wg == 1.0f && P.ensemble && (b % 300) > 20) worst_on = std::max(worst_on, a);
            }
        }
    }
    std::printf("ensemble: peak %.3f for inputs within 1 (bound 1; fully on %.3f, bound 0.975)\n", worst, worst_on);
    CHECK(worst <= 1.0 + 1e-6, "ensemble output %.4f above its bound", worst);
    CHECK(worst_on <= 0.975 + 1e-5, "ensemble output on %.4f above its bound", worst_on);
}

// ---- the controller
static StringsCtl sc;
static void kon(int n, int v = 100) { sc.midi(0x90, (uint8_t)n, (uint8_t)v); sc.tick(); }
static void koff(int n) { sc.midi(0x80, (uint8_t)n, 0); sc.tick(); }
static void cc1(int n, int v) { sc.midi(0xB0, (uint8_t)n, (uint8_t)v); sc.tick(); }
static void cc16(int n) { sc.midi(0xBF, (uint8_t)n, 127); sc.midi(0xBF, (uint8_t)n, 0); sc.tick(); }
static void pad(int n, int v = 100) { sc.midi(0x99, (uint8_t)n, (uint8_t)v); sc.midi(0x89, (uint8_t)n, 0); sc.tick(); }
static int slots_on(int n) {
    int c = 0;
    for (int i = 0; i < kSSlots; i++) c += sbus().gate[i] && sbus().note[i] == n;
    return c;
}
static int gated() {
    int c = 0;
    for (int i = 0; i < kSSlots; i++) c += sbus().gate[i];
    return c;
}
static void test_keys() {
    sc.init();
    for (int n = 40; n < 40 + kSSlots; n++) kon(n);
    CHECK(gated() == kSSlots, "%d keys: %d slots on", kSSlots, gated());
    bool distinct = true;
    for (int n = 40; n < 40 + kSSlots; n++) distinct = distinct && slots_on(n) == 1;
    CHECK(distinct, "%d keys did not get a slot each", kSSlots);
    kon(70);  // one more steals the oldest (40)
    CHECK(slots_on(70) == 1 && slots_on(40) == 0 && gated() == kSSlots, "the extra key did not take the oldest slot");
    for (int n = 40; n < 71; n++) koff(n);
    CHECK(gated() == 0, "all released: %d still on", gated());
    // a key again takes its own (releasing) slot
    int own = -1;
    for (int i = 0; i < kSSlots; i++) if (sbus().note[i] == 50) own = i;
    const uint32_t t0 = sbus().trig[own];
    kon(50);
    CHECK(sbus().gate[own] && sbus().note[own] == 50 && sbus().trig[own] == t0 + 1, "key 50 did not reuse its slot");
    koff(50);
    // HOLD keeps keys; off releases them
    cc16(115);
    kon(60); kon(64); koff(60); koff(64);
    CHECK(slots_on(60) == 1 && slots_on(64) == 1, "HOLD did not keep the keys");
    cc16(115);
    CHECK(gated() == 0, "HOLD off did not release");
    // the sustain pedal
    kon(62);
    cc1(64, 127);
    koff(62);
    CHECK(slots_on(62) == 1, "the pedal did not sustain");
    kon(65); koff(65);
    CHECK(slots_on(65) == 1, "a key played with the pedal down was not sustained");
    cc1(64, 0);
    CHECK(gated() == 0, "pedal up did not release");
    // velocity reaches the bus
    kon(67, 30);
    for (int i = 0; i < kSSlots; i++)
        if (sbus().gate[i] && sbus().note[i] == 67) CHECK(std::fabs(sbus().vel[i] - 30 / 127.0f) < 1e-6, "velocity %g", sbus().vel[i]);
    koff(67);
}
static void test_controls() {
    sc.init();
    StringsParams &P = sbus().P;
    // faders 5-8 are the sections (power-on: faders jump)
    cc1(75, 0); cc1(76, 127); cc1(77, 64); cc1(78, 32);
    CHECK(P.sec[SEC_BASS] == 0 && P.sec[SEC_CELLO] == 1 && std::fabs(P.sec[SEC_VIOLA] - 64 / 127.0f) < 1e-6 &&
          std::fabs(P.sec[SEC_VIOLIN] - 32 / 127.0f) < 1e-6, "faders 5-8");
    // faders 3-4: cutoff, resonance (2026-12-18: the played controls on the faders)
    cc1(73, 127); cc1(74, 0);
    CHECK(P.cut_oct == 10.0f && P.q == 0.5f, "faders 3-4: %g %g", P.cut_oct, P.q);
    // pot modes 2 and 3 are the FX page: knob 1 WIDTH
    cc1(41, 64);
    CHECK(sc.page == SPAGE_FX, "pot mode 2 is not FX");
    cc1(51, 64); cc1(51, 32);  // anchored at 64 with the preset's 110: halfway down is 55
    CHECK(sc.knob[SPAGE_FX][SX_WIDTH] == 55 && std::fabs(P.width - 55 / 127.0f) < 1e-6, "FX knob 1: WIDTH %d", sc.knob[SPAGE_FX][SX_WIDTH]);
    // SOUND knob 1 is ATTACK: back on the SOUND page the knob (at 32) picks
    // up the preset's attack from where it is: at the top, 5 s
    cc1(21, 127);
    CHECK(sc.page == SPAGE_SOUND && std::fabs(P.a - 5.0f) < 1e-3, "SOUND knob 1 at the top: attack %g", P.a);
    // buttons: 1 LFO wave (under the LFO RATE fader since 2026-12-18), 5 bass all, 6 key track, 7 velocity,
    // 8 ensemble, 9 next preset; 2, 3, 4 do nothing
    const bool b0 = P.bass_all, e0 = P.ensemble;
    cc1(15, 127); cc1(16, 0); cc1(17, 127); cc1(18, 0);
    CHECK(P.bass_all != b0 && P.track == 1.0f && P.velocity && P.ensemble != e0, "buttons 5-8");
    const int p0 = sc.preset, w0 = sc.lfo_wave;
    cc1(12, 0); cc1(13, 127); cc1(14, 127);
    CHECK(sc.preset == p0 && sc.lfo_wave == w0, "a free button changed something");
    cc1(11, 127);
    CHECK(sc.lfo_wave == (w0 + 1) % 5 && sbus().P.lfo_wave == sc.lfo_wave, "button 1 did not step the LFO wave: %d", sc.lfo_wave);
    cc1(19, 127);
    CHECK(sc.preset == 1, "button 9 did not step to preset 2");
    // track < >: the ensemble mode, bounded
    sc.apply_preset(0);
    cc16(103); cc16(103); cc16(103);
    CHECK(P.ens_mode == ENS_FAST, "track > to FAST: %d", P.ens_mode);
    cc16(102); cc16(102); cc16(102);
    CHECK(P.ens_mode == ENS_SLOW, "track < to SLOW: %d", P.ens_mode);
    // pads: top row presets; the PATCH pad mode's bottom row (ch 14) loads
    // patches 9-16 (patch_switch), not presets; Undo preset 1
    pad(48);
    CHECK(sc.preset == 4, "top pad 5: preset %d", sc.preset);
    sc.midi(0x9D, patch_pad_note(6), 100); sc.tick();
    CHECK(sc.preset == 4, "PATCH bottom pad 7 (ch 14) changed the preset: %d", sc.preset);
    cc16(77);
    CHECK(sc.preset == 0, "Undo: preset %d", sc.preset);
    // bottom pads by pressure: OCTAVE raises the pitch by 12 while held
    sc.midi(0x99, 45, 90); sc.tick();  // bottom pad 6 (note 45)
    CHECK(P.pitch_st == 12.0f, "OCTAVE pad: %g", P.pitch_st);
    sc.midi(0x89, 45, 0); sc.tick();
    CHECK(P.pitch_st == 0.0f, "OCTAVE pad released: %g", P.pitch_st);
    // pickup: after a preset, a fader moves from the stored value, without a jump
    sc.apply_preset(1);   // violins: VIOLIN 120
    cc1(78, 31);          // the fader sits at 32: one step down moves the value from 120, not to 31
    CHECK(sc.fader[SF_VIOLIN] == 116, "fader 8 jumped to %d", sc.fader[SF_VIOLIN]);
    // every preset publishes finite, in-range values
    for (int p = 0; p < kNumSPresets; p++) {
        sc.apply_preset(p);
        sc.tick();
        bool ok = P.a > 0 && P.d > 0 && P.r > 0 && P.s >= 0 && P.s <= 1 && P.q >= 0.5f && P.q <= 12 &&
                  P.ens_mode >= 0 && P.ens_mode < NUM_ENS && P.split >= 36 && P.split <= 72;
        for (int s = 0; s < NUM_SEC; s++) ok = ok && P.sec[s] >= 0 && P.sec[s] <= 1;
        CHECK(ok, "preset %d publishes values out of range", p + 1);
    }
}

// The panel (2026-12-18, the common ground: the played controls on the
// faders, the envelope on SOUND knobs 1-4): every value has exactly one
// control, each CC moves the value the layout names, and pickup follows the
// value (its own control's position), not the control that held it before.
static void test_panel() {
    {
        int seen[NUM_SV] = {0};
        for (int g = 0; g < NUM_SPAGES; g++)
            for (int k = 0; k < 8; k++) seen[kSPanelKnob[g][k]]++;
        for (int f = 0; f < NUM_SF; f++) seen[kSPanelFader[f]]++;
        int bad = 0;
        for (int id = 0; id < NUM_SV; id++) bad += seen[id] != 1;
        CHECK(bad == 0, "the panel: %d values without exactly one control", bad);
    }
    // each control at power-on (it jumps) to a distinct value: the value the layout names
    struct C { uint8_t cc; uint8_t *v; const char *name; };
    sc.init();
    const C cs[] = {
        {21, &sc.fader[SF_A], "SOUND knob 1 ATTACK"},       {22, &sc.fader[SF_D], "SOUND knob 2 DECAY"},
        {23, &sc.fader[SF_S], "SOUND knob 3 SUSTAIN"},      {24, &sc.fader[SF_R], "SOUND knob 4 RELEASE"},
        {25, &sc.knob[SPAGE_SOUND][SK_ENSDEPTH], "SOUND knob 5 ENS DEPTH"},
        {26, &sc.knob[SPAGE_SOUND][SK_ENSSPEED], "SOUND knob 6 ENS SPEED"},
        {27, &sc.knob[SPAGE_SOUND][SK_SPLIT], "SOUND knob 7 SPLIT"},
        {28, &sc.knob[SPAGE_SOUND][SK_ENV], "SOUND knob 8 ENV>CUTOFF"},
        {71, &sc.knob[SPAGE_SOUND][SK_LFORATE], "fader 1 LFO RATE"},
        {72, &sc.knob[SPAGE_SOUND][SK_VIB], "fader 2 VIBRATO"},
        {73, &sc.knob[SPAGE_SOUND][SK_CUT], "fader 3 CUTOFF"},
        {74, &sc.knob[SPAGE_SOUND][SK_RES], "fader 4 RESONANCE"},
        {75, &sc.fader[SF_BASS], "fader 5 BASS"},            {76, &sc.fader[SF_CELLO], "fader 6 CELLO"},
        {77, &sc.fader[SF_VIOLA], "fader 7 VIOLA"},          {78, &sc.fader[SF_VIOLIN], "fader 8 VIOLIN"},
        {79, &sc.fader[SF_VOL], "fader 9 volume"}};
    int i = 0;
    for (const C &c : cs) {
        const uint8_t v = (uint8_t)(3 + 7 * i++);
        cc1(c.cc, v);
        CHECK(*c.v == v, "%s: CC %d to %d left it at %d", c.name, c.cc, v, *c.v);
    }
    // pickup by value: fader 3 (CUTOFF) left at 10, SOUND knob 7 (SPLIT,
    // where the cutoff was before) at 120; after a preset the cutoff, moved
    // one step from 10, stays within a step of the preset's value, and the
    // knob moves SPLIT from where it is (no jump of the cutoff either way)
    sc.init();
    cc1(73, 10); cc1(27, 120);
    sc.apply_preset(1);
    const uint8_t cut0 = sc.knob[SPAGE_SOUND][SK_CUT], split0 = sc.knob[SPAGE_SOUND][SK_SPLIT];
    cc1(73, 11);
    CHECK(std::abs((int)sc.knob[SPAGE_SOUND][SK_CUT] - (int)cut0) <= 2,
          "pickup: the cutoff jumped from %d to %d (its fader moved one step)", cut0, sc.knob[SPAGE_SOUND][SK_CUT]);
    cc1(27, 119);
    CHECK(std::abs((int)sc.knob[SPAGE_SOUND][SK_SPLIT] - (int)split0) <= 2 && sc.knob[SPAGE_SOUND][SK_CUT] != 119,
          "pickup: SPLIT jumped from %d to %d (its knob moved one step)", split0, sc.knob[SPAGE_SOUND][SK_SPLIT]);
    // a page change re-anchors the page's knob values, not the faders'
    cc1(51, 64); cc1(21, 64);
    const uint8_t lfo0 = sc.knob[SPAGE_SOUND][SK_LFORATE];
    cc1(21, 65);
    CHECK(sc.knob[SPAGE_SOUND][SK_LFORATE] == lfo0, "SOUND knob 1 moved the LFO RATE");
    // a value on a knob re-anchors at a preset and a page change: knob 1
    // left at 10 on the FX page, preset 2 (attack 80), back on SOUND one step
    // up: the attack moves from 80, it does not jump to 11
    sc.init();
    cc1(51, 10);
    sc.apply_preset(1);
    cc1(21, 11);
    CHECK(std::abs((int)sc.fader[SF_A] - 80) <= 2, "pickup: ATTACK jumped from 80 to %d (its knob moved one step)", sc.fader[SF_A]);
}

// Saved presets (lib/preset_store.h): the gesture over MIDI, the round trip
// of random panels, and coverage: the records of preset i laid over preset j
// give preset i's buses, for every pair (a field load() sets but the records
// miss would show). The state compared: both buses (strings_voices', and
// freak's for the delay, reverb and volume).
struct SView {
    uint8_t sb[sizeof(StringsBus)];
    uint8_t fx[sizeof(Bus)];
    void take() { std::memcpy(sb, &sbus(), sizeof sb); std::memcpy(fx, &bus(), sizeof fx); }
    bool same() const { return std::memcmp(sb, &sbus(), sizeof sb) == 0 && std::memcmp(fx, &bus(), sizeof fx) == 0; }
};
static void s_lock(int v) { sc.midi(0xBF, 52, (uint8_t)v); }
static void s_select(int v) { sc.midi(0xBF, 51, (uint8_t)v); }
static void s_top_pad(int k) { pad(k < 4 ? 40 + k : 44 + k); }
static void test_saved_presets() {
    pstest::ready();
    sc.init();
    const uint32_t nrec = pstest::record_bytes(sc);
    CHECK(nrec <= kPsSlotBytes - 2, "strings records %u bytes, slot %u", nrec, kPsSlotBytes - 2);
    std::printf("strings: saved preset records %u bytes\n", nrec);
    SView want;
    uint8_t buf[kPsSlotBytes];
    for (int i = 0; i < kNumSPresets; i++)
        for (int j = 0; j < kNumSPresets; j++) {
            sc.apply_preset(i);
            sc.publish();
            want.take();
            const PsReader r = pstest::records(sc, buf, sizeof buf);
            sc.apply_preset(j);
            sc.recall_fields(r);
            sc.publish();
            CHECK(want.same(), "preset %d's records over preset %d: other buses", i + 1, j + 1);
        }
    // random panels: save with the gesture, play another preset, recall
    uint32_t seed = 99;
    auto rnd = [&seed]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; };
    static const uint8_t pots[3] = {21, 41, 51};
    static const uint8_t cc16s[] = {102, 103, 77};  // ensemble mode, Undo (not Click: a tap is not saved)
    int bad = 0;
    for (int it = 0; it < 300; it++) {
        for (int m = 0; m < 12; m++) {
            const uint32_t x = rnd() % 4, v = rnd() % 128;
            if (x == 0) sc.midi(0xB0, (uint8_t)(pots[rnd() % 3] + rnd() % 8), (uint8_t)v);  // both pages
            else if (x == 1) sc.midi(0xB0, (uint8_t)(71 + rnd() % 8), (uint8_t)v);       // faders 1-8
            else if (x == 2) sc.midi(0xB0, (uint8_t)(11 + rnd() % 8), 127);              // buttons 1-8
            else sc.midi(0xBF, cc16s[rnd() % 3], 127);
            sc.tick();
        }
        if (rnd() % 4 == 0) sc.delay_on = !sc.delay_on;  // no button: a preset's own
        const int k = (int)(rnd() % 8), j = (int)((k + 1 + rnd() % 7) % 8);
        sc.publish();
        want.take();
        const uint32_t w0 = pstore().want;
        s_lock(127); s_top_pad(k); s_lock(0); sc.tick();
        if (!want.same() || sc.preset != k || pstore().want != w0 + 1 || !ps_saved(k)) bad++;
        s_top_pad(j);
        s_top_pad(k);
        if (!want.same()) bad++;
    }
    CHECK(bad == 0, "random panels: %d of 300 saves or recalls differ", bad);
    // a released Lock, and one held over 3 s, recall instead
    const uint32_t w0 = pstore().want;
    s_lock(127); s_lock(0); s_top_pad(2);
    CHECK(pstore().want == w0 && sc.preset == 2, "a released Lock saved");
    s_lock(127);
    for (uint32_t t = 0; t <= kPsArmTicks + 1; t++) sc.tick();
    s_top_pad(3);
    CHECK(pstore().want == w0 && sc.preset == 3, "Lock armed after 3 s");
    // Select + pad: the built-in back, and heard at once
    SView builtin;
    pstest::absent();
    sc.init();
    sc.apply_preset(4);
    sc.publish();
    builtin.take();
    pstest::ready();
    sc.init();
    cc1(73, 5);  // fader 3 (cutoff) jumps at power-on
    s_lock(127); s_top_pad(4); s_lock(0); sc.tick();
    CHECK(ps_saved(4), "slot 5 not saved");
    s_top_pad(0);
    s_select(127); s_top_pad(4); s_select(0); sc.tick();
    CHECK(!ps_saved(4) && builtin.same() && sc.preset == 4, "Select + pad: not the built-in");
    // power-on and Undo recall a saved preset 1
    cc1(73, 9);
    s_lock(127); s_top_pad(0); s_lock(0); sc.tick();
    sc.publish();
    want.take();
    sc.init();
    CHECK(want.same(), "power-on is not the saved preset 1");
    s_top_pad(5);
    cc16(77);
    CHECK(want.same(), "Undo is not the saved preset 1");
    // no store: the gesture does nothing
    pstest::absent();
    sc.init();
    sc.publish();
    want.take();
    s_lock(127); s_top_pad(6); s_lock(0); sc.tick();
    CHECK(want.same() && sc.preset == 0 && !ps_saved(6), "without a store the gesture acted");
    pstest::absent();
}

// The demo phrase through controller + engine; returns peak, rms over the preset.
static void play_preset(int p, std::vector<float> &L, std::vector<float> &R) {
    static StringsCtl c;
    static StringsEngine e;
    c.init();
    c.apply_preset(p);
    e.init();
    struct Ev { float t; uint8_t s, n, v; };
    std::vector<Ev> ph;
    const uint8_t c1[4] = {48, 51, 55, 58}, c2[4] = {53, 56, 60, 63}, line[4] = {67, 70, 72, 75};
    for (int i = 0; i < 4; i++) {
        ph.push_back({0.0f, 0x90, c1[i], 96});
        ph.push_back({1.6f, 0x80, c1[i], 0});
        ph.push_back({1.6f, 0x90, c2[i], 92});
        ph.push_back({3.2f, 0x80, c2[i], 0});
        ph.push_back({3.2f + 0.3f * i, 0x90, line[i], 100});
        ph.push_back({3.2f + 0.3f * i + 0.28f, 0x80, line[i], 0});
    }
    std::sort(ph.begin(), ph.end(), [](const Ev &a, const Ev &b) { return a.t < b.t || (a.t == b.t && a.s < b.s); });
    const long per = (long)(5.6f * kControlRate);
    size_t next = 0;
    float l[kBlock], r[kBlock];
    for (long b = 0; b < per; b++) {
        const float t = (float)b / kControlRate;
        while (next < ph.size() && ph[next].t <= t) { c.midi(ph[next].s, ph[next].n, ph[next].v); next++; }
        c.tick();
        e.render(sbus(), l, r);
        for (int i = 0; i < kBlock; i++) { L.push_back(l[i]); R.push_back(r[i]); }
    }
}
static void test_presets() {
    for (int p = 0; p < kNumSPresets; p++) {
        std::vector<float> L, R;
        play_preset(p, L, R);
        double s2 = 0, pk = 0;
        bool finite = true;
        for (size_t i = 0; i < L.size(); i++) {
            finite = finite && std::isfinite(L[i]) && std::isfinite(R[i]);
            s2 += 0.5 * (L[i] * L[i] + R[i] * R[i]);
            pk = std::max(pk, (double)std::max(std::fabs(L[i]), std::fabs(R[i])));
        }
        std::printf("preset %d %-15s peak %.3f (%.1f dBFS) rms %.3f\n", p + 1, kSPresets[p].name, pk,
                    20 * std::log10(pk + 1e-12), std::sqrt(s2 / L.size()));
        CHECK(finite, "preset %d: not finite", p + 1);
        CHECK(pk >= 0.1, "preset %d peaks at %.3f, below -20 dBFS", p + 1, pk);
        CHECK(pk <= 1.0, "preset %d peaks at %.3f, above full scale", p + 1, pk);
    }
}

// ---- bounds over random settings, every slot sounding
static void test_bounds() {
    static StringsCtl c;
    static StringsEngine e;
    uint32_t rng = 99;
    auto r7 = [&]() { rng = rng * 1664525u + 1013904223u; return (uint8_t)(rng >> 25); };
    double worst = 0;
    bool finite = true;
    for (int trial = 0; trial < 40; trial++) {
        c.init();
        e.init();
        for (int k = 0; k < 8; k++) { c.midi(0xB0, (uint8_t)(21 + k), r7()); c.midi(0xB0, (uint8_t)(51 + k), r7()); }
        for (int f = 0; f < 8; f++) c.midi(0xB0, (uint8_t)(71 + f), r7());
        c.midi(0xB0, 73, 127);  // open low-pass (fader 3), top resonance (fader 4) at times
        c.midi(0xB0, 74, (uint8_t)(trial % 2 ? 127 : r7()));
        for (int k = 0; k < 16; k++) c.midi(0x90, (uint8_t)(24 + (int)(r7() % 80)), 127);
        if (trial % 3 == 0) c.midi(0x99, 45, 127);  // OCTAVE
        c.midi(0xE0, 0x7F, 0x7F);                   // bend up
        float l[kBlock], r[kBlock];
        for (int b = 0; b < 3000; b++) {
            c.tick();
            e.render(sbus(), l, r);
            for (int i = 0; i < kBlock; i++) {
                finite = finite && std::isfinite(l[i]) && std::isfinite(r[i]);
                worst = std::max(worst, (double)std::max(std::fabs(l[i]), std::fabs(r[i])));
            }
        }
    }
    std::printf("bounds: 40 random settings, 16 keys struck, bend up: peak %.2f\n", worst);
    CHECK(finite, "random settings: not finite");
    CHECK(worst < 8.0, "random settings: peak %.2f", worst);
}

// The ensemble's read points (2026-12-05, after the tour's ENS MODE scene):
// a mode change or a depth jump (a preset, the WIDE pad) moved the three
// delays to their new depths within one block, up to 94 samples in 16
// (FULL -> FAST at DEPTH 1.5), the read point racing at 5.9 samples a
// sample. The rule (CLAUDE.md, clicks): a delay's read point moves at most
// kDelaySlew = 0.25 samples a sample. Here every tap's delay at each block
// end (SEnsemble::d, interpolated linearly across the block) against the
// one before, over mode changes, depth jumps 0 <-> kSEnsMaxDepth and the
// fastest SPEED (the LFOs' own motion is part of the bound); then the
// depths must have arrived: once settled, the delays equal the unslewed
// formula's, exactly. The code before the slew: 7.0 samples a sample; now
// 0.153 (the bound in lib/strings_voice.h, kSEnsDepthSlew: 0.229).
static void test_ensemble_slew() {
    static SEnsemble en;
    StringsParams P = quiet_bus().P;
    en.init();
    P.ensemble = true;
    P.ens_speed = 4.0f;
    P.width = 1.0f;
    float in[kBlock], l[kBlock], r[kBlock];
    for (int i = 0; i < kBlock; i++) in[i] = 0.0f;
    double worst = 0.0, settled = 0.0;
    float prev[3];
    for (int b = 0; b < 12000; b++) {
        P.ens_mode = (b / 400) % NUM_ENS;                          // a mode change every 400 blocks
        P.ens_depth = ((b / 1300) % 2) ? kSEnsMaxDepth : (b / 650) % 2 ? 0.0f : 1.0f;  // depth jumps
        en.process(P, in, l, r);
        if (b > 0)
            for (int t = 0; t < 3; t++) worst = std::max(worst, std::fabs((double)en.d[t] - prev[t]) / kBlock);
        for (int t = 0; t < 3; t++) prev[t] = en.d[t];
        if (b % 400 == 399 && b % 650 >= 120) {  // 120+ blocks after the last change of either: arrived
            const float ds = kSEnsSlowD[P.ens_mode] * P.ens_depth, df = kSEnsFastD[P.ens_mode] * P.ens_depth;
            for (int t = 0; t < 3; t++) {
                float ps = en.slow + (float)t * (1.0f / 3.0f), pf = en.fast + (float)t * (1.0f / 3.0f);
                if (ps >= 1.0f) ps -= 1.0f;
                if (pf >= 1.0f) pf -= 1.0f;
                const float want = kSEnsCentre + ds * s_sin01(ps) + df * s_sin01(pf);
                settled = std::max(settled, std::fabs((double)en.d[t] - want));
            }
        }
    }
    std::printf("ensemble: read points move at most %.3f samples a sample over mode changes and depth jumps (rule 0.25);"
                " settled delays off the formula by %g\n", worst, settled);
    CHECK(worst <= 0.25, "an ensemble read point moves %.3f samples a sample (rule: 0.25)", worst);
    CHECK(settled == 0.0, "the settled ensemble delays differ from the formula by %g", settled);
}

// The same as heard: ENS MODE FULL -> FAST (Track >) and back (Track <)
// with a chord held, ENS DEPTH at the top, at 14 phases of the slow LFO
// (one cycle at 0.6 Hz), click measure (tests/click_metric.h) around the
// switch against the same window with no switch: the code before the slew
// measured 5.24 (no switch 1.38); now 1.37.
static double s_ens_switch(int track_cc, double ts, bool sw) {
    static StringsCtl c;
    static StringsEngine e;
    c.init();
    e.init();
    c.midi(0xB0, 25, 127);                         // ENS DEPTH (SOUND knob 5) to the top (the power-on page: it jumps)
    if (track_cc == 102) c.midi(0xBF, 103, 127);   // start in FAST, switch back to FULL
    std::vector<float> L, R;
    const long at = (long)(ts * kControlRate), blocks = at + (long)(0.5 * kControlRate);
    for (long b = 0; b < blocks; b++) {
        if (b == 300) for (int n : {36, 60, 63, 67}) c.midi(0x90, (uint8_t)n, 100);
        if (sw && b == at) c.midi(0xBF, (uint8_t)track_cc, 127);
        c.tick();
        float l[kBlock], r[kBlock];
        e.render(sbus(), l, r);
        for (int i = 0; i < kBlock; i++) { L.push_back(l[i]); R.push_back(r[i]); }
    }
    const size_t a = (size_t)(at - 30) * kBlock, z = (size_t)(at + 300) * kBlock;
    return std::max(click_ratio(L.data(), L.size(), a, z), click_ratio(R.data(), R.size(), a, z));
}
static void test_ens_switch_clicks() {
    double worst = 0.0, base = 0.0;
    for (int track_cc : {103, 102})
        for (int k = 0; k < 14; k++) {
            const double ts = 1.0 + 0.119 * k;
            worst = std::max(worst, s_ens_switch(track_cc, ts, true));
            base = std::max(base, s_ens_switch(track_cc, ts, false));
        }
    std::printf("clicks: ENS MODE FULL <-> FAST with a chord held, 14 LFO phases each way: %.2f (no switch %.2f)\n", worst, base);
    CHECK(worst < 2.5, "an ENS MODE switch clicks: %.2f (no switch %.2f)", worst, base);
}

// The engine against its frozen pre-speed-up copy (tests/strings_ref.h):
// the same buses in, the same samples out (difference exactly 0), through
// every preset, sections switched on and off, BASS split/all, key slots
// filling and stealing, releases, bend and vibrato moving the clock, the
// OCTAVE pad (folds near kSMaxNote), the ensemble modes, random knobs.
static void test_engine_ref() {
    static StringsCtl c;
    static StringsEngine e;
    static sref::StringsEngine o;
    static sref::StringsBus ob;
    static_assert(sizeof(ob) == sizeof(StringsBus), "the buses differ");
    uint32_t rng = 4242;
    auto r7 = [&]() { rng = rng * 1664525u + 1013904223u; return (uint8_t)(rng >> 25); };
    long samples = 0;
    double maxd = 0.0;
    double peak = 0.0;
    for (int trial = 0; trial < 24; trial++) {
        c.init();
        c.apply_preset(trial % kNumSPresets);
        e.init();
        o.init();
        if (trial < 4) {  // every section on (add_key3), BASS split and all, cello on and off
            for (int f = SF_BASS; f <= SF_VIOLIN; f++) c.fader[f] = 110;  // set directly: MIDI would only anchor the pickup
            c.bass_all = trial & 1;
            if (trial & 2) c.fader[SF_CELLO] = 0;  // CELLO off: BASS takes the 16' alone (h0 = 0)
            for (int k = 0; k < 16; k++) c.midi(0x90, (uint8_t)(28 + 5 * k), 100);
        }
        float l[kBlock], r[kBlock], ol[kBlock], orr[kBlock];
        for (int b = 0; b < 4000; b++) {
            if (b % 97 == 0) c.midi(0x90, (uint8_t)(24 + (int)(r7() % 92)), (uint8_t)(1 + r7()));
            if (b % 131 == 50) c.midi(0x80, (uint8_t)(24 + (int)(r7() % 92)), 0);
            if (b % 113 == 7) c.midi(0xB0, (uint8_t)(71 + (int)(r7() % 8)), r7());          // faders: LFO, filter, sections
            if (b % 157 == 9) c.midi(0xB0, (uint8_t)(21 + (int)(r7() % 8)), r7());          // SOUND knobs: envelope, ensemble, split, env
            if (b % 211 == 3) c.midi(0xB0, (uint8_t)(51 + (int)(r7() % 8)), r7());          // FX knobs
            if (b % 173 == 11) c.midi(0xE0, r7(), r7());                                     // bend
            if (b % 307 == 13) c.midi(0xB0, 1, r7());                                        // mod wheel
            if (b % 401 == 17) c.midi(0xB0, (uint8_t)(11 + (int)(r7() % 8)), 127);           // fader buttons
            if (b % 509 == 19) c.midi(0xBF, 103, 127);                                       // Track >: ensemble mode
            if (b % 601 == 23) c.midi(0x99, (uint8_t)(r7() % 2 ? 45 : 44), (uint8_t)(1 + r7() % 127));  // OCTAVE, DIVE
            if (b % 601 == 400) { c.midi(0x89, 45, 0); c.midi(0x89, 44, 0); }
            c.tick();
            std::memcpy(&ob, &sbus(), sizeof(ob));
            e.render(sbus(), l, r);
            o.render(ob, ol, orr);
            for (int i = 0; i < kBlock; i++) {
                maxd = std::max(maxd, (double)std::max(std::fabs(l[i] - ol[i]), std::fabs(r[i] - orr[i])));
                peak = std::max(peak, (double)std::fabs(l[i]));
                samples++;
            }
        }
    }
    std::printf("engine vs its pre-speed-up copy: %ld stereo samples (peak %.2f), max difference %g\n", samples, peak, maxd);
    CHECK(peak > 0.1, "the comparison ran on silence: peak %g", peak);
    CHECK(maxd == 0.0, "the engine changed its output: max difference %g", maxd);
}

// The ensemble's read point just behind the write point (2026-12-14, after
// freak::Delay's overrun): rp = w - d in (-2^-15, 0) wraps to rp + kSEnsLen,
// which rounds to kSEnsLen exactly, and buf[kSEnsLen] (the next member, w) was read
// as a float. Position kSEnsLen is position 0 with f = 0: the read gives buf[0].
static void test_ensemble_wrap() {
    static SEnsemble e;
    e.init();
    e.buf[0] = 0.25f;
    e.w = 5;
    const float d = 5.00001f;
    const float rp = (float)e.w - d + (float)kSEnsLen;
    const float y = e.read(d);
    CHECK(rp == (float)kSEnsLen && y == 0.25f, "strings ensemble: read point just behind the write point: rp + kSEnsLen = %.6f, read %g (want buf[0] = 0.25)", rp, y);
}

int main() {
    test_ensemble_wrap();
    test_engine_ref();
    test_clock();
    test_saw();
    test_no_reset();
    test_envelope();
    test_sections();
    test_ensemble();
    test_ensemble_slew();
    test_ens_switch_clicks();
    test_keys();
    test_controls();
    test_panel();
    test_presets();
    test_bounds();
    test_saved_presets();
    if (failures) { std::printf("strings: %d FAILED\n", failures); return 1; }
    std::printf("strings: all tests passed\n");
    return 0;
}
