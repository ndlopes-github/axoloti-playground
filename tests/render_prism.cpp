// Host renderer for the prism patch: the same controller and engine as the
// board (lib/prism_ctl.h, lib/prism_engine.h; the code of
// objects/prism_voices.axo), dry (no delay, no reverb), no input. One
// stereo WAV:
//   make render_prism && ./tests/render_prism out.wav
// Every preset in turn, 6.5 s each: C minor 7 (48 51 55 58) at 0.2 s for
// 1.6 s, F minor 7 (53 56 60 63) at 2.0 s for 1.6 s, then a four-note line
// (60 63 67 70, 0.4 s each) from 3.8 s; the keys set the comb (TUNE + PLAY)
// and play the saws. Printed per preset: peak and rms.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <initializer_list>
#include <vector>

#include "../lib/prism_ctl.h"

using namespace freak;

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
    const char *path = argc > 1 ? argv[1] : "prism.wav";
    static PrismCtl c;
    static PrismEngine e;
    static float inr[kPInLen], outr[kPOutLen];
    c.init();
    e.init(inr, outr);
    struct Ev { float t; uint8_t s, n, v; };
    std::vector<Ev> phrase;
    const uint8_t c1[4] = {48, 51, 55, 58}, c2[4] = {53, 56, 60, 63}, line[4] = {60, 63, 67, 70};
    for (int i = 0; i < 4; i++) {
        phrase.push_back({0.2f, 0x90, c1[i], 96});
        phrase.push_back({1.8f, 0x80, c1[i], 0});
        phrase.push_back({2.0f, 0x90, c2[i], 92});
        phrase.push_back({3.6f, 0x80, c2[i], 0});
        phrase.push_back({3.8f + 0.4f * i, 0x90, line[i], 90});
        phrase.push_back({4.15f + 0.4f * i, 0x80, line[i], 0});
    }
    std::sort(phrase.begin(), phrase.end(), [](const Ev &a, const Ev &b) { return a.t < b.t || (a.t == b.t && a.s < b.s); });
    const long per = (long)(6.5f * kControlRate);
    std::vector<float> L, R;
    float z[kBlock] = {0}, bl[kBlock], br[kBlock];
    for (int p = 0; p < kNumPPresets; p++) {
        c.apply_preset(p);
        const size_t from = L.size();
        size_t next = 0;
        for (long b = 0; b < per; b++) {
            const float t = (float)b / kControlRate;
            while (next < phrase.size() && phrase[next].t <= t) {
                c.midi(phrase[next].s, phrase[next].n, phrase[next].v);
                next++;
            }
            c.tick();
            e.render(pbus(), z, z, bl, br);
            for (int i = 0; i < kBlock; i++) { L.push_back(bl[i]); R.push_back(br[i]); }
        }
        double s2 = 0;
        float pk = 0;
        for (size_t i = from; i < L.size(); i++) {
            s2 += 0.5 * (L[i] * L[i] + R[i] * R[i]);
            pk = std::max(pk, std::max(std::fabs(L[i]), std::fabs(R[i])));
        }
        std::printf("%-15s peak %.3f rms %.3f\n", kPPresets[p].name, pk, std::sqrt(s2 / (double)(L.size() - from)));
    }
    write_wav2(path, L, R);
    std::printf("%s: %.1f s\n", path, L.size() / kSampleRate);
    return 0;
}
