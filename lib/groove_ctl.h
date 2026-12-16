// groove_ctl.h: maps a Launchkey 49 MK3 (standalone mode) onto the groove
// patch: a real-time looper of drums (pads) and chords (keys, a 4-voice
// synth), with drums generated in 64 styles (four banks) after apc-chord.
// This file is the single source of truth for docs/groove_cheatsheet.tex.
//
//   keys          the synth (4 voices), played and recorded as played;
//                 sustain pedal (CC 64) holds notes. While PROGRESSION is
//                 not off, the lowest octave (below kProgSplit, MIDI 48)
//                 sets the progression's key instead (silent, not
//                 recorded) and the keys above play over it.
//   pads          the 16 drums, velocity; pressing harder rolls the pad in
//                 16ths. Bottom row = kit pads 1-8, top row = 9-16.
//                 Hold both buttons right of the pads + pad n: bank n
//                 (2026-12-14, Nuno: 16 places; 1 broken beat, 2 jungle and
//                 drum and bass, 3 soul and funk, hip-hop and broken beat,
//                 4 hip-hop and trip-hop; 5-16 have no styles yet and are
//                 refused). Bank 1 at power-on. Hold the upper button
//                 right of the pads (CC 104, STYLE) + pad: write drums in
//                 style 1-16 of the bank (it sets tempo, swing and drunk
//                 too; the same pad again: a variation). Bank b's styles
//                 play kit b (/kit2 ... /kit16 on the card, pad by pad,
//                 else the first kit's pad). Hold the lower button right of the pads
//                 (CC 105) + pad: erase that pad's hits;
//                 + Record: clear the whole loop; + a key: clear the chords.
//   transport     Play, Stop, Record (overdub; first take starts the loop),
//                 Capture MIDI (the last bars played into the loop),
//                 Quantise (drum input on the 16th grid, on/off), Click
//                 (metronome), Undo (and redo). The loop is always 4 bars.
//                 Loop: BPM LOCK on/off (2026-12-16, Nuno: "switch pattern
//                 preserving the bpm"; off at power-on): while on, a new
//                 style keeps the tempo (its swing and drunk still come
//                 with it).
//   knobs         the pot modes, as in every patch. SYNTH page (pot mode
//                 1): LFO rate, LFO depth (on the cutoff), detune, env
//                 amount, attack, release, cutoff, resonance (2026-12-03:
//                 knobs 1-2 were wave and PWM). PROGRESSION page (pot
//                 mode 2, 2026-12-07; the CHORDS page before): a chord
//                 progression on the loop's clock (lib/groove_prog.h):
//                 progression, changes, colour, voicing, register,
//                 rhythm, variation, length. GROOVE page (pot mode 3):
//                 tempo (40-180 BPM), delay time (tempo divisions), delay
//                 feedback, delay level, reverb level, reverb time, swing,
//                 drunk. BEAT page (pot mode 4, CC 81-88): density,
//                 evolve, ghosts, accent, hat swing, kick tune, snare
//                 tune, hat decay (the centre plays the loop as written).
//   PERFORM pads  pad mode 2 (top ch 13, bottom ch 12): busy, sparse,
//                 repeat 1/4 1/8 1/16, fill, kill kick, kill snare; scenes
//                 1-4 (upper button right of the pads held: store), variation, kill
//                 hats, perc, chords.
//   faders        kick, snare, hats, percussion, chords, drum send (0 at
//                 power-on: drums dry), chord send, crush (the chords
//                 lo-fi; was the synth decay, now the preset's), master
//   fader buttons (each press acts) mute kick, snare, hats, percussion,
//                 chords; sub oscillator; velocity -> cutoff; chorus (off,
//                 I, II, I+II); next synth preset
//   Device Lock / Select (ch 16 CC 52 / 51) + NEXT PRESET: the synth
//                 preset as the panel has it saved into the current slot on
//                 the SD card / the current slot's built-in back
//                 (preset_store.h)
//   track < >     <: the wave (saw, triangle, pulse, sine); >: how far the
//                 LFO moves its shape (0-3). Synth presets: NEXT PRESET (the
//                 PATCH pad mode's bottom row loads patches 9-16 now).
//   mod wheel     vibrato; pitch bend +-2 semitones
//
// Header-only, C++11, no allocation; every type is a POD.
#ifndef GROOVE_CTL_H
#define GROOVE_CTL_H

#include <stdint.h>

#include "groove_drums.h"
#include "groove_seq.h"
#include "groove_synth.h"
#include "launchkey_ctl.h"

namespace freak {

// Everything the sound objects read, once per block.
struct GrooveBus {
    BlockOut out;                 // this block's drum hits and note events
    SynthParams synth;
    int chorus;                   // 0 off, 1 I, 2 II, 3 I+II
    float group_gain[NUM_DRUM_GROUPS];  // mutes applied
    float chords_gain;
    float drum_send, chord_send;
    float drum_rate[NUM_DRUM_GROUPS];  // BEAT page: tune (1 = as recorded)
    float drum_dk[NUM_DRUM_GROUPS];    // BEAT page: decay factor per sample (1 = none)
    float delay_t, delay_fb, delay_level;  // s; 0..0.9; 0..1
    float rev_level, rev_time;    // 0..1
    float crush;                  // the chords lo-fi (fader 8), 0..1
    float master;
};
static GrooveBus g_groove_bus;
inline GrooveBus &gbus_groove() { return g_groove_bus; }

enum { GV_SYNTH, GV_GROOVE, GV_BEAT, GV_PROG, NUM_GVPAGES };
const int GV_CHORDS = GV_PROG;  // its old name: a patcher holding the old groove_ctl.axo in its cache still compiles
static_assert(kProgTones == kSynthVoices, "the progression's tones are the synth's voices");
// The common ground (lib/launchkey_ctl.h), where it applies to a looper:
// SYNTH knobs 7-8 cutoff and resonance; GROOVE knobs 2-6 delay and reverb,
// in the FX page's places. (The synth has no LFO knobs: its LFO is a fixed
// 5 Hz triangle for PWM and vibrato.)
enum { SK_LFORATE, SK_LFODEPTH, SK_DETUNE, SK_ENVAMT, SK_ATTACK, SK_RELEASE, SK_CUTOFF, SK_RESO };
// LFO DEPTH: octaves the LFO moves the cutoff either way at full
const float kLfoCutOct = 3.0f;
enum { GK_TEMPO, GK_DTIME, GK_DFB, GK_DLEVEL, GK_RLEVEL, GK_RTIME, GK_SWING, GK_DRUNK };
// BEAT page (pot mode 4, CC 81-88: Nuno set it up in Components; see
// docs/launchkey_custom_modes.md). The centre (64) of DENSITY, GHOSTS,
// ACCENT and the tunes plays the loop as written.
enum { BK_DENSITY, BK_EVOLVE, BK_GHOSTS, BK_ACCENT, BK_HATSWING, BK_KICKTUNE, BK_SNARETUNE, BK_HATDECAY };
const uint8_t kBeatCC0 = 81;
// PROGRESSION page (pot mode 2, 2026-12-07; Nuno: "Instead use this pots to
// make auto chord progressions and controlled them"; it replaced the CHORDS
// page, which only reshaped recorded chords): see lib/groove_prog.h. Zones,
// knob_zone: PROGRESSION 15 (off, 1-11, wander major, minor, soft; 11 zones
// until 2026-12-13), CHANGES 4, COLOUR 4, VOICING 4, RHYTHM 8 (held +
// kRhythms); REGISTER the centre
// 48 + 24 v / 127 (rounded); VARIATION 0..1; LENGTH 1/64 .. 1 bar, 127
// legato.
enum { PK_PROG, PK_CHANGES, PK_COLOUR, PK_VOICING, PK_REGISTER, PK_RHYTHM, PK_VARIATION, PK_LENGTH };
enum { GF_KICK, GF_SNARE, GF_HATS, GF_PERC, GF_CHORDS, GF_DSEND, GF_CSEND, GF_CRUSH, GF_MASTER, NUM_GFADERS };
enum { GB_MKICK, GB_MSNARE, GB_MHATS, GB_MPERC, GB_MCHORDS, GB_SUB, GB_VELCUT, GB_CHORUS, GB_PRESET };

// Synth presets: the SYNTH knob page, the wave and its shape level, the
// envelopes' decay (no control of its own since 2026-12-03), sustain levels
// and switches. Chosen from the parameter meanings, not tuned by ear. Knob 1
// at 98 is a 5.1 Hz LFO (the fixed LFO before); 2026-12-03 the wave/PWM
// knobs became a wave and a shape level: saw 0 for the saw presets, pulse 1
// (soft pad, was PWM 0.47) and 2 (pwm strings, 0.67); dark keys moved to the
// triangle (it was a 31 % saw-pulse mix), reso sweep got a slow LFO on the
// cutoff (0.4 Hz, 0.7 octave).
struct SynthPreset {
    const char *name;
    uint8_t knob[8];   // LFO rate, LFO depth, detune, env amt, attack, release, cutoff, reso
    uint8_t osc, mod;  // OSC_*, shape level 0..3
    uint8_t decay;     // both envelopes' decay (decay_time)
    uint8_t amp_s, flt_s;  // sustain levels, 0..127
    bool sub, velcut;
    uint8_t chorus;
};
static const SynthPreset kSynthPresets[] = {
    {"warm brass",    {98, 0, 0, 70, 45, 45, 52, 20},   OSC_SAW, 0,   70, 90, 70, true, true, 1},
    {"poly brass",    {98, 0, 45, 75, 52, 50, 48, 25},  OSC_SAW, 0,   76, 95, 75, false, true, 0},
    {"soft pad",      {98, 0, 25, 25, 85, 85, 62, 12},  OSC_PULSE, 1, 95, 120, 110, false, false, 3},
    {"stab",          {98, 0, 35, 90, 0, 30, 42, 38},   OSC_SAW, 0,   48, 0, 0, false, true, 2},
    {"pwm strings",   {98, 0, 0, 20, 70, 75, 66, 8},    OSC_PULSE, 2, 85, 110, 105, true, false, 1},
    {"dark keys",     {98, 0, 20, 60, 10, 55, 36, 30},  OSC_TRI, 0,   70, 40, 35, false, true, 2},
    {"bright brass",  {98, 0, 60, 65, 40, 40, 60, 18},  OSC_SAW, 0,   62, 100, 85, false, true, 1},
    {"reso sweep",    {45, 30, 40, 85, 75, 65, 34, 75}, OSC_SAW, 0,   88, 60, 50, false, false, 0},
};
const int kNumSynthPresets = sizeof(kSynthPresets) / sizeof(kSynthPresets[0]);

static const uint8_t kGrooveKnobInit[8] = {73, 40, 60, 70, 45, 64, 0, 0};  // 120.5 BPM, straight (swing, drunk 0)
// off; a chord a bar, ninths, close, centre 60, held, no variation, legato
static const uint8_t kProgKnobInit[8] = {0, 40, 80, 0, 64, 0, 0, 127};
static const uint8_t kBeatKnobInit[8] = {64, 0, 64, 64, 0, 64, 64, 127};  // as written; hats undamped
// The drum send starts at 0 (Nuno, 2026-12-03: no reverb or delay on the
// drums by default); the chords keep theirs.
static const uint8_t kGFaderInit[NUM_GFADERS] = {110, 105, 95, 95, 100, 0, 40, 0, 120};  // crush 0

// Value maps
// 40 .. 180 BPM (Nuno, 2026-12-03; 70 .. 140 before), 1.1 BPM a step (73 -> 120.5)
const float kTempoMin = 40.0f, kTempoSpan = 140.0f;
inline float groove_tempo(uint8_t v) { return kTempoMin + kTempoSpan * unit(v); }
// Delay time as a tempo division of the beat: 1/16, 1/8, dotted 1/8, 1/4,
// dotted 1/4, 1/2 (in beats: 0.25 .. 2), in six equal knob zones.
static const float kDelayBeats[6] = {0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f};
inline float delay_beats(uint8_t v) { int i = (int)v * 6 / 128; return kDelayBeats[i < 0 ? 0 : (i > 5 ? 5 : i)]; }
inline float attack_time(uint8_t v) { return 0.001f * fast_exp2(11.5507f * unit(v)); }   // 1 ms .. 3 s (log2 3000)
inline float decay_time(uint8_t v) { return 0.01f * fast_exp2(8.9658f * unit(v)); }     // 10 ms .. 5 s (log2 500)
inline float release_time(uint8_t v) { return 0.005f * fast_exp2(9.9658f * unit(v)); }  // 5 ms .. 5 s (log2 1000)
// BEAT page: -1..1 around the centre (64); HAT DECAY: 127 leaves the hats
// alone, below it they fall 60 dB in 20 ms (0) to 1.28 s (126).
inline float beat_bip(uint8_t v) { return clampf(((float)v - 64.0f) * (1.0f / 63.0f), -1.0f, 1.0f); }
inline float hat_dk(uint8_t v) {
    if (v >= 127) return 1.0f;
    const float t = 0.02f * fast_exp2(6.0f * unit(v));
    return fast_exp2(-9.96578428f / (t * kSampleRate));  // log2(1000) = 9.966: -60 dB in t
}

// A knob in n equal zones: 0 .. n - 1.
inline int knob_zone(uint8_t v, int n) { return (int)v * n / 128; }
// LENGTH: 60 ticks (1/64) .. 3840 (a bar), 127 legato (0)
inline uint32_t prog_len(uint8_t v) { return v >= 127 ? 0u : (uint32_t)(60.0f * fast_exp2(6.0f * unit(v))); }
inline int prog_centre(uint8_t v) { return kProgCentreLo + ((int)v * kProgCentreSpan + 63) / 127; }

// PERFORM pads (pad custom mode 2; Components set-up in
// docs/launchkey_custom_modes.md): top row ch 13, bottom row ch 12 (0-based
// 12 and 11), the white keys C3..C4 as in the PATCH mode (lib/patch_pads.h).
// Each acts while held, except the scenes and VARIATION, which act on the
// press.
const uint8_t kPerfTopCh = 12, kPerfBotCh = 11;
enum { PT_BUSY, PT_SPARSE, PT_REP4, PT_REP8, PT_REP16, PT_FILL, PT_KILLKICK, PT_KILLSNARE };
enum { PB_SCENE1, PB_SCENE2, PB_SCENE3, PB_SCENE4, PB_VARIATION, PB_KILLHATS, PB_KILLPERC, PB_KILLCHORDS };
static const uint32_t kRepLen[3] = {kPPQ, kPPQ / 2, kPPQ / 4};  // 1/4, 1/8, 1/16
// BUSY and SPARSE hold DENSITY here: nearly every candidate (threshold 52)
// / the kicks and the backbeat (threshold 204, under the plain kicks' 208+).
const float kBusy = 0.8f, kSparse = 0.2f;

const int kMidiRing = 64;
struct MidiMsg { uint8_t s, d1, d2, pad_; };

enum { GEV_STYLE = 32, GEV_REC, GEV_TRANSPORT, GEV_UNDO, GEV_CAPTURE, GEV_CLEAR, GEV_SYNTHPRESET, GEV_QUANT, GEV_CLICK, GEV_CHORUS,
       GEV_LOOP, GEV_SCENE, GEV_OSC, GEV_PROG, GEV_KEY, GEV_BANK, GEV_BPMLOCK };  // GEV_LOOP: never sent (the loop is always 4 bars); kept so a
                    // patcher holding the old groove_ctl.axo in its object cache still compiles

// The controller runs per block and per MIDI event: compiled for size (see
// groove_seq.h).
#pragma GCC push_options
#pragma GCC optimize("Os")
struct GrooveCtl {
    Groove g;
    // pickup, as freak
    uint8_t knob[NUM_GVPAGES][8];
    bool picked[NUM_GVPAGES][8];
    int16_t anchor_phys[NUM_GVPAGES][8];
    uint8_t anchor_val[NUM_GVPAGES][8];
    uint8_t phys[8];
    bool phys_known[8];
    uint8_t fader[NUM_GFADERS];
    bool fpicked[NUM_GFADERS];
    int16_t fanchor_phys[NUM_GFADERS];
    uint8_t fanchor_val[NUM_GFADERS];
    uint8_t fphys[NUM_GFADERS];
    bool fphys_known[NUM_GFADERS];
    int page, preset;
    bool mute[5];
    bool sub, velcut;
    int chorus;
    uint8_t amp_s, flt_s;
    uint8_t decay;               // the preset's envelope decay
    int osc, mod;                // the wave and its shape level (Track < >)
    bool mod_style, mod_erase;   // buttons right of the pads held
    bool bpm_lock;               // BPM LOCK (Loop): a new style keeps the tempo
    uint8_t bank;                // the bank STYLE + a pad picks from (0..kStyleBanks - 1; both buttons + a pad)
    bool perf_top[8], perf_bot[8];  // PERFORM pads held
    uint32_t fill_n, fill_last;  // FILL: strokes so far, the last step
    bool keys_held[128];         // keys down (for Capture)
    bool key_low[kProgSplit];    // the lowest octave's keys held as the progression's key
    bool sustain;
    bool deferred[128];          // released under the pedal
    uint8_t pressure[kNumPads];  // pad pressure (rolls)
    uint32_t last_step;
    float bend, modwheel;
    Lfo lfo;
    float lfo_hz;
    uint32_t ticks;
    MidiMsg ring[kMidiRing];
    volatile uint8_t rhead, rtail;
    Event events[kEventQueue];
    uint8_t ev_head, ev_count;
    PsGesture psg;               // Device Lock / Select + NEXT PRESET (preset_store.h)

    void push_event(uint8_t type, uint8_t a, uint8_t b, uint8_t c) {
        if (ev_count == kEventQueue) return;
        Event &e = events[(ev_head + ev_count) % kEventQueue];
        e.type = type; e.a = a; e.b = b; e.c = c;
        ev_count++;
    }
    bool pop_event(Event &e) {
        if (ev_count == 0) return false;
        e = events[ev_head];
        ev_head = (uint8_t)((ev_head + 1) % kEventQueue);
        ev_count--;
        return true;
    }

    void load_preset(int i) {
        const SynthPreset &p = kSynthPresets[i];
        preset = i;
        for (int k = 0; k < 8; k++) knob[GV_SYNTH][k] = p.knob[k];
        decay = p.decay;
        osc = p.osc % NUM_OSC;
        mod = p.mod % 4;
        amp_s = p.amp_s; flt_s = p.flt_s;
        sub = p.sub; velcut = p.velcut; chorus = p.chorus;
    }
    void reanchor_knobs(int pg) {
        for (int k = 0; k < 8; k++) {
            const int d = (int)phys[k] - (int)knob[pg][k];
            picked[pg][k] = phys_known[k] && d >= -2 && d <= 2;
            anchor_phys[pg][k] = phys_known[k] ? phys[k] : -1;
            anchor_val[pg][k] = knob[pg][k];
        }
    }
    void reanchor_fader(int f) {
        const int d = (int)fphys[f] - (int)fader[f];
        fpicked[f] = fphys_known[f] && d >= -2 && d <= 2;
        fanchor_phys[f] = fphys_known[f] ? fphys[f] : -1;
        fanchor_val[f] = fader[f];
    }
    // Saved synth presets (preset_store.h): what load_preset() sets, as the
    // panel has it. decay and the sustain levels have no control: a save
    // keeps the values the current preset gave them. Not saved: the other
    // pages, the faders, the mutes (the loop's, not the synth's).
    // Tags (never reused): 1 the SYNTH knob page, 2 decay, 3 wave, 4 shape
    // level, 5-6 amp and filter sustain, 7 sub, 8 velocity > cutoff, 9 chorus.
    PS_COLD(gv_save_fields) void save_fields(PsWriter &w) const {
        w.raw(1, knob[GV_SYNTH], 8);
        w.u8(2, decay); w.u8(3, osc); w.u8(4, mod); w.u8(5, amp_s); w.u8(6, flt_s);
        w.u8(7, sub); w.u8(8, velcut); w.u8(9, chorus);
    }
    PS_COLD(gv_recall_fields) void recall_fields(const PsReader &r) {
        r.bytes(1, knob[GV_SYNTH], 8, 128);
        r.u8(2, decay, 128); r.u8(3, osc, NUM_OSC); r.u8(4, mod, 4); r.u8(5, amp_s, 128); r.u8(6, flt_s, 128);
        r.flag(7, sub); r.flag(8, velcut); r.u8(9, chorus, 4);
    }
    PS_COLD(gv_recall_saved) void recall_saved(int i) {
        if (ps_saved(i)) recall_fields(ps_reader(i));
    }
    // (handle() runs in tick(), on the DSP thread, where the store changes.)
    PS_COLD(gv_apply_preset) void apply_preset(int i) {
        load_preset(i);
        recall_saved(i);
        if (page == GV_SYNTH) reanchor_knobs(GV_SYNTH);
        push_event(GEV_SYNTHPRESET, (uint8_t)i, 0, 0);
    }
    // NEXT PRESET (fader button 9): the next synth preset; with Device Lock
    // armed the panel's synth preset saved into the current slot, with Device
    // Select the current slot's built-in back (neither steps on).
    PS_COLD(gv_preset_button) void preset_button() {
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
        apply_preset((preset + 1) % kNumSynthPresets);
    }

    void init() {
        g.init();
        for (int pg = 0; pg < NUM_GVPAGES; pg++)
            for (int k = 0; k < 8; k++) { picked[pg][k] = pg == GV_SYNTH; anchor_phys[pg][k] = -1; }
        for (int k = 0; k < 8; k++) {
            phys[k] = 0;
            phys_known[k] = false;
            knob[GV_GROOVE][k] = kGrooveKnobInit[k];
            knob[GV_BEAT][k] = kBeatKnobInit[k];
            knob[GV_PROG][k] = kProgKnobInit[k];
        }
        for (int f = 0; f < NUM_GFADERS; f++) {
            fader[f] = kGFaderInit[f];
            fpicked[f] = true;
            fanchor_phys[f] = -1;
            fphys[f] = 0;
            fphys_known[f] = false;
        }
        load_preset(0);
        recall_saved(0);  // power-on: synth preset 1 as saved
        psg.init();
        for (int pg = 0; pg < NUM_GVPAGES; pg++)
            for (int k = 0; k < 8; k++) anchor_val[pg][k] = knob[pg][k];
        for (int f = 0; f < NUM_GFADERS; f++) fanchor_val[f] = fader[f];
        page = GV_SYNTH;
        for (int i = 0; i < 5; i++) mute[i] = false;
        mod_style = mod_erase = false;
        bank = 0;
        bpm_lock = false;
        for (int i = 0; i < 8; i++) perf_top[i] = perf_bot[i] = false;
        fill_n = 0;
        fill_last = 0xFFFFFFFFu;
        for (int i = 0; i < 128; i++) { keys_held[i] = false; deferred[i] = false; }
        for (int i = 0; i < kProgSplit; i++) key_low[i] = false;
        sustain = false;
        for (int i = 0; i < kNumPads; i++) pressure[i] = 0;
        last_step = 0;
        bend = modwheel = 0.0f;
        lfo.init();
        lfo_hz = 5.0f;
        ticks = 0;
        rhead = rtail = 0;
        ev_head = ev_count = 0;
        g.clock.set_bpm(groove_tempo(knob[GV_GROOVE][GK_TEMPO]));
    }

    // ---- MIDI in: queued here, handled in tick() (one consumer)
    void midi(uint8_t s, uint8_t d1, uint8_t d2) {
        const uint8_t next = (uint8_t)((rtail + 1) % kMidiRing);
        if (next == rhead) return;  // full: drop
        ring[rtail].s = s; ring[rtail].d1 = d1; ring[rtail].d2 = d2;
        __asm__ volatile("" ::: "memory");
        rtail = next;
    }

    // Bottom row = kit pads 0..7, top row = 8..15 (Launchkey::pad_index has
    // the rows the other way round, for freak's presets on top).
    static int drum_pad(uint8_t note) {
        const int i = Launchkey::pad_index(note);
        return i < 0 ? -1 : (i >= 8 ? i - 8 : i + 8);
    }

    int prog_zone() const { return knob_zone(knob[GV_PROG][PK_PROG], NUM_PROG_ZONES); }
    void on_knob(int k, uint8_t v) {
        const int p = page, z0 = prog_zone();
        if (Launchkey::follow(knob[p][k], picked[p][k], anchor_phys[p][k], anchor_val[p][k], v))
            push_event(EV_PICKED, (uint8_t)p, (uint8_t)k, knob[p][k]);
        if (prog_zone() != z0) push_event(GEV_PROG, (uint8_t)prog_zone(), 0, 0);
        phys[k] = v;
        phys_known[k] = true;
        if (p == GV_GROOVE) {
            if (k == GK_TEMPO) g.clock.set_bpm(groove_tempo(knob[p][k]));
            if (k == GK_SWING) g.swing = unit(knob[p][k]);
            if (k == GK_DRUNK) g.drunk = unit(knob[p][k]);
        }
    }
    void on_fader(int f, uint8_t v) {
        if (Launchkey::follow(fader[f], fpicked[f], fanchor_phys[f], fanchor_val[f], v))
            push_event(EV_PICKED, kPickedFader, (uint8_t)f, fader[f]);
        fphys[f] = v;
        fphys_known[f] = true;
    }
    void on_button(int b) {
        if (b <= GB_MCHORDS) { mute[b] = !mute[b]; return; }
        switch (b) {
        case GB_SUB: sub = !sub; break;
        case GB_VELCUT: velcut = !velcut; break;
        case GB_CHORUS: chorus = (chorus + 1) % 4; push_event(GEV_CHORUS, (uint8_t)chorus, 0, 0); break;
        case GB_PRESET: preset_button(); break;
        }
    }
    void set_page(int p, uint8_t src) {
        if (p != page) push_event(EV_PAGE, (uint8_t)p, src, 0);
        page = p;
        reanchor_knobs(p);
    }
    // Knob CC from pot mode p (pot_cc): 1 = SYNTH, 2 = PROGRESSION, 3 = GROOVE.
    void on_pot(int pc, uint8_t v, uint8_t cc) {
        const int m = pc >> 3, pg = m == POT_SOUND ? GV_SYNTH : m == POT_MOD ? GV_PROG : GV_GROOVE;
        if (pg != page) set_page(pg, cc);
        on_knob(pc & 7, v);
    }
    // Knob CC from pot mode 4 (CC 81-88): the BEAT page.
    void on_beat_pot(int k, uint8_t v, uint8_t cc) {
        if (page != GV_BEAT) set_page(GV_BEAT, cc);
        on_knob(k, v);
    }
    // A PERFORM pad (top: the first row of PT_*, bottom: PB_*), down or up.
    void perform(bool top, uint8_t note, bool down, BlockOut &out) {
        const int i = patch_pad(note);
        if (i < 0) return;
        if (top) {
            perf_top[i] = down;
            if (i == PT_BUSY || i == PT_SPARSE) {  // the one held wins; BUSY over SPARSE
                g.density_hold = perf_top[PT_BUSY] ? kBusy : perf_top[PT_SPARSE] ? kSparse : -1.0f;
            } else if (i >= PT_REP4 && i <= PT_REP16) {
                if (down) {
                    g.repeat_start(kRepLen[i - PT_REP4]);
                } else {  // another repeat pad still held takes over; none: off
                    int h = -1;
                    for (int r = PT_REP4; r <= PT_REP16; r++)
                        if (perf_top[r]) h = r;
                    if (h < 0) g.repeat_stop();
                    else g.repeat_start(kRepLen[h - PT_REP4]);
                }
            } else if (i == PT_FILL && down) {
                fill_n = 0;
                fill_last = 0xFFFFFFFFu;
            }
            return;  // the kills are read in tick()
        }
        perf_bot[i] = down;
        if (!down) return;
        if (i <= PB_SCENE4) {  // with the upper button right of the pads held: store
            if (mod_style) { g.scene_store(i); push_event(GEV_SCENE, (uint8_t)i, 1, 0); }
            else push_event(GEV_SCENE, (uint8_t)i, g.scene_recall(i, out) ? 0 : 2, 0);
        } else if (i == PB_VARIATION && g.style >= 0) {
            g.generate(g.style, true);
            push_event(GEV_STYLE, (uint8_t)g.style, 1, 0);
        }
    }
    // FILL, while held and the loop runs: the snare on every 16th, rising
    // from velocity 40 by 6 a step (accented from the 14th), and the low tom
    // on the third 16th of each beat. Played, not recorded.
    void fills(BlockOut &out) {
        if (!perf_top[PT_FILL] || !g.clock.running) return;
        const uint32_t step = g.now() / kStepTicks;
        if (step == fill_last) return;
        fill_last = step;
        const int v = 40 + 6 * (int)fill_n;
        out.drum(P_SNARE, v > 127 ? 127 : v);
        if ((step & 3u) == 2u) out.drum(P_TOM, 90);
        fill_n++;
    }
    // After a style: the GROOVE knobs tempo, swing and drunk take its values
    // (the physical knobs pick them up when turned through them).
    void style_knobs() {
        const float t = (g.clock.bpm - kTempoMin) * (127.0f / kTempoSpan) + 0.5f;
        knob[GV_GROOVE][GK_TEMPO] = (uint8_t)(t < 0.0f ? 0.0f : t > 127.0f ? 127.0f : t);
        knob[GV_GROOVE][GK_SWING] = (uint8_t)(g.swing * 127.0f + 0.5f);
        knob[GV_GROOVE][GK_DRUNK] = (uint8_t)(g.drunk * 127.0f + 0.5f);
        if (page == GV_GROOVE) reanchor_knobs(GV_GROOVE);
        else {
            static const uint8_t ks[3] = {GK_TEMPO, GK_SWING, GK_DRUNK};
            for (int i = 0; i < 3; i++) anchor_val[GV_GROOVE][ks[i]] = knob[GV_GROOVE][ks[i]];
        }
    }

    void key_on(uint8_t n, uint8_t v, BlockOut &out) {
        if (mod_erase) {  // lower button right of the pads + a key: clear the chords
            g.loop.snapshot();
            g.loop.erase(EV_ON, -1);
            g.resync();
            g.release_loop_notes(out);
            push_event(GEV_CLEAR, 1, 0, 0);
            return;
        }
        if (n < kProgSplit && prog_zone() != PROG_OFF) {  // the progression's key: the lowest held, at the next bar line
            key_low[n] = true;
            int lo = n;
            for (int k = 0; k < n; k++)
                if (key_low[k]) { lo = k; break; }
            g.prog.key_req = lo % 12;
            push_event(GEV_KEY, (uint8_t)(lo % 12), 0, 0);
            return;
        }
        if (deferred[n]) { deferred[n] = false; g.live(EV_OFF, n, 0, out); }
        keys_held[n] = true;
        g.live(EV_ON, n, v, out);
    }
    void key_off(uint8_t n, BlockOut &out) {
        if (n < kProgSplit && key_low[n]) { key_low[n] = false; return; }
        if (!keys_held[n]) return;
        keys_held[n] = false;
        if (sustain) { deferred[n] = true; return; }
        g.live(EV_OFF, n, 0, out);
    }
    void pedal(bool down, BlockOut &out) {
        sustain = down;
        if (down) return;
        for (int k = 0; k < 128; k++)
            if (deferred[k]) { deferred[k] = false; g.live(EV_OFF, (uint8_t)k, 0, out); }
    }
    void on_pad(uint8_t note, uint8_t v, bool is_pressure, BlockOut &out) {
        const int d = drum_pad(note);
        if (d < 0) return;
        if (is_pressure) { pressure[d] = v; return; }
        if (v == 0) { pressure[d] = 0; return; }  // release
        if (mod_style && mod_erase) {  // both buttons: pad d picks bank d (2026-12-14), checked before either alone
            const bool ok = d < kStyleBanks;  // a bank with no styles is refused: STYLE + a pad keeps working
            if (ok) bank = (uint8_t)d;
            push_event(GEV_BANK, (uint8_t)d, ok, 0);
            return;
        }
        if (mod_style) {
            const int s = bank * kStylesPerBank + d;
            const bool vary = g.style == s;
            const float keep = g.clock.bpm;
            g.generate(s, vary);
            if (bpm_lock) g.clock.set_bpm(keep);  // set_bpm is a function of bpm alone: the clock is as before
            style_knobs();
            push_event(GEV_STYLE, (uint8_t)s, vary, 0);
            return;
        }
        if (mod_erase) {
            g.loop.snapshot();
            g.loop.erase(EV_DRUM, d);
            g.resync();
            push_event(GEV_CLEAR, 2, (uint8_t)d, 0);
            return;
        }
        g.live(EV_DRUM, (uint8_t)d, v, out);
    }
    void transport(uint8_t cc, BlockOut &out) {
        switch (cc) {
        case 115: g.play(); push_event(GEV_TRANSPORT, 1, 0, 0); break;           // Play
        case 116: g.stop(out); push_event(GEV_TRANSPORT, 0, 0, 0); break;        // Stop
        case 117:                                                               // Record
            if (mod_erase) {
                g.loop.snapshot();
                g.loop.erase(-1, -1);
                g.resync();
                g.release_loop_notes(out);
                push_event(GEV_CLEAR, 0, 0, 0);
            } else {
                g.record_toggle();
                push_event(GEV_REC, g.recording, 0, 0);
            }
            break;
        case 118: bpm_lock = !bpm_lock; push_event(GEV_BPMLOCK, bpm_lock, 0, 0); break;  // Loop: BPM LOCK
        case 74: push_event(GEV_CAPTURE, g.capture(keys_held), 0, 0); break;    // Capture MIDI
        case 75: g.quantize = !g.quantize; push_event(GEV_QUANT, g.quantize, 0, 0); break;  // Quantise
        case 76: g.click_on = !g.click_on; push_event(GEV_CLICK, g.click_on, 0, 0); break;  // Click
        case 77:                                                                 // Undo
            if (g.loop.undo()) { g.release_loop_notes(out); g.resync(); push_event(GEV_UNDO, 0, 0, 0); }
            break;
        }
    }

    void handle(uint8_t s, uint8_t d1, uint8_t d2, BlockOut &out) {
        const uint8_t type = s & 0xF0, ch = s & 0x0F;
        if (ch == 0 && type == 0x90) { if (d2 > 0) key_on(d1, d2, out); else key_off(d1, out); }
        else if (ch == 0 && type == 0x80) key_off(d1, out);
        else if (ch == 0 && type == 0xB0) {
            const int pc = pot_cc(d1);
            if (pc >= 0) on_pot(pc, d2, d1);                     // pot mode = page
            else if (d1 >= kBeatCC0 && d1 < kBeatCC0 + 8) on_beat_pot(d1 - kBeatCC0, d2, d1);  // pot mode 4
            else if (d1 >= 71 && d1 <= 79) on_fader(d1 - 71, d2);
            else if (d1 >= 11 && d1 <= 19) on_button(d1 - 11);  // each press acts
            else if (d1 == 1) modwheel = unit(d2);
            else if (d1 == 64) pedal(d2 >= 64, out);
        } else if (ch == 0 && type == 0xE0) {
            bend = (float)(((int)d2 << 7 | d1) - 8192) * (1.0f / 8192.0f);
        } else if ((ch == kPerfTopCh || ch == kPerfBotCh) && (type == 0x90 || type == 0x80)) {
            perform(ch == kPerfTopCh, d1, type == 0x90 && d2 > 0, out);  // pad mode 2
        } else if (ch == 9 && type == 0x90) on_pad(d1, d2, false, out);
        else if (ch == 9 && type == 0x80) on_pad(d1, 0, false, out);
        else if (ch == 9 && type == 0xA0) on_pad(d1, d2, true, out);
        else if (ch == 15 && type == 0xB0) {
            if (d1 == 104) { mod_style = d2 > 0; return; }   // held: modifiers
            if (d1 == 105) { mod_erase = d2 > 0; return; }
            if (psg.cc(d1, d2, ticks)) return;  // Device Select / Lock, press and release: armed for NEXT PRESET
            if (d2 == 0) return;
            switch (d1) {
            case 102: osc = (osc + 1) % NUM_OSC; push_event(GEV_OSC, (uint8_t)osc, (uint8_t)mod, 0); break;  // <: the wave
            case 103: mod = (mod + 1) % 4; push_event(GEV_OSC, (uint8_t)osc, (uint8_t)mod, 0); break;        // >: its shape
            default: transport(d1, out);
            }
        }
    }

    // Pads pressed past 3/4 of their pressure roll in 16ths, at the
    // pressure's velocity, on the swung grid (and are recorded so).
    void rolls(BlockOut &out) {
        if (!g.clock.running) return;
        const uint32_t step = g.now() / kStepTicks;
        if (step == last_step) return;
        last_step = step;
        for (int d = 0; d < kNumPads; d++)
            if (pressure[d] >= 96) g.live(EV_DRUM, (uint8_t)d, pressure[d], out);
    }

    // Once per block: MIDI in, the loop, then the buses.
    void tick() {
        ticks++;
        GrooveBus &b = gbus_groove();
        g.tick(b.out);  // clears out, then plays the loop
        while (rhead != rtail) {
            const MidiMsg m = ring[rhead];
            rhead = (uint8_t)((rhead + 1) % kMidiRing);
            handle(m.s, m.d1, m.d2, b.out);
        }
        rolls(b.out);
        fills(b.out);
        b.out.kit = g.kit_bank;  // after the MIDI: a style picked in this block sets its kit

        const uint8_t *s = knob[GV_SYNTH], *x = knob[GV_GROOVE];
        SynthParams &sp = b.synth;
        sp.osc = osc;
        sp.mod = (float)mod * (1.0f / 3.0f);
        sp.lfo_cut = kLfoCutOct * unit(s[SK_LFODEPTH]);
        lfo_hz = Launchkey::lfo_rate(s[SK_LFORATE]);
        sp.detune = unit(s[SK_DETUNE]);
        sp.cutoff_oct = 10.0f * unit(s[SK_CUTOFF]);
        sp.reso = unit(s[SK_RESO]);
        sp.env_amt = 6.0f * unit(s[SK_ENVAMT]);
        sp.f_a = sp.a_a = attack_time(s[SK_ATTACK]);
        sp.f_d = sp.a_d = decay_time(decay);
        sp.f_r = sp.a_r = release_time(s[SK_RELEASE]);
        sp.a_s = unit(amp_s);
        sp.f_s = unit(flt_s);
        sp.sub = sub;
        sp.velcut = velcut;
        sp.bend = 2.0f * bend;
        sp.vib = 0.4f * modwheel;
        sp.lfo = lfo.tick(lfo_hz, 1);  // triangle: the wave's shape, the cutoff, vibrato
        b.chorus = chorus;
        b.crush = unit(fader[GF_CRUSH]);
        // the BEAT page
        const uint8_t *bt = knob[GV_BEAT];
        g.density = 0.5f + 0.5f * beat_bip(bt[BK_DENSITY]);
        g.evolve = unit(bt[BK_EVOLVE]);
        g.ghosts = beat_bip(bt[BK_GHOSTS]);
        g.accent = beat_bip(bt[BK_ACCENT]);
        g.hat_swing = unit(bt[BK_HATSWING]);
        for (int i = 0; i < NUM_DRUM_GROUPS; i++) { b.drum_rate[i] = 1.0f; b.drum_dk[i] = 1.0f; }
        b.drum_rate[G_KICK] = fast_exp2(beat_bip(bt[BK_KICKTUNE]));    // +-1 octave
        b.drum_rate[G_SNARE] = fast_exp2(beat_bip(bt[BK_SNARETUNE]));
        b.drum_dk[G_HATS] = hat_dk(bt[BK_HATDECAY]);
        // the PROGRESSION page
        const uint8_t *pk = knob[GV_PROG];
        ProgSet &ps = g.prog.set;
        ps.prog = prog_zone();
        ps.changes = knob_zone(pk[PK_CHANGES], NUM_CHANGES);
        ps.colour = knob_zone(pk[PK_COLOUR], NUM_COLOURS);
        ps.voicing = knob_zone(pk[PK_VOICING], NUM_VOICINGS);
        ps.centre = prog_centre(pk[PK_REGISTER]);
        ps.rhythm = knob_zone(pk[PK_RHYTHM], kNumRhythms + 1);
        ps.var = unit(pk[PK_VARIATION]);
        ps.len = prog_len(pk[PK_LENGTH]);
        // mutes (fader buttons, latched) and kills (PERFORM pads, held)
        const bool kill[NUM_DRUM_GROUPS] = {perf_top[PT_KILLKICK], perf_top[PT_KILLSNARE], perf_bot[PB_KILLHATS],
                                            perf_bot[PB_KILLPERC]};
        for (int i = 0; i < NUM_DRUM_GROUPS; i++) {
            const float u = unit(fader[GF_KICK + i]);
            b.group_gain[i] = (mute[i] || kill[i]) ? 0.0f : u * u;
        }
        const float c = unit(fader[GF_CHORDS]);
        b.chords_gain = (mute[GB_MCHORDS] || perf_bot[PB_KILLCHORDS]) ? 0.0f : c * c;
        b.drum_send = unit(fader[GF_DSEND]);
        b.chord_send = unit(fader[GF_CSEND]);
        b.delay_t = delay_beats(x[GK_DTIME]) * 60.0f / g.clock.bpm;
        b.delay_fb = 0.9f * unit(x[GK_DFB]);
        b.delay_level = unit(x[GK_DLEVEL]);
        b.rev_level = unit(x[GK_RLEVEL]);
        b.rev_time = unit(x[GK_RTIME]);
        const float m = unit(fader[GF_MASTER]);
        b.master = m * m;
    }
};

#pragma GCC pop_options

// The sound objects' blocks, shared by objects/groove_drums.axo,
// groove_synth.axo and the host renderer. They run after the hub's tick.
inline void groove_drums_block(Drums &d, const GrooveBus &b, float *dl, float *dr, float *sl, float *sr) {
    for (int i = 0; i < b.out.nd; i++) {
        const int p = b.out.dpad[i], gr = kPads[p % kNumPads].group;
        d.trigger(kit(), p, b.out.dvel[i], b.drum_rate[gr], b.drum_dk[gr], b.out.kit);
    }
    d.render(b.group_gain, b.drum_send, dl, dr, sl, sr);
}
// No step on a ringing chord (2026-12-05: NEXT PRESET stepped the chords by
// 0.033). The wave, its shape level, the sub, the sustain levels (only a
// preset sets them) and the chorus switch through a dip: the chords fade out
// on the parameters they had (kDipBlocks, 2 ms), the voices take the new
// ones in silence and fade back in (2 ms). A chorus change also waits at the
// bottom until its line holds only silence: kChorusFlush blocks = 256
// samples, past its longest read (254.4 samples ago, i.e. samples 254 and
// 255 back). Continuous parameters (knobs, the LFO, bend) pass at once
// outside a dip and wait during one (at most 2 + 5.3 + 2 ms). The chords'
// level (fader 5, mute, KILL CHORDS) moves with tau 5 ms (kGrooveGainSlew,
// as the drum groups); level x dip is ramped per sample from the last
// block's end, so the gain is continuous.
const int kDipBlocks = 6, kChorusFlush = 16;
inline bool synth_switches(const SynthParams &a, int ca, const SynthParams &b, int cb) {
    return a.osc != b.osc || a.mod != b.mod || a.sub != b.sub || a.a_s != b.a_s || a.f_s != b.f_s || ca != cb;
}
inline void groove_synth_block(Synth &s, Chorus &ch, const GrooveBus &b, float *mono, float *l, float *r,
                               float *sl, float *sr) {
    if (b.out.all_off) s.all_off();
    for (int i = 0; i < b.out.nn; i++) {
        if (b.out.ntype[i] == EV_ON) s.note_on(b.out.nnote[i], b.out.nvel[i]);
        else s.note_off(b.out.nnote[i]);
    }
    if (!s.primed) { s.cur = b.synth; s.cur_chorus = b.chorus; s.gain_s = b.chords_gain; s.dipn = kDipBlocks; s.hold = 0; s.primed = true; }
    const float dip0 = (float)s.dipn * (1.0f / kDipBlocks);
    if (synth_switches(s.cur, s.cur_chorus, b.synth, b.chorus)) {
        if (s.dipn > 0) s.dipn--;
        else if (s.cur_chorus != b.chorus && s.hold < kChorusFlush) s.hold++;
        else { s.cur = b.synth; s.cur_chorus = b.chorus; s.hold = 0; }
    } else {
        s.cur = b.synth;
        if (s.dipn < kDipBlocks) s.dipn++;
    }
    const float dip1 = (float)s.dipn * (1.0f / kDipBlocks);
    s.render(s.cur, mono);
    // Four loud voices can sum past 1: the soft clip bounds them by 2/3.
    // CRUSH works on the full-scale sum, before the chords' level.
    for (int i = 0; i < kBlock; i++) mono[i] = soft_clip(mono[i]);
    s.crush(b.crush, mono);
    const float g0 = s.gain_s * dip0;
    s.gain_s += kGrooveGainSlew * (b.chords_gain - s.gain_s);
    const float dg = (s.gain_s * dip1 - g0) * (1.0f / kBlock);
    float g = g0;
    for (int i = 0; i < kBlock; i++) { g += dg; mono[i] *= g; }
    ch.process(s.cur_chorus, mono, l, r);
    for (int i = 0; i < kBlock; i++) { sl[i] = b.chord_send * l[i]; sr[i] = b.chord_send * r[i]; }
}

}  // namespace freak

#endif
