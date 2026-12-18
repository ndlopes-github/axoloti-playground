// Host renderer for the dream patch as it plays: the same controller,
// generator and engine as the board (lib/dream_ctl.h, lib/dream_gen.h,
// lib/dream_voice.h; the code of objects/dream_voices.axo), then the patch's
// stereo delay (fx_delay_st's code: freak::Delay, 1.6 s lines) and reverb
// (fx_reverb's: the Elements reverb from the firmware tree, 32768 words).
// Unlike the other demos this one is not dry: a generative patch is mostly
// its tails. One stereo WAV:
//   make render_dream && ./tests/render_dream out.wav [tour]
// Every preset in turn, 10.5 s each, one continuous performance (a preset
// change lets the old notes ring out, as on the board): at 0.2 s a C minor 7
// chord (48 51 55 58) is touched for 0.5 s (KEYS at SET + PLAY: it sounds
// once and becomes the harmony), at 5.4 s F minor 7 (53 56 60 63); the
// generator plays the rest. 4 s of tail at the end. Printed per preset:
// the notes struck, peak and rms after the effects.
// "tour": instead, one performance on preset 1, every change a control as
// the Launchkey sends it (knobs and faders turned through the pickup): one
// key sets a scale on it, Track > another scale; a chord; DENSITY up and
// CYCLE shorter; a new chord, MUTATE and RANGE up; MID and HIGH off, TIMBRE
// up, COLOR to the bell ratio, MID back; the bottom pads SHIMMER, SCATTER,
// WARBLE, BLOOM held; FREEZE with SWELL, FREEZE off, PAUSE: it rings out.
// Printed per scene: start, notes, peak, rms and tests/click_metric.h's ratio.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <initializer_list>
#include <vector>

#include "../lib/dream_ctl.h"
#include "elements/dsp/fx/reverb.h"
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

// The patch's effects after the voices, one block in place: fx_delay_st
// (freak::Delay, 1.6 s lines) and fx_reverb (the Elements reverb, its
// parameters smoothed per block and its amount ramped per sample).
struct DreamFx {
    Delay dl, dr;
    float bufl[76800], bufr[76800];
    uint16_t rbuf[32768];
    elements::Reverb reverb;
    float wet;
    float amt_s, amt_c, time_s, diff_s, lp_s;  // fx_reverb's smoothed parameters
    void init() {
        dl.init(bufl, 76800);
        dr.init(bufr, 76800);
        reverb.Init(rbuf);
        wet = 0.0f;
        amt_s = -1.0f; amt_c = 0.0f; time_s = 0; diff_s = 0; lp_s = 0;
    }
    void process(float *bl, float *br) {
        // fx_delay_st
        const Bus &bb = bus();
        const float d = bb.delay_t * kSampleRate;
        for (int i = 0; i < kBlock; i++) {
            wet += 0.002f * (bb.delay_mix - wet);
            const float xl = clampf(bl[i], -1.0f, 1.0f), xr = clampf(br[i], -1.0f, 1.0f);
            const float yl = dl.process(bb.delay_on ? xl : 0.0f, d, bb.delay_fb);
            const float yr = dr.process(bb.delay_on ? xr : 0.0f, d, bb.delay_fb);
            bl[i] = xl + wet * yl;
            br[i] = xr + wet * yr;
        }
        // fx_reverb
        if (amt_s < 0.0f) { amt_s = amt_c = bb.rev_amount; time_s = bb.rev_time; diff_s = bb.rev_diff; lp_s = bb.rev_lp; }
        amt_s += 0.2f * (bb.rev_amount - amt_s);
        time_s += 0.2f * (bb.rev_time - time_s);
        diff_s += 0.2f * (bb.rev_diff - diff_s);
        lp_s += 0.2f * (bb.rev_lp - lp_s);
        reverb.set_amount(1.0f);
        float dryl[kBlock], dryr[kBlock];
        for (int i = 0; i < kBlock; i++) { dryl[i] = bl[i]; dryr[i] = br[i]; }
        reverb.set_input_gain(0.5f);
        reverb.set_time(time_s);
        reverb.set_diffusion(diff_s);
        reverb.set_lp(lp_s);
        reverb.Process(bl, br, kBlock);
        const float da = (amt_s - amt_c) * (1.0f / kBlock);
        for (int i = 0; i < kBlock; i++) {
            amt_c += da;
            bl[i] = dryl[i] + (bl[i] - dryl[i]) * amt_c;
            br[i] = dryr[i] + (br[i] - dryr[i]) * amt_c;
        }
    }
};

// ---- the tour: Launchkey messages at times in seconds
struct TMsg { double t; uint8_t s, d1, d2; };
// A knob or fader turned from time a to b towards target (see plan_turn).
struct TTurn { double a, b; uint8_t cc; int target, from, end, last, state; };
struct TScene { double t; const char *name; };
struct Script {
    std::vector<TMsg> msg;
    std::vector<TTurn> turn;
    std::vector<TScene> scene;
    uint8_t fbtn[9] = {0, 0, 0, 0, 0, 0, 0, 0, 0};  // fader buttons toggle 127 / 0 (factory mode)
    void cc(double t, uint8_t s, uint8_t d1, uint8_t d2) { msg.push_back({t, s, d1, d2}); }
    void press(double t, uint8_t d1) { cc(t, 0xBF, d1, 127); cc(t, 0xBF, d1, 0); }  // a ch 16 button
    void button(double t, int n) { fbtn[n - 1] ^= 127; cc(t, 0xB0, (uint8_t)(10 + n), fbtn[n - 1] ? 127 : 0); }
    void keys(double t0, double t1, std::initializer_list<uint8_t> ns, uint8_t vel) {
        for (uint8_t n : ns) { cc(t0, 0x90, n, vel); cc(t1, 0x80, n, 0); }
    }
    void pad(double t0, double t1, uint8_t note, uint8_t vel) { cc(t0, 0x99, note, vel); cc(t1, 0x89, note, 0); }  // Drum mode
    void knob(double a, double b, uint8_t c, int target) { turn.push_back({a, b, c, target, 0, 0, -1, 0}); }
    void at(double t, const char *name) { scene.push_back({t, name}); }
};

// Which page and knob (or fader) a ch 1 CC moves in dream; false if neither.
static bool dream_slot(uint8_t cc, int &pg, int &k, bool &fader) {
    fader = false;
    const int pc = pot_cc(cc);
    if (pc >= 0) { pg = pc >> 3; k = pc & 7; return true; }
    if (cc >= 71 && cc <= 79) { pg = 0; k = cc - 71; fader = true; return true; }
    return false;
}

// The sweep a hand makes to bring knob k of page pg (or fader k) to target:
// it starts where the physical control is (never moved: at the stored
// value, so the pickup catches at once) and ends on the CC value at which
// the controller's pickup (Launchkey::follow, after the reanchoring a page
// change does) lands on target, found by simulating the sweep through every
// value for each candidate end. The renderer checks where it really landed.
// The value a control moves (the panel, kDPanelKnob / kDPanelFader) and its
// stored value.
static int dream_id(int pg, int k, bool fader) { return fader ? kDPanelFader[k] : kDPanelKnob[pg][k]; }
template <class C>
static int dream_val(const C &c, int id) { return id < DV_FADER ? c.knob[id >> 3][id & 7] : c.fader[id - DV_FADER]; }
template <class C>
static void plan_turn(const C &c, int pg, int k, bool fader, int target, int &from, int &end) {
    const int id = dream_id(pg, k, fader);
    const uint8_t val0 = (uint8_t)dream_val(c, id);
    uint8_t aval0;
    bool picked0;
    int16_t anc0;
    const bool known = fader ? c.fphys_known[k] : c.phys_known[k];
    const uint8_t pos = fader ? c.fphys[k] : c.phys[k];
    if (!fader && pg != c.page) {  // set_page's reanchor_knobs
        const int d = (int)pos - (int)val0;
        picked0 = known && d >= -2 && d <= 2;
        anc0 = known ? pos : -1;
        aval0 = val0;
    } else {
        picked0 = c.picked[id]; anc0 = c.anchor_phys[id]; aval0 = c.anchor_val[id];
    }
    from = known ? pos : val0;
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
    // 1: preset 1 from its top pad; one key: a scale on it; Track > the next scale
    s.at(0, "slow tide (top pad 1); one key, C: C lydian; Track > C dorian");
    s.pad(0, 0.1, 40, 100);
    s.keys(0.3, 0.8, {48}, 80);
    s.press(7.0, 103);
    // 2: a chord; more notes, faster
    s.at(14, "a chord, Ab maj7 (Ab C Eb G); DENSITY up, CYCLE shorter");
    s.keys(14.2, 14.7, {56, 60, 63, 67}, 76);
    s.knob(15, 17, 41 + DG_DENSITY, 120);
    s.knob(17, 20, 41 + DG_CYCLE, 15);
    // 3: a new chord; notes wander and spread
    s.at(28, "a chord, F minor 9 (F Ab C Eb G); MUTATE up, RANGE wider");
    s.keys(28.2, 28.7, {53, 56, 60, 63, 67}, 76);
    s.knob(29, 32, 41 + DG_MUTATE, 110);
    s.knob(32, 35, 41 + DG_RANGE, 120);
    // 4: the layers (buttons under their faders) and the sound
    s.at(42, "MID and HIGH off: DEEP and AIR alone; TIMBRE up, COLOR to 3.5 (bell); MID back");
    s.button(42.0, 1 + DB_MID);
    s.button(42.0, 1 + DB_HIGH);
    s.knob(43, 47, 25, 110);  // TIMBRE (SOUND knob 5)
    s.knob(47, 48, 26, 83);   // COLOR (SOUND knob 6): ratio step 5 (3.5, values 80-95); knob 6 sits at 110,
                              // where MUTATE left it: the scaled pickup from there reaches 83, not 82
    s.button(49.0, 1 + DB_MID);
    // 5: the bottom pads, held
    s.at(56, "pads held: SHIMMER, SCATTER, WARBLE, BLOOM");
    s.pad(56.5, 60.0, 38, 110);  // SHIMMER
    s.pad(60.5, 63.5, 39, 110);  // SCATTER
    s.pad(64.0, 67.0, 45, 110);  // WARBLE
    s.pad(67.5, 70.0, 47, 110);  // BLOOM
    // 6: everything holds and swells; then it lets go and rings out
    s.at(70, "FREEZE (Quantise) with SWELL held; FREEZE off; 78 s PAUSE (Stop): it rings out");
    s.press(70.2, 75);
    s.pad(72.0, 76.0, 37, 110);  // SWELL
    s.press(77.0, 75);
    s.press(78.0, 116);
}

static int run_tour(const char *path) {
    static DreamCtl c;
    static DreamEngine e;
    static DreamFx fx;
    c.init();
    e.init();
    fx.init();
    Script s;
    script_tour(s);
    std::stable_sort(s.msg.begin(), s.msg.end(), [](const TMsg &a, const TMsg &b) { return a.t < b.t; });
    const double end_t = 86.0, fade = 1.5;  // PAUSE at 78 s; the last 1.5 s fade out (the reverb still rings)
    const long blocks = (long)(end_t * kControlRate);
    std::vector<float> L, R;
    std::vector<size_t> mark;
    std::vector<uint32_t> mnotes;
    float bl[kBlock], br[kBlock];
    size_t next = 0, sc = 0;
    int nan = 0, over = 0, missed = 0;
    for (long blk = 0; blk < blocks; blk++) {
        const double t = (double)blk / kControlRate;
        for (TTurn &u : s.turn) {  // where the last block's final value landed
            if (u.state != 2) continue;
            u.state = 3;
            int pg, k;
            bool fd;
            dream_slot(u.cc, pg, k, fd);
            const int v = dream_val(c, dream_id(pg, k, fd));
            if (v != u.target) { std::printf("  turn CC %d at %.1f s landed on %d, not %d\n", u.cc, u.b, v, u.target); missed++; }
        }
        while (sc < s.scene.size() && t >= s.scene[sc].t) { mark.push_back(L.size()); mnotes.push_back(c.gen.strikes); sc++; }
        while (next < s.msg.size() && t >= s.msg[next].t) { c.midi(s.msg[next].s, s.msg[next].d1, s.msg[next].d2); next++; }
        for (TTurn &u : s.turn) {
            if (u.state >= 2 || t < u.a) continue;
            int pg, k;
            bool fd;
            dream_slot(u.cc, pg, k, fd);
            if (u.state == 0) { plan_turn(c, pg, k, fd, u.target, u.from, u.end); u.state = 1; }
            const double w = u.b > u.a ? std::min(1.0, (t - u.a) / (u.b - u.a)) : 1.0;
            const int v = u.from + (int)std::lround((u.end - u.from) * w);
            if (v != u.last) { c.midi(0xB0, u.cc, (uint8_t)v); u.last = v; }
            if (w >= 1.0) u.state = 2;
        }
        c.tick();
        e.render(dbus(), bl, br);
        fx.process(bl, br);
        const double left = end_t - t;
        for (int i = 0; i < kBlock; i++) {
            if (!std::isfinite(bl[i]) || !std::isfinite(br[i])) { nan++; bl[i] = br[i] = 0.0f; }
            over += std::fabs(bl[i]) > 1.0f || std::fabs(br[i]) > 1.0f;  // the writer's clamp would act
            const float g = left < fade ? (float)(left / fade) : 1.0f;
            L.push_back(g * bl[i]);
            R.push_back(g * br[i]);
        }
    }
    mark.push_back(L.size());
    mnotes.push_back(c.gen.strikes);
    for (size_t i = 0; i + 1 < mark.size(); i++) {
        const size_t a = mark[i], b = mark[i + 1];
        double s2 = 0;
        float pk = 0;
        for (size_t j = a; j < b; j++) {
            s2 += 0.5 * (L[j] * L[j] + R[j] * R[j]);
            pk = std::max(pk, std::max(std::fabs(L[j]), std::fabs(R[j])));
        }
        const double cl = std::max(click_ratio(L.data(), L.size(), a, b), click_ratio(R.data(), R.size(), a, b));
        const double t0 = a / kSampleRate;
        std::printf("%2d:%04.1f %-84s %3u notes, peak %.3f rms %.3f click %5.1f\n", (int)(t0 / 60), std::fmod(t0, 60.0),
                    s.scene[i].name, mnotes[i + 1] - mnotes[i], pk, std::sqrt(s2 / (double)(b > a ? b - a : 1)), cl);
    }
    write_wav2(path, L, R);
    std::printf("%s: %.1f s, %u notes struck, %u dropped, NaN %d, over 1: %d, turns off target %d\n", path,
                L.size() / kSampleRate, c.gen.strikes, c.dropped, nan, over, missed);
    return 0;
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "dream.wav";
    if (argc > 2 && !std::strcmp(argv[2], "tour")) return run_tour(path);
    static DreamCtl c;
    static DreamEngine e;
    static DreamFx fx;
    c.init();
    e.init();
    fx.init();
    struct Ev { float t; uint8_t s, n, v; };
    std::vector<Ev> phrase;
    const uint8_t c1[4] = {48, 51, 55, 58}, c2[4] = {53, 56, 60, 63};
    for (int i = 0; i < 4; i++) {
        phrase.push_back({0.2f, 0x90, c1[i], 80});
        phrase.push_back({0.7f, 0x80, c1[i], 0});
        phrase.push_back({5.4f, 0x90, c2[i], 76});
        phrase.push_back({5.9f, 0x80, c2[i], 0});
    }
    std::sort(phrase.begin(), phrase.end(), [](const Ev &a, const Ev &b) { return a.t < b.t || (a.t == b.t && a.s < b.s); });
    const long per = (long)(10.5f * kControlRate), tail = (long)(4.0f * kControlRate);
    std::vector<float> L, R;
    float bl[kBlock], br[kBlock];
    for (int p = 0; p <= kNumDPresets; p++) {
        const bool last = p == kNumDPresets;
        if (!last) c.apply_preset(p);
        else c.paused = true;  // the tail: no new notes
        const size_t from = L.size();
        const uint32_t s0 = c.gen.strikes;
        size_t next = 0;
        for (long b = 0; b < (last ? tail : per); b++) {
            const float t = (float)b / kControlRate;
            while (!last && next < phrase.size() && phrase[next].t <= t) {
                c.midi(phrase[next].s, phrase[next].n, phrase[next].v);
                next++;
            }
            c.tick();
            e.render(dbus(), bl, br);
            fx.process(bl, br);
            for (int i = 0; i < kBlock; i++) { L.push_back(bl[i]); R.push_back(br[i]); }
        }
        double s2 = 0;
        float pk = 0;
        for (size_t i = from; i < L.size(); i++) {
            s2 += 0.5 * (L[i] * L[i] + R[i] * R[i]);
            pk = std::max(pk, std::max(std::fabs(L[i]), std::fabs(R[i])));
        }
        std::printf("%-17s %3u notes, peak %.3f rms %.3f\n", last ? "tail" : kDPresets[p].name, c.gen.strikes - s0, pk,
                    std::sqrt(s2 / (double)(L.size() - from)));
    }
    write_wav2(path, L, R);
    std::printf("%s: %.1f s\n", path, L.size() / kSampleRate);
    return 0;
}
