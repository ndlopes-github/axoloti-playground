// Host renderer for the soliton patch: each preset through the same
// controller and voice code as the board (lib/soliton_ctl.h,
// lib/soliton_voice.h), three voices as the polyphonic subpatch would
// allocate them, dry (no delay or reverb). One mono WAV per preset.
//   make render_soliton && ./tests/render_soliton [out_dir]
//   ./tests/render_soliton <out_dir> probe   (one voice, C3, velocity 0.8,
//                                             the board's bench_soliton/probe)
//   ./tests/render_soliton <out_dir> tour    (one mono WAV, soliton_tour.wav:
//                                             a scripted performance, below)
// The phrase: C3 alone for 1.5 s (the field's own evolution), then G3 and
// C4 join (a chord of three fields), all released at 3.5 s, 1.5 s of tail.
// Printed per preset: level, the spectral centroid of the output at a few
// times (the timbre's motion, in harmonics of C3), and the steps taken.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <initializer_list>
#include <map>
#include <utility>
#include <vector>

#include "../lib/soliton_voice.h"
#include "click_metric.h"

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
    for (uint32_t i = 0; i < n; i++) {
        // x3: the voice's nominal peak is 1/4 (headroom for 3 voices), and
        // the master fader near full would give about this much.
        const float v = 3.0f * x[i];
        const float c = v > 1 ? 1 : (v < -1 ? -1 : v);
        const int16_t s = (int16_t)lrintf(c * 32767);
        fwrite(&s, 2, 1, f);
    }
    fclose(f);
}

// Spectral centroid of 2048 samples ending at sample `end`, in Hz (direct
// DFT up to 8 kHz on a Hann window; slow but this is a test tool).
static double centroid(const std::vector<float> &x, size_t end) {
    const int n = 2048;
    if (end < (size_t)n) return 0;
    double num = 0, den = 0;
    for (int b = 1; b < n / 2 && b * 48000.0 / n < 8000; b++) {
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
// script sends what the Launchkey sends (lib/soliton_ctl.h, the cheat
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


struct Key {
    float note;
    bool gate;
    float vel;
};

// The soliton tour, 67 s, from the power-on state (preset 0, init:
// SOLITON). The keys go to the three voices as the polyphonic subpatch
// gives them out (not through the controller): a new note takes the voice
// released longest ago (released at least a block before, so the voice
// sees its gate fall); the script never holds more than three.
//  1  0:00 SOLITON, a chord C3 G3 E flat4: TIMBRE up (more solitons); the
//          chord again from a bump (COLOR up: it splits into a train);
//          the field's RATE up (FIELD knob 1).
//  2  0:12 ENGINE < SHOCK under the held chord (the field goes on under
//          the new equation; COLOR is now DRIVE, at the top: a steady
//          saw); TIMBRE down (rounder) and up (sharper).
//  3  0:22 ENGINE > > CHAOS: COLOR (dispersion) down, the regular pulses
//          break into chaos; TIMBRE down: fewer cells.
//  4  0:33 ENGINE > ROGUE: the notes start again, a wave group breathing;
//          TIMBRE up (more unstable sidebands), COLOR to carrier 3.
//  5  0:44 ENGINE < < SOLITON, one note, C3: the time pads FREEZE,
//          REWIND (harder: faster backwards), FAST, KICK twice.
//  6  0:55 preset 1, shock pluck (top pad 2), SPICE up a little, the amp
//          DECAY and SUSTAIN faders up: a line in C minor, velocity
//          setting each field's size.
static int tour(const char *out) {
    static SolitonCtl c;
    static SolVoice v[3];
    c.init();
    c.fader[F_MASTER] = 127;
    c.tick();
    for (int i = 0; i < 3; i++) v[i].init();  // seeds by init order (lib/soliton_voice.h): the same every run
    static const uint8_t base[3] = {21, 41, 51};  // SOUND, FIELD, FX = pot modes 1, 2, 3
    Tour<SolitonCtl> T(base);
    const int S = SPAGE_SOUND, F = SPAGE_FIELD;
    struct KEv { double t; uint8_t n; float vel; bool on; };
    std::vector<KEv> keys;
    auto note = [&](double t, double len, uint8_t n, float vel) {
        const KEv a = {t, n, vel, true}, b = {t + len, n, 0.0f, false};
        keys.push_back(a);
        keys.push_back(b);
    };
    // 1 SOLITON: TIMBRE, COLOR (a bump), RATE
    const uint8_t chord[3] = {48, 55, 63};
    const float cvel[3] = {0.80f, 0.70f, 0.72f};
    for (int i = 0; i < 3; i++) note(0.05 * i, 5.4 - 0.05 * i, chord[i], cvel[i]);
    T.knob(1.5, 5.0, S, K_TIMBRE, 127);
    T.knob(5.5, 6.3, S, K_COLOR, 127);
    for (int i = 0; i < 3; i++) note(6.5 + 0.05 * i, 36.9 - 0.05 * i, chord[i], cvel[i]);  // held to 43.4 s
    T.knob(8.0, 10.5, F, SK_RATE, 105);
    // 2 SHOCK under the chord: TIMBRE down and up
    T.transport(12.0, 102);
    T.knob(14.0, 17.0, S, K_TIMBRE, 40);
    T.knob(17.5, 20.5, S, K_TIMBRE, 110);
    // 3 CHAOS: COLOR down, TIMBRE down
    T.transport(22.0, 103);
    T.transport(22.2, 103);
    T.knob(23.5, 27.0, S, K_COLOR, 0);
    T.knob(27.5, 31.0, S, K_TIMBRE, 30);
    // 4 ROGUE: TIMBRE up, COLOR (the carrier)
    T.transport(33.0, 103);
    T.knob(35.0, 38.0, S, K_TIMBRE, 90);
    T.knob(39.0, 41.5, S, K_COLOR, 70);
    // 5 SOLITON, one note: FREEZE, REWIND, FAST, KICK
    T.transport(43.6, 102);
    T.transport(43.8, 102);
    note(44.0, 10.6, 48, 0.85f);
    T.pad(46.0, 1.5, false, SPERF_FREEZE, 127);
    T.pad(48.0, 2.4, false, SPERF_REWIND, 50);
    T.pressure(48.1, 50.0, SPERF_REWIND, 50, 127);
    T.pad(51.0, 1.8, false, SPERF_FAST, 70);
    T.pressure(51.1, 52.3, SPERF_FAST, 70, 127);
    T.pad(53.1, 0.2, false, SPERF_KICK, 110);
    T.pad(53.8, 0.2, false, SPERF_KICK, 90);
    // 6 shock pluck, SPICE, a line
    T.pad(55.0, 0.2, true, 1, 100);
    T.knob(55.2, 55.9, S, K_SPICE, 35);
    T.fader(55.2, 55.8, F_AD, 110);  // the amp envelope: longer decay, some sustain
    T.fader(55.3, 55.9, F_AS, 45);
    struct NoteEv { double t, len; uint8_t n; uint8_t v; };
    static const NoteEv line[] = {
        {56.0, 0.2, 60, 100}, {56.3, 0.2, 63, 70}, {56.6, 0.2, 67, 85}, {56.9, 0.4, 70, 110}, {57.5, 0.2, 67, 70},
        {57.8, 0.2, 65, 80}, {58.1, 0.2, 63, 70}, {58.4, 0.6, 60, 105}, {59.5, 0.2, 55, 75}, {59.8, 0.2, 60, 85},
        {60.1, 0.2, 63, 70}, {60.4, 0.2, 65, 90}, {60.7, 0.5, 67, 110}, {61.3, 0.2, 70, 80}, {61.6, 0.8, 72, 120},
        {62.8, 0.2, 70, 70}, {63.1, 0.2, 67, 85}, {63.4, 0.2, 65, 70}, {63.7, 0.2, 63, 90}, {64.0, 1.2, 60, 115}};
    for (const NoteEv &e : line) note(e.t, e.len, e.n, e.v / 127.0f);
    T.prepare();
    std::stable_sort(keys.begin(), keys.end(), [](const KEv &a, const KEv &b) { return a.t < b.t; });
    static const TScene sc[] = {{0.0, "SOLITON: TIMBRE, a chord from a bump (COLOR), RATE"},
                                {12.0, "SHOCK under the held chord: TIMBRE down and up"},
                                {22.0, "CHAOS: COLOR down, TIMBRE down"},
                                {33.0, "ROGUE: the notes start again; TIMBRE, COLOR (carrier)"},
                                {44.0, "SOLITON, one note: FREEZE, REWIND, FAST, KICK"},
                                {55.0, "shock pluck, SPICE: a line"}};
    const int ns = sizeof sc / sizeof sc[0];
    const double dur = 67.0;
    const long blocks = (long)(dur * kControlRate);
    Key vk[3] = {{48, false, 0.8f}, {48, false, 0.8f}, {48, false, 0.8f}};
    long changed[3] = {-1, -1, -1}, onset[3] = {-1, -1, -1};
    size_t nk = 0;
    int nan = 0, steals = 0;
    std::vector<float> x;
    for (long k = 0; k < blocks; k++) {
        const double t = (double)k / kControlRate;
        T.run(c, t, [&](const TMsg &m) { c.midi(m.s, m.d1, m.d2); });
        for (int e = 0; e < ns; e++)  // the settings at the end of each scene (checks the scene list)
            if (k == (e + 1 < ns ? (long)(sc[e + 1].t * kControlRate) : blocks) - 1)
                std::printf("end of scene %d: engine %s, preset %d\n", e + 1, kEngineNames[c.engine], c.preset);
        for (; nk < keys.size() && keys[nk].t <= t; nk++) {
            const KEv &e = keys[nk];
            if (e.on) {
                int best = -1;
                for (int i = 0; i < 3; i++)
                    if (!vk[i].gate && changed[i] < k && (best < 0 || changed[i] < changed[best])) best = i;
                if (best < 0) {  // the script should not get here
                    steals++;
                    best = 0;
                    for (int i = 1; i < 3; i++)
                        if (onset[i] < onset[best]) best = i;
                }
                vk[best].note = e.n;
                vk[best].vel = e.vel;
                vk[best].gate = true;
                changed[best] = onset[best] = k;
            } else {
                for (int i = 0; i < 3; i++)
                    if (vk[i].gate && vk[i].note == e.n) { vk[i].gate = false; changed[i] = k; break; }
            }
        }
        c.tick();
        float mix[kBlock] = {0}, o[kBlock];
        for (int i = 0; i < 3; i++) {
            v[i].render(vk[i].note, vk[i].gate, vk[i].vel, o);
            for (int j = 0; j < kBlock; j++) mix[j] += o[j];
        }
        for (int j = 0; j < kBlock; j++) {
            if (!std::isfinite(mix[j])) { nan++; mix[j] = 0; }
            x.push_back(mix[j]);
        }
    }
    const size_t n = x.size(), nf = (size_t)kSampleRate;  // a 1 s fade at the end (the renderer's cut)
    for (size_t i = n - nf; i < n; i++) x[i] *= (float)(n - i) / (float)nf;
    std::vector<float> y(n);  // the file's scale: write_wav's x3
    for (size_t i = 0; i < n; i++) y[i] = 3.0f * x[i];
    std::printf("(levels at the file's scale, x3)\n");
    tour_report(y, y, sc, ns);
    std::printf("centroid Hz, every second from 1 s:");  // the timbre's motion, scene by scene
    for (int s = 1; s < (int)dur; s++) std::printf("%s%.0f", s % 11 == 1 ? "\n  " : " ", centroid(x, (size_t)(s * kSampleRate)));
    std::printf("\n");
    std::printf("NaN %d, voices stolen %d, knob ramps off target %d\n", nan, steals, T.misses);
    char path[512];
    snprintf(path, sizeof path, "%s/soliton_tour.wav", out);
    write_wav(path, x);
    std::printf("%s: %.1f s\n", path, (double)n / kSampleRate);
    return 0;
}

int main(int argc, char **argv) {
    const char *out = argc > 1 ? argv[1] : ".";
    if (argc > 2 && strcmp(argv[2], "tour") == 0) return tour(out);
    const bool probe = argc > 2 && strcmp(argv[2], "probe") == 0;
    const int first = probe ? 0 : 0, last = probe ? 0 : kNumSolPresets - 1;
    for (int pi = first; pi <= last; pi++) {
        static SolitonCtl c;
        c.init();
        if (pi) c.apply_preset(pi);
        c.fader[F_MASTER] = 127;
        c.tick();
        static SolVoice v[3];
        for (int i = 0; i < 3; i++) v[i].init();
        Key keys[3] = {{48, false, 0.8f}, {55, false, 0.7f}, {60, false, 0.75f}};
        const float len = probe ? 2500.0f / kControlRate : 5.0f;  // probe.axo: blocks 300..2500
        const int blocks = (int)(len * kControlRate);
        std::vector<float> x;
        double sum = 0, peak = 0;
        int nan = 0;
        for (int k = 0; k < blocks; k++) {
            const float t = (float)k / kControlRate;
            keys[0].gate = probe || t < 3.5f;
            keys[1].gate = !probe && t >= 1.5f && t < 3.5f;
            keys[2].gate = !probe && t >= 1.5f && t < 3.5f;
            c.tick();
            float mix[kBlock] = {0}, o[kBlock];
            for (int i = 0; i < 3; i++) {
                v[i].render(keys[i].note, keys[i].gate, keys[i].vel, o);
                for (int j = 0; j < kBlock; j++) mix[j] += o[j];
            }
            for (int j = 0; j < kBlock; j++) {
                if (!std::isfinite(mix[j])) { nan++; mix[j] = 0; }
                x.push_back(mix[j]);
                if (!probe || t >= 0.1f) {  // the probe skips the first 0.1 s
                    sum += mix[j] * mix[j];
                    peak = std::fmax(peak, std::fabs(mix[j]));
                }
            }
        }
        const double n = probe ? x.size() - (size_t)(0.1 * kSampleRate) : x.size();
        if (probe) {
            // Same statistics as objects/dev/probe.axo, for the comparison.
            int zc = 0;
            for (size_t i = (size_t)(0.1 * kSampleRate) + 1; i < x.size(); i++)
                if ((x[i] >= 0) != (x[i - 1] >= 0)) zc++;
            printf("host probe (preset 0, C3, vel 0.8): rms^2 x1e6 %d peak x1000 %d zc/s %d\n",
                   (int)(sum / n * 1e6), (int)(peak * 1000), (int)(zc * 48000.0 / n));
            continue;
        }
        char path[512];
        snprintf(path, sizeof path, "%s/soliton_preset_%d.wav", out, pi);
        write_wav(path, x);
        printf("preset %d %-15s %-7s rms %.3f peak %.3f NaN %d | centroid/C3 at 0.2 0.7 1.4 3.0 s: %4.1f %4.1f %4.1f %4.1f"
               " | steps %u -> %s\n",
               pi, kSolPresets[pi].name, kEngineNames[c.engine], std::sqrt(sum / n), peak, nan,
               centroid(x, (size_t)(0.2 * kSampleRate)) / 130.81, centroid(x, (size_t)(0.7 * kSampleRate)) / 130.81,
               centroid(x, (size_t)(1.4 * kSampleRate)) / 130.81, centroid(x, (size_t)(3.0 * kSampleRate)) / 130.81,
               v[0].f.steps, path);
    }
    return 0;
}
