// Host renderer for the westcoast patch: every preset in turn through the
// same controller, voices and mixer code as the board (lib/west_ctl.h,
// lib/west_voice.h; voices at 96 kHz, one half-band decimator), dry (no
// delay or reverb). One mono WAV:
//   make render_west && ./tests/render_west out.wav
// The phrase per preset: C3 E flat3 G3 B flat3 C4, 0.35 s apart (each held
// 0.3 s), then C3 and G3 held for 1.2 s; 1.2 s of tail. Printed per preset:
// peak, rms.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "../lib/west_ctl.h"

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
    const char *path = argc > 1 ? argv[1] : "westcoast.wav";
    wtab().init();
    struct Ev { float t; uint8_t s, n, v; };
    std::vector<Ev> phrase;
    const uint8_t line[5] = {48, 51, 55, 58, 60};
    for (int i = 0; i < 5; i++) {
        phrase.push_back({0.35f * i, 0x90, line[i], 100});
        phrase.push_back({0.35f * i + 0.3f, 0x80, line[i], 0});
    }
    phrase.push_back({1.9f, 0x90, 48, 96});
    phrase.push_back({1.9f, 0x90, 55, 90});
    phrase.push_back({3.1f, 0x80, 48, 0});
    phrase.push_back({3.1f, 0x80, 55, 0});
    const long per = (long)(4.3f * kControlRate);
    std::vector<float> all;
    for (int p = 0; p < kNumWPresets; p++) {
        static WestCtl c;
        c.init();
        c.apply_preset(p);
        WestVoice v[kWVoices];
        for (int i = 0; i < kWVoices; i++) v[i].init((uint32_t)i + 1);
        WestMix mix;
        mix.init();
        const size_t from = all.size();
        size_t next = 0;
        for (long b = 0; b < per; b++) {
            const float t = (float)b / kControlRate;
            while (next < phrase.size() && phrase[next].t <= t) { c.midi(phrase[next].s, phrase[next].n, phrase[next].v); next++; }
            c.tick();
            WestBus &B = wbus();
            float o96[2 * kBlock] = {0}, o[kBlock];
            for (int i = 0; i < kWVoices; i++) {
                v[i].note = B.note[i];
                v[i].gate = B.gate[i];
                if (B.trig[i] != v[i].trig_seen) v[i].vel = B.vel[i];
                v[i].trig = B.trig[i];
                v[i].render(B.P, 0, o96);
            }
            mix.process(o96, o);
            all.insert(all.end(), o, o + kBlock);
        }
        double s2 = 0;
        float pk = 0;
        int nan = 0;
        for (size_t i = from; i < all.size(); i++) {
            if (!std::isfinite(all[i])) { nan++; all[i] = 0; }
            s2 += all[i] * all[i];
            pk = std::fmax(pk, std::fabs(all[i]));
        }
        std::printf("preset %d %-16s peak %.3f rms %.3f NaN %d\n", p + 1, kWPresets[p].name, pk, std::sqrt(s2 / (all.size() - from)), nan);
    }
    write_wav(path, all);
    std::printf("%s: %.1f s\n", path, all.size() / kSampleRate);
    return 0;
}
