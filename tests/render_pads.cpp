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
//   ./tests/render_pads out.wav tour
// A second demo, played: the knobs (the BUILD page rebuilding the sound under
// held chords), the profile, the faders and pads moving while it plays, every
// one a message the Launchkey sends (lib/pads_ctl.h), dry. The tables are
// rebuilt as the board's builder does, on a modelled clock (PadTourBuilder),
// 72 s. Scenes: 0:00 warm pad, chords: CUTOFF down and up, RESONANCE up; 0:11
// BANDWIDTH narrow (clear), then very wide (wind), each time under a held
// chord that morphs into the rebuilt sound; 0:26 BRIGHT up, then HARMONICS
// down to a few partials; 0:42 PROFILE (Track >) to CHOIR, then BELL with
// STRETCH and a struck envelope (an arpeggio from 0:53); 1:01 dark drone, a
// low chord: LFO>CUTOFF up, the TREMOLO pad. Printed: presets, builds and
// knob moves as they happen; per scene peak, rms, samples past +-1 (clamped
// in the WAV), non-finite samples, the click measure (tests/click_metric.h,
// both channels); every click flag over 4.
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


// The table builder as objects/pads_build.axo runs it (lib/pads_build_board.h:
// the latest request, the most-played octaves first, a newer request
// abandons the build after the table in hand, a buffer left alone for
// kPadRewriteMs after it stopped being the front one), on a modelled clock:
// each table is published kPadTourTableS after it was started. That is the
// README's board figure ("a table takes about 0.6 s to build while playing,
// the whole sound about 4 s"), assumed here, not measured; the tables
// themselves are the board's, built at once by the same code.
const double kPadTourTableS = 0.6;
struct PadTourBuilder {
    uint32_t done, gen;  // the generation last built in full; the one in hand
    int k;               // index in kPadOrder of the table in hand, -1: idle
    long ready_b;        // the block at which it is published
    long pub_b[kPadOct]; // when each octave was last published
    PadSpec sp;
    long tables;
    void init(uint32_t built) { done = built; k = -1; tables = 0; for (int o = 0; o < kPadOct; o++) pub_b[o] = -1000000; }
    void schedule(long b) {  // start table kPadOrder[k] now, or when its buffer is free
        const int o = kPadOrder[k];
        long s = b;
        const long free_b = pub_b[o] + (long)(kPadRewriteMs * 1e-3 * kControlRate);
        if (s < free_b) s = free_b;
        ready_b = s + tour_b(kPadTourTableS);
    }
    void step(long b, PadTables &T, const PadBus &bus) {
        if (k < 0) {
            if (bus.spec_gen == done) return;
            gen = pad_read_spec(bus, sp);
            k = 0;
            schedule(b);
            std::printf("  %6.2f s  build %u: profile %s, BW %d, BRIGHT %d, STRETCH %d, HARMONICS %d\n", b / kControlRate, gen,
                        kPadProfileNames[sp.profile], sp.bw, sp.bright, sp.stretch, sp.harmonics);
            return;
        }
        if (b < ready_b) return;
        const int o = kPadOrder[k], buf = pad_back(T, o);
        pad_build_table(sp, o, T.work, T.sintab, T.tab[buf][o], PadNoStop());
        pad_publish(T, o, buf);
        pub_b[o] = b;
        tables++;
        k++;
        if (bus.spec_gen != gen) { k = -1; return; }  // newer request: start again (next block)
        if (k == kPadOct) { done = gen; k = -1; std::printf("  %6.2f s  build %u complete\n", b / kControlRate, gen); return; }
        schedule(b);
    }
};

// The tour (see the header).
static int tour(const char *path) {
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
    static PadsCtl c;
    static PadVoice v[kPadVoices];
    static PadMix mix;
    c.init();
    c.tick();
    {   // the power-on sound, built in full before the tour starts (the patch has been running a while)
        PadSpec sp;
        pad_read_spec(pbus(), sp);
        for (int o = 0; o < kPadOct; o++) {
            const int b = pad_back(T, o);
            pad_build_table(sp, o, T.work, T.sintab, T.tab[b][o], PadNoStop());
            pad_publish(T, o, b);
        }
    }
    PadTourBuilder builder;
    builder.init(pbus().spec_gen);
    for (int i = 0; i < kPadVoices; i++) v[i].init((uint32_t)i + 1);
    mix.init();
    Tour Tr;  // (T is the tables)
    const int kTop[8] = {40, 41, 42, 43, 48, 49, 50, 51};  // top pads (presets); bottom: 36-39, 44-47

    // 1. warm pad (the power-on preset): chords; CUTOFF (fader 3, CC 73) down and
    // up, RESONANCE (fader 4) up
    double t0 = 0.0;
    Tr.scene(t0, "warm pad: chords, CUTOFF, RESONANCE");
    {
        static const int ch[4][5] = {{48, 55, 58, 62, 63}, {44, 51, 55, 58, 60}, {41, 48, 51, 56, 63}, {43, 50, 53, 58, 60}};  // Cm9, Abmaj9, Fm11, G7sus
        for (int k = 0; k < 4; k++) Tr.chord(t0 + 0.2 + 2.4 * k, 2.3, {ch[k][0], ch[k][1], ch[k][2], ch[k][3], ch[k][4]}, 92);
    }
    Tr.sweep(t0 + 0.8, t0 + 3.8, 0xB0, 73, 52);
    Tr.sweep(t0 + 3.0, t0 + 4.0, 0xB0, 74, 56);
    Tr.sweep(t0 + 4.5, t0 + 8.5, 0xB0, 73, 100);

    // 2. BANDWIDTH (BUILD knob 1, CC 41: pot mode 2) narrow, then very wide; each
    // time the board rebuilds the sound a quarter second after the knob rests and
    // the held chord morphs into it, the middle octaves first
    t0 = 11.0;
    Tr.scene(t0, "BANDWIDTH narrow, then wide: held chords morph");
    Tr.chord(t0, 7.0, {48, 55, 58, 63}, 92);
    Tr.sweep(t0 + 0.5, t0 + 1.3, 0xB0, 41, 12);
    Tr.chord(t0 + 7.2, 7.0, {46, 53, 58, 62}, 92);
    Tr.sweep(t0 + 7.6, t0 + 8.4, 0xB0, 41, 125);

    // 3. BRIGHT (BUILD knob 4) up, then HARMONICS (knob 8) down to a few partials
    t0 = 26.4;
    Tr.scene(t0, "BRIGHT up, then HARMONICS down");
    Tr.sweep(t0 - 1.2, t0 - 0.6, 0xB0, 41, 50);  // BANDWIDTH back to a choir's
    {
        static const int ch[4][4] = {{44, 51, 55, 60}, {46, 53, 58, 62}, {48, 55, 60, 63}, {43, 50, 55, 59}};  // Ab, Bb, Cm, G
        for (int k = 0; k < 4; k++) Tr.chord(t0 + 3.2 * k, 3.1, {ch[k][0], ch[k][1], ch[k][2], ch[k][3]}, 92);
    }
    Tr.sweep(t0 + 2.6, t0 + 3.4, 0xB0, 44, 108);
    // HARMONICS to 11. Until 2026-12-18 RESONANCE was SOUND knob 8 and left the knob at
    // 56: this sweep came through the pickup (hand 56 -> 6, aim 12) and its value stopped
    // at 11 on block 2971 of the sweep. Its length here (2986 blocks) puts the last step on
    // the same block, so the rebuild (a quarter second after the knob rests) starts as it
    // did and the demo stays the same (as the sweep back to 110 below, 1194 blocks)
    Tr.sweep(t0 + 8.0, t0 + 8.0 + 2986.0 / kControlRate, 0xB0, 48, 11);

    // 4. PROFILE (Track >) four times: CHOIR (HARMONICS back up, BRIGHT back to the
    // centre); then once more: BELL, STRETCH (knob 3) up, the amp envelope struck
    // (then pot mode 1, SOUND knobs 1 and 3 down: ATTACK, SUSTAIN, during the
    // last chord's release, which neither changes); the arpeggio waits for the bell's
    // C4 and C5 tables (published 1.2 s and 2.4 s after the request)
    t0 = 41.6;
    Tr.scene(t0, "PROFILE: CHOIR, then BELL with STRETCH");
    for (int k = 0; k < 4; k++) Tr.tbutton(t0 - 1.6 + 0.1 * k, 103);
    Tr.sweep(t0 - 1.5, t0 - 1.5 + 1194.0 / kControlRate, 0xB0, 48, 110);  // last step on block 1188, as before
    Tr.sweep(t0 - 1.5, t0 - 1.1, 0xB0, 44, 64);
    {
        static const int ch[3][4] = {{48, 55, 60, 63}, {44, 51, 56, 60}, {46, 53, 58, 62}};
        for (int k = 0; k < 3; k++) Tr.chord(t0 + 0.3 + 2.5 * k, 2.4, {ch[k][0], ch[k][1], ch[k][2], ch[k][3]}, 92);
    }
    Tr.tbutton(t0 + 7.9, 103);
    Tr.sweep(t0 + 8.0, t0 + 8.6, 0xB0, 43, 45);
    // the amp knobs share knobs 1 and 3 with BANDWIDTH and STRETCH: after them, on the SOUND page
    Tr.sweep(t0 + 8.8, t0 + 9.4, 0xB0, 21, 8);
    Tr.sweep(t0 + 8.8, t0 + 9.4, 0xB0, 23, 0);  // knob 3 left at STRETCH's 45: down to catch the value,
    Tr.sweep(t0 + 9.5, t0 + 9.8, 0xB0, 23, 40);  // then back to 40 (through the pickup it could not land on 40)
    {
        static const int arp[8] = {60, 67, 72, 75, 79, 75, 72, 67};
        for (int i = 0; i < 16; i++) Tr.note(t0 + 11.3 + 0.3 * i, 0.28, arp[i % 8] - (i >= 8 ? 5 : 0), i % 4 == 0 ? 110 : 90);
    }

    // 5. dark drone (top pad 8): a low chord; LFO>CUTOFF (fader 2) up; the
    // TREMOLO pad (bottom 7), its pressure up and back
    t0 = 61.2;
    Tr.scene(t0, "dark drone: LFO>CUTOFF, TREMOLO pad");
    Tr.pad(t0 - 2.0, 0.08, kTop[7], 100);
    Tr.chord(t0, 7.0, {36, 43, 51, 58}, 96);  // C2: its table comes third, 1.8 s after the request
    Tr.sweep(t0 + 1.5, t0 + 3.0, 0xB0, 72, 70);
    Tr.add(t0 + 4.0, 0x99, 46, 30);
    for (int k = 1; k <= 16; k++) Tr.add(t0 + 4.0 + 0.1 * k, 0xA9, 46, 30 + 5 * (k <= 8 ? k : 16 - k));
    Tr.add(t0 + 5.8, 0x99, 46, 0);
    const double end = t0 + 11.0;  // the release is 4 s: most of it, then the file's fade
    Tr.sort();

    auto send = [&](uint8_t s, uint8_t d1, uint8_t d2) { c.midi(s, d1, d2); };
    // the control as PadsCtl holds it (pickup per value: kPdPanelKnob,
    // kPdPanelFader); a knob of another page re-anchors when its first CC switches the page
    auto state = [&](uint8_t s, uint8_t num) -> TourState {
        TourState t = {0, 0, true, -1, 0};
        if (s != 0xB0) return t;
        const int pc = pot_cc(num);
        if (pc >= 0) {
            const int k = pc & 7, p = pc >> 3, id = kPdPanelKnob[p][k];
            t.value = c.val(id);
            t.phys = c.phys_known[k] ? c.phys[k] : t.value;
            if (p != c.page) { t.follows = !c.phys_known[k] || std::abs(c.phys[k] - t.value) <= 2; t.anchor = c.phys_known[k] ? c.phys[k] : -1; t.aval = t.value; }
            else { t.follows = c.picked[id]; t.anchor = c.anchor_phys[id]; t.aval = c.anchor_val[id]; }
        } else if (num >= 71 && num <= 79) {
            const int f = num - 71, id = kPdPanelFader[f];
            t.value = c.val(id);
            t.phys = c.fphys_known[f] ? c.fphys[f] : t.value;
            t.follows = c.picked[id]; t.anchor = c.anchor_phys[id]; t.aval = c.anchor_val[id];
        }
        return t;
    };
    std::vector<float> L, R;
    const long nb = tour_b(end);
    size_t next = 0;
    int last_preset = c.preset, last_profile = c.profile;
    for (long blk = 0; blk < nb; blk++) {
        Tr.block(blk, next, send, state);
        c.tick();
        if (c.preset != last_preset || c.profile != last_profile) {
            std::printf("  %6.2f s  preset %d %s, profile %s\n", blk / kControlRate, c.preset + 1, kPdPresets[c.preset].name, kPadProfileNames[c.profile]);
            last_preset = c.preset;
            last_profile = c.profile;
        }
        builder.step(blk, T, pbus());
        const PadBus &B = pbus();
        float bl[kBlock] = {0}, br[kBlock] = {0};
        int fades = 0;  // as objects/pads_voices.axo
        for (int i = 0; i < kPadVoices; i++) fades += v[i].xf > 0;
        for (int i = 0; i < kPadVoices; i++) {
            v[i].note = B.note[i]; v[i].gate = B.gate[i]; v[i].trig = B.trig[i]; v[i].vel = B.vel[i];
            v[i].render(B.P, T, bl, br, &fades);
        }
        mix.process(B.hpf_hz, bl, br);
        L.insert(L.end(), bl, bl + kBlock);
        R.insert(R.end(), br, br + kBlock);
    }
    std::printf("tables built during the tour: %ld\n", builder.tables);
    const size_t fade = (size_t)(0.3f * kSampleRate);  // the file's end: 0.3 s fade, as render_plate
    for (size_t i = 0; i < fade; i++) {
        const float g = (float)(fade - i) / (float)fade;
        L[L.size() - fade + i] *= g;
        R[R.size() - fade + i] *= g;
    }
    std::vector<float> *chs[2] = {&L, &R};
    tour_report(Tr, chs, 2);
    write_wav2(path, L, R);
    std::printf("%s: %.1f s\n", path, L.size() / kSampleRate);
    return 0;
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "pads.wav";
    if (argc > 2 && !std::strcmp(argv[2], "tour")) return tour(path);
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
