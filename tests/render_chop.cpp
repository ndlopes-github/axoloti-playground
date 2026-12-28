// Host renderer of the loop sculptor: a performance played as the Launchkey
// sends it, through lib/chop_ctl.h and the board's engine.
//   make render_chop && ./tests/render_chop <samples dir> <out.wav>
//   ./tests/render_chop <samples dir> <out.wav> <kits dir>: a tour instead, the
//   16 patterns, four bars each, pattern n on kit n (<kits dir>/02 .. 16); <kits
//   dir> "-": two bars each, all on the samples dir
//   ./tests/render_chop starter objects/kit_grit <out dir>: a starter kit, 16
//   hits of grit's CC0 kit and six one-bar loops programmed with them (make
//   chop_starter); the published demos are played on it
// The directory holds L1_*.wav .. L6_*.wav (one-bar loops) and P01_*.wav ..
// P16_*.wav (hits). Private samples: keep them and the render out of the repo.
#include <dirent.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "../lib/chop_ctl.h"
#include "../lib/wav.h"
#include "click_metric.h"
using namespace freak;

static std::vector<std::vector<int16_t>> g_pcm;
struct Mem { const std::vector<uint8_t> &b; uint32_t read(uint32_t o, uint8_t *p, uint32_t n) { if (o >= b.size()) return 0; n = std::min<uint32_t>(n, (uint32_t)b.size() - o); memcpy(p, &b[o], n); return n; } };
static bool load(const std::string &path, GrainSource &s) {
    FILE *f = fopen(path.c_str(), "rb"); if (!f) return false;
    std::vector<uint8_t> b; int ch; while ((ch = fgetc(f)) != EOF) b.push_back((uint8_t)ch); fclose(f);
    Mem m = {b}; WavFormat w;
    if (!wav_parse(m, (uint32_t)b.size(), w)) return false;
    g_pcm.emplace_back(w.frames); wav_convert(w, &b[w.data_offset], w.frames, g_pcm.back().data());
    s.data = g_pcm.back().data(); s.len = (int32_t)w.frames; s.ratio = (float)w.rate / kSampleRate;
    return true;
}
struct Msg { double at; uint8_t s, a, b; };
static std::vector<Msg> g_m;
static void put(double t, int s, int a, int b) { g_m.push_back({t, (uint8_t)s, (uint8_t)a, (uint8_t)b}); }
static void key(double t, double len, int n, int v = 115) { put(t, 0x90, n, v); put(t + len, 0x80, n, 0); }
static void pad(double t, int p, int v = 110) { const int n = p <= 4 ? 35 + p : p <= 8 ? 39 + p : p <= 12 ? 31 + p : 35 + p; put(t, 0x99, n, v); put(t + 0.5, 0x99, n, 0); }
static void wheel(double t, double v) { const int x = std::max(0, std::min(16383, (int)std::lrint(8192 + v * 8191))); put(t, 0xE0, x & 127, x >> 7); }
static int slice(int s) { static const int w[7] = {0, 2, 4, 5, 7, 9, 11}; return 48 + 12 * (s / 7) + w[s % 7]; }

// Positions in 16ths since Play. The hand is a little early (-0.1), as a player's.
static void script() {
    const double h = -0.1;
    // bars 0-1 the loop alone; 2-3 slices
    for (int b : {2, 3}) { const double t = 16 * b + h; key(t + 6, 1.8, slice(4)); key(t + 10, 1.8, slice(10)); if (b == 3) { key(t + 12, 0.9, slice(4)); key(t + 13, 0.9, slice(7)); key(t + 14, 1.9, slice(12)); } }
    // 4-5 repeats, held by the left hand, over the running loop
    key(16 * 4 + 12 + h, 3.8, 40); key(16 * 5 + 6 + h, 1.8, 38); key(16 * 5 + 12 + h, 1.8, 40); key(16 * 5 + 14 + h, 1.8, 41);
    // 6-7 backwards: a black key, then REVERSE
    key(16 * 6 + 6 + h, 1.8, 54); key(16 * 6 + 14 + h, 1.8, 54); key(16 * 7 + 8 + h, 3.8, 43); key(16 * 7 + 14 + h, 1.8, 68);
    // 8-9 a span of two keys goes round, then narrower, with a repeat on top
    { const double t = 16 * 8 + h; key(t, 7.8, slice(0)); key(t + 0.05, 7.8, slice(2)); key(t + 8, 7.8, slice(4)); key(t + 8.05, 3.8, slice(5)); key(t + 14, 1.8, 40);
      key(t + 16, 7.8, slice(10)); key(t + 16.05, 7.8, slice(12)); key(t + 24, 7.8, slice(12)); key(t + 24, 3.8, 40); key(t + 28, 3.8, 41); key(t + 28, 3.8, 44); }
    // 10 BACK, 11 HALF and the brake
    key(160 + 4 + h, 11.8, 42); key(176 + h, 7.8, 45); for (int i = 0; i <= 24; i++) wheel(176 + 9 + i * 0.25, -i / 24.0); wheel(191.9, 0);
    // 12-13 the four loops, one a half bar, hits on the pads
    for (int i = 0; i < 4; i++) key(192 + 8 * i + h, 0.5, 76 + (i == 0 ? 1 : i == 1 ? 3 : i == 2 ? 5 : 0));
    pad(192, 1); pad(196, 2); pad(202, 1); pad(204, 2); pad(208, 9); pad(212, 2); pad(218, 1); pad(220, 2); pad(222, 8);
    // 14-15 Record: a pattern of gestures and hits; 16-19 it plays by itself, hands on top in 18-19
    put(223.9, 0xBF, 117, 127); put(223.9, 0xBF, 117, 0);
    { const double t = 224; pad(t, 1); pad(t, 4, 90); pad(t + 4 + h, 2); pad(t + 10 + h, 1); pad(t + 12 + h, 2); pad(t + 16 + h, 9); pad(t + 20 + h, 2); pad(t + 28 + h, 2);
      key(t + 6 + h, 1.8, slice(4)); key(t + 8 + h, 1.8, slice(0)); key(t + 14 + h, 1.8, 40);
      key(t + 18 + h, 1.8, slice(2)); key(t + 22 + h, 1.8, 55); key(t + 26 + h, 1.8, slice(10)); key(t + 28 + h, 1.8, slice(12)); key(t + 30 + h, 0.9, 40); key(t + 30 + h, 1.8, slice(4)); }
    put(255.6, 0xBF, 117, 127); put(255.6, 0xBF, 117, 0);
    key(288 + 8 + h, 0.5, 78); key(288 + 16 + h, 0.5, 76); key(304 + 6 + h, 1.8, 41);
    // the end: a snare repeated faster and faster, falling, then the loop once more and a stop
    { const double t = 320 + h; key(t, 15.8, slice(12)); key(t, 4, 38); key(t + 4, 4, 40); key(t + 8, 8, 41); key(t + 10, 5.8, 44); }
    pad(336, 9, 120); pad(336, 4, 110); key(348 + h, 3.9, 47);
}

static void read_kit(const std::string &dir, ChopBank &B) {
    std::vector<std::string> names; DIR *d = opendir(dir.c_str()); if (!d) { std::printf("no %s\n", dir.c_str()); exit(1); }
    while (dirent *x = readdir(d)) names.push_back(x->d_name);
    closedir(d); int k;
    for (auto &n : names) { GrainSource s;
        if (sscanf(n.c_str(), "L%d_", &k) == 1 && k >= 1 && k <= kCLoops && load(dir + "/" + n, s)) chop_publish(B.loop[k - 1], B.loop_ok[k - 1], s);
        else if (sscanf(n.c_str(), "P%d_", &k) == 1 && k >= 1 && k <= kCPads && load(dir + "/" + n, s)) chop_publish(B.pad[k - 1], B.pad_ok[k - 1], s); }
}
static std::string g_dir[2];
static void loader() {
    ChopKit &k = chop_kit(); if (k.bench || k.state != CKIT_ASK) return;
    char nn[8]; std::snprintf(nn, sizeof nn, "/%02d", k.want + 1);
    read_kit(k.want ? g_dir[1] + nn : g_dir[0], chop_spare()); k.loaded = k.want; k.state = CKIT_READY;
}
static void choose(double t, int n, bool kit) {  // pattern n, with kit n
    const int p = n < 4 ? 36 + n : n < 8 ? 40 + n : n < 12 ? 32 + n : 36 + n;
    put(t, 0xBF, 104, 127); if (kit) { put(t, 0xBF, 105, 127); put(t, 0x99, p, 100); put(t, 0x99, p, 0); put(t, 0xBF, 105, 0); } put(t, 0x99, p, 100); put(t, 0x99, p, 0); put(t, 0xBF, 104, 0);
}

static void write_wav(const std::string &path, const std::vector<float> &x, float g) {
    FILE *f = fopen(path.c_str(), "wb"); if (!f) { std::printf("cannot write %s\n", path.c_str()); exit(1); }
    const uint32_t n = (uint32_t)x.size() * 2; auto w4 = [&](uint32_t v) { fwrite(&v, 4, 1, f); }; auto w2 = [&](uint16_t v) { fwrite(&v, 2, 1, f); };
    fwrite("RIFF", 1, 4, f); w4(36 + n); fwrite("WAVEfmt ", 1, 8, f); w4(16); w2(1); w2(1); w4(48000); w4(96000); w2(2); w2(16); fwrite("data", 1, 4, f); w4(n);
    for (float v : x) w2((uint16_t)(int16_t)std::lrint(v * g * 32767)); fclose(f);
}
// The starter kit. A loop is rows of 16 steps, X hard, x medium, o soft; the
// tails run round into the bar's start, so it loops without a seam.
static int starter(const std::string &in, const std::string &out) {
    static const char *const kSrc[16] = {"01_kick", "02_snare", "10_snr2", "06_ohat", "09_boom", "04_clap", "05_chat", "03_ghost", "09_boom", "01_kick", "07_rim", "11_crash", "12_bell", "14_bongo", "15_tom", "16_ride"};
    static const char *const kName[16] = {"kick", "snare", "snr2", "ohat", "boom", "clap", "chat", "ghst", "boom", "kick", "rim", "crsh", "bell", "bong", "tom", "ride"};
    struct Row { const char *file, *s; };
    struct Loop { const char *name; double bpm; Row r[5]; };
    static const Loop kL[6] = {
        {"break", 165, {{"01_kick", "X..x......X..x.."}, {"02_snare", "....X.......X..."}, {"03_ghost", ".......o.x.....o"}, {"16_ride", "x.o.x.o.x.o.x.o."}, {"05_chat", "..o...o...o...o."}}},
        {"funk", 104, {{"01_kick", "X.x....x..X..x.."}, {"02_snare", "....X.......X..."}, {"03_ghost", ".o.....o.o.o...o"}, {"05_chat", "XoxoXoxoXoxoXo.o"}, {"06_ohat", "..............x."}}},
        {"step", 172, {{"01_kick", "X.........X....."}, {"10_snr2", "....X.......X..."}, {"08_shake", "x.o.x.o.x.o.x.o."}, {"07_rim", ".......o......o."}, {0, 0}}},
        {"ride", 160, {{"01_kick", "X..X......X....."}, {"02_snare", "....X..x.o..X.x."}, {"16_ride", "X.x.X.x.X.x.X.x."}, {"14_bongo", "..o..o....o..o.."}, {0, 0}}},
        {"broken", 126, {{"01_kick", "X..X..x...X..x.."}, {"04_clap", "....X.......X..."}, {"13_chat7", "x.xx.x.xx.xx.x.x"}, {"07_rim", ".o....o..o....o."}, {"15_tom", "..............x."}}},
        {"dusty", 90, {{"09_boom", "X......x..X....."}, {"02_snare", "....X.......X..."}, {"05_chat", "x.x.x.x.x.x.x.xo"}, {"03_ghost", ".........o.....o"}, {0, 0}}}};
    for (int p = 0; p < 16; p++) { GrainSource s; if (!load(in + "/" + kSrc[p] + ".wav", s)) return 1;
        std::vector<float> x(s.len); for (int i = 0; i < s.len; i++) x[i] = s.data[i] / 32768.0f;
        char nn[24]; std::snprintf(nn, sizeof nn, "/P%02d_%s.wav", p + 1, kName[p]); write_wav(out + nn, x, 1.0f); }
    for (int l = 0; l < 6; l++) { const size_t n = (size_t)std::lrint(240.0 / kL[l].bpm * 48000); std::vector<float> x(n, 0.0f);
        for (const Row &r : kL[l].r) { if (!r.file) continue; GrainSource s; if (!load(in + "/" + r.file + ".wav", s)) return 1;
            for (int k = 0; k < 16; k++) { const float g = r.s[k] == 'X' ? 1.0f : r.s[k] == 'x' ? 0.6f : r.s[k] == 'o' ? 0.3f : 0.0f; if (g == 0) continue;
                const size_t at = n * (size_t)k / 16; for (size_t i = 0; i < (size_t)s.len && i < n; i++) x[(at + i) % n] += g * s.data[i] / 32768.0f; } }
        float pk = 0; for (float v : x) pk = std::max(pk, std::fabs(v));
        char nn[24]; std::snprintf(nn, sizeof nn, "/L%d_%s.wav", l + 1, kL[l].name); write_wav(out + nn, x, 0.95f / pk); }
    std::printf("starter kit in %s\n", out.c_str());
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 4 && !strcmp(argv[1], "starter")) return starter(argv[2], argv[3]);
    const bool tour = argc == 4;
    if (argc != 3 && !tour) { std::printf("usage: render_chop <samples dir> <out.wav>\n"); return 1; }
    std::vector<std::string> names; DIR *d = opendir(argv[1]); if (!d) { std::printf("no directory %s\n", argv[1]); return 1; }
    while (dirent *x = readdir(d)) names.push_back(x->d_name);
    closedir(d); std::sort(names.begin(), names.end());
    ChopBank &B = chop_bank(); int nl = 0, np = 0; g_pcm.reserve(names.size()); size_t bytes = 0;
    for (auto &n : names) { GrainSource s; int k;
        if (sscanf(n.c_str(), "L%d_", &k) == 1 && k >= 1 && k <= kCLoops && load(std::string(argv[1]) + "/" + n, s)) { chop_publish(B.loop[k - 1], B.loop_ok[k - 1], s); nl++; bytes += 2 * (size_t)s.len; }
        else if (sscanf(n.c_str(), "P%d_", &k) == 1 && k >= 1 && k <= kCPads && load(std::string(argv[1]) + "/" + n, s)) { chop_publish(B.pad[k - 1], B.pad_ok[k - 1], s); np++; bytes += 2 * (size_t)s.len; } }
    std::printf("%d loops, %d hits, %.2f MB\n", nl, np, bytes / 1e6);
    if (!nl) return 1;
    static ChopEngine e; static ChopCtl c; static float mem[ChopEngine::kDelayLen]; e.init(mem); c.init(&e);
    const bool kits = tour && strcmp(argv[3], "-"); const int each = kits ? 64 : 32;
    if (tour) { g_dir[0] = argv[1]; g_dir[1] = argv[3]; g_pcm.reserve(400); for (int n = 0; n < 16; n++) choose(n ? each * n - 8 : -1, n, kits); if (!kits) chop_kit().bench = true; }
    else { chop_kit().bench = true; script(); }
    std::stable_sort(g_m.begin(), g_m.end(), [](const Msg &a, const Msg &b) { return a.at < b.at; });
    size_t k = 0;
    if (tour) { while (g_m[k].at < 0) { c.midi(g_m[k].s, g_m[k].a, g_m[k].b); k++; } float w[kBlock]; for (int i = 0; i < 40; i++) { loader(); c.tick(); e.render(w); } }
    c.midi(0xBF, 115, 127); c.midi(0xBF, 115, 0);
    std::vector<float> x; float o[kBlock]; std::vector<size_t> bar;
    while (e.ph < (uint64_t)(tour ? 16 * each : 352) * kCStep) {
        const double t = (double)e.ph / (double)kCStep;
        if (t >= 16.0 * bar.size()) bar.push_back(x.size());
        while (k < g_m.size() && g_m[k].at <= t) { c.midi(g_m[k].s, g_m[k].a, g_m[k].b); k++; }
        loader(); c.tick(); e.render(o); x.insert(x.end(), o, o + kBlock);
    }
    c.midi(0xBF, 116, 127); for (int i = 0; i < 1500; i++) { c.tick(); e.render(o); x.insert(x.end(), o, o + kBlock); }
    float pk = 0; for (float v : x) pk = std::max(pk, std::fabs(v));
    std::printf("%.1f s, peak %.2f\nbar: rms dB, click ratio\n", x.size() / 48000.0, pk);
    for (size_t i = 0; i < bar.size(); i++) { const size_t a = bar[i], z = i + 1 < bar.size() ? bar[i + 1] : x.size(); double s = 0; for (size_t j = a; j < z; j++) s += x[j] * x[j];
        std::printf("%2zu: %.1f %.1f%s", i, 10 * std::log10(s / (z - a) + 1e-12), click_ratio(x.data(), x.size(), a, z), i % 6 == 5 ? "\n" : "   "); }
    if (tour) for (int n = 0; n < 16; n++) std::printf("%s%.2f %s", n ? ", " : "\n", bar[n * each / 16] / 48000.0, kChopPats[n].name);
    write_wav(argv[2], x, 0.891f / pk);
    std::printf("\n%s\n", argv[2]);
}
