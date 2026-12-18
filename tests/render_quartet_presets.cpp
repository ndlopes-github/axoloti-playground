// Host renderer for the quartet patch as it plays: every preset in turn
// through the same controller, voices, modulators and Ensemble as the board
// (lib/quartet_ctl.h, lib/quartet_voice.h; the code of
// objects/quartet_voices.axo, the output stage included), the audio input
// silent, no delay or reverb (quartet has none); bank 0 (the built-ins: the
// host has no card, so the board's power-on bank SET1 never loads here). One stereo WAV:
//   make render_quartet_presets && ./tests/render_quartet_presets out.wav
// The phrase per preset: C minor 7 for 1.6 s, F minor 7 for 1.6 s, then
// G4 B flat4 C5 E flat5, 0.3 s each; 1.2 s of tail. Printed per preset:
// peak, rms.
//   ./tests/render_quartet_presets out.wav tour
// "tour": instead, one continuous take of the controls moving (72 s, seven
// scenes, listed in tour()), every move a MIDI message the Launchkey sends
// (knob and fader turns as a stream of values, buttons, pads, transport)
// into the controller. Printed per scene: peak, rms; and whether the clamp
// to +-1 engaged.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <initializer_list>
#include <vector>

#include "../lib/quartet_ctl.h"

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
    void chord(double t, const std::vector<int> &ns, double dur, int v = 100) { for (int n : ns) note(t, n, dur, v); }
    // fader button b (1..9), CC 10 + b: the factory toggle sends 127, then 0; each message acts
    void button(double t, int b) { btn[b - 1] ^= 1; msg(t, 0xB0, 10 + b, btn[b - 1] ? 127 : 0); }
    void pad(double t, int n) { msg(t, 0x99, n, 100); msg(t + 0.12, 0x99, n, 0); }        // Drum mode, ch 10
    void transport(double t, int cc) { msg(t, 0xBF, cc, 127); msg(t + 0.12, 0xBF, cc, 0); }  // ch 16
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

static void write_wav2(const char *path, const std::vector<float> &l, const std::vector<float> &r);

// The volume fader's value for a level the tour set before 2026-12-18:
// unity moved from 64 to kQUnity, with the square law below it.
static int V(int old) { return (int)std::lround((double)kQUnity * old / 64.0); }

// The tour (72 s). Chords: Cm7, Abmaj7, Fm7, G7sus4 voiced for four voices.
static int tour(const char *path) {
    const std::vector<int> c0 = {48, 55, 58, 63}, c1 = {44, 55, 60, 63}, c2 = {41, 56, 60, 63},
                           c3 = {43, 53, 60, 62};
    const std::vector<int> prog[4] = {c0, c1, c2, c3};
    Score S;
    std::vector<Scene> scenes;
    double T = 0.0;
    // 1. WAVE and SUB: the power-on sound (preset 1), one chord per wave:
    // triangle, square, pulse 2 (20 %), PWM, saw, saw + SUB at MID.
    scenes.push_back({T, "WAVE: triangle, square, pulse, PWM, saw; SUB"});
    for (int k = 0; k < 6; k++) {
        const double t = T + 1.5 * k;
        if (k == 1 || k == 4) S.button(t - 0.15, 3);
        if (k == 2) for (int i = 0; i < 2; i++) S.button(t - 0.22 + 0.08 * i, 3);
        if (k == 3) for (int i = 0; i < 2; i++) S.button(t - 0.25 + 0.08 * i, 3);
        if (k == 5) for (int i = 0; i < 2; i++) S.button(t - 0.25 + 0.08 * i, 2);
        S.chord(t, prog[k % 4], 1.2);
    }
    // 2. LPF, RES and ENV>VCF on a bass line: pluck bass (preset 6), 120 BPM
    // in eighths; LPF closes, opens with RES to its top, then ENV>VCF less
    // and more, DECAY longer. Volume (fader 9) moves between scenes to match
    // the sounds' levels, as a player would, up to unity (kQUnity; above it
    // the output stage overdrives). The panel and laws are 2026-12-18's
    // (LPF, RES on faders 3, 4; ENV>VCF, DECAY on SOUND knobs 8, 2); the
    // values the moves had before are converted (kQOld*, V), so they sound
    // as before (the move's top, old 99, k 4.16, is the zone's first step, 120,
    // k 4.17: it sings again).
    T = 10.0;
    S.pad(T - 0.3, 49);
    S.fader_to(T - 0.6, T - 0.35, 9, V(50), V(64));  // volume: the plucks up to the chords' level
    scenes.push_back({T, "LPF, RES, ENV>VCF, DECAY: pluck bass"});
    {
        static const int A[8] = {48, 48, 60, 48, 51, 48, 46, 48}, B[8] = {44, 44, 56, 44, 46, 46, 58, 46},
                         C[8] = {41, 41, 53, 41, 43, 43, 55, 43};
        const int *bars[6] = {A, B, A, C, A, B};
        for (int b = 0; b < 6; b++)
            for (int i = 0; i < 8; i++) S.note(T + 2.0 * b + 0.25 * i, bars[b][i], 0.18);
        S.fader_to(T + 0.2, T + 4.0, 3, kQOldLpf[45], kQOldLpf[22]);  // LPF
        S.fader_to(T + 0.2, T + 4.0, 4, kQOldRes[66], kQOldRes[88]);  // RES
        S.fader_to(T + 4.0, T + 8.0, 3, kQOldLpf[45], kQOldLpf[70]);
        S.fader_to(T + 4.0, T + 7.0, 4, kQOldRes[66], kQOldRes[99]);  // to the top
        S.knob_to(T + 8.0, T + 10.0, 28, 90, 40);  // ENV>VCF
        S.knob_to(T + 10.0, T + 12.0, 28, 90, 115);
        S.fader_to(T + 8.0, T + 12.0, 3, kQOldLpf[45], kQOldLpf[50]);
        S.fader_to(T + 8.0, T + 11.0, 4, kQOldRes[66], kQOldRes[80]);
        S.knob_to(T + 8.0, T + 10.0, 22, 56, 84);  // DECAY longer
    }
    // 3. ENSEMBLE, VCF<LFO, LFO RATE: pwm strings (preset 3), ENSEMBLE off for
    // two chords, on for two; the LFO comes in on the cutoff and speeds up.
    T = 23.0;
    S.pad(T - 0.4, 42);
    S.button(T - 0.25, 5);  // ENSEMBLE off
    S.fader_to(T - 0.7, T - 0.5, 9, V(50), V(43));  // volume
    scenes.push_back({T, "ENSEMBLE off, then on; VCF<LFO, LFO RATE: pwm strings"});
    for (int k = 0; k < 4; k++) S.chord(T + 2.5 * k, prog[k], 2.2, 100);
    S.button(T + 4.9, 5);   // ENSEMBLE on
    S.fader_to(T + 5.0, T + 9.0, 2, 0, kQOldVcfLfo[70]);  // VCF<LFO
    S.fader_to(T + 5.0, T + 9.0, 1, 37, 55);              // LFO RATE
    // 4. S&H: s&h burble (preset 5); TRIG RATE slower, then faster, S&H
    // DEPTH deeper (MOD page); the last chord with S&H off (bottom pad 8).
    T = 34.0;
    S.pad(T - 0.3, 48);
    S.fader_to(T - 0.6, T - 0.4, 9, V(50), V(50));  // volume
    scenes.push_back({T, "S&H: TRIG RATE, S&H DEPTH, S&H off: s&h burble"});
    for (int k = 0; k < 4; k++) S.chord(T + 2.5 * k, prog[k], 2.2, 100);
    S.knob_to(T + 0.5, T + 3.0, 41, 82, 40);   // TRIG RATE
    S.knob_to(T + 3.5, T + 7.0, 41, 82, 112);
    S.knob_to(T + 3.0, T + 6.0, 42, 80, 115);  // S&H DEPTH
    S.pad(T + 7.35, 47);                        // S&H off
    // 5. UNISON 1, DETUNE, PORTA: unison lead (preset 4), a line at 100 BPM;
    // DETUNE wider, then a longer PORTA for the last four notes.
    T = 45.0;
    S.pad(T - 0.3, 43);
    S.fader_to(T - 0.6, T - 0.4, 9, V(50), V(64));  // volume
    scenes.push_back({T, "UNISON 1: DETUNE wider, PORTA longer: unison lead"});
    {
        struct N { double b, d; int n; };
        static const N line[] = {{0, 1, 67},  {1, .5, 72},  {1.5, .5, 74}, {2, 1.5, 75}, {3.5, .5, 74}, {4, 1, 72},
                                 {5, .5, 70}, {5.5, .5, 67}, {6, 1, 68},    {7, .5, 67},  {7.5, .5, 65}, {8, 2, 67},
                                 {10, 1, 72}, {11, 1, 79},  {12, 1, 75},   {13, 2, 72}};
        for (const N &x : line) S.note(T + 0.6 * x.b, x.n, 0.6 * x.d);
        S.knob_to(T + 0.3, T + 5.0, 25, 60, 120);  // DETUNE (SOUND knob 5)
        S.fader_to(T + 5.2, T + 5.9, 7, 40, 90);   // PORTA time
    }
    // 6. UNISON 2 (bottom pad 5; 2026-12-14: two voices on the key, two a
    // fifth up): a line at 100 BPM, PORTA back to short; under its last
    // notes C stays held, and the line returns to it without a new attack.
    T = 55.0;
    S.pad(T - 0.35, 44);
    S.fader_to(T - 0.5, T - 0.1, 7, 40, 40);  // PORTA time back down
    scenes.push_back({T, "UNISON 2: a line in fifths"});
    {
        struct N { double b, d; int n; };
        static const N line[] = {{0, 1, 60}, {1, .5, 63}, {1.5, .5, 65}, {2, 1, 67}, {3, .5, 70}, {3.5, .5, 67},
                                 {4, 4.5, 60}, {5, .5, 63}, {6, .5, 65}};
        for (const N &x : line) S.note(T + 0.6 * x.b, x.n, 0.6 * x.d);
    }
    // 7. VCA GATE, ENV polarity, HPF: gate stabs (preset 8), 112 BPM; ENV
    // polarity back to normal for bar 3, VCA GATE off for bar 4 (the ADSR
    // shapes the level), HPF up over bars 3-4.
    T = 62.0;
    S.pad(T - 0.3, 51);
    scenes.push_back({T, "VCA GATE and ENV polarity, HPF: gate stabs"});
    {
        const double s16 = 60.0 / 112.0 / 4.0;
        static const int hits[] = {0, 3, 6, 8, 11, 14, 16, 19, 22, 24, 26, 28};
        for (int bar = 0; bar < 4; bar += 2)
            for (int h : hits) S.chord(T + 32 * s16 * (bar / 2) + s16 * h, h < 16 ? (bar ? c2 : c0) : (bar ? c3 : c1), 0.1);
        S.button(T + 32 * s16 - 0.05, 8);       // ENV polarity
        S.transport(T + 48 * s16 - 0.05, 116);  // Stop: VCA GATE off
        S.fader_to(T + 32 * s16, T + 64 * s16, 5, 0, 62);  // HPF
    }
    const double end = T + 64 * 60.0 / 112.0 / 4.0 + 1.6;
    S.sort();

    static QuartetCtl c;
    static QuartetMod qm;
    static QuartetVoice qv[kQVoices];
    static QEnsemble ens;
    c.init();
    qm.init();
    for (int i = 0; i < kQVoices; i++) qv[i].init((uint32_t)i + 1);
    ens.init();
    uint32_t restart_seen = qbus().restart;
    std::vector<float> L, R;
    size_t next = 0;
    long clamped = 0, nan = 0;
    const long blocks = (long)(end * kControlRate);
    for (long b = 0; b < blocks; b++) {
        const double t = (double)b / kControlRate;
        while (next < S.ev.size() && S.ev[next].t <= t) { c.midi(S.ev[next].s, S.ev[next].d1, S.ev[next].d2); next++; }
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
        q_out_stage(bl, br, kBlock);  // as objects/quartet_voices.axo (the identity below the knee)
        for (int i = 0; i < kBlock; i++)
            for (float *x : {&bl[i], &br[i]}) {
                if (!std::isfinite(*x)) { nan++; *x = 0.0f; }
                if (std::fabs(*x) > 1.0f) clamped++;
            }
        for (int i = 0; i < kBlock; i++) { L.push_back(clampf(bl[i], -1.0f, 1.0f)); R.push_back(clampf(br[i], -1.0f, 1.0f)); }
    }
    for (size_t s = 0; s < scenes.size(); s++) {
        const size_t a = (size_t)(scenes[s].t * kSampleRate), z = s + 1 < scenes.size() ? (size_t)(scenes[s + 1].t * kSampleRate) : L.size();
        double s2 = 0;
        float pk = 0;
        for (size_t i = a; i < z; i++) {
            s2 += 0.5 * (L[i] * L[i] + R[i] * R[i]);
            pk = std::fmax(pk, std::fmax(std::fabs(L[i]), std::fabs(R[i])));
        }
        const int ts = (int)(scenes[s].t + 0.5);
        std::printf("%d:%02d %-56s peak %.3f rms %.3f\n", ts / 60, ts % 60, scenes[s].name, pk, std::sqrt(s2 / (double)(z - a)));
    }
    write_wav2(path, L, R);
    std::printf("%s: %.1f s, %zu MIDI messages, NaN %ld, samples clamped %ld\n", path, L.size() / kSampleRate, S.ev.size(), nan, clamped);
    return 0;
}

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
        q_out_stage(bl, br, kBlock);  // as objects/quartet_voices.axo (the identity below the knee)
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
