// Host renderer for the plate patch as it plays: every preset in turn
// through the same controller and engine as the board (lib/plate_ctl.h,
// lib/plate_voice.h; the code of objects/plate_voices.axo), dry (the
// patch's delay and reverb are not rendered: the demos are dry). One stereo
// WAV:
//   make render_plate && ./tests/render_plate out.wav
//   ./tests/render_plate out.wav tour   (a scripted performance instead, below)
// The phrase per preset, as every demo: C minor 7 for 1.6 s, F minor 7 for
// 1.6 s, then G4 B flat4 C5 E flat5, 0.3 s each; 1.2 s of tail. Printed per
// preset: peak, rms.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <initializer_list>
#include <map>
#include <utility>
#include <vector>

#include "../lib/plate_ctl.h"
#include "click_metric.h"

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

// ------------------------------------------------------------------ the tour
// A scripted performance in which every scene is a real control: the
// script sends what the Launchkey sends (lib/plate_ctl.h, the cheat
// sheet) into the controller's own MIDI handler. Knobs and faders move as
// a hand turns them, one CC per value step, under the controller's scaled
// pickup; buttons, transport, pads with pressure, wheels and keys are the
// messages the panel sends.
struct TMsg { uint8_t s, d1, d2; };

// The physical control that moves value id (PV_*; the panel of
// lib/plate_ctl.h, kPlPanelKnob and kPlPanelFader): a fader, or knob k of page.
struct PlCtl { bool fader; int page, k; };
static PlCtl pl_control(int id) {
    for (int f = 0; f < NUM_PF; f++)
        if (kPlPanelFader[f] == id) return PlCtl{true, 0, f};
    for (int g = 0; g < NUM_PLPAGES; g++)
        for (int k = 0; k < 8; k++)
            if (kPlPanelKnob[g][k] == id) return PlCtl{false, g, k};
    return PlCtl{true, 0, -1};
}
static uint8_t pl_value(const PlateCtl &c, int id) { return id < PV_FADER ? c.knob[id >> 3][id & 7] : c.fader[id - PV_FADER]; }

// The CC values a hand sends to bring value id from where it is to target,
// on the control that moves it, from the controller's live pickup state
// (per value): it starts at the control's physical position if the
// controller has seen it (else at the value, so it picks up at once) and
// steps through Launchkey::follow until the value reaches or passes the
// target. The first CC of another pot mode switches the page (set_page
// re-anchors its knobs): mirrored here.
template <class C>
static std::vector<uint8_t> tour_hand(const C &c, int id, int target) {
    const PlCtl h = pl_control(id);
    uint8_t val = pl_value(c, id), aval = c.anchor_val[id];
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
    struct Ramp { double t0, t1; int id, target; };  // id: the value (PV_*)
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
    // a value of knob page `page` (PK_*, PO_*, PX_*) or of the fader group
    // (PF_*), moved on whichever control the panel gives it
    void knob(double t0, double t1, int page, int k, int target) { const Ramp r = {t0, t1, page * 8 + k, target}; ramps.push_back(r); }
    void fader(double t0, double t1, int f, int target) { const Ramp r = {t0, t1, PV_FADER + f, target}; ramps.push_back(r); }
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
                const PlCtl a = pl_control(ramps[i].id), b = pl_control(ramps[j].id);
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
            const PlCtl h = pl_control(r.id);
            const uint8_t cc = (uint8_t)(h.fader ? 71 + h.k : base[h.page] + h.k);
            for (size_t i = 0; i < path.size(); i++)
                msg(r.t0 + (r.t1 - r.t0) * (double)(i + 1) / (double)path.size(), 0xB0, cc, path[i]);
            live.push_back(r);
        }
        for (size_t i = 0; i < live.size();) {
            const Ramp r = live[i];
            if (t < r.t1 + 2.0 / kControlRate) { i++; continue; }
            const int v = pl_value(c, r.id);
            if (v != r.target) {
                const PlCtl h = pl_control(r.id);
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


// The plate tour, 71 s, from the power-on state (preset 1, glass plate).
// MIDI is queued and handled at the controller's tick, as on the board.
//  1  0:00 GEOMETRY < < < STRING, then > through BAR, DRUM, PLATE, BELL,
//          STRETCH, SQUEEZE, CHAOS: the same three notes struck on each,
//          DAMP (Stop) between them.
//  2  0:13 GEOMETRY back to BELL, RING longer: a chord rings while MORPH
//          bends it towards the stretched string and back.
//  3  0:23 BAR, RING shorter: an arpeggio while MATERIAL goes from wood to
//          metal, POSITION from the edge to the middle, CRACK up (beating).
//  4  0:35 DRUM, MALLET fader lower; KEYS: PLACE (button 1), one object
//          struck from its edge (C2) to its middle (C6); MALLET (button 5)
//          BOUNCE, then ROLL on held keys, GRIT faster, HARDNESS to steel;
//          back to PITCH.
//  5  0:45 PLATE, MALLET fader down, ATTACK slower: a held chord bowed (BOW
//          fader up), BOW SPEED and PRESSURE up; button 7 to SCRAPE, GRIT
//          slower: bursts.
//  6  0:56 BELL, MALLET fader up: a held fifth, FEED fader up: it sings by
//          itself; FEED TONE down, then up (which partials sing); the mod
//          wheel morphs it; released, it rings out.
static int tour(const char *path) {
    static PlateCtl c;
    static PlateEngine e;
    c.init();
    e.init();
    static const uint8_t base[3] = {21, 41, 51};  // SOUND, OBJECT, FX = pot modes 1, 2, 3
    Tour<PlateCtl> T(base);
    const int S = PLPAGE_SOUND, O = PLPAGE_OBJECT;
    // 1 GEOMETRY: the same three notes on each, DAMP between
    for (int i = 0; i < 3; i++) T.transport(0.15 * i, 102);
    for (int g = 0; g < NUM_PG; g++) {
        const double t = 0.5 + 1.55 * g;
        if (g > 0) {
            T.transport(t - 0.35, 116);
            T.transport(t - 0.08, 103);
        }
        T.key(t, 0.2, 60, 100);
        T.key(t + 0.25, 0.2, 67, 85);
        T.key(t + 0.5, 0.2, 75, 95);
    }
    // 2 BELL, RING, MORPH while a chord rings
    T.transport(12.8, 116);
    for (int i = 0; i < 3; i++) T.transport(12.9 + 0.15 * i, 102);
    T.knob(13.0, 13.8, S, PK_RING, 108);
    T.key(14.0, 8.4, 48, 105);
    T.key(14.0, 8.4, 55, 95);
    T.key(14.0, 8.4, 62, 90);
    T.knob(15.0, 18.5, S, PK_MORPH, 127);
    T.knob(19.0, 22.0, S, PK_MORPH, 0);
    // 3 BAR: MATERIAL, POSITION, CRACK under an arpeggio
    T.transport(22.9, 116);
    for (int i = 0; i < 3; i++) T.transport(23.0 + 0.15 * i, 102);
    T.knob(23.3, 23.9, S, PK_RING, 70);
    T.knob(24.0, 24.7, S, PK_MATERIAL, 10);
    const uint8_t arp[8] = {60, 63, 67, 70, 72, 70, 67, 63};
    for (int i = 0; i < 24; i++) T.key(25.0 + 0.4 * i, 0.3, arp[i % 8], (uint8_t)(i % 4 == 0 ? 105 : 85));
    T.knob(25.5, 28.5, S, PK_MATERIAL, 127);
    T.knob(28.8, 31.3, S, PK_POS, 118);
    T.knob(31.5, 34.0, S, PK_CRACK, 80);
    // 4 DRUM, PLACE, MALLET single / bounce / roll, GRIT, HARDNESS
    T.transport(34.9, 103);
    T.knob(35.0, 35.5, S, PK_CRACK, 10);
    T.knob(35.5, 36.0, S, PK_MATERIAL, 60);
    T.button(35.2, PBT_KEYS);
    T.fader(35.0, 35.6, PF_MALLET, 75);
    const uint8_t walk[5] = {36, 48, 60, 72, 84};
    for (int i = 0; i < 5; i++) T.key(36.2 + 0.4 * i, 0.25, walk[i], 100);
    T.button(38.2, PBT_MALLET);
    T.key(38.5, 0.3, 84, 100);
    T.key(39.3, 0.3, 60, 100);
    T.key(40.1, 0.3, 36, 100);
    T.button(41.0, PBT_MALLET);
    T.key(41.2, 3.4, 60, 65);
    T.key(42.5, 2.1, 72, 65);
    T.key(43.5, 1.1, 48, 65);
    T.knob(41.5, 43.0, O, PO_GRIT, 90);
    T.knob(43.0, 44.5, O, PO_HARD, 127);
    T.button(44.8, PBT_KEYS);
    T.button(44.9, PBT_MALLET);
    // 5 PLATE: BOW, BOW SPEED, PRESSURE, SCRAPE, GRIT
    T.transport(45.0, 103);
    T.fader(45.0, 45.8, PF_MALLET, 15);
    T.fader(45.0, 45.6, PF_A, 70);
    T.key(46.0, 9.0, 51, 90);
    T.key(46.0, 9.0, 58, 90);
    T.key(46.0, 9.0, 65, 90);
    T.fader(46.0, 48.0, PF_BOW, 115);
    T.knob(48.5, 50.5, O, PO_BSPEED, 105);
    T.knob(50.8, 52.0, O, PO_PRESS, 110);
    T.button(52.3, PBT_BOW);
    T.knob(52.5, 54.5, O, PO_GRIT, 40);
    T.fader(55.1, 55.6, PF_BOW, 0);
    T.button(55.7, PBT_BOW);
    // 6 BELL: FEED, FEED TONE, the mod wheel
    T.transport(56.0, 103);
    T.fader(56.0, 56.5, PF_MALLET, 80);
    T.key(56.8, 10.7, 48, 100);
    T.key(56.8, 10.7, 55, 90);
    T.fader(57.0, 59.0, PF_FEED, 75);
    T.knob(60.0, 62.5, O, PO_FTONE, 30);
    T.knob(62.7, 64.5, O, PO_FTONE, 110);
    T.wheel(63.0, 66.0, 0, 127);
    T.wheel(66.2, 67.4, 127, 40);
    T.fader(67.6, 68.2, PF_FEED, 0);
    T.prepare();
    static const TScene sc[] = {{0.0, "GEOMETRY: string .. chaos, the same three notes"},
                                {12.8, "BELL, RING: MORPH while a chord rings"},
                                {22.9, "BAR: MATERIAL wood to metal, POSITION, CRACK"},
                                {34.9, "DRUM: PLACE, MALLET single, bounce, roll; GRIT, HARDNESS"},
                                {45.0, "PLATE: BOW, BOW SPEED, PRESSURE; SCRAPE, GRIT"},
                                {56.0, "BELL: FEED, FEED TONE, MORPH on the mod wheel"}};
    const int ns = sizeof sc / sizeof sc[0];
    const double dur = 71.0;
    const long blocks = (long)(dur * kControlRate);
    std::vector<float> L, R;
    int nan = 0;
    for (long k = 0; k < blocks; k++) {
        const double t = (double)k / kControlRate;
        T.run(c, t, [&](const TMsg &m) { c.midi(m.s, m.d1, m.d2); });
        for (int e = 0; e < ns; e++)  // the settings at the end of each scene (checks the scene list)
            if (k == (e + 1 < ns ? (long)(sc[e + 1].t * kControlRate) : blocks) - 1)
                std::printf("end of scene %d: geometry %s, mallet %s, %s, %s\n", e + 1, kPlGeoNames[c.geo], kPlMalletNames[c.mallet_mode], c.place ? "PLACE" : "PITCH", c.scrape ? "SCRAPE" : "BOW");
        c.tick();
        float bl[kBlock], br[kBlock];
        e.render(plbus(), 0, bl, br);
        for (int i = 0; i < kBlock; i++) {
            if (!std::isfinite(bl[i]) || !std::isfinite(br[i])) { nan++; bl[i] = br[i] = 0; }
            L.push_back(bl[i]);
            R.push_back(br[i]);
        }
    }
    const size_t n = L.size(), nf = (size_t)kSampleRate;  // a 1 s fade at the end (the renderer's cut)
    for (size_t i = n - nf; i < n; i++) {
        const float g = (float)(n - i) / (float)nf;
        L[i] *= g;
        R[i] *= g;
    }
    tour_report(L, R, sc, ns);
    std::printf("NaN %d, knob/fader ramps off target %d\n", nan, T.misses);
    write_wav2(path, L, R);
    std::printf("%s: %.1f s\n", path, (double)n / kSampleRate);
    return 0;
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "plate.wav";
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
    for (int p = 0; p < kNumPlPresets; p++) {
        static PlateCtl c;
        static PlateEngine e;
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
            e.render(plbus(), 0, bl, br);
            // the last 0.3 s of a section fade out: a ringing object cut dead
            // at the next preset was a click in the demo, not in the patch
            const float fout = std::min(1.0f, (float)(per - b) / (0.3f * kControlRate));
            for (int i = 0; i < kBlock; i++) { L.push_back(fout * clampf(bl[i], -1.0f, 1.0f)); R.push_back(fout * clampf(br[i], -1.0f, 1.0f)); }
        }
        double s2 = 0;
        float pk = 0;
        int nan = 0;
        for (size_t i = from; i < L.size(); i++) {
            if (!std::isfinite(L[i]) || !std::isfinite(R[i])) { nan++; L[i] = R[i] = 0; }
            s2 += 0.5 * (L[i] * L[i] + R[i] * R[i]);
            pk = std::fmax(pk, std::fmax(std::fabs(L[i]), std::fabs(R[i])));
        }
        std::printf("preset %d %-16s peak %.3f rms %.3f NaN %d\n", p + 1, kPlPresets[p].name, pk, std::sqrt(s2 / (L.size() - from)), nan);
    }
    write_wav2(path, L, R);
    std::printf("%s: %.1f s\n", path, L.size() / kSampleRate);
    return 0;
}
