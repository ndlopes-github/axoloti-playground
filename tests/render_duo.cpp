// Host renderer for the duo patch as it plays: every preset in turn through
// the same controller and engine as the board (lib/duo_ctl.h,
// lib/duo_voice.h; the code of objects/duo_voice.axo), dry (the patch has no
// effects). One WAV (mono, written as two equal channels):
//   make render_duo && ./tests/render_duo out.wav
// The phrase per preset, as every demo: C minor 7 for 1.6 s, F minor 7 for
// 1.6 s, then G4 B flat4 C5 E flat5, 0.3 s each; 1.2 s of tail. A duophonic
// synth plays a chord's lowest and highest keys (VCO1 and VCO2). Printed per
// preset: peak, rms.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <vector>

#include "../lib/duo_ctl.h"

using namespace freak;

static void write_wav2(const char *path, const std::vector<float> &x) {
    FILE *f = std::fopen(path, "wb");
    if (!f) { std::perror(path); std::exit(1); }
    const uint32_t n = (uint32_t)x.size(), rate = (uint32_t)kSampleRate, bytes = n * 4;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32(rate); u32(rate * 4); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    for (uint32_t i = 0; i < n; i++) {
        const float c = x[i] > 1.0f ? 1.0f : x[i] < -1.0f ? -1.0f : x[i];
        const uint16_t s = (uint16_t)(int16_t)std::lrint(c * 32767.0f);
        u16(s); u16(s);
    }
    std::fclose(f);
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "duo.wav";
    struct Ev { float t; uint8_t s, n, v; };
    std::vector<Ev> phrase;
    const uint8_t c1[4] = {48, 51, 55, 58}, c2[4] = {53, 56, 60, 63}, line[4] = {67, 70, 72, 75};
    for (int i = 0; i < 4; i++) {
        phrase.push_back({0.0f, 0x90, c1[i], 96});
        phrase.push_back({1.6f, 0x80, c1[i], 0});
        phrase.push_back({1.6f, 0x90, c2[i], 92});
        phrase.push_back({3.2f, 0x80, c2[i], 0});
        phrase.push_back({3.2f + 0.3f * i, 0x90, line[i], 100});
        phrase.push_back({3.2f + 0.3f * i + 0.28f, 0x80, line[i], 0});
    }
    std::sort(phrase.begin(), phrase.end(), [](const Ev &a, const Ev &b) { return a.t < b.t || (a.t == b.t && a.s < b.s); });
    const long per = (long)(5.6f * kControlRate);
    static const float in[kBlock] = {0.0f};
    std::vector<float> X;
    for (int p = 0; p < kNumDPresets; p++) {
        static DuoCtl c;
        static DuoVoice v;
        c.init();
        c.apply_preset(p);
        v.init();
        const size_t from = X.size();
        size_t next = 0;
        for (long b = 0; b < per; b++) {
            const float t = (float)b / kControlRate;
            while (next < phrase.size() && phrase[next].t <= t) { c.midi(phrase[next].s, phrase[next].n, phrase[next].v); next++; }
            c.tick();
            float o[kBlock];
            v.render(duobus(), in, o);
            for (int i = 0; i < kBlock; i++) X.push_back(std::isfinite(o[i]) ? clampf(o[i], -1.0f, 1.0f) : 0.0f);
        }
        double s2 = 0;
        float pk = 0;
        for (size_t i = from; i < X.size(); i++) { s2 += (double)X[i] * X[i]; pk = std::fmax(pk, std::fabs(X[i])); }
        std::printf("preset %d %-15s peak %.3f rms %.3f\n", p + 1, kDPresets[p].name, pk, std::sqrt(s2 / (X.size() - from)));
    }
    write_wav2(path, X);
    std::printf("%s: %.1f s\n", path, X.size() / kSampleRate);
    return 0;
}
