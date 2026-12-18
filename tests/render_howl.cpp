// Host renderer for the howl patch as it plays: every preset in turn
// through the same controller and network as the board (lib/howl_ctl.h,
// lib/howl_net.h; the code of objects/howl_net.axo), dry (the patch's
// delay is not rendered: the demos are dry). One stereo WAV:
//   make render_howl && ./tests/render_howl out.wav
//   ./tests/render_howl out.wav tour   (a scripted performance instead, below)
// Per preset, 8 s: the network on its own for 0.3 s (the droning presets
// already sing), then a gesture C3 G3 E flat4 held for 3 s, F3 C4 A flat4
// for 3 s, released, and the tail. The network sets three notes per
// gesture, so the usual demo chords become three-note ones. Each section
// fades in over 0.15 s and out over 0.6 s, so the presets do not cut into
// each other. Printed per preset: peak, rms.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <initializer_list>
#include <map>
#include <utility>
#include <vector>

#include "../lib/howl_ctl.h"
#include "click_metric.h"

using namespace freak;

static float g_mem[kHCh * kHLen];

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

// ------------------------------------------------------------------ the tour
// A scripted performance in which every scene is a real control: the
// script sends what the Launchkey sends (lib/howl_ctl.h, the cheat
// sheet) into the controller's own MIDI handler. Knobs and faders move as
// a hand turns them, one CC per value step, under the controller's scaled
// pickup; buttons, transport, pads with pressure, wheels and keys are the
// messages the panel sends.
struct TMsg { uint8_t s, d1, d2; };

// The physical control that moves value id (HV_*; the panel of
// lib/howl_ctl.h, kHPanelKnob and kHPanelFader): a fader, or knob k of page.
struct HCtl { bool fader; int page, k; };
static HCtl h_control(int id) {
    for (int f = 0; f < NUM_HF; f++)
        if (kHPanelFader[f] == id) return HCtl{true, 0, f};
    for (int g = 0; g < NUM_HPAGES; g++)
        for (int k = 0; k < 8; k++)
            if (kHPanelKnob[g][k] == id) return HCtl{false, g, k};
    return HCtl{true, 0, -1};
}
static uint8_t h_value(const HowlCtl &c, int id) { return id < HV_FADER ? c.knob[id >> 3][id & 7] : c.fader[id - HV_FADER]; }

// The CC values a hand sends to bring value id from where it is to target,
// on the control that moves it, from the controller's live pickup state
// (per value): it starts at the control's physical position if the
// controller has seen it (else at the value, so it picks up at once) and
// steps through Launchkey::follow until the value reaches or passes the
// target. The first CC of another pot mode switches the page (set_page
// re-anchors its knobs): mirrored here.
template <class C>
static std::vector<uint8_t> tour_hand(const C &c, int id, int target) {
    const HCtl h = h_control(id);
    uint8_t val = h_value(c, id), aval = c.anchor_val[id];
    bool picked = c.picked[id];
    int16_t anchor = c.anchor_phys[id];
    int p;
    if (h.fader) {
        p = c.fphys_known[h.k] ? c.fphys[h.k] : val;
    } else {
        if (h.page != c.page) {
            const int d = (int)c.phys[h.k] - (int)val;
            picked = c.phys_known[h.k] && d >= -2 && d <= 2;
            anchor = c.phys_known[h.k] ? (int16_t)c.phys[h.k] : (int16_t)-1;
            aval = val;
        }
        p = c.phys_known[h.k] ? c.phys[h.k] : val;
    }
    std::vector<uint8_t> path;
    const int dir = target > val ? 1 : -1;
    while (val != target && p + dir >= 0 && p + dir <= 127) {
        p += dir;
        Launchkey::follow(val, picked, anchor, aval, (uint8_t)p);
        path.push_back((uint8_t)p);
        if ((dir > 0 && val >= target) || (dir < 0 && val <= target)) break;
    }
    return path;
}

template <class C>
struct Tour {
    struct Ramp { double t0, t1; int id, target; };  // id: the value (HV_*)
    std::vector<Ramp> ramps, live;
    size_t next;
    std::multimap<double, TMsg> q;  // equal times keep their order
    uint8_t base[3];                // the first CC of each knob page's pot mode
    uint8_t btn[9];                 // the fader buttons' toggles (127 / 0)
    int misses;
    explicit Tour(const uint8_t *b) : next(0), misses(0) {
        for (int i = 0; i < 3; i++) base[i] = b[i];
        for (int i = 0; i < 9; i++) btn[i] = 0;
    }
    void msg(double t, uint8_t s, uint8_t d1, uint8_t d2) {
        const TMsg m = {s, d1, d2};
        q.insert(std::make_pair(t, m));
    }
    void key(double t, double len, uint8_t n, uint8_t v) { msg(t, 0x90, n, v); msg(t + len, 0x80, n, 0); }
    // a value of knob page `page` (HK_*, HN_*, HX_*) or of the fader group
    // (HF_*), moved on whichever control the panel gives it
    void knob(double t0, double t1, int page, int k, int target) { const Ramp r = {t0, t1, page * 8 + k, target}; ramps.push_back(r); }
    void fader(double t0, double t1, int f, int target) { const Ramp r = {t0, t1, HV_FADER + f, target}; ramps.push_back(r); }
    // fader button b (0-8): the factory toggle sends 127, then 0; each message acts
    void button(double t, int b) { btn[b] = btn[b] ? 0 : 127; msg(t, 0xB0, (uint8_t)(11 + b), btn[b]); }
    void transport(double t, uint8_t cc) { msg(t, 0xBF, cc, 127); msg(t + 0.1, 0xBF, cc, 0); }
    // Drum pad mode (ch 10): top row i = presets, bottom row i = performance pads
    static uint8_t pad_note(bool top, int i) { return (uint8_t)((top ? 40 : 36) + (i < 4 ? i : i + 4)); }
    void pad(double t, double len, bool top, int i, uint8_t v) { msg(t, 0x99, pad_note(top, i), v); msg(t + len, 0x89, pad_note(top, i), 0); }
    void steps(double t0, double t1, uint8_t s, uint8_t d1, int from, int to) {  // one message per value step
        const int n = std::abs(to - from), d = to > from ? 1 : -1;
        for (int i = 1; i <= n; i++) msg(t0 + (t1 - t0) * i / n, s, d1, (uint8_t)(from + d * i));
    }
    void pressure(double t0, double t1, int i, int from, int to) { steps(t0, t1, 0xA9, pad_note(false, i), from, to); }
    void wheel(double t0, double t1, int from, int to) { steps(t0, t1, 0xB0, 1, from, to); }
    void bend(double t0, double t1, int from, int to) {  // 14 bit, 8192 = centre, in steps of 128
        const int n = std::abs(to - from) / 128, d = to > from ? 128 : -128;
        for (int i = 1; i <= n; i++) {
            const int v = std::min(16383, std::max(0, from + d * i));
            msg(t0 + (t1 - t0) * i / n, 0xE0, (uint8_t)(v & 127), (uint8_t)(v >> 7));
        }
    }
    // Ramps in time order; two knob ramps on different pages must not overlap
    // (each CC would switch the page back).
    void prepare() {
        std::stable_sort(ramps.begin(), ramps.end(), [](const Ramp &a, const Ramp &b) { return a.t0 < b.t0; });
        for (size_t i = 0; i < ramps.size(); i++)
            for (size_t j = i + 1; j < ramps.size() && ramps[j].t0 < ramps[i].t1; j++) {
                const HCtl a = h_control(ramps[i].id), b = h_control(ramps[j].id);
                if (!a.fader && !b.fader && a.page != b.page)
                    std::printf("tour: WARNING knob ramps on pages %d and %d overlap at %.2f s\n", a.page, b.page, ramps[j].t0);
            }
    }
    // Up to time t: start the ramps due (their CCs from the live state),
    // check the ramps that ended (their last CC handled by the last tick),
    // deliver the messages due.
    template <class F>
    void run(C &c, double t, F deliver) {
        while (next < ramps.size() && ramps[next].t0 <= t) {
            const Ramp r = ramps[next++];
            const std::vector<uint8_t> path = tour_hand(c, r.id, r.target);
            const HCtl h = h_control(r.id);
            const uint8_t cc = (uint8_t)(h.fader ? 71 + h.k : base[h.page] + h.k);
            for (size_t i = 0; i < path.size(); i++)
                msg(r.t0 + (r.t1 - r.t0) * (double)(i + 1) / (double)path.size(), 0xB0, cc, path[i]);
            live.push_back(r);
        }
        for (size_t i = 0; i < live.size();) {
            const Ramp r = live[i];
            if (t < r.t1 + 2.0 / kControlRate) { i++; continue; }
            const int v = h_value(c, r.id);
            if (v != r.target) {
                const HCtl h = h_control(r.id);
                std::printf("tour: %s %d (page %d) landed on %d, not %d (%.2f s)\n", h.fader ? "fader" : "knob", h.k + 1, h.page, v, r.target, r.t1);
                misses++;
            }
            live.erase(live.begin() + (long)i);
        }
        while (!q.empty() && q.begin()->first <= t) {
            deliver(q.begin()->second);
            q.erase(q.begin());
        }
    }
};

struct TScene { double t; const char *name; };

// Per scene: peak, rms, samples beyond full scale (the WAV writer's clamp),
// and the click measure of tests/click_metric.h in 50 ms windows (each with
// its 20 ms margins), at the tests' floor (|d2| >= 0.01) and, so that quiet
// passages are measured too, at a floor five times lower. Every window above
// 4 (the tests' threshold) is listed with the sample of its largest second
// difference, to look at.
static void tour_report(const std::vector<float> &L, const std::vector<float> &R, const TScene *sc, int ns) {
    const size_t n = L.size(), win = 2400, W = 960;
    const float floors[2] = {0.01f, 0.002f};
    std::vector<double> cr[2];
    for (int f = 0; f < 2; f++) {
        cr[f].assign(n / win + 1, 0.0);
        for (size_t w = 0; w * win < n; w++) {
            const size_t a = w * win, b = std::min(n, a + win);
            if (a < W || b + W > n) continue;
            for (const std::vector<float> *x : {&L, &R})
                cr[f][w] = std::max(cr[f][w], click_ratio(x->data() + a - W, b - a + 2 * W, W, W + b - a, floors[f]));
        }
    }
    for (int s = 0; s < ns; s++) {
        const size_t a = (size_t)(sc[s].t * kSampleRate), b = s + 1 < ns ? (size_t)(sc[s + 1].t * kSampleRate) : n;
        double s2 = 0, pk = 0, worst[2] = {0, 0}, at[2] = {0, 0};
        long clip = 0;
        for (size_t i = a; i < b; i++) {
            s2 += 0.5 * ((double)L[i] * L[i] + (double)R[i] * R[i]);
            const double m = std::max(std::fabs(L[i]), std::fabs(R[i]));
            pk = std::max(pk, m);
            if (m > 1.0) clip++;
        }
        for (int f = 0; f < 2; f++)
            for (size_t w = a / win; w * win < b && w < cr[f].size(); w++)
                if (cr[f][w] > worst[f]) { worst[f] = cr[f][w]; at[f] = (double)(w * win) / kSampleRate; }
        std::printf("scene %d %5.1f-%5.1f s  peak %.3f rms %.3f  over full scale %ld  click %.1f (%.2f s), floor/5 %.1f (%.2f s)  %s\n", s + 1,
                    sc[s].t, (double)b / kSampleRate, pk, std::sqrt(s2 / (double)(b - a)), clip, worst[0], at[0], worst[1], at[1], sc[s].name);
    }
    for (int f = 0; f < 2; f++) {
        int over = 0;
        for (size_t w = 0; w < cr[f].size(); w++) {
            if (cr[f][w] <= 4.0) continue;
            size_t im = w * win;
            float dm = 0;
            for (size_t i = std::max<size_t>(w * win, 2); i < std::min(n, (w + 1) * win); i++)
                for (const std::vector<float> *x : {&L, &R}) {
                    const float d = std::fabs((*x)[i] - 2 * (*x)[i - 1] + (*x)[i - 2]);
                    if (d > dm) { dm = d; im = i; }
                }
            std::printf("  floor %.3f: click window %.2f s: measure %.1f, largest |d2| %.4f at sample %zu (%.4f s)\n", floors[f],
                        (double)(w * win) / kSampleRate, cr[f][w], dm, im, (double)im / kSampleRate);
            over++;
        }
        std::printf("click windows above 4 at floor %.3f: %d\n", floors[f], over);
    }
}


// The howl tour, 82.5 s, from the power-on state (preset 1, singing wire).
// MIDI is queued and handled at the controller's tick, as on the board.
//  1  0:00 gestures: one key, A2 (the network howls A2, its octave and
//          twelfth), released: it dies away; two keys C3 G3 (C3, G3, C4);
//          three keys D3 F3 A3; one key E2.
//  2  0:17 preset 6, struck room (top pad 6), below the howl: a chord
//          G2 D3 B flat3 struck three times, then held while FEEDBACK
//          (fader 5) comes up past 2/3: the room starts to howl; released.
//  3  0:30 DRONE (button 5): it sings with no key; LINK up (the channels
//          feed each other), MATRIX from PAIRS through RING and ALL to
//          RANDOM, MOTION up (the topology moves).
//  4  0:44 SPREAD to a fifth (each note's second channel), SPIRAL to the
//          right (a stair that keeps rising), WARP up (it bends and
//          tears), SPIRAL back off.
//  5  0:57 WARP lower, DRIVE up; SATURATOR (button 7) DIODE, FOLD, HARD,
//          SOFT; BREATHE up: it pumps; BREATHE back down.
//  6  1:09 FEEDBACK higher, a new gesture E2 B2 G3 struck; the pads FLIP
//          (an octave down, hollow, while held), SHORT (harder: shorter
//          loops, higher), SMEAR; OCTAVE < ; SCREAM.
//  7  1:21 SILENCE (Stop): DRONE off, the howl dies on the release.
static int tour(const char *path) {
    static HowlCtl c;
    static HowlNet n;
    c.init();
    n.init(g_mem);
    static const uint8_t base[3] = {21, 41, 51};  // SOUND, NET, FX = pot modes 1, 2, 3
    Tour<HowlCtl> T(base);
    const int S = HPAGE_SOUND, N = HPAGE_NET;
    // 1 gestures: one key, two, three, one
    T.key(0.3, 3.0, 45, 96);
    T.key(4.5, 3.0, 48, 92);
    T.key(4.54, 2.96, 55, 88);
    T.key(9.0, 3.0, 50, 90);
    T.key(9.04, 2.96, 53, 86);
    T.key(9.08, 2.92, 57, 88);
    T.key(13.5, 2.5, 40, 100);
    // 2 struck room: strikes, then FEEDBACK up under a held chord
    T.pad(17.3, 0.2, true, 5, 100);
    const uint8_t room[3] = {43, 50, 58};
    const double hits[3] = {18.0, 19.6, 21.0};
    const uint8_t hv[3] = {100, 80, 115};
    for (int h = 0; h < 3; h++)
        for (int i = 0; i < 3; i++) T.key(hits[h] + 0.03 * i, 0.25, room[i], hv[h]);
    for (int i = 0; i < 3; i++) T.key(22.5 + 0.03 * i, 7.0 - 0.03 * i, room[i], 95);
    T.fader(22.8, 25.3, HF_FEEDBACK, 100);
    // 3 DRONE, LINK, MATRIX, MOTION
    T.button(30.0, HB_DRONE);
    T.knob(31.0, 34.0, N, HN_LINK, 80);
    T.knob(34.5, 41.0, S, HK_MATRIX, 127);
    T.knob(41.3, 43.5, S, HK_MOTION, 70);
    // 4 SPREAD, SPIRAL, WARP
    T.knob(44.0, 47.0, S, HK_SPREAD, 101);
    T.knob(47.5, 51.0, S, HK_SPIRAL, 92);
    T.knob(51.5, 54.5, N, HN_WARP, 90);
    T.knob(55.0, 56.5, S, HK_SPIRAL, 64);
    // 5 DRIVE, the saturators, BREATHE
    T.knob(57.0, 58.0, N, HN_WARP, 30);
    T.fader(57.0, 59.0, HF_DRIVE, 80);
    for (int i = 0; i < 4; i++) T.button(59.5 + 2.0 * i, HB_SAT);
    T.fader(66.0, 67.5, HF_BREATHE, 100);
    T.fader(68.8, 69.6, HF_BREATHE, 30);
    // 6 FEEDBACK higher, a new gesture, the pads, OCTAVE
    T.fader(69.0, 69.8, HF_FEEDBACK, 115);
    T.key(70.0, 0.5, 40, 100);
    T.key(70.04, 0.46, 47, 95);
    T.key(70.08, 0.42, 55, 95);
    T.pad(71.3, 2.2, false, HPERF_FLIP, 100);
    T.pad(74.0, 1.8, false, HPERF_SHORT, 40);
    T.pressure(74.1, 75.4, HPERF_SHORT, 40, 127);
    T.pad(76.3, 1.5, false, HPERF_SMEAR, 90);
    T.transport(78.3, 102);
    T.pad(79.3, 1.0, false, HPERF_SCREAM, 70);
    // 7 SILENCE
    T.transport(81.0, 116);
    T.prepare();
    static const TScene sc[] = {{0.0, "gestures: one key, two, three, one"},
                                {17.0, "struck room: strikes, FEEDBACK up under a held chord"},
                                {30.0, "DRONE, LINK, MATRIX pairs .. random, MOTION"},
                                {44.0, "SPREAD, SPIRAL, WARP"},
                                {57.0, "DRIVE, SATURATOR diode, fold, hard, soft; BREATHE"},
                                {69.0, "FEEDBACK, a new gesture; FLIP, SHORT, SMEAR; OCTAVE; SCREAM"},
                                {81.0, "SILENCE: it dies on the release"}};
    const int ns = sizeof sc / sizeof sc[0];
    const double dur = 82.5;
    const long blocks = (long)(dur * kControlRate);
    std::vector<float> L, R;
    int nan = 0;
    for (long k = 0; k < blocks; k++) {
        const double t = (double)k / kControlRate;
        T.run(c, t, [&](const TMsg &m) { c.midi(m.s, m.d1, m.d2); });
        for (int e = 0; e < ns; e++)  // the settings at the end of each scene (checks the scene list)
            if (k == (e + 1 < ns ? (long)(sc[e + 1].t * kControlRate) : blocks) - 1)
                std::printf("end of scene %d: preset %d, saturator %s, drone %d, octave %d, notes %.0f %.0f %.0f\n", e + 1, c.preset + 1, kHSatNames[c.sat], (int)c.drone, c.octave, c.note[0], c.note[1], c.note[2]);
        c.tick();
        float bl[kBlock], br[kBlock];
        n.render(hbus().P, nullptr, bl, br);
        for (int i = 0; i < kBlock; i++) {
            if (!std::isfinite(bl[i]) || !std::isfinite(br[i])) { nan++; bl[i] = br[i] = 0; }
            L.push_back(bl[i]);
            R.push_back(br[i]);
        }
    }
    const size_t len = L.size(), nf = (size_t)kSampleRate;  // a 1 s fade at the end (the renderer's cut)
    for (size_t i = len - nf; i < len; i++) {
        const float g = (float)(len - i) / (float)nf;
        L[i] *= g;
        R[i] *= g;
    }
    tour_report(L, R, sc, ns);
    std::printf("NaN %d, knob/fader ramps off target %d\n", nan, T.misses);
    write_wav2(path, L, R);
    std::printf("%s: %.1f s\n", path, (double)len / kSampleRate);
    return 0;
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "howl.wav";
    if (argc > 2 && std::strcmp(argv[2], "tour") == 0) return tour(path);
    struct Ev { float t; uint8_t s, n, v; };
    std::vector<Ev> phrase;
    const uint8_t c1[3] = {48, 55, 63}, c2[3] = {53, 60, 68};
    for (int i = 0; i < 3; i++) {
        phrase.push_back({0.3f + 0.04f * i, 0x90, c1[i], 96});
        phrase.push_back({3.3f, 0x80, c1[i], 0});
        phrase.push_back({3.35f + 0.04f * i, 0x90, c2[i], 92});
        phrase.push_back({6.3f, 0x80, c2[i], 0});
    }
    std::sort(phrase.begin(), phrase.end(), [](const Ev &a, const Ev &b) { return a.t < b.t || (a.t == b.t && a.s < b.s); });
    const float sec = 8.0f;
    const long per = (long)(sec * kControlRate);
    std::vector<float> L, R;
    for (int p = 0; p < kNumHPresets; p++) {
        static HowlCtl c;
        static HowlNet n;
        c.init();
        c.apply_preset(p);
        n.init(g_mem);
        const size_t from = L.size();
        size_t next = 0;
        for (long b = 0; b < per; b++) {
            const float t = (float)b / kControlRate;
            while (next < phrase.size() && phrase[next].t <= t) { c.midi(phrase[next].s, phrase[next].n, phrase[next].v); next++; }
            c.tick();
            float bl[kBlock], br[kBlock];
            n.render(hbus().P, nullptr, bl, br);
            for (int i = 0; i < kBlock; i++) {
                const float ts = t + (float)i / kSampleRate;
                const float fin = std::min(1.0f, ts / 0.15f), fout = std::min(1.0f, (sec - ts) / 0.6f);
                const float g = std::max(0.0f, std::min(fin, fout));
                L.push_back(g * bl[i]);
                R.push_back(g * br[i]);
            }
        }
        double s2 = 0;
        float pk = 0;
        int nan = 0;
        for (size_t i = from; i < L.size(); i++) {
            if (!std::isfinite(L[i]) || !std::isfinite(R[i])) { nan++; L[i] = R[i] = 0; }
            s2 += 0.5 * (L[i] * L[i] + R[i] * R[i]);
            pk = std::fmax(pk, std::fmax(std::fabs(L[i]), std::fabs(R[i])));
        }
        std::printf("preset %d %-18s peak %.3f rms %.3f NaN %d\n", p + 1, kHPresets[p].name, pk, std::sqrt(s2 / (L.size() - from)), nan);
    }
    write_wav2(path, L, R);
    std::printf("%s: %.1f s\n", path, L.size() / kSampleRate);
    return 0;
}
