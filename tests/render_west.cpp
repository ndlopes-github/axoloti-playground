// Host renderer for the westcoast patch: every preset in turn through the
// same controller, voices and mixer code as the board (lib/west_ctl.h,
// lib/west_voice.h, the k-rate code of objects/west_voices.axo with the
// shared drift; voices at 96 kHz, one half-band decimator), dry (no delay or
// reverb). One mono WAV:
//   make render_west && ./tests/render_west out.wav
// The phrase per preset: C3 E flat3 G3 B flat3 C4, 0.35 s apart (each held
// 0.3 s), then C3 and G3 held for 1.2 s; 1.2 s of tail. Printed per preset:
// peak, rms.
//   ./tests/render_west out.wav tour
// A second demo, played: the controls moving while the presets play, every
// one a message the Launchkey sends (lib/west_ctl.h), the voices as
// objects/west_voices.axo runs them (WestVoicesObj), dry, 73 s. Scenes:
// 0:00 folded lead: TIMBRE (the fold) up and down, SYMMETRY down and up, over
// a line; 0:11 bell, an arpeggio: RATIO moving free (inharmonic), then RATIO
// SNAP on and RATIO up through the simple ratios, FM up; 0:22 marimba: the
// gate struck by each key, DECAY longer; 0:32 PING off and FUNC MODE to CYCLE:
// the function pulses the gate, FALL longer then shorter, FUNC>TIMBRE up;
// 0:42 uncertain plonk: one figure again and again, UNCERTAINTY off then full,
// the RANDOM pad; 0:52 low thump: a bass line, the FOLD and FM pads pressed
// harder and softer; 1:02 metal drone held (HOLD): TIMBRE up, LPG BIAS open
// and back, the volume down to the end. The volume fader evens the scenes
// out (each move in a quiet moment). Printed: the presets and knob moves as
// they happen; per scene peak, rms, samples past +-1 (clamped in the WAV),
// non-finite samples, the click measure (tests/click_metric.h); every click
// flag over 4.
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


// objects/west_voices.axo's code, as the board runs it: per block the voices
// take the bus, the shared drift and the STRIKE and RANDOM pads, then the
// sum at 96 kHz goes through the decimator. (wtab() is filled once, by main.)
struct WestVoicesObj {
    WestVoice v[kWVoices];
    WestMix mix;
    WestDrift drift;
    uint32_t restrike_seen, reroll_seen;
    void init() {
        for (int i = 0; i < kWVoices; i++) v[i].init((uint32_t)i + 1);
        mix.init();
        drift.init();
        restrike_seen = wbus().restrike;
        reroll_seen = wbus().reroll;
    }
    void block(float *o) {
        WestBus &B = wbus();
        const bool restrike = B.restrike != restrike_seen, reroll = B.reroll != reroll_seen;
        restrike_seen = B.restrike;
        reroll_seen = B.reroll;
        const float d = drift.tick(B.drift_hz);
        float o96[2 * kBlock] = {0};
        for (int i = 0; i < kWVoices; i++) {
            WestVoice &w = v[i];
            w.note = B.note[i];
            w.gate = B.gate[i];
            w.trig = B.trig[i];
            if (w.trig != w.trig_seen) w.vel = B.vel[i];
            if (restrike && w.gate) { w.strike = kWStrike; w.vel = B.strike_vel; }
            if (reroll && w.gate) w.rnd = w.rng.uni();
            w.render(B.P, d, o96);
        }
        mix.process(o96, o);
    }
};

// The tour (see the header). Beats at 100 BPM.
static int tour(const char *path) {
    static WestCtl c;
    c.init();
    static WestVoicesObj vo;
    vo.init();
    Tour T;
    const double q = 0.6;  // a beat
    // pads (Drum mode): top 1-8 = notes 40-43, 48-51 (presets); bottom 1-4 = 36-39 (FOLD, FM, STRIKE, RANDOM)
    const int kTop[8] = {40, 41, 42, 43, 48, 49, 50, 51};

    // 1. folded lead (top pad 4): a line under TIMBRE (fader 4, CC 74) and SYMMETRY (fader 5, CC 75)
    double t0 = 0.0;
    T.scene(t0, "folded lead: TIMBRE and SYMMETRY faders");
    T.pad(t0, 0.08, kTop[3], 100);
    {
        const double s = t0 + 0.3;
        struct M { double beat, dur; int n; };
        static const M mel[] = {{0, 1, 55}, {1, 1, 60}, {2, 1, 62}, {3, 1, 63}, {4, 1, 62}, {5, 0.5, 60}, {5.5, 0.5, 58}, {6, 2, 60},
                                {8, 1, 67}, {9, 1, 65}, {10, 1, 63}, {11, 1, 62}, {12, 0.5, 63}, {12.5, 0.5, 62}, {13, 3, 60}};
        for (const M &m : mel) T.note(s + m.beat * q, m.dur * q * 0.95, m.n, 96);
    }
    T.sweep(t0 + 1.0, t0 + 4.0, 0xB0, 74, 118);
    T.sweep(t0 + 4.5, t0 + 8.0, 0xB0, 74, 25);
    T.sweep(t0 + 2.0, t0 + 4.2, 0xB0, 75, 20);
    T.sweep(t0 + 5.0, t0 + 8.5, 0xB0, 75, 110);

    // 2. bell (top pad 3): an arpeggio; RATIO (fader 1, CC 71) free, then RATIO SNAP
    // (button 2) on and RATIO up through the simple ratios; FM (fader 2, CC 72) up
    t0 = 11.0;
    T.scene(t0, "bell: RATIO free, then RATIO SNAP; FM up");
    T.sweep(t0 - 0.7, t0 - 0.4, 0xB0, 79, 127);  // VOL (fader 9) up: the bell and the marimba are quieter
    T.pad(t0 - 0.2, 0.08, kTop[2], 100);
    {
        static const int arp[8] = {48, 55, 63, 67, 70, 67, 63, 55};
        for (int i = 0; i < 32; i++) T.note(t0 + 0.3 * i, 0.25, arp[i % 8] + (i >= 16 ? 5 : 0), i % 4 == 0 ? 104 : 84);
    }
    T.sweep(t0 + 0.8, t0 + 4.2, 0xB0, 71, 70);
    T.fbutton(t0 + 4.8, 2);
    T.sweep(t0 + 5.0, t0 + 8.5, 0xB0, 71, 112);
    T.sweep(t0 + 6.0, t0 + 9.0, 0xB0, 72, 100);

    // 3. marimba (top pad 2): the gate struck by each key; DECAY (fader 8, CC 78) longer
    t0 = 21.6;
    T.scene(t0, "marimba: struck gate, DECAY longer");
    T.pad(t0 - 0.2, 0.08, kTop[1], 100);
    {
        struct M { double beat; int n; };
        static const M mel[] = {{0, 60}, {0.5, 67}, {1, 72}, {1.5, 70}, {2, 67}, {2.5, 63}, {3, 65}, {3.5, 67},
                                {4, 60}, {4.5, 63}, {5, 67}, {5.5, 72}, {6, 75}, {6.5, 74}, {7, 72}, {7.5, 70}};
        for (int rep = 0; rep < 2; rep++)
            for (const M &m : mel) T.note(t0 + (8 * rep + m.beat) * q, 0.2, m.n - (rep ? 5 : 0), 100);
    }
    T.sweep(t0 + 3.0, t0 + 6.5, 0xB0, 78, 108);

    // 4. still marimba: PING (button 7) off, so the function opens the gate;
    // FUNC MODE (button 3) twice: CYCLE, a pulse while a key is down; FALL
    // (fader 7, CC 77) longer, then shorter; FUNC>TIMBRE (knob 3, CC 23) up
    t0 = 32.0;
    T.scene(t0, "PING off, FUNC MODE CYCLE: FALL, FUNC>TIMBRE");
    T.sweep(t0 - 0.6, t0 - 0.4, 0xB0, 78, 72);  // DECAY back (the gate follows the function now)
    T.sweep(t0 - 0.7, t0 - 0.3, 0xB0, 79, 95);   // VOL down: the open gate is louder
    T.fbutton(t0 - 0.3, 7);
    T.fbutton(t0 - 0.25, 3);
    T.fbutton(t0 - 0.2, 3);
    T.chord(t0, 2.3, {48, 55}, 100);
    T.chord(t0 + 2.4, 2.3, {51, 58}, 100);
    T.chord(t0 + 4.8, 2.3, {53, 60}, 100);
    T.chord(t0 + 7.2, 2.3, {55, 62}, 100);
    T.sweep(t0 + 0.5, t0 + 3.5, 0xB0, 77, 95);
    T.sweep(t0 + 5.0, t0 + 8.0, 0xB0, 77, 55);
    T.sweep(t0 + 2.4, t0 + 5.0, 0xB0, 23, 70);

    // 5. uncertain plonk (top pad 7): one figure again and again; UNCERTAINTY (knob 5,
    // CC 25) up; the RANDOM pad (bottom 4) on held notes
    t0 = 42.4;
    T.scene(t0, "uncertain plonk: UNCERTAINTY, RANDOM pad");
    T.sweep(t0 - 0.7, t0 - 0.4, 0xB0, 79, 127);
    T.pad(t0 - 0.2, 0.08, kTop[6], 100);
    {
        static const int fig[6] = {60, 63, 67, 60, 70, 67};
        for (int i = 0; i < 24; i++) T.note(t0 + 0.3 * i, 0.22, fig[i % 6], 96);
        T.chord(t0 + 7.4, 1.0, {48, 55}, 100);
    }
    T.sweep(t0 + 1.0, t0 + 2.5, 0xB0, 25, 0);
    T.sweep(t0 + 3.6, t0 + 6.0, 0xB0, 25, 127);
    T.pad(t0 + 7.6, 0.08, 39, 100);
    T.pad(t0 + 7.9, 0.08, 39, 100);

    // 6. low thump (top pad 8): a bass line; the FOLD pad (bottom 1) and the FM pad
    // (bottom 2) held, their pressure rising and falling
    t0 = 51.6;
    T.scene(t0, "low thump: bass line, FOLD and FM pads");
    T.pad(t0 - 0.2, 0.08, kTop[7], 100);
    {
        struct S { int step, n; };
        static const S line[] = {{0, 36}, {3, 36}, {6, 43}, {8, 46}, {10, 36}, {11, 48}, {14, 43}};
        for (int bar = 0; bar < 4; bar++)
            for (const S &s : line) T.note(t0 + (4 * bar + s.step * 0.25) * q, 0.12, s.n + (bar == 3 ? 3 : 0), 110);
    }
    T.add(t0 + 2.4, 0x99, 36, 40);  // FOLD: strike, then pressure up and down
    for (int k = 1; k <= 20; k++) T.add(t0 + 2.4 + 0.1 * k, 0xA9, 36, 40 + 4 * (k <= 10 ? k : 20 - k));
    T.add(t0 + 4.6, 0x99, 36, 0);
    T.add(t0 + 6.0, 0x99, 37, 50);  // FM
    for (int k = 1; k <= 20; k++) T.add(t0 + 6.0 + 0.1 * k, 0xA9, 37, 50 + 3 * (k <= 10 ? k : 20 - k));
    T.add(t0 + 8.2, 0x99, 37, 0);

    // 7. metal drone (top pad 6), HOLD (Play): a chord held; TIMBRE up and LPG BIAS
    // (knob 7, CC 27) open; HOLD off, the gate closes
    t0 = 62.0;
    T.scene(t0, "metal drone: HOLD, TIMBRE, LPG BIAS");
    T.sweep(t0 - 0.7, t0 - 0.4, 0xB0, 79, 72);
    T.pad(t0 - 0.2, 0.08, kTop[5], 100);
    T.tbutton(t0, 115);
    T.chord(t0 + 0.1, 0.4, {36, 43, 51}, 100);
    T.sweep(t0 + 1.0, t0 + 4.0, 0xB0, 74, 115);
    T.sweep(t0 + 3.0, t0 + 5.5, 0xB0, 27, 90);
    T.sweep(t0 + 6.0, t0 + 7.5, 0xB0, 27, 30);
    T.tbutton(t0 + 8.0, 115);
    T.sweep(t0 + 8.6, t0 + 10.4, 0xB0, 79, 0);  // VOL down to the end: in LP mode with LPG BIAS the gate never closes fully
    const double end = t0 + 11.0;
    T.sort();

    auto send = [&](uint8_t s, uint8_t d1, uint8_t d2) { c.midi(s, d1, d2); };
    // the control as WestCtl holds it (one knob page)
    auto state = [&](uint8_t s, uint8_t num) -> TourState {
        TourState t = {0, 0, true, -1, 0};
        if (s != 0xB0) return t;
        const int pc = pot_cc(num);
        if (pc >= 0) {
            const int k = pc & 7;
            t.value = c.knob[k];
            t.phys = c.phys_known[k] ? c.phys[k] : t.value;
            t.follows = c.picked[k]; t.anchor = c.anchor_phys[k]; t.aval = c.anchor_val[k];
        } else if (num >= 71 && num <= 79) {
            const int f = num - 71;
            t.value = c.fader[f];
            t.phys = c.fphys_known[f] ? c.fphys[f] : t.value;
            t.follows = c.fpicked[f]; t.anchor = c.fanchor_phys[f]; t.aval = c.fanchor_val[f];
        }
        return t;
    };
    std::vector<float> y;
    const long nb = tour_b(end);
    size_t next = 0;
    int last_preset = -1;
    for (long b = 0; b < nb; b++) {
        T.block(b, next, send, state);
        c.tick();
        if (c.preset != last_preset) {
            float lvl = 0.0f;
            for (size_t i = y.size() >= (size_t)kBlock ? y.size() - kBlock : 0; i < y.size(); i++) lvl = std::max(lvl, std::fabs(y[i]));
            std::printf("  %6.2f s  preset %d %s, output before it %.5f\n", b / kControlRate, c.preset + 1, kWPresets[c.preset].name, lvl);
            last_preset = c.preset;
        }
        float o[kBlock];
        vo.block(o);
        y.insert(y.end(), o, o + kBlock);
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
    const char *path = argc > 1 ? argv[1] : "westcoast.wav";
    wtab().init();
    if (argc > 2 && !std::strcmp(argv[2], "tour")) return tour(path);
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
        static WestVoicesObj vo;
        vo.init();
        const size_t from = all.size();
        size_t next = 0;
        for (long b = 0; b < per; b++) {
            const float t = (float)b / kControlRate;
            while (next < phrase.size() && phrase[next].t <= t) { c.midi(phrase[next].s, phrase[next].n, phrase[next].v); next++; }
            c.tick();
            float o[kBlock];
            vo.block(o);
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
