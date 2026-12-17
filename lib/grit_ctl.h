// grit_ctl.h: maps a Launchkey 49 MK3 (standalone mode) onto the grit
// patch, a dirty drum-and-bass box after the Boss DR-202 (Nuno, 2026-12-16:
// "think of two machines for drum and bass and broken beat. Think of Boss
// DR-202 as classic dirty one"): drums and a mono bass in two-bar patterns
// (lib/grit_seq.h), played by lib/grit_voice.h. This file is the single
// source of truth for docs/grit_cheatsheet.tex.
//
//   keys          the bass, two octaves down (key 52 = E1), mono, the last
//                 key wins; a key at velocity 100 or more is an accent, a
//                 key pressed while another is held slides to it. Recorded
//                 into the pattern while Record is on. The lowest octave
//                 (keys below MIDI 48) TRANSPOSES the pattern's bass line
//                 instead (silent): C none, C# +1 .. F# +6, G -5 .. B -1.
//                 Sustain pedal (CC 64) holds the bass note.
//   pads          the 16 drums, velocity; pressing harder rolls the pad
//                 (ROLL: 1/8, 1/16, 1/32). Bottom row = pads 1-8, top row
//                 9-16 (as groove). Recorded while Record is on.
//                 Hold the upper button right of the pads (PATTERN, CC 104)
//                 + a pad: pattern 1-16 (1-8 drum and bass and jungle, 9-16
//                 broken beat), at the next bar line if playing (it sets
//                 tempo and swing, unless BPM LOCK); hold the lower one
//                 (ERASE, CC 105) + a pad: clear that drum; + a key: clear
//                 the bass line; + Record: clear the pattern; + a BASS or
//                 DRUMS knob: clear its motion.
//   transport     Play (start / stop), Stop, Record (overdub; from stopped
//                 it starts), Loop: BPM LOCK (a new pattern keeps the tempo;
//                 off at power-on), Capture MIDI: FILL (a snare roll to the
//                 next bar line, then a crash), Quantise: TAP tempo, Click:
//                 metronome, Undo (and redo).
//   track < >     the bass wave: SAW, SQUARE, SINE, REESE.
//   knobs         BASS page (pot mode 1): LFO RATE (4 bars .. 1/16 triplet,
//                 on the beat), LFO DEPTH (on the cutoff), ENV MOD, DECAY,
//                 ACCENT, DRIVE, CUTOFF, RESONANCE. DRUMS page (pot mode 2):
//                 CUTOFF, RESONANCE and DECAY of the whole kit, KICK TUNE,
//                 KICK DECAY, SNARE TUNE, SNARE DECAY, HAT DECAY. FX page
//                 (pot mode 3): GLIDE, DELAY TIME (steps), DELAY FB, DELAY
//                 LEVEL, REVERB, REVERB TIME, FLANGER, FLANGE RATE (the
//                 flanger is on the drums). GRIT page (pot mode 4, CC
//                 81-88): TEMPO, SWING, CRUSH (bits, drums), RATE (sample
//                 rate, drums), LOW BOOST, ROLL, SUB, KIT TUNE.
//                 Turned while recording, a BASS or DRUMS knob writes its
//                 motion into the pattern; turned while not, it takes over
//                 its motion until the pattern starts again.
//   faders        KICK, SNARE, HATS, PERC, BASS, DRUM SEND, BASS SEND, DIRT,
//                 master (the sends feed the delay and the reverb)
//   fader buttons (each press acts) mute KICK, SNARE, HATS, PERC, BASS;
//                 MOTION (the recorded knob moves play, on/off); HALF TIME
//                 (at the next bar line); DIRT on/off; NEXT PRESET
//   Device Lock / Select (ch 16 CC 52 / 51) + NEXT PRESET: the sound as the
//                 panel has it saved into the current preset / its built-in
//                 back (preset_store.h)
//   mod wheel     more LFO DEPTH (up to +3 octaves); pitch bend +-2
//                 semitones on the bass
//
// The common ground (lib/launchkey_ctl.h) where the box has the control:
// BASS knobs 1-2 LFO and 7-8 cutoff and resonance, FX knobs 1-6 glide,
// delay and reverb, fader 9 the volume, fader button 9 next preset; as
// groove: the faders are the mix, the buttons beside the pads PATTERN
// (STYLE there) and ERASE, Loop BPM LOCK. Presets are the sound (bass, kit
// treatment, effects); patterns are chosen apart.
//
// MIDI arrives in another thread: midi() only queues it (one producer),
// tick() handles it in the DSP thread (one consumer), as colony_ctl.h.
// Header-only, C++11, no allocation; every type is a POD.
#ifndef GRIT_CTL_H
#define GRIT_CTL_H

#include <stdint.h>

#include "grit_seq.h"
#include "grit_voice.h"
#include "launchkey_ctl.h"
#include "preset_store.h"

namespace freak {

enum { GPG_BASS, GPG_DRUMS, GPG_FX, GPG_GRIT, NUM_GPAGES };
static const char *const kGPageNames[NUM_GPAGES] = {"BASS", "DRUMS", "FX", "GRIT"};
enum { GK_LFORATE, GK_LFODEPTH, GK_ENVMOD, GK_DECAY, GK_ACCENT, GK_DRIVE, GK_CUTOFF, GK_RESO };
enum { GD_CUTOFF, GD_RESO, GD_DECAY, GD_KICKTUNE, GD_KICKDECAY, GD_SNARETUNE, GD_SNAREDECAY, GD_HATDECAY };
enum { GX_GLIDE, GX_DTIME, GX_DFB, GX_DLEVEL, GX_RLEVEL, GX_RTIME, GX_FLANGER, GX_FRATE };
enum { GT_TEMPO, GT_SWING, GT_CRUSH, GT_RATE, GT_BOOST, GT_ROLL, GT_SUB, GT_KITTUNE };
enum { GF_KICK, GF_SNARE, GF_HATS, GF_PERC, GF_BASS, GF_DSEND, GF_BSEND, GF_DIRT, GF_MASTER, NUM_GFADERS };
enum { GBT_MKICK, GBT_MSNARE, GBT_MHATS, GBT_MPERC, GBT_MBASS, GBT_MOTION, GBT_HALF, GBT_DIRT, GBT_PRESET };
static const char *const kGWaveNames[NUM_GWAVES] = {"SAW", "SQUARE", "SINE", "REESE"};
static const char *const kGGroupNames[5] = {"KICK", "SNARE", "HATS", "PERC", "BASS"};
const uint8_t kGPot4CC = 81;          // pot mode 4: CC 81-88
const int kGSplit = 48;               // keys below: TRANSPOSE
const int kGKeyShift = -24;           // the bass sounds two octaves below the key
const uint8_t kGVolumeInit = 100;
const float kGGroupGain = 1.0f, kGBassGain = 0.8f;
// LFO RATE zones: thirds of a 16th per cycle (4 bars, 2, 1, 1/2, 1/4, 1/4
// triplet, 1/8, 1/8 triplet, 1/16, 1/16 triplet).
static const uint16_t kGLfoDiv3[10] = {192, 96, 48, 24, 12, 8, 6, 4, 3, 2};
static const char *const kGLfoNames[10] = {"4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T"};
static const uint8_t kGDelaySteps[8] = {1, 2, 3, 4, 6, 8, 12, 16};  // DELAY TIME, in 16ths
static const char *const kGRollNames[NUM_GROLLS] = {"1/8", "1/16", "1/32"};

inline float g_unit(uint8_t v) { return (float)v * (1.0f / 127.0f); }
inline float g_sq(uint8_t v) { const float u = g_unit(v); return u * u; }
inline int g_zone(uint8_t v, int n) { return (int)v * n / 128; }
inline int g_tempo10(uint8_t v) { return kGB10Min + ((int)v * (kGB10Max - kGB10Min) + 63) / 127; }
// the knob value nearest a tempo (inverse of g_tempo10 to within a step)
inline uint8_t g_tempo_knob(int b10) {
    const int v = ((b10 - kGB10Min) * 127 + (kGB10Max - kGB10Min) / 2) / (kGB10Max - kGB10Min);
    return (uint8_t)(v < 0 ? 0 : (v > 127 ? 127 : v));
}
// a DECAY knob: 127 = none (the sample as it is), else 20 ms .. 2.56 s: the
// gain factor per sample, e^(-1/(T fs))
inline float g_decay_dk(uint8_t v) {
    if (v >= 127) return 1.0f;
    const float T = 0.02f * fast_exp2(7.0f * g_unit(v));
    return 1.0f - one_pole_coef(T, kSampleRate, 1.44269504f);
}
// a TUNE knob: 64 = as recorded, the ends one octave down / up
inline float g_tune(uint8_t v) { return fast_exp2(((float)v - 64.0f) * (1.0f / 64.0f)); }

// Sound presets: the BASS, DRUMS and FX pages, the GRIT page's knobs 3-8
// (tempo and swing come with the patterns), faders 1-8, the wave. Chosen
// from the parameter meanings, not tuned by ear.
struct GritPreset {
    char name[14];
    uint8_t bass[8], drums[8], fx[8], grit[6];
    uint8_t fader[8];
    uint8_t wave;
};
// bass:  lfo rate, lfo depth, env mod, decay, accent, drive, cutoff, reso
// drums: cutoff, reso, decay, kick tune, kick decay, snare tune, snare decay, hat decay
// fx:    glide, delay time, fb, level, reverb, reverb time, flanger, flange rate
// grit:  crush, rate, low boost, roll, sub, kit tune
// fader: kick, snare, hats, perc, bass, drum send, bass send, dirt
static const GritPreset kGPresets[] = {
    {"sub", {48, 0, 10, 70, 30, 20, 70, 10}, {127, 0, 127, 64, 127, 64, 127, 127}, {30, 48, 40, 0, 20, 50, 0, 40},
     {0, 0, 50, 64, 0, 64}, {110, 100, 90, 90, 105, 20, 0, 20}, GW_SINE},
    {"reese", {32, 25, 25, 80, 30, 50, 75, 25}, {127, 0, 127, 64, 127, 64, 127, 127}, {40, 48, 40, 0, 25, 55, 0, 40},
     {0, 0, 40, 64, 30, 64}, {110, 100, 90, 90, 100, 20, 10, 30}, GW_REESE},
    {"acid", {48, 0, 90, 45, 100, 40, 45, 95}, {127, 0, 127, 64, 127, 64, 127, 127}, {35, 48, 55, 30, 15, 50, 0, 40},
     {0, 0, 30, 64, 0, 64}, {110, 100, 90, 90, 95, 25, 25, 25}, GW_SAW},
    {"wobble", {77, 75, 20, 80, 40, 50, 40, 50}, {120, 10, 127, 64, 127, 64, 127, 127}, {30, 48, 40, 0, 20, 50, 0, 40},
     {0, 0, 50, 64, 50, 64}, {110, 100, 90, 90, 100, 20, 0, 40}, GW_SAW},
    {"pluck", {48, 0, 80, 30, 60, 20, 55, 40}, {127, 0, 110, 64, 110, 64, 110, 110}, {20, 64, 50, 25, 30, 60, 0, 40},
     {0, 0, 30, 64, 0, 64}, {105, 100, 95, 95, 95, 30, 20, 20}, GW_SQUARE},
    {"dirty saw", {48, 0, 40, 60, 60, 100, 65, 35}, {110, 20, 120, 64, 120, 64, 120, 120}, {30, 48, 40, 0, 15, 50, 40, 50},
     {60, 40, 40, 64, 20, 64}, {110, 100, 90, 90, 95, 20, 0, 70}, GW_SAW},
    {"deep", {16, 15, 15, 90, 20, 15, 50, 15}, {100, 10, 127, 60, 127, 64, 127, 127}, {45, 72, 55, 35, 45, 70, 0, 40},
     {0, 0, 60, 64, 40, 64}, {110, 95, 85, 90, 105, 40, 20, 10}, GW_SINE},
    {"growl", {102, 40, 60, 55, 70, 85, 55, 75}, {127, 0, 127, 64, 127, 64, 127, 127}, {35, 48, 40, 0, 20, 50, 30, 70},
     {0, 20, 40, 64, 30, 64}, {110, 100, 90, 90, 95, 20, 0, 50}, GW_REESE},
};
const int kNumGPresets = sizeof(kGPresets) / sizeof(kGPresets[0]);

enum { GEV_PAGE, GEV_PRESET, GEV_PATTERN, GEV_QUEUED, GEV_RUN, GEV_REC, GEV_MUTE, GEV_MOTION, GEV_HALF, GEV_DIRT,
       GEV_WAVE, GEV_BPMLOCK, GEV_TAP, GEV_CLICK, GEV_UNDO, GEV_ERASE, GEV_FILL, GEV_TRANSPOSE, GEV_PICKED,
       GEV_UNMAPPED };
enum { GER_PAD, GER_BASS, GER_ALL, GER_LANE };
const uint8_t kGPickedFader = 4;  // GEV_PICKED a: page 0..3 for knobs, 4 for faders
struct GEvent { uint8_t type, a, b, c; };
struct GMidi { uint8_t s, d1, d2, pad_; };
const int kGRing = 64;
const int kGEvents = 8;

#pragma GCC push_options
#pragma GCC optimize("Os")
struct GritCtl {
    GMidi ring[kGRing];
    volatile uint8_t rhead, rtail;
    uint8_t knob[NUM_GPAGES][8];
    bool picked[NUM_GPAGES][8];
    int16_t anchor_phys[NUM_GPAGES][8];
    uint8_t anchor_val[NUM_GPAGES][8];
    uint8_t phys[8];
    bool phys_known[8];
    uint8_t fader[NUM_GFADERS];
    bool fpicked[NUM_GFADERS];
    int16_t fanchor_phys[NUM_GFADERS];
    uint8_t fanchor_val[NUM_GFADERS];
    uint8_t fphys[NUM_GFADERS];
    bool fphys_known[NUM_GFADERS];
    int page, preset, wave;
    bool mute[5], motion_on, dirt_on, bpm_lock, mod_pat, mod_erase;
    float bend, modwheel;
    GritSeq seq;
    int tap_b10;
    uint32_t last_tap;
    uint32_t loads_seen;      // seq loads (pattern changes) taken over into the knobs
    int last_src;
    // the live bass
    uint8_t down[128];
    uint8_t stack[8];         // keys down, oldest first (the last one sounds)
    int nstack;
    bool pedal;
    int sounding;             // the live note sounding (MIDI after the shift), -1 none
    float lfo_ph;             // the LFO's phase while stopped
    uint32_t ticks;
    GEvent events[kGEvents];
    uint8_t ev_head, ev_count;
    uint32_t unmapped_seen[16][4];
    PsGesture psg;

    void push_event(uint8_t type, uint8_t a, uint8_t b = 0, uint8_t c = 0) {
        if (ev_count == kGEvents) return;
        GEvent &e = events[(ev_head + ev_count) % kGEvents];
        e.type = type; e.a = a; e.b = b; e.c = c;
        ev_count++;
    }
    bool pop_event(GEvent &e) {
        if (ev_count == 0) return false;
        e = events[ev_head];
        ev_head = (uint8_t)((ev_head + 1) % kGEvents);
        ev_count--;
        return true;
    }

    // ---- presets and pickup
    void load(const GritPreset &p) {
        for (int k = 0; k < 8; k++) {
            knob[GPG_BASS][k] = p.bass[k];
            knob[GPG_DRUMS][k] = p.drums[k];
            knob[GPG_FX][k] = p.fx[k];
        }
        for (int k = 0; k < 6; k++) knob[GPG_GRIT][GT_CRUSH + k] = p.grit[k];
        for (int f = 0; f < 8; f++) fader[f] = p.fader[f];
        wave = p.wave % NUM_GWAVES;
        motion_on = true;
        dirt_on = true;
    }
    void reanchor_knobs(int g) {
        for (int k = 0; k < 8; k++) {
            const int d = (int)phys[k] - (int)knob[g][k];
            picked[g][k] = phys_known[k] && d >= -2 && d <= 2;
            anchor_phys[g][k] = phys_known[k] ? phys[k] : -1;
            anchor_val[g][k] = knob[g][k];
        }
    }
    void reanchor_faders() {
        for (int f = 0; f < GF_MASTER; f++) {
            const int d = (int)fphys[f] - (int)fader[f];
            fpicked[f] = fphys_known[f] && d >= -2 && d <= 2;
            fanchor_phys[f] = fphys_known[f] ? fphys[f] : -1;
            fanchor_val[f] = fader[f];
        }
    }
    // Saved presets (preset_store.h): what load() sets, as the panel has it.
    // Not saved: tempo and swing (the pattern's), the volume, the mutes,
    // HALF TIME, the pattern. Tags (never reused): 1-3 the BASS, DRUMS, FX
    // pages, 4 GRIT knobs 3-8, 5 faders 1-8, 6 wave, 7 MOTION, 8 DIRT on.
    PS_COLD(grit_save) void save_fields(PsWriter &w) const {
        w.raw(1, knob[GPG_BASS], 8);
        w.raw(2, knob[GPG_DRUMS], 8);
        w.raw(3, knob[GPG_FX], 8);
        w.raw(4, knob[GPG_GRIT] + GT_CRUSH, 6);
        w.raw(5, fader, 8);
        w.u8(6, wave);
        w.u8(7, motion_on);
        w.u8(8, dirt_on);
    }
    PS_COLD(grit_recall) void recall_fields(const PsReader &r) {
        r.bytes(1, knob[GPG_BASS], 8, 128);
        r.bytes(2, knob[GPG_DRUMS], 8, 128);
        r.bytes(3, knob[GPG_FX], 8, 128);
        r.bytes(4, knob[GPG_GRIT] + GT_CRUSH, 6, 128);
        r.bytes(5, fader, 8, 128);
        r.u8(6, wave, NUM_GWAVES);
        r.flag(7, motion_on);
        r.flag(8, dirt_on);
    }
    PS_COLD(grit_recall_saved) void recall_saved(int i) {
        if (ps_saved(i)) recall_fields(ps_reader(i));
    }
    void apply_preset(int i) {
        preset = i;
        load(kGPresets[i]);
        recall_saved(i);
        for (int g = 0; g < NUM_GPAGES; g++) reanchor_knobs(g);
        reanchor_faders();
        push_event(GEV_PRESET, (uint8_t)i);
    }
    // NEXT PRESET (fader button 9): the next preset; with Device Lock armed
    // the panel saved into the current one, with Device Select its built-in
    // back (neither steps on).
    PS_COLD(grit_preset_button) void preset_button() {
        const int g = psg.take(ticks);
        if (g == PSG_SAVE) {
            ps_save(*this, preset);
            return;
        }
        if (g == PSG_RESTORE) {
            ps_clear(preset);
            apply_preset(preset);
            return;
        }
        apply_preset((preset + 1) % kNumGPresets);
    }

    void init() {
        rhead = rtail = 0;
        for (int k = 0; k < 8; k++) { phys[k] = 0; phys_known[k] = false; }
        for (int f = 0; f < NUM_GFADERS; f++) {
            fphys[f] = 0;
            fphys_known[f] = false;
            fpicked[f] = true;
            fanchor_phys[f] = -1;
        }
        page = GPG_BASS;
        for (int i = 0; i < 5; i++) mute[i] = false;
        bpm_lock = mod_pat = mod_erase = false;
        bend = modwheel = 0.0f;
        tap_b10 = 0;
        last_tap = 0;
        for (int n = 0; n < 128; n++) down[n] = 0;
        nstack = 0;
        pedal = false;
        sounding = -1;
        lfo_ph = 0.0f;
        pub_valid = false;
        lfo_z = 0;
        lfo_L16 = 1.0f;
        ticks = 0;
        ev_head = ev_count = 0;
        for (int c = 0; c < 16; c++)
            for (int w = 0; w < 4; w++) unmapped_seen[c][w] = 0;
        fader[GF_MASTER] = kGVolumeInit;
        psg.init();
        seq.init();
        for (int k = 0; k < 8; k++) knob[GPG_GRIT][k] = 0;
        apply_preset(0);  // a saved preset 1 if there is one
        seq.load_now(0);
        seq.undo_ok = false;
        loads_seen = seq.loads;
        last_src = -1;
        take_pattern();
        ev_head = ev_count = 0;  // no log line for the power-on preset
        for (int g = 0; g < NUM_GPAGES; g++)
            for (int k = 0; k < 8; k++) {
                picked[g][k] = (g == GPG_BASS);  // power-on page: knobs jump
                anchor_phys[g][k] = -1;
                anchor_val[g][k] = knob[g][k];
            }
        for (int f = 0; f < NUM_GFADERS; f++) { fpicked[f] = true; fanchor_val[f] = fader[f]; }
        gbus_grit().out.clear();
        publish();
    }

    // ---- MIDI in: queued here, handled in tick()
    void midi(uint8_t s, uint8_t d1, uint8_t d2) {
        const uint8_t next = (uint8_t)((rtail + 1) % kGRing);
        if (next == rhead) return;  // full: drop
        ring[rtail].s = s; ring[rtail].d1 = d1; ring[rtail].d2 = d2;
        __asm__ volatile("" ::: "memory");
        rtail = next;
    }

    // ---- patterns: a loaded pattern's tempo and swing go to the knobs
    // (unless BPM LOCK keeps the tempo); the physical knobs pick them up
    void take_pattern() {
        const GritPattern &p = seq.pat;
        if (!bpm_lock) {
            knob[GPG_GRIT][GT_TEMPO] = g_tempo_knob(p.b10);
            tap_b10 = p.b10;  // exact, until the knob or a tap moves it
        }
        knob[GPG_GRIT][GT_SWING] = p.swing;
        if (page == GPG_GRIT) reanchor_knobs(GPG_GRIT);
        else {
            anchor_val[GPG_GRIT][GT_TEMPO] = knob[GPG_GRIT][GT_TEMPO];
            anchor_val[GPG_GRIT][GT_SWING] = knob[GPG_GRIT][GT_SWING];
        }
    }
    int tempo10() const { return tap_b10 > 0 ? tap_b10 : g_tempo10(knob[GPG_GRIT][GT_TEMPO]); }

    // ---- transport
    void start() {
        seq.start(tempo10());
        push_event(GEV_RUN, 1);
    }
    // Stop: the pattern's bass note off (its events in this block dropped
    // first, so a note-on later in the block cannot outlast it); a held key
    // keeps sounding.
    void stop(GBlock &out) {
        seq.stop();
        if (!seq.live) { out.nnotes = 0; out.bass(GN_OFF, 0, 0, 0); }
        if (seq.rec) { seq.rec = false; push_event(GEV_REC, 0); }
        push_event(GEV_RUN, 0);
    }

    // ---- keys: the live bass
    void bass_out(GBlock &out, int type, int n, int vel) {
        out.bass(type, n, vel >= kGAccentVel ? 1 : 0, 0);
    }
    int shifted(int n) const { const int m = n + kGKeyShift; return m < 12 ? 12 : (m > 108 ? 108 : m); }
    void key_on(int n, int vel, GBlock &out) {
        if (n < kGSplit) {  // TRANSPOSE
            int t = ((n - 36) % 12 + 12) % 12;
            if (t > 6) t -= 12;
            seq.transpose = t;
            push_event(GEV_TRANSPOSE, (uint8_t)(t + 12));
            return;
        }
        if (mod_erase) {
            seq.clear_bass();
            push_event(GEV_ERASE, GER_BASS);
            return;
        }
        const bool legato = nstack > 0;
        if (!down[n]) {
            if (nstack == 8) {  // drop the oldest
                for (int i = 1; i < 8; i++) stack[i - 1] = stack[i];
                nstack--;
            }
            stack[nstack++] = (uint8_t)n;
        }
        down[n] = 1;
        if (!seq.live) {  // the pattern's bass, queued or in this block, would cut the key
            seq.unqueue_bass();
            out.nnotes = 0;
        }
        seq.live = true;
        const int m = shifted(n);
        bass_out(out, legato && sounding >= 0 ? GN_GLIDE : GN_ON, m, vel);
        sounding = m;
        if (seq.rec && seq.running) seq.rec_key_on(m, vel, legato);
    }
    void key_off(int n, GBlock &out) {
        if (n < kGSplit || !down[n]) return;
        down[n] = 0;
        int j = 0;
        for (int i = 0; i < nstack; i++)
            if (stack[i] != n) stack[j++] = stack[i];
        nstack = j;
        if (seq.rec && seq.running) seq.rec_key_off(shifted(n));
        if (nstack > 0) {  // back to the latest key still held, legato
            const int m = shifted(stack[nstack - 1]);
            if (m != sounding) bass_out(out, GN_GLIDE, m, 0);
            sounding = m;
            return;
        }
        if (pedal) return;  // the pedal holds the note
        release_bass(out);
    }
    void release_bass(GBlock &out) {
        if (sounding >= 0) bass_out(out, GN_OFF, 0, 0);
        sounding = -1;
        seq.live = false;
    }
    void set_pedal(bool on, GBlock &out) {
        if (on == pedal) return;
        pedal = on;
        if (!on && nstack == 0 && sounding >= 0) release_bass(out);
    }
    void all_off(GBlock &out) {
        for (int n = 0; n < 128; n++) down[n] = 0;
        nstack = 0;
        pedal = false;
        release_bass(out);
    }

    // ---- controls
    void set_page(int p, uint8_t src) {
        if (p != page) push_event(GEV_PAGE, (uint8_t)p, src);
        page = p;
        reanchor_knobs(p);
    }
    void on_knob(int k, uint8_t v) {
        const int p = page;
        if (mod_erase && p <= GPG_DRUMS) {  // ERASE + a BASS or DRUMS knob: clear its motion
            const int l = p * 8 + k;
            if (seq.lane_used(l)) {
                seq.clear_lane(l);
                push_event(GEV_ERASE, GER_LANE, (uint8_t)l);
            }
        }
        const uint8_t old = knob[p][k];
        if (Launchkey::follow(knob[p][k], picked[p][k], anchor_phys[p][k], anchor_val[p][k], v))
            push_event(GEV_PICKED, (uint8_t)p, (uint8_t)k, knob[p][k]);
        phys[k] = v;
        phys_known[k] = true;
        if (knob[p][k] == old) return;  // the value did not move (pickup): nothing to write
        if (p == GPG_GRIT && k == GT_TEMPO) tap_b10 = 0;
        if (p <= GPG_DRUMS && !mod_erase) seq.knob_moved(p * 8 + k, knob[p][k]);
    }
    void on_pot(int pg, int k, uint8_t v, uint8_t cc) {
        if (pg != page) set_page(pg, cc);
        on_knob(k, v);
    }
    void on_fader(int f, uint8_t v) {
        if (Launchkey::follow(fader[f], fpicked[f], fanchor_phys[f], fanchor_val[f], v))
            push_event(GEV_PICKED, kGPickedFader, (uint8_t)f, fader[f]);
        fphys[f] = v;
        fphys_known[f] = true;
    }
    void on_button(int b) {  // fader buttons, on every message (each press)
        if (b <= GBT_MBASS) {
            mute[b] = !mute[b];
            push_event(GEV_MUTE, (uint8_t)b, mute[b]);
        } else if (b == GBT_MOTION) {
            motion_on = !motion_on;
            push_event(GEV_MOTION, motion_on);
        } else if (b == GBT_HALF) {
            seq.half_want = !seq.half_want;
            if (!seq.running) seq.half = seq.half_want;
            push_event(GEV_HALF, seq.half_want, seq.running);
        } else if (b == GBT_DIRT) {
            dirt_on = !dirt_on;
            push_event(GEV_DIRT, dirt_on);
        } else if (b == GBT_PRESET) {
            preset_button();
        }
    }
    void on_tap() {
        const uint32_t dt = ticks - last_tap;  // ticks between taps = a quarter note
        if (last_tap != 0 && dt >= (uint32_t)(kControlRate * 60.0f / 180.0f) - 1 &&
            dt <= (uint32_t)(kControlRate * 60.0f / 40.0f) + 1) {
            const int b10 = (int)(600.0f * kControlRate / (float)dt + 0.5f);
            tap_b10 = b10 < kGB10Min ? kGB10Min : (b10 > kGB10Max ? kGB10Max : b10);
            push_event(GEV_TAP, (uint8_t)(tap_b10 / 10));
        }
        last_tap = ticks == 0 ? 1 : ticks;
    }
    // Bottom row = pads 0..7, top row = 8..15 (as groove's drum_pad).
    static int drum_pad(uint8_t note) {
        const int i = Launchkey::pad_index(note);
        return i < 0 ? -1 : (i >= 8 ? i - 8 : i + 8);
    }
    void on_pad(uint8_t note, uint8_t v, bool is_pressure, GBlock &out) {
        const int d = drum_pad(note);
        if (d < 0) return;
        if (is_pressure) { seq.pressure[d] = v; return; }
        if (v == 0) { seq.pressure[d] = 0; return; }  // release
        if (mod_pat) {
            if (seq.load(d)) push_event(GEV_QUEUED, (uint8_t)d);  // a load at once logs from tick()
            return;
        }
        if (mod_erase) {
            seq.clear_pad(d);
            push_event(GEV_ERASE, GER_PAD, (uint8_t)d);
            return;
        }
        out.drum(d, v, 0);
        if (seq.rec && seq.running) seq.rec_drum(d, v);
    }
    void unmapped(uint8_t ch, uint8_t num, uint8_t v) {
        uint32_t &w = unmapped_seen[ch][num >> 5];
        const uint32_t bit = 1u << (num & 31);
        if (w & bit) return;
        w |= bit;
        push_event(GEV_UNMAPPED, (uint8_t)(ch + 1), num, v);
    }
    void transport(uint8_t d1, GBlock &out) {
        switch (d1) {
        case 115:  // Play
            if (seq.running) stop(out); else start();
            break;
        case 116: stop(out); break;  // Stop
        case 117:  // Record
            if (mod_erase) {
                seq.clear_all();
                push_event(GEV_ERASE, GER_ALL);
                break;
            }
            seq.rec = !seq.rec;
            seq.rec_key = -1;
            if (seq.rec) {
                seq.snapshot();
                for (int l = 0; l < kGLanes; l++) seq.lane_last[l] = -1;
                if (!seq.running) start();
            }
            push_event(GEV_REC, seq.rec);
            break;
        case 118:  // Loop: BPM LOCK
            bpm_lock = !bpm_lock;
            push_event(GEV_BPMLOCK, bpm_lock);
            break;
        case 74:  // Capture MIDI: FILL to the next bar line
            if (seq.running) {
                seq.fill = true;
                seq.fill_n = 0;
                push_event(GEV_FILL, 1);
            }
            break;
        case 75: on_tap(); break;  // Quantise: TAP
        case 76:                   // Click: metronome
            seq.click_on = !seq.click_on;
            push_event(GEV_CLICK, seq.click_on);
            break;
        case 77: {  // Undo: a pattern from another preset brings its tempo and swing
            const int s0 = seq.pat.src;
            const bool ok = seq.do_undo();
            if (ok && seq.pat.src != s0) take_pattern();
            push_event(GEV_UNDO, ok);
            break;
        }
        case 102: wave = (wave + NUM_GWAVES - 1) % NUM_GWAVES; push_event(GEV_WAVE, (uint8_t)wave); break;  // track <
        case 103: wave = (wave + 1) % NUM_GWAVES; push_event(GEV_WAVE, (uint8_t)wave); break;              // track >
        case 106: case 107: break;  // the patch switch
        default: unmapped(15, d1, 127);
        }
    }

    void handle(uint8_t status, uint8_t d1, uint8_t d2, GBlock &out) {
        const uint8_t type = status & 0xF0, ch = status & 0x0F;
        if (type == 0x90 && ch == 0) {
            if (d2 > 0) key_on(d1 & 127, d2, out); else key_off(d1 & 127, out);
        } else if (type == 0x80 && ch == 0) {
            key_off(d1 & 127, out);
        } else if (type == 0xB0 && ch == 0) {
            const int pc = pot_cc(d1);
            if (pc >= 0) on_pot(pc >> 3, pc & 7, d2, d1);                                   // pot modes 1-3
            else if (d1 >= kGPot4CC && d1 < kGPot4CC + 8) on_pot(GPG_GRIT, d1 - kGPot4CC, d2, d1);  // pot mode 4
            else if (d1 >= 71 && d1 <= 79) on_fader(d1 - 71, d2);
            else if (d1 >= 11 && d1 <= 19) on_button(d1 - 11);  // each press acts
            else if (d1 == 1) modwheel = g_unit(d2);
            else if (d1 == 64) set_pedal(d2 >= 64, out);
            else if (d1 == 123 || d1 == 120) all_off(out);
            else unmapped(ch, d1, d2);
        } else if (type == 0xE0 && ch == 0) {
            bend = clampf(((float)(((int)d2 << 7) | d1) - 8192.0f) / 8191.0f, -1.0f, 1.0f);
        } else if (type == 0x90 && ch == 9) {
            on_pad(d1, d2, false, out);
        } else if (type == 0x80 && ch == 9) {
            on_pad(d1, 0, false, out);
        } else if (type == 0xA0 && ch == 9) {
            on_pad(d1, d2, true, out);
        } else if (type == 0xB0 && ch == 15) {
            if (d1 == 104) { mod_pat = d2 > 0; return; }   // held: modifiers
            if (d1 == 105) { mod_erase = d2 > 0; return; }
            if (psg.cc(d1, d2, ticks)) return;  // Device Select / Lock: armed for NEXT PRESET
            if (d2 == 0) return;
            transport(d1, out);
        } else if (type == 0xB0) {
            unmapped(ch, d1, d2);
        }
    }

    // The value a BASS or DRUMS knob has now: its motion, if it has one and
    // MOTION is on, else the knob.
    uint8_t eff(int pg, int k) const {
        if (motion_on && pg <= GPG_DRUMS) {
            const uint8_t m = seq.lane_value(pg * 8 + k);
            if (m != kGNone) return m;
        }
        return knob[pg][k];
    }

    // Once per block: the sequencer, the MIDI, the bus.
    void tick() {
        ticks++;
        GritBus &B = gbus_grit();
        B.out.clear();
        seq.swing = 0.5f * g_unit(knob[GPG_GRIT][GT_SWING]);
        seq.roll_rate = g_zone(knob[GPG_GRIT][GT_ROLL], NUM_GROLLS);
        seq.tick(B.out, tempo10());
        while (rhead != rtail) {
            const GMidi m = ring[rhead];
            __asm__ volatile("" ::: "memory");
            rhead = (uint8_t)((rhead + 1) % kGRing);
            handle(m.s, m.d1, m.d2, B.out);
        }
        if (seq.loads != loads_seen) {  // a pattern loaded (at a bar line, or at once)
            loads_seen = seq.loads;
            take_pattern();
            push_event(GEV_PATTERN, (uint8_t)(seq.pat.src < 0 ? 255 : seq.pat.src), 1);
        }
        publish();
        seq.advance();
    }

    // The inputs of the bus's slow part, exactly: publish() recomputes that
    // part only when they differ from the last tick's (compared as bytes:
    // a float that changes changes its bits; -0 for 0 only recomputes once
    // more). Everything publish() reads is here, or is the LFO's clock,
    // which is computed every tick. ~2,800 cycles a tick before (5 % DSP).
    struct PubIn {
        uint8_t e[16];               // BASS and DRUMS pages through motion: eff()
        uint8_t g[8], x[8];          // GRIT and FX pages
        uint8_t f[NUM_GFADERS];
        uint8_t mute[5], dirt, pad_[2];
        int32_t wave, tempo10;
        float bend, modwheel;
    };
    PubIn pub_last;
    bool pub_valid;
    int lfo_z;                       // the LFO rate's zone, from the slow part
    float lfo_L16;                   // samples a 16th, from the slow part
    void pub_inputs(PubIn &in) const {
        memset((void *)&in, 0, sizeof in);
        for (int k = 0; k < 8; k++) {
            in.e[k] = eff(GPG_BASS, k);
            in.e[8 + k] = eff(GPG_DRUMS, k);
            in.g[k] = knob[GPG_GRIT][k];
            in.x[k] = knob[GPG_FX][k];
        }
        for (int f = 0; f < NUM_GFADERS; f++) in.f[f] = fader[f];
        for (int g = 0; g < 5; g++) in.mute[g] = mute[g] ? 1 : 0;
        in.dirt = dirt_on ? 1 : 0;
        in.wave = wave;
        in.tempo10 = tempo10();
        in.bend = bend;
        in.modwheel = modwheel;
    }
    void publish() {
        GritBus &B = gbus_grit();
        GritParams &P = B.P;
        PubIn in;
        pub_inputs(in);
        if (!pub_valid || memcmp(&in, &pub_last, sizeof in) != 0) {
            pub_last = in;
            pub_valid = true;
            publish_slow(P);
        }
        // the LFO's phase: every tick
        const float div3 = (float)kGLfoDiv3[lfo_z];
        if (seq.running && seq.ticks > 0) {  // on the beat: the phase from the 16ths since Play
            const uint32_t k3 = ((seq.ticks - 1) * 3u) % kGLfoDiv3[lfo_z];
            const float fr = (float)(int32_t)(seq.now - seq.tick_at) / lfo_L16;  // may be a little below 0
            float ph = ((float)k3 + 3.0f * fr) / div3;
            ph -= (float)(int)ph;
            if (ph < 0.0f) ph += 1.0f;
            lfo_ph = ph;
        } else {
            lfo_ph += P.lfo_inc * (float)kBlock;
            lfo_ph -= (float)(int)lfo_ph;
        }
        P.lfo_ph = lfo_ph;
    }
    // Everything on the bus but the LFO's phase, from the inputs in PubIn.
    FREAK_COLD void publish_slow(GritParams &P) {
        // drums
        const float kt = g_tune(knob[GPG_GRIT][GT_KITTUNE]);
        const float kdk = g_decay_dk(eff(GPG_DRUMS, GD_DECAY));
        const float ktune = g_tune(eff(GPG_DRUMS, GD_KICKTUNE)), stune = g_tune(eff(GPG_DRUMS, GD_SNARETUNE));
        const float kdec = g_decay_dk(eff(GPG_DRUMS, GD_KICKDECAY)), sdec = g_decay_dk(eff(GPG_DRUMS, GD_SNAREDECAY));
        const float hdec = g_decay_dk(eff(GPG_DRUMS, GD_HATDECAY));
        for (int p = 0; p < kGPads; p++) {
            const int g = kGPadInfo[p].group;
            P.tune[p] = kt * (g == GG_KICK ? ktune : (g == GG_SNARE ? stune : 1.0f));
            P.dk[p] = kdk * (g == GG_KICK ? kdec : (g == GG_SNARE ? sdec : (g == GG_HATS ? hdec : 1.0f)));
        }
        for (int g = 0; g < NUM_GGROUPS; g++) P.group_gain[g] = mute[g] ? 0.0f : kGGroupGain * g_sq(fader[g]);
        P.dcut_oct = 3.3f + 6.5f * g_unit(eff(GPG_DRUMS, GD_CUTOFF));
        P.dres = g_unit(eff(GPG_DRUMS, GD_RESO));
        const uint8_t *t = knob[GPG_GRIT];
        P.crush_bits = t[GT_CRUSH] ? 12.0f - 9.0f * g_unit(t[GT_CRUSH]) : 0.0f;
        P.crush_hold = t[GT_RATE] ? fast_exp2(4.5849625f * g_unit(t[GT_RATE])) : 1.0f;  // log2 24
        const uint8_t *x = knob[GPG_FX];
        P.flanger = g_unit(x[GX_FLANGER]);
        P.flange_hz = 0.05f * fast_exp2(7.0f * g_unit(x[GX_FRATE]));
        // bass
        P.wave = wave;
        P.sub = g_unit(t[GT_SUB]);
        P.cut_oct = 9.3f * g_unit(eff(GPG_BASS, GK_CUTOFF));
        P.res = g_unit(eff(GPG_BASS, GK_RESO));
        P.env_oct = 6.0f * g_unit(eff(GPG_BASS, GK_ENVMOD));
        P.accent = g_unit(eff(GPG_BASS, GK_ACCENT));
        P.acc_oct = 3.0f * P.accent;
        P.decay_s = 0.03f * fast_exp2(6.4f * g_unit(eff(GPG_BASS, GK_DECAY)));
        P.drive = g_unit(eff(GPG_BASS, GK_DRIVE));
        P.glide_s = 0.01f * fast_exp2(5.64f * g_unit(x[GX_GLIDE]));
        P.lfo_oct = clampf(3.0f * g_unit(eff(GPG_BASS, GK_LFODEPTH)) + 3.0f * modwheel, 0.0f, 4.0f);
        lfo_z = g_zone(eff(GPG_BASS, GK_LFORATE), 10);
        lfo_L16 = (float)kGStepUnits / (float)tempo10();
        P.lfo_inc = 3.0f / ((float)kGLfoDiv3[lfo_z] * lfo_L16);
        P.bend_st = 2.0f * bend;
        P.bass_gain = mute[4] ? 0.0f : kGBassGain * g_sq(fader[GF_BASS]);
        // mix
        P.boost_db = 12.0f * g_unit(t[GT_BOOST]);
        P.dirt = dirt_on ? g_unit(fader[GF_DIRT]) : 0.0f;
        P.drum_send = g_sq(fader[GF_DSEND]);
        P.bass_send = g_sq(fader[GF_BSEND]);
        const float step_s = lfo_L16 / kSampleRate;
        P.delay_t = clampf(step_s * (float)kGDelaySteps[x[GX_DTIME] >> 4], 0.02f, 1.95f);
        P.delay_fb = 0.95f * g_unit(x[GX_DFB]);
        P.delay_level = g_unit(x[GX_DLEVEL]);
        P.rev_level = g_unit(x[GX_RLEVEL]);
        P.rev_time = g_unit(x[GX_RTIME]);
        P.master = g_sq(fader[GF_MASTER]);
        bus().master = P.master;  // for anything that reads the common bus
    }
};
#pragma GCC pop_options

}  // namespace freak

#endif
