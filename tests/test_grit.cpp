// Tests for the grit patch: lib/grit_seq.h (patterns, clock, steps,
// recording), lib/grit_ctl.h (the Launchkey mapping, presets, saves) and
// lib/grit_voice.h (bounds, clicks). make test_grit (part of make test).
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <vector>

#include "../lib/grit_ctl.h"
#include "click_metric.h"
#include "preset_test.h"
#include "grit_ref.h"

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

static GritCtl g_c;

// ---- MIDI
static void cc16(GritCtl &c, int n) { c.midi(0xBF, (uint8_t)n, 127); c.midi(0xBF, (uint8_t)n, 0); }
static void play(GritCtl &c) { cc16(c, 115); }
// fader button n (1..9): ch 1 CC 10 + n, each press acts
static void fbtn(GritCtl &c, int n) { c.midi(0xB0, (uint8_t)(10 + n), 127); }
// the Drum-mode note of kit pad d (inverse of GritCtl::drum_pad)
static uint8_t pad_note(int d) {
    if (d < 4) return (uint8_t)(36 + d);
    if (d < 8) return (uint8_t)(40 + d);
    if (d < 12) return (uint8_t)(32 + d);
    return (uint8_t)(36 + d);
}
static void hit(GritCtl &c, int d, int v) { c.midi(0x99, pad_note(d), (uint8_t)v); c.midi(0x89, pad_note(d), 0); }
static void key_on(GritCtl &c, int n, int v) { c.midi(0x90, (uint8_t)n, (uint8_t)v); }
static void key_off(GritCtl &c, int n) { c.midi(0x80, (uint8_t)n, 0); }
// PATTERN (CC 104 held) + pad d
static void pattern(GritCtl &c, int d) {
    c.midi(0xBF, 104, 127);
    c.midi(0x99, pad_note(d), 100);
    c.midi(0x89, pad_note(d), 0);
    c.midi(0xBF, 104, 0);
}

// ---- running and collecting what the blocks play, in absolute samples
struct Hit { uint32_t t; int pad, vel; };
struct Ev { uint32_t t; int type, note, accent; };
static void run(GritCtl &c, int blocks, std::vector<Hit> *hits = 0, std::vector<Ev> *notes = 0) {
    for (int b = 0; b < blocks; b++) {
        const uint32_t base = c.seq.now;
        c.tick();
        const GBlock &o = gbus_grit().out;
        if (hits)
            for (int h = 0; h < o.nhits; h++) hits->push_back({base + o.hit[h].off, o.hit[h].pad, o.hit[h].vel});
        if (notes)
            for (int n = 0; n < o.nnotes; n++)
                notes->push_back({base + o.note[n].off, o.note[n].type, o.note[n].note, o.note[n].accent});
    }
}
// blocks until the sequencer has started step s (from the next one on)
static void run_to_step(GritCtl &c, int s, std::vector<Hit> *hits = 0, std::vector<Ev> *notes = 0) {
    for (int guard = 0; guard < 100000; guard++) {
        const int s0 = c.seq.step;
        run(c, 1, hits, notes);
        if (c.seq.step == s && s0 != s) return;
    }
    std::printf("run_to_step: never reached %d\n", s);
    failures++;
}
// blocks until the next 16th is at most `within` samples away
// blocks until a queued pattern has loaded (at a bar line), and one more
static void run_to_load(GritCtl &c) {
    run(c, 1);  // the MIDI that queues it
    for (int guard = 0; guard < 100000 && c.seq.pending >= 0; guard++) run(c, 1);
    run(c, 1);
}
static void run_to_before_tick(GritCtl &c, uint32_t within) {
    for (int guard = 0; guard < 100000; guard++) {
        const uint32_t b = (uint32_t)c.seq.clock.b10, need = kGStepUnits - c.seq.clock.acc;
        if ((need + b - 1) / b <= within) return;
        run(c, 1);
    }
}
// a fresh controller with pattern i loaded, swing 0, stopped
static void fresh(GritCtl &c, int i) {
    pstest::absent();
    c.init();
    pattern(c, i);
    run(c, 1);
    c.knob[GPG_GRIT][GT_SWING] = 0;
}

// ---- 1. the pattern table
static bool in(char ch, const char *set) { return ch && std::strchr(set, ch) != 0; }
static void test_table() {
    int bad = 0;
    for (int i = 0; i < kGNumPats; i++) {
        const GritPat &p = kGPats[i];
        CHECK(std::strlen(p.name) > 0 && std::strlen(p.name) < (size_t)kGPatName, "pattern %d: name", i);
        for (int j = 0; j < i; j++) CHECK(std::strcmp(p.name, kGPats[j].name) != 0, "patterns %d and %d share a name", j, i);
        CHECK(p.b10 >= kGB10Min && p.b10 <= kGB10Max && p.swing <= 127, "pattern %s: tempo %d, swing %d", p.name, p.b10, p.swing);
        for (int r = 0; r < kGRows; r++) {
            const GRow &w = p.row[r];
            if (w.pad < 0) { CHECK(w.s[0] == 0, "pattern %s row %d: a string on an unused row", p.name, r); continue; }
            CHECK(w.pad < kGPads, "pattern %s row %d: pad %d", p.name, r, w.pad);
            CHECK(std::strlen(w.s) == (size_t)kGSteps, "pattern %s row %d: %u steps", p.name, r, (unsigned)std::strlen(w.s));
            for (int s = 0; w.s[s]; s++) if (!in(w.s[s], ".ovxX")) bad++;
            for (int q = 0; q < r; q++) CHECK(p.row[q].pad != w.pad, "pattern %s: pad %d on two rows", p.name, w.pad);
        }
        CHECK(std::strlen(p.bass) == (size_t)kGSteps && std::strlen(p.acc) == (size_t)kGSteps && std::strlen(p.slide) == (size_t)kGSteps,
              "pattern %s: bass lengths %u %u %u", p.name, (unsigned)std::strlen(p.bass), (unsigned)std::strlen(p.acc), (unsigned)std::strlen(p.slide));
        CHECK(p.bass[0] != '-', "pattern %s: a tie on step 1", p.name);
        int top = 0;
        for (int s = 0; s < kGSteps; s++) {
            const char b = p.bass[s];
            const bool note = b != '.' && b != '-';
            if (note && g_semis_of(b) < 0) bad++;
            if (note && g_semis_of(b) > top) top = g_semis_of(b);
            if (b == '-') CHECK(s > 0 && p.bass[s - 1] != '.', "pattern %s step %d: a tie after a rest", p.name, s + 1);
            if (!in(p.acc[s], ".x") || !in(p.slide[s], ".s")) bad++;
            if (p.acc[s] == 'x') CHECK(note, "pattern %s step %d: an accent without a note", p.name, s + 1);
            if (p.slide[s] == 's') CHECK(b != '.',"pattern %s step %d: a slide without a note", p.name, s + 1);
        }
        // every note stays inside 12..108 under every TRANSPOSE (-5..+6): the clamp never acts
        CHECK(p.root - 5 >= 12 && p.root + top + 6 <= 108, "pattern %s: root %d, top %d", p.name, p.root, top);
        // every bar has a kick and a snare-group stroke
        for (int bar = 0; bar < 2; bar++) {
            int kick = 0, snare = 0;
            for (int r = 0; r < kGRows; r++) {
                const GRow &w = p.row[r];
                if (w.pad < 0) continue;
                for (int s = bar * kGBar; s < (bar + 1) * kGBar; s++)
                    if (w.s[s] != '.') {
                        if (kGPadInfo[w.pad].group == GG_KICK) kick++;
                        if (kGPadInfo[w.pad].group == GG_SNARE) snare++;
                    }
            }
            CHECK(kick > 0 && snare > 0, "pattern %s bar %d: %d kicks, %d snares", p.name, bar + 1, kick, snare);
        }
    }
    CHECK(bad == 0, "%d characters outside the alphabets", bad);
    CHECK(kGNumPats == 16, "%d patterns (16 pads)", kGNumPats);
    // g_load: a tie holds the note before (slide on it), an accent and a slide land on their steps
    GritPattern w;
    for (int i = 0; i < kGNumPats; i++) {
        const GritPat &p = kGPats[i];
        g_load(p, i, w);
        int wrong = 0;
        for (int s = 0; s < kGSteps; s++) {
            const char b = p.bass[s];
            int n = 0;
            if (b == '-') { int u = s; while (p.bass[u] == '-') u--; n = p.root + g_semis_of(p.bass[u]); }
            else if (b != '.') n = p.root + g_semis_of(b);
            if (w.note[s] != n) wrong++;
            const bool slide = p.slide[s] == 's' || (s + 1 < kGSteps && p.bass[s + 1] == '-');
            if (((w.bflag[s] & GB_SLIDE) != 0) != (n && slide)) wrong++;
            if (((w.bflag[s] & GB_ACCENT) != 0) != (p.acc[s] == 'x' && b != '-' && b != '.')) wrong++;
        }
        for (int r = 0; r < kGRows; r++)
            if (p.row[r].pad >= 0)
                for (int s = 0; s < kGSteps; s++)
                    if (w.vel[p.row[r].pad][s] != g_vel_of(p.row[r].s[s])) wrong++;
        CHECK(wrong == 0 && w.b10 == (int)p.b10 && w.swing == p.swing && w.src == i, "g_load %s: %d wrong", p.name, wrong);
    }
    std::printf("table: %d patterns, two bars each, every note inside 12..108 under TRANSPOSE\n", kGNumPats);
}

// ---- 2. the clock: 16th k on sample t0 + ceil(k 7,200,000 / b10), exactly
static void test_clock() {
    static const int tempi[] = {400, 1001, 1234, 1620, 1739, 1740, 1800};
    int bad = 0, n = 0;
    for (int b10 : tempi) {
        fresh(g_c, 2);  // rollers: the closed hat on every step
        g_c.tap_b10 = b10;
        play(g_c);
        std::vector<Hit> hits;
        const int blocks = (int)((uint64_t)2000 * kGStepUnits / (uint64_t)b10 / kBlock);
        run(g_c, blocks, &hits);
        std::vector<uint32_t> t;
        for (const Hit &h : hits) if (h.pad == GP_CHAT) t.push_back(h.t);
        for (size_t k = 0; k < t.size(); k++) {
            const uint64_t want = t[0] + ((uint64_t)k * kGStepUnits + (uint64_t)b10 - 1) / (uint64_t)b10;
            if (t[k] != want) bad++;
            n++;
        }
        CHECK(t.size() > 1900, "clock at %d: %u sixteenths", b10, (unsigned)t.size());
    }
    CHECK(bad == 0, "clock: %d of %d sixteenths off their exact sample", bad, n);
    // swing: odd steps late by SWING x step, within a sample
    fresh(g_c, 2);
    g_c.knob[GPG_GRIT][GT_SWING] = 85;
    play(g_c);
    std::vector<Hit> hits;
    run(g_c, 3000, &hits);
    std::vector<uint32_t> t;
    for (const Hit &h : hits) if (h.pad == GP_CHAT) t.push_back(h.t);
    const double L = (double)kGStepUnits / 1740.0, sw = 0.5 * 85.0 / 127.0;
    double worst = 0.0;
    for (size_t k = 1; k + 1 < t.size(); k += 2) {
        const double unswung = (double)t[0] + std::ceil((double)k * L - 1e-9);
        worst = std::fmax(worst, std::fabs((double)t[k] - unswung - sw * L));
    }
    CHECK(worst <= 1.0, "swing: an odd step %.2f samples from SWING x step", worst);
    std::printf("clock: %d sixteenths at 7 tempi on their exact samples; swing within %.2f sample\n", n, worst);
}

// ---- 3. the bass line against the pattern, step by step (stateless rules:
// a note slides from the step before if that one has SLIDE; a note without
// SLIDE closes kGGate of a step on; a rest after a slid step closes on it)
static void test_bassline() {
    int bad = 0, checked = 0;
    for (int i = 0; i < kGNumPats; i++) {
        fresh(g_c, i);
        play(g_c);
        std::vector<Ev> ev;
        std::vector<Hit> hits;
        const int steps = 2 * kGSteps;
        const double L = (double)kGStepUnits / (double)kGPats[i].b10;
        run(g_c, (int)(steps * L / kBlock) + 4, &hits, &ev);
        std::vector<Ev> want;
        const GritPattern &p = g_c.seq.pat;
        uint32_t first = 0;
        bool have_first = false;
        for (const Hit &h : hits) if (!have_first || h.t < first) { first = h.t; have_first = true; }
        // the first step's time: the earliest event of step 0 (a hit or a note)
        for (const Ev &e : ev) if (!have_first || e.t < first) { first = e.t; have_first = true; }
        for (int s = 0; s < steps; s++) {
            const int ss = s % kGSteps, pv = (ss + kGSteps - 1) % kGSteps;
            const uint32_t at = first + (uint32_t)std::ceil((double)s * L - 1e-9);
            const bool slid = s > 0 && p.note[pv] && (p.bflag[pv] & GB_SLIDE);
            if (p.note[ss]) {
                want.push_back({at, slid ? GN_GLIDE : GN_ON, p.note[ss], (p.bflag[ss] & GB_ACCENT) ? 1 : 0});
                if (!(p.bflag[ss] & GB_SLIDE)) want.push_back({at + (uint32_t)(kGGate * L), GN_OFF, 0, 0});
            } else if (slid) {
                want.push_back({at, GN_OFF, 0, 0});
            }
        }
        size_t j = 0;
        for (size_t k = 0; k < want.size(); k++) {
            const Ev &w = want[k];
            if (w.t + kBlock >= g_c.seq.now) break;  // past the run
            if (j >= ev.size()) { bad++; break; }
            const Ev &e = ev[j++];
            const long dt = (long)e.t - (long)w.t;
            if (e.type != w.type || dt < -1 || dt > 1 || (w.type != GN_OFF && (e.note != w.note || e.accent != w.accent))) {
                if (bad < 5)
                    std::printf("  %s event %u: type %d note %d acc %d at %u, want %d %d %d at %u\n", kGPats[i].name, (unsigned)k,
                                e.type, e.note, e.accent, e.t, w.type, w.note, w.accent, w.t);
                bad++;
            }
            checked++;
        }
    }
    CHECK(bad == 0 && checked > 500, "bass line: %d of %d events wrong", bad, checked);
    std::printf("bass line: %d events of the 16 patterns, two laps, as the pattern says\n", checked);
}

// ---- 4. TRANSPOSE and the live bass
static void test_keys() {
    fresh(g_c, 0);  // two step: note 29 on step 1, held
    play(g_c);
    std::vector<Ev> ev;
    run_to_step(g_c, 0, 0, &ev);
    CHECK(!ev.empty() && ev.back().type == GN_ON && ev.back().note == 29, "step 1 plays note 29");
    // TRANSPOSE: C# +1, F# +6, G -5, B -1, C 0; silent
    static const int keys[] = {37, 42, 43, 47, 36, 45};
    static const int want[] = {1, 6, -5, -1, 0, -3};
    for (int k = 0; k < 6; k++) {
        ev.clear();
        key_on(g_c, keys[k], 100);
        key_off(g_c, keys[k]);
        run(g_c, 1, 0, &ev);
        CHECK(g_c.seq.transpose == want[k] && ev.empty(), "key %d: transpose %d (want %d), %u notes", keys[k], g_c.seq.transpose, want[k], (unsigned)ev.size());
    }
    key_on(g_c, 38, 100);  // +2
    key_off(g_c, 38);
    ev.clear();
    run_to_step(g_c, 16, 0, &ev);
    run_to_step(g_c, 0, 0, &ev);
    bool saw = false;
    for (const Ev &e : ev) if (e.type == GN_ON && e.note == 31) saw = true;
    CHECK(saw, "TRANSPOSE +2: step 1 plays 31");
    // a live key: two octaves down, at once; the pattern silent while held
    fresh(g_c, 0);
    play(g_c);
    run_to_step(g_c, 2);
    ev.clear();
    key_on(g_c, 64, 90);
    run(g_c, 1, 0, &ev);
    CHECK(ev.size() == 1 && ev[0].type == GN_ON && ev[0].note == 40 && ev[0].accent == 0, "key 64 -> ON 40, no accent");
    ev.clear();
    run_to_step(g_c, 20, 0, &ev);  // over step 17's note
    CHECK(ev.empty(), "the pattern's bass is silent under a held key (%u events)", (unsigned)ev.size());
    key_on(g_c, 67, 110);  // legato, accent
    run(g_c, 1, 0, &ev);
    CHECK(ev.size() == 1 && ev[0].type == GN_GLIDE && ev[0].note == 43 && ev[0].accent == 1, "legato key 67 -> GLIDE 43, accent");
    ev.clear();
    key_off(g_c, 67);
    run(g_c, 1, 0, &ev);
    CHECK(ev.size() == 1 && ev[0].type == GN_GLIDE && ev[0].note == 40, "release 67 -> back to 40");
    ev.clear();
    g_c.midi(0xB0, 64, 127);  // pedal down
    key_off(g_c, 64);
    run(g_c, 1, 0, &ev);
    CHECK(ev.empty(), "the pedal holds the note");
    g_c.midi(0xB0, 64, 0);
    run(g_c, 1, 0, &ev);
    CHECK(ev.size() == 1 && ev[0].type == GN_OFF, "pedal up -> OFF");
    // the pattern again from its next note
    ev.clear();
    run_to_step(g_c, 0, 0, &ev);
    bool back = false;
    for (const Ev &e : ev) if (e.type == GN_ON && e.note == 29) back = true;
    CHECK(back, "the pattern's bass returns after the key");
    // a key while a pattern note-on falls later in the same block: the key wins
    int lost = 0;
    for (int trial = 0; trial < 16; trial++) {
        fresh(g_c, 0);
        play(g_c);
        run_to_step(g_c, 31);
        run_to_before_tick(g_c, (uint32_t)(kBlock - 1 - trial % kBlock));
        key_on(g_c, 60, 90);
        ev.clear();
        run(g_c, 2, 0, &ev);
        if (ev.empty() || ev.back().note != 36) lost++;
        key_off(g_c, 60);
        run(g_c, 1);
    }
    CHECK(lost == 0, "a key in the block of a pattern note: the pattern won %d of 16", lost);
    std::printf("keys: TRANSPOSE, live bass (legato, accent, pedal) over the pattern\n");
}

// ---- 5. recording
static void test_record() {
    fresh(g_c, 0);
    g_c.midi(0xBF, 105, 127);  // ERASE + Record: the pattern cleared
    cc16(g_c, 117);
    g_c.midi(0xBF, 105, 0);
    run(g_c, 1);
    int any = 0;
    for (int p = 0; p < kGPads; p++) for (int s = 0; s < kGSteps; s++) any += g_c.seq.pat.vel[p][s];
    for (int s = 0; s < kGSteps; s++) any += g_c.seq.pat.note[s];
    CHECK(any == 0 && !g_c.seq.running, "ERASE + Record clears the pattern (and does not start)");
    cc16(g_c, 117);  // Record: starts
    run(g_c, 1);
    CHECK(g_c.seq.rec && g_c.seq.running, "Record from stopped starts recording");
    // a hit just after step 3 starts: written on 3
    run_to_step(g_c, 3);
    hit(g_c, GP_SNARE, 100);
    run(g_c, 1);
    CHECK(g_c.seq.pat.vel[GP_SNARE][3] == 100, "a hit just after step 4 lands on it");
    // a hit just before step 8: written on 8, and step 8 does not play it again now
    run_to_step(g_c, 7);
    run_to_before_tick(g_c, 3 * kBlock);
    std::vector<Hit> hits;
    hit(g_c, GP_CLAP, 90);
    run_to_step(g_c, 9, &hits);
    int claps = 0;
    for (const Hit &h : hits) if (h.pad == GP_CLAP) claps++;
    CHECK(g_c.seq.pat.vel[GP_CLAP][8] == 90 && claps == 1, "a hit just before step 9: written there (%d), heard %d time(s)",
          g_c.seq.pat.vel[GP_CLAP][8], claps);
    hits.clear();
    run_to_step(g_c, 9, &hits);  // the next lap plays it once
    claps = 0;
    for (const Hit &h : hits) if (h.pad == GP_CLAP) claps++;
    CHECK(claps == 1, "the next lap plays the recorded clap once (%d)", claps);
    // a key held from step 4 to step 7: a note with ties
    run_to_step(g_c, 4);
    key_on(g_c, 60, 90);
    run_to_step(g_c, 7);
    key_off(g_c, 60);
    run(g_c, 1);
    const GritPattern &p = g_c.seq.pat;
    CHECK(p.note[4] == 36 && p.note[5] == 36 && p.note[6] == 36 && p.note[7] == 0, "held key: notes %d %d %d %d", p.note[4], p.note[5], p.note[6], p.note[7]);
    CHECK((p.bflag[4] & GB_SLIDE) && (p.bflag[5] & GB_SLIDE) && !(p.bflag[6] & GB_SLIDE), "held key: slides %d %d %d", p.bflag[4], p.bflag[5], p.bflag[6]);
    // legato: A on 10, B on 12 while A is held, A up on 13, B up on 14
    run_to_step(g_c, 10);
    key_on(g_c, 62, 110);
    run_to_step(g_c, 12);
    key_on(g_c, 65, 90);
    run_to_step(g_c, 13);
    key_off(g_c, 62);
    run_to_step(g_c, 14);
    key_off(g_c, 65);
    run(g_c, 1);
    CHECK(p.note[10] == 38 && p.note[11] == 38 && p.note[12] == 41 && p.note[13] == 41 && p.note[14] == 0,
          "legato: notes %d %d %d %d %d", p.note[10], p.note[11], p.note[12], p.note[13], p.note[14]);
    CHECK((p.bflag[10] & GB_SLIDE) && (p.bflag[11] & GB_SLIDE) && (p.bflag[12] & GB_SLIDE) && !(p.bflag[13] & GB_SLIDE),
          "legato: slides %d %d %d %d", p.bflag[10], p.bflag[11], p.bflag[12], p.bflag[13]);
    CHECK((p.bflag[10] & GB_ACCENT) && !(p.bflag[11] & GB_ACCENT) && !(p.bflag[12] & GB_ACCENT), "legato: accents %d %d %d",
          p.bflag[10], p.bflag[11], p.bflag[12]);
    // the take plays back: ON 36 on 4, GLIDE 36 on 5 and 6, OFF after 6; ON 38 on 10 ...
    cc16(g_c, 117);  // Record off
    std::vector<Ev> ev;
    run_to_step(g_c, 0);
    run_to_step(g_c, 15, 0, &ev);
    static const int types[] = {GN_ON, GN_GLIDE, GN_GLIDE, GN_OFF, GN_ON, GN_GLIDE, GN_GLIDE, GN_GLIDE, GN_OFF};
    static const int notes[] = {36, 36, 36, 0, 38, 38, 41, 41, 0};
    bool ok = ev.size() == 9;
    for (size_t k = 0; ok && k < 9; k++) ok = ev[k].type == types[k] && (types[k] == GN_OFF || ev[k].note == notes[k]);
    CHECK(ok, "the take's bass plays back (%u events)", (unsigned)ev.size());
    // Undo: back to before the take (the cleared pattern), and again
    cc16(g_c, 77);
    run(g_c, 1);
    any = 0;
    for (int s = 0; s < kGSteps; s++) any += g_c.seq.pat.note[s];
    CHECK(any == 0, "Undo removes the take");
    cc16(g_c, 77);
    run(g_c, 1);
    CHECK(g_c.seq.pat.note[4] == 36, "Undo again brings it back");
    // ERASE + a pad, + a key
    g_c.midi(0xBF, 105, 127);
    hit(g_c, GP_CLAP, 100);
    key_on(g_c, 60, 100);
    key_off(g_c, 60);
    g_c.midi(0xBF, 105, 0);
    run(g_c, 1);
    any = 0;
    for (int s = 0; s < kGSteps; s++) any += g_c.seq.pat.note[s] + g_c.seq.pat.vel[GP_CLAP][s];
    CHECK(any == 0 && g_c.seq.pat.vel[GP_SNARE][3] == 100, "ERASE + clap pad, + a key: the clap row and the bass cleared, the snare kept");
    // with swing an odd step's hit is still queued after the step has begun:
    // a live hit there is written to that step and the queued one dropped
    fresh(g_c, 2);  // rollers: the closed hat on every step
    g_c.knob[GPG_GRIT][GT_SWING] = 85;
    cc16(g_c, 117);
    run(g_c, 1);
    run_to_step(g_c, 5);
    hits.clear();
    hit(g_c, GP_CHAT, 77);
    run_to_step(g_c, 6, &hits);
    int hats = 0;
    for (const Hit &h : hits) hats += h.pad == GP_CHAT;
    CHECK(g_c.seq.pat.vel[GP_CHAT][5] == 77 && hats == 2, "swung step 6: hat written (%d), heard %d (the live one and step 7's)",
          g_c.seq.pat.vel[GP_CHAT][5], hats);
    std::printf("record: hits to the nearest step (no double), held and legato keys, playback, undo, erase\n");
}

// ---- 6. motion
static void test_motion() {
    fresh(g_c, 0);
    cc16(g_c, 117);  // record, running
    run(g_c, 1);
    run_to_step(g_c, 2);
    g_c.midi(0xB0, 27, 20);  // BASS page knob 7 (CUTOFF)
    run_to_step(g_c, 6);
    g_c.midi(0xB0, 27, 100);
    run(g_c, 1);
    const uint8_t *ln = g_c.seq.pat.lane[GK_CUTOFF];
    CHECK(ln[2] == 20 && ln[3] == 40 && ln[4] == 60 && ln[5] == 80 && ln[6] == 100 && ln[7] == kGNone && ln[1] == kGNone,
          "motion: %d %d %d %d %d (gap filled), %d %d", ln[2], ln[3], ln[4], ln[5], ln[6], ln[1], ln[7]);
    cc16(g_c, 117);  // record off
    run_to_step(g_c, 4);
    CHECK(g_c.eff(GPG_BASS, GK_CUTOFF) == 60, "playback at step 5: %d", g_c.eff(GPG_BASS, GK_CUTOFF));
    run_to_step(g_c, 20);
    CHECK(g_c.eff(GPG_BASS, GK_CUTOFF) == 100, "the last value holds: %d", g_c.eff(GPG_BASS, GK_CUTOFF));
    // turned while not recording: the knob takes over until step 1
    g_c.midi(0xB0, 27, 33);
    run(g_c, 1);
    run_to_step(g_c, 4);
    // (step 1 passed: the lane plays again)
    CHECK(g_c.eff(GPG_BASS, GK_CUTOFF) == 60, "after step 1 the lane plays again: %d", g_c.eff(GPG_BASS, GK_CUTOFF));
    run_to_step(g_c, 10);
    g_c.midi(0xB0, 27, 33);  // no change of value: no takeover
    g_c.midi(0xB0, 27, 34);
    run(g_c, 1);
    CHECK(g_c.eff(GPG_BASS, GK_CUTOFF) == 34, "a knob turned takes over: %d", g_c.eff(GPG_BASS, GK_CUTOFF));
    // MOTION off: the knob
    fbtn(g_c, 6);
    run_to_step(g_c, 4);
    CHECK(g_c.eff(GPG_BASS, GK_CUTOFF) == 34 && !g_c.motion_on, "MOTION off: the knob (%d)", g_c.eff(GPG_BASS, GK_CUTOFF));
    fbtn(g_c, 6);
    // ERASE + the knob: its lane cleared
    g_c.midi(0xBF, 105, 127);
    g_c.midi(0xB0, 27, 50);
    g_c.midi(0xBF, 105, 0);
    run(g_c, 1);
    CHECK(!g_c.seq.lane_used(GK_CUTOFF), "ERASE + knob clears its lane");
    // a DRUMS knob (pot mode 2, CC 41..48) is lane 8 + k
    cc16(g_c, 117);
    g_c.midi(0xB0, 41, 10);  // page change: DRUMS knob 1 (pickup anchors at 10: the preset's 127 holds going up)
    g_c.midi(0xB0, 41, 5);   // down: the scaled pickup moves it
    run(g_c, 1);
    CHECK(g_c.seq.lane_used(8 + GD_CUTOFF), "a DRUMS knob records lane 9");
    std::printf("motion: written with gaps filled, played, taken over, MOTION off, erased\n");
}

// ---- 7. patterns at the bar line, BPM LOCK, HALF TIME, FILL, rolls, tap
static void test_transport() {
    fresh(g_c, 0);
    play(g_c);
    run_to_step(g_c, 5);
    pattern(g_c, 8);  // broken
    run(g_c, 1);
    CHECK(g_c.seq.pat.src == 0 && g_c.seq.pending == 8, "a pattern while playing waits for the bar line");
    run_to_step(g_c, 15);
    CHECK(g_c.seq.pat.src == 0, "still waiting on step 16");
    run(g_c, (int)(kGStepUnits / 1740 / kBlock) + 2);
    CHECK(g_c.seq.pat.src == 8 && g_c.seq.step == 0, "the bar line: pattern 9 from its step 1 (src %d step %d)", g_c.seq.pat.src, g_c.seq.step);
    CHECK(g_c.tempo10() == kGPats[8].b10 && g_c.knob[GPG_GRIT][GT_SWING] == kGPats[8].swing, "it brings tempo %d and swing %d",
          g_c.tempo10(), g_c.knob[GPG_GRIT][GT_SWING]);
    // BPM LOCK: the next pattern keeps the tempo
    cc16(g_c, 118);
    pattern(g_c, 1);
    run_to_load(g_c);
    CHECK(g_c.seq.pat.src == 1 && g_c.tempo10() == kGPats[8].b10 && g_c.knob[GPG_GRIT][GT_SWING] == kGPats[1].swing,
          "BPM LOCK: tempo kept (%d), swing from the pattern", g_c.tempo10());
    cc16(g_c, 118);
    // Undo of a pattern change brings the old pattern's tempo
    pattern(g_c, 3);
    run_to_load(g_c);
    cc16(g_c, 77);
    run(g_c, 1);
    CHECK(g_c.seq.pat.src == 1 && g_c.tempo10() == kGPats[1].b10, "Undo: pattern 2 and its tempo back (%d, %d)", g_c.seq.pat.src, g_c.tempo10());
    // HALF TIME: from the next bar line, a step every two 16ths
    fresh(g_c, 2);
    play(g_c);
    run_to_step(g_c, 3);
    fbtn(g_c, 7);  // HALF TIME
    std::vector<Hit> hits;
    run_to_step(g_c, 16, &hits);
    hits.clear();
    run_to_step(g_c, 24, &hits);
    std::vector<uint32_t> t;
    for (const Hit &h : hits) if (h.pad == GP_CHAT) t.push_back(h.t);
    const double L = (double)kGStepUnits / 1740.0;
    bool ok = t.size() >= 8;
    for (size_t k = 1; ok && k < t.size(); k++) ok = std::fabs((double)(t[k] - t[k - 1]) - 2.0 * L) <= 1.0;
    CHECK(ok && g_c.seq.half, "HALF TIME: hats two 16ths apart (%u)", (unsigned)t.size());
    // FILL: snares on every step to the bar line, then a crash on it
    fresh(g_c, 2);
    play(g_c);
    run_to_step(g_c, 9);
    cc16(g_c, 74);
    hits.clear();
    run_to_step(g_c, 17, &hits);
    int sn = 0, crash = 0;
    for (const Hit &h : hits) { sn += h.pad == GP_SNARE; crash += h.pad == GP_CRASH; }
    // steps 11..16 have a fill snare each (6), plus the pattern's snare on 13; the crash on 17
    CHECK(sn == 7 && crash == 1 && !g_c.seq.fill, "FILL: %d snares, %d crash", sn, crash);
    uint32_t tc = 0, tlast = 0;
    for (const Hit &h : hits) { if (h.pad == GP_CRASH) tc = h.t; if (h.pad == GP_SNARE) tlast = h.t; }
    CHECK(tc > tlast, "FILL: the crash after the last snare");
    // rolls: a pad held hard rolls in 16ths (ROLL 1/16), recorded when recording
    fresh(g_c, 0);
    g_c.knob[GPG_GRIT][GT_ROLL] = 64;
    play(g_c);
    run_to_step(g_c, 1);
    g_c.midi(0x99, pad_note(GP_TOM), 100);
    g_c.midi(0xA9, pad_note(GP_TOM), 120);
    hits.clear();
    run_to_step(g_c, 9, &hits);
    g_c.midi(0x89, pad_note(GP_TOM), 0);
    run_to_step(g_c, 12, &hits);
    int toms = 0;
    for (const Hit &h : hits) toms += h.pad == GP_TOM;
    CHECK(toms == 9, "the strike and a roll over 8 sixteenths: %d toms", toms);
    // every pad held hard, two harder: four roll, the two hardest and then
    // the lowest two of the rest (1/16: one strike a 16th each)
    fresh(g_c, 0);
    g_c.knob[GPG_GRIT][GT_ROLL] = 64;
    for (int p = 0; p < kGPads; p++) g_c.seq.pressure[p] = 110;
    g_c.seq.pressure[GP_RIDE] = 127;
    g_c.seq.pressure[GP_TOM] = 120;
    for (int p = 0; p < kGPads; p++)
        for (int s = 0; s < kGSteps; s++) g_c.seq.pat.vel[p][s] = 0;  // only rolls strike
    play(g_c);
    hits.clear();
    run_to_step(g_c, 9, &hits);
    int per[kGPads] = {0};
    for (const Hit &h : hits) per[h.pad]++;
    std::vector<int> rolled;
    for (int p = 0; p < kGPads; p++) if (per[p] >= 6) rolled.push_back(p);
    CHECK(rolled.size() == 4 && per[GP_RIDE] >= 6 && per[GP_TOM] >= 6 && per[GP_KICK] >= 6 && per[GP_SNARE] >= 6,
          "16 pads held hard: %d roll (ride %d, tom %d, kick %d, snare %d strikes)", (int)rolled.size(), per[GP_RIDE], per[GP_TOM], per[GP_KICK], per[GP_SNARE]);
    // tap: quarter notes at 120 BPM (1500 ticks apart)
    fresh(g_c, 0);
    for (int k = 0; k < 3; k++) { cc16(g_c, 75); run(g_c, 1500); }
    CHECK(g_c.tempo10() == 1200, "tap at 120 BPM: %d", g_c.tempo10());
    std::printf("transport: bar-line patterns, BPM LOCK, undo tempo, HALF TIME, FILL, rolls, tap\n");
}

// ---- a synthetic kit: a decaying sine per pad (100 + 50 p Hz, 0.4 .. 1.2 s)
static std::vector<int16_t> g_kitdata;
static void synth_kit() {
    GritKit &k = grit_kit();
    const int n = 48000;
    g_kitdata.assign((size_t)kGPads * n, 0);
    for (int p = 0; p < kGPads; p++) {
        const double f = 100.0 + 50.0 * p, tau = 0.4 + 0.05 * p;
        for (int i = 0; i < n; i++)
            g_kitdata[(size_t)p * n + i] = (int16_t)lrint(30000.0 * std::sin(2 * M_PI * f * i / 48000.0) * std::exp(-i / (tau * 48000.0)));
        GrainSource s = {&g_kitdata[(size_t)p * n], n, 1.0f};
        grit_kit_publish(k, p, s);
    }
}

// ---- 8. the engine: bounds and determinism over random play
static GritEngine g_e;
static std::vector<float> g_dl(kGDelayLen), g_dr(kGDelayLen);
static std::vector<uint16_t> g_rmem(kGReverbBytes / 2);
static elements::Reverb g_rev;
static void engine_init() {
    // the board's reverb lives in the patch's zeroed bss; Init leaves lp_decay_* alone
    std::memset((void *)&g_rev, 0, sizeof g_rev);
    g_rev.Init(g_rmem.data());
    g_e.init(g_dl.data(), g_dr.data(), &g_rev);
}
static uint32_t g_seed = 1;
static uint32_t rnd() { g_seed ^= g_seed << 13; g_seed ^= g_seed >> 17; g_seed ^= g_seed << 5; return g_seed; }
static double random_play(int blocks, bool *finite, uint64_t *hash) {
    double pk = 0.0;
    uint64_t h = 1469598103934665603ull;
    *finite = true;
    float l[kBlock], r[kBlock];
    for (int b = 0; b < blocks; b++) {
        if (rnd() % 8 == 0) {
            const uint32_t x = rnd();
            switch (x % 8) {
            case 0: g_c.midi(0xB0, (uint8_t)(21 + rnd() % 8), (uint8_t)(rnd() % 128)); break;  // BASS
            case 1: g_c.midi(0xB0, (uint8_t)(41 + rnd() % 8), (uint8_t)(rnd() % 128)); break;  // DRUMS
            case 2: g_c.midi(0xB0, (uint8_t)(51 + rnd() % 8), (uint8_t)(rnd() % 128)); break;  // FX
            case 3: g_c.midi(0xB0, (uint8_t)(83 + rnd() % 6), (uint8_t)(rnd() % 128)); break;  // GRIT 3..8
            case 4: g_c.midi(0xB0, (uint8_t)(71 + rnd() % 9), (uint8_t)(64 + rnd() % 64)); break;  // faders
            case 5: hit(g_c, (int)(rnd() % kGPads), (int)(1 + rnd() % 127)); break;
            case 6: { const int n = 48 + (int)(rnd() % 30); if (rnd() & 1) key_on(g_c, n, (int)(1 + rnd() % 127)); else key_off(g_c, n); break; }
            case 7: { static const uint8_t b[] = {102, 103, 118, 77}; cc16(g_c, b[rnd() % 4]); break; }
            }
        }
        if (b % 3000 == 1500) pattern(g_c, (int)(rnd() % kGNumPats));
        g_c.tick();
        g_e.render(grit_kit(), gbus_grit(), l, r);
        for (int i = 0; i < kBlock; i++) {
            if (!std::isfinite(l[i]) || !std::isfinite(r[i])) *finite = false;
            pk = std::fmax(pk, std::fmax(std::fabs(l[i]), std::fabs(r[i])));
            uint32_t u;
            std::memcpy(&u, &l[i], 4);
            h = (h ^ u) * 1099511628211ull;
        }
    }
    *hash = h;
    return pk;
}
static void test_engine_bounds() {
    synth_kit();
    double worst = 0.0;
    bool all_finite = true;
    uint64_t h1 = 0, h2 = 0;
    for (int run_ = 0; run_ < 2; run_++) {
        g_seed = 7;
        pstest::absent();
        g_c.init();
        engine_init();
        // everything loud: faders and sends at the top, dirt, crush, boost, flanger
        for (int f = 0; f < 9; f++) g_c.fader[f] = 127;
        uint8_t *t = g_c.knob[GPG_GRIT];
        t[GT_BOOST] = 127; t[GT_SUB] = 127;
        g_c.knob[GPG_FX][GX_DFB] = 127; g_c.knob[GPG_FX][GX_DLEVEL] = 127; g_c.knob[GPG_FX][GX_RLEVEL] = 127;
        g_c.knob[GPG_FX][GX_FLANGER] = 127;
        g_c.knob[GPG_BASS][GK_RESO] = 127; g_c.knob[GPG_BASS][GK_DRIVE] = 127;
        g_c.knob[GPG_DRUMS][GD_RESO] = 127;
        play(g_c);
        bool fin;
        uint64_t h;
        const double pk = random_play(60 * 3000, &fin, &h);
        worst = std::fmax(worst, pk);
        all_finite = all_finite && fin;
        (run_ ? h2 : h1) = h;
    }
    CHECK(all_finite && worst < 0.9991, "bounds: peak %.5f, finite %d", worst, all_finite);
    CHECK(h1 == h2, "determinism: two runs differ");
    std::printf("engine: 2 x 60 s of random play at full levels, peak %.4f < 0.999 + an ulp; two runs identical\n", worst);
}

// ---- 9. clicks: each change on a sounding note scores like the note alone
static std::vector<float> g_y;
static void render_blocks(int n) {
    float l[kBlock], r[kBlock];
    for (int b = 0; b < n; b++) {
        g_c.tick();
        g_e.render(grit_kit(), gbus_grit(), l, r);
        for (int i = 0; i < kBlock; i++) g_y.push_back(l[i]);
    }
}
// The steepest sample-to-sample step in the n samples from `at`, over the
// steepest in the 20 ms before: a step of a gain on a smooth signal (a 55 or
// 100 Hz sine) is far above the signal's own slope, which a gain that moves
// in milliseconds keeps (click_ratio cannot judge an effect whose own texture
// grows in its window).
static double step_ratio(const std::vector<float> &y, size_t at, size_t n) {
    double before = 1e-9, after = 0.0;
    for (size_t i = at - 960; i < at; i++) before = std::fmax(before, std::fabs(y[i] - y[i - 1]));
    for (size_t i = at; i < at + n; i++) after = std::fmax(after, std::fabs(y[i] - y[i - 1]));
    return after / before;
}
static double g_step;  // the last scene's step_ratio over 5 ms
// a held bass note (no pattern running, drums silent), then at block `at` `act`
// (600 + 0, 14, 27, 41: the held A1 at four quarter periods, 54.5 blocks a
// period; the first runs, with one phase each, passed two scenes by luck)
// filter: 0 the preset's (1 kHz: steps arrive smoothed), 1 open (19 kHz),
// 2 the preset's at full resonance (a ringing filter)
template <class F> static double bass_scene(int wave, F act, double *rms_out = 0, int filter = 0, int at = 600) {
    pstest::absent();
    g_c.init();
    engine_init();
    g_c.wave = wave;
    if (filter == 1) g_c.knob[GPG_BASS][GK_CUTOFF] = 127;
    if (filter == 2) g_c.knob[GPG_BASS][GK_RESO] = 127;
    g_c.knob[GPG_FX][GX_DLEVEL] = 0; g_c.knob[GPG_FX][GX_RLEVEL] = 0;
    g_y.clear();
    render_blocks(10);
    key_on(g_c, 57, 90);  // sounds A1 (55 Hz): two octaves down
    render_blocks(at - 10);
    act();
    render_blocks(400);
    double s2 = 0.0;
    for (size_t i = 9000; i < g_y.size(); i++) s2 += (double)g_y[i] * g_y[i];
    if (rms_out) *rms_out = std::sqrt(s2 / (double)(g_y.size() - 9000));
    g_step = step_ratio(g_y, (size_t)at * kBlock, 240);
    return click_ratio(g_y.data(), g_y.size(), (size_t)at * kBlock - 960, (size_t)(at + 40) * kBlock, 0.002f);
}
static void test_clicks() {
    synth_kit();
    double rms;
    const double base = bass_scene(GW_SAW, [] {}, &rms);
    std::printf("info: a held saw alone scores %.2f (rms %.3f)\n", base, rms);
    struct Scene { const char *name; int wave; void (*act)(); int filter; bool smooth; };
    static const Scene scenes[] = {
        {"wave SAW -> SQUARE", GW_SAW, [] { cc16(g_c, 103); }, 0, false},
        {"open: SAW -> SQUARE", GW_SAW, [] { cc16(g_c, 103); }, 1, false},
        {"open: SQUARE -> SINE", GW_SQUARE, [] { cc16(g_c, 103); }, 1, false},
        {"open: SUB 0 -> 127", GW_SAW, [] { g_c.knob[GPG_GRIT][GT_SUB] = 127; }, 1, false},
        {"open: RESO 0 -> 100", GW_SINE, [] { g_c.knob[GPG_BASS][GK_RESO] = 100; }, 1, true},
        {"open: DRIVE 0 -> 127", GW_SINE, [] { g_c.knob[GPG_BASS][GK_DRIVE] = 127; }, 1, true},
        {"open: sine muted", GW_SINE, [] { g_c.midi(0xB0, 15, 127); }, 1, true},
        {"open: sine volume", GW_SINE, [] { g_c.fader[GF_MASTER] = 0; }, 1, true},
        {"ringing: cutoff jump", GW_SAW, [] { g_c.knob[GPG_BASS][GK_CUTOFF] = 127; }, 2, false},
        {"ringing: cutoff drop", GW_SAW, [] { g_c.knob[GPG_BASS][GK_CUTOFF] = 20; }, 2, false},
        {"wave SINE -> REESE", GW_SINE, [] { cc16(g_c, 102); }, 0, false},
        {"bass mute", GW_SAW, [] { g_c.midi(0xB0, 15, 127); }, 0, false},
        {"next preset", GW_SAW, [] { g_c.midi(0xB0, 19, 127); }, 0, false},
        {"key off", GW_SAW, [] { key_off(g_c, 57); }, 0, false},
        {"legato key", GW_SAW, [] { key_on(g_c, 64, 90); }, 0, false},
        {"accented retrigger", GW_SINE, [] { key_off(g_c, 57); key_on(g_c, 57, 120); }, 0, false},
        {"DIRT off", GW_SAW, [] { g_c.fader[GF_DIRT] = 127; g_c.midi(0xB0, 18, 127); }, 0, false},
        {"cutoff jump", GW_SAW, [] { g_c.midi(0xB0, 27, 127); }, 0, false},
        {"volume jump", GW_SAW, [] { g_c.fader[GF_MASTER] = 0; }, 0, false},
    };
    int bad = 0;
    for (const Scene &s : scenes) {
        static const int kAt[4] = {600, 614, 627, 641};
        double r = 0.0, st = 0.0;
        for (int q = 0; q < 4; q++) {
            const double rq = bass_scene(s.wave, s.act, 0, s.filter, kAt[q]);
            if (rq > r) r = rq;
            if (g_step > st) st = g_step;
        }
        g_step = st;
        if (s.smooth) std::printf("info: %-20s click ratio %.2f, step ratio %.2f\n", s.name, r, g_step);
        else std::printf("info: %-20s click ratio %.2f\n", s.name, r);
        if (r > 3.0 || (s.smooth && g_step > 3.0)) { std::printf("FAIL click: %s scores %.2f / %.2f\n", s.name, r, g_step); bad++; }
    }
    CHECK(bad == 0, "%d bass scenes click", bad);
    // drums: a ringing pad retriggered by a silent hit, an open hat choked,
    // a group muted: the ringing pad's fade, not a step
    struct DScene { const char *name; int first, second, mute; bool flange; };
    static const DScene ds[] = {{"retrigger", GP_TOM, GP_TOM, -1, false}, {"hat choke", GP_OHAT, GP_CHAT, -1, false},
                                {"group mute", GP_TOM, -1, 3, false}, {"flanger in", GP_KICK, -1, -1, true}};
    static std::vector<int16_t> zeros(48000, 0);
    for (const DScene &d : ds) {
        pstest::absent();
        g_c.init();
        engine_init();
        synth_kit();
        g_c.knob[GPG_FX][GX_DLEVEL] = 0; g_c.knob[GPG_FX][GX_RLEVEL] = 0;
        g_c.knob[GPG_DRUMS][GD_DECAY] = 127;
        g_y.clear();
        render_blocks(10);
        hit(g_c, d.first, 127);
        render_blocks(90);
        if (d.second >= 0) {
            GrainSource z = {zeros.data(), 48000, 1.0f};
            grit_kit_publish(grit_kit(), d.second, z);  // the new hit is silent: only the old one's end is heard
            hit(g_c, d.second, 127);
        }
        if (d.mute >= 0) g_c.midi(0xB0, (uint8_t)(11 + d.mute), 127);
        if (d.flange) g_c.knob[GPG_FX][GX_FLANGER] = 127;
        render_blocks(200);
        const double r = click_ratio(g_y.data(), g_y.size(), 100 * kBlock - 960, 110 * kBlock, 0.002f);
        const double st = step_ratio(g_y, 100 * kBlock, 240);
        std::printf("info: drum %-12s click ratio %.2f, step ratio %.2f\n", d.name, r, st);
        if (d.flange) CHECK(st < 3.0, "drum %s steps: %.2f", d.name, st);  // its own texture grows in click_ratio's window
        else CHECK(r < 3.0, "drum %s clicks: %.2f", d.name, r);
    }
}

// ---- 10. saved presets: records cover the sound; the gesture round trip
static std::vector<uint8_t> params_bytes() {
    GritParams P = gbus_grit().P;
    P.lfo_ph = 0.0f;  // free-running while stopped: depends on how many publishes ran
    const uint8_t *b = (const uint8_t *)&P;
    return std::vector<uint8_t>(b, b + sizeof P);
}
static void test_saved_presets() {
    GritCtl &c = g_c;
    pstest::ready();
    c.init();
    const uint32_t nrec = pstest::record_bytes(c);
    CHECK(nrec <= kPsSlotBytes - 2, "grit records %u bytes, slot %u", nrec, kPsSlotBytes - 2);
    std::vector<uint8_t> want[kNumGPresets];
    for (int i = 0; i < kNumGPresets; i++) {
        pstest::ready();
        c.init();
        c.apply_preset(i);
        c.publish();
        want[i] = params_bytes();
    }
    int bad = 0, distinct = 0;
    for (int i = 0; i < kNumGPresets; i++)
        for (int j = 0; j < kNumGPresets; j++) {
            if (i < j && want[i] != want[j]) distinct++;
            pstest::ready();
            c.init();
            c.apply_preset(i);
            ps_save(c, j);
            c.init();
            c.apply_preset(j);
            c.publish();
            if (params_bytes() != want[i]) bad++;
        }
    CHECK(bad == 0, "%d of 64 pairs: preset i's records in slot j do not give preset i", bad);
    CHECK(distinct == kNumGPresets * (kNumGPresets - 1) / 2, "the presets are not all distinct (%d pairs)", distinct);
    // random panels: Device Lock + NEXT PRESET saves; eight NEXT PRESETs come back to it
    pstest::ready();
    c.init();
    g_seed = 23;
    bad = 0;
    for (int it = 0; it < 300; it++) {
        for (int m = 0; m < 10; m++) {
            const uint32_t x = rnd() % 6, v = rnd() % 128;
            switch (x) {
            case 0: c.midi(0xB0, (uint8_t)(21 + rnd() % 8), (uint8_t)v); break;
            case 1: c.midi(0xB0, (uint8_t)(41 + rnd() % 8), (uint8_t)v); break;
            case 2: c.midi(0xB0, (uint8_t)(51 + rnd() % 8), (uint8_t)v); break;
            case 3: c.midi(0xB0, (uint8_t)(81 + rnd() % 8), (uint8_t)v); break;
            case 4: c.midi(0xB0, (uint8_t)(71 + rnd() % 8), (uint8_t)v); break;
            case 5: { static const uint8_t b[] = {11, 12, 13, 14, 15, 16, 18, 19}; c.midi(0xB0, b[rnd() % 8], 127); break; }
            }
            if (x == 5 && (rnd() & 1)) cc16(c, (rnd() & 1) ? 102 : 103);
            c.tick();
        }
        c.midi(0xBF, 52, 127);  // hold Device Lock
        c.midi(0xB0, 19, 127);  // + NEXT PRESET: save
        c.midi(0xBF, 52, 0);
        c.tick();
        if (!ps_saved(c.preset)) bad++;
        const std::vector<uint8_t> panel = params_bytes();
        for (int k = 0; k < kNumGPresets; k++) { c.midi(0xB0, 19, 127); c.tick(); }
        if (params_bytes() != panel) bad++;
    }
    CHECK(bad == 0, "%d of 300 random panels: saved, then eight NEXT PRESETs do not come back to them", bad);
    // Device Select + NEXT PRESET: the built-in back. The reference: the
    // controller as it is, with the built-in loaded (load() sets what a
    // preset is; nothing else may change)
    const int pre = c.preset;
    static GritCtl ref;
    std::memcpy((void *)&ref, (const void *)&c, sizeof c);
    ref.load(kGPresets[pre]);
    ref.publish();
    const std::vector<uint8_t> builtin = params_bytes();
    CHECK(ps_saved(pre), "the slot to restore is saved");
    c.midi(0xBF, 51, 127);  // hold Device Select
    c.midi(0xB0, 19, 127);  // + NEXT PRESET
    c.midi(0xBF, 51, 0);
    c.tick();
    CHECK(params_bytes() == builtin && !ps_saved(pre) && c.preset == pre, "Device Select + NEXT PRESET: the built-in back");
    std::printf("saved presets: 64 pairs cover the sound (%u bytes), 300 random panels round trip, Select restores\n", nrec);
}


// ---- 10. the board's cycle cuts against frozen copies (tests/grit_ref.h)
static float frand(float a, float b) { return a + (b - a) * (float)(rnd() >> 8) * (1.0f / 16777216.0f); }
static bool same_bits(float a, float b) { uint32_t u, v; std::memcpy(&u, &a, 4); std::memcpy(&v, &b, 4); return u == v; }
static void test_twins() {
    // the compare-free helpers return their originals' bits
    int bad = 0;
    for (int n = 0; n < 4000000; n++) {
        const float z = (n & 1) ? frand(-4.0f, 4.0f) : frand(-40.0f, 40.0f);
        if (!same_bits(g_tanh(z), q_tanh(z))) bad++;
        if (!same_bits(g_knee(z * 0.05f, 0.8f, 0.199f, 1.0f / 0.199f), q_knee(z * 0.05f, 0.8f, 0.199f, 1.0f / 0.199f))) bad++;
        const float p = (float)(rnd() >> 8) * (1.0f / 16777216.0f);  // [0, 1)
        const float idt = 1.0f / frand(1e-5f, kQMaxDt);
        if (!same_bits(g_saw(p, idt), q_saw(p, idt))) bad++;
        if (!same_bits(g_square(p, idt), q_pulse(p, 0.5f, idt))) bad++;
        const float dp = frand(0.0f, kQMaxDt);
        float q = p + dp;
        if (q >= 1.0f) q -= 1.0f;
        if (!same_bits(g_wrap(p + dp), q)) bad++;
    }
    // the edges: 0, +-0 around the knee, the BLEP windows' ends, 3 and 2 exactly
    const float edge[] = {0.0f, -0.0f, 3.0f, -3.0f, 2.9999998f, -2.9999998f, 0.8f, -0.8f, 1.0f, -1.0f, 1e-30f, -1e-30f};
    for (float z : edge) {
        if (!same_bits(g_tanh(z), q_tanh(z))) bad++;
        if (!same_bits(g_knee(z, 0.8f, 0.199f, 1.0f / 0.199f), q_knee(z, 0.8f, 0.199f, 1.0f / 0.199f))) bad++;
    }
    for (int k = 0; k <= 64; k++) {  // ta = 2 and tb = -2 exactly: p idt = 2 at p = 2 dt
        const float dt = 1.0f / 64.0f, idt = 64.0f, p = (float)k * (1.0f / 64.0f);
        if (p < 1.0f && !same_bits(g_saw(p, idt), q_saw(p, idt))) bad++;
        (void)dt;
    }
    CHECK(bad == 0, "%d differences between the compare-free helpers and quartet_voice.h's", bad);
    std::printf("twins: g_tanh, g_knee, g_saw, g_square, g_wrap bit-identical to their originals on 4 M inputs and the edges\n");
}
static void random_params(GritParams &P) {
    P.wave = (int)(rnd() % NUM_GWAVES);
    P.sub = (rnd() & 1) ? 0.0f : frand(0.0f, 1.0f);
    P.cut_oct = frand(0.0f, 9.0f);
    P.res = frand(0.0f, 1.0f);
    P.env_oct = frand(0.0f, 5.0f);
    P.acc_oct = frand(0.0f, 3.0f);
    P.decay_s = frand(0.02f, 2.0f);
    P.accent = frand(0.0f, 1.0f);
    P.drive = (rnd() & 1) ? 0.0f : frand(0.0f, 1.0f);
    P.glide_s = (rnd() & 1) ? 0.0f : frand(0.005f, 0.5f);
    P.lfo_oct = frand(0.0f, 2.0f);
    P.lfo_ph = frand(0.0f, 1.0f);
    P.bend_st = (rnd() & 3) ? 0.0f : frand(-2.0f, 2.0f);
    P.bass_gain = frand(0.0f, 1.0f);
}
static void test_bass_ref() {
    // random notes, slides, offs and settings, a new setting every 1..64
    // blocks: the block-oscillator render against the per-sample one
    static GritBass a;
    static ref::GritBassRef b;
    a.init();
    b.init();
    GritParams P;
    std::memset((void *)&P, 0, sizeof P);
    random_params(P);
    float ya[kBlock], yb[kBlock];
    int bad = 0, next = 0, sounding = 0;
    for (int blk = 0; blk < 300000; blk++) {
        if (blk == next) { random_params(P); next = blk + 1 + (int)(rnd() % 64); }
        GBlock o;
        o.clear();
        const uint32_t r = rnd() % 40;
        if (r < 3) {
            const int t = r == 0 ? GN_ON : r == 1 ? GN_GLIDE : GN_OFF;
            o.bass(t, 24 + (int)(rnd() % 60), (int)(rnd() & 1), (int)(rnd() % kBlock));
            if (rnd() & 1) o.bass(GN_OFF, 0, 0, kBlock - 1);
        }
        P.lfo_ph = g_wrap(P.lfo_ph + 0.003f);
        a.render(P, o, ya);
        b.render(P, o, yb);
        bool any = false;
        for (int i = 0; i < kBlock; i++) {
            if (!same_bits(ya[i], yb[i])) bad++;
            if (ya[i] != 0.0f) any = true;
        }
        sounding += any;
    }
    CHECK(bad == 0, "the bass differs from its frozen copy in %d samples", bad);
    CHECK(sounding > 100000, "the bass reference test sounded in only %d blocks", sounding);
    std::printf("bass: 300000 random blocks (%d sounding) bit-identical to the per-sample render\n", sounding);
}
static void test_bass_pause() {
    // a note, its release, the pause, a new note. Released, amp falls by
    // kGAmpR a sample; the pause starts at a block whose amp is below 1e-5,
    // so the last sample before it is below 1e-5 x |tanh| <= 1 x accent
    // <= 1.7 x gain <= 1: 1.7e-5. Paused: exact zeros. The next note starts
    // from amp 0: its first sample is below kGAmpA x 1.7.
    static GritBass a;
    a.init();
    GritParams P;
    std::memset((void *)&P, 0, sizeof P);
    random_params(P);
    P.wave = GW_SAW; P.drive = 1.0f; P.bass_gain = 1.0f; P.accent = 1.0f; P.res = 0.5f;
    float y[kBlock];
    float last = 0.0f;  // the last non-zero sample
    int paused = 0, first_pause = -1, bad = 0;
    for (int blk = 0; blk < 1000; blk++) {
        GBlock o;
        o.clear();
        if (blk == 10) o.bass(GN_ON, 40, 1, 0);
        if (blk == 110) o.bass(GN_OFF, 0, 0, 0);
        if (blk == 900) o.bass(GN_ON, 45, 1, 5);
        a.render(P, o, y);
        bool zero = true;
        for (int i = 0; i < kBlock; i++) zero = zero && y[i] == 0.0f;
        if (blk > 110 && blk < 900) {
            if (zero) {
                paused++;
                if (first_pause < 0) first_pause = blk;
            } else {
                if (first_pause >= 0) bad++;  // sound again inside the pause
                last = y[kBlock - 1];
            }
        }
        if (blk == 900) {
            for (int i = 0; i < 5; i++) if (y[i] != 0.0f) bad++;
            if (std::fabs(y[5]) > kGAmpA * 1.7f) bad++;
        }
    }
    CHECK(first_pause > 110 && first_pause < 400, "the released bass paused at block %d", first_pause);
    CHECK(std::fabs(last) < 1.7e-5f, "the last sample before the pause is %g", last);
    CHECK(bad == 0, "%d faults around the pause", bad);
    std::printf("bass pause: from block %d after the release (%d blocks), entered at %.1e, silent until the next note, which starts from 0\n",
                first_pause - 110, paused, std::fabs(last));
}
static void test_drums_ref(bool odd) {
    // random hits at random tunes (a third at rate 1) and decays, retriggers
    // and chokes: the three loops against the general one
    static GritDrums a;
    static ref::GritDrumsRef b;
    a.init();
    b.init();
    a.max_main = a.max_fade = 16;  // the reference has no limits
    synth_kit();
    if (odd)  // every pad one sample on: its samples start off a word boundary
        for (int p = 0; p < kGPads; p++) {
            GrainSource s = {&g_kitdata[(size_t)p * 48000 + 1], 48000 - 1, 1.0f};
            grit_kit_publish(grit_kit(), p, s);
        }
    const GritKit &k = grit_kit();
    int bad = 0;
    long voices = 0;
    for (int blk = 0; blk < 200000; blk++) {
        const int nh = (rnd() % 4 == 0) ? 1 + (int)(rnd() % 6) : 0;
        for (int h = 0; h < nh; h++) {
            const int pad = (int)(rnd() % kGPads), vel = 1 + (int)(rnd() % 127), off = (int)(rnd() % kBlock);
            const float tune = (rnd() % 3 == 0) ? 1.0f : frand(0.25f, 4.0f);
            const float dk = (rnd() % 3 == 0) ? 1.0f : 1.0f - frand(1e-5f, 2e-3f);
            a.trigger(k, pad, vel, off, tune, dk);
            b.trigger(k, pad, vel, off, tune, dk);
        }
        a.render();
        b.render();
        for (int g = 0; g < NUM_GGROUPS; g++)
            for (int c = 0; c < 2; c++)
                for (int i = 0; i < kBlock; i++)
                    if (!same_bits(a.buf[g][c][i], b.buf[g][c][i])) bad++;
        for (int v = 0; v < 2 * kGPads; v++) voices += a.v[v].on;
    }
    CHECK(bad == 0, "the drums differ from their frozen copy in %d samples", bad);
    CHECK(voices > 400000, "the drum reference test kept only %ld voice-blocks", voices);
    std::printf("drums: 200000 random blocks (%ld voice-blocks), samples %s, bit-identical to the general loop\n", voices, odd ? "off word boundaries" : "word-aligned");
}
static void test_publish_cache() {
    // random MIDI between ticks (every knob page, faders, fader buttons,
    // transport, pattern pads, keys, wheels), motion on and off; after each
    // tick, publish() again (a cache hit), and now and then a knob or fader
    // written behind the controller's back first (a miss): the bus equals
    // the frozen full recompute (tests/grit_ref.h ref_publish) byte for byte
    pstest::absent();
    g_c.init();
    int bad = 0, misses = 0;
    GritParams R;
    for (int t = 0; t < 120000; t++) {
        const uint32_t r = rnd() % 100;
        if (r < 30) {
            static const uint8_t base[4] = {21, 41, 51, 81};
            g_c.midi(0xB0, (uint8_t)(base[rnd() % 4] + rnd() % 8), (uint8_t)(rnd() % 128));
        } else if (r < 38) {
            g_c.midi(0xB0, (uint8_t)(71 + rnd() % 9), (uint8_t)(rnd() % 128));
        } else if (r < 41) {
            g_c.midi(0xB0, (uint8_t)(11 + rnd() % 8), (uint8_t)((rnd() & 1) * 127));  // fader buttons 1-8 (9 is NEXT PRESET)
        } else if (r < 42) {
            fbtn(g_c, 9);
        } else if (r < 44) {
            static const uint8_t tr[6] = {115, 116, 117, 118, 74, 77};
            cc16(g_c, tr[rnd() % 6]);
        } else if (r < 45) {
            cc16(g_c, rnd() & 1 ? 102 : 103);
        } else if (r < 47) {
            pattern(g_c, (int)(rnd() % kGPads));
        } else if (r < 52) {
            hit(g_c, (int)(rnd() % kGPads), 1 + (int)(rnd() % 127));
        } else if (r < 56) {
            const uint8_t n = (uint8_t)(30 + rnd() % 40);
            if (rnd() & 1) key_on(g_c, n, 100); else key_off(g_c, n);
        } else if (r < 58) {
            g_c.midi(0xB0, 1, (uint8_t)(rnd() % 128));
        } else if (r < 60) {
            g_c.midi(0xE0, (uint8_t)(rnd() % 128), (uint8_t)(rnd() % 128));
        } else if (r < 61) {
            g_c.midi(0xBF, 76, 127);  // (unmapped on ch 16 in some modes: harmless)
        }
        g_c.tick();
        if (rnd() % 50 == 0) {  // behind its back: the cache must notice
            if (rnd() & 1) g_c.knob[rnd() % NUM_GPAGES][rnd() % 8] = (uint8_t)(rnd() % 128);
            else g_c.fader[rnd() % NUM_GFADERS] = (uint8_t)(rnd() % 128);
            misses++;
        }
        if (rnd() % 200 == 0) g_c.motion_on = !g_c.motion_on;
        float lref = g_c.lfo_ph;
        ref::ref_publish(g_c, R, lref);
        g_c.publish();
        if (std::memcmp(&R, &gbus_grit().P, sizeof R) != 0) bad++;
    }
    CHECK(bad == 0, "the cached bus differs from a full recompute after %d of 120000 ticks", bad);
    std::printf("publish: 120000 random ticks (%d changes behind the controller's back), the cached bus equals a full recompute byte for byte\n", misses);
}
static void test_drum_cap() {
    // random hits (up to 6 a block, random pads, tunes and decays) on long
    // samples: in every block's render (the limits act first in it) at most
    // kGMaxVoices pads sound and kGMaxFades voices fade; the limits are reached
    static GritDrums a;
    a.init();
    synth_kit();
    const GritKit &k = grit_kit();
    int bad = 0, full_main = 0, full_fade = 0, most = 0;
    for (int blk = 0; blk < 100000; blk++) {
        const int nh = (rnd() % 3 == 0) ? 1 + (int)(rnd() % 6) : 0;
        for (int h = 0; h < nh; h++) {
            const float tune = (rnd() % 3 == 0) ? 1.0f : frand(0.25f, 4.0f);
            a.trigger(k, (int)(rnd() % kGPads), 1 + (int)(rnd() % 127), (int)(rnd() % kBlock), tune, 1.0f);
        }
        a.limit();  // as render begins (a second call changes nothing)
        int m = 0, f = 0;
        for (int i = 0; i < kGPads; i++) { m += a.v[i].on; f += a.v[kGPads + i].on; }
        if (m > kGMaxVoices || f > kGMaxFades) bad++;
        full_main += m == kGMaxVoices;
        full_fade += f == kGMaxFades;
        if (m + f > most) most = m + f;
        a.render();
    }
    CHECK(bad == 0, "%d blocks with more than %d pads sounding or %d fading", bad, kGMaxVoices, kGMaxFades);
    CHECK(full_main > 1000 && full_fade > 100, "the limits were reached only %d / %d times", full_main, full_fade);
    // a palm: 16 pads in one block while kGMaxVoices ring (no hat among
    // them: a closed hat's choke would move the open hat's voice): the
    // quietest go
    static const int ring[8] = {GP_KICK, GP_SNARE, GP_GHOST, GP_CLAP, GP_RIM, GP_SHAKE, GP_BOOM, GP_SNR2};
    a.init();
    synth_kit();
    for (int j = 0; j < kGMaxVoices; j++) a.trigger(k, ring[j], 127, 0, 1.0f, 1.0f);
    for (int b = 0; b < 20; b++) a.render();
    for (int p = 0; p < kGPads; p++) a.trigger(k, p, 20 + 6 * p, 0, 1.0f, 1.0f);
    a.render();
    int m = 0, f = 0;
    for (int i = 0; i < kGPads; i++) { m += a.v[i].on; f += a.v[kGPads + i].on; }
    bool top = true;  // the loudest new hits sound: pads 16 - kGMaxVoices .. 15
    for (int p = kGPads - kGMaxVoices; p < kGPads; p++) top = top && a.v[p].on;
    // the old voices fade (they had played 21 blocks); a stolen new hit
    // never sounded, so it stops and takes no fade slot
    bool old_fade = true;
    for (int j = 0; j < kGMaxVoices; j++) old_fade = old_fade && a.v[kGPads + ring[j]].on && a.v[kGPads + ring[j]].pos > 20 * kBlock;
    CHECK(m == kGMaxVoices && f <= kGMaxFades && top && old_fade, "a palm: %d sounding, %d fading, loudest kept %d, old voices fading %d", m, f, (int)top, (int)old_fade);
    // a steal: kGMaxVoices pads ringing (velocities falling: the last is the
    // quietest; no hat among them, so no choke frees a slot), one more struck
    // with a silent sample: the quietest fades, and only its end is heard,
    // 2 ms, not a step
    a.init();
    synth_kit();
    static std::vector<int16_t> zeros(48000, 0);
    const int quiet = ring[kGMaxVoices - 1];
    std::vector<float> y;
    bool stolen_ok = false;
    for (int blk = 0; blk < 200; blk++) {
        if (blk == 2)
            for (int j = 0; j < kGMaxVoices; j++) a.trigger(k, ring[j], 127 - 9 * j, 0, 1.0f, 1.0f);
        if (blk == 100) {
            GrainSource z = {zeros.data(), 48000, 1.0f};
            grit_kit_publish(grit_kit(), GP_CRASH, z);
            a.trigger(grit_kit(), GP_CRASH, 127, 5, 1.0f, 1.0f);
        }
        a.render();
        if (blk == 100) stolen_ok = !a.v[quiet].on && a.v[kGPads + quiet].on && a.v[GP_CRASH].on;
        for (int i = 0; i < kBlock; i++) {
            float s = 0.0f;
            for (int g = 0; g < NUM_GGROUPS; g++) s += a.buf[g][0][i] + a.buf[g][1][i];
            y.push_back(s);
        }
    }
    int sounding = 0;
    for (int i = 0; i < kGPads; i++) sounding += a.v[i].on;
    const double r = click_ratio(y.data(), y.size(), 100 * kBlock - 960, 108 * kBlock, 0.002f);
    CHECK(sounding == kGMaxVoices, "after the steal %d pads sound", sounding);
    CHECK(stolen_ok, "the steal did not fade the quietest pad");
    CHECK(r < 3.0, "a stolen voice clicks: ratio %.2f", r);
    std::printf("drum limits: 100000 random blocks, never more than %d sounding and %d fading (at most %d voices in a block); a palm keeps the %d loudest; a steal scores %.2f\n",
                kGMaxVoices, kGMaxFades, most, kGMaxVoices, r);
    synth_kit();
}
static void test_delay2() {
    // GDelay2 against two freak::Delay: the slewed time bit for bit (the
    // slew's clamp skipped only where it cannot bind), the output within the
    // read-position rounding: Delay's float position keeps 2^-7 sample at
    // 96000, the signal (sines <= 2 kHz, |x| <= 1) moves <= 0.27 a sample, so
    // a read differs by <= 2.1e-3, and the loop (fb <= 0.9, its low-pass a
    // gain <= 1) sums at most 1 / (1 - 0.9) of it: 0.021
    const int32_t n = kGDelayLen;
    static std::vector<float> m1(n), m2(n), m3(n), m4(n);
    GDelay2 a;
    Delay dl, dr;
    a.init(m1.data(), m2.data(), n);
    dl.init(m3.data(), n);
    dr.init(m4.data(), n);
    float t = 0.0f, fb = 0.5f, worst = 0.0f, peak = 0.0f;
    int tbad = 0, next = 0, jumps = 0;
    double ph1 = 0.0, ph2 = 0.0;
    for (int blk = 0; blk < 120000; blk++) {
        if (blk == next) {
            t = (rnd() % 8 == 0) ? frand(-10.0f, 2.0f * n) : frand(1.0f, (float)n);  // some outside the range
            fb = frand(0.0f, 0.9f);
            next = blk + 1 + (int)(rnd() % 2000);
            jumps++;
        }
        float il[kBlock], ir[kBlock], al[kBlock], ar[kBlock];
        for (int i = 0; i < kBlock; i++) {
            ph1 += 2 * M_PI * 1900.0 / 48000.0;
            ph2 += 2 * M_PI * 317.0 / 48000.0;
            il[i] = (float)(0.5 * std::sin(ph1) + 0.4 * std::sin(ph2));
            ir[i] = (float)(0.6 * std::sin(ph2 * 1.5));
        }
        a.block(il, ir, t, fb, al, ar);
        for (int i = 0; i < kBlock; i++) {
            const float bl = dl.process(il[i], t, fb), br = dr.process(ir[i], t, fb);
            if (std::fabs(bl) > peak) peak = std::fabs(bl);
            const float e = std::max(std::fabs(al[i] - bl), std::fabs(ar[i] - br));
            if (e > worst) worst = e;
        }
        if (!same_bits(a.t, dl.t)) tbad++;
    }
    CHECK(tbad == 0, "GDelay2's time left Delay's in %d blocks", tbad);
    CHECK(worst <= 0.021f, "GDelay2 differs from Delay by %g (bound 0.021)", worst);
    CHECK(peak > 0.5f, "the delays' output peaks at %g only", peak);
    std::printf("delay: %d time changes over 120000 blocks, the slewed time bit-identical to freak::Delay, outputs within %.1e (bound 2.1e-2)\n", jumps, worst);
}

int main() {
    test_table();
    test_clock();
    test_bassline();
    test_keys();
    test_record();
    test_motion();
    test_transport();
    test_saved_presets();
    test_engine_bounds();
    test_twins();
    test_bass_ref();
    test_bass_pause();
    test_drums_ref(false);
    test_drums_ref(true);
    test_drum_cap();
    test_delay2();
    test_publish_cache();
    std::printf("clicks:\n");
    test_clicks();
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("grit: all tests passed\n");
    return 0;
}
