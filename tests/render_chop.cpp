// Host renderer of the loop sculptor: a performance played as the Launchkey
// sends it, through lib/chop_ctl.h and the board's engine.
//   make render_chop && ./tests/render_chop <samples dir> <out.wav>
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

int main(int argc, char **argv) {
    if (argc != 3) { std::printf("usage: render_chop <samples dir> <out.wav>\n"); return 1; }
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
    script(); std::stable_sort(g_m.begin(), g_m.end(), [](const Msg &a, const Msg &b) { return a.at < b.at; });
    c.midi(0xBF, 115, 127); c.midi(0xBF, 115, 0);
    std::vector<float> x; size_t k = 0; float o[kBlock]; std::vector<size_t> bar;
    while (e.ph < 352 * kCStep) {
        const double t = (double)e.ph / (double)kCStep;
        if (t >= 16.0 * bar.size()) bar.push_back(x.size());
        while (k < g_m.size() && g_m[k].at <= t) { c.midi(g_m[k].s, g_m[k].a, g_m[k].b); k++; }
        c.tick(); e.render(o); x.insert(x.end(), o, o + kBlock);
    }
    c.midi(0xBF, 116, 127); for (int i = 0; i < 1500; i++) { c.tick(); e.render(o); x.insert(x.end(), o, o + kBlock); }
    float pk = 0; for (float v : x) pk = std::max(pk, std::fabs(v));
    std::printf("%.1f s, peak %.2f\nbar: rms dB, click ratio\n", x.size() / 48000.0, pk);
    for (size_t i = 0; i < bar.size(); i++) { const size_t a = bar[i], z = i + 1 < bar.size() ? bar[i + 1] : x.size(); double s = 0; for (size_t j = a; j < z; j++) s += x[j] * x[j];
        std::printf("%2zu: %.1f %.1f%s", i, 10 * std::log10(s / (z - a) + 1e-12), click_ratio(x.data(), x.size(), a, z), i % 6 == 5 ? "\n" : "   "); }
    FILE *f = fopen(argv[2], "wb"); if (!f) return 1;
    const uint32_t n = (uint32_t)x.size() * 2; auto w4 = [&](uint32_t v) { fwrite(&v, 4, 1, f); }; auto w2 = [&](uint16_t v) { fwrite(&v, 2, 1, f); };
    fwrite("RIFF", 1, 4, f); w4(36 + n); fwrite("WAVEfmt ", 1, 8, f); w4(16); w2(1); w2(1); w4(48000); w4(96000); w2(2); w2(16); fwrite("data", 1, 4, f); w4(n);
    const float g = 0.891f / pk; for (float v : x) w2((uint16_t)(int16_t)std::lrint(v * g * 32767)); fclose(f);
    std::printf("\n%s\n", argv[2]);
}
