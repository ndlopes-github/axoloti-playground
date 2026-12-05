// Host renderer for the aeolian wind harp: each preset through the same
// controller and harp code as the board (lib/aeolian_ctl.h,
// lib/aeolian_harp.h), dry (no delay or reverb). One stereo WAV per preset.
//   make render_aeolian && ./tests/render_aeolian [out_dir]
//   ./tests/render_aeolian <out_dir> probe   (preset 0, the numbers
//                                             objects/dev/probe.axo logs from
//                                             the left channel on the board)
//   ./tests/render_aeolian <out_dir> tour    (one stereo WAV, aeolian_tour.wav:
//                                             a scripted performance, below)
// The phrase: 20 s of wind on the preset's tuning; at 8 s a new key (a
// fifth up), at 14 s every string plucked. Printed per preset: level, the
// spectral centroid at a few times (Hz), and the wind's range.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <initializer_list>
#include <map>
#include <utility>
#include <vector>

#include "../lib/aeolian_ctl.h"
#include "click_metric.h"

using namespace freak;

static void write_wav2(const char *path, const std::vector<float> &l, const std::vector<float> &r) {
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    const uint32_t n = (uint32_t)l.size(), rate = 48000, bytes = n * 4;
    auto u32 = [&](uint32_t v) { fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { fwrite(&v, 2, 1, f); };
    fwrite("RIFF", 1, 4, f); u32(36 + bytes); fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32(rate); u32(rate * 4); u16(4); u16(16);
    fwrite("data", 1, 4, f); u32(bytes);
    for (uint32_t i = 0; i < n; i++) {
        const float x[2] = {l[i], r[i]};  // the harp's own level control sets the level
        for (float v : x) {
            const float c = v > 1 ? 1 : (v < -1 ? -1 : v);
            const int16_t s = (int16_t)lrintf(c * 32767);
            fwrite(&s, 2, 1, f);
        }
    }
    fclose(f);
}

static double centroid(const std::vector<float> &x, size_t end) {
    const int n = 2048;
    if (end < (size_t)n) return 0;
    double num = 0, den = 0;
    for (int b = 1; b < n / 2 && b * 48000.0 / n < 10000; b++) {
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

// ------------------------------------------------------------------ the tour
// A scripted performance in which every scene is a real control: the
// script sends what the Launchkey sends (lib/aeolian_ctl.h, the cheat
// sheet) into the controller's own MIDI handler. Knobs and faders move as
// a hand turns them, one CC per value step, under the controller's scaled
// pickup; buttons, transport, pads with pressure, wheels and keys are the
// messages the panel sends.
struct TMsg { uint8_t s, d1, d2; };

// The CC values a hand sends to bring a knob (or fader) from its value to
// target, from the controller's live pickup state: it starts at the
// control's physical position if the controller has seen it (else at the
// value, so it picks up at once) and steps through Launchkey::follow until
// the value reaches or passes the target. The first CC of another pot mode
// switches the page (set_page re-anchors its knobs): mirrored here.
template <class C>
static std::vector<uint8_t> tour_hand(const C &c, bool fader, int page, int k, int target) {
    uint8_t val, aval;
    bool picked;
    int16_t anchor;
    int p;
    if (fader) {
        val = c.fader[k]; picked = c.fpicked[k]; anchor = c.fanchor_phys[k]; aval = c.fanchor_val[k];
        p = c.fphys_known[k] ? c.fphys[k] : val;
    } else {
        val = c.knob[page][k]; picked = c.picked[page][k]; anchor = c.anchor_phys[page][k]; aval = c.anchor_val[page][k];
        if (page != c.page) {
            const int d = (int)c.phys[k] - (int)val;
            picked = c.phys_known[k] && d >= -2 && d <= 2;
            anchor = c.phys_known[k] ? (int16_t)c.phys[k] : (int16_t)-1;
            aval = val;
        }
        p = c.phys_known[k] ? c.phys[k] : val;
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
    struct Ramp { double t0, t1; bool fader; int page, k, target; };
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
    void knob(double t0, double t1, int page, int k, int target) { const Ramp r = {t0, t1, false, page, k, target}; ramps.push_back(r); }
    void fader(double t0, double t1, int f, int target) { const Ramp r = {t0, t1, true, 0, f, target}; ramps.push_back(r); }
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
            for (size_t j = i + 1; j < ramps.size() && ramps[j].t0 < ramps[i].t1; j++)
                if (!ramps[i].fader && !ramps[j].fader && ramps[i].page != ramps[j].page)
                    std::printf("tour: WARNING knob ramps on pages %d and %d overlap at %.2f s\n", ramps[i].page, ramps[j].page, ramps[j].t0);
    }
    // Up to time t: start the ramps due (their CCs from the live state),
    // check the ramps that ended (their last CC handled by the last tick),
    // deliver the messages due.
    template <class F>
    void run(C &c, double t, F deliver) {
        while (next < ramps.size() && ramps[next].t0 <= t) {
            const Ramp r = ramps[next++];
            const std::vector<uint8_t> path = tour_hand(c, r.fader, r.page, r.k, r.target);
            const uint8_t cc = (uint8_t)(r.fader ? 71 + r.k : base[r.page] + r.k);
            for (size_t i = 0; i < path.size(); i++)
                msg(r.t0 + (r.t1 - r.t0) * (double)(i + 1) / (double)path.size(), 0xB0, cc, path[i]);
            live.push_back(r);
        }
        for (size_t i = 0; i < live.size();) {
            const Ramp r = live[i];
            if (t < r.t1 + 2.0 / kControlRate) { i++; continue; }
            const int v = r.fader ? c.fader[r.k] : c.knob[r.page][r.k];
            if (v != r.target) {
                std::printf("tour: %s %d (page %d) landed on %d, not %d (%.2f s)\n", r.fader ? "fader" : "knob", r.k + 1, r.page, v, r.target, r.t1);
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

// The aeolian tour, 88 s, from the power-on state (preset 0, breeze:
// UNISON on A2, the eight strings from thin to thick):
//  1  0:00 STEADY air (Play); WIND turned up from 2.5 to 11 m/s and back
//          to 4: the strings climb their harmonics and come down.
//  2  0:16 GUSTY (Stop); GUSTS bigger, GUST RATE faster; the GUST pad
//          pressed harder and harder, then CALM.
//  3  0:32 GUSTS smaller, GLIDE up (FX knob 1); TUNING > HARMONIC, then
//          keys D2, G2, A2 retune the series, gliding; TUNING > FIFTHS.
//  4  0:50 TUNING > CHORD, four keys (E3 G3 C4 D4) join the last ones;
//          strings 8 to 3 switched off, the diameters of strings 1 and 2
//          moved (thick, then thin), strings 3 to 8 back on.
//  5  1:06 LORENZ (Record); COUPLING up; the mod wheel pushes the wind,
//          HOLD WIND (Quantise) keeps it while the wheel goes back, PLUCK
//          ALL (Click); HOLD WIND off; the strings slackened by the bend.
//  6  1:20 RING longer; the CALM pad held down: the wind dies and a last
//          PLUCK ALL rings out.
static int tour(const char *out) {
    static AeolianCtl c;
    static Harp h;
    c.init();  // as the presets above: init, one tick
    c.fader[F_MASTER] = 127;
    c.tick();
    h.init();
    static const uint8_t base[3] = {21, 51, 0};  // SOUND = pot mode 1, FX = pot mode 3
    Tour<AeolianCtl> T(base);
    const int S = APAGE_SOUND, X = APAGE_FX;
    // 1 STEADY, WIND
    T.transport(0.05, 115);
    T.knob(1.0, 11.0, S, AK_WIND, 115);
    T.knob(12.0, 15.5, S, AK_WIND, 75);
    // 2 GUSTY: GUSTS, GUST RATE, the GUST and CALM pads
    T.transport(16.0, 116);
    T.knob(16.5, 20.0, S, AK_GUSTS, 95);
    T.knob(20.5, 24.0, S, AK_GUSTRATE, 105);
    T.pad(24.5, 3.0, false, APERF_GUST, 70);
    T.pressure(24.6, 26.5, APERF_GUST, 70, 127);
    T.pad(28.5, 3.0, false, APERF_CALM, 60);
    T.pressure(28.6, 30.5, APERF_CALM, 60, 118);
    // 3 GLIDE, TUNING HARMONIC, keys, FIFTHS
    T.knob(32.0, 33.5, S, AK_GUSTS, 45);
    T.knob(34.0, 35.0, X, K_GLIDE, 85);
    T.transport(35.5, 103);
    T.key(38.5, 0.5, 38, 90);
    T.key(41.5, 0.5, 43, 80);
    T.key(44.5, 0.5, 45, 85);
    T.transport(47.0, 103);
    // 4 CHORD, strings off and on, diameters
    T.transport(50.0, 103);
    const uint8_t chord[4] = {52, 55, 60, 62};
    for (int i = 0; i < 4; i++) T.key(50.5 + 0.5 * i, 0.4, chord[i], (uint8_t)(70 + 8 * i));
    for (int i = 0; i < 6; i++) T.button(54.0 + 0.6 * i, 7 - i);
    T.fader(57.5, 60.0, 0, 110);
    T.fader(60.0, 62.0, 1, 5);
    for (int i = 0; i < 6; i++) T.button(62.5 + 0.5 * i, 2 + i);
    // 5 LORENZ, COUPLING, the wheel, HOLD WIND, PLUCK ALL, bend
    T.transport(66.0, 117);
    T.knob(66.5, 69.5, S, AK_COUPLING, 120);
    T.wheel(69.8, 72.3, 0, 127);
    T.transport(72.5, 75);
    T.wheel(73.0, 74.0, 127, 0);
    T.transport(74.5, 76);
    T.transport(76.0, 75);
    T.bend(76.5, 77.8, 8192, 0);
    T.bend(78.3, 79.5, 0, 8192);
    // 6 CALM: the wind dies, RING, a last PLUCK ALL
    T.knob(80.0, 81.5, S, AK_RING, 120);
    T.pad(81.5, 7.0, false, APERF_CALM, 90);
    T.pressure(81.6, 83.0, APERF_CALM, 90, 127);
    T.transport(84.0, 76);
    T.prepare();
    static const TScene sc[] = {{0.0, "STEADY, WIND up and down"},
                                {16.0, "GUSTY: GUSTS, GUST RATE, the GUST and CALM pads"},
                                {32.0, "GLIDE, TUNING HARMONIC, keys D2 G2 A2, FIFTHS"},
                                {50.0, "CHORD (E3 G3 C4 D4), strings off, diameters 1 and 2, strings on"},
                                {66.0, "LORENZ, COUPLING, mod wheel, HOLD WIND, PLUCK ALL, bend"},
                                {80.0, "RING, CALM held: the wind dies, a last PLUCK ALL"}};
    const int ns = sizeof sc / sizeof sc[0];
    const double dur = 88.0;
    const long blocks = (long)(dur * kControlRate);
    std::vector<float> l, r;
    double umin[ns], umax[ns];
    for (int s = 0; s < ns; s++) { umin[s] = 1e9; umax[s] = 0; }
    int nan = 0;
    for (long k = 0; k < blocks; k++) {
        const double t = (double)k / kControlRate;
        T.run(c, t, [&](const TMsg &m) { c.midi(m.s, m.d1, m.d2); });
        for (int e = 0; e < ns; e++)  // the settings at the end of each scene (checks the scene list)
            if (k == (e + 1 < ns ? (long)(sc[e + 1].t * kControlRate) : blocks) - 1)
                std::printf("end of scene %d: tuning %s, weather %s, strings on %02X, root %.0f, hold wind %d\n", e + 1, kTuningNames[c.tuning], kWeatherNames[c.weather], c.mask, c.root, (int)c.freeze);
        c.tick();
        h.tick(aeobus());
        float bl[kBlock], br[kBlock];
        h.render(aeobus(), bl, br);
        int s = 0;
        while (s + 1 < ns && t >= sc[s + 1].t) s++;
        umin[s] = std::fmin(umin[s], h.U);
        umax[s] = std::fmax(umax[s], h.U);
        for (int i = 0; i < kBlock; i++) {
            if (!std::isfinite(bl[i]) || !std::isfinite(br[i])) { nan++; bl[i] = br[i] = 0; }
            l.push_back(bl[i]);
            r.push_back(br[i]);
        }
    }
    // the file ends with the strings still ringing: a 1 s fade (the
    // renderer's cut, not the patch's)
    const size_t n = l.size(), nf = (size_t)kSampleRate;
    for (size_t i = n - nf; i < n; i++) {
        const float g = (float)(n - i) / (float)nf;
        l[i] *= g;
        r[i] *= g;
    }
    tour_report(l, r, sc, ns);
    for (int s = 0; s < ns; s++) std::printf("scene %d wind %.1f-%.1f m/s\n", s + 1, umin[s], umax[s]);
    std::printf("centroid Hz in scene 1 at 1 3 5 7 9 11 13 15.5 s:");
    for (double tc : {1.0, 3.0, 5.0, 7.0, 9.0, 11.0, 13.0, 15.5}) std::printf(" %4.0f", centroid(l, (size_t)(tc * 48000)));
    std::printf("\nNaN %d, knob/fader ramps off target %d\n", nan, T.misses);
    char path[512];
    snprintf(path, sizeof path, "%s/aeolian_tour.wav", out);
    write_wav2(path, l, r);
    std::printf("%s: %.1f s\n", path, (double)n / kSampleRate);
    return 0;
}

int main(int argc, char **argv) {
    const char *out = argc > 1 ? argv[1] : ".";
    if (argc > 2 && strcmp(argv[2], "tour") == 0) return tour(out);
    const bool probe = argc > 2 && strcmp(argv[2], "probe") == 0;
    for (int pi = 0; pi < (probe ? 1 : kNumAeoPresets); pi++) {
        static AeolianCtl c;
        static Harp h;
        c.init();  // as objects/aeolian_ctl.axo: init, preset, one tick
        if (pi) c.apply_preset(pi);
        c.fader[F_MASTER] = 127;
        c.tick();
        h.init();
        const int blocks = probe ? 2500 : (int)(20.0f * kControlRate);
        std::vector<float> l, r;
        double sum = 0, peak = 0, umin = 1e9, umax = 0;
        int nan = 0;
        const uint8_t root = kAeoPresets[pi].root;
        for (int k = 0; k < blocks; k++) {
            if (!probe && k == (int)(8 * kControlRate)) c.key_on((uint8_t)(root + 7), 90);
            if (!probe && k == (int)(14 * kControlRate)) c.pluck_all(0.8f);
            c.tick();
            h.tick(aeobus());
            float bl[kBlock], br[kBlock];
            h.render(aeobus(), bl, br);
            umin = std::fmin(umin, h.U);
            umax = std::fmax(umax, h.U);
            for (int i = 0; i < kBlock; i++) {
                if (!std::isfinite(bl[i]) || !std::isfinite(br[i])) { nan++; bl[i] = br[i] = 0; }
                l.push_back(bl[i]);
                r.push_back(br[i]);
                if (!probe || k >= 300) {
                    sum += probe ? bl[i] * bl[i] : 0.5 * (bl[i] * bl[i] + br[i] * br[i]);
                    peak = std::fmax(peak, probe ? std::fabs(bl[i]) : std::fmax(std::fabs(bl[i]), std::fabs(br[i])));
                }
            }
        }
        if (probe) {
            const size_t n0 = (size_t)300 * kBlock, n = l.size() - n0;
            int zc = 0;
            for (size_t i = n0 + 1; i < l.size(); i++)
                if ((l[i] >= 0) != (l[i - 1] >= 0)) zc++;
            printf("host probe (preset 0, left): rms^2 x1e6 %d peak x1000 %d zc/s %d\n", (int)(sum / n * 1e6),
                   (int)(peak * 1000), (int)(zc * 48000.0 / n));
            continue;
        }
        char path[512];
        snprintf(path, sizeof path, "%s/aeolian_preset_%d.wav", out, pi);
        write_wav2(path, l, r);
        printf("preset %d %-14s %-8s %-7s rms %.3f peak %.3f NaN %d | wind %.1f-%.1f m/s | centroid Hz at 2 5 8 11 17 s:"
               " %4.0f %4.0f %4.0f %4.0f %4.0f\n",
               pi, kAeoPresets[pi].name, kTuningNames[kAeoPresets[pi].tuning], kWeatherNames[kAeoPresets[pi].weather],
               std::sqrt(sum / l.size()), peak, nan, umin, umax, centroid(l, 2 * 48000), centroid(l, 5 * 48000),
               centroid(l, 8 * 48000), centroid(l, 11 * 48000), centroid(l, 17 * 48000));
    }
    return 0;
}
