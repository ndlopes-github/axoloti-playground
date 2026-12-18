// Host tests for lib/freak_dsp.h and lib/launchkey_ctl.h: make test
// They check the error bounds claimed in the comments, filter stability over
// the whole parameter range, envelope timing, the delay's output bound, and
// the Launchkey mapping that docs/cheatsheet.tex documents.
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "../lib/launchkey_ctl.h"
#include "click_metric.h"
#include "preset_test.h"
#include <vector>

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

static void test_fast_math() {
    double worst = 0;
    for (double x = -20; x <= 20; x += 0.0007) {
        double e = std::fabs(fast_exp2((float)x) / std::exp2(x) - 1.0);
        if (e > worst) worst = e;
    }
    CHECK(worst < 1.6e-4, "fast_exp2 relative error %g", worst);

    worst = 0;
    for (double x = -20; x <= 20; x += 0.0007) {
        double e = std::fabs(fast_sin((float)x) - std::sin(x));
        if (e > worst) worst = e;
    }
    CHECK(worst < 1e-5, "fast_sin absolute error %g", worst);

    worst = 0;
    for (double x = 10.0 / 48000; x <= 0.45; x += 1e-5) {
        double e = std::fabs(fast_tan_pi((float)x) / std::tan(M_PI * x) - 1.0);
        if (e > worst) worst = e;
    }
    CHECK(worst < 1e-4, "fast_tan_pi relative error %g", worst);

    // one_pole_coef: t * fs steps leave 1/100 of the distance, to 0.3 % (see
    // the error analysis at one_minus_exp2_neg), from 1 ms to 10 s
    const float times[] = {0.001f, 0.004f, 0.02f, 0.25f, 1.0f, 10.0f};
    for (float t : times) {
        const float c = one_pole_coef(t, kControlRate, kLog2_100);
        const int n = (int)(t * kControlRate + 0.5f);
        if (n < 1) continue;
        double x = 1.0;
        for (int i = 0; i < n; i++) x += c * (0.0 - x);
        // compare with the exact remainder for the rounded step count
        const double exact = std::pow(0.01, (double)n / (t * kControlRate));
        CHECK(std::fabs(x / exact - 1.0) < 3e-3, "one_pole t=%g: remainder %g, exact %g", t, x, exact);
    }

    CHECK(soft_clip(1.0f) == soft_clip(5.0f) && std::fabs(soft_clip(1.0f) - 2.0f / 3) < 1e-6, "soft clip bound");
}

static void test_env() {
    Env e;
    e.init();
    // attack 0.1 s from 0: reaches 1 at tick 0.1 * 3000 = 300
    int n = 0;
    while (e.stage != Env::DECAY && n < 10000) { e.tick(true, 0.1f, 0.2f, 0.5f, 0.3f, false); n++; }
    CHECK(std::abs(n - 300) <= 2, "attack took %d ticks, expected 300", n);
    // decay towards 0.5: after 0.2 s, 1 % of the distance (0.005) remains
    for (int i = 0; i < 600; i++) e.tick(true, 0.1f, 0.2f, 0.5f, 0.3f, false);
    CHECK(std::fabs(e.x - 0.5f) < 0.006f, "decay level %g", e.x);
    for (int i = 0; i < 3000; i++) e.tick(true, 0.1f, 0.2f, 0.5f, 0.3f, false);
    CHECK(e.stage == Env::SUSTAIN && e.x == 0.5f, "sustain stage %d level %g", e.stage, e.x);
    // release 0.3 s: 1 % of 0.5 left after 900 ticks; idle eventually
    for (int i = 0; i < 900; i++) e.tick(false, 0.1f, 0.2f, 0.5f, 0.3f, false);
    CHECK(std::fabs(e.x - 0.005f) < 0.001f, "release level %g", e.x);
    for (int i = 0; i < 6000; i++) e.tick(false, 0.1f, 0.2f, 0.5f, 0.3f, false);
    CHECK(e.stage == Env::IDLE && e.x == 0.0f, "idle after release");

    // cycle: a = 0.05, d = 0.05 loops while the gate is held
    e.init();
    int attacks = 0, prev = Env::IDLE;
    for (int i = 0; i < 3000; i++) {
        e.tick(true, 0.05f, 0.05f, 0.5f, 0.1f, true);
        if (e.stage == Env::ATTACK && prev != Env::ATTACK) attacks++;
        prev = e.stage;
        CHECK(e.x >= 0.0f && e.x <= 1.0f, "cycle level %g out of range", e.x);
    }
    CHECK(attacks >= 5 && attacks <= 12, "cycle: %d attacks in 1 s", attacks);
}

static void test_svf() {
    const float fcs[] = {10.0f, 200.0f, 1000.0f, 8000.0f, 21600.0f};
    const float qs[] = {0.5f, 0.7071f, 5.0f, 20.0f, 25.0f};
    for (float fc : fcs)
        for (float q : qs)
            for (int mode = 0; mode < 3; mode++) {
                Svf f;
                f.init();
                f.set(fc, q);
                float tail = 0;
                for (int i = 0; i < 200000; i++) {
                    float y = f.process(i == 0 ? 1.0f : 0.0f, mode);
                    if (!std::isfinite(y)) { tail = 1e9f; break; }
                    if (i > 199000) tail = std::fmax(tail, std::fabs(y));
                }
                CHECK(tail < 1e-3f, "svf fc %g q %g mode %d: impulse tail %g", fc, q, mode, tail);
            }
    // DC: LP passes, HP blocks
    Svf f;
    f.init();
    f.set(1000.0f, 0.7071f);
    float lp = 0, hp = 0;
    for (int i = 0; i < 48000; i++) lp = f.process(1.0f, 0);
    f.init();
    f.set(1000.0f, 0.7071f);
    for (int i = 0; i < 48000; i++) hp = f.process(1.0f, 2);
    CHECK(std::fabs(lp - 1.0f) < 1e-3f && std::fabs(hp) < 1e-3f, "DC: lp %g hp %g", lp, hp);
    // normalised band-pass: unit gain at the centre (exact for TPT with tan prewarp)
    f.init();
    f.set(1000.0f, 10.0f);
    float peak = 0;
    for (int i = 0; i < 96000; i++) {
        float y = f.process(std::sin(2 * M_PI * 1000.0 * i / 48000.0), 1);
        if (i > 48000) peak = std::fmax(peak, std::fabs(y));
    }
    CHECK(std::fabs(peak - 1.0f) < 0.01f, "band-pass peak gain %g", peak);
}

static void test_lfo_glide_delay() {
    for (int w = 0; w < kNumLfoWaves; w++) {
        Lfo l;
        l.init();
        int wraps = 0;
        float prev = 0;
        for (int i = 0; i < 30000; i++) {  // 10 s at 2 Hz
            float p = l.phase;
            float y = l.tick(2.0f, w);
            if (l.phase < p) wraps++;
            CHECK(y >= -1.0f && y <= 1.0f, "lfo wave %d value %g", w, y);
            prev = y;
        }
        (void)prev;
        CHECK(std::abs(wraps - 20) <= 1, "lfo wave %d: %d cycles in 10 s at 2 Hz", w, wraps);
    }

    Glide g;
    g.init();
    g.tick(60.0f, 0.5f);  // first note: no glide
    float p = 0;
    for (int i = 0; i < 1500; i++) p = g.tick(72.0f, 0.5f);  // 0.5 s
    CHECK(std::fabs(p - (72.0f - 0.12f)) < 0.02f, "glide after its time: %g (1 %% of 12 left)", p);

    static float mem[48000];
    Delay d;
    d.init(mem, 48000);
    // with the smoothed time settled at 0.25 s, an impulse comes back after 12000 samples
    for (int i = 0; i < 48000; i++) d.process(0.0f, 12000.0f, 0.0f);
    int at = -1;
    for (int i = 0; i < 20000; i++) {
        float y = d.process(i == 0 ? 1.0f : 0.0f, 12000.0f, 0.0f);
        if (y > 0.5f && at < 0) at = i;
    }
    CHECK(std::abs(at - 12000) <= 1, "delay echo at %d, expected 12000", at);
    // bound: |y| <= max|in| / (1 - fb) = 20 for fb = 0.95
    uint32_t rng = 1;
    float worst = 0;
    for (int i = 0; i < 480000; i++) {
        rng = rng * 1664525u + 1013904223u;
        float in = (float)(rng >> 8) / 8388608.0f - 1.0f;
        worst = std::fmax(worst, std::fabs(d.process(in, 3000.0f, 0.95f)));
    }
    CHECK(worst <= 20.0f, "delay output %g exceeds the bound 20", worst);
}

static void cc(Launchkey &k, int ch, int num, int v) { k.midi((uint8_t)(0xB0 | (ch - 1)), (uint8_t)num, (uint8_t)v); }
// A fader button press, as the factory Launchkey sends it: the button
// toggles, so presses alternate 127 and 0 (each acts).
static uint8_t g_btn[9];
static void press(Launchkey &k, int b) { g_btn[b - 1] = g_btn[b - 1] ? 0 : 127; cc(k, 1, 10 + b, g_btn[b - 1]); }

static void test_launchkey() {
    Launchkey k;
    k.init();
    k.tick();
    const Bus &b = bus();
    CHECK(b.shape == kInitShape, "init shape %d", b.shape);
    CHECK(std::fabs(b.master - (100.0f / 127) * (100.0f / 127)) < 1e-6f, "init master %g", b.master);
    CHECK(std::fabs(b.amp_a - 0.001f * std::pow(10.0f, 4.0f * 10 / 127)) < 1e-5f, "attack time %g", b.amp_a);

    // fader 7 is SPICE: it does not touch the shape
    const int shape0 = k.shape;
    for (int v = 0; v <= 127; v++) cc(k, 1, 77, v);
    k.tick();
    CHECK(k.shape == shape0 && std::fabs(b.spice - 1.0f) < 1e-6f, "fader 7 = spice (shape %d, spice %g)", k.shape, b.spice);
    // faders 1-4 LFO rate and amount, cutoff and resonance (the common ground)
    cc(k, 1, 71, 127); CHECK(std::fabs(k.lfo_hz - 20.0f) < 0.05f, "fader 1 = LFO rate (%g Hz)", k.lfo_hz);
    cc(k, 1, 72, 127); cc(k, 1, 73, 0); cc(k, 1, 74, 127); k.tick();
    CHECK(k.knob[PAGE_SOUND][K_LFOAMT] == 127 && b.cutoff_oct > -3.01f && b.cutoff_oct < 3.01f && std::fabs(b.q - 20.0f) < 1e-3f,
          "fader 2 = LFO amount, 3 = cutoff, 4 = resonance (cutoff %g oct, q %g)", b.cutoff_oct, b.q);

    // track < > is the only shape control: step and wrap
    k.shape = 31;
    cc(k, 16, 103, 127); CHECK(k.shape == 32, "track > -> %d", k.shape);
    cc(k, 16, 103, 127); cc(k, 16, 103, 127); CHECK(k.shape == 0, "track > wraps -> %d", k.shape);
    cc(k, 16, 102, 127); CHECK(k.shape == 33, "track < wraps -> %d", k.shape);

    // fader button 3 (under CUTOFF) cycles LP -> BP -> HP -> LP; each message
    // is a press (the factory button toggles: 127, then 0 on the next press)
    const int wave0 = k.lfo_wave, tgt0 = k.lfo_target;
    cc(k, 1, 13, 127); CHECK(k.fmode == 1, "fmode %d", k.fmode);
    cc(k, 1, 13, 0); CHECK(k.fmode == 2, "the second press (0) acts too: fmode %d", k.fmode);
    cc(k, 1, 13, 127); CHECK(k.fmode == 0, "fmode wraps %d", k.fmode);
    CHECK(k.lfo_wave == wave0 && k.lfo_target == tgt0, "button 3 moved the LFO wave or target");
    // fader button 1 (under LFO RATE) steps the LFO wave, button 2 the target
    cc(k, 1, 11, 127); CHECK(k.lfo_wave == (wave0 + 1) % kNumLfoWaves && k.fmode == 0, "button 1: LFO wave %d, fmode %d", k.lfo_wave, k.fmode);
    cc(k, 1, 12, 127); CHECK(k.lfo_target == (tgt0 + 1) % NUM_LFO_TARGETS && k.lfo_wave == (wave0 + 1) % kNumLfoWaves, "button 2: LFO target %d", k.lfo_target);
    cc(k, 1, 11, 0); cc(k, 1, 12, 0);
    for (int i = 2; i < kNumLfoWaves; i++) cc(k, 1, 11, (i & 1) ? 0 : 127);
    CHECK(k.lfo_wave == wave0 && k.fmode == 0, "button 1 wraps the LFO wave (%d)", k.lfo_wave);

    // pot modes and soft takeover: knob 5 physically at 100 on SOUND (mod attack)
    cc(k, 1, 25, 100);
    // pot mode 3 (CC 51-58) is FX: knob 5 = reverb amount, stored 40. The
    // first CC from mode 3 switches the page; the knob was last at 100, so
    // scaled pickup: f(v) = 40 - (100 - v) 40 / 100
    cc(k, 1, 55, 90); CHECK(k.page == PAGE_FX, "pot mode 3 -> FX page");
    CHECK(k.knob[PAGE_FX][K_RAMOUNT] == 36, "scaled: 10 steps down move 40 -> 36 (got %d)", k.knob[PAGE_FX][K_RAMOUNT]);
    cc(k, 1, 55, 0); CHECK(k.knob[PAGE_FX][K_RAMOUNT] == 0 && k.picked[FV_FX + K_RAMOUNT], "meets the knob at 0");
    cc(k, 1, 55, 60); CHECK(k.knob[PAGE_FX][K_RAMOUNT] == 60, "picked knob follows");
    // a knob first seen on this page anchors there and then scales: 127 -> 10 takes reverb time 64 -> 5
    cc(k, 1, 56, 127); CHECK(k.knob[PAGE_FX][K_RTIME] == 64, "first position only anchors");
    cc(k, 1, 56, 10); CHECK(k.knob[PAGE_FX][K_RTIME] == 5, "scaled from the anchor (got %d)", k.knob[PAGE_FX][K_RTIME]);
    cc(k, 1, 21, 40); CHECK(k.page == PAGE_SOUND, "pot mode 1 -> SOUND page");
    CHECK(k.fader[F_MA] == 100, "sound page mod attack kept at 100");

    // tap tempo: 1500 ticks = 0.5 s -> 2 Hz
    for (int i = 0; i < 100; i++) k.tick();
    cc(k, 16, 76, 127);
    for (int i = 0; i < 1500; i++) k.tick();
    cc(k, 16, 76, 127);
    CHECK(std::fabs(k.lfo_hz - 2.0f) < 1e-3f, "tap tempo -> %g Hz", k.lfo_hz);

    // pitch bend: full up = +2 semitones (to within one 14-bit step)
    k.midi(0xE0, 0x7F, 0x7F); k.tick();
    CHECK(std::fabs(b.pitch_mod - 2.0f) < 1e-3f, "bend up -> %g", b.pitch_mod);
    k.midi(0xE0, 0x00, 0x40); k.tick();
    CHECK(b.pitch_mod == 0.0f, "bend centre -> %g", b.pitch_mod);

    // Undo resets the sound, keeps the page
    cc(k, 1, 58, 80);
    cc(k, 16, 77, 127);
    CHECK(k.page == PAGE_FX && k.shape == kInitShape && k.fmode == 0 && k.knob[PAGE_FX][K_RAMOUNT] == 40,
          "reset: page %d shape %d fmode %d", k.page, k.shape, k.fmode);
}

// The reported failure: after a page round trip, a knob that moved meanwhile
// must still respond, in the direction it is turned, even one step at a time.
static void test_knobs_never_dead() {
    Launchkey k;
    k.init();
    for (int v = 64; v <= 100; v++) cc(k, 1, 23, v);  // amp sustain knob to 100 on SOUND
    CHECK(k.fader[F_AS] == 100, "amp sustain follows on the power-on page");
    for (int v = 100; v >= 20; v--) cc(k, 1, 53, v);     // the knob moves in pot mode 3 (FX)
    // back in pot mode 1: amp sustain is stored at 100, the knob sits at 20:
    // turning it down one step at a time must lower it (scaled pickup),
    // never leave it stuck
    int prev = k.fader[F_AS];
    int moved = 0;
    for (int v = 19; v >= 0; v--) {
        cc(k, 1, 23, v);
        const int now = k.fader[F_AS];
        CHECK(now <= prev, "turning down raised the value (%d -> %d)", prev, now);
        if (now < prev) moved++;
        prev = now;
    }
    CHECK(moved >= 15, "only %d of 20 single steps moved the value", moved);
    CHECK(k.fader[F_AS] == 0 && k.picked[FV_FADER + F_AS], "meets the knob at the end of travel");
    // turning up instead: from stored 100 with the knob at 20 the value rises
    // too, and both reach 127 together
    k.init();
    for (int v = 64; v <= 100; v++) cc(k, 1, 23, v);
    for (int v = 100; v >= 20; v--) cc(k, 1, 43, v);     // pot mode 2 (FX in freak)
    prev = k.fader[F_AS];
    for (int v = 21; v <= 127; v++) {
        cc(k, 1, 23, v);
        CHECK(k.fader[F_AS] >= prev, "turning up lowered the value");
        prev = k.fader[F_AS];
    }
    CHECK(prev == 127 && k.picked[FV_FADER + F_AS], "meets at 127 (%d)", prev);
    // once caught up the knob follows exactly
    cc(k, 1, 23, 60);
    CHECK(k.fader[F_AS] == 60, "picked knob follows exactly");
}

// Pages come from the pot mode (the CC bank): mode 1 (CC 21-28) SOUND,
// modes 2 (41-48) and 3 (51-58) FX; the page event names the CC. The old
// page buttons do nothing now.
static void test_pages() {
    CHECK(pot_cc(20) < 0 && pot_cc(21) == 0 && pot_cc(28) == 7 && pot_cc(29) < 0 && pot_cc(41) == 8 &&
          pot_cc(48) == 15 && pot_cc(51) == 16 && pot_cc(58) == 23 && pot_cc(59) < 0 && pot_cc(71) < 0, "pot_cc banks");
    Launchkey k;
    k.init();
    Event e;
    cc(k, 1, 51, 30); CHECK(k.page == PAGE_FX, "pot mode 3 -> FX");
    CHECK(k.pop_event(e) && e.type == EV_PAGE && e.a == PAGE_FX && e.b == 51, "page event names CC 51");
    cc(k, 1, 24, 30); CHECK(k.page == PAGE_SOUND, "pot mode 1 -> SOUND");
    cc(k, 1, 48, 30); CHECK(k.page == PAGE_FX, "pot mode 2 -> FX (freak has no MOD page)");
    while (k.pop_event(e)) {}
    static const int old_page_buttons[6] = {51, 52, 104, 105, 106, 107};
    for (int i = 0; i < 6; i++) cc(k, 16, old_page_buttons[i], 127);
    CHECK(k.page == PAGE_FX && !k.pop_event(e), "page buttons change nothing, and are not reported");
    cc(k, 1, 21, 30);
    press(k, 9); CHECK(k.page == PAGE_SOUND, "button 9 does not change the page");
}

// Presets: button 9 steps through them and wraps; Undo returns to preset 0.
static void test_presets() {
    // preset 0 is the power-on sound
    const Preset &p0 = kPresets[0];
    bool same = p0.shape == kInitShape && (p0.flags == P_KEYTRACK);
    for (int g = 0; g < NUM_PAGES; g++)
        for (int i = 1; i < 8; i++) same = same && p0.knob[g][i] == kKnobInit[g][i];
    same = same && p0.knob[PAGE_FX][0] == kKnobInit[PAGE_FX][0];
    for (int f = 0; f < 8; f++) same = same && p0.fader[f] == kFaderInit[f];
    CHECK(same, "preset 0 differs from the power-on values");

    Launchkey k;
    k.init();
    for (int v = 100; v >= 0; v--) cc(k, 1, 21, v);   // amp attack (SOUND knob 1) physically at 0
    cc(k, 1, 79, 50);                                 // volume at 50
    press(k, 9);                                      // button 9: preset 1
    CHECK(k.preset == 1 && k.shape == kPresets[1].shape && k.delay_on, "preset 1 applied (shape %d)", k.shape);
    CHECK(k.fader[F_MASTER] == 50, "presets keep the volume");
    CHECK(k.fader[F_AA] == kPresets[1].fader[F_AA] && !k.picked[FV_FADER + F_AA], "attack set by the preset, knob not caught up");
    cc(k, 1, 21, 1);  // one step up from 0: scaled, no jump to 1
    CHECK(k.fader[F_AA] > kPresets[1].fader[F_AA] && k.fader[F_AA] < 127, "knob scaled pickup (%d)", k.fader[F_AA]);
    for (int i = 2; i <= kNumPresets; i++) press(k, 9);
    CHECK(k.preset == 0, "button 9 wraps after %d presets (now %d)", kNumPresets, k.preset);
    press(k, 9);
    cc(k, 16, 77, 127);
    CHECK(k.preset == 0 && k.shape == kInitShape, "Undo -> preset 0");
}

// Dice: SOUND page values in range; amp envelope, FX page and volume kept.
static void test_dice() {
    Launchkey k;
    k.init();
    uint8_t fx[8], amp[4];
    for (int i = 0; i < 8; i++) fx[i] = k.knob[PAGE_FX][i];
    for (int f = 0; f < 4; f++) amp[f] = k.fader[f];
    int shapes_seen = 0;
    bool seen[kNumShapes] = {false};
    for (int roll = 0; roll < 200; roll++) {
        for (int t = 0; t < 7 + roll; t++) k.tick();
        cc(k, 16, 74, 127);
        const uint8_t *s = k.knob[PAGE_SOUND];
        CHECK(k.shape >= 0 && k.shape < kNumShapes && s[K_SPICE] <= 50, "dice shape %d, spice %d", k.shape, s[K_SPICE]);
        CHECK(s[K_CUTOFF] >= 50 && s[K_CUTOFF] <= 120 && s[K_RESO] <= 80 && s[K_LFOAMT] <= 50, "dice ranges");
        CHECK(k.fmode >= 0 && k.fmode < 3 && k.lfo_wave < kNumLfoWaves && k.lfo_target < NUM_LFO_TARGETS, "dice toggles");
        if (!seen[k.shape]) { seen[k.shape] = true; shapes_seen++; }
    }
    bool kept = true;
    for (int i = 0; i < 8; i++) kept = kept && k.knob[PAGE_FX][i] == fx[i];
    for (int f = 0; f < 4; f++) kept = kept && k.fader[f] == amp[f];
    CHECK(kept && k.fader[F_MASTER] == kFaderInit[F_MASTER], "dice must not touch FX, amp envelope, volume");
    CHECK(shapes_seen >= 25, "200 rolls reached only %d of 34 shapes", shapes_seen);
}

// Pads: top row = presets (on the strike), bottom row = performance pads that
// act only while held, by velocity and then pressure.
static void test_pads() {
    Launchkey k;
    k.init();
    const Bus &b = bus();
    k.midi(0x99, 41, 90); CHECK(k.preset == 1 && k.shape == kPresets[1].shape, "top pad 2 -> preset 1");
    k.midi(0x99, 51, 90); CHECK(k.preset == 7, "top pad 8 -> preset 7");
    k.midi(0x99, 51, 0);  CHECK(k.preset == 7, "top pad release changes nothing");
    k.midi(0xA9, 51, 80); CHECK(k.preset == 7, "top pad pressure changes nothing");
    k.midi(0x99, 49, 90); CHECK(k.preset == 5 && k.shape == kPresets[5].shape, "top pad 6 -> preset 5");
    k.midi(0x9D, patch_pad_note(1), 90); CHECK(k.preset == 5, "PATCH mode bottom pad 2 (ch 14: patches 9-16) changed the preset");
    k.midi(0x9D, patch_pad_note(2), 0); k.midi(0x8D, patch_pad_note(2), 0); k.midi(0x9D, 61, 90); k.midi(0x9D, 2, 90); k.midi(0xAD, patch_pad_note(2), 90); k.midi(0x9E, patch_pad_note(1), 90);
    CHECK(k.preset == 5, "ch 14 release, a black key, an old note 2, pressure, ch 15 (patches) leave the preset");
    k.midi(0x99, 40, 90); CHECK(k.preset == 0 && k.shape == kInitShape, "top pad 1 -> preset 0");
    k.tick();
    const float cut0 = b.cutoff_oct, pitch0 = b.pitch_mod, tim0 = b.timbre, col0 = b.color;
    const float rev0 = b.rev_amount;
    CHECK(!b.delay_on, "delay off at power-on");

    k.midi(0x99, 36, 127); k.tick();  // bottom pad 1: filter sweep, full
    CHECK(std::fabs(b.cutoff_oct - (cut0 + 4.0f)) < 1e-5f, "sweep +4 oct (%g)", b.cutoff_oct - cut0);
    k.midi(0xA9, 36, 64); k.tick();   // pressure halves it
    CHECK(std::fabs(b.cutoff_oct - (cut0 + 4.0f * 64 / 127)) < 1e-5f, "sweep follows pressure");
    k.midi(0x99, 36, 0); k.tick();    // release
    CHECK(std::fabs(b.cutoff_oct - cut0) < 1e-6f, "release ends the sweep");

    k.midi(0x99, 37, 127); k.tick();
    CHECK(std::fabs(b.pitch_mod - (pitch0 - 12.0f)) < 1e-5f, "dive -12 st (%g)", b.pitch_mod);
    k.midi(0x89, 37, 0); k.tick();    // note off also releases
    CHECK(std::fabs(b.pitch_mod - pitch0) < 1e-6f, "note off ends the dive");

    k.midi(0x99, 38, 127);            // vibrato: +-0.7 st at 6 Hz
    float lo = 1e9f, hi = -1e9f;
    for (int t = 0; t < 3000; t++) { k.tick(); lo = std::fmin(lo, b.pitch_mod); hi = std::fmax(hi, b.pitch_mod); }
    CHECK(hi - pitch0 > 0.65f && hi - pitch0 <= 0.7f + 1e-4f && pitch0 - lo > 0.65f, "vibrato depth %g..%g", lo, hi);
    k.midi(0x99, 38, 0);

    k.midi(0x99, 39, 10); k.tick();
    CHECK(std::fabs(b.pitch_mod - (pitch0 + 12.0f)) < 1e-5f, "octave up while held, at any pressure");
    k.midi(0x99, 39, 0);

    k.midi(0x99, 44, 127); k.tick();
    CHECK(b.delay_on && b.delay_fb > 0.3f && b.delay_mix >= 0.6f, "throw opens the delay (fb %g mix %g)", b.delay_fb, b.delay_mix);
    k.midi(0x99, 44, 0); k.tick();
    CHECK(!b.delay_on, "release: the delay takes no more input");

    k.midi(0x99, 45, 127); k.tick();
    CHECK(b.rev_amount > rev0 + 0.6f || b.rev_amount == 1.0f, "swell raises the reverb");
    k.midi(0x99, 45, 0);
    k.midi(0x99, 46, 127); k.midi(0x99, 47, 127); k.tick();
    CHECK(b.timbre >= tim0 + 0.49f || b.timbre == 1.0f, "timbre push");
    CHECK(b.color >= col0 + 0.49f || b.color == 1.0f, "color push");
    k.midi(0x99, 46, 0); k.midi(0x99, 47, 0); k.tick();
    CHECK(std::fabs(b.timbre - tim0) < 1e-6f && std::fabs(b.color - col0) < 1e-6f, "pushes end on release");
}

// Exhaustive check of the scaled-pickup map for every anchor (a, s).
static void test_scaled_pickup_map() {
    int bad = 0;
    for (int a = 1; a <= 126; a++)
        for (int s = 0; s <= 127; s++) {
            int prev = -1;
            for (int v = 0; v <= 127; v++) {
                const int f = Launchkey::scaled(v, a, s);
                if (f < 0 || f > 127 || f < prev) bad++;
                prev = f;
            }
            if (Launchkey::scaled(a, a, s) != s || Launchkey::scaled(0, a, s) != 0 ||
                Launchkey::scaled(127, a, s) != 127)
                bad++;
        }
    CHECK(bad == 0, "scaled pickup: %d violations of monotone / f(a)=s / f(0)=0 / f(127)=127", bad);
}

// Event log: page changes, resets and unknown CCs are reported once.
static void test_events() {
    Launchkey k;
    k.init();
    Event e;
    CHECK(!k.pop_event(e), "no events at power-on");
    cc(k, 1, 52, 64);
    CHECK(k.pop_event(e) && e.type == EV_PAGE && e.a == PAGE_FX, "page event");
    cc(k, 1, 33, 5); cc(k, 1, 33, 6);
    CHECK(k.pop_event(e) && e.type == EV_UNMAPPED && e.a == 1 && e.b == 33 && e.c == 5, "unmapped CC event");
    CHECK(!k.pop_event(e), "an unmapped CC is reported once");
    cc(k, 16, 77, 127);
    CHECK(k.pop_event(e) && e.type == EV_RESET, "reset event");
}

// The delay's read point moves at most kDelaySlew samples per sample: a
// preset that jumps the time (0.1 s -> 1.2 s here) bends the echoes instead
// of racing through the line (it read up to 24 samples per sample before,
// a crackle at preset changes; 2026-12-05). The echo of a sine stays free
// of clicks (tests/click_metric.h) while the time moves.
static void test_delay_slew() {
    static float mem[76800];
    Delay d;
    d.init(mem, 76800);
    std::vector<float> y;
    float tprev = -1.0f, worst_step = 0.0f;
    for (int i = 0; i < 48000 * 6; i++) {
        const float x = 0.5f * std::sin(2.0f * 3.14159265f * 220.0f * (float)i / 48000.0f);
        const float dt = i < 48000 * 2 ? 4800.0f : 57600.0f;
        y.push_back(d.process(i < 48000 * 2 ? x : 0.0f, dt, 0.0f));
        if (tprev >= 0.0f) worst_step = std::fmax(worst_step, std::fabs(d.t - tprev));
        tprev = d.t;
    }
    const double r = click_ratio(y.data(), y.size(), 48000 * 2 - 960, y.size() - 960);
    std::printf("delay: time 0.1 -> 1.2 s, read point step at most %.3f samples, click measure %.1f\n", worst_step, r);
    CHECK(worst_step <= kDelaySlew + 1e-4f, "the delay's read point moved %.3f samples in one sample", worst_step);
    CHECK(r < 4.0, "a click in the echoes while the time moves: %.1f", r);
}

// The read point just behind the write point (2026-12-14; groove's render
// of its 70-98 BPM bank under ASan): rp = w - t in (-h, 0), h half a float
// spacing at n (h = 2^-8 for n = 96000), wraps to rp + n, which rounds to
// n exactly, and buf[n] was read, one float past the line (on the board, a
// float of whatever lies after it in SDRAM; a NaN there would have stuck
// in the delay's low-pass). Position n is position 0 with f = 0: the read
// gives buf[0]. Every read stays inside the buffer, here under ASan.
static void test_delay_wrap() {
    const int32_t n = 96000;
    std::vector<float> mem((size_t)n);  // exactly n floats: ASan catches buf[n]
    Delay d;
    d.init(mem.data(), n);
    mem[0] = 0.25f;
    d.w = 5;
    d.t = 5.001f;
    const float rp = (float)d.w - d.t + (float)n;
    const float y = d.process(0.0f, 5.001f, 0.0f);
    CHECK(rp == (float)n && y == 0.25f, "read point just behind the write point: rp + n = %.4f, read %g (want buf[0] = 0.25)", rp, y);
}

// The filter's mode changed under a sounding note (FILTER MODE, or a preset
// that changes it while notes ring; found by the tours, 2026-12-05). The
// three outputs share one state update, so switching the output at once
// stepped the signal (a held chaotic drone: 67.7 to 112.5 on the click
// measure). SvfModes crossfades the outputs over kSvfFadeXf samples. Here a
// bright tone (20 harmonics of 110 Hz, 1/n) through fc 800 Hz, Q 4: every
// change of mode, and a second change in the middle of a fade, switched at
// once (printed: the failure) and crossfaded (required under 4); the fade
// settles in exactly kSvfFadeXf / kBlock blocks, after which the output is
// bit for bit the one of a filter switched at once (same state, same mode).
static void test_svf_modes() {
    const int n = 48000, at = 24000 - 8;  // the change inside a block, as a MIDI message lands
    std::vector<float> x(n);
    for (int i = 0; i < n; i++) {
        double s = 0.0;
        for (int h = 1; h <= 20; h++) s += std::sin(2.0 * 3.14159265358979 * 110.0 * h * i / 48000.0) / h;
        x[i] = (float)(0.4 * s);
    }
    double worst_at_once = 0.0, worst_fade = 0.0;
    int settle_blocks = 0, mismatches = 0;
    for (int m0 = 0; m0 < 3; m0++)
        for (int m1 = 0; m1 < 3; m1++) {
            if (m1 == m0) continue;
            for (int twice = 0; twice < 2; twice++) {  // twice: on to the third mode 7 blocks later
                const int m2 = 3 - m0 - m1;
                Svf a, b;
                a.init(); b.init();
                a.set(800.0f, 4.0f); b.set(800.0f, 4.0f);
                SvfModes sm;
                sm.init(m0);
                std::vector<float> ya(n), yb(n);
                int blocks = 0;
                for (int i0 = 0; i0 < n; i0 += kBlock) {
                    // the mode a block uses: the one asked at its start (block-rate control, as the voice)
                    const int mode = i0 + kBlock <= at ? m0 : (twice && i0 >= at + 7 * kBlock ? m2 : m1);
                    for (int i = i0; i < i0 + kBlock; i++) ya[i] = a.process(x[i], mode);
                    if (sm.settled(mode)) {
                        for (int i = i0; i < i0 + kBlock; i++) yb[i] = b.process(x[i], mode);
                    } else {
                        sm.block(b, mode, &x[i0], &yb[i0]);
                        blocks++;
                    }
                }
                worst_at_once = std::max(worst_at_once, click_ratio(ya.data(), n, at - 960, at + 7 * kBlock + kSvfFadeXf + 960));
                worst_fade = std::max(worst_fade, click_ratio(yb.data(), n, at - 960, at + 7 * kBlock + kSvfFadeXf + 960));
                if (!twice) settle_blocks = std::max(settle_blocks, blocks);
                for (int i = at + 8 * kBlock + 2 * kSvfFadeXf; i < n; i++) mismatches += ya[i] != yb[i];
            }
        }
    std::printf("filter mode changes: switched at once %.1f, crossfaded %.1f (click measure); the fade %d blocks, then %d samples differ\n",
                worst_at_once, worst_fade, settle_blocks, mismatches);
    CHECK(worst_fade < 4.0, "a crossfaded filter-mode change clicks: %.1f", worst_fade);
    CHECK(settle_blocks == kSvfFadeXf / kBlock, "the fade took %d blocks, not %d", settle_blocks, kSvfFadeXf / kBlock);
    CHECK(mismatches == 0, "after the fade %d samples differ from the filter switched at once", mismatches);
}

// Saved presets (lib/preset_store.h): coverage (the records of preset i
// laid over preset j give preset i's panel and bus, for every pair: a field
// load() sets but the records miss would show), the gesture over MIDI with
// random panels, the deferral to tick() (freak handles MIDI in the MIDI
// threads: a saved preset must not show its built-in first), and what the
// gesture must not do.
//
// A panel's bus is read at one frozen moment: a copy of the controller with
// the LFO at phase 0.3 holding 0.7 (every wave away from 0), the mod wheel at
// 1/2 (so the LFO reaches the bus at LFO AMOUNT 0 too), no pad or bend,
// ticked once. The volume and a tapped LFO rate are not part of a preset;
// these tests leave them alone.
static void panel(const Launchkey &k) {
    static Launchkey c;
    c = k;
    c.lfo.init();
    c.lfo.phase = 0.3f;
    c.lfo.held = 0.7f;
    c.vib_phase = 0.0f;
    for (int i = 0; i < NUM_PERF; i++) c.perf[i] = 0.0f;
    c.bend = 0.0f;
    c.modwheel = 0.5f;
    c.ps_req = 0;
    c.tick();
}
// The fields a preset sets, side by side.
static bool same_panel(const Launchkey &a, const Launchkey &b) {
    bool s = a.shape == b.shape && a.fmode == b.fmode && a.lfo_target == b.lfo_target && a.lfo_wave == b.lfo_wave &&
             a.modtimbre == b.modtimbre && a.glide == b.glide && a.keytrack == b.keytrack && a.velcut == b.velcut &&
             a.delay_on == b.delay_on && a.cycle == b.cycle && a.lfo_hz == b.lfo_hz;
    for (int g = 0; g < NUM_PAGES; g++)
        for (int i = 0; i < 8; i++) s = s && a.knob[g][i] == b.knob[g][i];
    for (int f = 0; f < 8; f++) s = s && a.fader[f] == b.fader[f];
    return s;
}
static const uint8_t kTopPad[8] = {40, 41, 42, 43, 48, 49, 50, 51};
static void top_pad(Launchkey &k, int i) { k.midi(0x99, kTopPad[i], 100); k.midi(0x99, kTopPad[i], 0); }
static void lock(Launchkey &k, int v) { cc(k, 16, 52, v); }
static void select_(Launchkey &k, int v) { cc(k, 16, 51, v); }

static void test_saved_presets() {
    static Launchkey k, ref, before;
    pstest::ready();
    k.init();
    const uint32_t nrec = pstest::record_bytes(k);
    std::printf("saved presets: freak's records %u bytes (a slot holds %u)\n", nrec, kPsSlotBytes - 2);
    CHECK(nrec <= kPsSlotBytes - 2, "freak records %u bytes, slot %u", nrec, kPsSlotBytes - 2);
    pstest::Snap<Bus> want;
    uint8_t buf[kPsSlotBytes];
    int bad = 0;
    for (int i = 0; i < kNumPresets; i++)
        for (int j = 0; j < kNumPresets; j++) {
            ref.init();
            ref.apply_preset(i);
            panel(ref);
            want.take(bus());
            const PsReader r = pstest::records(ref, buf, sizeof buf);
            k.init();
            k.apply_preset(j);
            k.recall_fields(r);
            panel(k);
            if (!want.same(bus()) || !same_panel(k, ref)) bad++;
        }
    CHECK(bad == 0, "coverage: %d of %d pairs (preset i's records over preset j) differ from preset i", bad,
          kNumPresets * kNumPresets);

    // random panels: save with the gesture, play another preset, recall
    uint32_t seed = 4321;
    auto rnd = [&seed]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; };
    static const uint8_t cc16s[] = {102, 103, 74, 118, 77};  // track < >, dice, cycle, Undo
    int bad_save = 0, bad_wait = 0, bad_recall = 0;
    pstest::ready();
    k.init();
    for (int it = 0; it < 300; it++) {
        for (int m = 0; m < 12; m++) {
            const uint32_t x = rnd() % 6, v = rnd() % 128;
            if (x == 0) cc(k, 1, 21 + (int)(rnd() % 8), (int)v);         // SOUND
            else if (x == 1) cc(k, 1, 51 + (int)(rnd() % 8), (int)v);    // FX (pot mode 3)
            else if (x == 2) cc(k, 1, 71 + (int)(rnd() % 9), (int)v);    // faders 1-9 (9 the volume)
            else if (x == 3) cc(k, 1, 11 + (int)(rnd() % 8), 127);       // buttons 1-8
            else if (x == 4) cc(k, 16, cc16s[rnd() % 5], 127);
            else top_pad(k, (int)(rnd() % 8));                           // presets, some of them saved
            k.tick();
        }
        const int s = (int)(rnd() % 8), j = (int)((s + 1 + rnd() % 7) % 8);
        panel(k);
        want.take(bus());
        ref = k;
        const uint32_t w0 = pstore().want;
        lock(k, 127); top_pad(k, s); lock(k, 0);
        const bool waits = k.ps_req != 0 && pstore().want == w0;  // the store changes in tick() only
        k.tick();
        panel(k);
        if (!waits || !want.same(bus()) || !same_panel(k, ref) || k.preset != s || pstore().want != w0 + 1 || !ps_saved(s))
            bad_save++;
        top_pad(k, j);
        k.tick();
        before = k;
        top_pad(k, s);  // saved: nothing moves before tick() (its built-in is never published)
        if (!same_panel(k, before) || k.ps_req == 0 || k.preset != s) bad_wait++;
        k.tick();
        panel(k);
        if (!want.same(bus()) || !same_panel(k, ref)) bad_recall++;
    }
    CHECK(bad_save + bad_wait + bad_recall == 0, "random panels (300): %d saves, %d waits, %d recalls wrong", bad_save,
          bad_wait, bad_recall);

    // a released Lock, and one held over 3 s, recall instead
    const uint32_t w1 = pstore().want;
    lock(k, 127); lock(k, 0); top_pad(k, 2); k.tick();
    CHECK(pstore().want == w1 && k.preset == 2, "a released Lock saved");
    lock(k, 127);
    for (uint32_t t = 0; t <= kPsArmTicks + 1; t++) k.tick();
    top_pad(k, 3); k.tick();
    CHECK(pstore().want == w1 && k.preset == 3, "Lock armed after 3 s");

    // Select + pad: the built-in back
    pstest::Snap<Bus> builtin;
    pstest::absent();
    ref.init();
    ref.apply_preset(4);
    panel(ref);
    builtin.take(bus());
    pstest::ready();
    k.init();
    cc(k, 1, 73, 5); k.tick();  // fader 3 (cutoff) jumps at power-on
    lock(k, 127); top_pad(k, 4); lock(k, 0); k.tick();
    CHECK(ps_saved(4), "slot 5 not saved");
    top_pad(k, 0); k.tick();
    select_(k, 127); top_pad(k, 4); select_(k, 0); k.tick();
    panel(k);
    CHECK(!ps_saved(4) && builtin.same(bus()) && same_panel(k, ref) && k.preset == 4, "Select + pad: not the built-in");

    // power-on and Undo recall a saved preset 1
    cc(k, 1, 73, 9); k.tick();
    lock(k, 127); top_pad(k, 0); lock(k, 0); k.tick();
    panel(k);
    want.take(bus());
    ref = k;
    k.init();
    panel(k);
    CHECK(want.same(bus()) && same_panel(k, ref), "power-on is not the saved preset 1");
    top_pad(k, 5); k.tick();
    cc(k, 16, 77, 127);
    CHECK(k.ps_req != 0, "Undo to a saved preset 1 did not wait for tick()");
    k.tick();
    panel(k);
    CHECK(want.same(bus()) && same_panel(k, ref), "Undo is not the saved preset 1");

    // two preset actions within one control tick: the second acts
    pstest::ready();
    k.init();
    cc(k, 1, 73, 20); k.tick();
    lock(k, 127); top_pad(k, 3); lock(k, 0); k.tick();
    top_pad(k, 3); top_pad(k, 5); k.tick();  // saved 4, then built-in 6
    ref.init();
    ref.apply_preset(5);
    CHECK(same_panel(k, ref) && k.preset == 5 && k.ps_req == 0, "a saved and a built-in preset in one tick: not the second");

    // no store: the gesture does nothing
    pstest::absent();
    k.init();
    panel(k);
    want.take(bus());
    lock(k, 127); top_pad(k, 6); lock(k, 0); k.tick();
    panel(k);
    CHECK(want.same(bus()) && k.preset == 0 && !ps_saved(6), "without a store the gesture acted");
    pstest::absent();
}

// The panel (2026-12-18, the common ground): every value on exactly one
// control; each CC moves the value written out here (independently of
// kFPanelKnob / kFPanelFader); power-on jumps; pickup follows the value
// after a preset and after dice; LFO RATE (fader 1) sets the LFO's rate.
static void test_panel() {
    int seen[NUM_FV] = {0};
    for (int g = 0; g < NUM_PAGES; g++)
        for (int k = 0; k < 8; k++) seen[kFPanelKnob[g][k]]++;
    for (int f = 0; f < NUM_FADERS; f++) seen[kFPanelFader[f]]++;
    int bad = 0;
    for (int id = 0; id < NUM_FV; id++) bad += seen[id] != 1;
    CHECK(bad == 0, "panel: %d values not on exactly one control", bad);

    // CC -> the storage it must move
    struct Want { int cc; uint8_t *(*at)(Launchkey &); const char *name; };
    static const Want want[] = {
        {71, [](Launchkey &k) { return &k.knob[PAGE_SOUND][K_LFORATE]; }, "fader 1 LFO RATE"},
        {72, [](Launchkey &k) { return &k.knob[PAGE_SOUND][K_LFOAMT]; }, "fader 2 LFO AMOUNT"},
        {73, [](Launchkey &k) { return &k.knob[PAGE_SOUND][K_CUTOFF]; }, "fader 3 CUTOFF"},
        {74, [](Launchkey &k) { return &k.knob[PAGE_SOUND][K_RESO]; }, "fader 4 RESONANCE"},
        {75, [](Launchkey &k) { return &k.knob[PAGE_SOUND][K_TIMBRE]; }, "fader 5 TIMBRE"},
        {76, [](Launchkey &k) { return &k.knob[PAGE_SOUND][K_COLOR]; }, "fader 6 COLOR"},
        {77, [](Launchkey &k) { return &k.knob[PAGE_SOUND][K_SPICE]; }, "fader 7 SPICE"},
        {78, [](Launchkey &k) { return &k.knob[PAGE_SOUND][K_ENVAMT]; }, "fader 8 ENV AMT"},
        {79, [](Launchkey &k) { return &k.fader[F_MASTER]; }, "fader 9 volume"},
        {21, [](Launchkey &k) { return &k.fader[F_AA]; }, "knob 1 amp A"},
        {22, [](Launchkey &k) { return &k.fader[F_AD]; }, "knob 2 amp D"},
        {23, [](Launchkey &k) { return &k.fader[F_AS]; }, "knob 3 amp S"},
        {24, [](Launchkey &k) { return &k.fader[F_AR]; }, "knob 4 amp R"},
        {25, [](Launchkey &k) { return &k.fader[F_MA]; }, "knob 5 mod A"},
        {26, [](Launchkey &k) { return &k.fader[F_MD]; }, "knob 6 mod D"},
        {27, [](Launchkey &k) { return &k.fader[F_MS]; }, "knob 7 mod S"},
        {28, [](Launchkey &k) { return &k.fader[F_MR]; }, "knob 8 mod R"},
    };
    for (const Want &w : want) {
        Launchkey k;
        k.init();
        Launchkey ref = k;
        // power-on: the SOUND knobs and the faders jump, so the first message lands
        cc(k, 1, w.cc, 37);
        uint8_t *p = w.at(k);
        CHECK(*p == 37, "%s: CC %d did not set its value (%d)", w.name, w.cc, *p);
        *w.at(ref) = 37;
        bool same = true;
        for (int g = 0; g < NUM_PAGES; g++)
            for (int i = 0; i < 8; i++) same = same && k.knob[g][i] == ref.knob[g][i];
        for (int f = 0; f < NUM_FADERS; f++) same = same && k.fader[f] == ref.fader[f];
        CHECK(same, "%s: CC %d moved another value", w.name, w.cc);
    }
    for (int i = 0; i < 8; i++) {  // FX knobs, pot modes 2 and 3: their own values, picked up
        Launchkey k;
        k.init();
        cc(k, 1, 51 + i, 127); cc(k, 1, 51 + i, 0);
        CHECK(k.knob[PAGE_FX][i] == 0, "pot mode 3 knob %d: not FX value %d", i + 1, i);
        k.init();
        cc(k, 1, 41 + i, 127); cc(k, 1, 41 + i, 0);
        CHECK(k.knob[PAGE_FX][i] == 0, "pot mode 2 knob %d: not FX value %d", i + 1, i);
    }

    // LFO RATE is fader 1: it sets the rate; SOUND knob 1 (amp attack) does not
    {
        Launchkey k;
        k.init();
        const float hz0 = k.lfo_hz;
        cc(k, 1, 21, 127);
        CHECK(k.lfo_hz == hz0, "knob 1 changed the LFO rate");
        cc(k, 1, 71, 127);
        CHECK(std::fabs(k.lfo_hz - 20.0f) < 0.05f, "fader 1 did not set the LFO rate (%g)", k.lfo_hz);
    }

    // pickup per value after a preset: fader 3 at 0 picks up the preset's
    // cutoff, scaled, while knob 6 (mod decay) at 127 picks up its own value
    {
        Launchkey k;
        k.init();
        cc(k, 1, 73, 0); cc(k, 1, 26, 127);
        k.apply_preset(1);
        const int c1 = kPresets[1].knob[PAGE_SOUND][K_CUTOFF], s1 = kPresets[1].fader[F_MD];
        CHECK(k.knob[PAGE_SOUND][K_CUTOFF] == c1 && !k.picked[FV_SOUND + K_CUTOFF] && k.anchor_phys[FV_SOUND + K_CUTOFF] == 0,
              "preset: cutoff not re-anchored on fader 3");
        CHECK(s1 > 0 && !k.picked[FV_FADER + F_MD] && k.anchor_phys[FV_FADER + F_MD] == 127, "preset: mod decay not re-anchored on knob 6");
        cc(k, 1, 73, 1);
        CHECK(k.knob[PAGE_SOUND][K_CUTOFF] > c1, "fader 3 one step up: cutoff %d, not scaled up from %d", k.knob[PAGE_SOUND][K_CUTOFF], c1);
        cc(k, 1, 26, 126);
        CHECK(k.fader[F_MD] < s1 && k.knob[PAGE_SOUND][K_CUTOFF] > c1, "knob 6 one step down: mod decay %d (from %d)", k.fader[F_MD], s1);
        // the other page's knobs: the FX values re-anchor when their page comes up
        cc(k, 1, 55, 30);
        CHECK(k.page == PAGE_FX && k.anchor_phys[FV_FX + K_RAMOUNT] == 30 && !k.picked[FV_FX + K_RAMOUNT], "FX page: reverb anchored at 30");
    }

    // dice on the FX page: its values are on the faders, which re-anchor
    {
        Launchkey k;
        k.init();
        cc(k, 1, 73, 0);       // cutoff fader at 0, value 0
        cc(k, 1, 51, 64);      // FX page
        for (int t = 0; t < 77; t++) k.tick();
        cc(k, 16, 74, 127);    // dice: cutoff 50..120
        const int c = k.knob[PAGE_SOUND][K_CUTOFF];
        CHECK(!k.picked[FV_SOUND + K_CUTOFF] && k.anchor_phys[FV_SOUND + K_CUTOFF] == 0, "dice: cutoff not re-anchored on fader 3");
        cc(k, 1, 73, 1);
        CHECK(k.knob[PAGE_SOUND][K_CUTOFF] > c, "after dice fader 3 one step up jumped to %d (was %d)", k.knob[PAGE_SOUND][K_CUTOFF], c);
    }
}

int main() {
    test_fast_math();
    test_env();
    test_svf();
    test_lfo_glide_delay();
    test_delay_slew();
    test_delay_wrap();
    test_svf_modes();
    test_launchkey();
    test_knobs_never_dead();
    test_scaled_pickup_map();
    test_events();
    test_pages();
    test_panel();
    test_presets();
    test_dice();
    test_pads();
    test_saved_presets();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("all tests passed\n");
    return 0;
}
