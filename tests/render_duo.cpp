// Host renderer for the duo patch as it plays: every preset in turn through
// the same controller and engine as the board (lib/duo_ctl.h,
// lib/duo_voice.h; the code of objects/duo_voice.axo, the volume included:
// the power-on 100), dry (the patch has no effects). One WAV (mono, written
// as two equal channels):
//   make render_duo && ./tests/render_duo out.wav
// The phrase per preset, as every demo: C minor 7 for 1.6 s, F minor 7 for
// 1.6 s, then G4 B flat4 C5 E flat5, 0.3 s each; 1.2 s of tail. A duophonic
// synth plays a chord's lowest and highest keys (VCO1 and VCO2). Printed per
// preset: peak, rms.
//   ./tests/render_duo out.wav tour
// "tour": instead, one continuous take of the controls moving (52 s, five
// scenes, listed in tour()), every move a MIDI message the Launchkey sends
// (knob and fader turns as a stream of values, buttons, pads) into the
// controller. Printed per scene: peak, rms; and whether the clamp to +-1
// engaged.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <vector>

#include "../lib/duo_ctl.h"

using namespace freak;

// ---- the tour's score: MIDI messages in time, as the Launchkey sends them.
struct TEv { double t; uint8_t s, d1, d2; };
struct Score {
    std::vector<TEv> ev;
    int knob[8], fader[9], btn[9];  // where the hand left each control (-1: not touched yet); button toggles
    Score() {
        for (int i = 0; i < 8; i++) knob[i] = -1;
        for (int i = 0; i < 9; i++) fader[i] = -1, btn[i] = 0;
    }
    void msg(double t, uint8_t s, int d1, int d2) { ev.push_back({t, s, (uint8_t)d1, (uint8_t)d2}); }
    void note(double t, int n, double dur, int v = 100) { msg(t, 0x90, n, v); msg(t + dur, 0x80, n, 0); }
    // fader button b (1..9), CC 10 + b: the factory toggle sends 127, then 0; each message acts
    void button(double t, int b) { btn[b - 1] ^= 1; msg(t, 0xB0, 10 + b, btn[b - 1] ? 127 : 0); }
    void pad(double t, int n) { msg(t, 0x99, n, 100); msg(t + 0.12, 0x99, n, 0); }  // Drum mode, ch 10
    // A hand turning a control from where it was left (or from `from` when
    // not touched yet) to `to` over [t0, t1]: one message per value, at most
    // one every 12 ms. The controller's pickup does the rest, as on the board.
    void turn(int &pos, int cc, double t0, double t1, int from, int to) {
        const int a = pos >= 0 ? pos : from;
        const int steps = std::max(1, std::min(std::abs(to - a), (int)((t1 - t0) / 0.012)));
        int last = -1;
        for (int k = 0; k <= steps; k++) {
            const int v = (int)std::lround(a + (double)(to - a) * k / steps);
            if (v != last) msg(t0 + (t1 - t0) * k / steps, 0xB0, cc, v);
            last = v;
        }
        pos = to;
    }
    void knob_to(double t0, double t1, int cc, int from, int to) { turn(knob[(cc - 1) % 10], cc, t0, t1, from, to); }  // CC 21-28, 41-48, 51-58, 81-88
    void fader_to(double t0, double t1, int f, int from, int to) { turn(fader[f - 1], 70 + f, t0, t1, from, to); }     // fader f (1..9): CC 70 + f
    void sort() {  // in time; at one time a key's release before a strike
        auto rank = [](const TEv &e) { return ((e.s & 0xF0) == 0x80 || ((e.s & 0xF0) == 0x90 && e.d2 == 0)) ? 0 : 1; };
        std::stable_sort(ev.begin(), ev.end(), [&](const TEv &a, const TEv &b) { return a.t < b.t || (a.t == b.t && rank(a) < rank(b)); });
    }
};
struct Scene { double t; const char *name; };

static void write_wav2(const char *path, const std::vector<float> &x);

// The tour (52 s), in C minor. A key released while another is held moves
// VCO 2 at once (the highest key), so a moving upper part overlaps its
// notes by 30 ms, as fingers do.
static int tour(const char *path) {
    Score S;
    std::vector<Scene> scenes;
    const double q = 0.6;  // a beat at 100 BPM
    // 1. Two voices (preset 1, the power-on sound): a held low part on VCO 1
    // under a line on VCO 2; then PORTAMENTO on (button 8) with its fader up,
    // and the low part moves: it glides.
    double T = 0.0;
    scenes.push_back({T, "two voices, then PORTAMENTO: two voices"});
    {
        struct N { double b, d; int n; };
        static const N low[] = {{0, 4, 48}, {4, 4, 44}, {8, 2, 41}, {10, 1, 44}, {11, 1, 48}, {12, 2, 43}, {14, 1, 50}, {15, 1, 43}};
        static const int top[16] = {67, 70, 72, 75, 72, 70, 68, 67, 65, 68, 72, 77, 74, 72, 71, 67};
        for (const N &x : low) S.note(T + q * x.b, x.n, q * x.d + 0.03);
        for (int i = 0; i < 16; i++) S.note(T + q * i + 0.01, top[i], q + (i < 15 ? 0.03 : 0.0));
        S.button(T + q * 7.5, 8);                    // PORTAMENTO on
        S.fader_to(T + q * 7.5, T + q * 8.2, 8, 0, 60);  // its time
    }
    // 2. SYNC: sync sweep (preset 2): one key plays both VCOs, a riff in
    // eighths at 120 BPM; VCO 2 COARSE (VCO 2 page) up, down, up, then its
    // ADSR sweep (S/H < > ADSR) deeper; the VCO 1 fader brings its saw in.
    T = 11.0;
    S.pad(T - 0.4, 41);
    scenes.push_back({T, "SYNC: VCO 2 COARSE, its ADSR sweep, VCO 1: sync sweep"});
    {
        static const int riff[8] = {48, 48, 51, 48, 53, 48, 55, 46};
        for (int b = 0; b < 4; b++)
            for (int i = 0; i < 8; i++) S.note(T + 0.25 * (8 * b + i), riff[i], 0.2);
        S.knob_to(T + 0.5, T + 3.5, 51, 85, 115);  // VCO 2 COARSE
        S.knob_to(T + 3.5, T + 5.5, 51, 85, 70);
        S.knob_to(T + 5.5, T + 7.5, 51, 85, 100);
        S.knob_to(T + 5.5, T + 7.5, 54, 104, 122);  // VCO 2 S/H < > ADSR
        S.fader_to(T + 2.0, T + 4.0, 6, 0, 80);     // VCO 1 level: its saw under the synced VCO 2
    }
    // 3. RING MOD: ring bells (preset 8), the ring of two pulses a fifth
    // apart, the AR's long release on the VCA; VCO 2 FINE swept (the
    // partials beat and move); in the second half a held low key: the ring
    // of two notes.
    T = 21.0;
    S.pad(T - 0.4, 51);
    scenes.push_back({T, "RING MOD: VCO 2 FINE, two keys: ring bells"});
    {
        static const int bell[6] = {72, 67, 75, 74, 72, 70};
        for (int i = 0; i < 6; i++) S.note(T + 0.75 * i, bell[i], 0.3);
        S.knob_to(T + 0.5, T + 4.0, 52, 88, 120);  // VCO 2 FINE
        S.note(T + 4.6, 48, 3.6);                   // a low key held: VCO 1 on it
        static const int top[5] = {67, 72, 70, 75, 79};
        for (int i = 0; i < 5; i++) S.note(T + 4.7 + 0.7 * i, top[i], 0.73);
        S.knob_to(T + 5.0, T + 8.0, 52, 88, 50);
    }
    // 4. S/H on the VCF: S/H percussion (preset 7), the VCF past
    // self-oscillation stepped at each LFO beat, KYBD REPEAT; LFO FREQ slower,
    // then fast; LAG (MOD page) smooths the steps into glides; DECAY longer.
    T = 31.0;
    S.pad(T - 0.4, 50);
    scenes.push_back({T, "S/H: LFO FREQ, LAG, DECAY: S/H percussion"});
    S.note(T, 48, 2.0);
    S.note(T + 2.0, 51, 2.0);
    S.note(T + 4.0, 55, 2.0);
    S.note(T + 6.0, 46, 2.2);
    S.fader_to(T + 0.3, T + 2.5, 1, 100, 80);  // LFO FREQ (fader 1, not touched yet, sits at 100)
    S.fader_to(T + 4.0, T + 6.5, 1, 92, 122);
    S.knob_to(T + 2.5, T + 4.5, 83, 0, 55);    // LAG
    S.knob_to(T + 4.0, T + 6.0, 22, 40, 69);   // DECAY longer (SOUND knob 2, left at 50 by VCO 2 FINE: 69 takes it to 62)
    // 5. VCF TYPE: brass (preset 3), fifths and fourths (low key VCO 1, high
    // key VCO 2). TYPE II (24 dB) for two bars, RESONANCE up past half: it
    // whistles. Then TYPE I (12 dB, button 4) for two bars: its pass band
    // keeps the level the ladder loses, so the hand pulls the VCO 1 and
    // VCO 2 faders down with it (2.5 x louder at the preset's mixer, 1.35 to
    // 2.0 peak: the clamp engaged before) and RESONANCE back below the
    // whistle; then RESONANCE up again, VCF FREQ down.
    T = 41.0;
    S.pad(T - 0.4, 42);
    scenes.push_back({T, "VCF TYPE II, then I; RESONANCE, VCF FREQ: brass"});
    {
        static const int lo[8] = {48, 48, 51, 53, 44, 44, 46, 43}, hi[8] = {55, 55, 58, 60, 51, 51, 53, 50};
        static const double at[8] = {0, 1.5, 2.5, 3.5, 4, 5.5, 6.5, 7.5};
        for (int k = 0; k < 2; k++)
            for (int i = 0; i < 8; i++) {
                const double t = T + q * (8 * k + at[i]), d = q * (i == 3 || i == 7 ? 0.5 : 0.8);
                S.note(t, lo[i], d);
                S.note(t, hi[i], d);
            }
        S.fader_to(T + q * 2, T + q * 7, 4, 15, 76);   // RESONANCE
        S.fader_to(T + q * 2, T + q * 6, 3, 44, 56);   // VCF FREQ
        S.fader_to(T + q * 7.4, T + q * 7.9, 6, 100, 24);  // VCO 1 level
        S.fader_to(T + q * 7.4, T + q * 7.9, 7, 95, 22);   // VCO 2 level
        S.fader_to(T + q * 7.4, T + q * 7.9, 4, 15, 36);
        S.button(T + q * 8 - 0.1, 4);                  // VCF TYPE I
        S.fader_to(T + q * 9, T + q * 14, 4, 15, 56);
        S.fader_to(T + q * 12, T + q * 16, 3, 44, 40);
    }
    const double end = T + q * 16 + 1.6;
    S.sort();

    static DuoCtl c;
    static DuoVoice v;
    static const float in[kBlock] = {0.0f};
    c.init();
    v.init();
    std::vector<float> X;
    size_t next = 0;
    long clamped = 0, nan = 0;
    const long blocks = (long)(end * kControlRate);
    for (long b = 0; b < blocks; b++) {
        const double t = (double)b / kControlRate;
        while (next < S.ev.size() && S.ev[next].t <= t) { c.midi(S.ev[next].s, S.ev[next].d1, S.ev[next].d2); next++; }
        c.tick();
        float o[kBlock];
        v.render(duobus(), in, o, bus().master);  // the volume inside the voice, as objects/duo_voice.axo
        for (int i = 0; i < kBlock; i++) {
            if (!std::isfinite(o[i])) { nan++; o[i] = 0.0f; }
            if (std::fabs(o[i]) > 1.0f) clamped++;
            X.push_back(clampf(o[i], -1.0f, 1.0f));
        }
    }
    for (size_t s = 0; s < scenes.size(); s++) {
        const size_t a = (size_t)(scenes[s].t * kSampleRate), z = s + 1 < scenes.size() ? (size_t)(scenes[s + 1].t * kSampleRate) : X.size();
        double s2 = 0;
        float pk = 0;
        for (size_t i = a; i < z; i++) { s2 += (double)X[i] * X[i]; pk = std::fmax(pk, std::fabs(X[i])); }
        const int ts = (int)(scenes[s].t + 0.5);
        std::printf("%d:%02d %-50s peak %.3f rms %.3f\n", ts / 60, ts % 60, scenes[s].name, pk, std::sqrt(s2 / (double)(z - a)));
    }
    write_wav2(path, X);
    std::printf("%s: %.1f s, %zu MIDI messages, NaN %ld, samples clamped %ld\n", path, X.size() / kSampleRate, S.ev.size(), nan, clamped);
    return 0;
}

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
    if (argc > 2 && std::strcmp(argv[2], "tour") == 0) return tour(path);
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
            v.render(duobus(), in, o, bus().master);  // the volume inside the voice, as objects/duo_voice.axo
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
