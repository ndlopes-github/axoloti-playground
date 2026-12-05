// Host renderer for the pads patch: every preset in turn through the same
// controller, table builder and voices as the board (lib/pads_ctl.h,
// lib/pads_build.h, lib/pads_voice.h; the code of objects/pads_voices.axo),
// dry (no delay or reverb). The tables are built in full before each preset
// plays (on the board they arrive within seconds, middle octaves first).
// One stereo WAV:
//   make render_pads && ./tests/render_pads out.wav
// The phrase per preset, as the other demos but slower (pads): C minor 7
// for 2 s, F minor 7 for 2 s, then G4 B flat4 C5 E flat5, 0.4 s each; 2 s
// of tail. Printed per preset: peak, rms.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <vector>

#include "../lib/pads_ctl.h"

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
    const char *path = argc > 1 ? argv[1] : "pads.wav";
    static std::vector<float> sintab(kPadN / 4 + 1);
    static std::vector<Cpx> work(kPadM);
    static std::vector<int16_t> mem((size_t)2 * kPadOct * kPadN);
    pad_sin_table(sintab.data(), kPadN);
    PadTables &T = padtab();
    pad_tables_init(T);
    T.work = work.data();
    T.sintab = sintab.data();
    for (int b = 0; b < 2; b++)
        for (int o = 0; o < kPadOct; o++) T.tab[b][o] = mem.data() + ((size_t)b * kPadOct + o) * kPadN;

    struct Ev { float t; uint8_t s, n, v; };
    std::vector<Ev> phrase;
    const uint8_t c1[4] = {48, 51, 55, 58}, c2[4] = {53, 56, 60, 63}, line[4] = {67, 70, 72, 75};
    for (int i = 0; i < 4; i++) {
        phrase.push_back({0.0f, 0x90, c1[i], 96});
        phrase.push_back({2.0f, 0x80, c1[i], 0});
        phrase.push_back({2.0f, 0x90, c2[i], 92});
        phrase.push_back({4.0f, 0x80, c2[i], 0});
        phrase.push_back({4.0f + 0.4f * i, 0x90, line[i], 100});
        phrase.push_back({4.0f + 0.4f * i + 0.38f, 0x80, line[i], 0});
    }
    std::sort(phrase.begin(), phrase.end(), [](const Ev &a, const Ev &b) { return a.t < b.t || (a.t == b.t && a.s < b.s); });
    const long per = (long)(7.6f * kControlRate);
    std::vector<float> L, R;
    for (int p = 0; p < kNumPdPresets; p++) {
        static PadsCtl c;
        static PadVoice v[kPadVoices];
        static PadMix mix;
        c.init();
        c.apply_preset(p);
        c.tick();
        PadSpec sp;
        c.make_spec(sp);
        for (int o = 0; o < kPadOct; o++) {
            const int b = pad_back(T, o);
            pad_build_table(sp, o, T.work, T.sintab, T.tab[b][o], PadNoStop());
            pad_publish(T, o, b);
        }
        for (int i = 0; i < kPadVoices; i++) v[i].init((uint32_t)i + 1);
        mix.init();
        const size_t from = L.size();
        size_t next = 0;
        for (long blk = 0; blk < per; blk++) {
            const float t = (float)blk / kControlRate;
            while (next < phrase.size() && phrase[next].t <= t) { c.midi(phrase[next].s, phrase[next].n, phrase[next].v); next++; }
            c.tick();
            const PadBus &B = pbus();
            float bl[kBlock] = {0}, br[kBlock] = {0};
            int fades = 0;  // as objects/pads_voices.axo
            for (int i = 0; i < kPadVoices; i++) fades += v[i].xf > 0;
            for (int i = 0; i < kPadVoices; i++) {
                v[i].note = B.note[i]; v[i].gate = B.gate[i]; v[i].trig = B.trig[i]; v[i].vel = B.vel[i];
                v[i].render(B.P, T, bl, br, &fades);
            }
            mix.process(B.hpf_hz, bl, br);
            for (int i = 0; i < kBlock; i++) { L.push_back(clampf(bl[i], -1.0f, 1.0f)); R.push_back(clampf(br[i], -1.0f, 1.0f)); }
        }
        double s2 = 0;
        float pk = 0;
        int nan = 0;
        for (size_t i = from; i < L.size(); i++) {
            if (!std::isfinite(L[i]) || !std::isfinite(R[i])) { nan++; L[i] = R[i] = 0; }
            s2 += 0.5 * (L[i] * L[i] + R[i] * R[i]);
            pk = std::fmax(pk, std::fmax(std::fabs(L[i]), std::fabs(R[i])));
        }
        std::printf("preset %d %-11s peak %.3f rms %.3f NaN %d\n", p + 1, kPdPresets[p].name, pk, std::sqrt(s2 / (L.size() - from)), nan);
    }
    write_wav2(path, L, R);
    std::printf("%s: %.1f s\n", path, L.size() / kSampleRate);
    return 0;
}
