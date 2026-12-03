// Host renderer for the quartet patch as it plays: every preset in turn
// through the same controller, voices, modulators and Ensemble as the board
// (lib/quartet_ctl.h, lib/quartet_voice.h; the code of
// objects/quartet_voices.axo), the audio input silent, no delay or reverb
// (quartet has none). One stereo WAV:
//   make render_quartet_presets && ./tests/render_quartet_presets out.wav
// The phrase per preset: C minor 7 for 1.6 s, F minor 7 for 1.6 s, then
// G4 B flat4 C5 E flat5, 0.3 s each; 1.2 s of tail. Printed per preset:
// peak, rms.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <initializer_list>
#include <vector>

#include "../lib/quartet_ctl.h"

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
    const char *path = argc > 1 ? argv[1] : "quartet.wav";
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
    std::vector<float> L, R;
    for (int p = 0; p < kNumQPresets; p++) {
        static QuartetCtl c;
        static QuartetMod qm;
        static QuartetVoice qv[kQVoices];
        static QEnsemble ens;
        c.init();
        c.apply_preset(p);
        qm.init();
        for (int i = 0; i < kQVoices; i++) qv[i].init((uint32_t)i + 1);
        ens.init();
        uint32_t restart_seen = qbus().restart;
        const size_t from = L.size();
        size_t next = 0;
        for (long b = 0; b < per; b++) {
            const float t = (float)b / kControlRate;
            while (next < phrase.size() && phrase[next].t <= t) { c.midi(phrase[next].s, phrase[next].n, phrase[next].v); next++; }
            c.tick();
            QuartetBus &B = qbus();
            if (B.restart != restart_seen) { restart_seen = B.restart; qm.restart(); }
            qm.block(B.P);
            float buf[kBlock] = {0}, ext[kBlock] = {0}, bl[kBlock], br[kBlock];
            for (int i = 0; i < kQVoices; i++) {
                qv[i].note = B.note[i];
                qv[i].gate = B.gate[i];
                qv[i].trig = B.trig[i];
                qv[i].detune = B.detune[i];
                qv[i].render(B.P, qm, ext, buf);
            }
            ens.process(B.ensemble, buf, bl, br);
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
        std::printf("preset %d %-16s peak %.3f rms %.3f NaN %d\n", p + 1, kQPresets[p].name, pk, std::sqrt(s2 / (L.size() - from)), nan);
    }
    write_wav2(path, L, R);
    std::printf("%s: %.1f s\n", path, L.size() / kSampleRate);
    return 0;
}
