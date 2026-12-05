// Host renderer for the colony groovebox as it plays: the same controller,
// sequencer and engine as the board (lib/colony_ctl.h, lib/colony_seq.h,
// lib/colony_voice.h; the code of objects/colony_voices.axo). Dry, as the
// other demos (no delay or reverb). One stereo WAV:
//   make render_colony && ./tests/render_colony out.wav
// Every preset in turn from its top pad, 9 s each (four or five bars: the
// automaton steps once or twice), one continuous performance. In preset 4
// a key gesture (C2 Eb2 G2 Bb2) sets the bass notes at 3 s. 2 s of tail.
// Printed per preset: the hits, the generations, peak and rms.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <initializer_list>
#include <vector>

#include "../lib/colony_ctl.h"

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
    const char *path = argc > 1 ? argv[1] : "colony.wav";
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
