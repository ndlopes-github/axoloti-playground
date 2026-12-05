// Host renderer for the howl patch as it plays: every preset in turn
// through the same controller and network as the board (lib/howl_ctl.h,
// lib/howl_net.h; the code of objects/howl_net.axo), dry (the patch's
// delay is not rendered: the demos are dry). One stereo WAV:
//   make render_howl && ./tests/render_howl out.wav
// Per preset, 8 s: the network on its own for 0.3 s (the droning presets
// already sing), then a gesture C3 G3 E flat4 held for 3 s, F3 C4 A flat4
// for 3 s, released, and the tail. The network sets three notes per
// gesture, so the usual demo chords become three-note ones. Each section
// fades in over 0.15 s and out over 0.6 s, so the presets do not cut into
// each other. Printed per preset: peak, rms.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <initializer_list>
#include <vector>

#include "../lib/howl_ctl.h"

using namespace freak;

static float g_mem[kHCh * kHLen];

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
    const char *path = argc > 1 ? argv[1] : "howl.wav";
    struct Ev { float t; uint8_t s, n, v; };
    std::vector<Ev> phrase;
    const uint8_t c1[3] = {48, 55, 63}, c2[3] = {53, 60, 68};
    for (int i = 0; i < 3; i++) {
        phrase.push_back({0.3f + 0.04f * i, 0x90, c1[i], 96});
        phrase.push_back({3.3f, 0x80, c1[i], 0});
        phrase.push_back({3.35f + 0.04f * i, 0x90, c2[i], 92});
        phrase.push_back({6.3f, 0x80, c2[i], 0});
    }
    std::sort(phrase.begin(), phrase.end(), [](const Ev &a, const Ev &b) { return a.t < b.t || (a.t == b.t && a.s < b.s); });
    const float sec = 8.0f;
    const long per = (long)(sec * kControlRate);
    std::vector<float> L, R;
    for (int p = 0; p < kNumHPresets; p++) {
        static HowlCtl c;
        static HowlNet n;
        c.init();
        c.apply_preset(p);
        n.init(g_mem);
        const size_t from = L.size();
        size_t next = 0;
        for (long b = 0; b < per; b++) {
            const float t = (float)b / kControlRate;
            while (next < phrase.size() && phrase[next].t <= t) { c.midi(phrase[next].s, phrase[next].n, phrase[next].v); next++; }
            c.tick();
            float bl[kBlock], br[kBlock];
            n.render(hbus().P, nullptr, bl, br);
            for (int i = 0; i < kBlock; i++) {
                const float ts = t + (float)i / kSampleRate;
                const float fin = std::min(1.0f, ts / 0.15f), fout = std::min(1.0f, (sec - ts) / 0.6f);
                const float g = std::max(0.0f, std::min(fin, fout));
                L.push_back(g * bl[i]);
                R.push_back(g * br[i]);
            }
        }
        double s2 = 0;
        float pk = 0;
        int nan = 0;
        for (size_t i = from; i < L.size(); i++) {
            if (!std::isfinite(L[i]) || !std::isfinite(R[i])) { nan++; L[i] = R[i] = 0; }
            s2 += 0.5 * (L[i] * L[i] + R[i] * R[i]);
            pk = std::fmax(pk, std::fmax(std::fabs(L[i]), std::fabs(R[i])));
        }
        std::printf("preset %d %-18s peak %.3f rms %.3f NaN %d\n", p + 1, kHPresets[p].name, pk, std::sqrt(s2 / (L.size() - from)), nan);
    }
    write_wav2(path, L, R);
    std::printf("%s: %.1f s\n", path, L.size() / kSampleRate);
    return 0;
}
