// Host renderer: runs the freak voice code (lib/freak_voice.h, the same code
// the Axoloti object runs) with the real Braids oscillator and tables, and
// writes a WAV plus a short analysis (level, NaN/clip counts, fundamental).
//   make render && ./tests/render_freak out.wav [shape] [note]
//   ./tests/render_freak out.wav presets   every preset in turn: three voices
//     (the polyphonic subpatch: a free voice, else the oldest), dry (no
//     delay or reverb); per preset C minor for 1.6 s, F minor for 1.6 s, then
//     G4 B flat4 C5 E flat5, 0.3 s each, and 1.2 s of tail.
//   ./tests/render_freak out.wav tour     a second demo, played: the faders,
//     buttons and pads moving while it plays, every one a message the
//     Launchkey sends (lib/launchkey_ctl.h), the keys on three voices as
//     above, dry, 65 s. Scenes: 0:00 saw swarm (the power-on sound): TIMBRE
//     (the detune) up, RESONANCE up, CUTOFF down and up, over chords; 0:11
//     vowel pad: TIMBRE through the vowels and back, COLOR up, a line over a
//     held fifth; 0:22 FM bass, a line, then MOD > TIMBRE on, TIMBRE and COLOR
//     up; 0:32 glass mallets, an arpeggio, SPICE up; 0:43 Track > five times
//     to wavetables: chords, TIMBRE sweeping the table, then the LFO on it;
//     0:54 chaotic drone, a low chord: LFO RATE up, the DIVE pad pressed
//     harder and back, the VIBRATO pad. Shapes change in silence (Braids
//     switches its shape at once). Printed: presets,
//     shapes and fader moves as they happen; per scene peak, rms, samples
//     past +-1 (clamped in the WAV), non-finite samples, the click measure
//     (tests/click_metric.h); every click flag over 4.
// Every render repeats from run to run and build to build: each voice seeds
// its SPICE draws by the order the voices are initialised in
// (lib/freak_voice.h; it was their address until 2026-12-05, which needed
// setarch -R and still changed with every edit of this program).
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <functional>
#include <initializer_list>
#include <vector>

#include "click_metric.h"
#include "../lib/freak_voice.h"

// The firmware's SDRAM allocator (firmware/axoloti_memory.c): a bump
// allocator, sizes rounded up to 4, sdram_malloc(0) returns the current
// pointer. Mirrored here so braids_init.h's contiguity check behaves as on
// the board.
extern "C" void *sdram_malloc(size_t size) {
    static char arena[1 << 20];
    static size_t used = 0;
    size = (size + 3) & ~(size_t)3;
    if (used + size > sizeof(arena)) return arena;  // firmware: returns the base
    char *p = arena + used;
    used += size;
    return p;
}

using namespace freak;

static void write_wav(const char *path, const std::vector<float> &x) {
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    const uint32_t n = (uint32_t)x.size(), rate = 48000, bytes = n * 2;
    auto u32 = [&](uint32_t v) { fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { fwrite(&v, 2, 1, f); };
    fwrite("RIFF", 1, 4, f); u32(36 + bytes); fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(1); u32(rate); u32(rate * 2); u16(2); u16(16);
    fwrite("data", 1, 4, f); u32(bytes);
    for (float v : x) {
        float c = v > 1 ? 1 : (v < -1 ? -1 : v);
        int16_t s = (int16_t)lrintf(c * 32767);
        fwrite(&s, 2, 1, f);
    }
    fclose(f);
}

// Fundamental by normalised autocorrelation over 40 Hz .. 2 kHz. A periodic
// signal correlates as well at 2T, 3T, ... as at T, so take the smallest lag
// whose correlation is within 5 % of the best: the usual cure for octave
// errors. Returns 0 if nothing correlates above 0.5 (noise).
static double fundamental(const float *x, int n) {
    static double r[1201];
    double best = 0;
    for (int lag = 24; lag <= 1200; lag++) {
        double num = 0, d0 = 0, d1 = 0;
        for (int i = 0; i + lag < n; i++) { num += x[i] * x[i + lag]; d0 += x[i] * x[i]; d1 += x[i + lag] * x[i + lag]; }
        r[lag] = num / std::sqrt(d0 * d1 + 1e-30);
        if (r[lag] > best) best = r[lag];
    }
    if (best < 0.5) return 0;
    for (int lag = 25; lag < 1200; lag++)  // first local maximum near the best
        if (r[lag] >= 0.95 * best && r[lag] >= r[lag - 1] && r[lag] >= r[lag + 1]) return 48000.0 / lag;
    return 0;
}

// Every preset through the controller and three voices (see the header).
static int presets(const char *path) {
    static Launchkey lk;
    static Voice v[3];
    struct Ev { float t; bool on; int n; float vel; };
    std::vector<Ev> phrase;
    const int c1[3] = {48, 51, 55}, c2[3] = {53, 56, 60}, line[4] = {67, 70, 72, 75};
    for (int i = 0; i < 3; i++) {
        phrase.push_back({0.0f, true, c1[i], 0.75f});
        phrase.push_back({1.6f, false, c1[i], 0});
        phrase.push_back({1.6f, true, c2[i], 0.72f});
        phrase.push_back({3.2f, false, c2[i], 0});
    }
    for (int i = 0; i < 4; i++) {
        phrase.push_back({3.2f + 0.3f * i, true, line[i], 0.8f});
        phrase.push_back({3.2f + 0.3f * i + 0.28f, false, line[i], 0});
    }
    std::stable_sort(phrase.begin(), phrase.end(), [](const Ev &a, const Ev &b) { return a.t < b.t || (a.t == b.t && !a.on && b.on); });
    std::vector<float> y;
    const long per = (long)(5.6f * kControlRate);
    for (int p = 0; p < kNumPresets; p++) {
        lk.init();
        lk.apply_preset(p);
        lk.tick();
        int note[3] = {-1, -1, -1};
        bool gate[3] = {false, false, false};
        float vel[3] = {0, 0, 0};
        long since[3] = {0, 0, 0};
        for (int i = 0; i < 3; i++) v[i].init();
        const size_t from = y.size();
        size_t next = 0;
        for (long b = 0; b < per; b++) {
            const float t = (float)b / kControlRate;
            for (; next < phrase.size() && phrase[next].t <= t; next++) {
                const Ev &e = phrase[next];
                if (e.on) {
                    int k = -1;
                    for (int i = 0; i < 3; i++) if (!gate[i] && (k < 0 || since[i] < since[k])) k = i;
                    if (k < 0) { k = 0; for (int i = 1; i < 3; i++) if (since[i] < since[k]) k = i; }
                    note[k] = e.n; gate[k] = true; vel[k] = e.vel; since[k] = b;
                } else {
                    for (int i = 0; i < 3; i++) if (gate[i] && note[i] == e.n) { gate[i] = false; since[i] = b; }
                }
            }
            lk.tick();
            float mix[kBlock] = {0}, out[kBlock];
            for (int i = 0; i < 3; i++) {
                v[i].render(note[i] < 0 ? 60.0f : (float)note[i], gate[i], vel[i], out);
                for (int s = 0; s < kBlock; s++) mix[s] += out[s];
            }
            y.insert(y.end(), mix, mix + kBlock);
        }
        double s2 = 0;
        float pk = 0;
        int nan = 0;
        for (size_t i = from; i < y.size(); i++) {
            if (!std::isfinite(y[i])) { nan++; y[i] = 0; }
            s2 += y[i] * y[i];
            pk = std::fmax(pk, std::fabs(y[i]));
        }
        printf("preset %d %-17s peak %.3f rms %.3f NaN %d\n", p, kPresets[p].name, pk, std::sqrt(s2 / (y.size() - from)), nan);
    }
    write_wav(path, y);
    printf("%s: %.1f s\n", path, y.size() / 48000.0);
    return 0;
}

// ---- tour: a performance as MIDI messages at block times
// Times are rounded to blocks, so a key's release and its next strike at the
// same time stay in that order (releases first within a block).
struct TourEv { long b; uint8_t s, d1, d2; };
// A control as the controller holds it: where it physically is (its value if
// it was never moved), its value, and its pickup (Launchkey::follow): follows
// = the value takes the position from the next message on; else the value is
// f(v) = s + (v - a)(127 - s)/(127 - a) above the anchor a, s - (a - v) s / a
// below it, s = aval the value at the anchor (anchor -1: the next position
// becomes the anchor, at the present value).
struct TourState { int phys, value; bool follows; int anchor, aval; };
// The position whose f is `to` (f is nondecreasing and meets v only at the
// ends of travel, so the hand moves the way the value does; rounding: +-1).
inline int tour_aim(const TourState &t, int to) {
    if (t.follows) return to;
    const int a = t.anchor >= 0 ? t.anchor : t.phys, s = t.anchor >= 0 ? t.aval : t.value;
    if (a - s <= 2 && s - a <= 2) return to;
    if (to >= s) return s >= 127 ? a : a + (int)std::lround((double)(to - s) * (127 - a) / (127 - s));
    return s <= 0 ? a : a - (int)std::lround((double)(s - to) * a / s);
}
// A knob or fader moved by hand over [b0, b1] until its value is `to`: from
// where it physically is, a CC at each new position, at most one per kTourGap
// blocks, aimed through the pickup (tour_aim).
struct TourSweep { long b0, b1; uint8_t s, num; int to, from, hto, before, last_v; long last_b, report_b; bool on, done; };
struct TourScene { double t; const char *name; };
const long kTourGap = 3;  // blocks: 1 ms, a CC stream as fast as a turned knob sends one
inline long tour_b(double t) { return std::lround(t * kControlRate); }
inline bool tour_off(const TourEv &e) { return (e.s & 0xF0) == 0x80 || ((e.s & 0xF0) == 0x90 && e.d2 == 0); }
struct Tour {
    std::vector<TourEv> ev;
    std::vector<TourSweep> sw;
    std::vector<TourScene> scenes;
    uint8_t toggle[128];  // fader buttons: the factory toggle sends 127, then 0
    Tour() { std::memset(toggle, 0, sizeof toggle); }
    void add(double t, uint8_t s, int d1, int d2) { TourEv e = {tour_b(t), s, (uint8_t)d1, (uint8_t)d2}; ev.push_back(e); }
    void note(double t, double dur, int n, int v) { add(t, 0x90, n, v); add(t + dur, 0x80, n, 0); }
    void chord(double t, double dur, std::initializer_list<int> ns, int v) { for (int n : ns) note(t, dur, n, v); }
    void pad(double t, double dur, int n, int v) { add(t, 0x99, n, v); add(t + dur, 0x99, n, 0); }  // Drum mode, ch 10
    void fbutton(double t, int b) { add(t, 0xB0, 10 + b, toggle[b] ? 0 : 127); toggle[b] ^= 1; }  // fader button b (1..9)
    void tbutton(double t, int cc) { add(t, 0xBF, cc, 127); add(t + 0.06, 0xBF, cc, 0); }  // ch 16: track, transport, ...
    void sweep(double t0, double t1, uint8_t s, int num, int to) {
        TourSweep w = {tour_b(t0), tour_b(t1), s, (uint8_t)num, to, 0, 0, 0, -1, -1000000L, -1L, false, false};
        sw.push_back(w);
    }
    void scene(double t, const char *name) { TourScene s = {t, name}; scenes.push_back(s); }
    void sort() {
        std::stable_sort(ev.begin(), ev.end(), [](const TourEv &a, const TourEv &b) {
            return a.b < b.b || (a.b == b.b && tour_off(a) && !tour_off(b));
        });
    }
    // One block: the messages due, then the sweeps. send(s, d1, d2) is the
    // controller's MIDI input; state(s, num) the control's TourState.
    void block(long b, size_t &next, const std::function<void(uint8_t, uint8_t, uint8_t)> &send,
               const std::function<TourState(uint8_t, uint8_t)> &state) {
        while (next < ev.size() && ev[next].b <= b) { send(ev[next].s, ev[next].d1, ev[next].d2); next++; }
        for (TourSweep &w : sw) {
            if (w.report_b == b) std::printf("  %6.2f s  CC %3d hand %3d -> %3d, value %3d -> %3d (aim %d)\n", w.b0 / kControlRate, w.num, w.from, w.hto, w.before, state(w.s, w.num).value, w.to);
            if (w.done || b < w.b0) continue;
            if (!w.on) {
                const TourState t = state(w.s, w.num);
                w.on = true; w.from = t.phys; w.before = t.value; w.hto = tour_aim(t, w.to);
                if (w.hto < 0) w.hto = 0;
                if (w.hto > 127) w.hto = 127;
            }
            const double u = w.b1 > w.b0 ? std::min(1.0, (double)(b - w.b0) / (double)(w.b1 - w.b0)) : 1.0;
            const int v = (int)std::lround(w.from + (w.hto - w.from) * u);
            if (v != w.last_v && b - w.last_b >= kTourGap) { send(w.s, w.num, (uint8_t)v); w.last_v = v; w.last_b = b; }
            if (w.last_v == w.hto) { w.done = true; w.report_b = b + 2; }
        }
    }
};

// Per scene: peak, rms, samples past +-1, non-finite samples, the worst click
// measure (tests/click_metric.h, in windows of 0.1 s so a flag has a time);
// then every window whose measure passes 4 (the tests' threshold). Channels:
// one or two. Non-finite samples are zeroed.
static void tour_report(const Tour &T, std::vector<float> *ch[], int nch) {
    const size_t n = ch[0]->size(), W = 4800, M = 962;  // window; margin: the metric's 20 ms + 2
    std::vector<long> bad(T.scenes.size(), 0);
    for (size_t i = 0, sc = 0; i < n; i++) {
        while (sc + 1 < T.scenes.size() && i >= (size_t)(T.scenes[sc + 1].t * kSampleRate)) sc++;
        for (int c = 0; c < nch; c++)
            if (!std::isfinite((*ch[c])[i])) { (*ch[c])[i] = 0.0f; bad[sc]++; }
    }
    std::vector<double> win((n + W - 1) / W, 0.0);
    for (int c = 0; c < nch; c++) {
        std::vector<float> &x = *ch[c];
        for (size_t w = 0; w < win.size(); w++) {
            const size_t a = w * W, e = std::min(n, a + W);
            if (a < M || e + M > n) continue;  // the metric skips the file's first and last 20 ms
            win[w] = std::max(win[w], click_ratio(x.data() + a - M, (e - a) + 2 * M, M, M + (e - a)));
        }
    }
    std::printf("scene                                               start   peak    rms  >1  NaN  click\n");
    for (size_t i = 0; i < T.scenes.size(); i++) {
        const size_t from = (size_t)(T.scenes[i].t * kSampleRate), to = i + 1 < T.scenes.size() ? (size_t)(T.scenes[i + 1].t * kSampleRate) : n;
        double s2 = 0.0, worst = 0.0;
        float pk = 0.0f;
        long over = 0;
        for (int c = 0; c < nch; c++)
            for (size_t j = from; j < to && j < n; j++) {
                const float s = (*ch[c])[j];
                s2 += (double)s * s / nch;
                pk = std::max(pk, std::fabs(s));
                over += std::fabs(s) > 1.0f;
            }
        for (size_t w = from / W; w < win.size() && w * W < to; w++) worst = std::max(worst, win[w]);
        std::printf("%-50s %2d:%04.1f %6.3f %6.3f %3ld %4ld %6.1f\n", T.scenes[i].name, (int)(T.scenes[i].t / 60), std::fmod(T.scenes[i].t, 60.0),
                    pk, std::sqrt(s2 / (double)(to - from)), over, bad[i], worst);
    }
    int flags = 0;
    for (size_t w = 0; w < win.size(); w++)
        if (win[w] > 4.0) { std::printf("click flag %.1f at %.1f-%.1f s\n", win[w], w * W / kSampleRate, (w + 1) * W / kSampleRate); flags++; }
    std::printf("click flags over 4: %d\n", flags);
}


// The tour (see the header). Beats at 100 BPM. The keys go to three voices as
// presets() plays them (a free voice, else the oldest); every other message to
// the controller.
static int tour(const char *path) {
    static Launchkey lk;
    static Voice v[3];
    lk.init();
    lk.tick();
    for (int i = 0; i < 3; i++) v[i].init();
    int note[3] = {-1, -1, -1};
    bool gate[3] = {false, false, false};
    float vel[3] = {0, 0, 0};
    long since[3] = {0, 0, 0};
    Tour T;
    const double q = 0.6;  // a beat
    // pads (Drum mode): top 1-8 = notes 40-43, 48-51 (presets 0-7); bottom 1-8 = 36-39, 44-47 (performance)
    const int kTop[8] = {40, 41, 42, 43, 48, 49, 50, 51};

    // 1. init, the power-on sound (saw swarm): chords; TIMBRE (fader 5, CC 75: the
    // swarm's detune) up; RESONANCE (fader 4) up, CUTOFF (fader 3) down and up
    double t0 = 0.0;
    T.scene(t0, "saw swarm: TIMBRE (detune), CUTOFF, RESONANCE");
    {
        static const int ch[4][3] = {{48, 51, 55}, {44, 48, 51}, {46, 51, 55}, {46, 50, 53}};  // Cm, Ab, Eb, Bb
        for (int k = 0; k < 8; k++) {
            const int *c = ch[k % 4];
            T.chord(t0 + 0.2 + 1.2 * k, 1.1, {c[0], c[1], c[2]}, 92);
        }
    }
    T.sweep(t0 + 0.6, t0 + 3.6, 0xB0, 75, 115);
    T.sweep(t0 + 4.0, t0 + 5.0, 0xB0, 74, 75);
    T.sweep(t0 + 4.5, t0 + 7.0, 0xB0, 73, 55);
    T.sweep(t0 + 7.4, t0 + 9.6, 0xB0, 73, 100);

    // 2. vowel pad (top pad 2, shape vowel FOF): a held fifth and a line; TIMBRE
    // through the vowels, COLOR (fader 6, the formant shift) up
    t0 = 11.0;
    T.scene(t0, "vowel pad: TIMBRE through the vowels, COLOR");
    T.pad(t0 - 0.3, 0.08, kTop[1], 100);
    T.chord(t0, 8.6, {48, 55}, 84);
    {
        struct M { double t, dur; int n; };
        static const M mel[] = {{0.6, 1.1, 63}, {1.8, 1.1, 65}, {3.0, 1.7, 67}, {4.8, 1.1, 70}, {6.0, 1.1, 67}, {7.2, 1.6, 65}};
        for (const M &m : mel) T.note(t0 + m.t, m.dur, m.n, 92);
    }
    T.sweep(t0 + 1.0, t0 + 3.0, 0xB0, 75, 0);
    T.sweep(t0 + 3.4, t0 + 7.0, 0xB0, 75, 127);
    T.sweep(t0 + 7.2, t0 + 8.4, 0xB0, 75, 64);
    T.sweep(t0 + 5.0, t0 + 8.0, 0xB0, 76, 100);

    // 3. FM bass (top pad 3): a line; then MOD > TIMBRE (button 4) on, TIMBRE (the FM
    // amount) up and COLOR (the ratio) up
    t0 = 22.0;
    T.scene(t0, "FM bass: a line, MOD > TIMBRE, TIMBRE and COLOR");
    T.pad(t0 - 0.3, 0.08, kTop[2], 100);
    {
        const double s16 = q / 4;
        struct S { int step, len, n; };
        static const S A[] = {{0, 2, 36}, {3, 1, 48}, {4, 1, 36}, {6, 2, 39}, {8, 1, 41}, {10, 1, 43}, {11, 2, 46}, {14, 1, 43}, {15, 1, 41}};
        static const S B[] = {{0, 2, 32}, {3, 1, 44}, {4, 1, 32}, {6, 2, 34}, {8, 1, 36}, {10, 1, 39}, {11, 2, 38}, {14, 1, 34}, {15, 1, 35}};
        for (int bar = 0; bar < 4; bar++) {
            const S *p = (bar & 1) ? B : A;
            const int np = (bar & 1) ? (int)(sizeof B / sizeof B[0]) : (int)(sizeof A / sizeof A[0]);
            for (int i = 0; i < np; i++) T.note(t0 + 4 * q * bar + p[i].step * s16, (p[i].len - 0.25) * s16, p[i].n, i == 0 ? 120 : 100);
        }
    }
    T.fbutton(t0 + 4.7, 4);
    T.sweep(t0 + 4.8, t0 + 7.0, 0xB0, 75, 72);
    T.sweep(t0 + 7.2, t0 + 9.0, 0xB0, 76, 88);

    // 4. glass mallets (top pad 4, shape bell): an arpeggio; SPICE (fader 7, CC 77) up:
    // each note its own pitch, timbre, color and cutoff
    t0 = 32.4;
    T.scene(t0, "glass mallets: an arpeggio, SPICE up");
    T.pad(t0 - 0.3, 0.08, kTop[3], 100);
    {
        static const int arp[8] = {60, 63, 67, 70, 74, 70, 67, 63};
        for (int i = 0; i < 32; i++) T.note(t0 + 0.3 * i, 0.26, arp[i % 8] - (i >= 16 ? 4 : 0), i % 4 == 0 ? 127 : 108);
    }
    T.sweep(t0 + 3.0, t0 + 5.0, 0xB0, 77, 110);

    // 5. Track > five times: shape wavetables (24), on the glass mallets settings
    // (COLOR 32: table 6 of 20). Chords, softer (the full sustain makes them loud);
    // TIMBRE sweeps the table, the LFO (faders 1-2) on it. Braids sets the waves
    // once per block (third_party/braids/digital_oscillator.cc, RenderWavetables):
    // COLOR switches the table at once, and TIMBRE steps between unlike waves; on
    // table 14 (COLOR 83) this sweep scored 18 on the click measure, here under 4.
    t0 = 43.2;
    T.scene(t0, "Track > to wavetables: TIMBRE, LFO");
    for (int k = 0; k < 5; k++) T.tbutton(t0 - 0.5 + 0.08 * k, 103);
    T.sweep(t0 - 0.6, t0 - 0.4, 0xB0, 77, 0);  // SPICE off (a key that takes a ringing voice would jump its timbre and color)
    {
        static const int ch[4][3] = {{48, 55, 63}, {46, 53, 62}, {44, 51, 60}, {43, 50, 58}};
        for (int k = 0; k < 4; k++) T.chord(t0 + 2.4 * k, 2.3, {ch[k][0], ch[k][1], ch[k][2]}, 50);
    }
    T.sweep(t0 + 0.5, t0 + 3.5, 0xB0, 75, 127);
    T.sweep(t0 + 3.8, t0 + 6.0, 0xB0, 75, 30);
    T.sweep(t0 + 6.0, t0 + 6.6, 0xB0, 71, 70);
    T.sweep(t0 + 6.4, t0 + 7.4, 0xB0, 72, 60);

    // 6. chaotic drone (top pad 8): a low chord held; the LFO (on CUTOFF) faster;
    // the DIVE pad (bottom 2), its pressure up and back; the VIBRATO pad (bottom 3)
    t0 = 54.4;
    T.scene(t0, "chaotic drone: LFO RATE, DIVE and VIBRATO pads");
    T.pad(t0 - 0.3, 0.08, kTop[7], 100);
    T.chord(t0, 8.0, {36, 43, 51}, 100);
    T.sweep(t0 + 1.5, t0 + 3.5, 0xB0, 71, 70);
    T.add(t0 + 4.0, 0x99, 37, 10);  // DIVE: strike, then pressure up and back
    for (int k = 1; k <= 16; k++) T.add(t0 + 4.0 + 0.1 * k, 0xA9, 37, 10 + 5 * (k <= 8 ? k : 16 - k));
    T.add(t0 + 5.8, 0x99, 37, 0);
    T.add(t0 + 6.2, 0x99, 38, 90);  // VIBRATO
    T.add(t0 + 7.6, 0x99, 38, 0);
    const double end = t0 + 11.0;
    T.sort();

    auto send = [&](uint8_t s, uint8_t d1, uint8_t d2) {
        const uint8_t type = s & 0xF0;
        if ((s & 0x0F) == 0 && (type == 0x90 || type == 0x80)) {  // a key: the polyphonic subpatch
            const long b = (long)lk.ticks;
            if (type == 0x90 && d2 > 0) {
                int k = -1;
                for (int i = 0; i < 3; i++) if (!gate[i] && (k < 0 || since[i] < since[k])) k = i;
                if (k < 0) { k = 0; for (int i = 1; i < 3; i++) if (since[i] < since[k]) k = i; }
                note[k] = d1; gate[k] = true; vel[k] = d2 / 127.0f; since[k] = b;
            } else {
                for (int i = 0; i < 3; i++) if (gate[i] && note[i] == d1) { gate[i] = false; since[i] = b; }
            }
            return;
        }
        lk.midi(s, d1, d2);
    };
    // the control as Launchkey holds it (the value it moves: kFPanelKnob,
    // kFPanelFader); a knob of the other page re-anchors when its first CC
    // switches the page
    auto state = [&](uint8_t s, uint8_t num) -> TourState {
        TourState t = {0, 0, true, -1, 0};
        if (s != 0xB0) return t;
        const int pc = pot_cc(num);
        if (pc >= 0) {
            const int k = pc & 7, p = (pc >> 3) == POT_SOUND ? PAGE_SOUND : PAGE_FX, id = kFPanelKnob[p][k];
            t.value = lk.val(id);
            t.phys = lk.phys_known[k] ? lk.phys[k] : t.value;
            if (p != lk.page) { t.follows = !lk.phys_known[k] || std::abs(lk.phys[k] - t.value) <= 2; t.anchor = lk.phys_known[k] ? lk.phys[k] : -1; t.aval = t.value; }
            else { t.follows = lk.picked[id]; t.anchor = lk.anchor_phys[id]; t.aval = lk.anchor_val[id]; }
        } else if (num >= 71 && num <= 79) {
            const int f = num - 71, id = kFPanelFader[f];
            t.value = lk.val(id);
            t.phys = lk.fphys_known[f] ? lk.fphys[f] : t.value;
            t.follows = lk.picked[id]; t.anchor = lk.anchor_phys[id]; t.aval = lk.anchor_val[id];
        }
        return t;
    };
    std::vector<float> y;
    const long nb = tour_b(end);
    size_t next = 0;
    int last_preset = -1, last_shape = -1;
    for (long b = 0; b < nb; b++) {
        T.block(b, next, send, state);
        if (lk.preset != last_preset || lk.shape != last_shape) {
            float lvl = 0.0f;
            for (size_t i = y.size() >= (size_t)kBlock ? y.size() - kBlock : 0; i < y.size(); i++) lvl = std::max(lvl, std::fabs(y[i]));
            std::printf("  %6.2f s  preset %d %s, shape %d, output before it %.5f\n", b / kControlRate, lk.preset, kPresets[lk.preset].name, lk.shape, lvl);
            last_preset = lk.preset;
            last_shape = lk.shape;
        }
        lk.tick();
        float mix[kBlock] = {0}, out[kBlock];
        for (int i = 0; i < 3; i++) {
            v[i].render(note[i] < 0 ? 60.0f : (float)note[i], gate[i], vel[i], out);
            for (int s = 0; s < kBlock; s++) mix[s] += out[s];
        }
        y.insert(y.end(), mix, mix + kBlock);
    }
    const size_t fade = (size_t)(0.3f * kSampleRate);  // the file's end: 0.3 s fade, as render_plate
    for (size_t i = 0; i < fade; i++) y[y.size() - fade + i] *= (float)(fade - i) / (float)fade;
    std::vector<float> *chs[1] = {&y};
    tour_report(T, chs, 1);
    write_wav(path, y);
    std::printf("%s: %.1f s\n", path, y.size() / 48000.0);
    return 0;
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "freak.wav";
    if (argc > 2 && !strcmp(argv[2], "presets")) return presets(path);
    if (argc > 2 && !strcmp(argv[2], "tour")) return tour(path);
    Launchkey lk;
    lk.init();
    if (argc > 2) lk.shape = atoi(argv[2]);
    const float note = argc > 3 ? (float)atof(argv[3]) : 60.0f;
    lk.tick();

    static Voice v;  // static: Voice holds ~1 KB of oscillator state
    v.init();
    std::vector<float> y;
    const int blocks = (int)(1.5f * kControlRate);  // 1 s held, 0.5 s release
    int nan = 0, clip = 0;
    for (int k = 0; k < blocks; k++) {
        lk.tick();
        float out[kBlock];
        v.render(note, k < (int)kControlRate, 100.0f / 127.0f, out);
        for (int i = 0; i < kBlock; i++) {
            if (!std::isfinite(out[i])) { nan++; out[i] = 0; }
            if (std::fabs(out[i]) >= 0.999f) clip++;
            y.push_back(out[i]);
        }
    }
    double rms = 0;
    for (int i = 4800; i < 48000; i++) rms += y[i] * y[i];
    rms = std::sqrt(rms / (48000 - 4800));
    const double f0 = fundamental(&y[12000], 9600);
    const double expect = 440.0 * std::pow(2.0, (note - 69.0) / 12.0);
    printf("shape %d note %.1f: rms %.4f, NaN %d, clipped %d, fundamental %.1f Hz (expected %.1f)\n",
           lk.shape, note, rms, nan, clip, f0, expect);
    write_wav(path, y);
    return 0;
}
