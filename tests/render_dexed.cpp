// Host renderer for the dexed patch: the eight favourite voices (top pads)
// through the same controller and voice code as the board
// (lib/dexed_ctl.h, lib/dexed_voices.h: the power-on engine, the DC
// blocker, filter and gain), dry (no delay or reverb). One mono WAV with
// every preset in turn, a phrase each:
//   make render_dexed && ./tests/render_dexed out.wav
// The phrase: Fm9 for 1.5 s, Bb13 for 1.5 s, then E flat, F, G as a line
// over it, all released at 4.2 s; 1 s of tail. Printed per preset: peak, rms.
//   ./tests/render_dexed out.wav tour
// A second demo, played (run from the repo root: it loads the four
// cartridges of objects/dexed_syx, as the board loads them from the card):
// cartridge voices the preset demo does not reach, and the controls moving
// while they play, every one a message the Launchkey sends (lib/dexed_ctl.h),
// dry, 57 s. Scenes: 0:00 WURLIZER 1 (E-PIANOS, group 2) comping with a bass
// and a line; 0:11 'Rhodes!!! (E-PIANOS 2) with BRIGHT up and down; 0:22
// PROPHET 5 (POLY BRASS) stabs, then the carriers' ATTACK and RELEASE knobs
// up for swells; 0:34 a bass line on SYN.BASS 1 (FM BASSES), then the
// modulators' DECAY knob and BRIGHT up; 0:45 Prophet 8 (POLY BRASS) chords
// under the output filter (RESONANCE up on the sounding chord, CUTOFF down
// and up again). Printed: the voices and knob moves as they happen; per
// scene peak, rms, samples past +-1 (clamped in the WAV), non-finite
// samples, the click measure (tests/click_metric.h); every click flag over 4.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <vector>

#include "click_metric.h"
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

// The tour (see the header). Beats at 96 BPM.
static uint8_t g_carts[4][4096];
static int tour(const char *path) {
    static const char *const files[4] = {"objects/dexed_syx/1_epiano.syx", "objects/dexed_syx/2_rhodes.syx",
                                         "objects/dexed_syx/3_proph.syx", "objects/dexed_syx/4_bass.syx"};
    for (int c = 0; c < 4; c++) {  // as tests/test_dexed.cpp: a DX7 32-voice dump, its 4096 data bytes
        uint8_t f[4104];
        FILE *fp = std::fopen(files[c], "rb");
        if (!fp) { std::perror(files[c]); return 1; }
        const size_t got = std::fread(f, 1, sizeof f, fp);
        std::fclose(fp);
        if (got != sizeof f || f[0] != 0xF0 || f[1] != 0x43 || f[3] != 0x09 || f[4103] != 0xF7) {
            std::fprintf(stderr, "%s: not a DX7 32-voice dump\n", files[c]);
            return 1;
        }
        std::memcpy(g_carts[c], f + 6, 4096);
    }
    DxLibrary &l = dxlib();
    l.carts = &g_carts[0][0];
    l.count = 4;

    static DexedVoices dv;
    static DexedCtl c;
    dv.init();
    c.init();
    c.tick();
    Tour T;
    const double q = 60.0 / 96.0;  // a beat
    // pads (Drum mode): bottom 5-8 = notes 44-47 (cartridge 1-4), top 1-8 = 40-43, 48-51
    const int kTop[8] = {40, 41, 42, 43, 48, 49, 50, 51};

    // 1. WURLIZER 1: cartridge 1 (bottom pad 5), GROUP + (the lower button right of the pads): group 2, pad 1
    double t0 = 0.0;
    T.scene(t0, "WURLIZER 1 (E-PIANOS): comping, bass, a line");
    T.pad(t0, 0.08, 44, 100);
    T.tbutton(t0 + 0.03, 105);
    {
        const double s = t0 + 0.3;
        static const int ch[4][3] = {{53, 60, 64}, {53, 59, 64}, {52, 59, 62}, {55, 61, 65}};  // Dm9, G13, Cmaj9, A7(b13)
        static const int bass[4] = {38, 43, 36, 33};
        for (int bar = 0; bar < 4; bar++) {
            const double b = s + 4 * q * bar;
            T.note(b, 3.0 * q, bass[bar], 84);
            for (int k = 0; k < 3; k++) { T.note(b, 0.9 * q, ch[bar][k], 70); T.note(b + 1.5 * q, 1.3 * q, ch[bar][k], 66); }
        }
        struct M { double beat, dur; int n; };
        static const M mel[] = {{1.5, 0.5, 76}, {2.0, 0.5, 74}, {2.5, 0.5, 72}, {4.0, 1.4, 71}, {5.5, 0.5, 74}, {6.0, 1.0, 77},
                                {8.0, 1.9, 76}, {10.0, 0.5, 79}, {10.5, 0.5, 74}, {12.0, 1.4, 73}, {13.5, 0.5, 76}, {14.0, 0.5, 77}, {14.5, 1.4, 76}};
        for (const M &m : mel) T.note(s + m.beat * q, m.dur * q, m.n, 88);
    }

    // 2. 'Rhodes!!!: cartridge 2 (bottom pad 6), a vamp under BRIGHT (fader 5, CC 75)
    t0 = 10.8;
    T.scene(t0, "'Rhodes!!! (E-PIANOS 2): BRIGHT up, then down");
    T.pad(t0 - 0.2, 0.08, 45, 100);
    for (int rep = 0; rep < 4; rep++) {
        const double b = t0 + 4 * q * rep;
        const bool am = (rep & 1) == 0;
        T.note(b, 1.0 * q, am ? 45 : 38, 90);
        T.note(b + 2.5 * q, 0.5 * q, am ? 45 : 38, 80);
        static const int A[4] = {55, 60, 64, 71}, D[4] = {54, 60, 64, 69};  // Am9, D9
        for (int k = 0; k < 4; k++) {
            const int n = am ? A[k] : D[k];
            T.note(b, 0.4 * q, n, 82);
            T.note(b + 1.5 * q, 0.4 * q, n, 74);
            T.note(b + 3.0 * q, 0.9 * q, n, 78);
        }
    }
    T.sweep(t0 + 0.5, t0 + 4.5, 0xB0, 75, 127);
    T.sweep(t0 + 5.3, t0 + 8.8, 0xB0, 75, 20);
    T.sweep(t0 + 9.2, t0 + 9.9, 0xB0, 75, 64);

    // 3. POLY BRASS: cartridge 3 (bottom pad 7), pad 3 = PROPHET 5. Stabs, then
    // the carriers' ATTACK (SOUND knob 1, CC 21) and RELEASE (knob 4, CC 24) up: swells
    t0 = 21.6;
    T.scene(t0, "PROPHET 5 (POLY BRASS): stabs, then ATTACK, RELEASE up");
    T.pad(t0 - 0.3, 0.08, 46, 100);
    T.pad(t0 - 0.2, 0.08, kTop[2], 100);
    for (int bar = 0; bar < 2; bar++) {
        const double b = t0 + 4 * q * bar;
        static const int F[3] = {57, 60, 65}, Eb[3] = {55, 58, 63};
        const int *cv = bar == 0 ? F : Eb;
        static const double hit[4] = {0.0, 1.5, 2.5, 3.5}, len[4] = {0.35, 0.3, 0.3, 0.45};
        for (int h = 0; h < 4; h++) T.chord(b + hit[h] * q, len[h] * q, {cv[0], cv[1], cv[2]}, 96);
        T.note(b, 2.0 * q, bar == 0 ? 41 : 39, 90);
    }
    T.sweep(t0 + 5.1, t0 + 6.3, 0xB0, 21, 118);
    T.sweep(t0 + 5.1, t0 + 6.3, 0xB0, 24, 80);
    T.chord(t0 + 6.4, 2.2, {49, 56, 60, 65}, 96);  // D flat (add 9 on top): its tail rings 3.4 s
    T.chord(t0 + 8.6, 2.2, {51, 58, 63, 67}, 96);  // E flat: 8 notes on 6 voices, two loud ones fade out (2 ms) first
    // RELEASE down while this chord is held (msfa re-voices held notes only; a
    // released one keeps its rate): a shorter tail
    T.sweep(t0 + 9.4, t0 + 9.8, 0xB0, 24, 50);

    // 4. FM BASSES: cartridge 4 (bottom pad 8), group 4 of it (GROUP + 3 times), pad 3 = SYN.BASS 1.
    // A bass line, then the modulators' DECAY (SOUND knob 6, CC 26) up and BRIGHT (fader 5, CC 75) up.
    // The voice transposes two octaves down: the keys play E4 for E2. (FEEDBACK
    // acts from the next note since 2026-12-05; this scene leaves it.)
    t0 = 34.4;
    T.scene(t0, "SYN.BASS 1 (FM BASSES): a line, then DECAY, BRIGHT up");
    T.pad(t0 - 0.5, 0.08, 47, 100);
    for (int k = 0; k < 3; k++) T.tbutton(t0 - 0.42 + 0.08 * k, 105);
    T.pad(t0 - 0.12, 0.08, kTop[2], 100);
    {
        const double s16 = q / 4;
        struct S { int step, len, n; };
        static const S A[] = {{0, 2, 40}, {3, 1, 52}, {4, 1, 40}, {6, 1, 43}, {7, 2, 45}, {10, 1, 52}, {11, 1, 50}, {12, 2, 47}, {14, 1, 45}, {15, 1, 43}};
        static const S B[] = {{0, 2, 36}, {3, 1, 48}, {4, 1, 36}, {6, 2, 38}, {8, 1, 38}, {10, 1, 50}, {11, 2, 47}, {14, 1, 45}, {15, 1, 47}};
        for (int bar = 0; bar < 4; bar++) {
            const double b = t0 + 4 * q * bar;
            const S *p = (bar & 1) ? B : A;
            const int np = (bar & 1) ? (int)(sizeof B / sizeof B[0]) : (int)(sizeof A / sizeof A[0]);
            for (int i = 0; i < np; i++) T.note(b + p[i].step * s16, (p[i].len - 0.2) * s16, p[i].n + 24, i == 0 ? 112 : 96);
        }
    }
    T.sweep(t0 + 5.0, t0 + 6.5, 0xB0, 26, 108);
    T.sweep(t0 + 7.4, t0 + 8.6, 0xB0, 75, 100);

    // 5. POLY BRASS again (bottom pad 7, pad 2 = Prophet 8): chords under the output
    // filter, RESONANCE (fader 4, CC 74) up, CUTOFF (fader 3, CC 73) down and up
    t0 = 45.0;
    T.scene(t0, "Prophet 8 (POLY BRASS): RESONANCE up, CUTOFF down, up");
    T.pad(t0 - 0.3, 0.08, 46, 100);
    T.pad(t0 - 0.2, 0.08, kTop[1], 100);
    {
        static const int ch[4][5] = {{36, 51, 55, 58, 62}, {32, 51, 55, 60, 63}, {29, 48, 51, 55, 60}, {31, 50, 53, 55, 60}};  // Cm9, Abmaj7, Fm9, G7sus
        for (int k = 0; k < 4; k++) {
            const double b = t0 + 2.4 * k;
            T.chord(b, 2.3, {ch[k][0], ch[k][1], ch[k][2], ch[k][3], ch[k][4]}, 92);
        }
    }
    T.sweep(t0 + 0.4, t0 + 1.6, 0xB0, 74, 76);  // RESONANCE off 0 brings the filter in (crossfaded, 5 ms)
    T.sweep(t0 + 0.8, t0 + 4.8, 0xB0, 73, 46);
    T.sweep(t0 + 5.2, t0 + 9.0, 0xB0, 73, 118);
    const double end = t0 + 12.0;
    T.sort();

    auto send = [&](uint8_t s, uint8_t d1, uint8_t d2) { c.midi(s, d1, d2); };
    // the control as DexedCtl holds it (pickup per value: kDxPanelKnob,
    // kDxPanelFader); a knob of the other page re-anchors when its first CC switches the page
    auto state = [&](uint8_t s, uint8_t num) -> TourState {
        TourState t = {0, 0, true, -1, 0};
        if (s != 0xB0) return t;
        const int pc = pot_cc(num);
        if (pc >= 0) {
            const int k = pc & 7, g = (pc >> 3) == POT_SOUND ? DXPAGE_SOUND : DXPAGE_FX, id = kDxPanelKnob[g][k];
            t.value = c.val(id);
            t.phys = c.phys_known[k] ? c.phys[k] : t.value;
            if (g != c.page) { t.follows = !c.phys_known[k] || std::abs(c.phys[k] - t.value) <= 2; t.anchor = c.phys_known[k] ? c.phys[k] : -1; t.aval = t.value; }
            else { t.follows = c.picked[id]; t.anchor = c.anchor_phys[id]; t.aval = c.anchor_val[id]; }
        } else if (num >= 71 && num <= 79) {
            const int f = num - 71, id = kDxPanelFader[f];
            t.value = c.val(id);
            t.phys = c.fphys_known[f] ? c.fphys[f] : t.value;
            t.follows = c.picked[id]; t.anchor = c.anchor_phys[id]; t.aval = c.anchor_val[id];
        }
        return t;
    };
    std::vector<float> y;
    const long nb = tour_b(end);
    size_t next = 0;
    int last_preset = -1;
    for (long b = 0; b < nb; b++) {
        T.block(b, next, send, state);
        if (c.preset != last_preset) {
            // a voice selected while a note rings re-voices the note at once: say how loud the last block was
            float lvl = 0.0f;
            for (size_t i = y.size() >= (size_t)kBlock ? y.size() - kBlock : 0; i < y.size(); i++) lvl = std::max(lvl, std::fabs(y[i]));
            const uint8_t *v = dx_voice_packed(dxlib(), c.preset);
            std::printf("  %6.2f s  voice %d: %.10s (transpose %+d), output before it %.5f\n", b / kControlRate, c.preset,
                        (const char *)v + 118, (int)v[117] - 24, lvl);
            last_preset = c.preset;
        }
        c.tick();
        float out[kBlock];
        dv.block(dxbus(), out);
        y.insert(y.end(), out, out + kBlock);
    }
    const size_t fade = (size_t)(0.3f * kSampleRate);  // the file's end: 0.3 s fade, as render_plate
    for (size_t i = 0; i < fade; i++) y[y.size() - fade + i] *= (float)(fade - i) / (float)fade;
    std::vector<float> *chs[1] = {&y};
    tour_report(T, chs, 1);
    write_wav(path, y);
    std::printf("%s: %.1f s\n", path, y.size() / kSampleRate);
    return 0;
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "dexed.wav";
    if (argc > 2 && !std::strcmp(argv[2], "tour")) return tour(path);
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
