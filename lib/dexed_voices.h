// dexed_voices.h: the dexed patch's DX7 voices (msfa, lib/msfa.h, and Dexed's
// Mark I engine, lib/msfa_mki.h: GPL-3.0, so a built dexed patch is GPL-3.0),
// played from the DexedBus (lib/dexed_ctl.h), into one mono output.
//
// Per 16-sample block:
//  1. A new voice on the bus (version) is copied; the notes keep a pointer to
//     that copy (Dx7Note stores it), so it changes only here. Another voice
//     chosen (DexedBus::program) re-voices nothing: the notes sounding then
//     keep the voice they started with (msfa reads the voice data only in
//     init and update; compute and keyup use the note's own state), and the
//     new voice plays from the next note. Re-voicing a ringing note with
//     another voice changed its levels and frequencies at once: a click
//     (tests/test_dexed.cpp, test_clicks: 69 to 592 on the click measure).
//     The shared LFO takes the new voice's speed, delay and wave.
//  2. Note-ons: at most kDxNoteOnsPerBlock per block, the rest wait a block
//     (333 us each). A key that takes a voice still audible (its last block
//     above kDxAudible, about -78 dB) waits while that voice fades out over
//     kDxStealBlocks (2 ms, linear), then starts: msfa's init restarts the
//     envelopes from 0, which cut the sounding note at once (8 notes on 6
//     voices: 125 to 184 on the click measure). The cost: a 2 ms delay, only
//     for such keys. The allocator (DexedCtl::key_on) takes the quietest
//     voice, from the levels published here (dxlevel()). Measured on the board (patches/bench_dexed): a note-on
//     costs 2,700-3,900 cycles and one voice 2,400-5,900 cycles per block, of
//     56,000; eight note-ons and eight voices in one block would overrun.
//  3. Releases (the bus gate fell): Dx7Note::keyup.
//  4. Notes that started before the last edit of the voice are re-voiced
//     (Dx7Note::update: frequencies, levels, envelope targets; the envelope
//     state and phases carry on), one per block for the same reason; only
//     notes of the current voice (1.), and each keeps the algorithm and the
//     feedback it started with: a new routing, or a step of the feedback
//     shift (a factor of 2), changes a sounding note's waveform at once
//     (Track > on a held chord: 552 on the click measure; a FEEDBACK step on
//     a held bass: 6.6). Those two act from the next note.
//  5. Every sounding voice (Dx7Note::isPlaying: a carrier envelope active)
//     renders into its own int32 buffer, converted as Dexed does (>> 4, Q24
//     = 1.0, clipped to +-1 per voice) and summed in float. Separate buffers:
//     eight voices at full scale would overflow an int32 sum.
//  6. A DC blocker (one-pole high-pass, -3 dB at 5 Hz; -0.26 dB at 20 Hz):
//     FM puts energy at 0 Hz when a sideband lands there (ratios 1:1), and a
//     carrier fixed at 1 Hz (preset 8) swings slowly by up to 0.17 of full
//     scale (host render); this keeps it out of the delay, reverb and
//     headroom. Then the output low-pass (a zero-delay-feedback state-variable filter,
//     Zavalishin's TPT form: stable for every cutoff and Q > 0) unless the
//     controls bypass it, then the gain kDxGain. The filter comes in and goes
//     out by a crossfade of kDxFilterXf samples: started from rest under a
//     sounding chord, its first samples were a transient (up to 2195 on the
//     click measure); its start now has weight 0, rising linearly.
//
// Engine objects live in raw storage built with placement new and are never
// destroyed (CLAUDE.md: no static objects with non-trivial destructors).
// Header-only, C++11.
#ifndef DEXED_VOICES_H
#define DEXED_VOICES_H

#include <new>
#include <math.h>
#include <string.h>

#include "msfa_mki.h"
#include "dexed_ctl.h"

namespace freak {

const int kDxNoteOnsPerBlock = 2;
// Taking a sounding voice: audible above 2^11 of Q24 full scale (-78 dB; the
// level is an OR of magnitudes, within a factor 2 of the peak), faded out
// over 6 blocks (96 samples, 2 ms) before the new note starts.
const uint32_t kDxAudible = 1u << 11;
const int kDxStealBlocks = 6;
// Output gain: one voice peaks at 0.15..0.37 (C4, velocity 100, host
// render); 0.5 leaves room for chords before the outlet's clamp at +-1.
const float kDxGain = 0.5f;
// DC blocker pole: R = 1 - 2 pi fc / fs, fc = 5 Hz (0 < R < 1: stable).
const float kDxDcR = 1.0f - 2.0f * kPi * 5.0f / kSampleRate;
// The output filter's crossfade: 240 samples (5 ms, the click rule's switch
// time; duo crossfades its filters as long), 15 blocks of 1/15 each.
const int kDxFilterXf = 240;
const float kDxFilterStep = (float)kBlock / (float)kDxFilterXf;

struct DxSvf {
    float ic1, ic2, a1, a2, a3;
    void init() { ic1 = ic2 = 0.0f; set(1000.0f, 0.707f); }
    void set(float fc, float q) {
        fc = clampf(fc, 20.0f, 0.45f * kSampleRate);
        // freak_dsp.h's fast_tan_pi (no libm: newlib's tanf cost 2.8 KB of SRAM1);
        // fc / fs <= 0.45 < 0.5, inside its domain.
        const float g = fast_tan_pi(fc / kSampleRate), k = 1.0f / q;
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
    void process(float *x, int n) {
        float s1 = ic1, s2 = ic2;
        for (int i = 0; i < n; i++) {
            const float v3 = x[i] - s2;
            const float v1 = a1 * s1 + a2 * v3;
            const float v2 = s2 + a2 * s1 + a3 * v3;
            s1 = 2.0f * v1 - s1;
            s2 = 2.0f * v2 - s2;
            x[i] = v2;
        }
        ic1 = s1; ic2 = s2;
    }
};

// Engines: msfa's FmCore ("Modern") and Dexed's Mark I (lib/msfa_mki.h,
// GPL-3.0). Both render a Dx7Note through Controllers::core; each engine has
// its own Controllers, and a note keeps the engine it started with, so a
// switch never changes a sounding note (no click). A voice that starts a
// note on the other engine is constructed afresh: the two engines keep the
// operators' last gain (gain_out) on different scales (Modern: a linear
// gain; Mark I: an attenuation, 0 = silent too), and a fresh note has 0.
// (DX_ENGINE_*: lib/dexed_ctl.h.)

struct DexedVoices {
    uint32_t core_mem[(sizeof(msfa::FmCore) + 3) / 4];
    uint32_t mki_mem[(sizeof(msfa::EngineMkI) + 3) / 4];
    uint32_t note_mem[kDxVoices][(sizeof(msfa::Dx7Note) + 3) / 4];
    msfa::FmCore *core;
    msfa::EngineMkI *mki;
    msfa::Dx7Note *note[kDxVoices];
    uint8_t note_engine[kDxVoices];
    msfa::Controllers ctrls_e[NUM_DX_ENGINES];
    msfa::TuningState ts;
    msfa::Lfo lfo;
    uint8_t voice[156];
    uint32_t version_seen;
    uint32_t trig_seen[kDxVoices];
    bool started[kDxVoices], released[kDxVoices], stale[kDxVoices];
    uint8_t key[kDxVoices], vel[kDxVoices];  // as started (key after the voice's transpose)
    uint32_t program_seen, prog;             // DexedBus::program last seen; voices chosen so far
    uint32_t note_prog[kDxVoices];           // the voice (prog) each note started on
    uint8_t note_alg[kDxVoices], note_fb[kDxVoices];  // the algorithm and feedback it started with
    uint8_t revoice[156];                    // a re-voiced note's data: the voice, its own algorithm and feedback
    uint8_t fade[kDxVoices];                 // blocks left of a taken voice's fade-out (0: none)
    bool hushed[kDxVoices];                  // faded out: silent until its new note starts
    int last_started, rr_on, rr_upd;
    DxSvf svf;
    float dc_x1, dc_y1;
    float fw;              // the filtered path's weight: 0 bypassed .. 1 filtered
    int32_t ibuf[16];
    uint32_t deferred;  // note-ons that waited a block (statistics)

    // Fills msfa's tables (about 3 M cycles on the board: once, at patch start).
    void init() {
        msfa::msfa_init(kSampleRate);
        memset(core_mem, 0, sizeof core_mem);
        memset(mki_mem, 0, sizeof mki_mem);
        memset(note_mem, 0, sizeof note_mem);  // fb_buf_ starts at 0 (msfa leaves it unset)
        core = new (core_mem) msfa::FmCore();
        mki = new (mki_mem) msfa::EngineMkI();  // fills its two tables (float maths, once)
        for (int i = 0; i < kDxVoices; i++) {
            note[i] = new (note_mem[i]) msfa::Dx7Note(&ts, nullptr);
            note_engine[i] = DX_ENGINE_MODERN;
        }
        for (int e = 0; e < NUM_DX_ENGINES; e++) {
            msfa::Controllers &c = ctrls_e[e];
            c.pitch_cc = 0x2000;
            c.pitch_range_up = c.pitch_range_dn = 2;
            c.pitch_step = 0;
            c.masterTune = 0;
            c.modwheel_cc = c.foot_cc = c.breath_cc = c.aftertouch_cc = 0;
            c.portamento_enable_cc = false;
            c.portamento_cc = 0;
            c.portamento_gliss_cc = false;
            c.mpeEnabled = false;
            c.wheel.range = 100; c.wheel.pitch = true; c.wheel.amp = false; c.wheel.eg = false;
            c.foot.range = c.breath.range = c.at.range = 0;
            c.core = e == DX_ENGINE_MKI ? (msfa::FmCore *)mki : core;
            c.refresh();
        }
        memset(voice, 0, sizeof voice);
        version_seen = 0;
        for (int i = 0; i < kDxVoices; i++) {
            trig_seen[i] = 0; started[i] = false; released[i] = true; stale[i] = false; key[i] = 60; vel[i] = 100;
            note_prog[i] = 0; note_alg[i] = 0; note_fb[i] = 0;
            fade[i] = 0; hushed[i] = false; dxlevel()[i] = 0;
        }
        program_seen = 0;
        prog = 0;
        last_started = -1;
        rr_on = rr_upd = 0;
        svf.init();
        dc_x1 = dc_y1 = 0.0f;
        fw = 0.0f;
        deferred = 0;
    }

    bool any_gate(const DexedBus &b, int except) const {
        for (int i = 0; i < kDxVoices; i++)
            if (i != except && started[i] && b.vgate[i] && !released[i]) return true;
        return false;
    }

    void block(const DexedBus &b, float *out) {
        // 1. the voice
        if (b.program != program_seen) {  // another voice: the notes sounding keep theirs
            program_seen = b.program;
            prog++;
            for (int i = 0; i < kDxVoices; i++) stale[i] = false;
        }
        if (b.version != version_seen) {
            memcpy(voice, b.voice, 156);
            lfo.reset(voice + 137);
            for (int i = 0; i < kDxVoices; i++) stale[i] = started[i] && note_prog[i] == prog;
            version_seen = b.version;
        }
        for (int e = 0; e < NUM_DX_ENGINES; e++) {
            msfa::Controllers &c = ctrls_e[e];
            c.pitch_cc = b.pitch_cc;
            c.modwheel_cc = b.modwheel;
            c.portamento_enable_cc = b.porta_on;
            c.portamento_cc = b.porta_time;
            c.refresh();
        }
        const uint8_t engine = b.engine < NUM_DX_ENGINES ? b.engine : (uint8_t)DX_ENGINE_MODERN;
        // 2. note-ons
        int ons = 0;
        const int on0 = rr_on;  // fixed for the pass (rr_on moves inside it)
        for (int j = 0; j < kDxVoices; j++) {
            const int i = (on0 + j) % kDxVoices;
            if (b.vtrig[i] == trig_seen[i]) continue;
            if (fade[i]) continue;  // fading out for this key
            const bool stealing = started[i] && note[i]->isPlaying();
            if (!hushed[i] && stealing && dxlevel()[i] >= kDxAudible) {
                fade[i] = kDxStealBlocks;  // still audible: fade it out first
                continue;
            }
            if (ons == kDxNoteOnsPerBlock) { deferred++; continue; }
            const int k = dx_clampi((int)b.vnote[i] + (int)voice[144] - 24, 0, 127);
            // A fresh note for the other engine (see above), and for a voice
            // faded out: the faded note ran on at full level inside, and msfa
            // interpolates each operator's gain across the first block from the
            // last one (gain_out), so its gains burst into the new note (127 on
            // the click measure). A fresh note starts as a voice never used:
            // gains, feedback memory and phases 0. (A voice taken under
            // kDxAudible keeps msfa's init, as before: its burst is under -78 dB.)
            if (note_engine[i] != engine || hushed[i]) {
                memset(note_mem[i], 0, sizeof note_mem[i]);
                note[i] = new (note_mem[i]) msfa::Dx7Note(&ts, nullptr);
                note_engine[i] = engine;
            }
            hushed[i] = false;
            if (!any_gate(b, i)) lfo.keydown();
            note[i]->init(voice, k, b.vvel[i], 1, &ctrls_e[engine]);
            if (voice[136] && !stealing) note[i]->oscSync();
            if (b.porta_on && b.porta_time > 0 && last_started >= 0 && last_started != i)
                note[i]->initPortamento(*note[last_started]);
            trig_seen[i] = b.vtrig[i];
            started[i] = true; released[i] = false; stale[i] = false;
            key[i] = (uint8_t)k; vel[i] = b.vvel[i];
            note_prog[i] = prog; note_alg[i] = voice[134]; note_fb[i] = voice[135];
            last_started = i;
            rr_on = (i + 1) % kDxVoices;
            ons++;
        }
        // 3. releases
        for (int i = 0; i < kDxVoices; i++)
            if (started[i] && !released[i] && trig_seen[i] == b.vtrig[i] && !b.vgate[i]) {
                note[i]->keyup();
                released[i] = true;
            }
        // 4. one re-voicing per block
        const int upd0 = rr_upd;
        for (int j = 0; j < kDxVoices; j++) {
            const int i = (upd0 + j) % kDxVoices;
            if (!stale[i]) continue;
            stale[i] = false;
            rr_upd = (i + 1) % kDxVoices;
            if (note[i]->isPlaying()) {
                const uint8_t *v = voice;
                if (voice[134] != note_alg[i] || voice[135] != note_fb[i]) {
                    memcpy(revoice, voice, 156);
                    revoice[134] = note_alg[i];
                    revoice[135] = note_fb[i];
                    v = revoice;  // (msfa keeps the pointer for MTS retuning only, unused here)
                }
                note[i]->update(v, key[i], vel[i], 1);
                break;
            }
        }
        // 5. render
        for (int s = 0; s < 16; s++) out[s] = 0.0f;
        const int32_t lv = lfo.getsample(), ld = lfo.getdelay();
        uint32_t *lev = dxlevel();
        for (int i = 0; i < kDxVoices; i++) {
            if (!started[i] || !note[i]->isPlaying() || hushed[i]) { lev[i] = 0; continue; }
            for (int s = 0; s < 16; s++) ibuf[s] = 0;
            note[i]->compute(ibuf, lv, ld, &ctrls_e[note_engine[i]]);
            if (fade[i]) { fade_out(i, out); continue; }
            int32_t acc = 0;  // the level: OR of |v| (v ^ (v >> 31) = |v| - [v < 0])
            for (int s = 0; s < 16; s++) {
                const int32_t v = ibuf[s] >> 4;
                acc |= v ^ (v >> 31);
                const float f = (float)v * (1.0f / 16777216.0f);
                out[s] += f > 1.0f ? 1.0f : (f < -1.0f ? -1.0f : f);
            }
            lev[i] = (uint32_t)acc;
        }
        // 6. DC blocker, filter, gain
        {
            float x1 = dc_x1, y1 = dc_y1;
            for (int s = 0; s < 16; s++) {
                const float x = out[s];
                y1 = x - x1 + kDxDcR * y1;
                x1 = x;
                out[s] = y1;
            }
            dc_x1 = x1; dc_y1 = y1;
        }
        // The filter: settled in (fw 1) as before; settled out (fw 0) bypassed;
        // between, dry + w (filtered - dry), w moving by 1/kDxFilterXf a
        // sample. A switch in starts the filter from rest, under w = 0.
        if (b.filter_on || fw > 0.0f) {
            if (fw == 0.0f) { svf.ic1 = svf.ic2 = 0.0f; }
            svf.set(b.cutoff_hz, b.q);
            if (b.filter_on && fw == 1.0f) svf.process(out, 16);
            else filter_fade(b.filter_on, out);
        }
        for (int s = 0; s < 16; s++) out[s] *= kDxGain;
    }

    // One block of a taken voice's fade-out (ibuf holds its block): the gain
    // falls linearly, 1 - n/96 at its n-th sample, to 0 at the last; then the
    // voice is hushed until its new note starts. Cold: out of line, for size.
    __attribute__((noinline, optimize("Os"))) void fade_out(int i, float *out) {
        const float dg = -1.0f / (float)(16 * kDxStealBlocks);
        float g = (float)fade[i] * (1.0f / (float)kDxStealBlocks);
        for (int s = 0; s < 16; s++) {
            const float f = (float)(ibuf[s] >> 4) * (1.0f / 16777216.0f);
            g += dg;
            out[s] += g * (f > 1.0f ? 1.0f : (f < -1.0f ? -1.0f : f));
        }
        dxlevel()[i] = kDxAudible;  // (only read for keys: this voice is taken)
        if (--fade[i] == 0) hushed[i] = true;
    }

    // One block of the filter's crossfade (15 blocks after a switch): compiled
    // for size, out of line (cold: SRAM1 is the scarce memory).
    __attribute__((noinline, optimize("Os"))) void filter_fade(bool on, float *out) {
        float y[16];
        for (int s = 0; s < 16; s++) y[s] = out[s];
        svf.process(y, 16);
        float w1 = on ? fw + kDxFilterStep : fw - kDxFilterStep;
        w1 = w1 > 1.0f ? 1.0f : (w1 < 0.0f ? 0.0f : w1);
        const float dw = (w1 - fw) * (1.0f / 16.0f);
        float w = fw;
        for (int s = 0; s < 16; s++) { w += dw; out[s] += w * (y[s] - out[s]); }
        fw = w1;
    }
};

}  // namespace freak

#endif
