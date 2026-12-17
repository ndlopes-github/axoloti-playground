// Host renderer for the grit drum-and-bass box as it plays: the same
// controller, sequencer and engine as the board (lib/grit_ctl.h,
// lib/grit_seq.h, lib/grit_voice.h; the code of objects/grit_engine.axo),
// the kit from objects/kit_grit (as the card's /grit), the delay, reverb
// and flanger of the engine itself (the presets send to them). One stereo
// WAV:
//   make render_grit && ./tests/render_grit out.wav [kit dir]
// Every preset in turn on pattern 1 (two step), four bars each, changed by
// NEXT PRESET on the bar line, one continuous performance; 2 s of tail.
// Printed per preset: hits, peak, rms and tests/click_metric.h's ratio.
//   ./tests/render_grit out.wav [kit dir] tour
// instead: one take from power-on, every change a control as the
// Launchkey sends it (knobs and faders turned through the pickup, pads
// with pressure, keys): see script_tour for the scenes. Printed per scene:
// start, hits, peak, rms and the click ratio.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <initializer_list>
#include <vector>

#include "../lib/grains_bank.h"
#include "../lib/grit_ctl.h"
#include "click_metric.h"

using namespace freak;

// ---- the kit: objects/kit_grit/NN_name.wav, pad NN
struct FileReader {
    FILE *f;
    uint32_t read(uint32_t off, uint8_t *buf, uint32_t n) {
        if (fseek(f, off, SEEK_SET) != 0) return 0;
        return (uint32_t)fread(buf, 1, n, f);
    }
};
struct HeapAlloc { void *operator()(uint32_t n) { return malloc(n); } };

static int load_kit(const char *dir) {
    static const char *names[kGPads] = {"01_kick", "02_snare", "03_ghost", "04_clap", "05_chat", "06_ohat", "07_rim", "08_shake",
                                        "09_boom", "10_snr2", "11_crash", "12_bell", "13_chat7", "14_bongo", "15_tom", "16_ride"};
    std::vector<uint32_t> stage((kMaxBlockAlign + kStage) / 4);
    GritKit &k = grit_kit();
    int loaded = 0;
    for (int p = 0; p < kGPads; p++) {
        char fn[512];
        snprintf(fn, sizeof fn, "%s/%s.wav", dir, names[p]);
        FILE *f = fopen(fn, "rb");
        if (!f) { printf("kit: %s missing\n", fn); continue; }
        fseek(f, 0, SEEK_END);
        const uint32_t size = (uint32_t)ftell(f);
        FileReader rd = {f};
        HeapAlloc alloc;
        const GrainSource s = load_wav(rd, size, (uint8_t *)stage.data(), alloc);
        fclose(f);
        if (s.len > 0) { grit_kit_publish(k, p, s); loaded++; }
    }
    return loaded;
}

// ---- the engine, as the object sets it up
static GritCtl g_c;
static GritEngine g_e;
static std::vector<float> g_dl(kGDelayLen), g_dr(kGDelayLen);
static std::vector<uint16_t> g_rmem(kGReverbBytes / 2);
static elements::Reverb g_rev;
static void engine_init() {
    std::memset((void *)&g_rev, 0, sizeof g_rev);  // the board's lives in zeroed bss
    g_rev.Init(g_rmem.data());
    g_e.init(g_dl.data(), g_dr.data(), &g_rev);
    g_c.init();
}

// ---- the tour: Launchkey messages at positions in 16ths since Play (16th
// k of the run starts at position k), so a tempo change keeps them on the
// bar line.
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
    void hit(double t, uint8_t note, uint8_t v) { cc(t, 0x99, note, v); cc(t + 0.5, 0x99, note, 0); }  // Drum mode
    void hold(double t, double u, uint8_t note, uint8_t v, uint8_t pressure) {  // a pad pressed harder, then released
        cc(t, 0x99, note, v);
        cc(t + 0.25, 0xA9, note, pressure);
        cc(u, 0x99, note, 0);
    }
    void key(double t, double u, uint8_t n, uint8_t v) { cc(t, 0x90, n, v); cc(u, 0x80, n, 0); }
    void pattern(double t, uint8_t note) {  // PATTERN held + a pad
        cc(t, 0xBF, 104, 127); cc(t, 0x99, note, 100); cc(t, 0x99, note, 0); cc(t, 0xBF, 104, 0);
    }
    void knob(double a, double b, uint8_t c, int target) { turn.push_back({a, b, c, target, 0, 0, -1, 0, false}); }
    void wheel(double a, double b, int from, int to) { turn.push_back({a, b, 1, to, from, to, -1, 1, true}); }
    void at(double t, const char *name) { scene.push_back({t, name}); }
};

// Which page and knob (or fader) a ch 1 CC moves in grit; false if neither.
static bool grit_slot(uint8_t cc, int &pg, int &k, bool &fader) {
    fader = false;
    const int pc = pot_cc(cc);
    if (pc >= 0) { pg = pc >> 3; k = pc & 7; return true; }
    if (cc >= kGPot4CC && cc < kGPot4CC + 8) { pg = GPG_GRIT; k = cc - kGPot4CC; return true; }
    if (cc >= 71 && cc <= 79) { pg = 0; k = cc - 71; fader = true; return true; }
    return false;
}

// The sweep a hand makes to bring knob k of page pg (or fader k) to target
// (render_colony.cpp's, the same pickup): it starts where the physical
// control is (never moved: at the stored value, so the pickup catches at
// once) and ends on the CC value at which the controller's pickup
// (Launchkey::follow, after the reanchoring a page change does) lands on
// target, found by simulating the sweep for each candidate end. The
// renderer checks where it really landed.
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

// Pads (Drum mode, ch 10): bottom row notes 36-39, 44-47 = pads 1-8, top
// row 40-43, 48-51 = pads 9-16.
enum { N_KICK = 36, N_SNARE = 37, N_GHOST = 38, N_CLAP = 39, N_CHAT = 44, N_OHAT = 45, N_RIM = 46, N_SHAKE = 47,
       N_BOOM = 40, N_SNR2 = 41, N_CRASH = 42, N_BELL = 43, N_CHAT7 = 48, N_BONGO = 49, N_TOM = 50, N_RIDE = 51 };

static void script_tour(Script &s) {
    const double B = 16.0;  // a bar
    // 1: power-on, Play: pattern 1 (two step), preset 1 (sub, a sine)
    s.at(0, "power-on: two step (pattern 1), preset sub");
    s.press(0, 115);
    // 2: the wave and the filter
    s.at(4 * B, "Track >: REESE; CUTOFF opening, RESONANCE and ENV MOD up");
    s.press(4 * B - 0.5, 103);
    s.knob(4 * B, 6 * B, 27, 100);   // CUTOFF
    s.knob(5 * B, 7 * B, 28, 75);    // RESONANCE
    s.knob(6 * B, 8 * B, 23, 70);    // ENV MOD
    // 3: the LFO on the beat, the mod wheel adding depth
    s.at(8 * B, "LFO RATE 1/8, the MOD wheel up: the cutoff wobbles");
    s.knob(8 * B, 8.5 * B, 21, 80);  // LFO RATE: zone 6 = 1/8
    s.wheel(8.5 * B, 10 * B, 0, 110);
    s.wheel(11 * B, 12 * B, 110, 0);
    // 4: pads on top; a pad pressed harder rolls
    s.at(12 * B, "pads on top: CLAP, BONGO; SNARE pressed harder rolls (1/16), then ROLL 1/32");
    for (int b = 12; b < 16; b++) {
        s.hit(b * B + 6, N_CLAP, 90);
        s.hit(b * B + 14, N_BONGO, 70);
    }
    s.hold(13 * B + 8, 14 * B, N_SNARE, 100, 120);
    s.knob(14 * B, 14.5 * B, kGPot4CC + GT_ROLL, 127);
    s.hold(15 * B, 15 * B + 8, N_SNARE, 100, 127);
    // 5: a new pattern on the bar line; the kick and snare reshaped
    s.at(16 * B, "PATTERN + pad 2: amen chop on the bar line; KICK TUNE down, SNARE DECAY short");
    s.pattern(16 * B - 2, N_SNARE);
    s.knob(17 * B, 19 * B, 41 + GD_KICKTUNE, 40);
    s.knob(19 * B, 21 * B, 41 + GD_SNAREDECAY, 55);
    // 6: the GRIT page
    s.at(24 * B, "GRIT page: CRUSH and RATE (the drums lo-fi), LOW BOOST; the DIRT fader up, then down");
    s.knob(24 * B, 26 * B, kGPot4CC + GT_CRUSH, 90);
    s.knob(25 * B, 27 * B, kGPot4CC + GT_RATE, 75);
    s.knob(27 * B, 28 * B, kGPot4CC + GT_BOOST, 110);
    s.knob(28 * B, 30 * B, 71 + GF_DIRT, 110);
    s.knob(30 * B, 31 * B, kGPot4CC + GT_CRUSH, 0);
    s.knob(30 * B, 31 * B, kGPot4CC + GT_RATE, 0);
    s.knob(31 * B, 32 * B, 71 + GF_DIRT, 30);
    // 7: the effects; a fill
    s.at(32 * B, "FX page: DELAY LEVEL and FEEDBACK, FLANGER on the drums; FILL into bar 36");
    s.knob(32 * B, 33 * B, 51 + GX_DLEVEL, 70);
    s.knob(32 * B, 33 * B, 51 + GX_DFB, 75);
    s.knob(33 * B, 35 * B, 51 + GX_FLANGER, 100);
    s.press(35 * B, 74);
    s.knob(37 * B, 38 * B, 51 + GX_DLEVEL, 0);
    s.knob(38 * B, 39 * B, 51 + GX_FLANGER, 0);
    // 8: the bass from the keys (two octaves down), then TRANSPOSE
    s.at(40 * B, "keys: a bass line played (accents, slides); low keys TRANSPOSE +3, then back");
    s.key(40 * B + 0, 40 * B + 3, 53, 112);   // F1, accent
    s.key(40 * B + 4, 40 * B + 5, 53, 80);
    s.key(40 * B + 6, 40 * B + 10, 56, 90);   // A flat 1
    s.key(40 * B + 9, 40 * B + 12, 58, 90);   // B flat 1, a slide (A flat still held)
    s.key(41 * B + 0, 41 * B + 2, 60, 115);   // C2, accent
    s.key(41 * B + 4, 41 * B + 8, 53, 80);
    s.key(41 * B + 7, 41 * B + 12, 48, 100);  // C1, a slide down
    s.key(41 * B + 14, 41 * B + 15, 51, 90);
    s.key(43 * B - 1, 43 * B, 39, 90);        // D sharp: +3
    s.key(47 * B - 1, 47 * B, 36, 90);        // C: none
    // 9: HALF TIME and a break
    s.at(48 * B, "HALF TIME; KICK and BASS muted for a break, back; HALF TIME off");
    s.button(48 * B - 1, 1 + GBT_HALF);
    s.button(52 * B - 0.5, 1 + GBT_MKICK);
    s.button(52 * B - 0.5, 1 + GBT_MBASS);
    s.button(54 * B - 0.5, 1 + GBT_MKICK);
    s.button(54 * B - 0.5, 1 + GBT_MBASS);
    s.button(56 * B - 1, 1 + GBT_HALF);
    // 10: a broken-beat pattern at its own tempo, another sound
    s.at(56 * B, "PATTERN + pad 9: broken (124 BPM); NEXT PRESET: reese");
    s.pattern(56 * B - 2, N_BOOM);
    s.button(56 * B, 1 + GBT_PRESET);
    // 11: recorded into the pattern, then undone
    s.at(60 * B, "Record: claps played into the pattern, they repeat; Undo takes them out");
    s.press(60 * B - 0.5, 117);
    for (double t : {4.0, 12.0, 20.0, 30.0}) s.hit(60 * B + t, N_CLAP, 100);
    s.press(62 * B - 0.5, 117);
    s.press(64 * B - 0.5, 77);
    s.press(66 * B, 116);  // Stop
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

static void stats(const std::vector<float> &L, const std::vector<float> &R, size_t a, size_t b, float &pk, double &rms, double &cl) {
    double s2 = 0;
    pk = 0;
    for (size_t j = a; j < b; j++) {
        s2 += 0.5 * (L[j] * L[j] + R[j] * R[j]);
        pk = std::max(pk, std::max(std::fabs(L[j]), std::fabs(R[j])));
    }
    rms = std::sqrt(s2 / (double)(b > a ? b - a : 1));
    cl = std::max(click_ratio(L.data(), L.size(), a, b), click_ratio(R.data(), R.size(), a, b));
}

// 16ths since Play, with the fraction of the one playing
static double position(const GritCtl &c) {
    return c.seq.ticks == 0 ? 0.0 : (double)(c.seq.ticks - 1) + (double)c.seq.clock.acc / (double)kGStepUnits;
}

static int run_tour(const char *path) {
    Script s;
    script_tour(s);
    std::stable_sort(s.msg.begin(), s.msg.end(), [](const TMsg &a, const TMsg &b) { return a.at < b.at; });
    std::vector<float> L, R;
    std::vector<size_t> mark;
    std::vector<uint32_t> mhits;
    uint32_t hits = 0;
    float bl[kBlock], br[kBlock];
    size_t next = 0, sc = 0;
    bool started = false;
    int nan = 0, over = 0, missed = 0;
    const long tail = (long)(2.0f * kControlRate);
    long after_stop = -1;
    for (long blk = 0; after_stop < tail; blk++) {
        if (g_c.seq.running) started = true;
        const double pos = position(g_c);
        auto due = [&](double t) { return g_c.seq.running ? pos >= t : (!started && t <= 0.0); };
        for (TTurn &t : s.turn) {  // where the last block's final value landed
            if (t.state != 2) continue;
            t.state = 3;
            if (t.raw) continue;
            int pg, k;
            bool fd;
            grit_slot(t.cc, pg, k, fd);
            const int v = fd ? g_c.fader[k] : g_c.knob[pg][k];
            if (v != t.target) { std::printf("  turn CC %d at step %.1f landed on %d, not %d\n", t.cc, t.b, v, t.target); missed++; }
        }
        while (sc < s.scene.size() && due(s.scene[sc].at)) {
            mark.push_back(L.size());
            mhits.push_back(hits);
            sc++;
        }
        while (next < s.msg.size() && due(s.msg[next].at)) { g_c.midi(s.msg[next].s, s.msg[next].d1, s.msg[next].d2); next++; }
        for (TTurn &t : s.turn) {
            if (t.state >= 2 || !g_c.seq.running || pos < t.a) continue;
            if (t.state == 0 && !t.raw) {
                int pg, k;
                bool fd;
                grit_slot(t.cc, pg, k, fd);
                plan_turn(g_c, pg, k, fd, t.target, t.from, t.end);
            }
            t.state = 1;
            const double u = t.b > t.a ? std::min(1.0, (pos - t.a) / (t.b - t.a)) : 1.0;
            const int v = t.from + (int)std::lround((t.end - t.from) * u);
            if (v != t.last) { g_c.midi(0xB0, t.cc, (uint8_t)v); t.last = v; }
            if (u >= 1.0) t.state = 2;
        }
        g_c.tick();
        hits += (uint32_t)gbus_grit().out.nhits;
        g_e.render(grit_kit(), gbus_grit(), bl, br);
        for (int i = 0; i < kBlock; i++) {
            if (!std::isfinite(bl[i]) || !std::isfinite(br[i])) { nan++; bl[i] = br[i] = 0.0f; }
            over += std::fabs(bl[i]) > 1.0f || std::fabs(br[i]) > 1.0f;  // the writer's clamp would act
            L.push_back(bl[i]);
            R.push_back(br[i]);
        }
        if (started && !g_c.seq.running) after_stop++;
        if (blk > 10 * 60 * (long)kControlRate) break;  // safety
    }
    mark.push_back(L.size());
    mhits.push_back(hits);
    for (size_t i = 0; i + 1 < mark.size(); i++) {
        float pk;
        double rms, cl;
        stats(L, R, mark[i], mark[i + 1], pk, rms, cl);
        const double t0 = mark[i] / kSampleRate;
        std::printf("%2d:%04.1f %-90s %4u hits, peak %.3f rms %.3f click %5.1f\n", (int)(t0 / 60), std::fmod(t0, 60.0),
                    i < s.scene.size() ? s.scene[i].name : "tail", mhits[i + 1] - mhits[i], pk, rms, cl);
    }
    write_wav2(path, L, R);
    std::printf("%s: %.1f s, %.1f BPM at the end, NaN %d, over 1: %d, turns off target %d\n", path, L.size() / kSampleRate,
                g_c.tempo10() / 10.0, nan, over, missed);
    return nan || missed ? 1 : 0;
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "grit.wav";
    const char *dir = argc > 2 ? argv[2] : "objects/kit_grit";
    const int n = load_kit(dir);
    std::printf("kit: %d of %d pads from %s\n", n, kGPads, dir);
    if (n != kGPads) return 1;
    engine_init();
    if (argc > 3 && !std::strcmp(argv[3], "tour")) return run_tour(path);
    // every preset on pattern 1, four bars each, NEXT PRESET on the bar line
    std::vector<float> L, R;
    float bl[kBlock], br[kBlock];
    uint8_t fb9 = 0;
    g_c.midi(0xBF, 115, 127);  // Play
    g_c.midi(0xBF, 115, 0);
    int nan = 0;
    for (int p = 0; p <= kNumGPresets; p++) {
        const bool last = p == kNumGPresets;
        if (p > 0 && !last) { fb9 ^= 127; g_c.midi(0xB0, 19, fb9); }  // NEXT PRESET
        if (last) g_c.midi(0xBF, 116, 127);                        // Stop: the tail
        const size_t from = L.size();
        uint32_t hits = 0;
        const long tail = (long)(2.0f * kControlRate);
        for (long b = 0;; b++) {
            g_c.tick();
            hits += (uint32_t)gbus_grit().out.nhits;
            g_e.render(grit_kit(), gbus_grit(), bl, br);
            for (int i = 0; i < kBlock; i++) {
                if (!std::isfinite(bl[i]) || !std::isfinite(br[i])) { nan++; bl[i] = br[i] = 0.0f; }
                L.push_back(bl[i]);
                R.push_back(br[i]);
            }
            if (last ? b + 1 >= tail : position(g_c) >= 64.0 * (p + 1)) break;
        }
        float pk;
        double rms, cl;
        stats(L, R, from, L.size(), pk, rms, cl);
        std::printf("%5.1f s  %-10s %4u hits, peak %.3f rms %.3f click %5.1f\n", from / kSampleRate,
                    last ? "tail" : kGPresets[p].name, hits, pk, rms, cl);
    }
    write_wav2(path, L, R);
    std::printf("%s: %.1f s, NaN %d\n", path, L.size() / kSampleRate, nan);
    return nan ? 1 : 0;
}
