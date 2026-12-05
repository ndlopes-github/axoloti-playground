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
            const char *p = st.part[i].steps;
            if (!p) continue;
            parts++;
            int n = 0;
            for (; p[n]; n++) ok = ok && std::strchr("XxgOoq*+.", p[n]) != nullptr;
            ok = ok && n == kStepsPerBar * st.bars && st.part[i].pad >= 0 && st.part[i].pad < kNumPads;
        }
        ok = ok && parts >= 3 && is_kick(st.part[0].pad);
        if (!ok) { std::printf("FAIL: style %d (%s) malformed\n", s, st.name); failures++; ok = true; }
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

// The CHORDS page on a loop holding C E G (60 64 67) from 0 to the middle
// of the loop: as recorded by default; TRANSPOSE (the release follows the
// note struck); RHYTHM; LENGTH; ARP; VARIATION; VELOCITY; LAY BACK. In
// every case each strike gets its release (no stuck notes).
static void test_chords() {
    static Groove g;
    const int notes[3] = {60, 64, 67};
    auto setup = [&](int bars) {
        g.init();
        g.loop.init(bars);
        g.swing = 0.0f;
        for (int n : notes) {
            g.loop.insert({0, EV_ON, (uint8_t)n, 100, 0});
            g.loop.insert({(uint16_t)(bars * kBarTicks / 2), EV_OFF, (uint8_t)n, 0, 0});
        }
    };
    auto ons = [](const std::vector<Hit> &h, int n) { int c = 0; for (const Hit &x : h) c += x.type == EV_ON && x.a == n; return c; };
    auto balanced = [](const std::vector<Hit> &h) {  // per note: never two ons in a row, every on released
        int on[128] = {0};
        for (const Hit &x : h) {
            if (x.type == EV_ON) { if (on[x.a]) return false; on[x.a] = 1; }
            if (x.type == EV_OFF) on[x.a] = 0;
        }
        for (int k = 0; k < 128; k++) if (on[k]) return false;
        return true;
    };
    const uint32_t blk = 2;  // ticks: an event lands within the block after its time (0.64 ticks a block at 120 BPM)
    // as recorded
    setup(4);
    g.play();
    std::vector<Hit> h = run(g, blocks_for_ticks(g, 4 * kBarTicks - 10));
    CHECK(ons(h, 60) == 1 && ons(h, 64) == 1 && ons(h, 67) == 1 && balanced(h), "as recorded: one strike a note");
    // TRANSPOSE +5, OCTAVE +1: 77 81 84; TRANSPOSE back to 0 while held: the releases still go to 77 81 84
    setup(4);
    g.c_transpose = 17;
    g.play();
    h = run(g, blocks_for_ticks(g, kBarTicks));
    g.c_transpose = 0;
    std::vector<Hit> h2 = run(g, blocks_for_ticks(g, 2 * kBarTicks));
    h.insert(h.end(), h2.begin(), h2.end());
    CHECK(ons(h, 77) == 1 && ons(h, 81) == 1 && ons(h, 84) == 1 && ons(h, 60) == 0 && balanced(h), "TRANSPOSE 17");
    // RHYTHM quarters: bars 1-2 struck on steps 1, 5, 9, 13: 8 strikes a note, on the beat
    setup(4);
    g.c_rhythm = 1;
    g.play();
    h = run(g, blocks_for_ticks(g, 4 * kBarTicks - 10));
    bool on_beat = true;
    for (const Hit &x : h) if (x.type == EV_ON) on_beat = on_beat && x.at % kPPQ <= blk;
    CHECK(ons(h, 60) == 8 && ons(h, 67) == 8 && on_beat && balanced(h), "RHYTHM quarters: %d strikes", ons(h, 60));
    // LENGTH 120 ticks, RHYTHM eighths: each strike released 120 ticks on
    setup(4);
    g.c_rhythm = 2;
    g.c_len = 120;
    g.play();
    h = run(g, blocks_for_ticks(g, 4 * kBarTicks - 10));
    bool len_ok = true;
    uint32_t t_on = 0;
    for (const Hit &x : h) {
        if (x.a != 64) continue;
        if (x.type == EV_ON) t_on = x.at;
        else len_ok = len_ok && x.at - t_on >= 120 && x.at - t_on <= 120 + blk;
    }
    CHECK(ons(h, 64) == 16 && len_ok && balanced(h), "LENGTH 120 with eighths: %d strikes", ons(h, 64));
    // ARP up, then up and down, every 16th: one note at a time
    for (int mode : {1, 3}) {
        setup(4);
        g.c_arp = mode;
        g.play();
        h = run(g, blocks_for_ticks(g, 8 * kStepTicks - 10));
        std::vector<int> seq;
        for (const Hit &x : h) if (x.type == EV_ON) seq.push_back(x.a);
        const std::vector<int> want = mode == 1 ? std::vector<int>{60, 64, 67, 60, 64, 67, 60, 64}
                                                : std::vector<int>{60, 64, 67, 64, 60, 64, 67, 64};
        CHECK(seq == want, "ARP %d: %zu strikes", mode, seq.size());
        int sounding = 0, most = 0;
        for (const Hit &x : h) { sounding += x.type == EV_ON ? 1 : x.type == EV_OFF ? -1 : 0; most = sounding > most ? sounding : most; }
        CHECK(most == 1, "ARP %d: %d notes at once", mode, most);
    }
    // VARIATION 1 over 40 one-bar laps: a note drops with p 0.3, moves an octave with p 0.3
    setup(1);
    g.c_var = 1.0f;
    g.play();
    h = run(g, blocks_for_ticks(g, 40.0 * kBarTicks - 10));
    int kept = 0, moved = 0;
    for (int n : notes) { kept += ons(h, n); moved += ons(h, n + 12) + ons(h, n - 12); }
    const double pd = 1.0 - (kept + moved) / 120.0, pm = moved / 120.0;
    CHECK(std::fabs(pd - 0.3) < 0.13 && std::fabs(pm - 0.3) < 0.13 && balanced(h), "VARIATION 1: dropped %.2f, moved %.2f", pd, pm);
    std::printf("info: chords VARIATION 1, 120 notes: dropped %.2f, moved an octave %.2f (want 0.3, 0.3)\n", pd, pm);
    // VELOCITY -1: 25; +1: 127. LAY BACK 120 ticks: struck at 120
    for (float v : {-1.0f, 1.0f}) {
        setup(4);
        g.c_vel = v;
        g.play();
        h = run(g, 20);
        CHECK(!h.empty() && h[0].vel == (v < 0 ? 25 : 127), "VELOCITY %g: %d", v, h.empty() ? -1 : h[0].vel);
    }
    setup(4);
    g.c_lay = 120;
    g.play();
    h = run(g, blocks_for_ticks(g, 4 * kBarTicks - 10));
    CHECK(!h.empty() && h[0].at >= 120 && h[0].at <= 120 + blk && balanced(h), "LAY BACK 120: struck at %u", h.empty() ? 0 : h[0].at);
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
    c.midi(0xBF, 118, 127); c.tick();
    CHECK(c.g.loop.bars == 4 && c.g.loop.n == n_before, "Loop does nothing: %d bars", c.g.loop.bars);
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
    // GROOVE (knob 1 tempo, 7 swing); the old page buttons do nothing.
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
    test_chords();
    test_no_steps();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("groove: all tests passed\n");
    return 0;
}
