// Host tests for the dream patch (lib/dream_voice.h, lib/dream_gen.h,
// lib/dream_ctl.h).
//   make test_dream
//
// Exact or bounded results: the sine table's error, the phase offset's
// int32 bound, the scales, the layer lists (in range, in the pool, never
// empty with a pool), the voice leading at a harmony change, no flood (notes
// per second within the proved bound), no stall (gaps within G + T_max),
// rests (DENSITY 0 and HUSH 1 give no note), determinism (same seed, same
// notes and samples, bit for bit), the keys and controls, no stuck notes
// after any key sequence, envelope and glide timing, every preset sounding
// within 10 s (-20 dBFS), bounded output under random settings.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <vector>

#include "../lib/dream_ctl.h"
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

// ---- the sine table and the phase offset
static void test_sine() {
    d_sin_init();
    double worst = 0;
    for (uint32_t k = 0; k < 2000000; k++) {
        const uint32_t ph = k * 2147483u + (k >> 3);  // spread over the circle
        const double want = std::sin(2 * kPiD * (double)ph / 4294967296.0);
        worst = std::max(worst, std::fabs(d_sin(g_dsin, ph) - want));
    }
    std::printf("sine table: max error %.2e (bound 4.7e-6 + table 3.6e-6)\n", worst);
    CHECK(worst < 1e-5, "sine table error %.2e", worst);
    // the offset bound: |I m| <= kDMaxIndex, scaled, below 2^31
    float tmax = 0;
    for (int i = 0; i <= kDSinN; i++) tmax = std::max(tmax, std::fabs(g_dsin[i]));
    const double o = (double)(kDMaxIndex * kDRadToPhase) * tmax;
    std::printf("phase offset: max %.4e < 2^31 = %.4e (table max %.7f)\n", o, 2147483648.0, tmax);
    CHECK(o < 2147483520.0, "offset %.4e may overflow an int32", o);
}

// ---- scales and lists
static DGenParams base_params() {
    DGenParams p;
    p.density = 0.5f; p.cycle_s = 12.0f; p.spread = 0.8f; p.range_oct = 1.5f; p.reg = 60;
    p.mutate = 0.3f; p.dynamics = 0.3f; p.shimmer = 0.1f;
    for (int L = 0; L < kDLayers; L++) { p.layer[L] = 0.8f; p.layer_on[L] = true; }
    p.glide = false; p.scatter = 0.0f; p.hush = 0.0f; p.run = true; p.freeze = false;
    return p;
}

static void test_scales_lists() {
    static const int sizes[NUM_DSC] = {5, 5, 7, 7, 7, 4, 2, 6};
    for (int s = 0; s < NUM_DSC; s++) {
        int c = 0;
        for (int b = 0; b < 12; b++) c += (kDScaleMask[s] >> b) & 1;
        CHECK(c == sizes[s] && (kDScaleMask[s] & 1), "scale %d has %d notes", s, c);
        for (int r = 0; r < 12; r++) {
            const uint16_t m = d_rot12(kDScaleMask[s], r);
            for (int b = 0; b < 12; b++)
                CHECK(((m >> ((b + r) % 12)) & 1) == ((kDScaleMask[s] >> b) & 1), "rotation %d of scale %d", r, s);
        }
    }
    static DGen g;
    for (int s = 0; s < NUM_DSC; s++)
        for (int reg = 36; reg <= 84; reg += 6)
            for (float range : {0.5f, 1.0f, 2.0f, 3.0f}) {
                DGenParams p = base_params();
                p.reg = reg;
                p.range_oct = range;
                g.init(7, d_rot12(kDScaleMask[s], reg % 12));
                g.build_lists(p);
                for (int L = 0; L < kDLayers; L++) {
                    CHECK(g.nlist[L] >= 1 && g.nlist[L] <= kDMaxList, "list size %d", g.nlist[L]);
                    for (int j = 0; j < g.nlist[L]; j++) {
                        const int x = g.list[L][j];
                        CHECK(x >= kDLowNote && x <= kDHighNote && ((g.mask >> (x % 12)) & 1), "note %d out of range or pool", x);
                        if (j) CHECK(g.list[L][j] > g.list[L][j - 1], "list not ascending");
                    }
                }
            }
    // voice leading: after a harmony change each loop sits on the new list's
    // note nearest its old one
    DGenParams p = base_params();
    g.init(99, d_rot12(kDScaleMask[DSC_LYDIAN], 2));
    g.build_lists(p);
    for (int t = 0; t < 200000; t++) g.tick(p);  // let the loops wander
    uint8_t old[kDLoops];
    for (int i = 0; i < kDLoops; i++) old[i] = g.loop[i].cur;
    g.set_mask((1 << 0) | (1 << 4) | (1 << 7));  // C E G
    g.build_lists(p);
    int moved = 0;
    for (int i = 0; i < kDLoops; i++) {
        const int L = i >> 1;
        int best = 1000;
        for (int j = 0; j < g.nlist[L]; j++) best = std::min(best, std::abs((int)g.list[L][j] - (int)old[i]));
        CHECK(std::abs((int)g.loop[i].cur - (int)old[i]) == best, "loop %d jumped from %d to %d", i, old[i], g.loop[i].cur);
        moved += std::abs((int)g.loop[i].cur - (int)old[i]);
    }
    std::printf("voice leading: 8 loops moved %d semitones in all to C E G\n", moved);
}

// ---- the generator over long runs
struct RunStats { long notes, strikes; double max_gap_s, max_per_s, gap_bound_s; };
static RunStats run_gen(const DGenParams &p, uint32_t seed, double seconds) {
    static DGen g;
    g.init(seed, d_rot12(kDScaleMask[DSC_DORIAN], 2));
    const long ticks = (long)(seconds * kControlRate);
    RunStats r = {0, 0, 0, 0, 0};
    long last = 0;
    std::vector<long> window;  // note ticks within the last second
    size_t head = 0;
    for (long t = 1; t <= ticks; t++) {
        g.tick(p);
        for (int e = 0; e < g.nout; e++) {
            r.notes++;
            window.push_back(t);
        }
        if (g.nout) {
            const double gap = (double)(t - last) / kControlRate;
            if (last > 0 || t > (long)(2 * kControlRate * p.cycle_s * 3)) r.max_gap_s = std::max(r.max_gap_s, gap);
            last = t;
        }
        while (head < window.size() && window[head] <= t - (long)kControlRate) head++;
        r.max_per_s = std::max(r.max_per_s, (double)(window.size() - head));
    }
    r.strikes = (long)g.strikes;
    const double tmax = p.cycle_s * kDLayerMul[DLAYER_DEEP] * (1.0 + p.spread) * 1.03;
    r.gap_bound_s = 2 * tmax + 1.0 / kControlRate;
    return r;
}

static void test_generator() {
    const float dens[] = {0.02f, 0.25f, 1.0f};
    const float cycles[] = {kDMinCycle, 12.0f, kDMaxCycle};
    long total = 0;
    for (float d : dens)
        for (float c : cycles)
            for (float sc : {0.0f, 1.0f}) {
                DGenParams p = base_params();
                p.density = d; p.cycle_s = c; p.scatter = sc; p.shimmer = 1.0f; p.mutate = 1.0f;
                p.spread = sc > 0 ? 0.0f : kDMaxSpread;
                const double secs = 1800.0;
                const RunStats r = run_gen(p, 1234u + (uint32_t)(d * 100) + (uint32_t)c, secs);
                total += r.notes;
                // no flood: at most one strike + one shimmer per loop in any second
                // (T_i >= 1.55 s > 1 s), so <= 16 events
                CHECK(r.max_per_s <= 2 * kDLoops, "density %.2f cycle %.0f scatter %.0f: %g notes in one second", d, c, sc, r.max_per_s);
                // no stall: gaps within G + T_max
                CHECK(r.notes > 0 && r.max_gap_s <= r.gap_bound_s, "density %.2f cycle %.0f scatter %.0f: gap %.1f s > %.1f s",
                      d, c, sc, r.max_gap_s, r.gap_bound_s);
                if (c == 12.0f && sc == 0.0f)
                    std::printf("generator: density %.2f cycle %.0f s: %.2f notes/min, max %g in one second, longest gap %.1f s (bound %.1f)\n",
                                d, c, 60.0 * r.notes / secs, r.max_per_s, r.max_gap_s, r.gap_bound_s);
            }
    // strike rate follows DENSITY: expected strikes = density * sum of arrivals
    {
        DGenParams p = base_params();
        p.shimmer = 0.0f;
        p.density = 0.5f;
        const RunStats r = run_gen(p, 77u, 7200.0);
        double arrivals = 0;
        static DGen g;
        g.init(77u, 1);
        for (int i = 0; i < kDLoops; i++) arrivals += 7200.0 / g.period(i, p);
        const double ratio = (double)r.strikes / arrivals;
        std::printf("density 0.5: %ld strikes / %.0f arrivals = %.3f\n", r.strikes, arrivals, ratio);
        CHECK(std::fabs(ratio - 0.5) < 0.06, "strike ratio %.3f at density 0.5", ratio);
    }
    // rests: DENSITY 0, HUSH 1, every layer off, paused: no note at all
    {
        DGenParams p = base_params();
        p.density = 0.0f;
        CHECK(run_gen(p, 5u, 600.0).notes == 0, "density 0 played");
        p = base_params(); p.hush = 1.0f;
        CHECK(run_gen(p, 5u, 600.0).notes == 0, "hush 1 played");
        p = base_params(); for (int L = 0; L < kDLayers; L++) p.layer_on[L] = false;
        CHECK(run_gen(p, 5u, 600.0).notes == 0, "all layers off played");
        p = base_params(); p.run = false;
        CHECK(run_gen(p, 5u, 600.0).notes == 0, "paused played");
    }
    // determinism: same seed, same events; another seed, other events
    {
        DGenParams p = base_params();
        static DGen a, b, c;
        a.init(42, 0x0AB5); b.init(42, 0x0AB5); c.init(43, 0x0AB5);
        bool same = true, differs = false;
        for (long t = 0; t < (long)(600 * kControlRate); t++) {
            a.tick(p); b.tick(p); c.tick(p);
            if (a.nout != b.nout) same = false;
            for (int e = 0; e < a.nout && e < b.nout; e++)
                if (std::memcmp(&a.out[e], &b.out[e], sizeof(DNoteEv)) != 0) same = false;
            if (a.nout != c.nout || (a.nout && a.out[0].note != c.out[0].note)) differs = true;
        }
        CHECK(same, "same seed gave different notes");
        CHECK(differs, "another seed gave the same notes");
    }
    std::printf("generator: %ld notes over the long runs\n", total);
}

// ---- the controller
static DreamCtl dc;
static void kon(int n, int v = 100) { dc.midi(0x90, (uint8_t)n, (uint8_t)v); dc.tick(); }
static void koff(int n) { dc.midi(0x80, (uint8_t)n, 0); dc.tick(); }
static void cc1(int n, int v) { dc.midi(0xB0, (uint8_t)n, (uint8_t)v); dc.tick(); }
static void cc16(int n) { dc.midi(0xBF, (uint8_t)n, 127); dc.midi(0xBF, (uint8_t)n, 0); dc.tick(); }
static void pad(int n, int v = 100) { dc.midi(0x99, (uint8_t)n, (uint8_t)v); dc.midi(0x89, (uint8_t)n, 0); dc.tick(); }
static int key_slots(int n) {
    int c = 0;
    for (int i = 0; i < kDVoices; i++) c += dc.s_gate[i] && dc.s_key[i] == n;
    return c;
}

static void test_keys() {
    dc.init();
    CHECK(dc.harmony_is_scale && dc.root == 2 && dc.scale == DSC_LYDIAN, "power-on harmony");
    CHECK(dc.gen.mask == d_rot12(kDScaleMask[DSC_LYDIAN], 2), "power-on mask");
    // one key: the scale on its root; latched after release
    kon(57); koff(57);
    CHECK(dc.harmony_is_scale && dc.root == 9 && dc.gen.mask == d_rot12(kDScaleMask[DSC_LYDIAN], 9), "one key: A lydian");
    // a chord: exactly its pitch classes, latched
    kon(48); kon(52); kon(55); koff(48); koff(52); koff(55);
    CHECK(!dc.harmony_is_scale && dc.gen.mask == ((1 << 0) | (1 << 4) | (1 << 7)), "chord C E G: mask %03x", dc.gen.mask);
    // a new gesture replaces it; one pitch class in two octaves is one root
    kon(50); kon(62); koff(50); koff(62);
    CHECK(dc.harmony_is_scale && dc.root == 2, "D in two octaves: D scale");
    // Track > changes the scale of a root harmony
    cc16(103);
    CHECK(dc.scale == DSC_DORIAN && dc.gen.mask == d_rot12(kDScaleMask[DSC_DORIAN], 2), "track >: D dorian");
    cc16(102); cc16(102); cc16(102);  // down to the first and no further
    CHECK(dc.scale == DSC_PENTA_MAJ, "track < stops at the first scale");
    // SET + PLAY (power-on): a key also sounds, and stops when released
    kon(64);
    CHECK(key_slots(64) == 1, "SET + PLAY: the key sounds");
    koff(64);
    CHECK(key_slots(64) == 0, "the key's voice released");
    // SET: silent; PLAY: sounds and leaves the harmony
    const int sh0 = dc.drift_shape;
    cc1(13, 127);  // KEYS (button 3 since 2026-12-18) -> PLAY
    CHECK(dc.keys_mode == DKEYS_PLAY && dc.drift_shape == sh0, "KEYS (button 3) steps to PLAY");
    const uint16_t m0 = dc.gen.mask;
    kon(61);
    CHECK(key_slots(61) == 1 && dc.gen.mask == m0, "PLAY: sounds, harmony unchanged");
    koff(61);
    cc1(13, 0);  // -> SET
    CHECK(dc.keys_mode == DKEYS_SET, "KEYS steps to SET");
    kon(66);
    CHECK(key_slots(66) == 0 && dc.root == 6, "SET: silent, sets the harmony");
    koff(66);
    cc1(13, 127);  // -> SET + PLAY
    // HOLD keeps played keys; off releases them
    cc16(115);
    kon(70); koff(70);
    CHECK(key_slots(70) == 1, "HOLD keeps the key");
    cc16(115);
    CHECK(key_slots(70) == 0, "HOLD off releases it");
    // the pedal
    cc1(64, 127); kon(72); koff(72);
    CHECK(key_slots(72) == 1, "pedal keeps the key");
    cc1(64, 0);
    CHECK(key_slots(72) == 0, "pedal up releases it");
    // ch 14 (the PATCH pad mode's bottom row: patches 9-16) changes nothing here
    const int pr = dc.preset;
    const uint16_t m1 = dc.gen.mask;
    dc.midi(0x9D, 60, 100); dc.midi(0x9D, 64, 100); dc.tick();
    CHECK(dc.preset == pr && dc.gen.mask == m1 && key_slots(60) == 0, "ch 14 acted");
    // presets from the top pads; Undo; next preset on button 9
    pad(41);  // top row second pad
    CHECK(dc.preset == 1, "top pad 2 is preset 2 (got %d)", dc.preset + 1);
    cc1(19, 127);
    CHECK(dc.preset == 2, "button 9 steps on");
    cc16(77);
    CHECK(dc.preset == 0, "Undo: preset 1");
}

static void test_controls() {
    dc.init();
    // pot modes 1, 2, 3 are the SOUND, GEN and FX pages
    cc1(25, 100);  // SOUND knob 5: TIMBRE (since 2026-12-18)
    CHECK(dc.page == DPAGE_SOUND && dc.knob[DPAGE_SOUND][DK_TIMBRE] == 100, "SOUND knob 5 (TIMBRE) jumps at power-on");
    cc1(41 + DG_DENSITY, 30);
    CHECK(dc.page == DPAGE_GEN, "pot mode 2 is GEN");
    cc1(51 + DX_GLIDE, 30);
    CHECK(dc.page == DPAGE_FX, "pot mode 3 is FX");
    // pickup on the GEN page: the stored value moves from where the knob is
    dc.apply_preset(0);
    const uint8_t stored = dc.knob[DPAGE_GEN][DG_CYCLE];
    cc1(41 + DG_CYCLE, 40);
    cc1(41 + DG_CYCLE, 41);
    CHECK(dc.knob[DPAGE_GEN][DG_CYCLE] != 41 || stored == 41, "GEN knob jumped instead of picking up");
    // buttons: DRIFT shape (1, under the DRIFT RATE fader), GLIDE, DELAY, the layers under their faders
    const bool g0 = dc.glide, d0 = dc.delay_on;
    const int s0 = dc.drift_shape, k0 = dc.keys_mode;
    cc1(11, 127); cc1(12, 127); cc1(14, 127);
    CHECK(dc.glide != g0 && dc.drift_shape == (s0 + 1) % NUM_DRIFT && dc.delay_on != d0 && dc.keys_mode == k0, "buttons 1, 2, 4");
    for (int L = 0; L < kDLayers; L++) {
        const bool on = dc.layer_on[L];
        cc1(15 + L, 127);
        CHECK(dc.layer_on[L] != on && dc.gp.layer_on[L] == dc.layer_on[L], "button %d: layer %s", 5 + L, kDLayerNames[L]);
    }
    // faders 5-8: the layers' levels
    cc1(75, 10);
    CHECK(std::fabs(dc.gp.layer[DLAYER_DEEP] - 10 / 127.0f) < 1e-6f || !dc.picked[DV_FADER + DF_DEEP], "fader 5 is DEEP");
    // transport: Stop pauses, Quantise freezes, Capture rolls
    cc16(116);
    CHECK(dc.paused && !dc.gp.run, "Stop pauses");
    cc16(116);
    CHECK(!dc.paused, "Stop again runs");
    cc16(75);
    CHECK(dc.freeze_latch && dc.gp.freeze, "Quantise freezes");
    cc16(75);
    const uint32_t r0 = dc.gen.r_seed.x;
    cc16(74);
    CHECK(dc.dice_count == 1 && dc.gen.r_seed.x != r0, "Capture rolls the loops");
    // the performance pads (bottom row): pressure sets the amount
    dc.midi(0x99, 36, 90); dc.tick();
    CHECK(dc.perf[DPERF_FREEZE] > 0.0f && dc.gp.freeze, "bottom pad 1 freezes");
    dc.midi(0x89, 36, 0); dc.tick();
    CHECK(dc.perf[DPERF_FREEZE] == 0.0f && !dc.gp.freeze, "released");
}

// No stuck notes: random keys, harmony changes, modes, HOLD, pedal, presets,
// pads; then everything up and the generator paused: within the longest hold
// every slot is released, and within the longest release every voice is idle.
static void test_no_stuck() {
    static DreamEngine e;
    dc.init();
    e.init();
    uint32_t r = 2024;
    auto rnd = [&](int n) { r = r * 1664525u + 1013904223u; return (int)((r >> 8) % (uint32_t)n); };
    float bl[kBlock], br[kBlock];
    for (int step = 0; step < 40000; step++) {
        const int a = rnd(100);
        if (a < 40) dc.midi(0x90, (uint8_t)(36 + rnd(48)), (uint8_t)(1 + rnd(127)));
        else if (a < 75) dc.midi(0x80, (uint8_t)(36 + rnd(48)), 0);
        else if (a < 78) dc.midi(0xBF, 115, 127);                 // HOLD
        else if (a < 81) dc.midi(0xB0, 64, (uint8_t)(rnd(2) * 127));  // pedal
        else if (a < 84) dc.midi(0xB0, 13, 127);                  // KEYS
        else if (a < 86) dc.midi(0x99, (uint8_t)(40 + rnd(4)), 100);  // a preset
        else if (a < 90) dc.midi(0x99, (uint8_t)(36 + rnd(4)), (uint8_t)rnd(128));  // perf pads
        else if (a < 93) dc.midi(0x89, (uint8_t)(36 + rnd(4)), 0);
        else if (a < 95) dc.midi(0xBF, 103, 127);                 // a scale
        if (rnd(4) == 0) { dc.tick(); e.render(dbus(), bl, br); }
    }
    // everything up
    for (int n = 0; n < 128; n++) { dc.midi(0x80, (uint8_t)n, 0); dc.tick(); }  // the ring holds 64
    if (dc.hold) cc16(115);
    cc1(64, 0);
    for (int n = 36; n < 52; n++) { dc.midi(0x89, (uint8_t)n, 0); dc.tick(); }
    if (dc.freeze_latch) cc16(75);
    if (!dc.paused) cc16(116);
    for (long t = 0; t < (long)(8.5f * kControlRate); t++) { dc.tick(); e.render(dbus(), bl, br); }
    int gated = 0;
    for (int i = 0; i < kDVoices; i++) gated += dc.s_gate[i];
    CHECK(gated == 0, "%d slots still gated 8.5 s after everything was released", gated);
    // the longest release (15 s) to below 1e-5: about 2.5 x 15 s
    for (long t = 0; t < (long)(40.0f * kControlRate); t++) { dc.tick(); e.render(dbus(), bl, br); }
    int busy = 0;
    for (int i = 0; i < kDVoices; i++) busy += e.v[i].stage != DVoice::IDLE;
    CHECK(busy == 0, "%d voices still sounding after the releases", busy);
    std::printf("no stuck notes: 40000 random events, all released (%u struck notes dropped for lack of a voice)\n", dc.dropped);
}

// ---- the engine: envelope and glide timing, retrigger from the level
static void test_engine() {
    static DreamEngine e;
    e.init();
    DreamBus &B = dbus();
    std::memset(&B, 0, sizeof(B));
    B.P.a_c = one_pole_coef(0.5f, kControlRate, kLog2_6);
    B.P.d_c = one_pole_coef(1.0f, kControlRate, kLog2_100);
    B.P.r_c = one_pole_coef(1.0f, kControlRate, kLog2_100);
    B.P.s = 0.5f;
    B.P.index = 1.0f; B.P.ratio = 1.0f; B.P.d2 = 0.0f; B.P.detune_ct = 5.0f;
    B.P.drift = 0.0f; B.P.drift_hz = 0.1f; B.P.cut_oct = 10.0f; B.P.q = 0.7f; B.P.level = 1.0f;
    B.P.glide_c = one_pole_coef(1.0f, kControlRate, kLog2_100);  // 1 s
    for (int i = 0; i < kDVoices; i++) { B.note[i] = 60; B.from[i] = 60; B.pan[i] = 0; B.vel[i] = 1; }
    B.note[0] = 72; B.from[0] = 60; B.gate[0] = true; B.trig[0] = 1;
    float bl[kBlock], br[kBlock];
    long attack_blocks = -1, glide_blocks = -1;
    for (long b = 0; b < (long)(2 * kControlRate); b++) {
        e.render(B, bl, br);
        if (attack_blocks < 0 && e.v[0].stage != DVoice::ATTACK) attack_blocks = b + 1;
        if (glide_blocks < 0 && std::fabs(e.v[0].pitch - 72.0f) <= 0.12f) glide_blocks = b + 1;
    }
    const double ta = attack_blocks / kControlRate, tg = glide_blocks / kControlRate;
    std::printf("engine: attack 0.5 s took %.4f s; glide 60 -> 72 in 1 s reached 99 %% in %.4f s\n", ta, tg);
    CHECK(std::fabs(ta - 0.5) < 0.01, "attack %.4f s", ta);
    CHECK(std::fabs(tg - 1.0) < 0.01, "glide %.4f s", tg);
    // a retrigger starts the attack from the current level (no drop)
    const float before = e.v[0].env;
    B.trig[0] = 2;
    e.render(B, bl, br);
    CHECK(e.v[0].stage == DVoice::ATTACK && e.v[0].env >= before, "retrigger dropped the level %.3f -> %.3f", before, e.v[0].env);
    // release: 99 % in 1 s
    B.gate[0] = false;
    const float lv = e.v[0].env;
    long rel = -1;
    for (long b = 0; b < (long)(2 * kControlRate); b++) {
        e.render(B, bl, br);
        if (rel < 0 && e.v[0].env <= 0.01f * lv) rel = b + 1;
    }
    std::printf("engine: release 1 s fell 99 %% in %.4f s\n", rel / kControlRate);
    CHECK(std::fabs(rel / kControlRate - 1.0) < 0.01, "release %.4f s", rel / kControlRate);
    // pitch: a held note's carrier at its frequency (count zero crossings, mono, no FM)
    std::memset(&B, 0, sizeof(B));
    e.init();
    B.P = (DreamParams){};
    B.P.a_c = 1.0f; B.P.d_c = 1.0f; B.P.r_c = 1.0f; B.P.s = 1.0f; B.P.ratio = 1.0f; B.P.cut_oct = 10.2f;
    B.P.q = 0.5f; B.P.level = 1.0f; B.P.glide_c = 1.0f; B.P.drift_hz = 0.1f;
    B.note[0] = 69; B.from[0] = 69; B.gate[0] = true; B.trig[0] = 1; B.vel[0] = 1;
    std::vector<float> x;
    for (long b = 0; b < (long)(2 * kControlRate); b++) {
        e.render(B, bl, br);
        for (int i = 0; i < kBlock; i++) x.push_back(bl[i]);
    }
    int ups = 0;
    long first = -1, lastc = -1;
    for (size_t i = 4800 + 1; i < x.size(); i++)
        if (x[i - 1] < 0 && x[i] >= 0) { if (first < 0) first = (long)i; lastc = (long)i; ups++; }
    const double f = (ups - 1) * 48000.0 / (double)(lastc - first);
    std::printf("engine: A4 measured %.3f Hz\n", f);
    CHECK(std::fabs(f - 440.0) < 0.1, "A4 at %.3f Hz", f);
}

// ---- presets and bounds
static void render_ctl(double seconds, std::vector<float> &L, std::vector<float> &R) {
    static DreamEngine e;
    e.init();
    float bl[kBlock], br[kBlock];
    for (long b = 0; b < (long)(seconds * kControlRate); b++) {
        dc.tick();
        e.render(dbus(), bl, br);
        for (int i = 0; i < kBlock; i++) { L.push_back(bl[i]); R.push_back(br[i]); }
    }
}

// The panel (2026-12-18, the common ground: the played controls on the
// faders, the envelope on SOUND knobs 1-4): every value has exactly one
// control, each CC moves the value the layout names, and pickup follows the
// value (its own control's position), not the control that held it before.
static void test_panel() {
    {
        int seen[NUM_DV] = {0};
        for (int g = 0; g < NUM_DPAGES; g++)
            for (int k = 0; k < 8; k++) seen[kDPanelKnob[g][k]]++;
        for (int f = 0; f < NUM_DF; f++) seen[kDPanelFader[f]]++;
        int bad = 0;
        for (int id = 0; id < NUM_DV; id++) bad += seen[id] != 1;
        CHECK(bad == 0, "the panel: %d values without exactly one control", bad);
    }
    // each control at power-on (it jumps) to a distinct value: the value the layout names
    struct C { uint8_t cc; uint8_t *v; const char *name; };
    dc.init();
    const C cs[] = {
        {21, &dc.fader[DF_A], "SOUND knob 1 ATTACK"},       {22, &dc.fader[DF_D], "SOUND knob 2 DECAY"},
        {23, &dc.fader[DF_S], "SOUND knob 3 SUSTAIN"},      {24, &dc.fader[DF_R], "SOUND knob 4 RELEASE"},
        {25, &dc.knob[DPAGE_SOUND][DK_TIMBRE], "SOUND knob 5 TIMBRE"},
        {26, &dc.knob[DPAGE_SOUND][DK_COLOR], "SOUND knob 6 COLOR"},
        {27, &dc.knob[DPAGE_SOUND][DK_DETUNE], "SOUND knob 7 DETUNE"},
        {28, &dc.knob[DPAGE_SOUND][DK_WIDTH], "SOUND knob 8 WIDTH"},
        {71, &dc.knob[DPAGE_SOUND][DK_DRIFTHZ], "fader 1 DRIFT RATE"},
        {72, &dc.knob[DPAGE_SOUND][DK_DRIFT], "fader 2 DRIFT"},
        {73, &dc.knob[DPAGE_SOUND][DK_CUT], "fader 3 CUTOFF"},
        {74, &dc.knob[DPAGE_SOUND][DK_RES], "fader 4 RESONANCE"},
        {75, &dc.fader[DF_DEEP], "fader 5 DEEP"},            {76, &dc.fader[DF_MID], "fader 6 MID"},
        {77, &dc.fader[DF_HIGH], "fader 7 HIGH"},            {78, &dc.fader[DF_AIR], "fader 8 AIR"},
        {79, &dc.fader[DF_VOL], "fader 9 volume"}};
    int i = 0;
    for (const C &c : cs) {
        const uint8_t v = (uint8_t)(3 + 7 * i++);
        cc1(c.cc, v);
        CHECK(*c.v == v, "%s: CC %d to %d left it at %d", c.name, c.cc, v, *c.v);
    }
    // pickup by value: fader 3 (CUTOFF) left at 10, SOUND knob 7 (DETUNE,
    // where the cutoff was before) at 120; after a preset the cutoff, moved
    // one step from 10, stays within a step of the preset's value, and the
    // knob moves DETUNE from where it is (no jump of the cutoff either way)
    dc.init();
    cc1(73, 10); cc1(27, 120);
    dc.apply_preset(1);
    const uint8_t cut0 = dc.knob[DPAGE_SOUND][DK_CUT], det0 = dc.knob[DPAGE_SOUND][DK_DETUNE];
    cc1(73, 11);
    CHECK(std::abs((int)dc.knob[DPAGE_SOUND][DK_CUT] - (int)cut0) <= 2,
          "pickup: the cutoff jumped from %d to %d (its fader moved one step)", cut0, dc.knob[DPAGE_SOUND][DK_CUT]);
    cc1(27, 119);
    CHECK(std::abs((int)dc.knob[DPAGE_SOUND][DK_DETUNE] - (int)det0) <= 2 && dc.knob[DPAGE_SOUND][DK_CUT] != 119,
          "pickup: DETUNE jumped from %d to %d (its knob moved one step)", det0, dc.knob[DPAGE_SOUND][DK_DETUNE]);
    // a page change re-anchors the page's knob values, not the faders'
    cc1(41, 64); cc1(21, 64);
    const uint8_t dhz0 = dc.knob[DPAGE_SOUND][DK_DRIFTHZ];
    cc1(21, 65);
    CHECK(dc.knob[DPAGE_SOUND][DK_DRIFTHZ] == dhz0, "SOUND knob 1 moved the DRIFT RATE");
    // a value on a knob re-anchors at a preset and a page change: knob 1
    // left at 100 on the GEN page, preset 2 (attack 20), back on SOUND one
    // step down: the attack moves from 20 (scaled: 20 x 99/100), it does not
    // jump to 99
    dc.init();
    cc1(41, 100);
    dc.apply_preset(1);
    cc1(21, 99);
    CHECK(std::abs((int)dc.fader[DF_A] - 20) <= 1, "pickup: ATTACK jumped from 20 to %d (its knob moved one step)", dc.fader[DF_A]);
}

// Saved presets (lib/preset_store.h): the gesture over MIDI, the round trip
// of random panels, and coverage: preset i's records saved in slot j make a
// pad on j play what preset i plays from its start, bus for bus over 2 s
// (the generator restarts from the saved seed and harmony; a field load()
// sets but the records miss would show).
static void lock(int v) { dc.midi(0xBF, 52, (uint8_t)v); }
static void select_(int v) { dc.midi(0xBF, 51, (uint8_t)v); }
static int top_pad_note(int k) { return k < 4 ? 40 + k : 44 + k; }
static void top_pad(int k) { pad(top_pad_note(k)); }
static uint64_t fnv(uint64_t h, const void *p, size_t n) {
    for (size_t i = 0; i < n; i++) h = (h ^ ((const uint8_t *)p)[i]) * 1099511628211ull;
    return h;
}
static uint64_t dream_run(int ticks) {  // the buses, tick by tick
    uint64_t h = 1469598103934665603ull;
    for (int t = 0; t < ticks; t++) {
        dc.tick();
        h = fnv(h, &dbus(), sizeof(DreamBus));
        h = fnv(h, &bus(), sizeof(Bus));
    }
    return h;
}
static std::vector<uint8_t> dream_panel() {  // the records, then the published parameters
    uint8_t buf[kPsSlotBytes];
    const PsReader r = pstest::records(dc, buf, sizeof buf);
    std::vector<uint8_t> v(r.rec, r.rec + r.used);
    dc.publish();
    const uint8_t *p = (const uint8_t *)&dbus().P;
    v.insert(v.end(), p, p + sizeof(DreamParams));
    p = (const uint8_t *)&bus();
    v.insert(v.end(), p, p + sizeof(Bus));
    return v;
}
static void test_saved_presets() {
    pstest::ready();
    dc.init();
    const uint32_t nrec = pstest::record_bytes(dc);
    CHECK(nrec <= kPsSlotBytes - 2, "dream records %u bytes, slot %u", nrec, kPsSlotBytes - 2);
    const int T = 6000;  // 2 s: the first note comes after about 0.4 s
    uint64_t want[kNumDPresets];
    for (int i = 0; i < kNumDPresets; i++) {
        pstest::ready();
        dc.init();
        dc.apply_preset(i);
        want[i] = dream_run(T);
    }
    int bad = 0, silent = 0;
    for (int i = 0; i < kNumDPresets; i++)
        for (int j = 0; j < kNumDPresets; j++) {
            pstest::ready();
            dc.init();
            dc.apply_preset(i);
            ps_save(dc, j);
            dc.init();
            dc.apply_preset(j);
            if (dream_run(T) != want[i]) bad++;
            bool any = false;
            for (int v = 0; v < kDVoices; v++) any = any || dc.s_trig[v] != 0;
            if (!any) silent++;
        }
    CHECK(bad == 0, "%d of 64 pairs: preset i's records in slot j do not play preset i", bad);
    CHECK(silent == 0, "%d of 64 runs struck no note: the coverage saw no notes", silent);
    // random panels: save with the gesture, play another preset, recall
    pstest::ready();
    dc.init();
    uint32_t seed = 77;
    auto rnd = [&seed]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; };
    static const uint8_t cc16s[] = {102, 103, 74, 77};
    bad = 0;
    int chords = 0, diced = 0;
    for (int it = 0; it < 300; it++) {
        for (int m = 0; m < 12; m++) {
            const uint32_t x = rnd() % 7, v = rnd() % 128;
            if (x == 0) dc.midi(0xB0, (uint8_t)(21 + rnd() % 8), (uint8_t)v);        // SOUND
            else if (x == 1) dc.midi(0xB0, (uint8_t)(41 + rnd() % 8), (uint8_t)v);   // GEN
            else if (x == 2) dc.midi(0xB0, (uint8_t)(51 + rnd() % 8), (uint8_t)v);   // FX
            else if (x == 3) dc.midi(0xB0, (uint8_t)(71 + rnd() % 8), (uint8_t)v);   // faders 1-8
            else if (x == 4) dc.midi(0xB0, (uint8_t)(11 + rnd() % 8), 127);          // buttons 1-8
            else if (x == 5) dc.midi(0xBF, cc16s[rnd() % 4], 127);
            else {  // a key gesture: one key (a scale) or a chord
                const int n = 1 + (int)(rnd() % 3), base = 48 + (int)(rnd() % 12);
                for (int k = 0; k < n; k++) dc.midi(0x90, (uint8_t)(base + 4 * k), 90);
                dc.tick();
                for (int k = 0; k < n; k++) dc.midi(0x80, (uint8_t)(base + 4 * k), 0);
            }
            dc.tick();
        }
        if (!dc.harmony_is_scale) chords++;
        if (dc.dice_count) diced++;
        const int k = (int)(rnd() % 8), j = (int)((k + 1 + rnd() % 7) % 8);
        const std::vector<uint8_t> w = dream_panel();
        const uint16_t mask = dc.harmony_mask();
        const uint32_t lseed = dc.loop_seed();
        const uint32_t w0 = pstore().want;
        lock(127); top_pad(k); lock(0); dc.tick();
        if (dream_panel() != w || dc.preset != k || pstore().want != w0 + 1 || !ps_saved(k)) bad++;
        top_pad(j);
        top_pad(k);
        if (dream_panel() != w || dc.gen.mask != mask || dc.loop_seed() != lseed || dc.preset != k) bad++;
    }
    CHECK(bad == 0, "random panels: %d of 300 saves or recalls differ", bad);
    CHECK(chords > 30 && diced > 30, "random panels: only %d chords, %d diced", chords, diced);
    // a released Lock, and one held over 3 s, recall instead
    const uint32_t w0 = pstore().want;
    lock(127); lock(0); top_pad(2);
    CHECK(pstore().want == w0 && dc.preset == 2, "a released Lock saved");
    lock(127);
    for (uint32_t t = 0; t <= kPsArmTicks + 1; t++) dc.tick();
    top_pad(3);
    CHECK(pstore().want == w0 && dc.preset == 3, "Lock armed after 3 s");
    // Select + pad: the built-in back, and heard at once
    std::vector<uint8_t> builtin;
    {
        pstest::absent();
        dc.init();
        dc.apply_preset(4);
        builtin = dream_panel();
        pstest::ready();
        dc.init();
    }
    cc1(73, 5);                           // fader 3 (cutoff) jumps at power-on
    lock(127); top_pad(4); lock(0); dc.tick();
    CHECK(ps_saved(4), "slot 5 not saved");
    top_pad(0);
    select_(127); top_pad(4); select_(0); dc.tick();
    CHECK(!ps_saved(4) && dream_panel() == builtin && dc.preset == 4, "Select + pad: not the built-in");
    // power-on and Undo recall a saved preset 1
    cc1(73, 9);
    kon(50); kon(53); koff(50); koff(53);  // a chord, saved with it
    lock(127); top_pad(0); lock(0); dc.tick();
    const std::vector<uint8_t> w = dream_panel();
    dc.init();
    CHECK(dream_panel() == w && !dc.harmony_is_scale, "power-on is not the saved preset 1");
    top_pad(5);
    cc16(77);
    CHECK(dream_panel() == w, "Undo is not the saved preset 1");
    // no store: the gesture does nothing
    pstest::absent();
    dc.init();
    const std::vector<uint8_t> w2 = dream_panel();
    lock(127); top_pad(6); lock(0); dc.tick();
    CHECK(dream_panel() == w2 && dc.preset == 0 && !ps_saved(6), "without a store the gesture acted");
    pstest::absent();
    std::printf("saved presets: records %u bytes; 64 preset pairs played alike for 2 s; 300 random panels (%d chords, %d diced) kept\n",
                nrec, chords, diced);
}

static void test_presets() {
    for (int p = 0; p < kNumDPresets; p++) {
        dc.init();
        dc.apply_preset(p);
        std::vector<float> L, R;
        render_ctl(10.0, L, R);
        double s2 = 0;
        float pk = 0;
        long first = -1;
        for (size_t i = 0; i < L.size(); i++) {
            const float a = std::max(std::fabs(L[i]), std::fabs(R[i]));
            if (first < 0 && a > 0.01f) first = (long)i;
            pk = std::max(pk, a);
            s2 += 0.5 * (L[i] * L[i] + R[i] * R[i]);
        }
        std::printf("preset %d %-15s first sound %.2f s, 10 s peak %.3f (%.1f dBFS) rms %.3f\n", p + 1, kDPresets[p].name,
                    first / 48000.0, pk, 20 * std::log10(std::max(pk, 1e-9f)), std::sqrt(s2 / L.size()));
        CHECK(pk >= 0.1f, "preset %d below -20 dBFS in its first 10 s", p + 1);
        CHECK(pk <= 1.0f, "preset %d clips (%.3f)", p + 1, pk);
    }
    // determinism end to end: two renders, bit for bit
    std::vector<float> a, b, c, d;
    dc.init(); dc.apply_preset(3); render_ctl(20.0, a, b);
    dc.init(); dc.apply_preset(3); render_ctl(20.0, c, d);
    CHECK(a == c && b == d, "two renders of preset 4 differ");
}

// The low-pass's L1 gain (sum |h|) at the highest Q, worst over cutoffs:
// a bound on how far it can amplify any input's peak.
static double svf_l1() {
    double worst = 0;
    for (float oct = 0.0f; oct <= 10.2f; oct += 0.1f) {
        Svf f;
        f.init();
        f.set(20.0f * fast_exp2(oct), d_q(127));
        double s = std::fabs(f.process(1.0f, 0));
        for (int i = 0; i < 200000; i++) s += std::fabs(f.process(0.0f, 0));
        worst = std::max(worst, s);
    }
    return worst;
}

static void test_bounds() {
    const double l1 = svf_l1();
    const double bound = kDVoices * kDGain * 1.8 * 1.00001 * l1;
    uint32_t r = 7;
    auto rnd = [&](int n) { r = r * 1664525u + 1013904223u; return (int)((r >> 8) % (uint32_t)n); };
    float worst = 0;
    int nan = 0;
    for (int run = 0; run < 30; run++) {
        dc.init();
        dc.apply_preset(rnd(kNumDPresets));
        for (int pg = 0; pg < 3; pg++)
            for (int k = 0; k < 8; k++) { dc.midi(0xB0, (uint8_t)((pg == 0 ? 21 : pg == 1 ? 41 : 51) + k), (uint8_t)rnd(128)); dc.tick(); }
        for (int f = 0; f < 8; f++) { dc.midi(0xB0, (uint8_t)(71 + f), (uint8_t)rnd(128)); dc.tick(); }
        dc.midi(0xB0, 1, (uint8_t)rnd(128));
        dc.midi(0xE0, 0, (uint8_t)rnd(128));
        for (int k = 0; k < 6; k++) dc.midi(0x90, (uint8_t)(36 + rnd(48)), (uint8_t)(1 + rnd(127)));
        dc.midi(0x99, (uint8_t)(36 + rnd(4)), (uint8_t)rnd(128));
        dc.midi(0x99, (uint8_t)(44 + rnd(4)), (uint8_t)rnd(128));
        std::vector<float> L, R;
        render_ctl(12.0, L, R);
        for (size_t i = 0; i < L.size(); i++) {
            if (!std::isfinite(L[i]) || !std::isfinite(R[i])) nan++;
            else worst = std::max(worst, std::max(std::fabs(L[i]), std::fabs(R[i])));
        }
    }
    std::printf("bounds: 30 random settings, peak %.3f (bound %.1f = kDVoices x %.2f x low-pass L1 gain %.2f)\n",
                worst, bound, kDGain * 1.8, l1);
    CHECK(nan == 0, "%d non-finite samples", nan);
    CHECK(worst <= bound, "peak %.3f above the bound %.3f", worst, bound);
}

int main() {
    test_sine();
    test_scales_lists();
    test_generator();
    test_keys();
    test_controls();
    test_panel();
    test_saved_presets();
    test_no_stuck();
    test_engine();
    test_presets();
    test_bounds();
    if (failures) {
        std::printf("dream: %d FAILED\n", failures);
        return 1;
    }
    std::printf("dream: all tests passed\n");
    return 0;
}
