// Tests of the loop sculptor (lib/chop_engine.h, lib/chop_ctl.h). The test
// loop is a ramp: its value is its position, so the output, held to the
// voice, tells where the loop is being read. make test_chop
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "../lib/chop_ctl.h"
#include "click_metric.h"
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
    std::printf("chop: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
