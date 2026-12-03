// Host renderer for the dexed patch: the eight favourite voices (top pads)
// through the same controller and voice code as the board
// (lib/dexed_ctl.h, lib/dexed_voices.h: Mark I, the power-on engine, the DC
// blocker, filter and gain), dry (no delay or reverb). One mono WAV with
// every preset in turn, a phrase each:
//   make render_dexed && ./tests/render_dexed out.wav
// The phrase: Fm9 for 1.5 s, Bb13 for 1.5 s, then E flat, F, G as a line
// over it, all released at 4.2 s; 1 s of tail. Printed per preset: peak, rms.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../lib/dexed_voices.h"

using namespace freak;

static void write_wav(const char *path, const std::vector<float> &x) {
    FILE *f = std::fopen(path, "wb");
    if (!f) { std::perror(path); std::exit(1); }
    const uint32_t n = (uint32_t)x.size(), rate = (uint32_t)kSampleRate, bytes = n * 2;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(1); u32(rate); u32(rate * 2); u16(2); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    for (float s : x) {
        const float c = s > 1.0f ? 1.0f : s < -1.0f ? -1.0f : s;
        u16((uint16_t)(int16_t)std::lrint(c * 32767.0f));
    }
    std::fclose(f);
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "dexed.wav";
    static DexedVoices dv;
    static DexedCtl c;
    dv.init();
    c.init();
    c.tick();
    struct Ev { float t; uint8_t s, n, v; };
    const Ev phrase[] = {
        {0.0f, 0x90, 53, 84}, {0.0f, 0x90, 56, 78}, {0.0f, 0x90, 60, 74}, {0.0f, 0x90, 63, 72}, {0.0f, 0x90, 67, 70},
        {1.5f, 0x80, 53, 0},  {1.5f, 0x80, 56, 0},  {1.5f, 0x80, 60, 0},  {1.5f, 0x80, 63, 0},  {1.5f, 0x80, 67, 0},
        {1.5f, 0x90, 46, 84}, {1.5f, 0x90, 56, 76}, {1.5f, 0x90, 62, 74}, {1.5f, 0x90, 67, 72}, {1.5f, 0x90, 72, 70},
        {3.0f, 0x90, 75, 90}, {3.4f, 0x80, 75, 0},  {3.4f, 0x90, 77, 86}, {3.8f, 0x80, 77, 0},  {3.8f, 0x90, 79, 94},
        {4.2f, 0x80, 79, 0},  {4.2f, 0x80, 46, 0},  {4.2f, 0x80, 56, 0},  {4.2f, 0x80, 62, 0},  {4.2f, 0x80, 67, 0},
        {4.2f, 0x80, 72, 0},
    };
    const int nphrase = sizeof(phrase) / sizeof(phrase[0]);
    const long per = (long)(5.2f * kControlRate);  // blocks per preset
    std::vector<float> all;
    for (int p = 0; p < kNumDexedPresets; p++) {
        c.apply_preset(p);
        const size_t from = all.size();
        int next = 0;
        for (long b = 0; b < per; b++) {
            const float t = (float)b / kControlRate;
            while (next < nphrase && phrase[next].t <= t) { c.midi(phrase[next].s, phrase[next].n, phrase[next].v); next++; }
            c.tick();
            float out[kBlock];
            dv.block(dxbus(), out);
            all.insert(all.end(), out, out + kBlock);
        }
        double s2 = 0;
        float pk = 0;
        int nan = 0;
        for (size_t i = from; i < all.size(); i++) {
            if (!std::isfinite(all[i])) { nan++; all[i] = 0; }
            s2 += all[i] * all[i];
            pk = std::fmax(pk, std::fabs(all[i]));
        }
        std::printf("preset %d %-10s peak %.3f rms %.3f NaN %d\n", p + 1, kDxPresetNames[p], pk, std::sqrt(s2 / (all.size() - from)), nan);
    }
    write_wav(path, all);
    std::printf("%s: %.1f s\n", path, all.size() / kSampleRate);
    return 0;
}
