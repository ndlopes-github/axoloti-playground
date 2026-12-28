// Tests of the loop sculptor (lib/chop_engine.h, lib/chop_ctl.h). The test
// loop is a ramp: its value is its position, so the output, held to the
// voice, tells where the loop is being read. make test_chop
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "../lib/chop_ctl.h"
#include "click_metric.h"
#include "preset_test.h"
using namespace freak;
static int failures = 0, checks = 0;
#define CHECK(c, ...) do { checks++; if (!(c)) { failures++; std::printf("FAIL %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static const int N = 32000;  // frames of the loop: a slice is 2000
static std::vector<int16_t> g_ramp(N), g_sine(N), g_tick(4800);
static ChopEngine e; static ChopCtl c;
static float g_out[kBlock];
static std::vector<float> rec;
static void setup() {
    for (int i = 0; i < N; i++) { g_ramp[i] = (int16_t)i; g_sine[i] = (int16_t)(8000 * std::sin(2 * 3.14159265358979 * 64 * i / N)); }
    for (int i = 0; i < 4800; i++) g_tick[i] = (int16_t)(20000 * std::exp(-i / 600.0) * std::sin(i * 0.1));
    GrainSource r = {g_ramp.data(), N, 0.5f}, s = {g_sine.data(), N, 0.5f}, t = {g_tick.data(), 4800, 1.0f};
    chop_publish(chop_bank().loop[0], chop_bank().loop_ok[0], r);
    chop_publish(chop_bank().loop[1], chop_bank().loop_ok[1], s);
    chop_publish(chop_bank().pad[0], chop_bank().pad_ok[0], t);
}
static void fresh_start(int loop = 0) { static float mem[ChopEngine::kDelayLen]; e.init(mem); c.init(&e); e.loop = e.loopnext = loop; rec.clear(); }
static void blk(int n = 1) { while (n--) { c.tick(); e.render(g_out); rec.insert(rec.end(), g_out, g_out + kBlock); } }
static double steps() { return (double)e.ph / (double)kCStep; }
static void to(double s) { while (steps() < s) blk(); }  // at most a block late
static double at() { return (e.v.pos + e.v.frac / 65536.0) / 2000.0; }  // read position, in slices
static double err(double want) { double d = std::fmod(at() - want + 16000, 16.0); return d > 8 ? d - 16 : d; }
static void on(int n, int v = 127) { c.midi(0x90, (uint8_t)n, (uint8_t)v); }
static void off(int n) { c.midi(0x80, (uint8_t)n, 0); }
static void b16(int n) { c.midi(0xBF, (uint8_t)n, 127); c.midi(0xBF, (uint8_t)n, 0); }
static const double T = 0.03;  // slices: kCSnap is 0.024
#define AT(want) CHECK(e.v.on && std::fabs(err(want)) < T, "at step %.3f reads %.3f, want %.3f", steps(), at(), (double)(want))

// A loader: `slow` blocks after ASK the spare holds kit n (loop l is a ramp
// offset by 100 n + l in its first frame), or nothing if n is `missing`.
static std::vector<int16_t> g_kit[2];
static int slow = 40, busy = 0, missing = -1, dirty = 0;
static bool plays(const std::vector<int16_t> &m) {
    const int16_t *a = m.data(), *b = a + m.size(); int n = 0;
    auto in = [&](const CVoice &x) { n += x.on && x.d >= a && x.d < b; };
    in(e.v); for (const CVoice &x : e.fade) in(x); for (const CVoice &x : e.hv) in(x); for (const CVoice &x : e.hfade) in(x);
    return n > 0;
}
static void loader() {
    ChopKit &k = chop_kit();
    if (k.state == CKIT_ASK) { k.state = CKIT_LOADING; busy = slow; k.loaded = k.want;
        std::vector<int16_t> &m = g_kit[g_chop_cur ^ 1]; dirty += plays(m);  // nothing may sound from what is written now
        ChopBank &b = chop_spare(); for (int i = 0; i < kCLoops; i++) b.loop_ok[i] = 0; for (int i = 0; i < kCPads; i++) b.pad_ok[i] = 0;
        m.assign(4000 * 22, 0); for (size_t i = 0; i < m.size(); i++) m[i] = (int16_t)(6000 * std::sin(i * 2 * 3.14159265358979 / 200)); return; }
    if (k.state != CKIT_LOADING || --busy > 0) return;
    if (k.want != k.loaded) { k.loaded = k.want; busy = slow; return; }
    if (k.loaded == missing) { k.state = CKIT_FAILED; return; }
    ChopBank &b = chop_spare(); int16_t *m = g_kit[g_chop_cur ^ 1].data();
    for (int i = 0; i < 22; i++) { GrainSource s = {m + 4000 * i, 4000, 1.0f + k.loaded}; if (i < 6) chop_publish(b.loop[i], b.loop_ok[i], s); else chop_publish(b.pad[i - 6], b.pad_ok[i - 6], s); }
    k.state = CKIT_READY;
}
static void lblk(int n = 1) { while (n--) { loader(); blk(); } }
static void lto(double s) { while (steps() < s) lblk(); }
static int kit_now() { return (int)std::lrint(chop_bank().loop[0].ratio) - 1; }
static void padn(int p, int v = 100) { const int n = p < 4 ? 36 + p : p < 8 ? 40 + p : p < 12 ? 32 + p : 36 + p; c.midi(0x99, (uint8_t)n, (uint8_t)v); c.midi(0x99, (uint8_t)n, 0); }
static void hold(int cc, bool on) { c.midi(0xBF, (uint8_t)cc, on ? 127 : 0); }
static void pick(int p) { hold(104, true); padn(p); hold(104, false); }
static void pickkit(int p) { hold(104, true); hold(105, true); padn(p); hold(104, false); hold(105, false); }
static bool same(const ChopRow *a, const ChopRow *b) { for (int i = 0; i < kCRows; i++) { for (int t = ChopCtl::TG_KEY; t <= ChopCtl::TG_HITHI; t++) if (ChopCtl::get(a[i], t) != ChopCtl::get(b[i], t)) return false; } return true; }
static bool empty(const ChopRow *a) { for (int i = 0; i < kCRows; i++) if (a[i].any() || a[i].hits) return false; return true; }
static bool is_pat(int n) { ChopRow r[kCRows]; chop_pattern(n, r); return same(r, e.row); }

static void test_patterns() {
    // the table: full strings, known characters, a legal tempo and loop, all different
    ChopRow a[kCRows], b[kCRows];
    for (int n = 0; n < kCPats; n++) { const ChopPat &p = kChopPats[n];
        CHECK(p.bpm >= 60 && p.bpm <= 200 && p.loop < kCLoops && p.delay < 128, "pattern %d", n + 1);
        for (int i = 0; i < kCRows; i++) CHECK(p.key[i] && std::strchr(".0123456789abcdefghijklmnopqrstuv", p.key[i]) && p.fx[i] && std::strchr(".123456brfhus", p.fx[i]) && p.fx2[i] && std::strchr(".123456brfhus", p.fx2[i]) && p.hit[i] && std::strchr(".123456789abcdefg", p.hit[i]) && p.hit2[i] && std::strchr(".123456789abcdefg", p.hit2[i]), "pattern %d step %d", n + 1, i);
        chop_pattern(n, a); CHECK(!empty(a), "pattern %d is empty", n + 1);
        for (int m = 0; m < n; m++) { chop_pattern(m, b); CHECK(!same(a, b), "patterns %d and %d", n + 1, m + 1); } }
    chop_pattern(6, a); CHECK(a[0].key == 0 && a[0].fresh && !a[1].fresh && (a[0].fx & CX_HALF) && a[29].back && a[29].key == 4 && a[0].hits == 1 << 8, "pattern 7 read");
}
static void test_choice() {
    pstest::absent();
    // stopped: at once, with tempo and loop
    fresh_start(); lblk(100); pick(8); lblk(2); CHECK(is_pat(8) && e.loop == 1 && std::fabs(e.bpm - 103) < 0.6 && c.cur == 8, "pattern 9 stopped: %.1f BPM loop %d", e.bpm, e.loop);
    // playing: at the bar line, from its first row; the pad does not sound
    fresh_start(); lblk(100); b16(115); lto(3); pick(1); lblk(3); CHECK(empty(e.row) && !e.hv[0].on, "not before the bar line"); lto(15.9); CHECK(empty(e.row), "nor at 15.9");
    lto(16.5); CHECK(is_pat(1) && e.row_at((uint64_t)16 << 28) == 0 && e.act.key == 0 && e.act.vel == 127, "at the bar line"); lto(17.5); CHECK(e.act.key == 1, "second row"); lto(16 + 32 + 2.5); CHECK(e.act.key == 2, "two bars on");
    // BPM LOCK keeps the tempo; undo brings pattern, tempo and loop back, and again
    b16(118); const float bpm = e.bpm; pick(9); lto(80.5); CHECK(is_pat(9) && e.bpm == bpm, "locked"); b16(118); b16(77); lblk(2); CHECK(is_pat(1) && e.loopnext == 0, "undo"); b16(77); lblk(2); CHECK(is_pat(9) && e.loopnext == 1, "redo");
    pick(10); lto(96.5); { const float t = e.bpm; b16(77); lblk(2); CHECK(is_pat(9) && e.bpm == bpm && t != bpm, "undo's tempo %.1f %.1f %.1f", e.bpm, bpm, t); }
    // ERASE + a pad takes its hits, ERASE + Record everything, Undo each back
    { int n = 0; hold(105, true); padn(0); hold(105, false); lblk(2); for (int i = 0; i < kCRows; i++) n += e.row[i].hits & 1; CHECK(n == 0 && !is_pat(9) && e.row[4].key == 4, "pad cleared"); b16(77); lblk(2); CHECK(is_pat(9), "undone");
      hold(105, true); b16(117); hold(105, false); lblk(2); CHECK(empty(e.row), "cleared"); b16(77); lblk(2); CHECK(is_pat(9), "undone 2"); }
    // a pad pressed hard for a choice does not roll; the next strike does
    fresh_start(); lblk(100); b16(115); hold(104, true); c.midi(0x99, 36, 100); c.midi(0xA9, 36, 127); hold(104, false); c.midi(0xA9, 36, 120); lblk(3); CHECK(e.pressure[0] == 0, "quiet"); c.midi(0x99, 36, 0); c.midi(0x99, 36, 90); c.midi(0xA9, 36, 120); lblk(2); CHECK(e.pressure[0] == 120, "rolls again");
}
static void test_kits() {
    pstest::absent(); dirty = 0;
    // power-on: kit 1 comes by itself
    fresh_start(); lblk(100); CHECK(kit_now() == 0 && chop_kit().cur == 0 && e.settled(), "kit 1");
    // playing: loaded beside the old one, swapped at the bar line, the slip kept
    b16(115); lto(2); pickkit(4); lto(15.9); CHECK(kit_now() == 0 && chop_kit().state == CKIT_READY, "kit 5 waits"); lto(16.5); CHECK(kit_now() == 4 && chop_kit().cur == 4 && e.v.on && e.v.d == chop_bank().loop[0].data, "kit 5 plays");
    CHECK(std::fabs((e.v.pos + e.v.frac / 65536.0) / 250.0 - std::fmod(steps(), 16)) < 0.25, "in the slip");
    // minds changed while it loads, while it waits, and back to the kit playing
    pickkit(5); lblk(5); pickkit(6); lto(31); CHECK(kit_now() == 4, "still 5"); lto(32.5); CHECK(kit_now() == 6, "the last asked for, %d", kit_now() + 1);
    pickkit(7); lto(40); CHECK(chop_kit().state == CKIT_READY, "8 waits"); pickkit(8); lto(48.5); CHECK(kit_now() == 8, "9 instead, %d", kit_now() + 1);
    // a missing kit changes nothing
    missing = 10; pickkit(10); lto(64.5); CHECK(kit_now() == 8 && e.settled(), "missing"); missing = -1;
    // a pattern chosen with a slow kit waits for it: both at the same line
    slow = (int)(20 * 3000 * 60 / (4 * e.bpm)); pickkit(2); pick(3); lto(80.5); CHECK(kit_now() == 8 && empty(e.row), "both wait"); lto(96.5); CHECK(kit_now() == 2 && is_pat(3), "both land"); slow = 40;
    // hands everywhere, kits all the time: nothing sounds from the arena being written
    srand(5); bool ok = true; for (int i = 0; i < 6000; i++) { const int r = rand() % 8; if (r < 2) on(36 + rand() % 49, 100); else if (r < 4) off(36 + rand() % 49); else if (r < 6) padn(rand() % 16); else if (r == 6) pickkit(rand() % 16); else if (rand() % 20 == 0) b16(rand() % 2 ? 115 : 116); lblk(1 + rand() % 12); for (float x : g_out) ok &= std::isfinite(x) && std::fabs(x) < 1; }
    CHECK(ok && dirty == 0, "random kits: %d writes under a voice", dirty);
}
static void test_saves() {
    pstest::ready(); fresh_start(); lblk(100); pickkit(3); pick(12); lblk(100);
    CHECK(pstest::record_bytes(c) <= kPsSlotBytes - 2, "%u bytes", pstest::record_bytes(c));
    c.set(ChopCtl::CUTOFF, 70); c.set(ChopCtl::CRUSH, 33); c.set(ChopCtl::PITCH, 80); c.set(ChopCtl::TEMPO, 101); e.loopnext = 4;
    e.row[5].key = 9; e.row[5].other = 3; e.row[5].back = 1; e.row[5].vel = 77; e.row[5].fx = CX_STOP | CX_R8; e.row[5].hits = 0x8001; e.row[5].hvel = 55;
    static ChopRow kept[kCRows]; memcpy((void *)kept, e.row, sizeof kept);
    hold(52, true); padn(15); hold(52, false); lblk(2); CHECK(ps_saved(15) && !ps_saved(14) && c.cur == 15 && !e.hv[0].on, "Device Lock + pad 16 saves");
    pickkit(0); pick(2); lblk(100); CHECK(is_pat(2) && c.val[ChopCtl::CUTOFF] == 127 && c.val[ChopCtl::PITCH] == 64 && kit_now() == 0, "another");
    const uint8_t lev = c.val[ChopCtl::LOOP]; pick(15); lblk(100);
    CHECK(same(kept, e.row) && c.val[ChopCtl::CUTOFF] == 70 && c.val[ChopCtl::CRUSH] == 33 && c.val[ChopCtl::PITCH] == 80 && c.val[ChopCtl::TEMPO] == 101 && c.val[ChopCtl::LOOP] == lev && e.loop == 4 && kit_now() == 3, "back whole");
    CHECK(!c.picked[ChopCtl::CUTOFF], "the fader must meet the recalled value");
    hold(51, true); padn(15); hold(51, false); lblk(2); CHECK(!ps_saved(15), "Device Select restores"); pick(15); lblk(2); CHECK(is_pat(15), "the built-in");
    // the gesture disarms on release; plain strikes play
    hold(52, true); hold(52, false); padn(1); lblk(2); CHECK(!ps_saved(1), "released");
    // power-on: a saved pattern 1 with its kit; a kit that is gone gives kit 1
    pickkit(6); lblk(100); hold(52, true); padn(0); hold(52, false); lblk(2); fresh_start(); lblk(100); CHECK(is_pat(15) && kit_now() == 6 && c.cur == 0, "power-on"); missing = 6; fresh_start(); lblk(200); CHECK(kit_now() == 0 && chop_kit().cur == 0, "its kit gone"); missing = -1;
    // garbage in the records never leaves the ranges
    srand(9); uint8_t *s = ps_slot(3); int bad = 0; for (int k = 0; k < 3000; k++) { PsWriter w = {s + 2, kPsSlotBytes - 2, true}; c.save_fields(w); ps_put16(s, kPsSlotBytes - 2 - w.room); for (int j = 0; j < 6; j++) s[2 + rand() % 330] = (uint8_t)rand(); c.choose(3); lblk(1);
        for (const ChopRow &r : e.row) bad += !(r.key < 16 || r.key == kCNone) || !(r.other < 16 || r.other == kCNone) || r.fx > 0xFFF || r.vel > 127 || r.hvel > 127;
        bad += e.loopnext < 0 || e.loopnext >= kCLoops || chop_kit().want >= kCKits; }
    CHECK(bad == 0, "garbage: %d", bad); pstest::absent();
}

int main() {
    setup();
    // the key map: 12 effects, 16 slices, 16 - 4 backwards (E and B have no black key above), 6 loops, 3 unused
    { int n[5] = {0}; for (int k = 36; k <= 84; k++) n[chop_key(k).type]++;
      CHECK(n[CKEY_FX] == 12 && n[CKEY_SLICE] == 16 && n[CKEY_BACK] == 12 && n[CKEY_LOOP] == 6 && n[CKEY_NONE] == 3, "%d %d %d %d %d", n[1], n[2], n[3], n[4], n[0]);
      CHECK(chop_key(74).type == CKEY_SLICE && chop_key(74).n == 15 && chop_key(49).type == CKEY_BACK && chop_key(49).n == 0 && chop_key(84).n == 5 && chop_key(35).type == CKEY_NONE && chop_key(85).type == CKEY_NONE, "map ends"); }
    // plain: the voice follows the phase for 20 bars without a restart, at any tempo
    for (int v = 0; v < 128; v += 9) { fresh_start(); c.set(ChopCtl::TEMPO, (uint8_t)v); b16(115); blk(); double w = 0; while (steps() < 320) { blk(); w = std::fmax(w, std::fabs(err(steps()))); }
      CHECK(w < T && e.restarts <= 12, "tempo %d: %.4f, %u restarts", v, w, e.restarts); }
    // a slice key, late: at once, and on; released: back in the slip at the next step
    fresh_start(); b16(115); to(4.2); on(48 + 16); blk(); CHECK(std::fabs(err(9)) < 0.02, "late key reads %.3f", at());  // E4 = slice 9
    to(5.5); AT(9 + 1.5); to(6.3); off(64); to(6.9); AT(9 + 2.9); to(7.2); AT(7.2);
    // early: waits for the step
    fresh_start(); b16(115); to(4.7); on(64); to(4.95); AT(4.95); to(5.3); AT(9.3);
    // a tap released before its step still plays, for one step
    fresh_start(); b16(115); to(4.7); on(64); blk(); off(64); to(5.4); AT(9.4); to(6.2); AT(6.2);
    // a black key: the slice backwards (C#3 = slice 0, from its end), and on backwards
    fresh_start(); b16(115); to(3.8); on(66); to(4.5); AT(11 - 0.5); to(5.5); AT(11 - 1.5);  // F#4 = slice 10
    // REVERSE: backwards from here; released: back
    fresh_start(); b16(115); to(7.8); on(43); to(8.5); AT(7.5); to(10.5); AT(5.5); off(43); to(11.4); AT(11.4);
    // two slices: the span 2..4 goes round (3 steps), from the last key struck, over the bar line too
    fresh_start(); b16(115); to(3.7); on(52); on(55); to(4.5); AT(4.5); to(5.5); AT(2.5); to(6.5); AT(3.5); to(7.5); AT(4.5); to(19.5); AT(4.5); to(34.5); AT(4.5);
    off(55); to(35.5); AT(2.5);
    // the last slice backwards inside a span (15 is D5; black C#5 is slice 14)
    fresh_start(); b16(115); to(3.7); on(71); on(73); to(4.5); AT(14.5); to(5.5); AT(13.5); to(6.5); AT(14.5);
    // HALF: half the speed, for two bars
    fresh_start(); b16(115); to(3.7); on(45); to(4.5); AT(4.25); to(9.5); AT(6.75); to(30.5); AT(4 + 13.25);
    // BACK, 2 steps: 4 5 | 5 6 | 6 7
    fresh_start(); b16(115); to(3.7); on(42); to(5.5); AT(5.5); to(6.5); AT(5.5); to(7.5); AT(6.5); to(8.5); AT(6.5);
    // repeats: hits per bar, always the same sound; then the slip again
    for (int i = 0; i < 6; i++) { fresh_start(); b16(115); to(3.7); on(36 + i); to(3.99); const uint32_t r0 = e.restarts; to(19.99); const int n = (int)(e.restarts - r0);
      CHECK(n == kCHitsPerBar[i], "repeat %d: %d hits in a bar", i, n); const double period = 16.0 / kCHitsPerBar[i]; to(20 + period / 2); CHECK(std::fabs(err(4 + std::fmod(steps() - 20, period))) < T, "repeat %d reads %.3f", i, at()); off(36 + i); to(21.5 + 0.1); to(22.4); AT(22.4); }
    // a repeat pressed late sounds at once and keeps the grid
    fresh_start(); b16(115); to(4.2); on(40); { const uint32_t r = e.restarts; blk(); CHECK(e.restarts == r + 1 && std::fabs(err(4)) < 0.02, "late repeat"); to(4.6); CHECK(e.restarts == r + 2, "on its grid: %u", e.restarts - r); }
    // a slice with a repeat: that slice repeats; a new key moves it
    fresh_start(); b16(115); to(3.7); on(40); on(64); to(6.2); AT(9.2); on(48); to(7.2); AT(0.2);
    // PITCH up a fifth: every step starts its own slice (no attack from the next one)
    fresh_start(); b16(115); e.semis = 7; to(5.02); { double w = -9; while (steps() < 20.9) { blk(); if (e.v.on) w = std::fmax(w, err(std::floor(steps()))); } CHECK(w <= 1.0, "pitched up it runs %.3f slices in", w); }
    // tape brake: it stops; released, back in time
    fresh_start(); b16(115); to(4); c.midi(0xE0, 0, 0); to(6); { const double p = at(); to(7); CHECK(std::fabs(at() - p) < 0.01, "braked"); } c.midi(0xE0, 0, 64); to(9.2); AT(9.2);
    // FALL glides down and comes back
    fresh_start(); b16(115); to(3.7); on(44); to(8.1); CHECK(std::fabs(e.oct + 2) < 0.1, "fell %.2f octaves in 4 steps", e.oct); off(44); to(10.2); CHECK(e.oct == 0, "back"); AT(10.2);
    // STOP is silent
    fresh_start(1); b16(115); to(3.7); on(47); to(6); { double m = 0; for (size_t i = rec.size() - 800; i < rec.size(); i++) m = std::fmax(m, std::fabs(rec[i])); CHECK(m < 1e-3, "STOP leaves %.4f", m); }
    // Record: the gestures of two bars come back, step by step, and ERASE + Record clears them
    { std::vector<double> a, b; fresh_start(); b16(117); blk(); CHECK(e.playing && e.recording, "Record starts"); int k = 0;
      const struct { double t; int note; bool on; } G[] = {{3.7, 64, true}, {5.2, 64, false}, {8.1, 40, true}, {9.6, 40, false}, {11.8, 49, true}, {13.1, 49, false}, {17.7, 43, true}, {20.2, 43, false}, {23.8, 50, true}, {23.9, 57, true}, {29.1, 50, false}, {29.1, 57, false}};
      for (int i = 0; i < 64; i++) { while (k < 12 && steps() < 32 && G[k].t < i + 0.75) { to(G[k].t); if (G[k].on) on(G[k].note, 90); else off(G[k].note); k++; }
        to(i + 0.75); (i < 32 ? a : b).push_back(at()); if (i == 31) b16(117); }
      double w = 0; int worst = 0; for (int i = 0; i < 32; i++) { double d = std::fabs(a[i] - b[i]); if (i != 8 && d > w) { w = d; worst = i; } }  // step 8 began late by hand
      CHECK(w < T, "the pattern differs from the hands by %.3f at step %d", w, worst);
      c.midi(0xBF, 105, 127); b16(117); c.midi(0xBF, 105, 0); to(70.5); AT(70.5); }
    // pads: a recorded hit plays again once a pattern, not twice when struck early
    { fresh_start(); b16(117); to(3.8); c.midi(0x99, 36, 110); blk(); c.midi(0x99, 36, 0); to(4.5); int n = 0; for (int i = 0; i < ChopEngine::kHits; i++) n += e.hv[i].on + e.hfade[i].on; CHECK(n == 1, "an early hit sounds %d times", n);
      to(30); CHECK(!e.hv[0].on, "it ended"); to(36.5); n = 0; for (int i = 0; i < ChopEngine::kHits; i++) n += e.hv[i].on; CHECK(n == 1, "and comes back (%d)", n); }
    // fader pickup
    fresh_start(); c.midi(0xB0, 71, 10); blk(); CHECK(e.bpm > 160, "no jump"); c.midi(0xB0, 71, 110); blk(); CHECK(std::fabs(e.bpm - (60 + 140 * 110 / 127.0)) < 0.01, "picked up: %.2f", e.bpm);
    // DELAY: three steps after STOP the last sound is still heard; without it, not
for (int w = 0; w < 2; w++) { fresh_start(1); c.set(ChopCtl::DELAY, w ? 100 : 0); b16(115); to(7.7); on(47); to(10.5); double m = 0; for (size_t i = rec.size() - 800; i < rec.size(); i++) m = std::fmax(m, std::fabs(rec[i])); CHECK(w ? m > 0.02 : m < 1e-3, "echo %d: %.4f", w, m); }
// CUTOFF closes: the loop's 64 cycles a bar (44 Hz) stay, a repeat's edges go; CRUSH off is exact, on is coarse
{ fresh_start(1); b16(115); to(8); int a = 0, b = 0; for (size_t i = rec.size() - 4000; i < rec.size(); i++) a += rec[i] == rec[i-1]; c.set(ChopCtl::CRUSH, 100); c.set(ChopCtl::CUTOFF, 127); to(9); float lo = 9; for (int i = 0; i < 200; i++) { blk(); b += e.held_x == lo; lo = e.held_x; } CHECK(a < 100 && b > 20, "crush: %d, %d repeats", a, b); }
// clicks: random hands on a sine loop; every restart crossfades
    { fresh_start(1); b16(115); srand(3); to(1); double worst = 0; const size_t from = rec.size(); const int keys[] = {36,38,40,42,43,45,48,49,52,55,58,60,64,66,69,72,74}; int h = -1;
      for (int i = 0; i < 400; i++) { if (h >= 0) off(h); h = keys[rand() % 17]; on(h, 40 + rand() % 88); to(steps() + 0.3 + (rand() % 100) / 60.0); }
      worst = 0; for (size_t i = from + 2; i < rec.size(); i++) worst = std::fmax(worst, std::fabs(rec[i] - 2 * rec[i-1] + rec[i-2])); CHECK(worst < 0.02, "second difference %.4f", worst); }
    // random everything: finite, below 1, and still in the slip afterwards
    { fresh_start(); b16(117); srand(11); bool ok = true; for (int i = 0; i < 30000; i++) { const int r = rand() % 12; const uint8_t n = (uint8_t)(36 + rand() % 49), v = (uint8_t)(rand() & 127);
        if (r < 3) on(n, v); else if (r < 6) off(n); else if (r == 6) c.midi(0x99, (uint8_t)(36 + rand() % 16), v); else if (r == 7) c.midi(0xA9, (uint8_t)(36 + rand() % 16), v); else if (r == 8) c.midi(0xE0, 0, v); else if (r == 9) c.midi(0xB0, 1, v); else if (r == 10) c.midi(0xB0, (uint8_t)(71 + rand() % 8), v);
        blk(3); for (float x : g_out) ok &= std::isfinite(x) && std::fabs(x) < 1; rec.clear(); }
      CHECK(ok, "finite and below 1"); for (int n = 36; n < 85; n++) off(n); blk(); for (int n = 36; n < 52; n++) c.midi(0x99, (uint8_t)n, 0); c.midi(0xE0, 0, 64); c.midi(0xB0, 71, 95); e.semis = 0; if (e.recording) b16(117); e.clear_pattern(); blk(2); e.loopnext = 0; const double s = std::floor(steps()) + 3; to(s + 0.3); AT(s + 0.3); }
    test_patterns(); test_choice(); test_kits(); test_saves();
    std::printf("chop: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
