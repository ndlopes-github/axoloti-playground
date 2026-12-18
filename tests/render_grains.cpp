// Host renderer for the grains patch: loads the starter bank with the same
// loader as the board (lib/grains_bank.h), then plays each preset through
// the same controller and voice code (lib/grains_ctl.h, lib/grains_voice.h)
// and writes one stereo WAV per preset, without the delay and reverb.
//   make render_grains && ./tests/render_grains [out_dir] [wav_dir]
// Each preset holds C4 for 2.5 s with a short phrase on top (G4, then a
// legato E4; HIT presets get a new note every 0.4 s) and then releases.
//   ./tests/render_grains <out_dir> <wav_dir> tour
// instead: <out_dir>/grains_tour.wav, one performance, every change a
// control as the Launchkey sends it (faders and knobs moved through the pickup):
// CLOUD on the vowels with POSITION swept; SIZE, DENSITY, SPRAY; a legato
// line on the chords source; HIT on the bells with SPICE and the REVERSE
// pad; SCAN on the arpeggio at x1, slower, frozen with the OCTAVE pad,
// backwards. Printed per scene: start, grains, peak, rms (as written, twice
// the voice level) and tests/click_metric.h's ratio.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <initializer_list>
#include <vector>

#include "../lib/grains_voice.h"
#include "click_metric.h"

using namespace freak;

struct FileReader {
    FILE *f;
    uint32_t read(uint32_t off, uint8_t *buf, uint32_t n) {
        if (fseek(f, off, SEEK_SET) != 0) return 0;
        return (uint32_t)fread(buf, 1, n, f);
    }
};

struct HeapAlloc {
    void *operator()(uint32_t n) { return malloc(n); }  // kept for the whole run
};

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
        // Twice the voice level (its nominal peak is 0.5), as the master
        // fader near full would give, so the files are not too quiet.
        const float x[2] = {2 * l[i], 2 * r[i]};
        for (float v : x) {
            const float c = v > 1 ? 1 : (v < -1 ? -1 : v);
            const int16_t s = (int16_t)lrintf(c * 32767);
            fwrite(&s, 2, 1, f);
        }
    }
    fclose(f);
}

// ---- the tour: Launchkey messages at times in seconds
struct TMsg { double t; uint8_t s, d1, d2; };
// A knob or fader turned from time a to b towards target (see plan_turn).
struct TTurn { double a, b; uint8_t cc; int target, from, end, last, state; };
struct TScene { double t; const char *name; };
struct Script {
    std::vector<TMsg> msg;
    std::vector<TTurn> turn;
    std::vector<TScene> scene;
    void cc(double t, uint8_t s, uint8_t d1, uint8_t d2) { msg.push_back({t, s, d1, d2}); }
    void press(double t, uint8_t d1) { cc(t, 0xBF, d1, 127); cc(t, 0xBF, d1, 0); }  // a ch 16 button
    void key(double t0, double t1, uint8_t n, uint8_t vel) { cc(t0, 0x90, n, vel); cc(t1, 0x80, n, 0); }
    void pad(double t0, double t1, uint8_t note, uint8_t vel) { cc(t0, 0x99, note, vel); cc(t1, 0x89, note, 0); }  // Drum mode
    void knob(double a, double b, uint8_t c, int target) { turn.push_back({a, b, c, target, 0, 0, -1, 0}); }
    void at(double t, const char *name) { scene.push_back({t, name}); }
    // a line, legato: each note starts as the last one ends (its release a block later)
    void line(double t0, double step, std::initializer_list<uint8_t> ns, uint8_t vel, double last_len) {
        double t = t0;
        const size_t n = ns.size();
        size_t i = 0;
        for (uint8_t note : ns) {
            const double len = ++i == n ? last_len : step + 0.004;
            key(t, t + len, note, vel);
            t += step;
        }
    }
};

// Which control a ch 1 CC is in grains (the page and knob, or the fader)
// and the value it moves (kGPanelKnob, kGPanelFader); false if neither.
static bool grains_slot(uint8_t cc, int &pg, int &k, bool &fader, int &id) {
    fader = false;
    const int pc = pot_cc(cc);
    if (pc >= 0) { pg = pc >> 3; k = pc & 7; id = kGPanelKnob[pg][k]; return true; }
    if (cc >= 71 && cc <= 79) { pg = 0; k = cc - 71; fader = true; id = kGPanelFader[k]; return true; }
    return false;
}

// The sweep a hand makes to bring knob k of page pg (or fader k), which
// moves value id, to target:
// it starts where the physical control is (never moved: at the stored
// value, so the pickup catches at once) and ends on the CC value at which
// the controller's pickup (Launchkey::follow, after the reanchoring a page
// change does) lands on target, found by simulating the sweep through every
// value for each candidate end. The renderer checks where it really landed.
template <class C>
static void plan_turn(C &c, int pg, int k, bool fader, int id, int target, int &from, int &end) {
    uint8_t val0, aval0;
    bool picked0;
    int16_t anc0;
    val0 = c.val(id);
    if (fader) {
        picked0 = c.picked[id]; anc0 = c.anchor_phys[id]; aval0 = c.anchor_val[id];
        from = c.fphys_known[k] ? c.fphys[k] : val0;
    } else {
        if (pg != c.page) {  // set_page's reanchor_knobs
            const int d = (int)c.phys[k] - (int)val0;
            picked0 = c.phys_known[k] && d >= -2 && d <= 2;
            anc0 = c.phys_known[k] ? c.phys[k] : -1;
            aval0 = val0;
        } else {
            picked0 = c.picked[id]; anc0 = c.anchor_phys[id]; aval0 = c.anchor_val[id];
        }
        from = c.phys_known[k] ? c.phys[k] : val0;
    }
    int best = 1 << 30;
    end = from;
    for (int e = 0; e < 128; e++) {
        uint8_t v = val0, av = aval0;
        bool p = picked0;
        int16_t a = anc0;
        const int dir = e >= from ? 1 : -1;
        for (int x = from;; x += dir) {
            Launchkey::follow(v, p, a, av, (uint8_t)x);
            if (x == e) break;
        }
        const int score = 256 * std::abs((int)v - target) + std::abs(e - target);
        if (score < best) { best = score; end = e; }
    }
}

static void script_tour(Script &s) {
    const uint8_t GRAIN = 41;  // the first CC of pot mode 2
    const uint8_t POSITION = 75, SIZE = 76, SPICE = 77;  // faders 5-7
    // 1: init cloud on source 1 (a-e-i-o-u along it); POSITION from start to end
    s.at(0, "init cloud (top pad 1), CLOUD on source 1 (vowels): POSITION from start to end");
    s.pad(0, 0.1, 40, 100);
    s.key(0.2, 23.8, 60, 100);
    s.knob(0.5, 1.5, POSITION, 0);
    s.knob(2.0, 11.0, POSITION, 127);
    s.knob(11.2, 12.0, POSITION, 50);
    // 2: the grains themselves
    s.at(12, "SIZE short (9 ms), then long (0.6 s); DENSITY up; SPRAY up");
    s.knob(12.5, 14.5, SIZE, 15);
    s.knob(16.0, 18.0, SIZE, 115);
    s.knob(18.5, 20.0, GRAIN + GK_DENSITY, 120);
    s.knob(20.5, 23.0, GRAIN + GK_SPRAY, 110);
    // 3: source 2 (a new chord each second along it), a line played legato
    s.at(24, "Track > source 2 (chords): a line, legato, POSITION drifting through the chords");
    s.press(24.0, 103);
    s.knob(24.0, 24.6, GRAIN + GK_SPRAY, 20);
    s.knob(24.0, 24.6, GRAIN + GK_DENSITY, 90);
    s.knob(24.8, 36.0, POSITION, 95);
    s.line(24.8, 1.5, {60, 63, 67, 65, 63, 62, 58, 60}, 96, 1.6);
    // 4: HIT mode on source 4 (bells): each note fires DENSITY grains at once
    s.at(38, "MODE (Stop) HIT on source 4 (bells): each note a burst; SPICE up; REVERSE pad held");
    s.press(38.0, 116);
    s.press(38.0, 103); s.press(38.0, 103);
    {
        static const uint8_t ns[16] = {60, 67, 64, 72, 62, 69, 67, 60, 65, 72, 69, 64, 67, 74, 72, 60};
        for (int i = 0; i < 16; i++) s.key(38.4 + 0.75 * i, 38.4 + 0.75 * i + 0.3, ns[i], (uint8_t)(i % 4 == 0 ? 110 : 85));
    }
    s.knob(40.0, 46.0, SPICE, 80);
    s.pad(46.5, 49.5, 37, 110);  // REVERSE
    // 5: SCAN mode on source 7 (a plucked arpeggio): the play head's speed
    s.at(51, "MODE SCAN on source 7 (arpeggio): SCAN x1, slower (time stretch), FREEZE + OCTAVE pad, backwards");
    s.press(51.0, 116);
    s.press(51.0, 103); s.press(51.0, 103); s.press(51.0, 103);
    s.knob(51.0, 51.6, SPICE, 0);
    s.key(51.2, 65.0, 60, 100);
    s.knob(51.5, 52.5, GRAIN + GK_SCAN, 107);  // x1: as recorded
    s.knob(55.5, 56.5, GRAIN + GK_SCAN, 84);   // 0.2 x
    s.press(59.0, 75);                         // FREEZE
    s.pad(60.0, 62.0, 45, 110);                // OCTAVE
    s.press(62.5, 75);                         // FREEZE off
    s.knob(62.5, 63.5, GRAIN + GK_SCAN, 21);   // backwards, x1
}

static int run_tour(const char *out, const Bank &b) {
    static GrainsCtl c;
    static GrainVoice v;
    c.init();
    c.fader[F_MASTER] = 127;  // as the preset render
    c.tick();
    v.init(1234);
    Script s;
    script_tour(s);
    std::stable_sort(s.msg.begin(), s.msg.end(), [](const TMsg &a, const TMsg &q) { return a.t < q.t; });
    const double end_t = 68.0;
    const long blocks = (long)(end_t * kControlRate);
    std::vector<float> l, r;
    std::vector<size_t> mark;
    std::vector<int> mgrains;
    float bl[kBlock], br[kBlock];
    size_t next = 0, sc = 0;
    int nan = 0, over = 0, missed = 0, grains_max = 0;
    for (long blk = 0; blk < blocks; blk++) {
        const double t = (double)blk / kControlRate;
        for (TTurn &u : s.turn) {  // where the last block's final value landed
            if (u.state != 2) continue;
            u.state = 3;
            int pg, k, id;
            bool fd;
            grains_slot(u.cc, pg, k, fd, id);
            const int val = c.val(id);
            if (val != u.target) { printf("  turn CC %d at %.1f s landed on %d, not %d\n", u.cc, u.b, val, u.target); missed++; }
        }
        while (sc < s.scene.size() && t >= s.scene[sc].t) { mark.push_back(l.size()); mgrains.push_back(grains_max); grains_max = 0; sc++; }
        while (next < s.msg.size() && t >= s.msg[next].t) { c.midi(s.msg[next].s, s.msg[next].d1, s.msg[next].d2, b.count); next++; }
        for (TTurn &u : s.turn) {
            if (u.state >= 2 || t < u.a) continue;
            int pg, k, id;
            bool fd;
            grains_slot(u.cc, pg, k, fd, id);
            if (u.state == 0) { plan_turn(c, pg, k, fd, id, u.target, u.from, u.end); u.state = 1; }
            const double w = u.b > u.a ? std::min(1.0, (t - u.a) / (u.b - u.a)) : 1.0;
            const int val = u.from + (int)std::lround((u.end - u.from) * w);
            if (val != u.last) { c.midi(0xB0, u.cc, (uint8_t)val, b.count); u.last = val; }
            if (w >= 1.0) u.state = 2;
        }
        c.tick();
        v.render(bl, br);
        grains_max = std::max(grains_max, v.eng.active_count());
        for (int i = 0; i < kBlock; i++) {
            if (!std::isfinite(bl[i]) || !std::isfinite(br[i])) { nan++; bl[i] = br[i] = 0; }
            over += std::fabs(2 * bl[i]) > 1.0f || std::fabs(2 * br[i]) > 1.0f;  // the writer's clamp would act
            l.push_back(bl[i]);
            r.push_back(br[i]);
        }
    }
    mark.push_back(l.size());
    mgrains.push_back(grains_max);
    // as written: twice the voice level (write_wav2)
    std::vector<float> L2(l.size()), R2(r.size());
    for (size_t i = 0; i < l.size(); i++) { L2[i] = 2 * l[i]; R2[i] = 2 * r[i]; }
    for (size_t i = 0; i + 1 < mark.size(); i++) {
        const size_t a = mark[i], e = mark[i + 1];
        double s2 = 0;
        float pk = 0;
        for (size_t j = a; j < e; j++) {
            s2 += 0.5 * (L2[j] * L2[j] + R2[j] * R2[j]);
            pk = std::fmax(pk, std::fmax(std::fabs(L2[j]), std::fabs(R2[j])));
        }
        const double cl = std::max(click_ratio(L2.data(), L2.size(), a, e), click_ratio(R2.data(), R2.size(), a, e));
        const double t0 = a / kSampleRate;
        printf("%2d:%04.1f %-100s up to %2d grains, peak %.3f rms %.3f click %5.1f\n", (int)(t0 / 60), std::fmod(t0, 60.0),
               s.scene[i].name, mgrains[i + 1], pk, std::sqrt(s2 / (double)(e > a ? e - a : 1)), cl);
    }
    char path[512];
    snprintf(path, sizeof path, "%s/grains_tour.wav", out);
    write_wav2(path, l, r);
    printf("%s: %.1f s (as written: twice the voice level), NaN %d, over 1: %d, turns off target %d\n", path,
           l.size() / kSampleRate, nan, over, missed);
    return 0;
}

int main(int argc, char **argv) {
    const char *out = argc > 1 ? argv[1] : ".";
    const char *wavs = argc > 2 ? argv[2] : "objects/grains_wav";
    const int32_t nb = (int32_t)(kFallbackSeconds * kSampleRate);
    static std::vector<int16_t> builtin(nb);
    Bank &b = bank();
    bank_init(b, builtin.data(), nb);
    std::vector<uint32_t> stage((kMaxBlockAlign + kStage) / 4);
    for (int i = 1; i <= 8; i++) {
        char path[512], name[16];
        snprintf(name, sizeof name, "%02d.WAV", i);
        snprintf(path, sizeof path, "%s/%02d.wav", wavs, i);
        FILE *f = fopen(path, "rb");
        if (!f) { printf("missing %s\n", path); continue; }
        fseek(f, 0, SEEK_END);
        const uint32_t size = (uint32_t)ftell(f);
        FileReader rd = {f};
        HeapAlloc alloc;
        const GrainSource s = load_wav(rd, size, (uint8_t *)stage.data(), alloc);
        fclose(f);
        if (s.len > 0) bank_publish(b, s, name);
        else printf("could not load %s\n", path);
    }
    printf("bank: %d sources\n", b.count);
    if (argc > 3 && !strcmp(argv[3], "tour")) return run_tour(out, b);

    for (int pi = 0; pi < kNumGrainPresets; pi++) {
        GrainsCtl c;
        c.init();
        c.apply_preset(pi);
        c.fader[F_MASTER] = 127;
        c.tick();
        static GrainVoice v;
        v.init(1234);
        const bool hit = c.mode == GM_HIT;
        const int blocks = (int)(4.0f * kControlRate);
        std::vector<float> l, r;
        double sum = 0, peak = 0;
        int nan = 0, grains_max = 0;
        for (int k = 0; k < blocks; k++) {
            const float t = (float)k / kControlRate;
            const int ms = (int)(t * 1000 + 0.5f);
            if (k == 0) c.midi(0x90, 60, 100, b.count);
            if (hit) {
                if (k > 0 && k % (int)(0.4f * kControlRate) == 0 && t < 2.5f) {
                    static const uint8_t seq[6] = {67, 64, 72, 62, 69, 60};
                    c.midi(0x90, seq[(k / (int)(0.4f * kControlRate)) % 6], 100, b.count);
                }
            } else {
                if (k == (int)(1.0f * kControlRate)) c.midi(0x90, 67, 90, b.count);
                if (k == (int)(1.6f * kControlRate)) c.midi(0x90, 64, 90, b.count);  // legato
                if (k == (int)(1.6f * kControlRate) + 1) c.midi(0x80, 67, 0, b.count);
                if (k == (int)(2.2f * kControlRate)) c.midi(0x80, 64, 0, b.count);
            }
            if (k == (int)(2.5f * kControlRate)) for (int n = 0; n < 128; n++) c.midi(0x80, (uint8_t)n, 0, b.count);
            (void)ms;
            c.tick();
            float bl[kBlock], br[kBlock];
            v.render(bl, br);
            grains_max = std::max(grains_max, v.eng.active_count());
            for (int i = 0; i < kBlock; i++) {
                if (!std::isfinite(bl[i]) || !std::isfinite(br[i])) { nan++; bl[i] = br[i] = 0; }
                l.push_back(bl[i]);
                r.push_back(br[i]);
                sum += bl[i] * bl[i] + br[i] * br[i];
                peak = std::fmax(peak, std::fmax(std::fabs(bl[i]), std::fabs(br[i])));
            }
        }
        char path[512];
        snprintf(path, sizeof path, "%s/grains_preset_%d.wav", out, pi);
        write_wav2(path, l, r);
        const double rms = std::sqrt(sum / (2.0 * l.size()));
        printf("preset %d %-15s %-5s source %d: rms %.3f peak %.3f, up to %2d grains, NaN %d -> %s\n", pi,
               kGrainPresets[pi].name, c.mode == GM_SCAN ? "SCAN" : (hit ? "HIT" : "CLOUD"), c.source, rms, peak,
               grains_max, nan, path);
    }
    return 0;
}
