// Host tests for the groove patch: clock, swing and drunk timing, the loop
// (record, quantise, skip-once, undo/redo, capture, length), the drum
// generator (apc-chord's rules), the synth and the drum voices, and the
// controller's MIDI paths. make test
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
#include <algorithm>
#include <initializer_list>

#include "../lib/groove_ctl.h"
#include "click_metric.h"
#include "preset_test.h"
#include "groove_drums_ref.h"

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

// Run the groove block by block, collecting what it plays with the block's
// end tick (lap-relative and absolute).
struct Hit { uint32_t at; int type, a, vel; };
static std::vector<Hit> run(Groove &g, int blocks) {
    std::vector<Hit> hits;
    BlockOut out;
    for (int b = 0; b < blocks; b++) {
        g.tick(out);
        for (int i = 0; i < out.nd; i++) hits.push_back({g.now(), EV_DRUM, out.dpad[i], out.dvel[i]});
        for (int i = 0; i < out.nn; i++) hits.push_back({g.now(), out.ntype[i], out.nnote[i], out.nvel[i]});
    }
    return hits;
}
static int blocks_for_ticks(const Groove &g, double ticks) {
    return (int)std::ceil(ticks / ((double)g.clock.inc / 4294967296.0));
}

static void test_clock() {
    Clock c;
    c.init();
    const float bpms[3] = {40.0f, 120.0f, 200.0f};
    for (float bpm : bpms) {
        c.set_bpm(bpm);
        c.pos = 0;
        const int blocks = (int)(60.0f * kControlRate);  // one minute
        for (int i = 0; i < blocks; i++) c.pos += c.inc;
        const double want = bpm * kPPQ;  // ticks in a minute
        CHECK(std::fabs((double)c.now() - want) <= 1.0, "%g BPM: %u ticks in a minute, want %.0f", bpm, c.now(), want);
    }
}

static void test_swing_drunk() {
    CHECK(swing_delay(0, 1.0f) == 0 && swing_delay(2, 1.0f) == 0, "even steps never swing");
    CHECK(swing_delay(1, 0.0f) == 0, "no swing at 0");
    CHECK(swing_delay(1, 1.0f) == 120 && swing_delay(3, 0.5f) == 60, "swing 1: half a step (75 %% MPC)");
    uint32_t most = 0;
    bool kick_late = false;
    for (uint32_t g = 0; g < 2000; g++)
        for (int pad = 0; pad < kNumPads; pad++) {
            const uint32_t d = drunk_delay(123, pad, g, 1.0f);
            if (is_kick(pad) && d) kick_late = true;
            if (d > most) most = d;
            CHECK(drunk_delay(123, pad, g, 1.0f) == d, "drunk not a pure function");
        }
    CHECK(!kick_late, "a kick landed late");
    CHECK(most <= 80 && most >= 70, "drunk at most a third of a step: %u", most);
    CHECK(drunk_delay(123, P_SNARE, 5, 0.0f) == 0, "no drunk at 0");
}

static void test_generator() {
    // Every style: 16 characters per bar of its phrase (1 or 2 bars), from
    // the notation's alphabet, on a pad of the kit; at least a kick and a
    // backbeat part; tempo inside the tempo knob's range.
    bool ok = true;
    for (int s = 0; s < kNumStyles; s++) {
        const GrooveStyle &st = kStyles[s];
        ok = ok && (st.bars == 1 || st.bars == 2) && st.bpm >= kTempoMin && st.bpm <= kTempoMin + kTempoSpan && st.swing <= 127 &&
             st.drunk <= 127;
        int parts = 0;
        for (int i = 0; i < kMaxParts; i++) {
            const char *p = st.part[i].steps;  // an array since 2026-12-13: "" unused
            if (!p[0]) continue;
            parts++;
            int n = 0;
            for (; p[n]; n++) ok = ok && std::strchr("XxgOoq*+.", p[n]) != nullptr;
            ok = ok && n == kStepsPerBar * st.bars && st.part[i].pad >= 0 && st.part[i].pad < kNumPads;
        }
        ok = ok && parts >= 3 && is_kick(st.part[0].pad);
        if (!ok) { std::printf("FAIL: style %d (%s) malformed\n", s, st.name); failures++; ok = true; }
    }
    // Pad 11 (P_SNAP), a sound of the kit's own (R_SOUND, 2026-12-14): it
    // plays only where a style writes it (every style, as written and in 50
    // variations each, all four bars, every rank): no generated candidate
    // and no fill lands on it. Bank 1 writes it nowhere, so it stays free
    // for /mykit (2026-12-13).
    {
        bool bank1 = true;
        for (int s = 0; s < kStylesPerBank; s++)
            for (int i = 0; i < kMaxParts; i++) bank1 = bank1 && !(kStyles[s].part[i].steps[0] && kStyles[s].part[i].pad == P_SNAP);
        static Groove gs;
        gs.init();
        int strokes = 0, stray = 0, bank1_strokes = 0;
        uint8_t all[kNumPads][kStepsPerBar];
        for (int s = 0; s < kNumStyles; s++)
            for (int v = 0; v <= 50; v++) {
                gs.generate(s, v > 0);
                for (int i = 0; i < gs.loop.n; i++) {
                    const Ev &e = gs.loop.ev[i];
                    if (e.type != EV_DRUM || e.a != P_SNAP) continue;
                    strokes++;
                    if (s < kStylesPerBank) bank1_strokes++;
                    const int step = e.tick / kStepTicks;
                    style_bar_mode(s, step / kStepsPerBar, SB_ALL, false, 0, all);
                    if (!all[P_SNAP][step % kStepsPerBar]) stray++;
                }
            }
        CHECK(bank1 && bank1_strokes == 0 && stray == 0, "pad 11: bank 1 writes it %d, plays it %d times; %d of %d strokes off the written steps",
              !bank1, bank1_strokes, stray, strokes);
    }
    // Written broken beat, both bars of its phrase: the fixed strokes on
    // their pads; a ghost on the snare goes to the ghost pad; '*' absent.
    uint8_t grid[kNumPads][kStepsPerBar];
    style_bar(kStyleBrokenBeat, 0, false, 1, grid);
    CHECK(grid[P_KICK][0] == 2 && grid[P_KICK][3] == 1 && grid[P_KICK][9] == 1 && grid[P_KICK][13] == 1,
          "bar 1 kick X..x.....x...x..");
    CHECK(grid[P_SNARE][4] == 2 && grid[P_SNARE][14] == 2 && grid[P_GHOST][9] == 3 && grid[P_SNARE][9] == 0,
          "bar 1 snare on 5 and 15, ghost on the ghost pad");
    CHECK(grid[P_CHAT9][0] == 1 && grid[P_CHAT9][1] == 3 && grid[P_CHAT9][3] == 2, "909 hats xgxX");
    CHECK(grid[P_CONGA][6] == 1 && grid[P_CONGA][14] == 0, "conga x, and '*' absent when written");
    style_bar(kStyleBrokenBeat, 1, false, 1, grid);
    CHECK(grid[P_KICK][6] == 1 && grid[P_KICK][3] == 0 && grid[P_SNARE][11] == 2, "bar 2 is the phrase's second bar");
    style_bar(kStyleBrokenBeat, 2, false, 1, grid);
    CHECK(grid[P_KICK][3] == 1 && grid[P_SNARE][14] == 2, "bar 3 wraps to the phrase's first bar");
    // broken deep (pad 16, 2026-12-13): 112 BPM, swing 45, drunk 30; the
    // 808 kick on 1 of both bars; the clap on 2 and moved off 4 (bar 1 the
    // "e" of 4, bar 2 the "a" of 3 right after a kick); the shaker rests on
    // every beat.
    {
        const GrooveStyle &ds = kStyles[kStyleDeep];
        CHECK(ds.bpm == 112 && ds.swing == 45 && ds.drunk == 30 && ds.bars == 2, "broken deep: 112 BPM, swing 45, drunk 30, 2 bars");
        bool rests = true;
        for (int b = 0; b < 2; b++) {
            style_bar(kStyleDeep, b, false, 1, grid);
            for (int st = 0; st < kStepsPerBar; st += 4) rests = rests && grid[P_SHAKE][st] == 0;
        }
        style_bar(kStyleDeep, 0, false, 1, grid);
        CHECK(grid[P_KICK2][0] == 2 && grid[P_CLAP][4] == 2 && grid[P_CLAP][13] == 2 && grid[P_CLAP][12] == 0,
              "broken deep bar 1: kick on 1, clap on 2 and the e of 4");
        style_bar(kStyleDeep, 1, false, 1, grid);
        CHECK(grid[P_KICK2][0] == 2 && grid[P_KICK2][10] == 1 && grid[P_CLAP][4] == 2 && grid[P_CLAP][11] == 2 &&
                  grid[P_CLAP][12] == 0 && rests,
              "broken deep bar 2: kick on 1 and the and of 3, clap on 2 and the a of 3; shaker off the beats (%d)", rests);
    }
    // Variations of bruk (style 0, bar 1 of its phrase): fixed strokes always;
    // 'o' kept with p 1/2; '*' and '+' added with p 1/3 each (the '+' on the
    // snare as a ghost-pad stroke).
    const int kBruk = 0;
    int opt = 0, add = 0, ghost_add = 0;
    const int N = 6000;
    bool fixed_ok = true;
    for (int i = 0; i < N; i++) {
        style_bar(kBruk, 0, true, hash32(99, (uint32_t)i), grid);
        fixed_ok = fixed_ok && grid[P_KICK][0] == 2 && grid[P_SNARE][4] == 2 && grid[P_GHOST][7] == 3 &&
                   grid[P_CHAT9][1] == 3 && grid[P_CHAT9][2] == 2;
        opt += grid[P_OHAT][15] != 0;       // 'o'
        add += grid[P_CONGA][6] != 0;       // '*'
        ghost_add += grid[P_GHOST][9] != 0; // '+' on the snare
    }
    CHECK(fixed_ok, "a variation dropped a fixed stroke");
    const double po = (double)opt / N, pa = (double)add / N, pg = (double)ghost_add / N;
    CHECK(std::fabs(po - 0.5) < 0.03, "optional kept with p %.3f, want 1/2", po);
    CHECK(std::fabs(pa - 1.0 / 3) < 0.03, "hit added with p %.3f, want 1/3", pa);
    CHECK(std::fabs(pg - 1.0 / 3) < 0.03, "ghost added with p %.3f, want 1/3", pg);
    std::printf("info: bruk variations: optional kept %.3f, hit added %.3f, ghost added %.3f\n", po, pa, pg);

    // The 4-bar loop at the centre (DENSITY 1/2, EVOLVE 0), every style:
    // the phrase's bars play as written; bars 3-4 differ from bars 1-2; the
    // skeleton (the kick on a bar's first step, the accented backbeats)
    // ranks 255 in every bar; bar 4 has a fill (a stroke ranked 200 in its
    // last beat).
    static Groove g;
    g.init();
    CHECK(g.loop.bars == 4, "the loop is 4 bars");
    auto bar_of = [&](int b, uint8_t out[kNumPads][kStepsPerBar]) {  // what plays, as velocities
        std::memset(out, 0, kNumPads * kStepsPerBar);
        for (int i = 0; i < g.loop.n; i++) {
            const Ev &e = g.loop.ev[i];
            if (e.type == EV_DRUM && g.plays(e) && e.tick / kBarTicks == (uint32_t)b)
                out[e.a][(e.tick % kBarTicks) / kStepTicks] = Groove::ev_vel(e);
        }
    };
    auto written = [&](int s, int b, uint8_t out[kNumPads][kStepsPerBar]) {
        uint8_t w[kNumPads][kStepsPerBar];
        style_bar(s, b, false, 0, w);
        for (int p = 0; p < kNumPads; p++)
            for (int st = 0; st < kStepsPerBar; st++) out[p][st] = w[p][st] ? stroke_vel(p, w[p][st]) : 0;
    };
    auto ndiff = [](const uint8_t x[kNumPads][kStepsPerBar], const uint8_t y[kNumPads][kStepsPerBar]) {
        int n = 0;
        for (int p = 0; p < kNumPads; p++)
            for (int st = 0; st < kStepsPerBar; st++) n += (x[p][st] != 0) != (y[p][st] != 0);
        return n;
    };
    auto rank_at = [&](int b, int p, int st) {
        for (int i = 0; i < g.loop.n; i++) {
            const Ev &e = g.loop.ev[i];
            if (e.type == EV_DRUM && e.a == p && e.tick == (uint32_t)((b * kStepsPerBar + st) * kStepTicks)) return (int)e.vel;
        }
        return 0;
    };
    uint8_t x[kNumPads][kStepsPerBar], y[kNumPads][kStepsPerBar], w[kNumPads][kStepsPerBar];
    bool as_written = true, skeleton = true;
    int min34 = 1 << 30, fills = 0;
    for (int s = 0; s < kNumStyles; s++) {
        g.generate(s, false);
        for (int b = 0; b < kStyles[s].bars; b++) {
            bar_of(b, x);
            written(s, b, w);
            if (std::memcmp(x, w, sizeof x)) { as_written = false; std::printf("info: style %d bar %d not as written\n", s, b + 1); }
        }
        int d = 0;
        for (int b = 0; b < 2; b++) { bar_of(b, x); bar_of(b + 2, y); d += ndiff(x, y); }
        min34 = d < min34 ? d : min34;
        uint8_t ws[kNumPads][kStepsPerBar];
        for (int b = 0; b < 4; b++) {
            style_bar(s, b, false, 0, ws);
            for (int p = 0; p < kNumPads; p++)
                for (int st = 0; st < kStepsPerBar; st++) {
                    const bool skel = (pad_role(p) == R_KICK && st == 0 && ws[p][st]) || (pad_role(p) == R_BACK && ws[p][st] == 2);
                    if (skel && rank_at(b, p, st) != 255) { skeleton = false; std::printf("info: style %d bar %d pad %d step %d\n", s, b + 1, p, st + 1); }
                }
        }
        bool fill = false;
        for (int p = 0; p < kNumPads; p++)
            for (int st = 12; st < kStepsPerBar; st++) fill = fill || rank_at(3, p, st) == 200;
        fills += fill;
    }
    CHECK(as_written, "a new style's phrase plays as written at the centre");
    CHECK(min34 >= 3, "bars 3-4 differ from bars 1-2 by at least %d strokes, want 3", min34);
    CHECK(skeleton, "the skeleton ranks 255 in every bar");
    CHECK(fills == kNumStyles, "a fill in bar 4 in %d of %d styles", fills, kNumStyles);
    std::printf("info: bars 3-4 differ from bars 1-2 by %d strokes at least (centre)\n", min34);
    // Variations (the 1-bar broken triplet): bar 1 differs from the written
    // bar in every draw, by several strokes; the skeleton stays; a new
    // style sets the tempo, swing and drunk, a variation keeps them.
    const int kOneBar = 6;
    g.generate(kOneBar, false);
    CHECK(std::fabs(g.clock.bpm - 120.0f) < 1e-3f && std::fabs(g.swing - 82 / 127.0f) < 1e-6f &&
              std::fabs(g.drunk - 30 / 127.0f) < 1e-6f,
          "broken triplet sets 120 BPM, swing 82, drunk 30 (%g %g %g)", g.clock.bpm, g.swing, g.drunk);
    g.clock.set_bpm(97.0f);
    g.swing = 0.3f;
    int differs = 0, changed = 0;
    for (int k = 0; k < 20; k++) {
        g.generate(kOneBar, true);
        bar_of(0, x);
        written(kOneBar, 0, w);
        const int d = ndiff(x, w);
        differs += d > 0;
        changed += d;
        skeleton = skeleton && rank_at(0, P_KICK, 0) == 255 && rank_at(0, P_SNARE, 4) == 255;
    }
    CHECK(differs == 20 && changed >= 20 * 4, "variations: %d of 20 differ, %.1f strokes a bar", differs, changed / 20.0);
    CHECK(skeleton, "a variation keeps the skeleton");
    std::printf("info: a variation of broken triplet changes %.1f strokes of bar 1\n", changed / 20.0);
    CHECK(std::fabs(g.clock.bpm - 97.0f) < 1e-3f && std::fabs(g.swing - 0.3f) < 1e-6f, "a variation keeps tempo and swing");
    g.generate(kStyleBrokenBeat, false);
    CHECK(std::fabs(g.clock.bpm - 120.0f) < 1e-3f, "broken beat at 120 BPM");
}

// One lap of a generated loop: every event exactly once, at its tick plus
// swing plus drunk (within one block), never early.
static void test_playback() {
    Groove g;
    g.init();
    g.loop.init(2);
    g.generate(kStyleBrokenBeat, false);
    g.swing = 0.5f;
    g.drunk = 0.6f;
    const int nev = g.loop.n;
    g.play();
    const double tick_per_block = (double)g.clock.inc / 4294967296.0;
    std::vector<Hit> hits = run(g, blocks_for_ticks(g, g.loop.len() + 200));
    int in_lap = 0;
    bool timing_ok = true;
    for (const Hit &h : hits) {
        if (h.at > g.loop.len()) {  // fired in the next lap (late strokes of the last steps, or lap 2)
            continue;
        }
        in_lap++;
    }
    // Match each loop event to a hit at its due time.
    std::vector<bool> used(hits.size(), false);
    int matched = 0, audible = 0;
    for (int i = 0; i < nev; i++) {
        const Ev &e = g.loop.ev[i];
        if (!g.plays(e)) continue;  // a candidate stroke: silent at DENSITY's centre
        audible++;
        const uint32_t k = e.tick / kStepTicks;
        const uint32_t due = e.tick + swing_delay(k, g.swing) + drunk_delay(g.seed, e.a, e.tick / kStepTicks, g.drunk);
        for (size_t j = 0; j < hits.size(); j++)
            if (!used[j] && hits[j].a == e.a && hits[j].at >= due && hits[j].at < due + tick_per_block + 1) {
                used[j] = true;
                matched++;
                break;
            }
    }
    CHECK(matched == audible && audible > 0, "%d of %d events played on time", matched, audible);
    CHECK(timing_ok && in_lap >= audible - 4 && in_lap <= audible, "lap 1 played %d hits for %d events", in_lap, audible);
}

// Recording: hits played live sound once in their lap, then play from the
// loop on the (swung) grid. A hit just before the loop end quantises to the
// next lap's start and is not doubled there.
static void test_record() {
    Groove g;
    g.init();
    g.loop.init(1);
    g.swing = 0.5f;
    g.record_toggle();  // starts the loop and records
    CHECK(g.clock.running && g.recording, "record from stopped starts the loop");
    BlockOut out;
    const double tpb = (double)g.clock.inc / 4294967296.0;
    // Live hits at lap positions (ticks): near step 2, near odd step 5 (swung
    // to 1200 + 60), and 30 ticks before the loop end (forward to step 0).
    const uint32_t when[3] = {470, 1255, 3810};
    const int pads[3] = {P_KICK, P_SNARE, P_CHAT};
    int live = 0, w = 0;
    std::vector<Hit> lap1;
    while (g.now() < g.loop.len()) {
        g.tick(out);
        for (int i = 0; i < out.nd; i++) lap1.push_back({g.now(), EV_DRUM, out.dpad[i], 0});
        while (w < 3 && g.now() >= when[w]) {
            g.live(EV_DRUM, (uint8_t)pads[w], 100, out);
            live++;
            w++;
        }
    }
    CHECK(lap1.empty(), "a recorded hit played again in its own lap (%zu)", lap1.size());
    CHECK(g.loop.n == 3, "%d events recorded", g.loop.n);
    CHECK(g.loop.ev[0].tick == 0 && g.loop.ev[0].a == P_CHAT, "the late hit is stored at step 0");
    CHECK(g.loop.ev[1].tick == 480 && g.loop.ev[2].tick == 1200, "quantised to steps 2 and 5");
    // Lap 2: the hit at step 0 was heard 30 ticks before: skipped once. Lap 3: all three.
    std::vector<Hit> lap2 = run(g, blocks_for_ticks(g, g.loop.len()));
    int n2 = 0;
    for (const Hit &h : lap2) if (h.at <= 2 * g.loop.len()) n2++;
    CHECK(n2 == 2, "lap 2 played %d (want the two not heard just before)", n2);
    std::vector<Hit> lap3 = run(g, blocks_for_ticks(g, g.loop.len()));
    int n3 = 0, on_time = 0;
    for (const Hit &h : lap3) {
        n3++;
        const uint32_t p = (h.at - 2 * g.loop.len()) % g.loop.len();  // the last block may reach the next lap
        const uint32_t due = h.a == P_CHAT ? 0 : h.a == P_KICK ? 480 : 1200 + 60;
        if (p >= due && p < due + tpb + 1) on_time++;
    }
    CHECK(n3 == 3 && on_time == 3, "lap 3: %d hits, %d on the swung grid", n3, on_time);
    // Undo removes the pass; redo brings it back.
    g.record_toggle();
    CHECK(g.loop.undo() && g.loop.n == 0, "undo of the first pass empties the loop");
    CHECK(g.loop.undo() && g.loop.n == 3, "redo brings the three hits back");
}

// Notes are kept as played (no grid) and released.
static void test_notes_and_capture() {
    Groove g;
    g.init();
    g.loop.init(1);
    g.play();
    BlockOut out;
    bool held[128] = {false};
    // Not recording: play a chord over the running loop, then Capture.
    while (g.now() < 1000) g.tick(out);
    const uint8_t chord[4] = {60, 63, 67, 70};
    for (uint8_t n : chord) { g.live(EV_ON, n, 90, out); held[n] = true; }
    while (g.now() < 2500) g.tick(out);
    for (uint8_t n : chord) { g.live(EV_OFF, n, 0, out); held[n] = false; }
    g.live(EV_DRUM, P_KICK, 100, out);  // at 2500: quantised to step 10 (2400)
    while (g.now() < 3000) g.tick(out);
    CHECK(g.capture(held), "capture while running");
    int ons = 0, offs = 0, drums = 0;
    for (int i = 0; i < g.loop.n; i++) {
        const Ev &e = g.loop.ev[i];
        if (e.type == EV_ON) { ons++; CHECK(std::abs((int)e.tick - 1000) <= 2, "note on at %u", e.tick); }
        if (e.type == EV_OFF) { offs++; CHECK(std::abs((int)e.tick - 2500) <= 2, "note off at %u", e.tick); }
        if (e.type == EV_DRUM) { drums++; CHECK(e.tick == 2400, "captured kick at %u", e.tick); }
    }
    CHECK(ons == 4 && offs == 4 && drums == 1, "captured %d on, %d off, %d drums", ons, offs, drums);
    // Next lap: four ons, four offs, one kick; nothing hangs after Stop.
    std::vector<Hit> lap = run(g, blocks_for_ticks(g, g.loop.len()));
    int on2 = 0, off2 = 0, k2 = 0;
    for (const Hit &h : lap) { on2 += h.type == EV_ON; off2 += h.type == EV_OFF; k2 += h.type == EV_DRUM; }
    CHECK(on2 == 4 && off2 == 4 && k2 == 1, "lap after capture: %d on %d off %d kick", on2, off2, k2);
    // Stopping in the middle of the chord releases it: run into the next
    // lap, past the chord's start.
    const uint32_t lap0 = g.lap_start;
    while (g.lap_start == lap0 || g.now() - g.lap_start < 1500) g.tick(out);
    g.stop(out);
    int released = 0;
    for (int i = 0; i < out.nn; i++) released += out.ntype[i] == EV_OFF;
    CHECK(released == 4, "stop released %d loop notes", released);
}

static void test_loop_insert() {
    Loop l;
    l.init(1);
    const Ev a = {100, EV_DRUM, 0, 100, EVF_GRID}, on = {3000, EV_ON, 60, 90, 0}, off = {3500, EV_OFF, 60, 0, 0};
    l.insert(off); l.insert(a); l.insert(on);
    CHECK(l.ev[0].tick == 100 && l.ev[1].tick == 3000 && l.ev[2].tick == 3500, "insert keeps order");
    const Ev b = {3000, EV_DRUM, 1, 100, EVF_GRID};
    CHECK(l.insert(b) == 2 && l.ev[1].type == EV_ON, "same tick: inserted after the earlier event");
}

static void test_synth() {
    SynthParams sp = {};
    sp.osc = OSC_SAW; sp.mod = 0.0f; sp.detune = 0.0f; sp.cutoff_oct = 10.0f; sp.reso = 0.0f; sp.env_amt = 0.0f;
    sp.a_a = sp.f_a = 0.001f; sp.a_d = sp.f_d = 0.1f; sp.a_s = sp.f_s = 1.0f; sp.a_r = sp.f_r = 0.05f;
    static Synth s;
    s.init();
    s.note_on(69, 100);
    std::vector<float> y;
    for (int b = 0; b < 3000; b++) {
        float out[kBlock];
        s.render(sp, out);
        for (float v : out) y.push_back(v);
    }
    // A saw at 440 Hz: rising zero crossings in the last half second.
    int zc = 0;
    bool finite = true;
    double peak = 0;
    for (size_t i = 24000; i + 1 < y.size(); i++) {
        if (y[i] <= 0 && y[i + 1] > 0) zc++;
        finite = finite && std::isfinite(y[i]);
        peak = std::fmax(peak, std::fabs(y[i]));
    }
    CHECK(finite, "synth output not finite");
    CHECK(std::abs(zc - 220) <= 2, "%d rising zero crossings in 0.5 s, want 220 (440 Hz)", zc);
    CHECK(peak > 0.05 && peak < 0.3, "one voice peak %g", peak);
    // Five notes on four voices: the oldest goes.
    s.init();
    for (int n = 0; n < 5; n++) s.note_on(60 + n, 100);
    bool has60 = false, has64 = false;
    for (int i = 0; i < kSynthVoices; i++) { has60 = has60 || s.v[i].note == 60; has64 = has64 || s.v[i].note == 64; }
    CHECK(!has60 && has64, "voice stealing: the oldest note goes");
    // Release: silent after the release time; the resonant filter stays bounded.
    sp.reso = 1.0f; sp.cutoff_oct = 6.0f; sp.env_amt = 6.0f;
    s.init();
    for (int n = 0; n < 4; n++) s.note_on(48 + 7 * n, 127);
    double rpeak = 0;
    for (int b = 0; b < 6000; b++) {
        if (b == 3000) s.all_off();
        float out[kBlock];
        s.render(sp, out);
        for (float v : out) { finite = finite && std::isfinite(v); if (b < 3000) rpeak = std::fmax(rpeak, std::fabs(v)); else if (b > 4000) CHECK(std::fabs(v) < 1e-4f, "not silent after release"); }
    }
    CHECK(finite && rpeak < 2.0, "resonant chord peak %g", rpeak);
}

// The waves (2026-12-03): each in tune, without DC, bounded; the triangle's
// BLAMP corners alias less than a naive triangle's; each shape level changes
// the wave; LFO DEPTH moves the cutoff; CRUSH holds and rounds.
// Power outside the harmonics of f0 (alias power over total, dB), for x
// of n = 4800 samples (10 Hz bins) with f0 a multiple of 10 Hz, to 20 kHz.
static double alias_db(const std::vector<float> &x, double f0) {
    const int n = (int)x.size();
    double total = 0, alias = 0;
    for (int k = 1; k <= 2000; k++) {
        double re = 0, im = 0;
        const double w = 2.0 * M_PI * k / n;
        for (int i = 0; i < n; i++) { re += x[i] * std::cos(w * i); im -= x[i] * std::sin(w * i); }
        const double pw = re * re + im * im, f = 10.0 * k, h = f / f0;
        total += pw;
        if (std::fabs(h - std::round(h)) * f0 > 15.0) alias += pw;
    }
    return 10.0 * std::log10(alias / total + 1e-30);
}
static std::vector<float> wave(int osc, float mod, float lfo, double f0, int n) {
    SynthParams sp = {};
    sp.osc = osc; sp.mod = mod; sp.lfo = lfo;
    const float dt = (float)(f0 / kSampleRate);
    const OscShape s = osc_shape(sp, dt);
    std::vector<float> y;
    float p = 0.0f, x[kBlock];
    while ((int)y.size() < n) { osc_block(s, p, dt, 1.0f / dt, x); y.insert(y.end(), x, x + kBlock); }
    y.resize(n);
    return y;
}
static void test_waves() {
    for (int osc = 0; osc < NUM_OSC; osc++)
        for (float mod : {0.0f, 1.0f}) {
            const std::vector<float> y = wave(osc, mod, 0.3f, 440.0, 48000);
            int zc = 0;
            double mean = 0, peak = 0;
            for (int i = 0; i + 1 < 48000; i++) {
                zc += y[i] <= 0 && y[i + 1] > 0;
                mean += y[i];
                peak = std::fmax(peak, std::fabs(y[i]));
            }
            mean /= 48000;
            // a phase-modulated sine and the shifted saws cross zero more than once a cycle: in tune is checked at mod 0
            if (mod == 0.0f) CHECK(std::abs(zc - 440) <= 1, "%s: %d rising zero crossings in 1 s, want 440", kOscNames[osc], zc);
            // a narrow zero-mean pulse sits at 2w - 2 and 2w: down to -1.84 at w = 0.08 (as before 2026-12-03)
            const double most = osc == OSC_PULSE ? 1.9 : 1.1;
            CHECK(std::fabs(mean) < 0.01 && peak < most && peak > 0.5, "%s mod %g: mean %.4f, peak %.3f", kOscNames[osc], mod, mean, peak);
        }
    // the triangle's corners (symmetric and skewed) against a naive triangle, at 2090 Hz
    for (float lfo : {0.0f, -0.71f}) {  // mod 1: peak at 0.5, and at 0.5 - 0.42 * 0.71 = 0.2
        const std::vector<float> y = wave(OSC_TRI, 1.0f, lfo, 2090.0, 4800);
        SynthParams sp = {};
        sp.osc = OSC_TRI; sp.mod = 1.0f; sp.lfo = lfo;
        const OscShape s = osc_shape(sp, 2090.0f / kSampleRate);
        std::vector<float> nv(4800);
        for (int i = 0; i < 4800; i++) {
            const double q = std::fmod(i * 2090.0 / kSampleRate, 1.0);
            nv[i] = (float)(q < s.w ? -1.0 + 2.0 * q / s.w : 1.0 - 2.0 * (q - s.w) / (1.0 - s.w));
        }
        const double a = alias_db(y, 2090.0), b = alias_db(nv, 2090.0);
        std::printf("info: triangle peak at %.2f, 2090 Hz: aliasing %.1f dB (naive %.1f dB)\n", s.w, a, b);
        CHECK(a < b - 15.0, "triangle corners: %.1f dB, naive %.1f dB", a, b);
    }
    // each wave's shape level changes it (LFO at the top)
    for (int osc = 0; osc < NUM_OSC; osc++) {
        const std::vector<float> y0 = wave(osc, 0.0f, 1.0f, 220.0, 4800), y1 = wave(osc, 1.0f, 1.0f, 220.0, 4800);
        double d = 0;
        for (int i = 0; i < 4800; i++) d += (y1[i] - y0[i]) * (y1[i] - y0[i]);
        CHECK(std::sqrt(d / 4800) > 0.2, "%s: the shape level changes the wave by rms %.3f only", kOscNames[osc], std::sqrt(d / 4800));
    }
    // LFO DEPTH: the LFO at -1 and +1 moves a 640 Hz cutoff three octaves either way
    double rms[2];
    for (int k = 0; k < 2; k++) {
        SynthParams sp = {};
        sp.osc = OSC_SAW; sp.cutoff_oct = 5.0f; sp.lfo_cut = 3.0f; sp.lfo = k ? 1.0f : -1.0f;
        sp.a_a = sp.f_a = 0.001f; sp.a_d = sp.f_d = 0.1f; sp.a_s = sp.f_s = 1.0f; sp.a_r = sp.f_r = 0.05f;
        static Synth s;
        s.init();
        s.note_on(60, 100);
        double e = 0;
        for (int b = 0; b < 600; b++) {
            float out[kBlock];
            s.render(sp, out);
            if (b >= 300) for (float v : out) e += v * v;
        }
        rms[k] = std::sqrt(e / (300.0 * kBlock));
    }
    CHECK(rms[1] > 2.0 * rms[0], "LFO DEPTH: rms %.4f at the LFO's top, %.4f at its bottom", rms[1], rms[0]);
    // CRUSH: 0 leaves the signal; 1 holds each value for 22-23 samples (2^4.5),
    // on a 1/16 grid. Noise, so that the held values differ: then every
    // change comes a hold or more after the last one.
    static Synth s;
    s.init();
    std::vector<float> x(4800), z;
    uint32_t r = 12345;
    for (int i = 0; i < 4800; i++) { r = r * 1664525u + 1013904223u; x[i] = 1.2f * ((float)(r >> 8) / 16777216.0f - 0.5f); }
    z = x;
    for (int i = 0; i < 4800; i += kBlock) s.crush(0.0f, &z[i]);
    CHECK(z == x, "CRUSH 0 changed the signal");
    for (int i = 0; i < 4800; i += kBlock) s.crush(1.0f, &z[i]);
    int changes = 0, last = -1, closest = 1 << 30;
    bool grid = true;
    for (int i = 1; i < 4800; i++) {
        grid = grid && std::fabs(z[i] * 16.0f - std::round(z[i] * 16.0f)) < 1e-4f;
        if (z[i] == z[i - 1]) continue;
        if (last >= 0) closest = std::min(closest, i - last);
        last = i;
        changes++;
    }
    CHECK(grid && closest >= 22 && changes > 4800 / 26, "CRUSH 1: on the 1/16 grid %d, %d changes, closest %d samples apart", grid,
          changes, closest);
}

static void test_drums() {
    static int16_t mem[200000];
    Kit &k = kit();
    CHECK(builtin_total() <= 200000, "built-in kit size %d", builtin_total());
    kit_init(k, mem);
    Drums d;
    d.init();
    float gg[NUM_DRUM_GROUPS] = {1, 1, 1, 1};
    d.trigger(k, P_OHAT, 127);
    float dl[kBlock], dr[kBlock], sl[kBlock], sr[kBlock];
    d.render(gg, 0.5f, dl, dr, sl, sr);
    CHECK(d.v[P_OHAT].on, "open hat sounding");
    d.trigger(k, P_CHAT, 100);
    CHECK(!d.v[P_OHAT].on, "closed hat chokes the open hat");
    // Every pad plays its built-in sound and stops by itself.
    for (int p = 0; p < kNumPads; p++) d.trigger(k, p, 100);
    double peak = 0;
    bool finite = true;
    for (int b = 0; b < 3000; b++) {
        d.render(gg, 0.5f, dl, dr, sl, sr);
        for (int i = 0; i < kBlock; i++) {
            finite = finite && std::isfinite(dl[i]) && std::isfinite(dr[i]);
            peak = std::fmax(peak, std::fabs(dl[i]));
            CHECK(std::fabs(sl[i] - 0.5f * dl[i]) < 1e-6f, "send is the send amount of the dry");
        }
    }
    int on = 0;
    for (int p = 0; p < kNumPads; p++) on += d.v[p].on;
    CHECK(finite && on == 0 && peak > 0.3, "drums: %d still on, peak %g", on, peak);
    // Publication flips the slot; a playing voice keeps its copy.
    static int16_t other[100];
    for (int i = 0; i < 100; i++) other[i] = 1000;
    d.trigger(k, P_KICK, 100);
    const int16_t *before = d.v[P_KICK].data;
    const GrainSource s = {other, 100, 1.0f};
    kit_publish(k, P_KICK, s);
    CHECK(d.v[P_KICK].data == before && kit_source(k, P_KICK).data == other, "publish under a playing voice");
}

// The BEAT page on the sequencer: DENSITY 0 plays the fixed strokes only,
// 1/2 the drawn pattern, 1 every stroke; EVOLVE 0 repeats a lap exactly, 1
// redraws; GHOSTS -1 silences the ghosts; ACCENT sets the accents'
// velocity; HAT SWING delays the hats and percussion, not the kick.
static void test_beat() {
    static Groove g;
    g.init();
    g.generate(0, false);  // bruk
    g.swing = 0.0f;
    g.drunk = 0.0f;
    // the ranks: the skeleton (255), the written loop (128 and more), every stroke
    int skel = 0, centre = 0, all = 0, ghost_centre = 0;
    for (int i = 0; i < g.loop.n; i++) {
        const Ev &e = g.loop.ev[i];
        if (e.type != EV_DRUM) continue;
        CHECK((e.flags & EVF_GEN) && e.vel >= 1, "a generated stroke without a rank");
        all++;
        skel += e.vel == 255;
        centre += e.vel >= 128;
        ghost_centre += e.vel >= 128 && (e.flags & EVF_GHOST);
    }
    // DENSITY: what plays at one setting plays at every higher one (EVOLVE 0)
    {
        bool nested = true;
        for (int k = 0; k < 20; k++) {
            for (int i = 0; i < g.loop.n; i++) {
                g.density = k / 20.0f;
                const bool lo = g.plays(g.loop.ev[i]);
                g.density = (k + 1) / 20.0f;
                nested = nested && (!lo || g.plays(g.loop.ev[i]));
            }
        }
        CHECK(nested, "DENSITY: a stroke that plays stops playing at a higher setting");
    }
    const uint32_t len = g.loop.len();
    BlockOut out;
    auto lap = [&](std::vector<Hit> &hits) {
        g.stop(out);
        g.play();
        hits = run(g, blocks_for_ticks(g, len - 60));
    };
    auto drums = [](const std::vector<Hit> &h) { int n = 0; for (const Hit &x : h) n += x.type == EV_DRUM; return n; };
    std::vector<Hit> h;
    g.density = 0.0f; lap(h); const int n0 = drums(h);
    g.density = 0.5f; lap(h); const int n5 = drums(h);
    g.density = 1.0f; lap(h); const int n1 = drums(h);
    g.density = 0.75f; lap(h); const int n75 = drums(h);
    std::printf("info: bruk, one lap: %d skeleton, %d at the centre, %d in all; DENSITY 0/0.5/0.75/1: %d %d %d %d hits\n",
                skel, centre, all, n0, n5, n75, n1);
    CHECK(n0 == skel && n5 == centre && n1 == all, "DENSITY 0, 1/2, 1: %d %d %d", n0, n5, n1);
    CHECK(n75 > n5 + 20 && n75 < n1 && n0 < n5 - 40, "DENSITY 3/4 well above the centre (%d), 0 well below", n75);
    // EVOLVE at the centre (where it did nothing before 2026-12-03): two laps
    g.density = 0.5f;
    auto two_laps = [&](float ev, std::vector<Hit> &a, std::vector<Hit> &b) {  // one run, split by lap
        g.evolve = ev;
        g.stop(out);
        g.play();
        const std::vector<Hit> all = run(g, blocks_for_ticks(g, 2 * len + 100));
        a.clear();
        b.clear();
        for (const Hit &x : all) {
            if (x.at < len) a.push_back(x);
            else if (x.at < 2 * len) b.push_back(x);
        }
    };
    auto pattern = [&](const std::vector<Hit> &v) {
        std::vector<uint32_t> p;
        for (const Hit &x : v)
            if (x.type == EV_DRUM) p.push_back(((x.at % len) / 8) * kNumPads + (uint32_t)x.a);
        std::sort(p.begin(), p.end());
        return p;
    };
    std::vector<Hit> a, b;
    two_laps(0.0f, a, b);
    CHECK(pattern(a) == pattern(b), "EVOLVE 0: the laps are the same");
    int differ = 0;
    for (int k = 0; k < 4; k++) { two_laps(0.5f, a, b); differ += pattern(a) != pattern(b); }
    CHECK(differ == 4, "EVOLVE 1/2 at the centre: %d of 4 lap pairs differ", differ);
    g.evolve = 0.0f;
    // GHOSTS, ACCENT
    g.density = 0.5f;
    g.ghosts = -1.0f; lap(h);
    CHECK(drums(h) == centre - ghost_centre, "GHOSTS -1: %d hits, want %d", drums(h), centre - ghost_centre);
    g.ghosts = 0.0f;
    for (float acc : {-1.0f, 0.0f, 1.0f}) {
        g.accent = acc;
        lap(h);
        const int want = acc < 0 ? kVelHit : acc > 0 ? 127 : kVelAccent;
        int got = -1;
        for (const Hit &x : h) if (x.type == EV_DRUM && x.a == P_KICK && x.at < 10) got = x.vel;  // the X on step 1
        CHECK(got == want, "ACCENT %g: the first kick at %d, want %d", acc, got, want);
    }
    g.accent = 0.0f;
    // HAT SWING 1 with SWING 0: a hat on an odd step half a step late, the kick on step 4 on time
    g.hat_swing = 1.0f;
    lap(h);
    const uint32_t blk = (uint32_t)std::ceil((double)g.clock.inc / 4294967296.0) + 1;
    bool hat_late = false, kick_on_time = false;
    for (const Hit &x : h) {
        if (x.type != EV_DRUM) continue;
        if (x.a == P_CHAT9 && x.at >= 240 + 120 && x.at <= 240 + 120 + blk) hat_late = true;  // step 2 ('g')
        if (x.a == P_KICK && x.at >= 3 * 240 && x.at <= 3 * 240 + blk) kick_on_time = true;   // step 4 ('x')
    }
    CHECK(hat_late && kick_on_time, "HAT SWING: hat late %d, kick on time %d", hat_late, kick_on_time);
    g.hat_swing = 0.0f;
}

// The beat repeat: the window's drums over and over while the chords play
// on; on release the loop goes on where it would have been. Scenes: a
// recall waits for the next bar line.
static void test_repeat_scenes() {
    static Groove g;
    g.init();
    g.generate(kStyleBrokenBeat, false);
    g.swing = 0.0f;
    g.drunk = 0.0f;
    const Ev note = {2400, EV_ON, 60, 100, 0};
    g.loop.insert(note);
    BlockOut out;
    g.play();
    std::vector<Hit> h = run(g, blocks_for_ticks(g, 2000));
    g.repeat_start(kPPQ);  // a quarter: [1920, 2880) of the lap
    CHECK(g.rep_len == (uint32_t)kPPQ && g.rep_ws == 1920, "repeat window at %u", g.rep_ws);
    const uint32_t anchor = g.rep_anchor;
    h = run(g, blocks_for_ticks(g, 3 * kPPQ + 100));
    std::vector<uint32_t> w[3];
    int notes = 0;
    for (const Hit &x : h) {
        if (x.type == EV_ON && x.a == 60) notes++;
        if (x.type != EV_DRUM || x.at < anchor + kPPQ) continue;  // the first window began before the press
        const uint32_t j = (x.at - anchor) / kPPQ;
        if (j < 3) w[j].push_back(((x.at - anchor) % kPPQ) / 4 * kNumPads + (uint32_t)x.a);
    }
    int expect = 0;  // the loop's audible drums in the window
    for (int i = 0; i < g.loop.n; i++) {
        const Ev &e = g.loop.ev[i];
        expect += e.type == EV_DRUM && e.tick >= 1920 && e.tick < 2880 && g.plays(e) && g.shaped_vel(e) > 0;
    }
    CHECK(!w[1].empty() && w[1] == w[2] && (int)w[1].size() == expect, "repeat: windows of %d and %d hits, want %d",
          (int)w[1].size(), (int)w[2].size(), expect);
    CHECK(notes == 1, "the chords play on through the repeat (%d)", notes);
    g.repeat_stop();
    const uint32_t lap0 = g.lap_start;
    h = run(g, blocks_for_ticks(g, 600));
    bool in_place = true;
    int after = 0;
    for (const Hit &x : h) {
        if (x.type != EV_DRUM) continue;
        after++;
        const uint32_t p = (x.at - lap0) % g.loop.len();
        bool found = false;
        for (int i = 0; i < g.loop.n; i++)
            found = found || (g.loop.ev[i].a == x.a && p >= g.loop.ev[i].tick && p <= g.loop.ev[i].tick + 2u);
        in_place = in_place && found;
    }
    CHECK(after > 0 && in_place, "after the repeat the loop plays from its own place (%d hits)", after);
    // scenes
    g.stop(out);
    g.init();
    g.generate(0, false);
    const int n0 = g.loop.n;
    g.scene_store(0);
    g.generate(10, false);
    const int n10 = g.loop.n;
    CHECK(n0 != n10, "two different loops (%d, %d)", n0, n10);
    g.play();
    run(g, blocks_for_ticks(g, 1000));
    CHECK(g.scene_recall(0, out) && g.pending_scene == 0, "recall pending");
    run(g, blocks_for_ticks(g, kBarTicks - 1000 - 20));
    CHECK(g.loop.n == n10 && g.pending_scene == 0, "not before the bar line");
    h = run(g, blocks_for_ticks(g, 60));
    CHECK(g.loop.n == n0 && g.pending_scene == -1 && g.style == 0, "swapped at the bar line");
    bool kick = false;
    for (const Hit &x : h) kick = kick || (x.type == EV_DRUM && x.a == P_KICK && x.at >= (uint32_t)kBarTicks);
    CHECK(kick, "the scene's first kick plays on the bar line");
    CHECK(g.loop.undo() && g.loop.n == n10, "Undo brings back the loop before the recall");
    CHECK(!g.scene_recall(3, out), "an empty scene recalls nothing");
}

// Drum tune and decay: rate 2 reads every other sample, 1/2 interpolates
// (exact on a ramp), the file's own rate counts, decay scales by dk^n.
static void test_drum_tune() {
    static int16_t ramp[1000];
    for (int i = 0; i < 1000; i++) ramp[i] = (int16_t)(i * 30);
    Kit &k = kit();
    const GrainSource s = {ramp, 1000, 1.0f};
    kit_publish(k, P_KICK, s);
    Drums d;
    d.init();
    float gg[NUM_DRUM_GROUPS] = {1, 1, 1, 1};
    float dl[kBlock], dr[kBlock], sl[kBlock], sr[kBlock];
    auto length = [&](float rate, float dk, float ratio, std::vector<float> &y) {
        const GrainSource s2 = {ramp, 1000, ratio};
        kit_publish(k, P_KICK, s2);
        d.trigger(k, P_KICK, 127, rate, dk);
        y.clear();
        for (int b = 0; b < 400 && d.v[P_KICK].on; b++) {
            d.render(gg, 0.0f, dl, dr, sl, sr);
            for (int i = 0; i < kBlock; i++) y.push_back(dl[i] + dr[i]);
        }
        int n = (int)y.size();
        while (n > 0 && y[n - 1] == 0.0f) n--;
        return n;
    };
    std::vector<float> y1, y2, yh, yr, yd;
    const int n1 = length(1.0f, 1.0f, 1.0f, y1), n2 = length(2.0f, 1.0f, 1.0f, y2), nh = length(0.5f, 1.0f, 1.0f, yh);
    const int nr = length(1.0f, 1.0f, 44100.0f / 48000.0f, yr);
    length(1.0f, 0.999f, 1.0f, yd);
    std::printf("info: drum lengths at rate 1, 2, 1/2, 44.1 kHz file: %d %d %d %d samples\n", n1, n2, nh, nr);
    CHECK(n1 >= 999 && n1 <= 1000, "rate 1: %d samples", n1);
    CHECK(n2 >= 498 && n2 <= 500, "rate 2: %d samples", n2);
    CHECK(nh >= 1996 && nh <= 1999, "rate 1/2: %d samples", nh);
    CHECK(nr >= 1084 && nr <= 1089, "a 44.1 kHz file at 48 kHz: %d samples", nr);
    double e2 = 0, eh = 0, ed = 0;
    const double g1 = y1[100] / ramp[100];  // the gain: output per input unit
    for (int i = 1; i < 400; i++) {
        e2 = std::fmax(e2, std::fabs(y2[i] - g1 * ramp[2 * i]));
        eh = std::fmax(eh, std::fabs(yh[i] - g1 * 0.5 * (ramp[i / 2] + ramp[(i + 1) / 2])));
        ed = std::fmax(ed, std::fabs(yd[i] - g1 * ramp[i] * std::pow(0.999, i)) / (g1 * 30000.0));
    }
    CHECK(e2 < 1e-6 && eh < 1e-4 && ed < 1e-4, "tune and decay values: %.1e %.1e %.1e", e2, eh, ed);
    d.trigger(k, P_KICK, 127, 1.0f, 1.0f);
    CHECK(d.v[P_KICK].inc == kRateOne && d.v[P_KICK].dk == 1.0f, "centre: the plain copy path");
}

// The controller: pot mode 4 is the BEAT page; the PERFORM pads (ch 13 top,
// ch 12 bottom) act while held, scenes store with the upper button right of the pads.
static void test_perform_ctl() {
    static GrooveCtl c;
    c.init();
    GrooveBus &b = gbus_groove();
    c.tick();
    CHECK(c.g.density == 0.5f && b.drum_rate[G_KICK] == 1.0f && b.drum_dk[G_HATS] == 1.0f, "BEAT page at power-on");
    CHECK(b.drum_send == 0.0f, "drums dry at power-on");
    c.midi(0xB0, 81, 64);   // knob 1 picks up at the centre...
    c.midi(0xB0, 81, 127);  // ...and goes to the top
    c.midi(0xB0, 88, 127);  // HAT DECAY: needs a pickup first
    c.tick();
    CHECK(c.page == GV_BEAT && c.g.density == 1.0f, "pot mode 4 knob 1 = DENSITY (%g)", c.g.density);
    c.midi(0x9C, 60, 100);  // top pad 1: BUSY
    c.tick();
    CHECK(c.g.density_hold == kBusy, "BUSY held");
    c.midi(0x8C, 60, 0);
    c.tick();
    CHECK(c.g.density_hold < 0.0f, "BUSY released");
    c.midi(0x9C, 71, 100);  // top pad 7: KILL KICK
    c.tick();
    CHECK(b.group_gain[G_KICK] == 0.0f && b.group_gain[G_SNARE] > 0.0f, "KILL KICK held");
    c.midi(0x9C, 71, 0);    // note on, velocity 0: up
    c.tick();
    CHECK(b.group_gain[G_KICK] > 0.0f, "KILL KICK released");
    c.midi(0x9B, 72, 100);  // bottom pad 8: KILL CHORDS
    c.tick();
    CHECK(b.chords_gain == 0.0f, "KILL CHORDS held");
    c.midi(0x8B, 72, 0);
    c.g.generate(kStyleBrokenBeat, false);
    c.g.play();
    for (int i = 0; i < 300; i++) c.tick();
    c.midi(0x9C, 64, 100);  // top pad 3: REPEAT 1/4
    c.tick();
    CHECK(c.g.rep_len == (uint32_t)kPPQ, "REPEAT 1/4 held");
    c.midi(0x9C, 67, 100);  // and pad 5: 1/16 takes over
    c.tick();
    CHECK(c.g.rep_len == (uint32_t)kPPQ / 4, "REPEAT 1/16 over 1/4");
    c.midi(0x8C, 67, 0);
    c.tick();
    CHECK(c.g.rep_len == (uint32_t)kPPQ, "back to 1/4 while it is held");
    c.midi(0x8C, 64, 0);
    c.tick();
    CHECK(c.g.rep_len == 0, "REPEAT off");
    c.midi(0xBF, 104, 127);  // upper button right of the pads + bottom pad 2: store scene 2
    c.midi(0x9B, 62, 100);
    c.midi(0xBF, 104, 0);
    c.tick();
    CHECK(g_scenes[1].used && g_scenes[1].n == c.g.loop.n, "scene 2 stored");
    c.midi(0x9B, 62, 100);  // recall: waits for the bar line
    c.tick();
    CHECK(c.g.pending_scene == 1, "scene 2 recall pending");
    const int n_before = c.g.loop.n;
    c.midi(0x9B, 67, 100);  // bottom pad 5: VARIATION
    c.tick();
    CHECK(c.g.style == kStyleBrokenBeat && c.g.loop.has_bak && n_before > 0, "VARIATION redraws the style");
    // FILL: snare strokes, rising
    c.midi(0x9C, 69, 100);  // top pad 6
    int snares = 0, last_v = 0;
    bool rising = true;
    for (int i = 0; i < 400; i++) {
        c.tick();
        for (int j = 0; j < b.out.nd; j++)
            if (b.out.dpad[j] == P_SNARE && b.out.dvel[j] >= 40 && c.perf_top[PT_FILL]) {
                rising = rising && b.out.dvel[j] >= last_v;
                last_v = b.out.dvel[j];
                snares++;
            }
    }
    c.midi(0x8C, 69, 0);
    c.tick();
    CHECK(snares >= 2 && rising, "FILL: %d rising snare strokes", snares);
}

// ---- the PROGRESSION page (groove_prog.h)

static int pc_mask(const uint8_t *n, int cnt) {
    int m = 0;
    for (int i = 0; i < cnt; i++) m |= 1 << (n[i] % 12);
    return m;
}
// The pitch classes of chord (root pc, q) at colour co, its first nv tones.
static int tone_mask(int root, int q, int co, int nv) {
    int m = 0, n = 0;
    for (int i = 0; i < kProgTones && n < nv; i++) {
        const int x = kQTones[q][co][i];
        if (x >= 0) { m |= 1 << ((root + x) % 12); n++; }
    }
    return m;
}
static int mask_of(std::initializer_list<int> pcs) { int m = 0; for (int p : pcs) m |= 1 << (p % 12); return m; }
static int popcount12(int m) { int c = 0; for (int i = 0; i < 12; i++) c += (m >> i) & 1; return c; }

// The tables: distinct pitch classes, the right sizes and orders, each
// quality's ninths, thirteenths and fourths inside its scale, the jazz
// demo's voicings among the progressions, substitutes sharing tones.
static void test_prog_theory() {
    // the scales: ionian, lydian, dorian, mixolydian, altered, lydian dominant, mixolydian (sus), locrian
    const int scale[NUM_QUALITIES] = {mask_of({0, 2, 4, 5, 7, 9, 11}), mask_of({0, 2, 4, 6, 7, 9, 11}), mask_of({0, 2, 3, 5, 7, 9, 10}),
                                      mask_of({0, 2, 4, 5, 7, 9, 10}), mask_of({0, 1, 3, 4, 6, 8, 10}), mask_of({0, 2, 4, 6, 7, 9, 10}),
                                      mask_of({0, 2, 4, 5, 7, 9, 10}), mask_of({0, 1, 3, 5, 6, 8, 10})};
    for (int q = 0; q < NUM_QUALITIES; q++) {
        for (int co = 0; co < NUM_COLOURS; co++) {
            int n = 0;
            for (int i = 0; i < kProgTones; i++) n += kQTones[q][co][i] >= 0;
            const int m = tone_mask(0, q, co, kProgTones);
            CHECK(popcount12(m) == n, "quality %d colour %d: pitch classes repeat", q, co);
            CHECK(n == (co == CO_TRIADS ? 3 : 4), "quality %d colour %d: %d tones", q, co, n);
            if (co >= CO_SEVENTHS) {  // the 3rd (or the sus 4th) first, the 7th second
                const int t0 = kQTones[q][co][0], t1 = kQTones[q][co][1];
                CHECK((t0 == 3 || t0 == 4 || t0 == 5) && (t1 == 10 || t1 == 11), "quality %d colour %d: guide tones first", q, co);
            }
            if (co >= CO_NINTHS) CHECK((m & ~scale[q]) == 0, "quality %d colour %d: a tone outside its scale", q, co);
        }
        int f = 0;
        for (int i = 0; i < kProgTones; i++) f |= 1 << (kQFourths[q][i] % 12);
        CHECK(popcount12(f) == 4 && (f & ~scale[q]) == 0, "quality %d: fourths outside its scale", q);
    }
    // the jazz demo's progressions (2026-12-04), as its voicings' pitch classes
    struct Want { int prog, slot, co; std::initializer_list<int> pcs; };
    const Want want[] = {
        {1, 0, CO_NINTHS, {5, 9, 0, 4}},  {1, 1, CO_THIRTEENTHS, {5, 9, 11, 4}}, {1, 2, CO_NINTHS, {4, 7, 11, 2}},  // Dm9 G13 Cmaj9
        {1, 3, CO_NINTHS, {5, 7, 10, 1}},                                                                          // A7alt
        {2, 0, CO_NINTHS, {10, 2, 3, 7}}, {2, 1, CO_NINTHS, {8, 0, 3, 7}}, {2, 2, CO_THIRTEENTHS, {8, 0, 2, 7}},   // Cm9 Fm9 Bb13
        {2, 3, CO_NINTHS, {7, 10, 2, 5}},                                                                          // Ebmaj9
        {3, 0, CO_THIRTEENTHS, {9, 11, 4, 7}}, {3, 1, CO_NINTHS, {7, 11, 2, 6}}, {3, 2, CO_NINTHS, {5, 9, 0, 4}},  // Fmaj9#11 Em9 Dm9
        {4, 0, CO_NINTHS, {7, 10, 2, 5}}, {4, 2, CO_THIRTEENTHS, {5, 7, 11, 3}},                                    // Ebmaj9, Db9#11
        {4, 3, CO_NINTHS, {3, 7, 10, 2}},                                                                          // Cm9
        // 9-11 (2026-12-13), spelled by hand: A E G B, E B D G, C F A E; A E G C, G D F# B, G# D F C, C G B E; Ab Eb G C
        {9, 0, CO_THIRTEENTHS, {9, 4, 7, 11}}, {9, 1, CO_NINTHS, {4, 11, 2, 7}}, {9, 3, CO_THIRTEENTHS, {0, 5, 9, 4}},  // Fmaj9#11 Cmaj9 G13sus
        {10, 0, CO_NINTHS, {9, 4, 7, 0}}, {10, 1, CO_NINTHS, {7, 2, 6, 11}}, {10, 2, CO_NINTHS, {8, 2, 5, 0}},      // Fmaj9 Em9 E7alt
        {10, 3, CO_NINTHS, {0, 7, 11, 4}}, {11, 1, CO_NINTHS, {9, 4, 7, 0}}, {11, 3, CO_NINTHS, {8, 3, 7, 0}},      // Am9; Fmaj9 Fm9
    };
    for (const Want &w : want) {
        const ProgChord c = kProgs[w.prog - 1][w.slot];
        CHECK(tone_mask(c.root, c.q, w.co, kProgTones) == mask_of(w.pcs), "progression %d chord %d: not the demo's", w.prog,
              w.slot + 1);
    }
    // substitutes share at least two tones (at SEVENTHS) and change the chord
    for (int q = 0; q < NUM_QUALITIES; q++) {
        const ProgChord c = {0, (uint8_t)q}, s = prog_sub(c);
        const int shared = popcount12(tone_mask(c.root, c.q, CO_SEVENTHS, 4) & tone_mask(s.root, s.q, CO_SEVENTHS, 4));
        CHECK(!prog_same(c, s) && shared >= 2, "quality %d: its substitute shares %d tones", q, shared);
    }
}

// Every voicing: as many notes as it should have, strictly ascending, the
// chord's first nv tones by priority, priorities 0..cnt-1, and its shape:
// close spans under an octave; drop 2 is close with the second-highest note
// an octave down; spread has the root under a close upper part; fourths
// keep the stack's intervals; the mean (spread: of the upper part) within
// the window. Close voicings move least: a brute force over every close
// voicing in the window finds none that moves less from the last.
static void test_prog_voicer() {
    uint32_t h = 12345;
    int checked = 0, worse = 0;
    Voicing prev;
    prev.cnt = 0;
    for (int trial = 0; trial < 6000; trial++) {
        h = hash32(h, (uint32_t)trial);
        const ProgChord c = {(int8_t)(h % 12), (uint8_t)((h >> 4) % NUM_QUALITIES)};
        const int co = (h >> 8) % NUM_COLOURS, vo = (h >> 10) % NUM_VOICINGS, centre = 48 + (int)((h >> 12) % 25);
        const int nv = 2 + (int)((h >> 20) % 3);
        if ((h >> 24) % 7 == 0) prev.cnt = 0;  // now and then, nothing before
        const Voicing v = prog_voice(c, co, vo, centre, nv, prev);
        bool ok = v.cnt >= 1 && v.cnt <= kProgTones;
        for (int i = 1; i < v.cnt; i++) ok = ok && v.n[i] > v.n[i - 1];
        int seen = 0;
        for (int i = 0; i < v.cnt; i++) seen |= 1 << v.t[i];
        ok = ok && seen == (1 << v.cnt) - 1;
        int sum = 0;
        for (int i = 0; i < v.cnt; i++) sum += v.n[i];
        if (vo == VO_CLOSE || vo == VO_DROP2) {
            const int nt = co == CO_TRIADS ? (nv < 3 ? nv : 3) : nv;
            ok = ok && v.cnt == nt && pc_mask(v.n, v.cnt) == tone_mask(c.root, c.q, co, nv);
            ok = ok && sum >= v.cnt * (centre - kProgWindow) && sum < v.cnt * (centre + kProgWindow);
            if (vo == VO_CLOSE || v.cnt < 3) ok = ok && v.n[v.cnt - 1] - v.n[0] < 12;
            else {  // the lowest note an octave up: a close voicing, in which it is the second-highest
                uint8_t u[kProgTones];
                for (int i = 1; i < v.cnt; i++) u[i - 1] = v.n[i];
                u[v.cnt - 1] = (uint8_t)(v.n[0] + 12);
                std::sort(u, u + v.cnt);
                ok = ok && u[v.cnt - 1] - u[0] < 12 && u[v.cnt - 2] == v.n[0] + 12;
            }
        } else if (vo == VO_SPREAD) {
            ok = ok && v.n[0] % 12 == c.root && v.t[0] == 0 && v.cnt <= nv;
            int us = 0;
            for (int i = 1; i < v.cnt; i++) us += v.n[i];
            const int nu = v.cnt - 1;
            ok = ok && nu >= 1 && v.n[v.cnt - 1] - v.n[1] < 12 && us >= nu * (centre - kProgWindow) && us < nu * (centre + kProgWindow);
            ok = ok && (pc_mask(v.n + 1, nu) & ~tone_mask(c.root, c.q, co, kProgTones)) == 0 && !((pc_mask(v.n + 1, nu) >> c.root) & 1);
        } else {
            int key[kProgTones];
            for (int i = 0; i < nv; i++) key[i] = kQFourths[c.q][i];
            std::sort(key, key + nv);
            ok = ok && v.cnt == nv && sum >= v.cnt * (centre - kProgWindow) && sum < v.cnt * (centre + kProgWindow);
            for (int i = 1; i < v.cnt; i++) ok = ok && v.n[i] - v.n[i - 1] == key[i] - key[i - 1];
            ok = ok && (v.n[0] - c.root - key[0]) % 12 == 0;
        }
        CHECK(ok, "voicing: chord %d/%d colour %d voicing %d centre %d nv %d", c.root, c.q, co, vo, centre, nv);
        if (vo == VO_CLOSE && prev.cnt > 0 && ok) {  // brute force: one note per pitch class, in reach of the window
            int pcs[kProgTones], np = 0;
            for (int i = 0; i < v.cnt; i++) pcs[np++] = v.n[i] % 12;
            int best = 1 << 30;
            int idx[kProgTones] = {0, 0, 0, 0};
            const int lo = centre - 24;
            while (true) {
                uint8_t w[kProgTones];
                for (int i = 0; i < np; i++) w[i] = (uint8_t)(lo + ((pcs[i] - lo) % 12 + 12) % 12 + 12 * idx[i]);
                std::sort(w, w + np);
                int s = 0;
                for (int i = 0; i < np; i++) s += w[i];
                if (w[np - 1] - w[0] < 12 && s >= np * (centre - kProgWindow) && s < np * (centre + kProgWindow)) {
                    Voicing x;
                    x.cnt = np;
                    for (int i = 0; i < np; i++) { x.n[i] = w[i]; x.t[i] = 0; }
                    const int m = prog_motion(prev, x, centre);
                    if (m < best) best = m;
                }
                int k = 0;  // the next combination of octaves
                while (k < np && ++idx[k] == 4) idx[k++] = 0;
                if (k == np) break;
            }
            checked++;
            if (prog_motion(prev, v, centre) > best) worse++;
        }
        prev = v;
    }
    CHECK(checked > 500 && worse == 0, "close voicings: %d of %d move more than the least possible", worse, checked);
    std::printf("info: close voicings checked against a brute force: %d\n", checked);
    // ii-V-I in C at NINTHS, close around 60: the rootless voicings lead by at most 2 semitones a voice
    prev.cnt = 0;
    const Voicing a = prog_voice({2, Q_MIN7}, CO_NINTHS, VO_CLOSE, 60, 4, prev);
    const Voicing b = prog_voice({7, Q_DOM7}, CO_NINTHS, VO_CLOSE, 60, 4, a), c = prog_voice({0, Q_MAJ7}, CO_NINTHS, VO_CLOSE, 60, 4, b);
    int most = 0;
    for (int i = 0; i < 4; i++) {
        most = std::max(most, std::abs(b.n[i] - a.n[i]));
        most = std::max(most, std::abs(c.n[i] - b.n[i]));
    }
    CHECK(most <= 2, "ii-V-I at ninths: a voice moved %d semitones", most);
    std::printf("info: Dm9 %d %d %d %d, G9 %d %d %d %d, Cmaj9 %d %d %d %d\n", a.n[0], a.n[1], a.n[2], a.n[3], b.n[0], b.n[1], b.n[2],
                b.n[3], c.n[0], c.n[1], c.n[2], c.n[3]);
}

// WANDER: each cycle tonic - tonic or subdominant - subdominant - dominant
// from the diatonic pools at VARIATION 0, never a chord twice in a row, and
// it wanders (many different cycles); at VARIATION 1 chromatic chords and
// secondary dominants appear. Fixed progressions: at VARIATION 0 every
// cycle the same; at 1, a substitute in about half the slots.
static void test_prog_wander() {
    for (int mode = 0; mode < kWanderModes; mode++) {
        auto in_pool = [&](ProgChord c, int f, int chrom) {
            for (int i = 0; i < 3; i++)
                if (prog_same(c, kWander[mode][f][chrom][i]) && (chrom || kWanderW[mode][f][i] > 0)) return true;
            return false;
        };
        std::vector<uint32_t> seen;
        bool fn_ok = true, rep_ok = true;
        for (uint32_t cy = 0; cy < 2000; cy++) {
            ProgChord c[kProgSlots];
            prog_wander(mode, 0.0f, cy, c);
            fn_ok = fn_ok && in_pool(c[0], F_T, 0) && (in_pool(c[1], F_T, 0) || in_pool(c[1], F_S, 0)) && in_pool(c[2], F_S, 0) &&
                    in_pool(c[3], F_D, 0);
            for (int k = 1; k < kProgSlots; k++) rep_ok = rep_ok && !prog_same(c[k], c[k - 1]);
            uint32_t key = 0;
            for (int k = 0; k < kProgSlots; k++) key = key * 97u + (uint32_t)(c[k].root * 16 + c[k].q);
            if (std::find(seen.begin(), seen.end(), key) == seen.end()) seen.push_back(key);
        }
        CHECK(fn_ok && rep_ok, "wander %d: functions %d, no repeats %d", mode, fn_ok, rep_ok);
        CHECK(seen.size() >= 12, "wander %d: only %zu different cycles in 2000", mode, seen.size());
        int chrom = 0, sec = 0, all = 0;
        for (uint32_t cy = 0; cy < 2000; cy++) {
            ProgChord c[kProgSlots];
            prog_wander(mode, 1.0f, cy, c);
            for (int k = 1; k < kProgSlots; k++) rep_ok = rep_ok && !prog_same(c[k], c[k - 1]);
            for (int k = 0; k < kProgSlots; k++) {
                const int f = k == 0 ? F_T : k == 3 ? F_D : F_S;
                chrom += in_pool(c[k], f, 1) && !in_pool(c[k], f, 0);
                all++;
            }
            for (int k = 1; k <= 2; k++) sec += prog_dominant(c[k].q) && prog_pc(c[k].root - c[k + 1].root) == 7;
        }
        CHECK(rep_ok && chrom > all / 5 && sec > 1000, "wander %d at VARIATION 1: %d of %d chromatic, %d secondary dominants", mode,
              chrom, all, sec);
        std::printf("info: wander %s: %zu different cycles of 2000 at VARIATION 0; at 1, %d of %d chords chromatic, %d secondary dominants\n",
                    mode == 0 ? "major" : mode == 1 ? "minor" : "soft", seen.size(), chrom, all, sec);
    }
    for (int p = 1; p <= kNumProgs; p++) {
        bool same = true;
        int subs = 0, slots = 0;
        for (uint32_t cy = 0; cy < 1000; cy++)
            for (int k = 0; k < kProgSlots; k++) {
                same = same && prog_same(prog_cycle_chord(p, 0.0f, cy, k), kProgs[p - 1][k]);
                subs += !prog_same(prog_cycle_chord(p, 1.0f, cy, k), kProgs[p - 1][k]);
                slots++;
            }
        CHECK(same && std::fabs(subs / (double)slots - 0.5) < 0.05, "progression %d: VARIATION 0 same %d, at 1 %d of %d substituted",
              p, same, subs, slots);
    }
}

// Progression 11 and WANDER soft (2026-12-13), as groove_prog.h describes
// them. 11's iii9 to iv9 (and at every colour): in close and drop 2
// voicings, at every register, each voice moves up a semitone; two cycles,
// the first from nothing, the second from the first's last chord. WANDER
// soft at VARIATION 0: no altered or tritone dominant anywhere, and its
// dominant a sus chord 3 times in 4 (the weights 3 : 1).
static void test_prog_soft() {
    int par = 0, cases = 0, par_sp = 0, par_fo = 0, cases_o = 0;
    for (int vo = 0; vo < NUM_VOICINGS; vo++)
        for (int co = 0; co < NUM_COLOURS; co++)
            for (int centre = kProgCentreLo; centre <= kProgCentreLo + kProgCentreSpan; centre++) {
                Voicing prev, v[kProgSlots];
                prev.cnt = 0;
                for (int cyc = 0; cyc < 2; cyc++) {
                    for (int k = 0; k < kProgSlots; k++) {
                        v[k] = prog_voice(kProgs[10][k], co, vo, centre, kProgTones, prev);
                        prev = v[k];
                    }
                    bool p = v[3].cnt == v[2].cnt && v[2].cnt > 0;
                    for (int i = 0; p && i < v[2].cnt; i++) p = v[3].n[i] == v[2].n[i] + 1;
                    if (vo == VO_CLOSE || vo == VO_DROP2) { par += p; cases++; }
                    else { (vo == VO_SPREAD ? par_sp : par_fo) += p; cases_o += vo == VO_SPREAD; }
                }
            }
    CHECK(par == cases, "progression 11: iii to iv in parallel in %d of %d close and drop 2 voicings", par, cases);
    std::printf("info: progression 11, iii to iv in parallel: close and drop 2 %d of %d, spread %d of %d, fourths %d of %d\n", par,
                cases, par_sp, cases_o, par_fo, cases_o);
    bool soft = true;
    int sus = 0;
    const int N = 4000;
    for (uint32_t cy = 0; cy < (uint32_t)N; cy++) {
        ProgChord c[kProgSlots];
        prog_wander(PROG_WANDER_SOFT - PROG_WANDER_MAJ, 0.0f, cy, c);
        for (int k = 0; k < kProgSlots; k++) soft = soft && c[k].q != Q_ALT && c[k].q != Q_DOMS11;
        sus += c[3].q == Q_SUS && c[3].root == 7;
    }
    const double fs = sus / (double)N;  // binomial sd 0.007 at N 4000
    CHECK(soft && std::fabs(fs - 0.75) < 0.03, "WANDER soft at VARIATION 0: no altered dominant %d, Vsus %.3f of the dominants (3/4)",
          soft, fs);
    std::printf("info: WANDER soft at VARIATION 0: Vsus %.3f of the dominants\n", fs);
}

// The engine on the loop's clock (no loop notes): the notes it sounds, and
// at each change the pitch classes sounding.
struct ProgRun {
    std::vector<uint32_t> at;  // ticks of each change of the sounding set
    std::vector<int> mask;     // its pitch classes
    int on[128];
    int ons, max_on;
    bool balanced;
};
static ProgRun prog_run(Groove &g, int blocks, ProgRun *cont = nullptr) {
    ProgRun r;
    if (cont) r = *cont;
    else { r.ons = r.max_on = 0; r.balanced = true; for (int &x : r.on) x = 0; }
    BlockOut out;
    for (int b = 0; b < blocks; b++) {
        g.tick(out);
        bool changed = false;
        for (int i = 0; i < out.nn; i++) {
            const int n = out.nnote[i];
            if (out.ntype[i] == EV_ON) { if (r.on[n]) r.balanced = false; r.on[n] = 1; r.ons++; }
            else { if (!r.on[n]) r.balanced = false; r.on[n] = 0; }
            changed = true;
        }
        if (changed) {
            int m = 0, cnt = 0;
            for (int k = 0; k < 128; k++) if (r.on[k]) { m |= 1 << (k % 12); cnt++; }
            r.max_on = std::max(r.max_on, cnt);
            if (r.mask.empty() || r.mask.back() != m) { r.at.push_back(g.now()); r.mask.push_back(m); }
        }
    }
    return r;
}

static void prog_setup(Groove &g, int prog, int changes, int colour) {
    g.init();
    g.swing = 0.0f;
    g.prog.set.prog = prog;
    g.prog.set.changes = changes;
    g.prog.set.colour = colour;
    g.prog.set.voicing = VO_CLOSE;
    g.prog.set.centre = 60;
    g.prog.set.rhythm = 0;
    g.prog.set.var = 0.0f;
    g.prog.set.len = 0;
}

static void test_prog_timing() {
    static Groove g;
    const uint32_t blk = 2;  // an event lands within the block after its time
    // I-vi-ii-V in C at SEVENTHS, held: each CHANGES' change points and chords
    const int chords[4] = {mask_of({0, 4, 7, 11}), mask_of({9, 0, 4, 7}), mask_of({2, 5, 9, 0}), mask_of({7, 11, 2, 5})};
    for (int ch = 0; ch < NUM_CHANGES; ch++) {
        prog_setup(g, 5, ch, CO_SEVENTHS);
        g.play();
        const ProgRun r = prog_run(g, blocks_for_ticks(g, 8 * kBarTicks - 10));
        const uint32_t ls = (uint32_t)prog_slot_steps(ch) * kStepTicks, push = (uint32_t)prog_push(ch) * kStepTicks;
        bool ok = r.balanced && r.max_on == 4 && !r.at.empty() && r.at[0] <= blk;
        size_t want = 0;
        for (uint32_t t = 0; t < 8 * kBarTicks - 10; t += ls) want++;
        if (push) want++;  // pushed: the first slot starts at 0, the next 2 16ths before the bar line
        ok = ok && r.at.size() == want;
        for (size_t i = 0; ok && i < r.at.size(); i++) {
            const uint32_t t0 = i == 0 ? 0 : (uint32_t)i * ls - push;
            ok = r.at[i] >= t0 && r.at[i] <= t0 + blk && r.mask[i] == chords[i % 4];
        }
        CHECK(ok, "CHANGES %d: %zu changes (want %zu), balanced %d, at most %d notes", ch, r.at.size(), want, r.balanced, r.max_on);
    }
    // The key (a low key: E) and PROGRESSION latch at the next bar line
    prog_setup(g, 5, CH_BAR, CO_SEVENTHS);
    g.play();
    ProgRun r = prog_run(g, blocks_for_ticks(g, 1000));
    g.prog.key_req = 4;   // bar 2 in E: vi = C#m7
    r = prog_run(g, blocks_for_ticks(g, kBarTicks + 100) - blocks_for_ticks(g, 1000), &r);
    g.prog.set.prog = 2;  // i-iv-VII-III from bar 3: in E minor its 3rd chord is D7
    r = prog_run(g, blocks_for_ticks(g, 2 * kBarTicks + 100) - blocks_for_ticks(g, kBarTicks + 100), &r);
    const bool key_ok = r.at.size() == 3 && r.at[1] >= kBarTicks && r.at[1] <= kBarTicks + blk && r.mask[1] == mask_of({1, 4, 8, 11}) &&
                        r.at[2] >= 2 * kBarTicks && r.at[2] <= 2 * kBarTicks + blk && r.mask[2] == mask_of({2, 6, 9, 0});
    CHECK(key_ok, "key E at bar 2 (C#m7), progression 2 at bar 3 (D7): %zu changes", r.at.size());
    // RHYTHM quarters: 4 strikes a bar of every tone; LENGTH 120 ticks: each released 120 on
    prog_setup(g, 5, CH_BAR, CO_SEVENTHS);
    g.prog.set.rhythm = 1;
    g.prog.set.len = 120;
    g.play();
    std::vector<Hit> h = run(g, blocks_for_ticks(g, 4 * kBarTicks - 10));
    int strikes = 0;
    bool beat = true, len_ok = true;
    uint32_t t_on[128] = {0};
    for (const Hit &x : h) {
        if (x.type == EV_ON) { strikes++; beat = beat && x.at % kPPQ <= blk; t_on[x.a] = x.at; }
        else if (x.type == EV_OFF) len_ok = len_ok && x.at - t_on[x.a] + blk >= 120 && x.at - t_on[x.a] <= 120 + blk;  // both within a block of their time
    }
    CHECK(strikes == 16 * 4 && beat && len_ok, "RHYTHM quarters, LENGTH 120: %d strikes, on the beat %d, lengths %d", strikes, beat,
          len_ok);
    // Swing: the 16th figure's off-beat 16ths are struck late, as the drums'
    prog_setup(g, 5, CH_BAR, CO_SEVENTHS);
    g.swing = 1.0f;
    g.prog.set.rhythm = 7;  // "x.xx.x.xx.x.x.xx": step 3 is the first odd 16th struck
    g.play();
    h = run(g, blocks_for_ticks(g, kBarTicks - 10));
    bool swung = false;
    for (const Hit &x : h) swung = swung || (x.type == EV_ON && x.at >= 3 * kStepTicks + 120 && x.at <= 3 * kStepTicks + 120 + blk);
    CHECK(swung, "RHYTHM with swing 1: the 4th 16th struck half a 16th late");
    // Stop releases everything; off at the bar line too
    prog_setup(g, 1, CH_BAR, CO_NINTHS);
    g.play();
    r = prog_run(g, blocks_for_ticks(g, 1000));
    BlockOut out;
    out.clear();
    g.stop(out);
    int offs = 0;
    for (int i = 0; i < out.nn; i++) offs += out.ntype[i] == EV_OFF;
    CHECK(offs == 4 && g.prog.nsnd == 0, "Stop: %d releases", offs);
    prog_setup(g, 1, CH_BAR, CO_NINTHS);
    g.play();
    r = prog_run(g, blocks_for_ticks(g, 1000));
    g.prog.set.prog = PROG_OFF;
    r = prog_run(g, blocks_for_ticks(g, kBarTicks + 10) - blocks_for_ticks(g, 1000), &r);
    CHECK(r.balanced && r.at.size() == 2 && r.mask[1] == 0 && r.at[1] >= kBarTicks && r.at[1] <= kBarTicks + blk,
          "PROGRESSION off at the bar line");
}

// The progression under a melody, through the controller and the synth's
// voice allocation, with every PROGRESSION knob, keys low and high, Play and
// Stop at random: with at most 2 melody notes, no sounding voice is ever
// stolen, the progression never releases a melody note, and nothing hangs
// after Stop. The same run twice gives the same notes.
static int g_stress_on, g_stress_busy, g_stress_two;  // progression note-ons; blocks it sounds; blocks it sounds under 2 melody notes
static uint64_t prog_stress(int &steals, int &melody_cut, int &stuck, int &full, int &max_mel) {
    static GrooveCtl c;
    static Synth sy;
    c.init();
    sy.init();
    steals = melody_cut = stuck = full = max_mel = 0;
    g_stress_on = g_stress_busy = g_stress_two = 0;
    uint64_t sig = 1469598103934665603ull;
    uint32_t h = 777;
    bool held[128] = {false};
    int nheld = 0;
    c.midi(0xBF, 115, 127);  // Play
    for (int b = 0; b < 400000; b++) {
        h = hash32(h, (uint32_t)b);
        if (h % 900 == 0) c.knob[GV_PROG][(h >> 8) % 8] = (uint8_t)((h >> 12) % 128);  // a PROGRESSION knob, at once (no pickup)
        if (h % 1500 == 1 && nheld <= 1) {  // a key key (it plays while PROGRESSION is off: melody, so at most 2)
            c.midi(0x90, (uint8_t)(36 + (h >> 8) % 12), 90);
            c.midi(0x80, (uint8_t)(36 + (h >> 8) % 12), 0);
        }
        if (h % 700 == 2) {  // a melody key: down (at most 2) or up
            const int n = 60 + (int)((h >> 8) % 5);
            if (held[n]) { c.midi(0x80, (uint8_t)n, 0); held[n] = false; nheld--; }
            else if (nheld < 2) { c.midi(0x90, (uint8_t)n, 100); held[n] = true; nheld++; }
        }
        if (h % 40000 == 3) { c.midi(0xBF, 116, 127); c.midi(0xBF, 115, 127); }  // Stop, Play
        c.tick();
        const BlockOut &o = gbus_groove().out;
        if (o.nn >= kOutMax) full++;
        for (int i = 0; i < o.nn; i++) {
            const int n = o.nnote[i];
            if (o.ntype[i] == EV_ON) {
                const SynthVoice &v = sy.v[sy.pick_voice(n)];
                if (v.gate && v.note != n) steals++;
                sy.note_on(n, o.nvel[i]);
            } else {
                if (held[n]) melody_cut++;  // the test holds it: only the key's own release may end it
                sy.note_off(n);
            }
            sig = (sig ^ (uint64_t)(o.ntype[i] * 131 + n)) * 1099511628211ull;
        }
        max_mel = std::max(max_mel, c.g.n_live + c.g.n_loop);
        g_stress_busy += c.g.prog.nsnd > 0;
        g_stress_two += c.g.prog.nsnd > 0 && c.g.n_live + c.g.n_loop == 2;
        for (int i = 0; i < o.nn; i++) g_stress_on += o.ntype[i] == EV_ON && !held[o.nnote[i]];
        float mono[kBlock];
        sy.render(gbus_groove().synth, mono);  // the envelopes move (released voices fall idle)
    }
    for (int n = 0; n < 128; n++) if (held[n]) { c.midi(0x80, (uint8_t)n, 0); held[n] = false; }
    c.midi(0xBF, 116, 127);  // Stop
    c.tick();
    const BlockOut &o = gbus_groove().out;
    for (int i = 0; i < o.nn; i++) {
        if (o.ntype[i] == EV_ON) sy.note_on(o.nnote[i], o.nvel[i]);
        else sy.note_off(o.nnote[i]);
    }
    for (int i = 0; i < kSynthVoices; i++) stuck += sy.v[i].gate;
    return sig;
}

static void test_prog_melody() {
    int steals, cut, stuck, full, max_mel;
    const uint64_t s1 = prog_stress(steals, cut, stuck, full, max_mel);
    CHECK(steals == 0 && cut == 0 && stuck == 0 && full == 0 && max_mel <= 2,
          "under a melody: %d steals, %d melody notes cut, %d stuck, %d full blocks, %d melody notes at most", steals, cut, stuck, full,
          max_mel);
    std::printf("info: progression under a melody, 400000 blocks: %d note-ons, sounding in %d blocks, %d of them under 2 melody notes\n",
                g_stress_on, g_stress_busy, g_stress_two);
    CHECK(g_stress_on > 400 && g_stress_two > 20000, "the stress run hardly played: %d note-ons, %d blocks under 2 melody notes",
          g_stress_on, g_stress_two);
    const uint64_t s2 = prog_stress(steals, cut, stuck, full, max_mel);
    CHECK(s1 == s2, "the same run twice: different notes");
    // The controller: pot mode 2 is the page; with PROGRESSION off a low key
    // plays; on, it sets the key (silent, not recorded) and the keys above play.
    static GrooveCtl c;
    c.init();
    GrooveBus &b = gbus_groove();
    c.midi(0xB0, 48, 127);  // pot mode 2, knob 8 (LENGTH): the page
    c.tick();
    CHECK(c.page == GV_PROG, "pot mode 2 = PROGRESSION");
    c.midi(0x90, 40, 100);
    c.tick();
    CHECK(b.out.nn == 1 && b.out.nnote[0] == 40, "PROGRESSION off: a low key plays");
    c.midi(0x80, 40, 0);
    c.knob[GV_PROG][PK_PROG] = (uint8_t)((128 + 64) / NUM_PROG_ZONES);  // PROGRESSION zone 1's centre (set: a first turn only anchors the pickup)
    c.tick();
    CHECK(b.out.nn == 1 && b.out.ntype[0] == EV_OFF && c.g.prog.set.prog == 1, "zone 1: progression 1 (%d)", c.g.prog.set.prog);
    c.midi(0xBF, 117, 127);  // Record: the loop starts
    c.midi(0x90, 43, 100);   // G: the key
    c.midi(0x90, 64, 100);   // a melody note
    c.tick();
    int ons = 0;
    for (int i = 0; i < b.out.nn; i++) ons += b.out.ntype[i] == EV_ON && b.out.nnote[i] == 43;
    CHECK(ons == 0 && c.g.prog.key_req == 7, "a low key: silent, key G asked (%d)", c.g.prog.key_req);
    c.midi(0x80, 43, 0);
    c.midi(0x80, 64, 0);
    for (int i = 0; i < 4; i++) c.tick();
    bool rec43 = false, rec64 = false;
    for (int i = 0; i < c.g.loop.n; i++) {
        rec43 = rec43 || c.g.loop.ev[i].a == 43;
        rec64 = rec64 || (c.g.loop.ev[i].type == EV_ON && c.g.loop.ev[i].a == 64);
    }
    CHECK(!rec43 && rec64, "recorded: the melody, not the key key");
    CHECK(c.g.prog.tonic == 7, "the key latched at Play's first 16th: %d", c.g.prog.tonic);
}

// A chord change on a ringing pad of sines (the synth through the chorus):
// voices move by envelopes, so no step. Wander with VARIATION 1, held, 2
// changes a bar, measured over 4 bars.
static void test_prog_clicks() {
    static GrooveCtl c;
    static Synth sy;
    static Chorus ch;
    c.init();
    sy.init();
    ch.init();
    c.midi(0xBF, 102, 127); c.midi(0xBF, 102, 127); c.midi(0xBF, 102, 127);  // WAVE: saw -> sine
    c.midi(0xB0, 16, 127);                                                   // SUB off
    c.knob[GV_SYNTH][SK_CUTOFF] = 127;
    uint8_t *pk = c.knob[GV_PROG];
    pk[PK_PROG] = (uint8_t)((128 * PROG_WANDER_MIN + 64) / NUM_PROG_ZONES);  // WANDER minor
    pk[PK_CHANGES] = 127; pk[PK_VARIATION] = 127; pk[PK_VOICING] = 70;
    c.midi(0xBF, 115, 127);
    std::vector<float> y;
    float mono[kBlock], l[kBlock], r[kBlock], ssl[kBlock], ssr[kBlock];
    const int blocks = blocks_for_ticks(c.g, 5 * kBarTicks);
    for (int b = 0; b < blocks; b++) {
        c.tick();
        groove_synth_block(sy, ch, gbus_groove(), mono, l, r, ssl, ssr);
        for (int i = 0; i < kBlock; i++) y.push_back(l[i]);
    }
    const size_t from = (size_t)blocks_for_ticks(c.g, kBarTicks) * kBlock;
    const double cr = click_ratio(y.data(), y.size(), from, y.size());
    double s2 = 0.0;
    for (size_t i = from; i < y.size(); i++) s2 += (double)y[i] * y[i];
    const double rms = std::sqrt(s2 / (double)(y.size() - from));
    std::printf("info: progression changes on a sine pad: click ratio %.1f, rms %.3f\n", cr, rms);
    CHECK(cr < 3.0 && rms > 0.02, "progression changes: click ratio %.1f, rms %.3f", cr, rms);
}

static void test_ctl() {
    static GrooveCtl c;
    c.init();
    GrooveBus &b = gbus_groove();
    c.midi(0x99, 36, 100);  // bottom-left pad: kit pad 1 (kick)
    c.midi(0x99, 40, 90);   // top-left pad: kit pad 9
    c.tick();
    CHECK(b.out.nd == 2 && b.out.dpad[0] == P_KICK && b.out.dpad[1] == P_KICK2, "pads -> drums: %d", b.out.nd);
    // Upper button right of the pads held + pad 13 (broken beat): drums written; tempo,
    // swing and drunk and their knobs follow.
    c.midi(0xBF, 104, 127);
    c.midi(0x99, 48, 100);  // top row, 5th pad (note 48)
    c.midi(0xBF, 104, 0);
    c.tick();
    CHECK(c.g.style == kStyleBrokenBeat && c.g.loop.n > 80, "style 13 written (%d events)", c.g.loop.n);
    CHECK(c.knob[GV_GROOVE][GK_TEMPO] == 73 && c.knob[GV_GROOVE][GK_SWING] == 20 && c.knob[GV_GROOVE][GK_DRUNK] == 20,
          "tempo/swing/drunk knobs %d %d %d", c.knob[GV_GROOVE][GK_TEMPO], c.knob[GV_GROOVE][GK_SWING],
          c.knob[GV_GROOVE][GK_DRUNK]);
    CHECK(std::fabs(c.g.clock.bpm - 120.0f) < 1e-3f, "broken beat at %g BPM", c.g.clock.bpm);
    CHECK(b.out.nd == 0, "a style press does not sound the pad");
    c.midi(0xBF, 104, 127); c.midi(0x99, 48, 100); c.midi(0xBF, 104, 0);
    c.tick();
    CHECK(c.g.style == kStyleBrokenBeat, "variation");
    // Pad 1 (bruk): 126 BPM.
    c.midi(0xBF, 104, 127); c.midi(0x99, 36, 100); c.midi(0xBF, 104, 0);
    c.tick();
    CHECK(c.g.style == 0 && std::fabs(c.g.clock.bpm - 126.0f) < 1e-3f, "pad 1: bruk at %g BPM", c.g.clock.bpm);
    // Lower button right of the pads + kick pad: the kicks erased.
    c.midi(0xBF, 105, 127); c.midi(0x99, 36, 100); c.midi(0xBF, 105, 0);
    c.tick();
    bool kick = false;
    for (int i = 0; i < c.g.loop.n; i++) kick = kick || (c.g.loop.ev[i].type == EV_DRUM && c.g.loop.ev[i].a == P_KICK);
    CHECK(!kick, "erase kick");
    c.midi(0xBF, 77, 127);  // Undo: kicks back
    c.tick();
    kick = false;
    for (int i = 0; i < c.g.loop.n; i++) kick = kick || (c.g.loop.ev[i].type == EV_DRUM && c.g.loop.ev[i].a == P_KICK);
    CHECK(kick, "undo the erase");
    // Transport and loop length.
    c.midi(0xBF, 115, 127); c.tick();
    CHECK(c.g.clock.running, "Play");
    const int n_before = c.g.loop.n;
    c.midi(0xBF, 118, 127); c.midi(0xBF, 118, 0); c.tick();
    CHECK(c.g.loop.bars == 4 && c.g.loop.n == n_before && c.bpm_lock,
          "Loop: BPM LOCK on, the loop unchanged (%d bars)", c.g.loop.bars);
    {   // BPM LOCK (2026-12-16, Nuno): a new style keeps the tempo (the
        // clock's increment and the tempo knob with it); swing and drunk
        // come from the style. Off again, a style sets its own tempo.
        const float bpm0 = c.g.clock.bpm;  // bruk's 126
        const uint64_t inc0 = c.g.clock.inc;
        const uint8_t tk0 = c.knob[GV_GROOVE][GK_TEMPO];
        CHECK(kStyles[kStyleBrokenBeat].bpm != (int)bpm0 && kStyles[1].bpm != (int)bpm0, "pick styles of other tempos");
        c.midi(0xBF, 104, 127); c.midi(0x99, 48, 100); c.midi(0xBF, 104, 0);  // broken beat, 120 BPM
        c.tick();
        CHECK(c.g.style == kStyleBrokenBeat && c.g.clock.bpm == bpm0 && c.g.clock.inc == inc0 &&
              c.knob[GV_GROOVE][GK_TEMPO] == tk0, "BPM LOCK: a style moved the tempo to %g", c.g.clock.bpm);
        CHECK(c.knob[GV_GROOVE][GK_SWING] == 20 && c.knob[GV_GROOVE][GK_DRUNK] == 20,
              "BPM LOCK: swing and drunk not the style's (%d %d)", c.knob[GV_GROOVE][GK_SWING], c.knob[GV_GROOVE][GK_DRUNK]);
        c.midi(0xBF, 118, 127); c.midi(0xBF, 118, 0); c.tick();  // BPM LOCK off
        c.midi(0xBF, 104, 127); c.midi(0x99, 37, 100); c.midi(0xBF, 104, 0);  // bottom pad 2: style 2
        c.tick();
        CHECK(!c.bpm_lock && c.g.style == 1 && c.g.clock.bpm == (float)kStyles[1].bpm,
              "BPM LOCK off: style 2 at %g BPM, not its %d", c.g.clock.bpm, kStyles[1].bpm);
    }
    c.midi(0xBF, 116, 127); c.tick();
    CHECK(!c.g.clock.running, "Stop");
    // Sustain pedal: a release under the pedal waits for the pedal.
    c.midi(0xB0, 64, 127);
    c.midi(0x90, 60, 100);
    c.midi(0x80, 60, 0);
    c.tick();
    int offs = 0;
    for (int i = 0; i < b.out.nn; i++) offs += b.out.ntype[i] == EV_OFF;
    CHECK(offs == 0, "release held by the pedal");
    c.midi(0xB0, 64, 0);
    c.tick();
    offs = 0;
    for (int i = 0; i < b.out.nn; i++) offs += b.out.ntype[i] == EV_OFF;
    CHECK(offs == 1, "pedal up releases (%d)", offs);
    // Tempo knob: 40 .. 180 BPM.
    CHECK(std::fabs(groove_tempo(0) - 40.0f) < 1e-4f && std::fabs(groove_tempo(127) - 180.0f) < 1e-3f, "tempo range");
    CHECK(std::fabs(groove_tempo(kGrooveKnobInit[GK_TEMPO]) - 120.5f) < 0.1f, "init tempo %g", groove_tempo(kGrooveKnobInit[GK_TEMPO]));
    CHECK(delay_beats(0) == 0.25f && delay_beats(127) == 2.0f && delay_beats(64) == 1.0f, "delay divisions");
    // Pot modes: 1 SYNTH (knobs 7-8 cutoff and resonance), 2 CHORDS, 3
    // GROOVE (knob 1 tempo, 7 swing); the old page buttons do nothing (2: PROGRESSION since 2026-12-07).
    for (int v : {0, 127}) { c.midi(0xB0, 27, (uint8_t)v); c.midi(0xB0, 28, (uint8_t)v); }
    c.tick();
    CHECK(c.page == GV_SYNTH && b.synth.cutoff_oct == 10.0f && b.synth.reso == 1.0f, "SYNTH knobs 7, 8");
    c.midi(0xB0, 57, 127); c.tick();
    CHECK(c.page == GV_GROOVE, "pot mode 3 = GROOVE");
    c.midi(0xB0, 21, 64); c.midi(0xB0, 47, 64); c.tick();
    CHECK(c.page == GV_CHORDS, "pot mode 2 = CHORDS");
    c.midi(0xB0, 57, 127); c.tick();
    c.midi(0xBF, 51, 127); c.midi(0xBF, 106, 127); c.midi(0xBF, 106, 0);
    c.tick();
    CHECK(c.page == GV_GROOVE, "an old page button changed the page");
    // Fader buttons: each press acts (mute kick: 127 mutes, the next press, 0, unmutes).
    c.midi(0xB0, 11, 127); c.tick();
    CHECK(c.mute[0] && b.group_gain[0] == 0.0f, "button 1 mutes the kick");
    c.midi(0xB0, 11, 0); c.tick();
    CHECK(!c.mute[0], "the next press (0) unmutes it");
    // PATCH pad mode bottom row (ch 14): patches 9-16 since 2026-12-05, not
    // synth presets (those are NEXT PRESET, button 9, only).
    {
        const int p0 = c.preset;
        c.midi(0x9D, patch_pad_note(4), 100); c.tick();
        CHECK(c.preset == p0, "PATCH bottom pad 5 (ch 14) changed the synth preset (%d)", c.preset);
    }
    while (c.preset != 4) { c.midi(0xB0, 19, 127); c.tick(); }  // NEXT PRESET to preset 5
    CHECK(c.osc == OSC_PULSE && c.mod == 2 && b.synth.osc == OSC_PULSE, "pwm strings: pulse, shape 2");
    // Track <: the wave, saw -> triangle -> pulse -> sine -> saw; Track >: its shape level, 0..3
    c.apply_preset(0);
    int seq[5];
    for (int k = 0; k < 5; k++) { seq[k] = c.osc; c.midi(0xBF, 102, 127); c.midi(0xBF, 102, 0); c.tick(); }
    CHECK(seq[0] == OSC_SAW && seq[1] == OSC_TRI && seq[2] == OSC_PULSE && seq[3] == OSC_SINE && seq[4] == OSC_SAW,
          "Track < cycles the wave: %d %d %d %d %d", seq[0], seq[1], seq[2], seq[3], seq[4]);
    for (int k = 0; k < 5; k++) { seq[k] = c.mod; c.midi(0xBF, 103, 127); c.tick(); }
    CHECK(seq[0] == 0 && seq[1] == 1 && seq[3] == 3 && seq[4] == 0 && c.preset == 0, "Track > cycles the shape, not the preset");
    // SYNTH knobs 1-2: LFO rate and depth; fader 8: CRUSH
    c.midi(0xB0, 21, 0); c.midi(0xB0, 21, 127); c.midi(0xB0, 22, 0); c.midi(0xB0, 22, 127);
    c.midi(0xB0, 78, 0); c.midi(0xB0, 78, 127);
    c.tick();
    CHECK(std::fabs(c.lfo_hz - 20.0f) < 0.05f && std::fabs(b.synth.lfo_cut - kLfoCutOct) < 1e-5f, "LFO rate %g Hz, depth %g oct",
          c.lfo_hz, b.synth.lfo_cut);
    CHECK(b.crush == 1.0f, "fader 8 = CRUSH (%g)", b.crush);
}

// Clicks found in the host renders (2026-12-05), each a scene that failed
// on the code before:
// 1. the chorus read buf[512] (past its line) when w - d was just below 0
//    and w - d + 512 rounded to 512: a dropout of one sample in one channel;
// 2. a retriggered pad and a choked open hat were cut dead;
// 3. the drum group gains (faders, mutes, KILL) and the chords' level
//    stepped once per block;
// 4. NEXT PRESET, WAVE and the chorus switched at once on a ringing chord.
// The steps are measured with tests/click_metric.h on a source with no
// edges of its own (a sine), so a step stands out; 3 is a wide margin under
// the ratios the old code gave (printed).
static void test_no_steps() {
    // 1: the rounding case, then the long runs that hit it from power-on
    {
        static Chorus ch;
        ch.init();
        for (int i = 0; i < kChorusLen; i++) ch.buf[i] = 1.0f;
        ch.w = 100;
        const float d = 100.00001f;
        CHECK((float)ch.w - d + (float)kChorusLen == (float)kChorusLen, "premise: w - d + N rounds to N");
        const float y = ch.read(d);
        CHECK(std::fabs(y - 1.0f) < 1e-6f, "chorus read at w - d just under 0: %g, want 1", y);
        // from init, a constant 1: each tap reads 1, the output is 0.7 (1 + 1)
        // exactly; on the old code mode 1 failed at 46.489 s, mode 2 at 143.695 s,
        // mode 3 at 152.046 s
        const double secs[3] = {50.0, 145.0, 153.0};
        for (int mode = 1; mode <= 3; mode++) {
            ch.init();
            float in[kBlock], l[kBlock], r[kBlock];
            for (int i = 0; i < kBlock; i++) in[i] = 1.0f;
            long bad = 0, first = -1;
            const long blocks = (long)(secs[mode - 1] * kControlRate);
            for (long b = 0; b < blocks; b++) {
                ch.process(mode, in, l, r);
                if (b < 64) continue;  // the line filling
                for (int i = 0; i < kBlock; i++)
                    if (l[i] != 1.4f || r[i] != 1.4f) { bad++; if (first < 0) first = b * kBlock + i; }
            }
            CHECK(bad == 0, "chorus mode %d: %ld wrong samples, the first at %.5f s", mode, bad, first / kSampleRate);
        }
    }
    static int16_t mem[200000];
    Kit &k = kit();
    kit_init(k, mem);
    static int16_t sine[48000], zero[64];
    for (int i = 0; i < 48000; i++) sine[i] = (int16_t)(30000.0 * std::sin(2.0 * M_PI * 200.0 * i / 48000.0));
    for (int i = 0; i < 64; i++) zero[i] = 0;
    const GrainSource s_sine = {sine, 48000, 1.0f}, s_zero = {zero, 64, 1.0f};
    float dl[kBlock], dr[kBlock], sl[kBlock], sr[kBlock];
    // a pad's sound for 100 blocks (sample 1600: the sine at -0.87 of its
    // peak), then an event, then 100 blocks; the worst click ratio around it
    auto drum_scene = [&](int pad, int event_pad, int kill_group, double &peak) {
        static Drums d;
        d.init();
        float gg[NUM_DRUM_GROUPS] = {1, 1, 1, 1};
        kit_publish(k, pad, s_sine);
        d.trigger(k, pad, 127);
        if (event_pad >= 0) kit_publish(k, event_pad, s_zero);  // the new hit is silent: only the old one is heard
        std::vector<float> y;
        peak = 0;
        for (int b = 0; b < 200; b++) {
            if (b == 100 && event_pad >= 0) d.trigger(k, event_pad, 127);
            if (b == 100 && kill_group >= 0) gg[kill_group] = 0.0f;
            d.render(gg, 0.0f, dl, dr, sl, sr);
            for (int i = 0; i < kBlock; i++) { y.push_back(dl[i]); peak = std::fmax(peak, std::fabs(dl[i])); }
        }
        return click_ratio(y.data(), y.size(), 1500, 1800);
    };
    double pk;
    const double r_re = drum_scene(P_KICK, P_KICK, -1, pk);
    std::printf("info: drum retrigger click ratio %.1f (peak %.2f)\n", r_re, pk);
    CHECK(r_re < 3.0, "a retriggered pad: click ratio %.1f", r_re);
    const double r_ch = drum_scene(P_OHAT, P_CHAT, -1, pk);
    std::printf("info: open hat choke click ratio %.1f (peak %.2f)\n", r_ch, pk);
    CHECK(r_ch < 3.0, "a choked open hat: click ratio %.1f", r_ch);
    const double r_kill = drum_scene(P_KICK, -1, G_KICK, pk);
    std::printf("info: KILL KICK (group gain 1 -> 0) click ratio %.1f\n", r_kill);
    CHECK(r_kill < 3.0, "a group gain to 0: click ratio %.1f", r_kill);
    {  // the fade ends: every voice silent soon after
        static Drums d;
        d.init();
        float gg[NUM_DRUM_GROUPS] = {1, 1, 1, 1};
        kit_publish(k, P_OHAT, s_sine);
        d.trigger(k, P_OHAT, 127);
        for (int b = 0; b < 10; b++) d.render(gg, 0.0f, dl, dr, sl, sr);
        d.trigger(k, P_OHAT, 127);  // retrigger: the old hit in the fade slot
        d.trigger(k, P_CHAT, 127);  // choke the new one too
        int on = 0;
        for (int b = 0; b < 30; b++) d.render(gg, 0.0f, dl, dr, sl, sr);  // 480 samples > 4 ms
        for (int p = 0; p < kNumPads; p++) on += d.v[p].on && p != P_CHAT;
        CHECK(on == 0, "fades end: %d pads still on", on);
    }
    // 3 and 4: a held chord of sines through the controller, the synth
    // block and the chorus (preset 0 with sine waves: no edges); events at
    // 1.0 s, each measured over 0.1 s before to 0.2 s after
    auto chord_scene = [&](uint8_t s1, uint8_t d1, uint8_t d2, bool chorus_off, int presses) {
        static GrooveCtl c;
        static Synth sy;
        static Chorus ch;
        c.init();
        sy.init();
        ch.init();
        c.midi(0xBF, 102, 127); c.midi(0xBF, 102, 127); c.midi(0xBF, 102, 127);  // WAVE: saw -> sine
        if (chorus_off) for (int i = 0; i < 3; i++) c.midi(0xB0, 18, 127);  // CHORUS I -> II -> I+II -> off
        c.midi(0xB0, 16, 127);                                   // SUB off (its square has edges)
        c.knob[GV_SYNTH][SK_CUTOFF] = 127;                       // open: the chord's own shape
        for (uint8_t n : {48, 55, 60, 64}) c.midi(0x90, n, 100);
        std::vector<float> y;
        float mono[kBlock], l[kBlock], r[kBlock], ssl[kBlock], ssr[kBlock];
        for (int b = 0; b < 4500; b++) {
            if (b == 3000)
                for (int i = 0; i < presses; i++) c.midi(s1, d1, d2);
            c.tick();
            groove_synth_block(sy, ch, gbus_groove(), mono, l, r, ssl, ssr);
            for (int i = 0; i < kBlock; i++) y.push_back(l[i]);
        }
        return click_ratio(y.data(), y.size(), (size_t)2700 * kBlock, (size_t)3600 * kBlock);
    };
    // The level scenes with the chorus off: through it a cut is two steps
    // (the dry, then the delayed tap 1.7 - 5.3 ms later), which the measure,
    // made for isolated spikes, scores near 2 (1.9 on the old code).
    const double r_kc = chord_scene(0x9B, 72, 100, true, 1);   // bottom PERFORM pad 8: KILL CHORDS
    const double r_f5 = chord_scene(0xB0, 75, 0, true, 1);     // fader 5 (chords) from 100 to 0 at once
    const double r_pr = chord_scene(0xB0, 19, 127, false, 1);  // NEXT PRESET: warm brass -> poly brass (chorus I -> off)
    const double r_cr = chord_scene(0xB0, 18, 127, false, 2);  // CHORUS pressed twice: I -> I+II (the taps move)
    // WAVE sine -> saw: a step before the filter looks like the saw's own
    // edges to the measure (1.7 on the old code); checked, not a failing case
    const double r_wv = chord_scene(0xBF, 102, 127, false, 1);
    std::printf("info: chords click ratios: KILL CHORDS %.1f, fader 5 to 0 %.1f, NEXT PRESET %.1f, WAVE %.1f, CHORUS %.1f\n",
                r_kc, r_f5, r_pr, r_wv, r_cr);
    CHECK(r_kc < 3.0 && r_f5 < 3.0, "the chords' level steps: KILL %.1f, fader %.1f", r_kc, r_f5);
    CHECK(r_pr < 3.0 && r_wv < 3.0 && r_cr < 3.0, "switches on a ringing chord: preset %.1f, wave %.1f, chorus %.1f", r_pr,
          r_wv, r_cr);
}

// Saved synth presets (lib/preset_store.h): coverage (the records of synth
// preset i laid over preset j give preset i's panel and synth bus, for every
// pair: a field load_preset() sets but the records miss would show), Device
// Lock / Select + NEXT PRESET with random panels, and what the gesture must
// not do. The synth bus is read at one frozen moment: a copy of the
// controller with its LFO at phase 0.3 (so knob 1, the LFO rate, shows in
// the LFO's value), ticked once.
struct GPanel { uint8_t b[sizeof(SynthParams) + sizeof(int)]; };
static GPanel gpanel(const GrooveCtl &c) {
    static GrooveCtl f;
    f = c;
    f.lfo.init();
    f.lfo.phase = 0.3f;
    f.tick();
    GPanel p;
    std::memcpy(p.b, &gbus_groove().synth, sizeof(SynthParams));
    std::memcpy(p.b + sizeof(SynthParams), &gbus_groove().chorus, sizeof(int));
    return p;
}
static bool same_gpanel(const GPanel &a, const GPanel &b) { return std::memcmp(a.b, b.b, sizeof a.b) == 0; }
// The fields a synth preset sets, side by side.
static bool same_synth_fields(const GrooveCtl &a, const GrooveCtl &b) {
    bool s = a.decay == b.decay && a.osc == b.osc && a.mod == b.mod && a.amp_s == b.amp_s && a.flt_s == b.flt_s &&
             a.sub == b.sub && a.velcut == b.velcut && a.chorus == b.chorus;
    for (int k = 0; k < 8; k++) s = s && a.knob[GV_SYNTH][k] == b.knob[GV_SYNTH][k];
    return s;
}
static void glock(GrooveCtl &c, int v) { c.midi(0xBF, 52, (uint8_t)v); }
static void gselect(GrooveCtl &c, int v) { c.midi(0xBF, 51, (uint8_t)v); }
static void next_preset(GrooveCtl &c) { c.midi(0xB0, 19, 127); c.tick(); }

static void test_saved_presets() {
    static GrooveCtl c, ref;
    pstest::ready();
    c.init();
    const uint32_t nrec = pstest::record_bytes(c);
    std::printf("saved presets: groove's records %u bytes (a slot holds %u)\n", nrec, kPsSlotBytes - 2);
    CHECK(nrec <= kPsSlotBytes - 2, "groove records %u bytes, slot %u", nrec, kPsSlotBytes - 2);
    uint8_t buf[kPsSlotBytes];
    int bad = 0;
    for (int i = 0; i < kNumSynthPresets; i++)
        for (int j = 0; j < kNumSynthPresets; j++) {
            ref.init();
            ref.apply_preset(i);
            const GPanel want = gpanel(ref);
            const PsReader r = pstest::records(ref, buf, sizeof buf);
            c.init();
            c.apply_preset(j);
            c.recall_fields(r);
            if (!same_gpanel(want, gpanel(c)) || !same_synth_fields(c, ref)) bad++;
        }
    CHECK(bad == 0, "coverage: %d of %d pairs (synth preset i's records over j) differ from preset i", bad,
          kNumSynthPresets * kNumSynthPresets);

    // random panels: save with the gesture into the current slot, step round
    // the 8 presets (some saved) back to it
    uint32_t seed = 777;
    auto rnd = [&seed]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; };
    int bad_save = 0, bad_recall = 0;
    pstest::ready();
    c.init();
    for (int it = 0; it < 300; it++) {
        for (int m = 0; m < 12; m++) {
            const uint32_t x = rnd() % 7, v = rnd() % 128;
            if (x == 0) c.midi(0xB0, (uint8_t)(21 + rnd() % 8), (uint8_t)v);             // SYNTH
            else if (x == 1) c.midi(0xB0, (uint8_t)(51 + rnd() % 8), (uint8_t)v);        // GROOVE (not saved)
            else if (x == 2) c.midi(0xB0, (uint8_t)(kBeatCC0 + rnd() % 8), (uint8_t)v);  // BEAT (not saved)
            else if (x == 3) c.midi(0xB0, (uint8_t)(71 + rnd() % 9), (uint8_t)v);        // faders (not saved)
            else if (x == 4) c.midi(0xB0, (uint8_t)(11 + rnd() % 8), (uint8_t)(rnd() % 2 ? 127 : 0));  // buttons 1-8
            else if (x == 5) c.midi(0xBF, (uint8_t)(102 + rnd() % 2), 127);              // Track < >: wave, shape
            else c.midi(0xB0, 19, 127);                                                  // NEXT PRESET
            c.tick();
        }
        const int s = c.preset;
        const GPanel want = gpanel(c);
        ref = c;
        const uint32_t w0 = pstore().want;
        glock(c, 127); c.midi(0xB0, 19, 127); glock(c, 0); c.tick();
        if (!same_gpanel(want, gpanel(c)) || !same_synth_fields(c, ref) || c.preset != s || pstore().want != w0 + 1 ||
            !ps_saved(s))
            bad_save++;
        for (int n = 0; n < kNumSynthPresets; n++) next_preset(c);  // round the eight, back to s
        if (c.preset != s || !same_gpanel(want, gpanel(c)) || !same_synth_fields(c, ref)) bad_recall++;
    }
    CHECK(bad_save + bad_recall == 0, "random panels (300): %d saves, %d recalls wrong", bad_save, bad_recall);

    // a released Lock, and one held over 3 s: NEXT PRESET steps on, saves nothing
    const uint32_t w1 = pstore().want;
    int p = c.preset;
    glock(c, 127); glock(c, 0); next_preset(c);
    CHECK(pstore().want == w1 && c.preset == (p + 1) % kNumSynthPresets, "a released Lock saved");
    p = c.preset;
    glock(c, 127);
    for (uint32_t t = 0; t <= kPsArmTicks + 1; t++) c.tick();
    next_preset(c);
    CHECK(pstore().want == w1 && c.preset == (p + 1) % kNumSynthPresets, "Lock armed after 3 s");

    // Select + NEXT PRESET: the current slot's built-in back, at once
    pstest::absent();
    ref.init();
    ref.apply_preset(4);
    const GPanel builtin = gpanel(ref);
    pstest::ready();
    c.init();
    while (c.preset != 4) next_preset(c);
    c.midi(0xB0, 27, 5); c.tick();  // SYNTH knob 7 (cutoff): the page jumps at power-on
    glock(c, 127); c.midi(0xB0, 19, 127); glock(c, 0); c.tick();
    CHECK(ps_saved(4) && c.preset == 4, "slot 5 not saved");
    gselect(c, 127); c.midi(0xB0, 19, 127); gselect(c, 0); c.tick();
    CHECK(!ps_saved(4) && same_gpanel(builtin, gpanel(c)) && same_synth_fields(c, ref) && c.preset == 4,
          "Select + NEXT PRESET: not the built-in");

    // power-on recalls a saved synth preset 1
    c.init();
    c.midi(0xB0, 28, 9); c.tick();
    glock(c, 127); c.midi(0xB0, 19, 127); glock(c, 0); c.tick();
    const GPanel saved1 = gpanel(c);
    ref = c;
    c.init();
    CHECK(c.preset == 0 && same_gpanel(saved1, gpanel(c)) && same_synth_fields(c, ref), "power-on is not the saved synth preset 1");

    // no store: the gesture does nothing
    pstest::absent();
    c.init();
    const GPanel p0 = gpanel(c);
    glock(c, 127); c.midi(0xB0, 19, 127); glock(c, 0); c.tick();
    CHECK(same_gpanel(p0, gpanel(c)) && c.preset == 0 && !ps_saved(0), "without a store the gesture acted");
    pstest::absent();
}

// Banks (2026-12-13/14): both buttons right of the pads + pad n pick bank
// n (either button first; nothing is written or erased), a bank with no
// styles is refused; STYLE + a pad writes that bank's style, which sets
// its tempo and kit; the same pad again is a variation; a scene keeps its
// style's kit. The drums play bank b's pad when /kit<b> gave it, else the
// first kit's.
static int pad_note_of(int k) {  // the pad note of kit pad k (inverse of GrooveCtl::drum_pad)
    for (int n = 36; n <= 51; n++)
        if (GrooveCtl::drum_pad((uint8_t)n) == k) return n;
    return -1;
}
static void test_banks() {
    // The table: each bank's tempi, the names unique and inside their arrays.
    static const int lo[4] = {112, 160, 80, 70}, hi[4] = {130, 175, 126, 100};
    bool tempi = true, names = true;
    for (int s = 0; s < kNumStyles; s++) {
        const int bpm = kStyles[s].bpm, b = style_bank(s);
        tempi = tempi && b < 4 && bpm >= lo[b] && bpm <= hi[b];
        names = names && std::strlen(kStyles[s].name) > 0 && std::strlen(kStyles[s].name) < (size_t)kStyleName;
        for (int t = 0; t < s; t++) names = names && std::strcmp(kStyles[s].name, kStyles[t].name) != 0;
    }
    CHECK(tempi && names && kStyleBanks <= kNumBanks, "style table: tempi %d, names %d", tempi, names);

    static GrooveCtl c;
    c.init();
    GrooveBus &b = gbus_groove();
    c.tick();
    CHECK(c.bank == 0 && c.g.kit_bank == 0 && b.out.kit == 0, "power-on: bank 1, the first kit");
    auto both = [&](int pad, bool style_first) {
        if (style_first) { c.midi(0xBF, 104, 127); c.midi(0xBF, 105, 127); }
        else { c.midi(0xBF, 105, 127); c.midi(0xBF, 104, 127); }
        c.midi(0x99, (uint8_t)pad_note_of(pad), 100);
        c.midi(0xBF, 105, 0); c.midi(0xBF, 104, 0);
        c.tick();
    };
    auto style = [&](int pad) {
        c.midi(0xBF, 104, 127); c.midi(0x99, (uint8_t)pad_note_of(pad), 100); c.midi(0xBF, 104, 0);
        c.tick();
    };
    style(0);
    const int n_bruk = c.g.loop.n;
    both(1, true);  // bank 2: nothing written, nothing erased, the style and kit unchanged
    CHECK(c.bank == 1 && c.g.style == 0 && c.g.loop.n == n_bruk && c.g.kit_bank == 0,
          "both buttons + pad 2: bank %d, style %d, %d of %d events", c.bank, c.g.style, c.g.loop.n, n_bruk);
    style(0);
    CHECK(c.g.style == kStyleJungle && std::fabs(c.g.clock.bpm - 165.0f) < 1e-3f && c.g.loop.n > 60,
          "then STYLE + pad 1: style %d at %g BPM, %d events", c.g.style, c.g.clock.bpm, c.g.loop.n);
    CHECK(c.g.kit_bank == 1 && b.out.kit == 1 && b.out.nd == 0, "bank 2: kit 2 (%d %d), no sound (%d)", c.g.kit_bank, b.out.kit,
          b.out.nd);
    style(8);
    CHECK(c.g.style == kStyleTwoStep && std::fabs(c.g.clock.bpm - 174.0f) < 1e-3f, "STYLE + pad 9: style %d at %g BPM", c.g.style,
          c.g.clock.bpm);
    static Ev before[kMaxEvents];
    const int n0 = c.g.loop.n;
    std::memcpy(before, c.g.loop.ev, sizeof(Ev) * (size_t)n0);
    style(8);
    const bool same = c.g.loop.n == n0 && std::memcmp(before, c.g.loop.ev, sizeof(Ev) * (size_t)n0) == 0;
    CHECK(c.g.style == kStyleTwoStep && !same, "the same pad again: a variation of style %d", c.g.style);
    both(kNumBanks - 1, false);  // ERASE first; bank 16 has no styles: refused
    CHECK(c.bank == 1 && c.g.style == kStyleTwoStep, "bank 16 refused: bank %d, style %d", c.bank, c.g.style);
    for (int k = 0; k < kNumBanks; k++) {
        both(k, k & 1);
        const bool ok = k < kStyleBanks;
        style(3);
        CHECK(c.bank == (ok ? k : kStyleBanks - 1) && c.g.style == c.bank * kStylesPerBank + 3 && c.g.kit_bank == c.bank,
              "bank pad %d: bank %d, style %d, kit %d", k + 1, c.bank, c.g.style, c.g.kit_bank);
    }
    both(0, true);
    style(0);
    CHECK(c.g.style == 0 && c.g.kit_bank == 0 && b.out.kit == 0, "bank 1, STYLE + pad 1: bruk (%d), the first kit (%d)", c.g.style,
          b.out.kit);

    // Scenes keep their kit.
    Groove &g = c.g;
    BlockOut out;
    out.clear();
    g.generate(kStyleJungle, false);
    g.scene_store(0);
    g.generate(0, false);
    CHECK(g.kit_bank == 0, "bank 1 style: the first kit");
    g.clock.running = false;
    CHECK(g.scene_recall(0, out) && g.style == kStyleJungle && g.kit_bank == 1, "scene recall: style %d, kit %d", g.style,
          g.kit_bank);
    g.tick(out);
    CHECK(out.kit == 1, "the block carries the scene's kit");

    // The drums: bank b's pad with a file plays it, one without plays the
    // first kit's, and bank 1 never reads another kit.
    static int16_t mem[200000];
    static int16_t own[64], own3[64];
    Kit &k = kit();
    kit_init(k, mem);
    for (int i = 0; i < 64; i++) { own[i] = (int16_t)(1000 + i); own3[i] = (int16_t)(2000 + i); }
    const GrainSource s2 = {own, 64, 1.0f}, s3 = {own3, 64, 1.0f};
    kit_bank_publish(k, 1, P_SNARE, s2);
    kit_bank_publish(k, kNumBanks - 1, P_SNARE, s3);
    Drums d;
    d.init();
    d.trigger(k, P_SNARE, 100, 1.0f, 1.0f, 1);
    CHECK(d.v[P_SNARE].data == own, "bank 2 snare: kit 2's file");
    d.trigger(k, P_SNARE, 100, 1.0f, 1.0f, kNumBanks - 1);
    CHECK(d.v[P_SNARE].data == own3, "bank 16 snare: kit 16's file");
    d.trigger(k, P_KICK, 100, 1.0f, 1.0f, 1);
    CHECK(d.v[P_KICK].data == kit_source(k, P_KICK).data && d.v[P_KICK].data != 0, "bank 2 kick, no file: the first kit's");
    d.trigger(k, P_SNARE, 100, 1.0f, 1.0f, 2);
    CHECK(d.v[P_SNARE].data == kit_source(k, P_SNARE).data, "bank 3 snare, no file: the first kit's");
    d.trigger(k, P_SNARE, 100, 1.0f, 1.0f, 0);
    CHECK(d.v[P_SNARE].data == kit_source(k, P_SNARE).data && d.v[P_SNARE].data != own, "bank 1 snare: the first kit's");
    // Through the block function, as the patch: the bus's kit decides.
    static GrooveBus bus;
    bus = b;
    bus.out.clear();
    bus.out.drum(P_SNARE, 100);
    bus.out.kit = 1;
    for (int i = 0; i < NUM_DRUM_GROUPS; i++) { bus.drum_rate[i] = 1.0f; bus.drum_dk[i] = 1.0f; bus.group_gain[i] = 1.0f; }
    float dl[kBlock], dr[kBlock], sl[kBlock], sr[kBlock];
    Drums d2;
    d2.init();
    groove_drums_block(d2, bus, dl, dr, sl, sr);
    float peak = 0.0f;
    for (int i = 0; i < kBlock; i++) peak = std::max(peak, std::fabs(dl[i]) + std::fabs(dr[i]));
    CHECK(d2.v[P_SNARE].data == own && peak > 0.0f, "groove_drums_block with kit 2: its file (peak %g)", peak);
    kit_init(k, mem);  // as the other tests found it
}

// The drum render's per-block exits (2026-12-14) against a frozen copy of the
// render before them (tests/groove_drums_ref.h): random hits at random tunes
// and decays, chokes, retriggers inside a fade, group gains steady and
// moving; every block's four outputs and every voice's state must be
// bit-identical.
static void test_drums_ref() {
    static int16_t mem[200000];
    Kit &k = kit();
    kit_init(k, mem);
    Drums a;
    ref::Drums b;
    a.init();
    b.init();
    uint32_t s = 12345u;
    auto rnd = [&s]() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; };
    float gg[NUM_DRUM_GROUPS] = {1, 1, 1, 1};
    float al[kBlock], ar[kBlock], asl[kBlock], asr[kBlock], bl[kBlock], br[kBlock], bsl[kBlock], bsr[kBlock];
    int diffs = 0, first = -1, hits = 0, long_decays = 0;
    for (int blk = 0; blk < 200000; blk++) {
        const uint32_t r = rnd();
        if ((r & 7) == 0) {  // a hit
            const int pad = (int)((r >> 3) % kNumPads), vel = 1 + (int)((r >> 7) % 127);
            const uint32_t m = (r >> 14) & 7;
            const float rate = m < 3 ? 1.0f : 0.25f + (float)((r >> 17) % 1000) * 0.00375f;  // 0.25 .. 4
            // decay: none, or per-sample factors whose 1e-4 crossing falls anywhere from
            // a few samples to seconds (including dk^15 near the threshold)
            const uint32_t q = (r >> 27) & 7;
            const float dk = q < 3 ? 1.0f : q == 3 ? 0.5f : 1.0f - std::ldexp(1.0f, -(int)(3 + (r >> 20) % 18));
            if (dk < 1.0f && dk > 0.9999f) long_decays++;
            a.trigger(k, pad, vel, rate, dk);
            b.trigger(k, pad, vel, rate, dk);
            hits++;
        }
        if (blk % 977 == 0) {  // the group gains move for a while (faders, mutes, KILL)
            for (int g = 0; g < NUM_DRUM_GROUPS; g++) gg[g] = (rnd() & 3) == 0 ? 0.0f : (float)(rnd() % 1000) * 0.001f;
        }
        a.render(gg, 0.3f, al, ar, asl, asr);
        b.render(gg, 0.3f, bl, br, bsl, bsr);
        bool same = std::memcmp(al, bl, sizeof al) == 0 && std::memcmp(ar, br, sizeof ar) == 0 &&
                    std::memcmp(asl, bsl, sizeof asl) == 0 && std::memcmp(asr, bsr, sizeof asr) == 0;
        for (int p = 0; p < 2 * kNumPads; p++) {
            const DrumVoice &x = a.v[p];
            const ref::DrumVoice &y = b.v[p];
            if (x.on != y.on) same = false;
            if (x.on && (x.pos != y.pos || x.frac != y.frac || std::memcmp(&x.env, &y.env, sizeof x.env) != 0)) same = false;
        }
        if (!same) { diffs++; if (first < 0) first = blk; }
    }
    CHECK(diffs == 0, "drum render bit-identical to the frozen copy: %d block(s) differ, first %d (%d hits)", diffs, first, hits);
    CHECK(hits > 20000 && long_decays > 100, "drum render stress: %d hits, %d long decays", hits, long_decays);
    // A sweep of decays: one voice from its hit to its end, for 3000 factors
    // dk = 1 - 10^-u (u from 0.15 to 3), so a block start lands near every
    // place where the exit test's bound (env dk^15 against 1e-4 + 1e-5) decides.
    int sweep_diffs = 0, sweep_first = -1;
    for (int j = 0; j < 3000; j++) {
        const float dk = 1.0f - std::pow(10.0f, -(0.15f + 2.85f * (float)j / 3000.0f));
        const int pad = j & 1 ? P_OHAT : P_TOM;
        const float rate = 0.5f + (float)(j % 7) * 0.25f;
        a.init();
        b.init();
        a.trigger(k, pad, 100, rate, dk);
        b.trigger(k, pad, 100, rate, dk);
        for (int blk = 0; blk < 5000 && (a.v[pad].on || b.v[pad].on); blk++) {
            a.render(gg, 0.3f, al, ar, asl, asr);
            b.render(gg, 0.3f, bl, br, bsl, bsr);
            if (std::memcmp(al, bl, sizeof al) != 0 || std::memcmp(ar, br, sizeof ar) != 0 || a.v[pad].on != b.v[pad].on) {
                sweep_diffs++;
                if (sweep_first < 0) sweep_first = j;
                break;
            }
        }
    }
    CHECK(sweep_diffs == 0, "drum decay sweep bit-identical to the frozen copy: %d of 3000 differ, first j = %d", sweep_diffs, sweep_first);
    kit_init(k, mem);
}

int main() {
    test_clock();
    test_swing_drunk();
    test_generator();
    test_playback();
    test_record();
    test_notes_and_capture();
    test_loop_insert();
    test_synth();
    test_waves();
    test_drums();
    test_ctl();
    test_beat();
    test_repeat_scenes();
    test_drum_tune();
    test_perform_ctl();
    test_prog_theory();
    test_prog_voicer();
    test_prog_wander();
    test_prog_soft();
    test_prog_timing();
    test_prog_melody();
    test_prog_clicks();
    test_no_steps();
    test_saved_presets();
    test_banks();
    test_drums_ref();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("groove: all tests passed\n");
    return 0;
}
