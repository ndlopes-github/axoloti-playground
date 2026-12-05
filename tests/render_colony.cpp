// Host renderer for the colony groovebox as it plays: the same controller,
// sequencer and engine as the board (lib/colony_ctl.h, lib/colony_seq.h,
// lib/colony_voice.h; the code of objects/colony_voices.axo). Dry, as the
// other demos (no delay or reverb). One stereo WAV:
//   make render_colony && ./tests/render_colony out.wav
// Every preset in turn from its top pad, 9 s each (four or five bars: the
// automaton steps once or twice), one continuous performance. In preset 4
// a key gesture (C2 Eb2 G2 Bb2) sets the bass notes at 3 s. 2 s of tail.
// Printed per preset: the hits, the generations, peak and rms.
//   ./tests/render_colony out.wav tour
// instead: one groove that lives for 38 bars, every change a control as the
// Launchkey sends it (knobs and faders turned through the pickup): first
// colony with GENERATION every bar; gliders dropped into SNARE, CLAP and
// METAL with their LIFE raised; RULE > HIGHLIFE, SEEDS, DAY & NIGHT; DICE,
// FREEZE, KICK and BASS muted for a break; ANCHOR hits, new bass notes, the
// BASS tone opening; FREEZE off, TEMPO and SWING up, RULE to SPARSE then
// PULSE, the MOD wheel up; Stop. Printed per scene: start, peak, rms and
// tests/click_metric.h's ratio.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <initializer_list>
#include <vector>

#include "../lib/colony_ctl.h"
#include "click_metric.h"

using namespace freak;

// ---- the tour: Launchkey messages at step positions (step k of the run
// starts at position k; 16 a bar), so a tempo change keeps them on the bar.
struct TMsg { double at; uint8_t s, d1, d2; };
// A control moved from position a to b towards target: a knob or fader
// through the pickup (plan_turn), or raw (the mod wheel: from to target).
struct TTurn { double a, b; uint8_t cc; int target, from, end, last, state; bool raw; };
struct TScene { double at; const char *name; };
struct Script {
    std::vector<TMsg> msg;
    std::vector<TTurn> turn;
    std::vector<TScene> scene;
    uint8_t fbtn[9] = {0, 0, 0, 0, 0, 0, 0, 0, 0};  // fader buttons toggle 127 / 0 (factory mode)
    void cc(double t, uint8_t s, uint8_t d1, uint8_t d2) { msg.push_back({t, s, d1, d2}); }
    void press(double t, uint8_t d1) { cc(t, 0xBF, d1, 127); cc(t, 0xBF, d1, 0); }  // a ch 16 button
    void button(double t, int n) { fbtn[n - 1] ^= 127; cc(t, 0xB0, (uint8_t)(10 + n), fbtn[n - 1] ? 127 : 0); }
    void pad(double t, uint8_t note) { cc(t, 0x99, note, 100); cc(t, 0x99, note, 0); }  // Drum mode
    void knob(double a, double b, uint8_t c, int target) { turn.push_back({a, b, c, target, 0, 0, -1, 0, false}); }
    void wheel(double a, double b, int from, int to) { turn.push_back({a, b, 1, to, from, to, -1, 1, true}); }
    void at(double t, const char *name) { scene.push_back({t, name}); }
};

// Which page and knob (or fader) a ch 1 CC moves in colony; false if neither.
static bool colony_slot(uint8_t cc, int &pg, int &k, bool &fader) {
    fader = false;
    const int pc = pot_cc(cc);
    if (pc >= 0) { pg = pc >> 3; k = pc & 7; return true; }
    if (cc >= kCPot4CC && cc < kCPot4CC + 8) { pg = CPAGE_ANCHOR; k = cc - kCPot4CC; return true; }
    if (cc >= 71 && cc <= 79) { pg = 0; k = cc - 71; fader = true; return true; }
    return false;
}

// The sweep a hand makes to bring knob k of page pg (or fader k) to target:
// it starts where the physical control is (never moved: at the stored
// value, so the pickup catches at once) and ends on the CC value at which
// the controller's pickup (Launchkey::follow, after the reanchoring a page
// change does) lands on target, found by simulating the sweep through every
// value for each candidate end. The renderer checks where it really landed.
template <class C>
static void plan_turn(const C &c, int pg, int k, bool fader, int target, int &from, int &end) {
    uint8_t val0, aval0;
    bool picked0;
    int16_t anc0;
    if (fader) {
        val0 = c.fader[k]; picked0 = c.fpicked[k]; anc0 = c.fanchor_phys[k]; aval0 = c.fanchor_val[k];
        from = c.fphys_known[k] ? c.fphys[k] : val0;
    } else {
        val0 = c.knob[pg][k];
        if (pg != c.page) {  // set_page's reanchor_knobs
            const int d = (int)c.phys[k] - (int)val0;
            picked0 = c.phys_known[k] && d >= -2 && d <= 2;
            anc0 = c.phys_known[k] ? c.phys[k] : -1;
            aval0 = val0;
        } else {
            picked0 = c.picked[pg][k]; anc0 = c.anchor_phys[pg][k]; aval0 = c.anchor_val[pg][k];
        }
        from = c.phys_known[k] ? c.phys[k] : val0;
    }
    int best = 1 << 30;
    end = from;
    for (int e = 0; e < 128; e++) {
        uint8_t v = val0, av = aval0;
        bool p = picked0;
        int16_t a = anc0;
        const int dir = e >= from ? 1 : -1;
        for (int x = from;; x += dir) {
            Launchkey::follow(v, p, a, av, (uint8_t)x);
            if (x == e) break;
        }
        const int score = 256 * std::abs((int)v - target) + std::abs(e - target);
        if (score < best) { best = score; end = e; }
    }
}

static void script_tour(Script &s) {
    const double B = 16.0;  // a bar
    // 1: the power-on groove from its top pad; GENERATION to every bar
    s.at(0, "first colony (top pad 1), GENERATION every bar");
    s.pad(0, 40);
    s.knob(0.5 * B, 1.5 * B, 51 + CG_GENS, 0);
    // 2: a new colony (DICE: about a quarter of the cells alive); LIFE up on
    // six tracks, so the colony is heard over the anchors
    s.at(6 * B, "DICE (Capture): a new colony; LIFE up on six tracks");
    s.press(6 * B - 1, 74);
    s.knob(6 * B, 7 * B, 41 + CT_SNARE, 120);
    s.knob(6.5 * B, 7.5 * B, 41 + CT_CLAP, 120);
    s.knob(7 * B, 8 * B, 41 + CT_OHAT, 110);
    s.knob(7.5 * B, 8.5 * B, 41 + CT_PERC, 120);
    s.knob(8 * B, 9 * B, 41 + CT_METAL, 120);
    s.knob(8.5 * B, 9.5 * B, 41 + CT_BASS, 110);
    // 3: the rule (it acts at the next generation)
    s.at(12 * B, "RULE > HIGHLIFE, then SEEDS, then DAY & NIGHT");
    s.press(12 * B - 1, 103);
    s.press(14 * B - 1, 103);
    s.press(16 * B - 1, 103);
    // 4: gliders, the colony kept; a break
    s.at(18 * B, "gliders into SNARE and CLAP (bottom pads), FREEZE (Quantise), KICK and BASS muted for two bars");
    s.pad(18 * B - 1, 37);  // bottom pad 2: SNARE
    s.pad(19 * B - 1, 38);  // bottom pad 3: CLAP
    s.press(20 * B - 1, 75);
    s.button(22 * B - 0.5, 1 + CT_KICK);
    s.button(22 * B - 0.5, 1 + CT_BASS);
    // 5: back in; the anchors, new bass notes, the bass tone
    s.at(24 * B, "back in; ANCHOR hits, new bass notes (A1 C2 E2 G2), BASS tone opening");
    s.button(24 * B - 0.5, 1 + CT_KICK);
    s.button(24 * B - 0.5, 1 + CT_BASS);
    s.knob(24 * B, 25 * B, kCPot4CC + CT_KICK, 40);    // 5 hits
    s.knob(24 * B, 25 * B, kCPot4CC + CT_CLAP, 19);    // 2 hits (knob 3 sits at 120: the pickup moves it in steps of 19)
    s.knob(25 * B, 26 * B, kCPot4CC + CT_BASS, 56);    // 7 hits
    for (uint8_t n : {33, 36, 40, 43}) s.cc(25 * B + 4, 0x90, n, 90);
    for (uint8_t n : {33, 36, 40, 43}) s.cc(25 * B + 8, 0x80, n, 0);
    s.knob(26 * B, 28 * B, 21 + CT_BASS, 99);          // knob 8 sits at 94 (LIFE): the pickup moves it in steps of 2.3
    // 6: it lives again, faster
    s.at(30 * B, "FREEZE off, TEMPO 140 and SWING up, RULE to SPARSE, then PULSE with the MOD wheel up");
    s.press(30 * B - 1, 75);
    s.press(30 * B - 1, 103); s.press(30 * B - 1, 103); s.press(30 * B - 1, 103);  // MOVE, 34 LIFE, SPARSE
    s.knob(30 * B, 32 * B, 51 + CG_TEMPO, 91);         // 140.3 BPM
    s.knob(30 * B, 31 * B, 51 + CG_SWING, 47);         // 0.185 of a step (knob 7 sits at 120: steps of 16)
    s.press(34 * B - 1, 103);                          // PULSE
    s.wheel(34 * B, 35 * B, 0, 100);
    s.press(38 * B, 116);                              // Stop
}

static void write_wav2(const char *path, const std::vector<float> &l, const std::vector<float> &r);

static int run_tour(const char *path) {
    static ColonyCtl c;
    static ColonyEngine e;
    c.init();
    e.init();
    Script s;
    script_tour(s);
    std::stable_sort(s.msg.begin(), s.msg.end(), [](const TMsg &a, const TMsg &b) { return a.at < b.at; });
    std::vector<float> L, R;
    std::vector<size_t> mark;
    std::vector<uint32_t> mhits, mgens;  // hits played and generations at each mark
    uint32_t track_hits[kCTracks] = {0, 0, 0, 0, 0, 0, 0, 0};
    std::vector<std::vector<uint32_t> > mtrack;  // hits per track at each mark
    // the colony per scene: cells changed by its generations, population range
    uint16_t prev[kCTracks];
    for (int r = 0; r < kCTracks; r++) prev[r] = c.grid.g[r];
    uint32_t lastgen = c.grid.gens, changed = 0;
    int pmin = 999, pmax = 0;
    std::vector<uint32_t> mchanged;
    std::vector<int> mpmin, mpmax;
    float bl[kBlock], br[kBlock];
    size_t next = 0, sc = 0;
    bool started = false;
    int nan = 0, over = 0, missed = 0;
    const long tail = (long)(2.0f * kControlRate);
    long after_stop = -1;
    const uint32_t h0 = e.hits_played;
    for (long blk = 0; after_stop < tail; blk++) {
        if (c.running) started = true;
        // the position: step k of the run starts at k
        const double pos = c.steps == 0 ? 0.0 : (double)(c.steps - 1) + (double)c.clock.acc / (double)kCStepUnits;
        auto due = [&](double t) { return c.running ? pos >= t : (!started && t <= 0.0); };
        for (TTurn &t : s.turn) {  // where the last block's final value landed
            if (t.state != 2) continue;
            t.state = 3;
            if (t.raw) continue;
            int pg, k;
            bool fd;
            colony_slot(t.cc, pg, k, fd);
            const int v = fd ? c.fader[k] : c.knob[pg][k];
            if (v != t.target) { std::printf("  turn CC %d at step %.1f landed on %d, not %d\n", t.cc, t.b, v, t.target); missed++; }
        }
        // a scene starts with the block in which its first step plays (and its generation)
        const double inc = c.running ? (double)kBlock * (double)c.clock.b10 / (double)kCStepUnits : 0.0;
        while (sc < s.scene.size() && due(s.scene[sc].at - inc)) {
            mark.push_back(L.size());
            mhits.push_back(e.hits_played);
            mgens.push_back(c.grid.gens);
            mtrack.push_back(std::vector<uint32_t>(track_hits, track_hits + kCTracks));
            mchanged.push_back(changed);
            mpmin.push_back(pmin);
            mpmax.push_back(pmax);
            pmin = 999;
            pmax = 0;
            sc++;
        }
        while (next < s.msg.size() && due(s.msg[next].at)) { c.midi(s.msg[next].s, s.msg[next].d1, s.msg[next].d2); next++; }
        for (TTurn &t : s.turn) {
            if (t.state >= 2 || !c.running || pos < t.a) continue;
            if (t.state == 0 && !t.raw) {
                int pg, k;
                bool fd;
                colony_slot(t.cc, pg, k, fd);
                plan_turn(c, pg, k, fd, t.target, t.from, t.end);
            }
            t.state = 1;
            const double u = t.b > t.a ? std::min(1.0, (pos - t.a) / (t.b - t.a)) : 1.0;
            const int v = t.from + (int)std::lround((t.end - t.from) * u);
            if (v != t.last) { c.midi(0xB0, t.cc, (uint8_t)v); t.last = v; }
            if (u >= 1.0) t.state = 2;
        }
        c.tick();
        for (int h = 0; h < cbus().nhits; h++) track_hits[cbus().hit[h].track]++;
        if (c.grid.gens != lastgen) {  // a generation: what it changed, how many it left alive
            for (int r = 0; r < kCTracks; r++) changed += (uint32_t)__builtin_popcount((unsigned)(prev[r] ^ c.grid.g[r]));
            lastgen = c.grid.gens;
            pmin = std::min(pmin, c.grid.population());
            pmax = std::max(pmax, c.grid.population());
        }
        for (int r = 0; r < kCTracks; r++) prev[r] = c.grid.g[r];  // DICE, gliders: not counted as changes
        e.render(cbus(), bl, br);
        for (int i = 0; i < kBlock; i++) {
            if (!std::isfinite(bl[i]) || !std::isfinite(br[i])) { nan++; bl[i] = br[i] = 0.0f; }
            over += std::fabs(bl[i]) > 1.0f || std::fabs(br[i]) > 1.0f;  // the writer's clamp would act
            L.push_back(bl[i]);
            R.push_back(br[i]);
        }
        if (started && !c.running) after_stop++;
        if (blk > 10 * 60 * (long)kControlRate) break;  // safety
    }
    mark.push_back(L.size());
    mhits.push_back(e.hits_played);
    mgens.push_back(c.grid.gens);
    mtrack.push_back(std::vector<uint32_t>(track_hits, track_hits + kCTracks));
    mchanged.push_back(changed);
    mpmin.push_back(pmin);
    mpmax.push_back(pmax);
    for (size_t i = 0; i + 1 < mark.size(); i++) {
        const size_t a = mark[i], b = mark[i + 1];
        double s2 = 0;
        float pk = 0;
        for (size_t j = a; j < b; j++) {
            s2 += 0.5 * (L[j] * L[j] + R[j] * R[j]);
            pk = std::max(pk, std::max(std::fabs(L[j]), std::fabs(R[j])));
        }
        const double cl = std::max(click_ratio(L.data(), L.size(), a, b), click_ratio(R.data(), R.size(), a, b));
        const double t0 = a / kSampleRate;
        std::printf("%2d:%04.1f %-86s %4u hits %2u gens, peak %.3f rms %.3f click %5.1f\n", (int)(t0 / 60), std::fmod(t0, 60.0),
                    i < s.scene.size() ? s.scene[i].name : "tail", mhits[i + 1] - mhits[i], mgens[i + 1] - mgens[i], pk,
                    std::sqrt(s2 / (double)(b > a ? b - a : 1)), cl);
        std::printf("        hits per track (KICK SNARE CLAP HAT OPEN HAT PERC METAL BASS):");
        for (int t = 0; t < kCTracks; t++) std::printf(" %u", mtrack[i + 1][t] - mtrack[i][t]);
        if (mpmax[i + 1] > 0)
            std::printf("; the colony: %d-%d cells alive after its generations, which changed %u\n", mpmin[i + 1], mpmax[i + 1],
                        mchanged[i + 1] - mchanged[i]);
        else
            std::printf("; no generation\n");
    }
    write_wav2(path, L, R);
    std::printf("%s: %.1f s, %u hits, %u generations, %u reseeds, rule %s, %.1f BPM, NaN %d, over 1: %d, turns off target %d\n",
                path, L.size() / kSampleRate, e.hits_played - h0, c.grid.gens, c.grid.reseeds, kCRules[c.rule].name,
                c.tempo10() / 10.0, nan, over, missed);
    return 0;
}

static void write_wav2(const char *path, const std::vector<float> &l, const std::vector<float> &r) {
    FILE *f = std::fopen(path, "wb");
    if (!f) { std::perror(path); std::exit(1); }
    const uint32_t n = (uint32_t)l.size(), rate = (uint32_t)kSampleRate, bytes = n * 4;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32(rate); u32(rate * 4); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    for (uint32_t i = 0; i < n; i++)
        for (float s : {l[i], r[i]}) {
            const float c = s > 1.0f ? 1.0f : s < -1.0f ? -1.0f : s;
            u16((uint16_t)(int16_t)std::lrint(c * 32767.0f));
        }
    std::fclose(f);
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "colony.wav";
    if (argc > 2 && !std::strcmp(argv[2], "tour")) return run_tour(path);
    static ColonyCtl c;
    static ColonyEngine e;
    c.init();
    e.init();
    std::vector<float> L, R;
    float bl[kBlock], br[kBlock];
    const long per = (long)(9.0f * kControlRate), tail = (long)(2.0f * kControlRate);
    for (int p = 0; p <= kNumCPresets; p++) {
        const bool last = p == kNumCPresets;
        if (!last) c.midi(0x99, (uint8_t)(p < 4 ? 40 + p : 48 + p - 4), 100);  // top pad p + 1
        else c.midi(0xBF, 116, 127);                                           // Stop: the tail
        const size_t from = L.size();
        const uint32_t h0 = e.hits_played;
        for (long b = 0; b < (last ? tail : per); b++) {
            if (p == 3 && b == (long)(3.0f * kControlRate))
                for (uint8_t n : {36, 39, 43, 46}) c.midi(0x90, n, 90);
            if (p == 3 && b == (long)(3.3f * kControlRate))
                for (uint8_t n : {36, 39, 43, 46}) c.midi(0x80, n, 0);
            c.tick();
            e.render(cbus(), bl, br);
            for (int i = 0; i < kBlock; i++) { L.push_back(bl[i]); R.push_back(br[i]); }
        }
        double s2 = 0;
        float pk = 0;
        for (size_t i = from; i < L.size(); i++) {
            s2 += 0.5 * (L[i] * L[i] + R[i] * R[i]);
            pk = std::max(pk, std::max(std::fabs(L[i]), std::fabs(R[i])));
        }
        std::printf("%-15s %3u hits, %u generations, peak %.3f rms %.3f\n", last ? "tail" : kCPresets[p].name,
                    e.hits_played - h0, last ? 0u : c.grid.gens, pk, std::sqrt(s2 / (double)(L.size() - from)));
    }
    write_wav2(path, L, R);
    std::printf("%s: %.1f s\n", path, L.size() / kSampleRate);
    return 0;
}
