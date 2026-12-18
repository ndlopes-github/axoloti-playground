// Host renderer for the strings patch as it plays: every preset in turn
// through the same controller and engine as the board (lib/strings_ctl.h,
// lib/strings_voice.h; the code of objects/strings_voices.axo), dry (the
// patch's delay and reverb are not rendered: the demos are dry). One stereo
// WAV:
//   make render_strings && ./tests/render_strings out.wav
// The phrase per preset, as every demo: C minor 7 for 1.6 s, F minor 7 for
// 1.6 s, then G4 B flat4 C5 E flat5, 0.3 s each; 1.2 s of tail. Printed per
// preset: peak, rms.
//   ./tests/render_strings out.wav tour
// "tour": instead, one continuous take of the controls moving (69 s, six
// scenes, listed in tour()), every move a MIDI message the Launchkey sends
// (knob and fader turns as a stream of values, buttons, Track, pads with
// pressure) into the controller. Dry, as the preset demo. Printed per
// scene: peak, rms; and whether the clamp to +-1 engaged.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <initializer_list>
#include <vector>

#include "../lib/strings_ctl.h"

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
    void ramp(double t0, double t1, uint8_t s, int d1, int a, int to) {
        const int steps = std::max(1, std::min(std::abs(to - a), (int)((t1 - t0) / 0.012)));
        int last = -1;
        for (int k = 0; k <= steps; k++) {
            const int v = (int)std::lround(a + (double)(to - a) * k / steps);
            if (v != last) msg(t0 + (t1 - t0) * k / steps, s, d1, v);
            last = v;
        }
    }
    void turn(int &pos, int cc, double t0, double t1, int from, int to) {
        ramp(t0, t1, 0xB0, cc, pos >= 0 ? pos : from, to);
        pos = to;
    }
    void knob_to(double t0, double t1, int cc, int from, int to) { turn(knob[(cc - 1) % 10], cc, t0, t1, from, to); }  // CC 21-28, 41-48, 51-58
    void fader_to(double t0, double t1, int f, int from, int to) { turn(fader[f - 1], 70 + f, t0, t1, from, to); }     // fader f (1..9): CC 70 + f
    // a performance pad held over [t0, t1]: struck at v0, the pressure
    // (poly aftertouch) then rising to v1, released at t1
    void press(double t0, double t1, int n, int v0, int v1) {
        msg(t0, 0x99, n, v0);
        ramp(t0 + 0.02, t1 - 0.2, 0xA9, n, v0, v1);
        msg(t1, 0x99, n, 0);
    }
    void sort() {  // in time; at one time a key's release before a strike
        auto rank = [](const TEv &e) { return ((e.s & 0xF0) == 0x80 || ((e.s & 0xF0) == 0x90 && e.d2 == 0)) ? 0 : 1; };
        std::stable_sort(ev.begin(), ev.end(), [&](const TEv &a, const TEv &b) { return a.t < b.t || (a.t == b.t && rank(a) < rank(b)); });
    }
};
struct Scene { double t; const char *name; };

static void write_wav2(const char *path, const std::vector<float> &l, const std::vector<float> &r);

// The tour (69 s), in C minor; the left hand below SPLIT (C3 in every
// preset), the right hand above.
static int tour(const char *path) {
    Score S;
    std::vector<Scene> scenes;
    // 1. The sections as drawbars: full ensemble (preset 1, the power-on
    // sound), a bass key and a chord each 3 s; VIOLA and CELLO down (VIOLIN
    // and BASS alone), CELLO back, VIOLA back, VIOLIN down.
    double T = 0.0;
    scenes.push_back({T, "BASS, CELLO, VIOLA, VIOLIN as drawbars: full ensemble"});
    {
        static const int bass[4] = {36, 44, 41, 43};
        const std::vector<int> ch[4] = {{60, 63, 67}, {60, 63, 68}, {60, 65, 68}, {59, 62, 67}};
        for (int k = 0; k < 4; k++) {
            S.note(T + 3.0 * k, bass[k], 3.0);
            S.chord(T + 3.0 * k, ch[k], 3.0);
        }
        S.fader_to(T + 0.6, T + 2.4, 7, 110, 0);   // VIOLA
        S.fader_to(T + 0.8, T + 2.6, 6, 95, 0);    // CELLO
        S.fader_to(T + 3.4, T + 5.4, 6, 95, 110);
        S.fader_to(T + 6.4, T + 8.4, 7, 110, 120);
        S.fader_to(T + 9.3, T + 11.0, 8, 85, 0);   // VIOLIN
    }
    // 2. The ensemble: full ensemble again (top pad 1), a chord each 3 s:
    // ENSEMBLE off (button 8) for the right hand alone, on (FULL) as the bass
    // comes in, then ENS MODE (Track) SLOW, FAST, ENS DEPTH up.
    T = 14.0;
    S.pad(T - 0.5, 40);
    S.button(T - 0.3, 8);  // ENSEMBLE off
    scenes.push_back({T, "ENSEMBLE off, on; ENS MODE SLOW, FAST; ENS DEPTH: full ensemble"});
    {
        static const int bass[4] = {39, 36, 44, 46};
        const std::vector<int> ch[4] = {{58, 62, 67}, {58, 63, 67}, {60, 63, 67}, {58, 62, 65}};
        for (int k = 0; k < 4; k++) {
            if (k) S.note(T + 3.0 * k, bass[k], 3.0);  // the first chord bare: the dry sum is 4.6 dB louder
            S.chord(T + 3.0 * k, ch[k], 3.0);
        }
        S.button(T + 3.0, 8);          // ENSEMBLE on
        S.transport(T + 6.0, 102);     // Track <: SLOW
        S.transport(T + 9.0, 103);     // Track >: FULL
        S.transport(T + 9.15, 103);    // Track >: FAST
        S.knob_to(T + 9.3, T + 11.0, 25, 85, 127);  // ENS DEPTH (SOUND knob 5)
    }
    // 3. BASS: low strings (preset 3), a left-hand line under right-hand
    // chords: the BASS section plays the keys below SPLIT; then BASS on
    // every key (button 5): the chords get the 16' bass too.
    T = 27.0;
    S.pad(T - 0.5, 42);
    scenes.push_back({T, "BASS below SPLIT, then on every key: low strings"});
    {
        static const int lh[8] = {43, 41, 39, 38, 36, 39, 41, 43};
        const std::vector<int> ch[4] = {{55, 60, 63}, {56, 60, 63}, {55, 58, 63}, {55, 59, 62}};
        for (int k = 0; k < 8; k++) S.note(T + 1.2 * k, lh[k], 1.2, 96);
        for (int k = 0; k < 4; k++) S.chord(T + 2.4 * k, ch[k], 2.4, 90);
        S.button(T + 4.8, 5);  // BASS: every key
    }
    // 4. The envelope and the low-pass: slow swell (preset 4), two long
    // chords; RES and ENV>CUT up during the first, ATTACK shorter for the
    // second.
    T = 38.0;
    S.pad(T - 0.5, 43);
    scenes.push_back({T, "RES, ENV>CUT, ATTACK: slow swell"});
    S.note(T, 36, 4.6);
    S.chord(T, {60, 63, 70}, 4.6);
    S.note(T + 4.6, 41, 4.4);
    S.chord(T + 4.6, {60, 65, 68}, 4.4);
    S.fader_to(T + 0.5, T + 4.0, 4, 25, 72);   // RES (fader 4)
    S.knob_to(T + 1.0, T + 4.0, 28, 85, 105);  // ENV>CUT (SOUND knob 8)
    S.knob_to(T + 3.8, T + 4.4, 21, 116, 88);  // ATTACK (SOUND knob 1): 2.5 s -> 0.45 s
    // 5. VELOCITY and DECAY: pizzicato (preset 5), plucked in eighths at 112
    // BPM, chords on the accents (velocity 127), single notes softer; the
    // second time round DECAY longer.
    T = 51.0;
    S.pad(T - 0.6, 48);
    scenes.push_back({T, "VELOCITY, DECAY: pizzicato"});
    {
        const double e8 = 60.0 / 112.0 / 2.0;
        const std::vector<int> pl[12] = {{48, 55, 60, 63}, {67}, {60, 63}, {67}, {44, 56, 60, 63}, {68}, {60, 63}, {68},
                                         {43, 55, 59, 62}, {67}, {59, 62}, {67}};
        static const int vel[12] = {127, 75, 105, 70, 127, 75, 105, 70, 127, 80, 110, 85};
        for (int r = 0; r < 2; r++)
            for (int i = 0; i < 12; i++) S.chord(T + e8 * (12 * r + i), pl[i], 0.15, vel[i]);
        S.knob_to(T + 12 * e8, T + 14 * e8, 22, 65, 86);  // DECAY (SOUND knob 2): 0.35 s -> 1.1 s
    }
    // 6. VIBRATO and SWELL: octave strings (preset 8), a slow line; VIBRATO
    // deeper and LFO RATE slower, then bottom pad 1 (SWELL) held on the
    // last note, pressed harder.
    T = 59.0;
    S.pad(T - 0.5, 51);
    scenes.push_back({T, "VIBRATO, LFO RATE, SWELL pad: octave strings"});
    {
        struct N { double t, d; int n; };
        static const N line[] = {{0, 1.2, 67}, {1.2, 0.6, 68}, {1.8, 0.6, 67}, {2.4, 1.2, 65}, {3.6, 1.2, 63}, {4.8, 2.6, 62}};
        for (const N &x : line) S.note(T + x.t, x.n, x.d);
        S.note(T, 43, 7.4, 90);  // the left hand holds a fifth
        S.note(T, 50, 7.4, 90);
        S.fader_to(T + 0.5, T + 3.0, 2, 10, 75);    // VIBRATO (fader 2)
        S.fader_to(T + 1.0, T + 3.5, 1, 110, 92);   // LFO RATE (fader 1)
        S.press(T + 4.9, T + 7.2, 36, 40, 120);     // SWELL
    }
    const double end = T + 7.4 + 2.2;
    S.sort();

    static StringsCtl c;
    static StringsEngine e;
    c.init();
    e.init();
    std::vector<float> L, R;
    size_t next = 0;
    long clamped = 0, nan = 0;
    const long blocks = (long)(end * kControlRate);
    for (long b = 0; b < blocks; b++) {
        const double t = (double)b / kControlRate;
        while (next < S.ev.size() && S.ev[next].t <= t) { c.midi(S.ev[next].s, S.ev[next].d1, S.ev[next].d2); next++; }
        c.tick();
        float bl[kBlock], br[kBlock];
        e.render(sbus(), bl, br);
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
        std::printf("%d:%02d %-62s peak %.3f rms %.3f\n", ts / 60, ts % 60, scenes[s].name, pk, std::sqrt(s2 / (double)(z - a)));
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
    const char *path = argc > 1 ? argv[1] : "strings.wav";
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
    for (int p = 0; p < kNumSPresets; p++) {
        static StringsCtl c;
        static StringsEngine e;
        c.init();
        c.apply_preset(p);
        e.init();
        const size_t from = L.size();
        size_t next = 0;
        for (long b = 0; b < per; b++) {
            const float t = (float)b / kControlRate;
            while (next < phrase.size() && phrase[next].t <= t) { c.midi(phrase[next].s, phrase[next].n, phrase[next].v); next++; }
            c.tick();
            float bl[kBlock], br[kBlock];
            e.render(sbus(), bl, br);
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
        std::printf("preset %d %-16s peak %.3f rms %.3f NaN %d\n", p + 1, kSPresets[p].name, pk, std::sqrt(s2 / (L.size() - from)), nan);
    }
    write_wav2(path, L, R);
    std::printf("%s: %.1f s\n", path, L.size() / kSampleRate);
    return 0;
}
