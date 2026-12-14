// Host render of the groove patch: the same controller, looper, drums, synth
// and mixer code as the board (lib/groove_*.h, with the Elements reverb from
// the firmware tree), driven by MIDI as the Launchkey would send it:
//   1. upper button right of the pads + pad 13: broken-beat drums for the 4-bar loop
//      (120 BPM, the style's tempo)
//   2. Record (starts the loop), play a pushed ii-V-iii-vi in E flat
//      (Fm9, Bb13, Gm9, Cm9, 3 + 5 beats each pair, as apc-chord's broken
//      beat progression), Record off
//   3. the loop plays on: drums and the recorded chords
//   make render_groove && ./tests/render_groove out.wav [kit dir] [preset] [drums|chords|tour|demo|perform|jazz]
// "tour": instead, each of the 16 styles for one lap, drums only, with its levels.
// "demo": the chords recorded over broken beat in lap 1, then one lap per
// setting: as written, SPARSE, BUSY, EVOLVE, a variation, and three laps of
// the PROGRESSION page (the recorded chords erased: ii-V-I-VI in E flat,
// then pushed with a rhythm, then WANDER major).
// "perform": the chords recorded over broken beat in lap 1, then the synth
// (WAVE and SHAPE on Track < >, LFO RATE and DEPTH, CRUSH), the BEAT page's
// KICK TUNE, SNARE TUNE and HAT DECAY, the PERFORM pads (REPEAT 1/4 1/8
// 1/16, KILL KICK and SNARE, FILL) and the scenes (SCENE 1 stored, a new
// style, SCENE 1 and SCENE 2 recalled on bar lines). Every control is the
// MIDI message the Launchkey sends; knobs and faders move as a hand turns
// them, through the controller's pickup.
// "jazz": the PROGRESSION page: four sections of two laps, each a
// broken-beat style and a synth preset under a progression of 4-note
// voicings (ii-V-I-VI over broken ride, i-iv-VII-III in F over broken
// deep with a melody on the keys, IV-iii-ii-V in D pushed in fourths over
// broken triplet, WANDER minor over broken dusty), one more setting in each
// second lap.
// Both print each scene's start, peak, rms and tests/click_metric.h's ratio.
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <dirent.h>

#include "../lib/grains_bank.h"
#include "../lib/groove_mix.h"
#include "click_metric.h"

using namespace freak;

// ---- perform and jazz: a script of Launchkey messages at loop beats
// (beats since Play, so a style's new tempo keeps the script on the beat).
struct TMsg { double beat; uint8_t s, d1, d2; };
// A knob or fader turned from b0 to b1 towards target (see plan_turn).
struct TTurn { double b0, b1; uint8_t cc; int target, from, end, last, state; };
struct TScene { double beat; const char *name; };
struct TChord { double at, len; uint8_t n[4]; };
struct Script {
    std::vector<TMsg> msg;
    std::vector<TTurn> turn;
    std::vector<TScene> scene;
    uint8_t fbtn[9] = {0, 0, 0, 0, 0, 0, 0, 0, 0};  // fader buttons toggle 127 / 0 (factory mode)
    void cc(double b, uint8_t s, uint8_t d1, uint8_t d2) { msg.push_back({b, s, d1, d2}); }
    void press(double b, uint8_t d1) { cc(b, 0xBF, d1, 127); cc(b, 0xBF, d1, 0); }  // a ch 16 button
    void button(double b, int n) { fbtn[n - 1] ^= 127; cc(b, 0xB0, (uint8_t)(10 + n), fbtn[n - 1] ? 127 : 0); }
    void hold(double b0, double b1, uint8_t on, uint8_t note) { cc(b0, on, note, 100); cc(b1, (uint8_t)(on - 0x10), note, 0); }
    void tap(double b, uint8_t on, uint8_t note) { hold(b, b, on, note); }
    void knob(double b0, double b1, uint8_t c, int target) { turn.push_back({b0, b1, c, target, 0, 0, -1, 0}); }
    void at(double b, const char *name) { scene.push_back({b, name}); }
    void chords(double base, const TChord *ch, int n) {
        for (int i = 0; i < n; i++)
            for (int j = 0; j < 4; j++) {
                cc(base + ch[i].at, 0x90, ch[i].n[j], (uint8_t)(92 - 6 * j));
                cc(base + ch[i].at + ch[i].len, 0x80, ch[i].n[j], 0);
            }
    }
};

// The Drum-mode pad note of kit pad k (inverse of GrooveCtl::drum_pad).
static uint8_t kit_pad_note(int k) {
    for (int n = 36; n <= 51; n++)
        if (GrooveCtl::drum_pad((uint8_t)n) == k) return (uint8_t)n;
    return 36;
}
// STYLE (the upper button right of the pads) held + Drum pad st + 1.
static void style_msgs(Script &s, double b, int st) {
    s.cc(b, 0xBF, 104, 127);
    s.cc(b, 0x99, kit_pad_note(st), 100);
    s.cc(b, 0x99, kit_pad_note(st), 0);
    s.cc(b, 0xBF, 104, 0);
}

// Which page and knob (or fader) a ch 1 CC moves in groove; false if neither.
static bool groove_slot(uint8_t cc, int &pg, int &k, bool &fader) {
    fader = false;
    const int pc = pot_cc(cc);
    if (pc >= 0) { const int m = pc >> 3; pg = m == POT_SOUND ? GV_SYNTH : m == POT_MOD ? GV_PROG : GV_GROOVE; k = pc & 7; return true; }
    if (cc >= kBeatCC0 && cc < kBeatCC0 + 8) { pg = GV_BEAT; k = cc - kBeatCC0; return true; }
    if (cc >= 71 && cc <= 79) { pg = 0; k = cc - 71; fader = true; return true; }
    return false;
}

// The sweep a hand makes to bring knob k of page pg (or fader k) to target:
// it starts where the physical control is (never moved: at the stored
// value, so the pickup catches at once) and ends on the CC value at which
// the controller's pickup (Launchkey::follow, after the reanchoring a page
// change does) lands on target, found by simulating the sweep through every
// value for each candidate end. The renderer checks where it really landed.
template <class C>
static void plan_turn(const C &c, int pg, int k, bool fader, int target, int &from, int &end) {
    uint8_t val0, aval0;
    bool picked0;
    int16_t anc0;
    if (fader) {
        val0 = c.fader[k]; picked0 = c.fpicked[k]; anc0 = c.fanchor_phys[k]; aval0 = c.fanchor_val[k];
        from = c.fphys_known[k] ? c.fphys[k] : val0;
    } else {
        val0 = c.knob[pg][k];
        if (pg != c.page) {  // set_page's reanchor_knobs
            const int d = (int)c.phys[k] - (int)val0;
            picked0 = c.phys_known[k] && d >= -2 && d <= 2;
            anc0 = c.phys_known[k] ? c.phys[k] : -1;
            aval0 = val0;
        } else {
            picked0 = c.picked[pg][k]; anc0 = c.anchor_phys[pg][k]; aval0 = c.anchor_val[pg][k];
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

static void script_perform(Script &s) {
    static const TChord prog[4] = {{0.0, 2.75, {56, 60, 63, 67}},    // Fm9, as the default render
                                   {3.0, 4.75, {56, 62, 67, 72}},    // Bb13
                                   {8.0, 2.75, {58, 62, 65, 69}},    // Gm9
                                   {11.0, 4.75, {51, 55, 58, 62}}};  // Cm9
    const uint8_t top = 0x9C, bot = 0x9B;  // PERFORM pads: note on, ch 13 / ch 12
    // lap 1 (beats 0-16): broken beat, Record, the chords, Record off
    s.at(0, "chords recorded over broken beat (WAVE saw)");
    style_msgs(s, 0, kStyleBrokenBeat);
    s.press(0, 117);
    s.chords(0, prog, 4);
    s.press(16, 117);
    // lap 2: Track < steps the wave; Track > the shape level
    s.at(16, "WAVE triangle");
    s.press(16, 102);
    s.at(24, "WAVE pulse, SHAPE 2 (the LFO moves its width), LFO RATE slower");
    s.press(24, 102); s.press(24, 103); s.press(24, 103);
    s.knob(24, 26, 21, 70);
    // lap 3
    s.at(32, "WAVE sine, SHAPE 3 (the LFO moves its brightness), LFO RATE rising");
    s.press(32, 102); s.press(32, 103);
    s.knob(32, 44, 21, 105);
    // lap 4
    s.at(48, "WAVE saw, SHAPE 0, LFO DEPTH on the cutoff");
    s.press(48, 102); s.press(48, 103);
    s.knob(48, 49, 21, 60);
    s.knob(48, 52, 22, 55);
    s.at(56, "CRUSH up (fader 8)");
    s.knob(56, 62, 78, 95);
    // lap 5: CRUSH and LFO DEPTH back, then the BEAT page (pot mode 4)
    s.at(64, "BEAT: KICK TUNE down, SNARE TUNE up, HAT DECAY short");
    s.knob(64, 64.5, 78, 0);
    s.knob(64, 64.5, 22, 0);
    s.knob(64.5, 66.5, kBeatCC0 + BK_KICKTUNE, 16);
    s.knob(68, 70, kBeatCC0 + BK_SNARETUNE, 110);
    s.knob(72, 74, kBeatCC0 + BK_HATDECAY, 0);
    s.knob(78.5, 79.5, kBeatCC0 + BK_KICKTUNE, 64);
    s.knob(78.5, 79.5, kBeatCC0 + BK_SNARETUNE, 64);
    s.knob(78.5, 79.5, kBeatCC0 + BK_HATDECAY, 127);
    // lap 6: the PERFORM pads, held
    s.at(80, "PERFORM: REPEAT 1/4, REPEAT 1/8, REPEAT 1/16");
    s.hold(82, 84, top, patch_pad_note(PT_REP4));
    s.hold(85, 86, top, patch_pad_note(PT_REP8));
    s.hold(86, 87, top, patch_pad_note(PT_REP16));
    s.at(88, "PERFORM: KILL KICK, KILL SNARE, then FILL");
    s.hold(88, 92, top, patch_pad_note(PT_KILLKICK));
    s.hold(90, 92, top, patch_pad_note(PT_KILLSNARE));
    s.hold(92, 95.85, top, patch_pad_note(PT_FILL));
    // laps 7-8: STYLE held + SCENE 1 stores the loop, + Drum pad 10 writes
    // broken congas (124 BPM); SCENE 2 stores that; SCENE 1 and 2 recalled
    // (each on the next bar line); Stop
    s.at(96, "SCENE 1 stored, STYLE broken congas");
    s.cc(95.9, 0xBF, 104, 127);
    s.tap(95.9, bot, patch_pad_note(PB_SCENE1));
    s.cc(95.9, 0x99, kit_pad_note(9), 100);
    s.cc(95.9, 0x99, kit_pad_note(9), 0);
    s.cc(95.9, 0xBF, 104, 0);
    s.cc(100, 0xBF, 104, 127);
    s.tap(100, bot, patch_pad_note(PB_SCENE2));
    s.cc(100, 0xBF, 104, 0);
    s.tap(110, bot, patch_pad_note(PB_SCENE1));
    s.at(112, "SCENE 1 back on the bar line");
    s.tap(118, bot, patch_pad_note(PB_SCENE2));
    s.at(120, "SCENE 2 on the bar line");
    s.press(128, 116);
}

// The knob value at the centre of zone z of n (knob_zone(v, n) = v n / 128):
// v = floor((128 z + 64) / n) gives 128 z <= v n <= 128 z + 64 < 128 (z + 1)
// for n <= 65.
static int zone_val(int z, int n) { return (128 * z + 64) / n; }

// The PROGRESSION page (pot mode 2): four sections of two laps, each a
// broken-beat style and a synth preset under one progression, set before
// the section's bar line, and one more setting in its second lap. Nothing is
// recorded: the clock runs from Play.
static void script_jazz(Script &s, int preset) {
    struct Sec {
        int style, synth, prog, key, changes, colour, voicing;  // key: -1 none, else a key below the split
        const char *first, *second;
    };
    static const Sec sec[4] = {
        {8, 5, 1, -1, CH_BAR, CO_NINTHS, VO_CLOSE,
         "PROGRESSION 1 (ii-V-I-VI) in C over broken ride, a chord a bar, ninths, close; synth dark keys",
         "RHYTHM pushes, LENGTH short"},
        {15, 2, 2, 41, CH_BAR, CO_SEVENTHS, VO_DROP2,
         "PROGRESSION 2 (i-iv-VII-III) in F (low F) over broken deep, sevenths, drop 2; synth soft pad",
         "a melody on the keys above the split"},
        {6, 7, 3, 38, CH_PUSHED, CO_NINTHS, VO_FOURTHS,
         "PROGRESSION 3 (IV-iii-ii-V) in D (low D) over broken triplet, pushed, fourths; synth reso sweep",
         "RHYTHM eighths, LENGTH medium, VARIATION 0.7"},
        {7, 0, PROG_WANDER_MIN, 36, CH_HALF, CO_THIRTEENTHS, VO_SPREAD,
         "WANDER minor in C (low C) over broken dusty, 2 a bar, thirteenths, spread; synth warm brass",
         "RHYTHM the 16th figure, LENGTH short, VARIATION 1, CRUSH up"},
    };
    const uint8_t P = 41;  // CC of the PROGRESSION page's knob 1
    int cur = preset;
    for (int k = 0; k < 4; k++) {
        const Sec &q = sec[k];
        const double S = 32.0 * k;
        // PROGRESSION, CHANGES and the key latch at the bar line, or 2 16ths
        // before it when the changes playing are pushed: in by S - 0.75. The
        // others act at the next 8th (or strike): after the last one before
        // the latch they leave the last section's sound alone, and are in for
        // the new section's first chord (S - 0.5 after pushed changes, else
        // S). Section 1: in the pre-roll, before Play.
        const double a0 = k == 0 ? -2.0 : S - 2.0, a1 = k == 0 ? -1.0 : S - 1.0;
        const bool after_push = k > 0 && sec[k - 1].changes == CH_PUSHED;
        const double b0 = k == 0 ? -2.0 : after_push ? S - 0.95 : S - 0.45;
        const double b1 = k == 0 ? -1.0 : after_push ? S - 0.6 : S - 0.15;
        s.knob(a0, a1, P + PK_PROG, zone_val(q.prog, NUM_PROG_ZONES));
        s.knob(a0, a1, P + PK_CHANGES, zone_val(q.changes, NUM_CHANGES));
        if (q.key >= 0) s.tap(k == 0 ? 0 : S - 0.9, 0x90, (uint8_t)q.key);
        s.knob(b0, b1, P + PK_COLOUR, zone_val(q.colour, NUM_COLOURS));
        s.knob(b0, b1, P + PK_VOICING, zone_val(q.voicing, NUM_VOICINGS));
        s.knob(b0, b1, P + PK_RHYTHM, 0);
        s.knob(b0, b1, P + PK_LENGTH, 127);
        s.knob(b0, b1, P + PK_VARIATION, 0);
        const double t = k == 0 ? 0.0 : S - 0.1;
        for (; cur != q.synth; cur = (cur + 1) % kNumSynthPresets) s.button(t, 9);  // NEXT PRESET
        style_msgs(s, t, q.style);
        if (k == 0) s.press(0, 115);  // Play
        s.at(S, q.first);
        s.at(S + 16, q.second);
        // The CHORDS fader (5) evens the presets out: dark keys decays and
        // is dark, soft pad sustains bright; the others in between.
        if (k == 0) s.knob(-2.0, -1.0, 75, 127);
        if (k == 1) s.knob(S - 0.45, S - 0.15, 75, 50);
        if (k == 2) s.knob(S - 0.08, S, 75, 100);
        switch (k) {  // the second lap's setting
        case 0:
            s.knob(S + 15.55, S + 15.85, P + PK_RHYTHM, zone_val(6, kNumRhythms + 1));  // pushes
            s.knob(S + 16.4, S + 16.65, P + PK_LENGTH, 55);  // 364 ticks, after the tie on the bar line
            break;
        case 1: {  // F minor over Fm7 Bbm7 Eb7 Abmaj7: one note, at most two
            static const TChord mel[] = {
                {0.0, 0.9, {72}}, {1.5, 0.45, {75}}, {2.0, 1.4, {77}},
                {4.5, 0.45, {73}}, {5.0, 0.9, {77}}, {6.0, 1.4, {80}},
                {8.0, 0.9, {79}}, {9.0, 0.45, {77}}, {9.5, 0.45, {75}}, {10.0, 1.4, {73}},
                {12.0, 1.9, {72}}, {12.0, 1.9, {75}}, {14.5, 1.0, {79}},
            };
            for (const TChord &m : mel) {
                s.cc(S + 16 + m.at, 0x90, m.n[0], 96);
                s.cc(S + 16 + m.at + m.len, 0x80, m.n[0], 0);
            }
            break;
        }
        case 2:
            s.knob(S + 15.55, S + 15.85, P + PK_RHYTHM, zone_val(2, kNumRhythms + 1));  // eighths
            s.knob(S + 15.85, S + 15.97, P + PK_LENGTH, 75);
            s.knob(S + 15.55, S + 15.85, P + PK_VARIATION, 89);
            break;
        case 3:
            s.knob(S + 15.55, S + 15.85, P + PK_RHYTHM, zone_val(7, kNumRhythms + 1));  // the 16th figure
            s.knob(S + 15.85, S + 15.97, P + PK_LENGTH, 40);
            s.knob(S + 15.55, S + 15.85, P + PK_VARIATION, 127);
            s.knob(S + 16, S + 20, 78, 64);  // CRUSH over the first bar
            break;
        }
    }
    s.press(128, 116);  // Stop
}

struct FileReader {
    FILE *f;
    uint32_t read(uint32_t off, uint8_t *buf, uint32_t n) {
        if (fseek(f, off, SEEK_SET) != 0) return 0;
        return (uint32_t)fread(buf, 1, n, f);
    }
};
struct HeapAlloc { void *operator()(uint32_t n) { return malloc(n); } };

static void write_wav2(const char *path, const std::vector<float> &l, const std::vector<float> &r) {
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    const uint32_t n = (uint32_t)l.size(), bytes = n * 4;
    auto u32 = [&](uint32_t v) { fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { fwrite(&v, 2, 1, f); };
    fwrite("RIFF", 1, 4, f); u32(36 + bytes); fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32(48000); u32(48000 * 4); u16(4); u16(16);
    fwrite("data", 1, 4, f); u32(bytes);
    for (uint32_t i = 0; i < n; i++) {
        const int16_t s[2] = {(int16_t)lrintf(l[i] * 32767), (int16_t)lrintf(r[i] * 32767)};
        fwrite(s, 2, 2, f);
    }
    fclose(f);
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "groove.wav";
    const char *dir = argc > 2 ? argv[2] : "objects/kit_bb";
    const int preset = argc > 3 ? atoi(argv[3]) : 0;
    const char *solo = argc > 4 ? argv[4] : "";  // "drums" or "chords": mute the other
    const char *kits = argc > 5 ? argv[5] : 0;   // a folder with kit2 ... kit16 (the bank kits, as the card's /kit2 ... /kit16)

    static std::vector<int16_t> builtin(builtin_total());
    Kit &k = kit();
    kit_init(k, builtin.data());
    static const char *names[kNumPads] = {"01_kick", "02_snare", "03_ghost", "04_clap", "05_chat", "06_ohat", "07_rim", "08_shake",
                                         "09_kick2", "10_snr2", "11_snap", "12_rim8", "13_chat9", "14_conga", "15_tom", "16_ride"};
    std::vector<uint32_t> stage((kMaxBlockAlign + kStage) / 4);
    int loaded = 0;
    for (int p = 0; p < kNumPads; p++) {
        char fn[512];
        snprintf(fn, sizeof fn, "%s/%s.wav", dir, names[p]);
        FILE *f = fopen(fn, "rb");
        if (!f) continue;
        fseek(f, 0, SEEK_END);
        const uint32_t size = (uint32_t)ftell(f);
        FileReader rd = {f};
        HeapAlloc alloc;
        const GrainSource s = load_wav(rd, size, (uint8_t *)stage.data(), alloc);
        fclose(f);
        if (s.len > 0) { kit_publish(k, p, s); loaded++; }
    }
    printf("kit: %d of 16 pads from %s\n", loaded, dir);
    // The bank kits, as the board's loader: <kits>/kit2 ... <kits>/kit16,
    // NN_name.wav (any case) to bank b's pad NN; without them, a bank's
    // styles play the first kit.
    if (kits) {
        for (int b = 1; b < kKitBanks; b++) {
            char d2[1024];
            snprintf(d2, sizeof d2, "%s/kit%d", kits, b + 1);
            DIR *dd = opendir(d2);
            if (!dd) continue;
            int n2 = 0;
            while (const dirent *e = readdir(dd)) {
                const char *nm = e->d_name, *dot = strrchr(nm, '.');
                if (!dot || strcasecmp(dot, ".wav") || nm[0] < '0' || nm[0] > '9' || nm[1] < '0' || nm[1] > '9') continue;
                const int p = (nm[0] - '0') * 10 + (nm[1] - '0') - 1;
                if (p < 0 || p >= kNumPads || k.bank_file[b - 1][p]) continue;
                char fn[2048];
                snprintf(fn, sizeof fn, "%s/%s", d2, nm);
                FILE *f = fopen(fn, "rb");
                if (!f) continue;
                fseek(f, 0, SEEK_END);
                const uint32_t size = (uint32_t)ftell(f);
                FileReader rd = {f};
                HeapAlloc alloc;
                const GrainSource s = load_wav(rd, size, (uint8_t *)stage.data(), alloc);
                fclose(f);
                if (s.len > 0) { kit_bank_publish(k, b, p, s); n2++; }
            }
            closedir(dd);
            printf("kit %d: %d of 16 pads from %s\n", b + 1, n2, d2);
        }
    }

    static GrooveCtl c;
    c.init();
    c.apply_preset(preset);
    // GROOVE page knobs (as if turned): delay 3/16 (dotted 1/8), some reverb.
    c.knob[GV_GROOVE][GK_DTIME] = 50;  // zone 2: dotted 1/8
    c.knob[GV_GROOVE][GK_DFB] = 45;
    c.knob[GV_GROOVE][GK_DLEVEL] = 55;
    c.knob[GV_GROOVE][GK_RLEVEL] = 60;
    c.knob[GV_GROOVE][GK_RTIME] = 70;
    if (!strcmp(solo, "drums")) c.mute[GB_MCHORDS] = true;
    if (!strcmp(solo, "chords")) for (int i = 0; i < NUM_DRUM_GROUPS; i++) c.mute[i] = true;

    static Drums drums;
    drums.init();
    static Synth synth;
    synth.init();
    static Chorus chorus;
    chorus.init();
    static std::vector<float> dmem_l(kGrooveDelayLen), dmem_r(kGrooveDelayLen);
    static std::vector<uint16_t> rmem(kReverbBytes / 2);
    static elements::Reverb reverb;
    reverb.Init(rmem.data());
    static GrooveMix mix;
    mix.init(dmem_l.data(), dmem_r.data(), &reverb);

    std::vector<float> L, R;
    double sum = 0;
    float peak = 0;
    int nan = 0, drum_hits = 0, note_ons = 0;
    // One block of the whole patch, appended to L, R.
    auto block = [&]() {
        c.tick();
        const GrooveBus &b = gbus_groove();
        drum_hits += b.out.nd;
        for (int i = 0; i < b.out.nn; i++) note_ons += b.out.ntype[i] == EV_ON;
        float dl[kBlock], dr[kBlock], dsl[kBlock], dsr[kBlock], mono[kBlock], sl[kBlock], sr[kBlock], ssl[kBlock], ssr[kBlock], l[kBlock], r[kBlock];
        groove_drums_block(drums, b, dl, dr, dsl, dsr);
        groove_synth_block(synth, chorus, b, mono, sl, sr, ssl, ssr);
        mix.process(b, dl, dr, dsl, dsr, sl, sr, ssl, ssr, l, r);
        for (int i = 0; i < kBlock; i++) {
            if (!std::isfinite(l[i]) || !std::isfinite(r[i])) { nan++; l[i] = r[i] = 0; }
            L.push_back(l[i]);
            R.push_back(r[i]);
            sum += l[i] * l[i] + r[i] * r[i];
            peak = std::fmax(peak, std::fmax(std::fabs(l[i]), std::fabs(r[i])));
        }
    };
    // The pad note of kit pad k (inverse of GrooveCtl::drum_pad).
    auto pad_note = [](int k) {
        for (int n = 36; n <= 51; n++)
            if (GrooveCtl::drum_pad((uint8_t)n) == k) return n;
        return 36;
    };
    int sel_bank = 0;  // the bank the gestures below selected (c.bank follows at the next tick)
    auto style = [&](int s) {  // style s: its bank (both buttons right of the pads + pad), then STYLE + pad
        const int bk = s / kStylesPerBank;
        if (bk != sel_bank) {
            c.midi(0xBF, 104, 127); c.midi(0xBF, 105, 127);
            const uint8_t bn = (uint8_t)pad_note(bk);
            c.midi(0x99, bn, 100); c.midi(0x99, bn, 0);
            c.midi(0xBF, 105, 0); c.midi(0xBF, 104, 0);
            sel_bank = bk;
        }
        c.midi(0xBF, 104, 127);
        const uint8_t nt = (uint8_t)pad_note(s % kStylesPerBank);
        c.midi(0x99, nt, 100); c.midi(0x99, nt, 0);
        c.midi(0xBF, 104, 0);
    };

    if (!strcmp(solo, "style")) {
        // One style for a few bars from Play, then 0.3 s of tail (to audition
        // a kit's samples): argv[6] the style 1..64 (bank b: 16 b - 15 .. 16 b), argv[7]
        // the bars (default 2).
        const int s = argc > 6 ? atoi(argv[6]) - 1 : 0;
        const int bars = argc > 7 ? atoi(argv[7]) : 2;
        if (s < 0 || s >= kNumStyles || bars < 1) {
            fprintf(stderr, "style: 1..%d, bars >= 1\n", kNumStyles);
            return 1;
        }
        style(s);
        block();  // the style press is handled in this block
        const size_t from = L.size();
        c.midi(0xBF, 115, 127);
        const double tpb = (double)c.g.clock.inc / 4294967296.0;
        const long n = (long)std::ceil(bars * c.g.loop.len() / (4.0 * tpb));
        for (long i = 0; i < n; i++) block();
        c.midi(0xBF, 116, 127);
        for (long i = 0; i < (long)(0.3f * kControlRate); i++) block();
        L.erase(L.begin(), L.begin() + from);
        R.erase(R.begin(), R.begin() + from);
        write_wav2(path, L, R);
        printf("%s: %s, %d bars, %.2f s, NaN %d, peak %.3f\n", path, kStyles[s].name, bars, L.size() / kSampleRate, nan, peak);
        return 0;
    }

    const int tour_bank = !strcmp(solo, "tour") ? 0 : !strcmp(solo, "jungle") ? 1 : !strcmp(solo, "soul") ? 2 : !strcmp(solo, "hiphop") ? 3 : -1;
    if (tour_bank >= 0 && tour_bank < kStyleBanks) {
        // Each style of a bank as the patch writes it: one lap (4 bars) at
        // its own tempo, swing and drunk, then 0.5 s of tail; levels per
        // style. tour: bank 1; jungle: bank 2; soul: bank 3; hiphop: bank 4
        // (each on its kit if the kits folder has it).
        const int s0 = tour_bank * kStylesPerBank;
        for (int s = s0; s < s0 + kStylesPerBank; s++) {
            style(s);
            block();  // the style press is handled in this block
            c.midi(0xBF, 115, 127);
            const size_t from = L.size();
            const double tpb = (double)c.g.clock.inc / 4294967296.0;
            const long laps = (long)std::ceil(c.g.loop.len() / tpb);
            const int hits0 = drum_hits;
            float pk = 0;
            for (long i = 0; i < laps; i++) block();
            c.midi(0xBF, 116, 127);
            for (long i = 0; i < (long)(0.5f * kControlRate); i++) block();
            double s2 = 0;
            for (size_t i = from; i < L.size(); i++) {
                s2 += L[i] * L[i] + R[i] * R[i];
                pk = std::fmax(pk, std::fmax(std::fabs(L[i]), std::fabs(R[i])));
            }
            printf("%2d %-17s at %6.2f s, %3.0f BPM swing %3d drunk %3d: %3d hits, rms %.3f, peak %.3f\n", s % kStylesPerBank + 1,
                   kStyles[s].name, from / kSampleRate,
                   c.g.clock.bpm, kStyles[s].swing, kStyles[s].drunk, drum_hits - hits0,
                   std::sqrt(s2 / (2.0 * (L.size() - from))), pk);
        }
        write_wav2(path, L, R);
        printf("%s: %.1f s, NaN %d, peak %.3f\n", path, L.size() / kSampleRate, nan, peak);
        return 0;
    }

    if (!strcmp(solo, "perform") || !strcmp(solo, "jazz")) {
        Script s;
        if (!strcmp(solo, "perform")) script_perform(s);
        else script_jazz(s, preset);
        std::stable_sort(s.msg.begin(), s.msg.end(), [](const TMsg &a, const TMsg &b) { return a.beat < b.beat; });
        std::stable_sort(s.scene.begin(), s.scene.end(), [](const TScene &a, const TScene &b) { return a.beat < b.beat; });
        std::vector<size_t> mark;  // the sample where each scene starts
        size_t next = 0, sc = 0;
        bool started = false;
        int missed = 0;
        const long tail = (long)(2.0f * kControlRate);
        long after_stop = -1;
        // The pre-roll: a script's negative beats run before Play, at 120 BPM,
        // with the clock stopped (silent: checked), and are cut from the file.
        double pb = 0;
        for (const TMsg &m : s.msg) pb = std::min(pb, m.beat);
        for (const TTurn &t : s.turn) pb = std::min(pb, t.b0);
        bool rolled = false;
        for (long blk = 0; after_stop < tail; blk++) {
            const bool run = c.g.clock.running;
            if (run) started = true;
            const double nb = run ? (double)c.g.now() / kPPQ : pb;
            // before the first Play the pre-roll's beats are due; after Stop nothing is
            auto due = [&](double b) { return run ? nb >= b : (!started && b <= nb); };
            if (!started && !rolled && nb >= 0) {
                float pre = 0;
                for (size_t i = 0; i < L.size(); i++) pre = std::fmax(pre, std::fmax(std::fabs(L[i]), std::fabs(R[i])));
                if (pre > 0) printf("  the pre-roll was not silent: peak %.3g\n", pre);
                L.clear();
                R.clear();
                rolled = true;
            }
            for (TTurn &t : s.turn) {  // where the last block's final value landed
                if (t.state != 2) continue;
                int pg, k;
                bool fd;
                groove_slot(t.cc, pg, k, fd);
                const int v = fd ? c.fader[k] : c.knob[pg][k];
                if (v != t.target) { printf("  turn CC %d at beat %.2f landed on %d, not %d\n", t.cc, t.b1, v, t.target); missed++; }
                t.state = 3;
            }
            while (sc < s.scene.size() && due(s.scene[sc].beat)) { mark.push_back(L.size()); sc++; }
            while (next < s.msg.size() && due(s.msg[next].beat)) {
                c.midi(s.msg[next].s, s.msg[next].d1, s.msg[next].d2);
                next++;
            }
            for (TTurn &t : s.turn) {
                if (t.state >= 2 || !due(t.b0)) continue;
                int pg, k;
                bool fd;
                groove_slot(t.cc, pg, k, fd);
                if (t.state == 0) { plan_turn(c, pg, k, fd, t.target, t.from, t.end); t.state = 1; }
                const double u = t.b1 > t.b0 ? std::min(1.0, (nb - t.b0) / (t.b1 - t.b0)) : 1.0;
                const int v = t.from + (int)std::lround((t.end - t.from) * u);
                if (v != t.last) { c.midi(0xB0, t.cc, (uint8_t)v); t.last = v; }
                if (u >= 1.0) t.state = 2;
            }
            block();
            if (!started && !c.g.clock.running) pb += 2.0 / kControlRate;
            if (started && !c.g.clock.running) after_stop++;
            if (blk > 10 * 60 * (long)kControlRate) break;  // safety
        }
        // the tail's last 0.3 s fade out: the file ends while the reverb rings
        const size_t nf = (size_t)(0.3f * kSampleRate);
        for (size_t i = 0; i < nf && i < L.size(); i++) {
            const float g = (float)i / (float)nf;
            L[L.size() - 1 - i] *= g;
            R[R.size() - 1 - i] *= g;
        }
        mark.push_back(L.size());
        int clamped = 0;
        for (size_t i = 0; i < L.size(); i++) clamped += std::fabs(L[i]) >= 0.9989f || std::fabs(R[i]) >= 0.9989f;
        for (size_t i = 0; i + 1 < mark.size(); i++) {
            const size_t a = mark[i], b = mark[i + 1];
            double s2 = 0;
            float pk = 0;
            for (size_t j = a; j < b; j++) {
                s2 += 0.5 * (L[j] * L[j] + R[j] * R[j]);
                pk = std::fmax(pk, std::fmax(std::fabs(L[j]), std::fabs(R[j])));
            }
            const double cl = std::max(click_ratio(L.data(), L.size(), a, b), click_ratio(R.data(), R.size(), a, b));
            const double t0 = a / kSampleRate;
            printf("%2d:%04.1f %-82s peak %.3f rms %.3f click %5.1f\n", (int)(t0 / 60), std::fmod(t0, 60.0),
                   i < s.scene.size() ? s.scene[i].name : "tail", pk, std::sqrt(s2 / (double)(b > a ? b - a : 1)), cl);
        }
        write_wav2(path, L, R);
        printf("%s: %.1f s, synth preset %s, %d drum hits, %d note-ons, peak %.3f, NaN %d, clamped %d, turns off target %d\n",
               path, L.size() / kSampleRate, kSynthPresets[c.preset].name, drum_hits, note_ons, peak, nan, clamped, missed);
        return 0;
    }

    style(kStyleBrokenBeat);
    c.midi(0xBF, 117, 127);  // Record: starts the loop

    // MIDI as played: the chords in lap 1 (beats from the loop start), Record
    // off at the end of lap 1, Stop after lap 3.
    struct Midi { uint32_t at; uint8_t s, d1, d2; };
    struct Chord { float at, len; uint8_t n[4]; };
    const Chord prog[4] = {{0.0f, 2.75f, {56, 60, 63, 67}},    // Fm9  (Ab C Eb G)
                           {3.0f, 4.75f, {56, 62, 67, 72}},    // Bb13 (Ab D G C), pushed: 3 + 5 beats
                           {8.0f, 2.75f, {58, 62, 65, 69}},    // Gm9  (Bb D F A)
                           {11.0f, 4.75f, {51, 55, 58, 62}}};  // Cm9  (Eb G Bb D)
    std::vector<Midi> midi;
    for (const Chord &ch : prog)
        for (int j = 0; j < 4; j++) {
            midi.push_back({(uint32_t)(ch.at * kPPQ), 0x90, ch.n[j], (uint8_t)(92 - 6 * j)});
            midi.push_back({(uint32_t)((ch.at + ch.len) * kPPQ), 0x80, ch.n[j], 0});
        }
    const uint32_t len = 4 * kBarTicks;
    midi.push_back({len, 0xBF, 117, 127});      // Record off
    const bool demo = !strcmp(solo, "demo");
    midi.push_back({(demo ? 9u : 3u) * len, 0xBF, 116, 127});  // Stop
    std::sort(midi.begin(), midi.end(), [](const Midi &a, const Midi &b) { return a.at < b.at; });

    // demo: the settings of each lap, as knob values (or a PERFORM pad)
    auto demo_lap = [&](uint32_t lap) {
        c.knob[GV_BEAT][BK_DENSITY] = 64;
        c.knob[GV_BEAT][BK_EVOLVE] = 0;
        const char *what = "";
        switch (lap) {
        case 1: what = "as written, chords as recorded"; break;
        case 2: c.knob[GV_BEAT][BK_DENSITY] = 25; what = "DENSITY 0.2 (SPARSE)"; break;
        case 3: c.knob[GV_BEAT][BK_DENSITY] = 102; what = "DENSITY 0.8 (BUSY)"; break;
        case 4: c.knob[GV_BEAT][BK_EVOLVE] = 76; what = "EVOLVE 0.6"; break;
        case 5: c.midi(0x9B, 67, 100); c.midi(0x8B, 67, 0); what = "a VARIATION"; break;
        case 6: what = "chords erased; PROGRESSION 1 (ii-V-I-VI) in E flat, a chord a bar, ninths, close"; break;
        case 7: what = "PROGRESSION: pushed, drop 2, RHYTHM off-beats, LENGTH short"; break;
        case 8: what = "PROGRESSION: WANDER major, 2 a bar, thirteenths, spread, RHYTHM eighths, VARIATION 0.8"; break;
        default: return;
        }
        printf("lap %u at %.1f s: %s\n", lap + 1, L.size() / kSampleRate, what);
    };
    // demo, laps 7-9: the PROGRESSION page, set just before the lap's bar
    // line (PROGRESSION, CHANGES and the key latch there, or 2 16ths before
    // it while the changes are pushed: lap 9 comes after pushed changes).
    const uint32_t lead[3] = {kPPQ / 8, kPPQ / 8, 5 * kPPQ / 8};
    uint32_t prog_done = 6;
    auto demo_prog = [&](uint32_t lap) {
        uint8_t *pk = c.knob[GV_PROG];
        for (int k = 0; k < 8; k++) pk[k] = kProgKnobInit[k];
        switch (lap) {
        case 6:  // ERASE held + a key: the recorded chords out; then low E flat sets the key
            c.midi(0xBF, 105, 127); c.midi(0x90, 60, 64); c.midi(0x80, 60, 0); c.midi(0xBF, 105, 0);
            pk[PK_PROG] = (uint8_t)zone_val(1, NUM_PROG_ZONES);
            c.midi(0x90, 39, 100); c.midi(0x80, 39, 0);
            break;
        case 7:
            pk[PK_PROG] = (uint8_t)zone_val(1, NUM_PROG_ZONES);
            pk[PK_CHANGES] = (uint8_t)zone_val(CH_PUSHED, NUM_CHANGES);
            pk[PK_VOICING] = (uint8_t)zone_val(VO_DROP2, NUM_VOICINGS);
            pk[PK_RHYTHM] = (uint8_t)zone_val(3, kNumRhythms + 1);  // off-beats: a strike on the pushed 16th
            pk[PK_LENGTH] = 40;
            break;
        case 8:
            pk[PK_PROG] = (uint8_t)zone_val(PROG_WANDER_MAJ, NUM_PROG_ZONES);
            pk[PK_CHANGES] = (uint8_t)zone_val(CH_HALF, NUM_CHANGES);
            pk[PK_COLOUR] = (uint8_t)zone_val(CO_THIRTEENTHS, NUM_COLOURS);
            pk[PK_VOICING] = (uint8_t)zone_val(VO_SPREAD, NUM_VOICINGS);
            pk[PK_RHYTHM] = (uint8_t)zone_val(2, kNumRhythms + 1);  // eighths
            pk[PK_LENGTH] = 60;
            pk[PK_VARIATION] = 102;
            break;
        }
    };
    uint32_t seen_laps = 0;
    size_t next = 0;
    const long tail = (long)(1.5f * kControlRate);
    long after_stop = -1;
    for (long blk = 0; after_stop < tail; blk++) {
        while (next < midi.size() && c.g.now() >= midi[next].at && (c.g.clock.running || midi[next].at == 0)) {
            c.midi(midi[next].s, midi[next].d1, midi[next].d2);
            next++;
        }
        if (demo && c.g.clock.running && prog_done < 9 && c.g.now() + lead[prog_done - 6] >= prog_done * len)
            demo_prog(prog_done++);
        if (demo && c.g.laps != seen_laps) { seen_laps = c.g.laps; demo_lap(seen_laps); }
        block();
        if (!c.g.clock.running && next >= midi.size()) after_stop++;
        if (blk > 20 * 60 * (long)kControlRate) break;  // safety
    }
    write_wav2(path, L, R);
    printf("%s: %.1f s at %.1f BPM, synth preset %s, loop %d bars, %d events; %d drum hits, %d note-ons;"
           " rms %.3f, peak %.3f, NaN %d\n",
           path, L.size() / kSampleRate, c.g.clock.bpm, kSynthPresets[c.preset].name, c.g.loop.bars, c.g.loop.n, drum_hits,
           note_ons, std::sqrt(sum / (2.0 * L.size())), peak, nan);
    return 0;
}
