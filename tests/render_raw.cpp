// Host renderer for the raw monosynth: each preset through the same
// controller and voice code as the board (lib/raw_ctl.h, lib/raw_voice.h),
// dry (no delay or reverb). One mono WAV per preset.
//   make render_raw && ./tests/render_raw [out_dir]
//   ./tests/render_raw <out_dir> probe   (preset 0, C3 held from the start:
//                                         the numbers objects/dev/probe.axo
//                                         logs from patches/bench_raw/probe_c3.axp)
// The phrase: eight keys, half a second each and overlapping by 50 ms (so
// LEGATO shows), the last held for 2 s, then 2 s of release. Printed per
// preset: level, peak, and the spectral centroid at a few times (Hz).
//   ./tests/render_raw <out_dir> tour    (<out_dir>/raw_tour.wav)
// "tour": instead, one continuous take of the controls moving (54 s, six
// scenes, listed in tour()), every move a MIDI message the Launchkey sends
// (knob and fader turns as a stream of values, buttons, pads with pressure)
// into the controller. Dry, as the preset demo. Printed per scene: peak,
// rms; and whether the clamp to +-1 engaged.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <vector>

#include "../lib/raw_ctl.h"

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

static void write_wav(const char *path, const std::vector<float> &x);

// The tour (54 s), in C minor.
static int tour(const char *out) {
    Score S;
    std::vector<Scene> scenes;
    // 1. LPF CUT and LPF PEAK: round lead (preset 0, the power-on sound), a
    // riff in eighths at 125 BPM; the cutoff closes, opens wide, the peak
    // rises to just below self-oscillation.
    double T = 0.0;
    const double e8 = 0.24;
    scenes.push_back({T, "LPF CUT, LPF PEAK: round lead"});
    {
        static const int bar[2][8] = {{48, 51, 55, 58, 60, 58, 55, 51}, {46, 50, 53, 58, 62, 58, 53, 50}};
        for (int b = 0; b < 4; b++)
            for (int i = 0; i < 8; i++) S.note(T + e8 * (8 * b + i), bar[b & 1][i], 0.2);
        S.fader_to(T + 0.2, T + 2.5, 3, 59, 35);  // LPF CUT
        S.fader_to(T + 2.5, T + 6.0, 3, 59, 92);
        S.fader_to(T + 6.0, T + 7.5, 3, 59, 70);
        S.fader_to(T + 1.0, T + 5.0, 4, 76, 112);  // LPF PEAK
        S.fader_to(T + 5.0, T + 7.0, 4, 76, 100);
    }
    // 2. HPF CUT and HPF PEAK: hollow square (preset 2), a legato line (LEGATO:
    // no retrigger); the high-pass peak rises and moves up, the low-pass
    // comes down: two peaks, a talking band.
    T = 9.0;
    S.pad(T - 0.4, 42);
    scenes.push_back({T, "HPF CUT, HPF PEAK, LPF CUT: hollow square"});
    {
        static const int line[] = {55, 58, 60, 62, 63, 62, 60, 58, 55, 53, 55};
        const int n = sizeof(line) / sizeof(line[0]);
        for (int i = 0; i < n; i++) S.note(T + 0.6 * i, line[i], i + 1 < n ? 0.65 : 1.4, 96);
        S.fader_to(T + 0.5, T + 3.5, 7, 70, 108);  // HPF PEAK
        S.fader_to(T + 0.5, T + 4.0, 6, 45, 85);   // HPF CUT
        S.fader_to(T + 4.0, T + 7.0, 6, 45, 60);
        S.fader_to(T + 4.0, T + 7.0, 3, 70, 55);   // LPF CUT
    }
    // 3. MG S&H on the low-pass: s&h bubbles (preset 3), long legato notes;
    // MG RATE slower, then fast; LPF<MG deeper.
    T = 18.0;
    S.pad(T - 0.4, 43);
    scenes.push_back({T, "MG S&H: MG RATE, LPF<MG: s&h bubbles"});
    S.note(T, 48, 2.05, 96);
    S.note(T + 2.0, 51, 2.05, 96);
    S.note(T + 4.0, 55, 2.05, 96);
    S.note(T + 6.0, 53, 2.0, 96);
    S.fader_to(T + 0.5, T + 3.0, 1, 86, 60);   // MG RATE
    S.fader_to(T + 3.5, T + 7.0, 1, 86, 108);
    S.fader_to(T + 2.0, T + 6.0, 2, 64, 95);   // LPF<MG
    // 4. DRIVE, then the SCREAM pad: sub lead (preset 6), a riff in eighths;
    // DRIVE (FX page) up, then bottom pad 1 held, pressed harder.
    T = 27.0;
    S.pad(T - 0.4, 50);
    scenes.push_back({T, "DRIVE, SCREAM pad: sub lead"});
    {
        static const int riff[8] = {48, 48, 51, 48, 55, 48, 46, 48};
        for (int b = 0; b < 4; b++)
            for (int i = 0; i < 8; i++) S.note(T + e8 * (8 * b + i), riff[i] + (b == 3 && i >= 4 ? 3 : 0), 0.18, 100 + 3 * (i & 1));
        S.knob_to(T + 0.3, T + 4.5, 57, 55, 110);  // DRIVE: knob 7, not touched yet, sits at 55
        S.press(T + 4.9, T + 7.6, 36, 45, 110);    // SCREAM
    }
    // 5. VCO2 PITCH and GLIDE: fifth lead (preset 4), a legato line; GLIDE
    // longer (FX page), VCO2 from a fifth down to unison, then a minor third.
    T = 36.0;
    S.pad(T - 0.4, 48);
    scenes.push_back({T, "VCO2 PITCH, GLIDE: fifth lead"});
    {
        struct N { double b, d; int n; };
        static const N line[] = {{0, 2, 60}, {2, 1, 63}, {3, 1, 67}, {4, 2, 65}, {6, 1, 63}, {7, 1, 62}, {8, 4, 60}};
        for (const N &x : line) S.note(T + 0.6 * x.b, x.n, 0.6 * x.d + (x.b < 8 ? 0.05 : 0.0), 105);
        S.knob_to(T + 0.2, T + 1.0, 51, 108, 118);  // GLIDE: knob 1, not touched yet, sits at 108; turned to the right
        S.fader_to(T + 1.0, T + 4.0, 5, 112, 64);   // VCO2 PITCH
        S.fader_to(T + 5.0, T + 6.5, 5, 112, 96);
    }
    // 6. PITCH<EG1 and RING: back to round lead (top pad 1), staccato; each
    // note falls into pitch from above (MOD page) as EG1 rises; then VCO2
    // stepped to RING (button 2, three presses).
    T = 45.0;
    S.pad(T - 0.5, 40);
    scenes.push_back({T, "PITCH<EG1, EG1 ATTACK, VCO2 RING: round lead"});
    {
        static const int arp[16] = {60, 55, 63, 60, 58, 55, 63, 67, 60, 55, 63, 60, 65, 63, 62, 58};
        for (int r = 0; r < 2; r++)
            for (int i = 0; i < 16; i++) S.note(T + e8 * (16 * r + i), arp[i], 0.13);
        S.knob_to(T - 0.3, T + 0.5, 47, 64, 120);  // PITCH<EG1: knob 7 was left at 110 (DRIVE), turned on to the right
        S.knob_to(T + 0.5, T + 3.0, 26, 30, 52);   // EG1 ATTACK (SOUND knob 6)
        for (int i = 0; i < 3; i++) S.button(T + 16 * e8 - 0.2 + 0.06 * i, 2);  // VCO2 wave: square, narrow, RING
        S.fader_to(T + 16 * e8, T + 32 * e8, 5, 68, 110);  // VCO2 PITCH (fader 5 left at 96): the ring's partials move
    }
    const double end = T + 32 * e8 + 1.8;
    S.sort();

    static RawCtl c;
    static RawVoice v;
    c.init();  // as objects/raw_ctl.axo: init, one tick
    c.tick();
    v.init();
    std::vector<float> y;
    size_t next = 0;
    long clamped = 0, nan = 0;
    const long blocks = (long)(end * kControlRate);
    for (long k = 0; k < blocks; k++) {
        const double t = (double)k / kControlRate;
        while (next < S.ev.size() && S.ev[next].t <= t) { c.midi(S.ev[next].s, S.ev[next].d1, S.ev[next].d2); next++; }
        c.tick();
        float b[kBlock];
        v.render(rawbus(), b);
        for (int i = 0; i < kBlock; i++) {
            if (!std::isfinite(b[i])) { nan++; b[i] = 0; }
            if (std::fabs(b[i]) > 1.0f) clamped++;
            y.push_back(b[i]);
        }
    }
    for (size_t s = 0; s < scenes.size(); s++) {
        const size_t a = (size_t)(scenes[s].t * kSampleRate), z = s + 1 < scenes.size() ? (size_t)(scenes[s + 1].t * kSampleRate) : y.size();
        double s2 = 0, pk = 0;
        for (size_t i = a; i < z; i++) {
            const double x = clampf(y[i], -1.0f, 1.0f);
            s2 += x * x;
            pk = std::fmax(pk, std::fabs(x));
        }
        const int ts = (int)(scenes[s].t + 0.5);
        std::printf("%d:%02d %-50s peak %.3f rms %.3f\n", ts / 60, ts % 60, scenes[s].name, pk, std::sqrt(s2 / (double)(z - a)));
    }
    char path[512];
    std::snprintf(path, sizeof path, "%s/raw_tour.wav", out);
    write_wav(path, y);
    std::printf("%s: %.1f s, %zu MIDI messages, NaN %ld, samples clamped %ld\n", path, y.size() / kSampleRate, S.ev.size(), nan, clamped);
    return 0;
}

static void write_wav(const char *path, const std::vector<float> &x) {
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    const uint32_t n = (uint32_t)x.size(), rate = 48000, bytes = n * 2;
    auto u32 = [&](uint32_t v) { fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { fwrite(&v, 2, 1, f); };
    fwrite("RIFF", 1, 4, f); u32(36 + bytes); fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(1); u32(rate); u32(rate * 2); u16(2); u16(16);
    fwrite("data", 1, 4, f); u32(bytes);
    for (uint32_t i = 0; i < n; i++) {
        const float c = x[i] > 1 ? 1 : (x[i] < -1 ? -1 : x[i]);
        const int16_t s = (int16_t)lrintf(c * 32767);
        fwrite(&s, 2, 1, f);
    }
    fclose(f);
}

static double centroid(const std::vector<float> &x, size_t end) {
    const int n = 2048;
    if (end < (size_t)n || end > x.size()) return 0;
    double num = 0, den = 0;
    for (int b = 1; b < n / 2 && b * 48000.0 / n < 12000; b++) {
        double re = 0, im = 0;
        for (int i = 0; i < n; i++) {
            const double w = 0.5 - 0.5 * std::cos(2 * M_PI * i / (n - 1));
            const double s = w * x[end - n + i];
            re += s * std::cos(2 * M_PI * b * i / n);
            im -= s * std::sin(2 * M_PI * b * i / n);
        }
        const double p = re * re + im * im, f = b * 48000.0 / n;
        num += f * p;
        den += p;
    }
    return den > 0 ? num / den : 0;
}

int main(int argc, char **argv) {
    const char *out = argc > 1 ? argv[1] : ".";
    if (argc > 2 && strcmp(argv[2], "tour") == 0) return tour(out);
    const bool probe = argc > 2 && strcmp(argv[2], "probe") == 0;
    static const uint8_t phrase[8] = {48, 51, 55, 60, 58, 55, 51, 43};
    for (int pi = 0; pi < (probe ? 1 : kNumRawPresets); pi++) {
        static RawCtl c;
        static RawVoice v;
        c.init();  // as objects/raw_ctl.axo: init, preset, test note, one tick
        if (pi) c.apply_preset(pi);
        if (probe) c.key_on(48, 100);
        c.tick();
        v.init();
        const int blocks = probe ? 2500 : (int)(8.0f * kControlRate);
        std::vector<float> y;
        double sum = 0, peak = 0;
        int nan = 0;
        const int step = (int)(0.5f * kControlRate), lap = (int)(0.05f * kControlRate);
        for (int k = 0; k < blocks; k++) {
            if (!probe) {
                for (int j = 0; j < 8; j++) {
                    if (k == j * step) c.key_on(phrase[j], (uint8_t)(70 + 7 * j));
                    if (j < 7 && k == (j + 1) * step + lap) c.key_off(phrase[j]);
                }
                if (k == 7 * step + (int)(2.0f * kControlRate)) c.key_off(phrase[7]);
            }
            c.tick();
            float b[kBlock];
            v.render(rawbus(), b);
            for (int i = 0; i < kBlock; i++) {
                if (!std::isfinite(b[i])) { nan++; b[i] = 0; }
                y.push_back(b[i]);
                if (!probe || k >= 300) {
                    sum += (double)b[i] * b[i];
                    peak = std::fmax(peak, std::fabs(b[i]));
                }
            }
        }
        if (probe) {
            const size_t n0 = (size_t)300 * kBlock, n = y.size() - n0;
            int zc = 0;
            for (size_t i = n0 + 1; i < y.size(); i++)
                if ((y[i] >= 0) != (y[i - 1] >= 0)) zc++;
            printf("host probe (preset 0, C3 held): rms^2 x1e6 %d peak x1000 %d zc/s %d\n", (int)(sum / n * 1e6),
                   (int)(peak * 1000), (int)(zc * 48000.0 / n));
            continue;
        }
        char path[512];
        snprintf(path, sizeof path, "%s/raw_preset_%d.wav", out, pi);
        write_wav(path, y);
        printf("preset %d %-13s rms %.3f peak %.3f NaN %d | centroid Hz at 0.4 1.4 2.4 3.9 5.5 s: %5.0f %5.0f %5.0f %5.0f %5.0f\n",
               pi, kRawPresets[pi].name, std::sqrt(sum / y.size()), peak, nan, centroid(y, (size_t)(0.4 * 48000)),
               centroid(y, (size_t)(1.4 * 48000)), centroid(y, (size_t)(2.4 * 48000)), centroid(y, (size_t)(3.9 * 48000)),
               centroid(y, (size_t)(5.5 * 48000)));
    }
    return 0;
}
