// Host tests for the colony groovebox (lib/colony_seq.h, lib/colony_voice.h,
// lib/colony_ctl.h).
//   make test_colony
//
// Exact results: the automaton against a cell-by-cell count under every
// rule, a blinker (period 2) and a glider (one row down and one step right
// every 4 generations, home after 64), the Euclidean anchors (k hits,
// gaps differing by at most one), the guard (never empty at a bar, never
// frozen for kCFrozenMax generations), the clock (step k at sample
// ceil(k 7200000 / b10) over 10 minutes at five tempos), the swing (odd
// steps late by SWING x one step, to the sample), the anchors always play
// (and nothing else with LIFE 0), the controls. Measured: every preset
// sounds within 2 s of Play (> -20 dBFS dry), no clicks at retriggers and
// chokes (the gain ramps, and the output's sample-to-sample jumps at
// retriggers against isolated hits), determinism, bounded output.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <vector>

#include "../lib/colony_ctl.h"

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

// ---- the automaton
static bool cell(const uint16_t *g, int r, int c) {
    r = ((r % kCTracks) + kCTracks) % kCTracks;
    c = ((c % kCSteps) + kCSteps) % kCSteps;
    return (g[r] >> c) & 1;
}
static void naive_step(const uint16_t *g, uint16_t *out, const CRule &rule) {
    for (int r = 0; r < kCTracks; r++) {
        uint16_t row = 0;
        for (int c = 0; c < kCSteps; c++) {
            int n = 0;
            for (int dr = -1; dr <= 1; dr++)
                for (int dc = -1; dc <= 1; dc++)
                    if (dr || dc) n += cell(g, r + dr, c + dc);
            const bool alive = cell(g, r, c);
            const bool next = alive ? ((rule.survive >> n) & 1) : ((rule.birth >> n) & 1);
            if (next) row |= (uint16_t)(1u << c);
        }
        out[r] = row;
    }
}
static void test_rules() {
    CSplit rng;
    rng.seed(7);
    long checked = 0;
    for (int ri = 0; ri < kCNumRules; ri++) {
        for (int trial = 0; trial < 3000; trial++) {
            uint16_t g[kCTracks], a[kCTracks], b[kCTracks];
            const uint32_t density = rng.next() % 4;  // sparse .. dense
            for (int r = 0; r < kCTracks; r++) {
                uint32_t x = rng.next();
                for (uint32_t d = 0; d < density; d++) x &= rng.next() | rng.next();
                g[r] = (uint16_t)x;
            }
            c_step(g, a, kCRules[ri].birth, kCRules[ri].survive);
            naive_step(g, b, kCRules[ri]);
            bool same = true;
            for (int r = 0; r < kCTracks; r++) same = same && a[r] == b[r];
            CHECK(same, "rule %s: bit-sliced step differs from the cell count", kCRules[ri].name);
            if (!same) break;
            checked++;
        }
    }
    std::printf("automaton: %ld random grids, every rule: bit-sliced step = cell-by-cell count\n", checked);
    // blinker (Life): period 2, and it wraps around the torus edge
    uint16_t g[kCTracks] = {0}, n1[kCTracks], n2[kCTracks];
    g[0] = (uint16_t)((1u << 15) | 1u | 2u);  // across the edge: steps 15, 0, 1 on row 0
    c_step(g, n1, kCRules[0].birth, kCRules[0].survive);
    c_step(n1, n2, kCRules[0].birth, kCRules[0].survive);
    bool vertical = n1[7] == 1 && n1[0] == 1 && n1[1] == 1, back = true;
    for (int r = 0; r < kCTracks; r++) back = back && n2[r] == g[r];
    CHECK(vertical && back, "blinker across the torus edge is not period 2");
    // glider: one row down, one step right every 4 generations; home after 64
    CGrid G;
    G.init(1);
    G.glider(1, 1, 0);  // centre (1,1), heading down-right
    uint16_t start[kCTracks];
    for (int r = 0; r < kCTracks; r++) start[r] = G.g[r];
    uint16_t cur[kCTracks], nx[kCTracks];
    std::memcpy(cur, start, sizeof cur);
    bool moves = true, home = false;
    for (int gen = 1; gen <= 64; gen++) {
        c_step(cur, nx, kCRules[0].birth, kCRules[0].survive);
        std::memcpy(cur, nx, sizeof cur);
        if (gen % 4 == 0) {
            const int k = gen / 4;
            for (int r = 0; r < kCTracks; r++) {
                const uint16_t want = start[((r - k) % kCTracks + kCTracks) % kCTracks];
                const uint16_t sh = (uint16_t)(((want << (k % 16)) | (want >> ((16 - k % 16) % 16))) & 0xFFFF);
                moves = moves && cur[r] == (k % 16 ? sh : want);
            }
        }
        if (gen == 64) {
            home = true;
            for (int r = 0; r < kCTracks; r++) home = home && cur[r] == start[r];
        }
    }
    CHECK(moves, "glider does not move (1, 1) every 4 generations");
    CHECK(home, "glider not home after 64 generations");
    std::printf("blinker period 2 across the edge; glider (1,1) per 4 generations, home after 64\n");
}

static void test_euclid() {
    for (int k = 0; k <= 16; k++)
        for (int rot = 0; rot < 16; rot++) {
            const uint16_t m = c_euclid_mask(k, rot);
            CHECK(c_popcount16(m) == k, "E(%d,16) rot %d has %d hits", k, rot, c_popcount16(m));
            if (k >= 2) {  // gaps differ by at most one (cyclically)
                int gmin = 99, gmax = 0, last = -1, first = -1;
                for (int i = 0; i < 16; i++)
                    if ((m >> i) & 1) {
                        if (last >= 0) { gmin = std::min(gmin, i - last); gmax = std::max(gmax, i - last); }
                        else first = i;
                        last = i;
                    }
                const int wrap = first + 16 - last;
                gmin = std::min(gmin, wrap); gmax = std::max(gmax, wrap);
                CHECK(gmax - gmin <= 1, "E(%d,16) gaps %d..%d", k, gmin, gmax);
            }
            if (rot == 0 && k > 0) CHECK((m & 1) || k == 0, "E(%d,16) does not start on step 1", k);
        }
    CHECK(c_euclid_mask(4, 0) == 0x1111, "E(4,16) is not four on the floor: %04x", c_euclid_mask(4, 0));
    std::printf("euclid: E(k,16) has k hits, gaps differ by at most one, E(4,16) = 0x1111\n");
}

static void test_guard() {
    long gens = 0;
    int worst_frozen = 0;
    uint32_t reseeds = 0;
    for (int ri = 0; ri < kCNumRules; ri++)
        for (int s = 0; s < 40; s++) {
            CGrid G;
            G.init(1000u * ri + s);
            G.randomize(0.1f + 0.05f * (s % 6));
            int run = 0;
            for (int gen = 0; gen < 2000; gen++) {
                uint16_t before[kCTracks], b2[kCTracks];
                std::memcpy(before, G.g, sizeof before);
                std::memcpy(b2, G.prev, sizeof b2);
                G.step(kCRules[ri]);
                gens++;
                CHECK(G.population() > 0, "rule %s: the grid is empty at a bar (gen %d)", kCRules[ri].name, gen);
                // frozen run: the new grid equals the last or the one before, with no reseed between
                uint16_t pure[kCTracks];
                c_step(before, pure, kCRules[ri].birth, kCRules[ri].survive);
                bool reseeded = false, eq1 = true, eq2 = true;
                for (int r = 0; r < kCTracks; r++) {
                    reseeded = reseeded || pure[r] != G.g[r];
                    eq1 = eq1 && pure[r] == before[r];
                    eq2 = eq2 && pure[r] == b2[r];
                }
                run = (!reseeded && (eq1 || eq2)) ? run + 1 : 0;
                worst_frozen = std::max(worst_frozen, run);
                CHECK(run < kCFrozenMax, "rule %s: frozen %d generations", kCRules[ri].name, run);
                if (G.population() == 0) break;
            }
            reseeds += G.reseeds;
        }
    std::printf("guard: %ld generations over every rule, never empty, longest frozen run %d (< %d), %u reseeds\n",
                gens, worst_frozen, kCFrozenMax, reseeds);
}

static void test_clock() {
    const int tempos[] = {400, 973, 1200, 1337, 1800};
    for (int b10 : tempos) {
        CClock c;
        c.start(b10);
        const long blocks = (long)(600.0 * kSampleRate / kBlock);  // 10 minutes
        long k = 0;
        bool exact = true;
        for (long b = 0; b < blocks; b++) {
            const int off = c.advance(kBlock);
            if (off < 0) continue;
            const uint64_t at = (uint64_t)b * kBlock + (uint64_t)off;
            const uint64_t want = ((uint64_t)k * kCStepUnits + (uint64_t)b10 - 1) / (uint64_t)b10;
            if (at != want) { exact = false; break; }
            k++;
        }
        const long expect = (long)((600.0 * kSampleRate * b10) / kCStepUnits);
        CHECK(exact, "clock at %.1f BPM drifts from ceil(k U / b10)", b10 / 10.0);
        CHECK(std::labs(k - expect) <= 1, "clock at %.1f BPM: %ld steps in 10 min, %ld expected", b10 / 10.0, k, expect);
        std::printf("clock %.1f BPM: %ld steps in 10 min, every one at ceil(k 7200000/b10)\n", b10 / 10.0, k);
    }
}

// A controller running, the hits collected with their absolute sample.
struct Hit { long at; int track; float vel; int note; };
static std::vector<Hit> run_hits(ColonyCtl &c, long blocks) {
    std::vector<Hit> v;
    for (long b = 0; b < blocks; b++) {
        const uint32_t now = c.now;
        c.tick();
        const ColonyBus &B = cbus();
        for (int i = 0; i < B.nhits; i++) v.push_back({(long)now + B.hit[i].off, B.hit[i].track, B.hit[i].vel, B.hit[i].note});
    }
    return v;
}

static void test_anchors_swing() {
    static ColonyCtl c;
    c.init();
    for (int t = 0; t < kCTracks; t++) { c.knob[CPAGE_LIFE][t] = 0; c.mute[t] = false; c.fill[t] = 0; }
    c.modwheel = 0;
    c.knob[CPAGE_GROOVE][CG_SWING] = 0;
    const int hits[kCTracks] = {4, 2, 3, 16, 5, 7, 1, 6};
    for (int t = 0; t < kCTracks; t++) c.knob[CPAGE_ANCHOR][t] = (uint8_t)((hits[t] * 127 + 8) / 16);
    for (int t = 0; t < kCTracks; t++) CHECK(c_hits(c.knob[CPAGE_ANCHOR][t]) == hits[t], "anchor knob %d", t);
    c.start();
    const int b10 = c.tempo10();
    const std::vector<Hit> v = run_hits(c, 20000);  // ~107 s
    // every hit is an anchor, every anchor is a hit
    std::vector<int> count(kCTracks, 0);
    bool only = true, timing = true;
    for (const Hit &h : v) {
        const uint64_t k = ((uint64_t)h.at * b10) / kCStepUnits;  // the step it falls in
        const int s = (int)(k % 16);
        only = only && c_euclid(hits[h.track], c.rot[h.track], s);
        const uint64_t want = (k * kCStepUnits + (uint64_t)b10 - 1) / (uint64_t)b10;
        timing = timing && (uint64_t)h.at == want;
        count[h.track]++;
    }
    const long steps = (long)c.steps;
    bool all = true;
    for (int t = 0; t < kCTracks; t++) {
        long want = 0;
        for (long k = 0; k < steps; k++) want += c_euclid(hits[t], c.rot[t], (int)(k % 16));
        all = all && count[t] == want;
    }
    CHECK(only, "with LIFE 0 a hit off the anchors");
    CHECK(all, "an anchor did not play");
    CHECK(timing, "a straight hit not on its step's sample");
    std::printf("anchors: %zu hits over %ld steps, exactly the anchors, each on its step's sample\n", v.size(), steps);
    // mutes: no hits at all from a muted track
    c.mute[CT_KICK] = true;
    const std::vector<Hit> m = run_hits(c, 3000);
    bool none = true;
    for (const Hit &h : m) none = none && h.track != CT_KICK;
    CHECK(none, "a muted track played");
    c.mute[CT_KICK] = false;
    // swing: the HAT (16 anchors) on odd steps late by SWING x one step
    for (uint8_t sw : {32, 64, 85, 127}) {
        c.stop();
        c.knob[CPAGE_GROOVE][CG_SWING] = sw;
        c.start();
        const long t0 = (long)c.now;
        const std::vector<Hit> h = run_hits(c, 50000);
        const double L = (double)kCStepUnits / b10;
        const double d = (double)c_swing(sw) * L;
        int bad = 0, n = 0;
        for (const Hit &x : h) {
            if (x.track != CT_HAT) continue;
            const long rel = x.at - t0;
            const long k = n++;
            const double straight = std::ceil((double)k * kCStepUnits / b10);
            const double want = straight + ((k & 1) ? d : 0.0);
            if (std::fabs((double)rel - want) > 1.0) bad++;
        }
        CHECK(n > 100 && bad == 0, "swing %d: %d of %d hat hits off by more than a sample", sw, bad, n);
        std::printf("swing %.3f step: %d hat hits, odd ones %.1f samples late, all within a sample\n", c_swing(sw), n, d);
    }
}

static void test_controls() {
    static ColonyCtl c;
    c.init();
    CHECK(!c.running && c.preset == 0, "power-on: stopped on preset 1");
    // top pad 3 (note 42): preset 3 and the music starts
    c.midi(0x99, 42, 100); c.tick();
    CHECK(c.preset == 2 && c.running, "top pad 3 did not start preset 3");
    // ch 14 (the PATCH pad mode's bottom row) leaves the preset alone
    c.midi(0x9D, 64, 100); c.tick();
    CHECK(c.preset == 2, "a ch 14 note changed the preset");
    // Play pauses, Play again runs on from the same step; Stop rewinds
    c.midi(0xBF, 115, 127); c.tick();
    CHECK(!c.running, "Play did not pause");
    const uint32_t st = c.steps;
    c.midi(0xBF, 115, 127); c.tick();
    CHECK(c.running && c.steps >= st, "Play did not resume");
    c.midi(0xBF, 116, 127); c.tick();
    CHECK(!c.running && c.steps == 0, "Stop did not rewind");
    // fader buttons mute the track above
    c.midi(0xB0, 13, 127); c.tick();
    CHECK(c.mute[2], "button 3 did not mute the clap");
    c.midi(0xB0, 13, 0); c.tick();
    CHECK(!c.mute[2], "button 3 again did not unmute (each press acts)");
    // pot modes: 1 TONE, 2 LIFE, 3 GROOVE, 4 ANCHOR
    c.midi(0xB0, 41, c.knob[CPAGE_LIFE][0]); c.tick();
    CHECK(c.page == CPAGE_LIFE, "pot mode 2 is not the LIFE page");
    c.midi(0xB0, 81 + 3, c.knob[CPAGE_ANCHOR][3]); c.tick();
    CHECK(c.page == CPAGE_ANCHOR, "pot mode 4 is not the ANCHOR page");
    for (int v : {(int)c.knob[CPAGE_ANCHOR][3], 0, 127}) { c.midi(0xB0, 84, (uint8_t)v); c.tick(); }
    CHECK(c.knob[CPAGE_ANCHOR][3] == 127, "ANCHOR knob 4 did not follow");
    // faders 1-8 levels, 9 volume
    for (int v : {(int)c.fader[0], 0, 127}) { c.midi(0xB0, 71, (uint8_t)v); c.tick(); }
    CHECK(c.fader[0] == 127 && std::fabs(cbus().P.gain[0] - kCTrackGain[0]) < 1e-6f, "fader 1 is not the kick level");
    // track < >: the rule
    const int r0 = c.rule;
    c.midi(0xBF, 103, 127); c.tick();
    CHECK(c.rule == r0 + 1 || (r0 == kCNumRules - 1 && c.rule == r0), "track > did not step the rule");
    // dice: a new grid; Quantise: freeze; Undo: back to the preset
    uint16_t before[kCTracks];
    std::memcpy(before, c.grid.g, sizeof before);
    c.midi(0xBF, 74, 127); c.tick();
    bool changed = false;
    for (int r = 0; r < kCTracks; r++) changed = changed || before[r] != c.grid.g[r];
    CHECK(changed && c.grid.population() > 0, "dice did not make a new grid");
    c.midi(0xBF, 75, 127); c.tick();
    CHECK(c.freeze, "Quantise did not freeze");
    c.start();
    std::memcpy(before, c.grid.g, sizeof before);
    run_hits(c, 40000);  // about 9 bars at 118 BPM, frozen
    bool same = true;
    for (int r = 0; r < kCTracks; r++) same = same && before[r] == c.grid.g[r];
    CHECK(same, "the grid evolved while frozen");
    c.midi(0xBF, 77, 127); c.tick();
    CHECK(!c.freeze && c.knob[CPAGE_ANCHOR][3] == kCPresets[c.preset].knob[CPAGE_ANCHOR][3], "Undo did not restore the preset");
    // keys: a gesture sets the bass notes (sorted), an arpeggio
    c.midi(0x90, 43, 90); c.midi(0x90, 36, 90); c.midi(0x90, 39, 90); c.tick();
    CHECK(c.bass_n == 3 && c.bass_notes[0] == 36 && c.bass_notes[1] == 39 && c.bass_notes[2] == 43, "the bass notes from the keys");
    c.midi(0x80, 43, 0); c.midi(0x80, 36, 0); c.midi(0x80, 39, 0); c.tick();
    c.midi(0x90, 41, 90); c.tick();
    CHECK(c.bass_n == 1 && c.bass_notes[0] == 41, "a new gesture did not replace the bass notes");
    c.midi(0x80, 41, 0); c.tick();
    // bottom pad 4 (note 39): a glider into the HAT row
    c.midi(0xBF, 116, 127); c.tick();
    c.grid.clear();
    c.midi(0x99, 39, 100); c.tick();
    CHECK(c.grid.population() == 5 && c_popcount16(c.grid.g[CT_HAT]) >= 1, "bottom pad 4 did not seed the hat row");
    // tap: two taps 0.5 s apart = 120 BPM
    c.midi(0xBF, 76, 127); c.tick();
    for (int i = 0; i < 1499; i++) c.tick();
    c.midi(0xBF, 76, 127); c.tick();
    CHECK(c.tap_b10 == 1200, "tap tempo %d, not 1200", c.tap_b10);
    std::printf("controls: pads, ch 14 ignored, Play/Stop, mutes, the four pages, faders, rule, dice, freeze, Undo, keys, seeds, tap\n");
}

// Render the engine with the controller for n blocks; returns mono peaks.
static void render(ColonyCtl &c, ColonyEngine &e, long blocks, std::vector<float> &L, std::vector<float> &R) {
    float l[kBlock], r[kBlock];
    for (long b = 0; b < blocks; b++) {
        c.tick();
        e.render(cbus(), l, r);
        for (int i = 0; i < kBlock; i++) { L.push_back(l[i]); R.push_back(r[i]); }
    }
}

static void test_presets_sound() {
    std::printf("presets, dry, the first 2 s after the top pad:\n");
    for (int p = 0; p < kNumCPresets; p++) {
        static ColonyCtl c;
        static ColonyEngine e;
        c.init();
        e.init();
        c.midi(0x99, (uint8_t)(p < 4 ? 40 + p : 48 + p - 4), 100);
        std::vector<float> L, R;
        render(c, e, (long)(2.0f * kControlRate), L, R);
        float pk = 0;
        for (size_t i = 0; i < L.size(); i++) pk = std::max(pk, std::max(std::fabs(L[i]), std::fabs(R[i])));
        std::printf("  preset %d %-14s peak %.3f (%.1f dBFS)\n", p + 1, kCPresets[p].name, pk, 20 * std::log10(pk + 1e-9f));
        CHECK(c.preset == p && pk > 0.1f, "preset %d peaks at %.3f", p + 1, pk);
    }
}

// Clicks. (1) The gain envelope of an instance moves by at most 1/24 of
// its peak per sample, through attack, retrigger fade and choke. (2) Per
// track, the largest sample-to-sample jump of the output with hits that
// retrigger mid-decay stays within twice that of isolated hits (two
// instances overlap during the 2 ms fade) plus the fade's step; a hard cut
// would jump by the whole amplitude of the old sound. (3) The choke stays
// within the open hat's own jumps.
static float max_jump(const std::vector<float> &x) {
    float m = 0;
    for (size_t i = 1; i < x.size(); i++) m = std::max(m, std::fabs(x[i] - x[i - 1]));
    return m;
}
static std::vector<float> track_render(int track, const std::vector<long> &at, long blocks, float tone) {
    static ColonyEngine e;
    e.init();
    ColonyBus B;
    for (int t = 0; t < kCTracks; t++) { B.P.gain[t] = (t == track) ? 1.0f : 0.0f; B.P.tone[t] = tone; }
    B.P.bend_st = 0;
    std::vector<float> out;
    size_t next = 0;
    float l[kBlock], r[kBlock];
    for (long b = 0; b < blocks; b++) {
        B.nhits = 0;
        while (next < at.size() && at[next] < (b + 1) * kBlock) {
            CHit &h = B.hit[B.nhits++];
            h.track = (uint8_t)track; h.off = (uint8_t)(at[next] - b * kBlock); h.note = 36 + (uint8_t)(next % 12);
            h.vel = 1.0f; h.gate = 3000;
            next++;
        }
        e.render(B, l, r);
        for (int i = 0; i < kBlock; i++) out.push_back(l[i] + r[i]);
    }
    return out;
}
static void test_clicks() {
    // (1) the gain envelope
    CInst v;
    std::memset(&v, 0, sizeof v);
    auto hit = [&]() { v.on = true; v.g.t = 0; v.g.fade = 1.0f; v.g.fstep = 0.0f; v.g.fn = kCForever; };
    hit();
    float last = 0, worst = 0;
    bool ended = false;
    for (int n = 0; n < 600; n++) {
        if (n == 10) ColonyEngine::fade(v, kCFadeN);   // replaced in its attack
        if (n == 200) { hit(); last = 0; }
        if (n == 300) ColonyEngine::fade(v, kCChokeN); // choked
        if (n == 350) ColonyEngine::fade(v, kCFadeN);  // replaced while choking: the shorter wins
        if (!v.on) { ended = true; continue; }
        bool on = true;
        const float g = cg_step(v.g, on);
        v.on = on;
        worst = std::max(worst, std::fabs(g - last));
        last = g;
    }
    CHECK(worst <= kCAtk + 1e-6f && ended && !v.on, "gain envelope jumps by %.4f per sample (ended %d)", worst, ended);
    // (2) the output at retriggers
    const char *names[kCTracks] = {"kick", "snare", "clap", "hat", "open hat", "perc", "metal", "bass"};
    for (int t = 0; t < kCTracks; t++) {
        std::vector<long> iso, re;
        for (int k = 0; k < 12; k++) iso.push_back(2000 + (long)k * 96000);         // 2 s apart: from silence
        CSplit rng; rng.seed(99 + t);
        long a = 2000;
        for (int k = 0; k < 40; k++) { re.push_back(a); a += 300 + (long)(rng.next() % 6000); }  // mid-decay
        const float ji = max_jump(track_render(t, iso, (12 * 96000) / kBlock + 10, 0.5f));
        const float jr = max_jump(track_render(t, re, (a + 96000) / kBlock, 0.5f));
        // Two instances overlap for the 2 ms fade, so by the triangle
        // inequality the jump is within twice one instance's largest (ji)
        // plus the fade's own step (amplitude / 96 <= 0.01); a hard cut
        // would jump by the old sound's whole amplitude instead.
        const bool noisy = t == CT_SNARE || t == CT_CLAP || t == CT_HAT || t == CT_OHAT;
        const float bound = 2.0f * ji * (noisy ? 1.1f : 1.0f) + 0.01f;
        std::printf("  %-8s largest jump: isolated %.4f, retriggered %.4f\n", names[t], ji, jr);
        CHECK(jr <= bound, "%s: a retrigger jumps by %.4f (isolated hits %.4f)", names[t], jr, ji);
    }
    // the choke: open hat ringing, a closed hat cuts it
    {
        static ColonyEngine e;
        e.init();
        ColonyBus B;
        for (int t = 0; t < kCTracks; t++) { B.P.gain[t] = 0.0f; B.P.tone[t] = 0.8f; }
        B.P.gain[CT_OHAT] = 1.0f;  // only the open hat is heard: the choke alone
        B.P.bend_st = 0;
        std::vector<float> out;
        float l[kBlock], r[kBlock];
        for (int b = 0; b < 3000; b++) {
            B.nhits = 0;
            if (b % 300 == 5) { B.hit[0] = {CT_OHAT, 3, 0, 0, 1.0f, 0}; B.nhits = 1; }
            if (b % 300 == 150) { B.hit[0] = {CT_HAT, 7, 0, 0, 1.0f, 0}; B.nhits = 1; }
            e.render(B, l, r);
            for (int i = 0; i < kBlock; i++) out.push_back(l[i] + r[i]);
        }
        std::vector<long> iso;
        for (int k = 0; k < 10; k++) iso.push_back(80 + (long)k * 4800 * 16 / 16);
        const float ji = max_jump(track_render(CT_OHAT, iso, 3000, 0.8f));
        const float jc = max_jump(out);
        std::printf("  choke    largest jump: open hat alone %.4f, choked %.4f\n", ji, jc);
        CHECK(jc <= ji * 1.25f + 1e-4f, "the choke jumps by %.4f (open hat %.4f)", jc, ji);
    }
    // a mute (or a fader jump, a preset) on a ringing kick: the track gain
    // moves with tau 5 ms, so the output never jumps beyond the kick's own
    // slope (a hard mute would jump by the whole amplitude)
    {
        static ColonyEngine e;
        e.init();
        ColonyBus B;
        for (int t = 0; t < kCTracks; t++) { B.P.gain[t] = 0.0f; B.P.tone[t] = 0.0f; }
        B.P.gain[CT_KICK] = 1.0f;
        B.P.bend_st = 0;
        std::vector<float> before, after;
        float l[kBlock], r[kBlock];
        float amp = 0;
        for (int b = 0; b < 600; b++) {
            B.nhits = 0;
            if (b == 2) { B.hit[0] = {CT_KICK, 0, 0, 0, 1.0f, 0}; B.nhits = 1; }
            if (b == 300) B.P.gain[CT_KICK] = 0.0f;  // muted while it rings
            e.render(B, l, r);
            for (int i = 0; i < kBlock; i++) {
                (b < 300 ? before : after).push_back(l[i] + r[i]);
                if (b >= 290 && b < 300) amp = std::max(amp, std::fabs(l[i] + r[i]));
            }
        }
        std::vector<float> edge(before.end() - 64, before.end());
        edge.insert(edge.end(), after.begin(), after.end());
        const float jm = max_jump(edge), jk = max_jump(before);
        std::printf("  mute     largest jump at a mute %.4f (the kick's own %.4f, its amplitude then %.3f)\n", jm, jk, amp);
        CHECK(jm <= jk + 1e-4f && amp > 10 * jm, "a mute jumps by %.4f (kick %.4f, amplitude %.3f)", jm, jk, amp);
    }
    std::printf("clicks: gain envelopes move <= 1/24 per sample; retriggers, chokes and mutes within the sounds' own jumps\n");
}

static void test_determinism_bounds() {
    std::vector<float> a, b, x, y;
    for (int pass = 0; pass < 2; pass++) {
        static ColonyCtl c;
        static ColonyEngine e;
        c.init();
        e.init();
        c.midi(0x99, 41, 100);
        c.midi(0x90, 36, 90); c.midi(0x90, 43, 90);
        render(c, e, 30000, pass ? b : a, pass ? y : x);
    }
    CHECK(a == b && x == y, "two runs differ");
    // bounded: every track on every step, loud, random tones and rules
    static ColonyCtl c;
    static ColonyEngine e;
    CSplit rng;
    rng.seed(4242);
    float pk = 0;
    bool finite = true;
    for (int trial = 0; trial < 12; trial++) {
        c.init();
        e.init();
        for (int t = 0; t < kCTracks; t++) {
            c.knob[CPAGE_ANCHOR][t] = 127;
            c.knob[CPAGE_TONE][t] = (uint8_t)(rng.next() % 128);
            c.knob[CPAGE_LIFE][t] = 127;
            c.fader[t] = 127;
        }
        c.knob[CPAGE_GROOVE][CG_TEMPO] = 127;
        c.rule = (int)(rng.next() % kCNumRules);
        c.start();
        std::vector<float> L, R;
        render(c, e, 6000, L, R);
        for (size_t i = 0; i < L.size(); i++) {
            finite = finite && std::isfinite(L[i]) && std::isfinite(R[i]);
            pk = std::max(pk, std::max(std::fabs(L[i]), std::fabs(R[i])));
        }
    }
    CHECK(finite && pk < 1.0f, "bounds: peak %.3f, finite %d", pk, finite);
    std::printf("determinism: two runs identical; bounds: every track every step at 180 BPM, peak %.3f < 1\n", pk);
}

int main() {
    test_rules();
    test_euclid();
    test_guard();
    test_clock();
    test_anchors_swing();
    test_controls();
    test_presets_sound();
    std::printf("clicks:\n");
    test_clicks();
    test_determinism_bounds();
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("colony: all tests passed\n");
    return 0;
}
