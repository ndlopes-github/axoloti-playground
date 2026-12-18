// Host tests for the dexed patch: the DX7 engine as vendored
// (third_party/msfa, lib/msfa.h), the voice data (lib/dexed_presets.h), the
// controller (lib/dexed_ctl.h) and the voices (lib/dexed_voices.h). make test
//
// Exact checks of every change made to the engine (third_party/msfa/README.md):
//  - Sin::lookup with a 32-bit product = the upstream 64-bit expression, at
//    all 2^24 phases (only phase bits 0..23 are read: exhaustive);
//  - mul_q24's bit formula (what the board's SMULL path computes) = the
//    64-bit expression, on edge and random operands;
//  - osc_freq's tables = the inline double expressions, every note, detune
//    and fine value.
// Then: the carrier table against msfa, unpacking ranges, dx_edit (neutral
// edits leave every preset untouched; each control moves only its fields),
// voice allocation with sustain and HOLD, note-on pacing, and every preset
// audible (a C major triad, velocity 100, peak above -20 dBFS).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <functional>
#include <vector>

#include "click_metric.h"
#include "../lib/dexed_voices.h"
#include "dexed_render.h"

using namespace freak;

static int failures = 0;
#define CHECK(cond, ...)                                    \
    do {                                                    \
        if (!(cond)) {                                      \
            failures++;                                     \
            std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            std::printf(__VA_ARGS__);                       \
            std::printf("\n");                              \
        }                                                   \
    } while (0)

static void test_sin_exact() {
    long maxdy = 0;
    for (int i = 0; i < SIN_N_SAMPLES; i++) {
        long d = std::labs((long)msfa::sintab[i << 1]);
        if (d > maxdy) maxdy = d;
    }
    CHECK(maxdy * ((1 << 14) - 1) < (1L << 31), "|dy| %ld: the 32-bit product can overflow", maxdy);
    long diff = 0;
    for (long ph = 0; ph < (1L << 24); ph++) {
        const int32_t phase = (int32_t)ph;
        const int SHIFT = 24 - SIN_LG_N_SAMPLES;
        const int lowbits = phase & ((1 << SHIFT) - 1);
        const int pi = (phase >> (SHIFT - 1)) & ((SIN_N_SAMPLES - 1) << 1);
        const int32_t ref = msfa::sintab[pi + 1] + (int32_t)(((int64_t)msfa::sintab[pi] * (int64_t)lowbits) >> SHIFT);
        if (ref != msfa::Sin::lookup(phase)) diff++;
    }
    CHECK(diff == 0, "Sin::lookup differs from the 64-bit expression at %ld phases", diff);
    std::printf("sine: max |dy| %ld (x 16383 < 2^31), lookup identical at all 2^24 phases\n", maxdy);
}

// The board's mul_q24: SMULL gives the exact 64-bit product as hi:lo, and
// the result is (hi << 8) | (lo >> 24). Here the same bits from a host
// 64-bit product, against the upstream expression.
static int32_t mul_q24_bits(int32_t y, int32_t g) {
    const int64_t p = (int64_t)y * (int64_t)g;
    const uint32_t lo = (uint32_t)(uint64_t)p, hi = (uint32_t)((uint64_t)p >> 32);
    return (int32_t)((hi << 8) | (lo >> 24));
}
static void test_mul_exact() {
    const int32_t edge[] = {0, 1, -1, 2, -2, 255, 256, (1 << 24) - 1, 1 << 24, -(1 << 24), (1 << 27), -(1 << 27),
                            INT32_MAX, INT32_MIN, INT32_MAX - 1, INT32_MIN + 1, 0x00FFFFFF, (int32_t)0xFF000000};
    long n = 0, bad = 0;
    for (int32_t a : edge)
        for (int32_t b : edge) {
            n++;
            if (mul_q24_bits(a, b) != (int32_t)(((int64_t)a * (int64_t)b) >> 24)) bad++;
        }
    uint32_t r = 12345;
    for (int i = 0; i < 2000000; i++) {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        const int32_t a = (int32_t)r;
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        const int32_t b = (int32_t)(r >> (r & 7));
        n++;
        if (mul_q24_bits(a, b) != (int32_t)(((int64_t)a * (int64_t)b) >> 24)) bad++;
    }
    CHECK(bad == 0, "mul_q24's bit formula differs in %ld of %ld cases", bad, n);
    CHECK(msfa::mul_q24(-(1 << 24), 1 << 24) == -(1 << 24), "host mul_q24");
}

static void test_osc_tables() {
    msfa::TuningState ts;
    long bad = 0;
    for (int mn = 0; mn < 128; mn++) {
        const int32_t lf = ts.midinote_to_logfreq(mn);
        const double r = 0.0209 * exp(-0.396 * (((float)lf) / (1 << 24))) / 7;
        for (int det = 0; det <= 14; det++) {
            int32_t a = lf, b = lf;
            a += r * a * (det - 7);
            b += msfa::detune_step_tab[mn] * (det - 7);
            if (a != b) bad++;
        }
    }
    for (int fine = 1; fine < 100; fine++)
        if (msfa::fine_tab[fine] != (int32_t)floor(24204406.323123 * log(1 + 0.01 * fine) + 0.5)) bad++;
    CHECK(bad == 0, "osc_freq tables differ from the inline expressions in %ld cases", bad);
}

// Mark I's tables (third_party/dexed_mki: filled without libm's sin, log2f
// and roundf) against the upstream expressions, every entry.
static void test_mki_tables() {
    static uint32_t mem[(sizeof(msfa::EngineMkI) + 3) / 4];
    new (mem) msfa::EngineMkI();
    int bad_log = 0, bad_exp = 0;
    for (int i = 0; i < 1024; i++) {
        const float x1 = std::sin(((0.5 + i) / 1024.0f) * M_PI / 2.0);
        const uint16_t ref = (uint16_t)std::round(-1024 * std::log2(x1));
        if (msfa::sinLogTable[i] != ref) bad_log++;
        const float x2 = (std::pow(2, float(i) / 1024.0f) - 1) * 4096;
        if (msfa::sinExpTable[i] != (uint16_t)std::round(x2)) bad_exp++;
    }
    CHECK(bad_log == 0 && bad_exp == 0, "Mark I tables differ from upstream: %d log, %d exp entries", bad_log, bad_exp);
    // mkiSinFast against upstream's mkiSin: phase matters only through bits
    // 12..23 (4096 values; the others are varied too), env through its 16 bits.
    long diff = 0;
    uint32_t r = 0x9E3779B9u;
    for (int hi = 0; hi < 4096; hi++)
        for (int env = 0; env < 65536; env++) {
            r ^= r << 13; r ^= r >> 17; r ^= r << 5;
            const int32_t phase = (int32_t)(((uint32_t)hi << 12) | (r & 0xFFF) | (r & 0xFF000000u));
            if (msfa::mkiSinFast(phase, (uint16_t)env) != msfa::mkiSin(phase, (uint16_t)env)) diff++;
        }
    CHECK(diff == 0, "mkiSinFast differs from mkiSin in %ld of 4096 x 65536 cases", diff);
    std::printf("Mark I tables: all 2 x 1024 entries equal upstream; mkiSinFast = mkiSin for all 4096 x 65536 inputs\n");
}

static void test_carriers() {
    for (int a = 0; a < 32; a++) {
        int m = 0;
        for (int op = 0; op < 6; op++)
            if (msfa::FmCore::isCarrier(a, op)) m |= 1 << op;
        CHECK(m == kDxCarriers[a], "algorithm %d: carriers 0x%02X, table 0x%02X", a + 1, m, kDxCarriers[a]);
    }
}

static void test_unpack_and_edit() {
    for (int v = 0; v <= 99; v++) CHECK(dx_to99(dx_from99(v)) == v, "0..99 round trip fails at %d", v);
    for (int v = 0; v <= 127; v++) CHECK(dx_to99(v) >= 0 && dx_to99(v) <= 99, "dx_to99(%d)", v);
    CHECK(dx_rel(64, 24) == 0 && dx_rel(127, 24) == 24 && dx_rel(0, 24) == -24, "dx_rel ends");
    CHECK(dx_scale(5, 64) == 5 && dx_scale(-5, 64) == -5 && dx_scale(5, 0) == 0 && dx_scale(5, 127) == 10, "dx_scale");
    for (int p = 0; p < kNumDexedPresets; p++) {
        uint8_t u[156], out[156];
        dx7_unpack(kDexedVoices[p], u);
        for (int op = 0; op < 6; op++) CHECK(u[op * 21 + 14] == 0, "favourite %d op %d has AMS > 0", p + 1, 6 - op);
        char name[11];
        for (int i = 0; i < 10; i++) name[i] = (char)u[145 + i];
        name[10] = 0;
        CHECK(std::strncmp(name, kDxPresetNames[p], std::strlen(kDxPresetNames[p])) == 0, "preset %d is '%s', not '%s'",
              p + 1, name, kDxPresetNames[p]);
        for (int op = 0; op < 6; op++) {
            const uint8_t *o = u + op * 21;
            for (int i = 0; i < 11; i++) CHECK(o[i] <= 99, "preset %d op %d byte %d = %d", p + 1, 6 - op, i, o[i]);
            CHECK(o[11] <= 3 && o[12] <= 3 && o[13] <= 7 && o[14] <= 3 && o[15] <= 7 && o[16] <= 99 && o[17] <= 1 &&
                      o[18] <= 31 && o[19] <= 99 && o[20] <= 14,
                  "preset %d op %d out of range", p + 1, 6 - op);
        }
        CHECK(u[134] <= 31 && u[135] <= 7 && u[142] <= 5 && u[143] <= 7 && u[144] <= 48 && u[155] == 0x3F,
              "preset %d voice bytes out of range", p + 1);
        DxEdits e;
        dx_neutral(u, e);
        dx_edit(u, e, out);
        CHECK(std::memcmp(u, out, 156) == 0, "preset %d: the neutral edits change the voice", p + 1);
        // BRIGHTNESS moves only the modulators' output levels
        DxEdits b = e;
        b.knob[DXK_BRIGHT] = 127;
        dx_edit(u, b, out);
        const uint8_t car = kDxCarriers[u[134]];
        for (int i = 0; i < 156; i++) {
            const int op = i < 126 ? i / 21 : -1, f = i < 126 ? i % 21 : -1;
            if (op >= 0 && f == 16 && !((car >> op) & 1))
                CHECK(out[i] == (u[i] + 24 > 99 ? 99 : u[i] + 24), "preset %d: brightness, op %d level", p + 1, 6 - op);
            else
                CHECK(out[i] == u[i], "preset %d: brightness changed byte %d", p + 1, i);
        }
        // carrier ATTACK (fader 1 up) slows only the carriers' rate 1
        DxEdits a = e;
        a.fader[DXF_CA] = 127;
        dx_edit(u, a, out);
        for (int i = 0; i < 156; i++) {
            const int op = i < 126 ? i / 21 : -1, f = i < 126 ? i % 21 : -1;
            if (op >= 0 && f == 0 && ((car >> op) & 1))
                CHECK(out[i] == (u[i] < 40 ? 0 : u[i] - 40), "preset %d: carrier attack, op %d", p + 1, 6 - op);
            else
                CHECK(out[i] == u[i], "preset %d: carrier attack changed byte %d", p + 1, i);
        }
    }
}

// Controller: keys, voices, sustain, HOLD, presets.
static int gated(const DexedCtl &c) {
    int n = 0;
    for (int i = 0; i < kDxVoices; i++) n += c.vgate[i];
    return n;
}
static void test_ctl() {
    DexedCtl c;
    c.init();
    c.tick();
    CHECK(dxbus().version == 1 && std::memcmp(dxbus().voice, c.preset_voice, 156) == 0, "power-on voice = preset 1");
    for (int n = 0; n < 10; n++) c.midi(0x90, (uint8_t)(48 + n), 100);
    CHECK(gated(c) == kDxVoices, "ten keys: %d voices gated, not %d", gated(c), kDxVoices);
    int has48 = 0, has57 = 0;
    for (int i = 0; i < kDxVoices; i++) { has48 += c.vgate[i] && c.vnote[i] == 48; has57 += c.vgate[i] && c.vnote[i] == 57; }
    CHECK(!has48 && has57, "stealing did not take the oldest voice");
    for (int n = 0; n < 10; n++) c.midi(0x80, (uint8_t)(48 + n), 0);
    CHECK(gated(c) == 0, "all keys up: %d voices still gated", gated(c));
    // sustain pedal
    c.midi(0x90, 60, 90);
    c.midi(0xB0, 64, 127);
    c.midi(0x80, 60, 0);
    CHECK(gated(c) == 1, "the pedal did not hold the key");
    c.midi(0xB0, 64, 0);
    CHECK(gated(c) == 0, "pedal up did not release");
    // re-striking a key reuses its voice
    c.midi(0x90, 62, 90);
    int v62 = -1;
    for (int i = 0; i < kDxVoices; i++) if (c.vgate[i] && c.vnote[i] == 62) v62 = i;
    const uint32_t t0 = c.vtrig[v62];
    c.midi(0x90, 62, 70);
    CHECK(c.vtrig[v62] == t0 + 1 && gated(c) == 1, "a re-struck key took another voice");
    c.midi(0x80, 62, 0);
    // HOLD (Play)
    c.midi(0x90, 64, 90);
    c.midi(0xBF, 115, 127);
    c.midi(0x80, 64, 0);
    CHECK(gated(c) == 1 && c.hold, "HOLD did not keep the key");
    c.midi(0xBF, 115, 127);
    CHECK(gated(c) == 0 && !c.hold, "HOLD off did not release");
    // velocity off: every key at 100
    c.midi(0xB0, 17, 127);
    c.midi(0x90, 65, 20);
    int v65 = -1;
    for (int i = 0; i < kDxVoices; i++) if (c.vgate[i] && c.vnote[i] == 65) v65 = i;
    CHECK(!c.velocity && c.vvel[v65] == 100, "velocity off: %d", c.vvel[v65]);
    c.midi(0x80, 65, 0);
    c.midi(0xB0, 17, 0);  // each press acts: velocity back on
    CHECK(c.velocity, "the second press of button 7 (value 0) did not act");
    // presets: top pads 3 and 7 (Drum mode), button 9; the PATCH pad mode's
    // bottom row (ch 14) loads patches 9-16 (patch_switch), not voices
    c.midi(0x99, 42, 100);
    CHECK(c.preset == 2, "top pad 3 -> preset 3 (%d)", c.preset);
    c.midi(0x9D, patch_pad_note(6), 100);
    CHECK(c.preset == 2, "PATCH bottom pad 7 (ch 14) changed the voice (%d)", c.preset);
    c.midi(0x99, 50, 100);
    CHECK(c.preset == 6, "top pad 7 -> preset 7 (%d)", c.preset);
    c.midi(0xB0, 19, 127);
    CHECK(c.preset == 7, "button 9 -> next preset (%d)", c.preset);
    c.tick();
    uint8_t u[156];
    dx7_unpack(kDexedVoices[7], u);
    CHECK(std::memcmp(dxbus().voice, u, 156) == 0, "preset 8 on the bus is not the unpacked voice");
    const uint32_t ver = dxbus().version;
    // algorithm (track >), fader 5 (brightness), and the bus version
    c.midi(0xBF, 103, 127);
    c.tick();
    CHECK(dxbus().voice[134] == (u[134] + 1) % 32 && dxbus().version == ver + 1, "track > = next algorithm");
    c.midi(0xB0, 75, 64);   // fader 5 after a preset change: picks up at the preset's 64,
    c.midi(0xB0, 75, 100);  // then follows
    c.tick();
    CHECK(c.ed.knob[DXK_BRIGHT] == 100 && dxbus().version == ver + 2, "fader 5 = brightness");
    // FX page on pot modes 2 and 3; a preset change keeps it
    c.midi(0xB0, 55, 127);  // pot mode 3 knob 5 (reverb): not picked yet
    c.midi(0xB0, 55, 127);
    c.midi(0xB0, 45, 0);    // pot mode 2, the same knob
    const uint8_t rev = c.fx[K_RAMOUNT];
    c.midi(0x99, 40, 100);
    CHECK(c.fx[K_RAMOUNT] == rev && c.preset == 0, "a preset change moved the FX page");
    // filter bypass at the preset's controls
    c.tick();
    CHECK(!dxbus().filter_on, "the preset's cutoff and resonance do not bypass the filter");
    c.midi(0xB0, 73, 127); c.midi(0xB0, 73, 60);  // fader 3: pick up at 127, then down
    c.tick();
    CHECK(dxbus().filter_on && dxbus().cutoff_hz < 2000.0f, "fader 3 down: filter on, cutoff %.0f", dxbus().cutoff_hz);
}

// The panel (2026-12-18): every value has exactly one control; each CC lands
// on the value the sheet says (an explicit table here, not kDxPanel*); the
// pickup follows the value, not the control.
static void test_panel() {
    static DexedCtl c;
    int seen[NUM_DV] = {0};
    for (int g = 0; g < NUM_DXPAGES; g++)
        for (int k = 0; k < 8; k++) seen[kDxPanelKnob[g][k]]++;
    for (int f = 0; f < 9; f++) seen[kDxPanelFader[f]]++;
    int bad = 0;
    for (int id = 0; id < NUM_DV; id++) bad += seen[id] != 1;
    CHECK(bad == 0, "panel: %d value(s) without exactly one control", bad);
    // fader button 1 (CC 11, under LFO RATE) steps the LFO wave, button 3
    // (CC 13, under CUTOFF) the engine; each leaves the other alone
    c.init();
    {
        const uint8_t w0 = c.ed.lfo_wave, e0 = c.engine;
        c.midi(0xB0, 11, 127); c.tick();
        CHECK(c.ed.lfo_wave == (w0 + 1) % 6 && c.engine == e0, "button 1: LFO wave %d -> %d, engine %d -> %d",
              w0, c.ed.lfo_wave, e0, c.engine);
        c.midi(0xB0, 13, 0); c.tick();  // the factory toggle's second press sends 0: it acts too
        CHECK(c.engine == (e0 + 1) % NUM_DX_ENGINES && c.ed.lfo_wave == (w0 + 1) % 6,
              "button 3: engine %d -> %d, LFO wave %d", e0, c.engine, c.ed.lfo_wave);
    }
    // where each CC must land
    struct Where { uint8_t cc; uint8_t *v; const char *name; };
    c.init();
    const Where w[] = {
        {71, &c.ed.knob[DXK_LFORATE], "fader 1 LFO RATE"}, {72, &c.ed.knob[DXK_LFODEPTH], "fader 2 LFO DEPTH"},
        {73, &c.ed.knob[DXK_CUTOFF], "fader 3 CUTOFF"}, {74, &c.ed.knob[DXK_RESO], "fader 4 RESONANCE"},
        {75, &c.ed.knob[DXK_BRIGHT], "fader 5 BRIGHTNESS"}, {76, &c.ed.knob[DXK_FEEDBACK], "fader 6 FEEDBACK"},
        {77, &c.ed.knob[DXK_DETUNE], "fader 7 DETUNE"}, {78, &c.ed.knob[DXK_VELOCITY], "fader 8 VELOCITY"},
        {79, &c.master, "fader 9 volume"},
        {21, &c.ed.fader[DXF_CA], "knob 1 carriers' A"}, {22, &c.ed.fader[DXF_CD], "knob 2 carriers' D"},
        {23, &c.ed.fader[DXF_CS], "knob 3 carriers' S"}, {24, &c.ed.fader[DXF_CR], "knob 4 carriers' R"},
        {25, &c.ed.fader[DXF_MA], "knob 5 modulators' A"}, {26, &c.ed.fader[DXF_MD], "knob 6 modulators' D"},
        {27, &c.ed.fader[DXF_MS], "knob 7 modulators' S"}, {28, &c.ed.fader[DXF_MR], "knob 8 modulators' R"},
        {41, &c.fx[K_GLIDE], "FX knob 1 GLIDE"}, {42, &c.fx[K_DTIME], "FX knob 2 DELAY TIME"},
        {43, &c.fx[K_DFB], "FX knob 3 FB"}, {44, &c.fx[K_DMIX], "FX knob 4 MIX"},
        {55, &c.fx[K_RAMOUNT], "FX knob 5 REVERB"}, {56, &c.fx[K_RTIME], "FX knob 6 REVERB TIME"},
        {57, &c.fx[K_RDIFF], "FX knob 7 DIFFUSION"}, {58, &c.fx[K_RLP], "FX knob 8 LOWPASS"},
    };
    const int nw = (int)(sizeof w / sizeof w[0]);
    uint8_t *all[NUM_DV];
    for (int id = 0; id < NUM_DV; id++) all[id] = &c.val(id);
    for (int i = 0; i < nw; i++) {
        c.init();
        const bool jumps = w[i].cc < 41 || w[i].cc > 58;  // power-on: SOUND knobs and faders jump, FX picks up
        uint8_t before[NUM_DV];
        for (int id = 0; id < NUM_DV; id++) before[id] = *all[id];
        const uint8_t to = (uint8_t)(*w[i].v == 30 ? 31 : 30);
        if (!jumps) c.midi(0xB0, w[i].cc, *w[i].v);  // FX: meet the value first
        c.midi(0xB0, w[i].cc, to);
        int others = 0;
        for (int id = 0; id < NUM_DV; id++) others += all[id] != w[i].v && *all[id] != before[id];
        CHECK(*w[i].v == to && others == 0, "CC %d is not %s (value %d, %d other value(s) moved)", w[i].cc, w[i].name, *w[i].v, others);
    }
    // the delay time and the voice follow their controls
    c.init();
    c.midi(0xB0, 42, c.fx[K_DTIME]); c.midi(0xB0, 42, 127);
    CHECK(std::fabs(c.delay_s - DexedCtl::delay_time(127)) < 1e-6f, "FX knob 2 did not set the delay time");
    c.init();
    c.tick();
    const uint32_t v0 = dxbus().version;
    c.midi(0xB0, 21, 120);
    c.tick();
    CHECK(c.ed.fader[DXF_CA] == 120 && dxbus().version == v0 + 1, "SOUND knob 1 did not re-edit the voice");
    c.midi(0xB0, 77, 100);
    c.tick();
    CHECK(dxbus().version == v0 + 2, "fader 7 did not re-edit the voice");
    c.midi(0xB0, 79, 30);
    c.tick();
    CHECK(dxbus().version == v0 + 2, "the volume re-edited the voice");

    // pickup after a preset follows the value: BRIGHTNESS (fader 5) left at
    // 10, a new voice puts it back at 64; the fader then moves it from 64,
    // scaled, and meets it at the top (no jump to 11)
    c.init();
    c.midi(0xB0, 75, 10);
    CHECK(c.ed.knob[DXK_BRIGHT] == 10, "fader 5 did not jump at power-on");
    c.apply_preset(3);
    CHECK(c.ed.knob[DXK_BRIGHT] == 64 && !c.picked[DV_SOUND + DXK_BRIGHT], "a voice: BRIGHT %d", c.ed.knob[DXK_BRIGHT]);
    c.midi(0xB0, 75, 11);
    CHECK(c.ed.knob[DXK_BRIGHT] >= 64 && c.ed.knob[DXK_BRIGHT] <= 65, "fader 5 after a voice jumped to %d", c.ed.knob[DXK_BRIGHT]);
    c.midi(0xB0, 75, 70);
    const int mid = c.ed.knob[DXK_BRIGHT];
    c.midi(0xB0, 75, 127);
    CHECK(mid > 70 && mid < 127 && c.ed.knob[DXK_BRIGHT] == 127 && c.picked[DV_SOUND + DXK_BRIGHT],
          "fader 5's pickup: %d at 70, %d at the top", mid, c.ed.knob[DXK_BRIGHT]);
    // the same for a knob: the carriers' RELEASE (SOUND knob 4) left at 0, a
    // voice puts it back at 64; the FX page's knob 4 (MIX) keeps its own pickup
    c.init();
    c.midi(0xB0, 24, 0);
    c.apply_preset(5);
    CHECK(c.ed.fader[DXF_CR] == 64 && !c.picked[DV_ENV + DXF_CR], "a voice: carriers' R %d", c.ed.fader[DXF_CR]);
    c.midi(0xB0, 24, 2);
    CHECK(c.ed.fader[DXF_CR] > 60 && c.ed.fader[DXF_CR] < 70, "knob 4 after a voice jumped to %d", c.ed.fader[DXF_CR]);
    const uint8_t mix = c.fx[K_DMIX];
    c.midi(0xB0, 44, 2);  // FX page: knob 4 is MIX, not caught up (power-on)
    CHECK(c.fx[K_DMIX] == mix && c.ed.fader[DXF_CR] > 60, "FX knob 4 at 2: MIX %d (was %d), carriers' R %d", c.fx[K_DMIX], mix, c.ed.fader[DXF_CR]);
    // the dice: FEEDBACK, BRIGHT, DETUNE move on faders 5-7: re-anchored there
    c.init();
    c.midi(0xB0, 76, 0); c.midi(0xB0, 75, 0); c.midi(0xB0, 77, 0);
    c.ticks = 12345;
    c.dice();
    const uint8_t fb = c.ed.knob[DXK_FEEDBACK], br = c.ed.knob[DXK_BRIGHT], dt = c.ed.knob[DXK_DETUNE];
    c.midi(0xB0, 76, 1); c.midi(0xB0, 75, 1); c.midi(0xB0, 77, 1);
    CHECK(br >= 40 && dt >= 32 && c.ed.knob[DXK_FEEDBACK] >= fb - 1 && c.ed.knob[DXK_BRIGHT] >= br - 1 &&
          c.ed.knob[DXK_DETUNE] >= dt - 1, "the dice's values jumped to their faders: %d %d %d (diced %d %d %d)",
          c.ed.knob[DXK_FEEDBACK], c.ed.knob[DXK_BRIGHT], c.ed.knob[DXK_DETUNE], fb, br, dt);
}

// Voices: note-on pacing, release, every preset audible.
static float render_peak(DexedVoices &dv, DexedCtl &c, int blocks) {
    float out[16], peak = 0.0f;
    for (int b = 0; b < blocks; b++) {
        c.tick();
        dv.block(dxbus(), out);
        for (int s = 0; s < 16; s++) {
            CHECK(std::isfinite(out[s]), "non-finite output");
            if (std::fabs(out[s]) > peak) peak = std::fabs(out[s]);
        }
    }
    return peak;
}
static int started_count(const DexedVoices &dv) {
    int n = 0;
    for (int i = 0; i < kDxVoices; i++) n += dv.trig_seen[i] == dxbus().vtrig[i] && dxbus().vtrig[i] != 0;
    return n;
}
static void test_voices() {
    static DexedVoices dv;
    DexedCtl c;
    dv.init();
    c.init();
    c.tick();
    // as many keys as voices in one block: two start per block
    for (int n = 0; n < kDxVoices; n++) c.midi(0x90, (uint8_t)(48 + 2 * n), 100);
    float out[16];
    c.tick(); dv.block(dxbus(), out);
    CHECK(started_count(dv) == 2, "block 1: %d note-ons, not 2", started_count(dv));
    for (int b = 1; b < (kDxVoices + 1) / 2; b++) { c.tick(); dv.block(dxbus(), out); }
    CHECK(started_count(dv) == kDxVoices && dv.deferred > 0, "after %d blocks: %d note-ons, not %d", (kDxVoices + 1) / 2,
          started_count(dv), kDxVoices);
    for (int n = 0; n < kDxVoices; n++) c.midi(0x80, (uint8_t)(48 + 2 * n), 0);
    render_peak(dv, c, 3000 * 4);  // 4 s: every release ends
    int playing = 0;
    for (int i = 0; i < kDxVoices; i++) playing += dv.note[i]->isPlaying();
    CHECK(playing == 0, "%d voices still playing 4 s after release", playing);
    std::printf("presets, C major triad (C4 E4 G4), velocity 100, kDxGain %.2f:\n", kDxGain);
    for (int p = 0; p < kNumDexedPresets; p++) {
        c.apply_preset(p);
        c.midi(0x90, 60, 100); c.midi(0x90, 64, 100); c.midi(0x90, 67, 100);
        const float peak = render_peak(dv, c, 3000);
        c.midi(0x80, 60, 0); c.midi(0x80, 64, 0); c.midi(0x80, 67, 0);
        render_peak(dv, c, 3000 * 3);
        const float db = 20.0f * std::log10(peak + 1e-12f);
        std::printf("  preset %d %-10s peak %.3f (%.1f dBFS)\n", p + 1, kDxPresetNames[p], peak, db);
        CHECK(db > -20.0f, "preset %d is too quiet: %.1f dBFS", p + 1, db);
        CHECK(peak < 1.0f, "preset %d clips: peak %.3f", p + 1, peak);
    }
}

// The DC blocker: preset 8 (carriers fixed at 1 Hz) has up to 0.17 of full
// scale below 10 Hz in the bare voice (host render), 0.087 after kDxGain.
// Its slow part is at 1 Hz, where the 5 Hz one-pole high-pass passes
// |H| = 1 / sqrt(1 + 5^2) = 0.196: so about 0.017 should remain (measured
// by a two-pole low-pass at 10 Hz, after 0.5 s). Bound: that, x 1.5.
// Mark I onsets (third_party/dexed_mki change 5): upstream ramps the level in
// decibels over a block, which from silence put a click at the end of every
// note's first 16-sample block (the largest onset step up to 4x any later
// one). With the amplitude ramp for jumps, for every favourite and
// cartridge voice the largest step in the first 1 ms on Mark I is at most
// 1.3x the larger of Modern's onset step and Mark I's largest step after
// 50 ms (measured worst: 1.21). And mkiLog2's error bound (2e-5 octave).
static uint8_t g_carts[4][4096];  // the four cartridges, loaded by test_library
static std::vector<float> render_one(const uint8_t *packed, int engine, int key, int blocks) {
    static msfa::FmCore core;
    static uint32_t mm[(sizeof(msfa::EngineMkI) + 3) / 4];
    static msfa::EngineMkI *mki = new (mm) msfa::EngineMkI();
    static msfa::TuningState ts;
    msfa::Controllers c;
    c.pitch_cc = 0x2000; c.pitch_range_up = c.pitch_range_dn = 2; c.pitch_step = 0; c.masterTune = 0;
    c.modwheel_cc = c.foot_cc = c.breath_cc = c.aftertouch_cc = 0;
    c.portamento_enable_cc = false; c.portamento_cc = 0; c.portamento_gliss_cc = false; c.mpeEnabled = false;
    c.core = engine ? (msfa::FmCore *)mki : &core;
    c.refresh();
    uint8_t v[156];
    dx7_unpack(packed, v);
    static uint32_t mem[(sizeof(msfa::Dx7Note) + 3) / 4];
    std::memset(mem, 0, sizeof mem);
    msfa::Dx7Note &n = *new (mem) msfa::Dx7Note(&ts, nullptr);
    msfa::Lfo lfo;
    lfo.reset(v + 137);
    lfo.keydown();
    n.init(v, dx_clampi(key + v[144] - 24, 0, 127), 100, 1, &c);
    std::vector<float> out;
    int32_t buf[16];
    for (int b = 0; b < blocks; b++) {
        std::memset(buf, 0, sizeof buf);
        n.compute(buf, lfo.getsample(), lfo.getdelay(), &c);
        for (int j = 0; j < 16; j++) out.push_back((float)(buf[j] >> 4) * (1.0f / 16777216.0f));
    }
    return out;
}
static float max_step(const std::vector<float> &x, size_t a, size_t b) {
    float m = 0.0f;
    for (size_t i = a < 1 ? 1 : a; i < b && i < x.size(); i++) m = std::max(m, std::fabs(x[i] - x[i - 1]));
    return m;
}
static void test_mki_onsets() {
    float lerr = 0.0f;
    for (float x = 1.0f; x < 8192.0f; x *= 1.0007f) lerr = std::max(lerr, (float)std::fabs(msfa::mkiLog2(x) - std::log2((double)x)));
    CHECK(lerr < 2e-5f, "mkiLog2 error %.2g octave", lerr);
    int n = 0, bad = 0;
    float worst = 0.0f;
    auto check = [&](const uint8_t *p, int key) {
        const std::vector<float> mo = render_one(p, DX_ENGINE_MODERN, key, 300), mk = render_one(p, DX_ENGINE_MKI, key, 300);
        const float r = max_step(mk, 0, 48) / std::max(max_step(mo, 0, 48), max_step(mk, 2400, mk.size()));
        worst = std::max(worst, r);
        n++;
        if (r > 1.3f) bad++;
    };
    for (int p = 0; p < kNumDexedPresets; p++) check(kDexedVoices[p], 60);
    for (int c = 0; c < 4; c++)
        for (int v = 0; v < 32; v++) check(g_carts[c] + 128 * v, c == 3 ? 36 : 60);
    CHECK(bad == 0, "%d of %d voices click at the onset on Mark I (worst ratio %.2f)", bad, n, worst);
    std::printf("Mark I onsets: %d voices, worst onset step / max(Modern onset, later steps) %.2f; mkiLog2 error %.2g octave\n", n, worst, lerr);
}

// Engines: button 3 switches the engine for new notes; a sounding note keeps
// its own (no click); both engines play every favourite at the same level
// (within 0.5 dB: the host render measured 0.1 dB at most).
static void test_engines() {
    static DexedVoices dv;
    DexedCtl c;
    dv.init();
    c.init();
    c.tick();
    CHECK(c.engine == kDxDefaultEngine && dxbus().engine == kDxDefaultEngine, "power-on engine");
    float out[16];
    c.midi(0x90, 60, 100);
    c.tick(); dv.block(dxbus(), out);
    int v60 = -1;
    for (int i = 0; i < kDxVoices; i++) if (c.vgate[i] && c.vnote[i] == 60) v60 = i;
    CHECK(v60 >= 0 && dv.note_engine[v60] == kDxDefaultEngine, "the first note is not on the default engine");
    c.midi(0xB0, 13, 127);  // fader button 3
    c.tick();
    const uint8_t other = (uint8_t)((kDxDefaultEngine + 1) % NUM_DX_ENGINES);
    CHECK(c.engine == other && dxbus().engine == other, "button 3 did not switch the engine");
    c.midi(0x90, 64, 100);
    c.tick(); dv.block(dxbus(), out);
    int v64 = -1;
    for (int i = 0; i < kDxVoices; i++) if (c.vgate[i] && c.vnote[i] == 64) v64 = i;
    CHECK(v64 >= 0 && dv.note_engine[v64] == other, "a new note is not on the new engine");
    CHECK(dv.note_engine[v60] == kDxDefaultEngine, "the sounding note changed engine");
    for (int p = 0; p < kNumDexedPresets; p++) {
        const float a = dx_bare_peak(kDexedVoices[p], 60, 100, 1.0f, DX_ENGINE_MODERN);
        const float b = dx_bare_peak(kDexedVoices[p], 60, 100, 1.0f, DX_ENGINE_MKI);
        CHECK(std::fabs(20.0f * std::log10(b / a)) < 0.5f, "favourite %d: Mark I %.3f vs Modern %.3f", p + 1, b, a);
    }
    std::printf("engines: button 3 switches new notes, sounding notes keep theirs, favourites level-matched\n");
}

static void test_dc() {
    static DexedVoices dv;
    DexedCtl c;
    dv.init();
    c.init();
    c.apply_preset(7);
    c.midi(0x90, 60, 100);
    const double a = 1.0 - std::exp(-2.0 * 3.141592653589793 * 10.0 / 48000.0);
    double l1 = 0, l2 = 0, worst = 0, ss = 0;
    long n = 0;
    float out[16];
    for (int b = 0; b < 3 * 3000; b++) {
        c.tick();
        dv.block(dxbus(), out);
        for (int s = 0; s < 16; s++) {
            l1 += a * (out[s] - l1); l2 += a * (l1 - l2);
            ss += (double)out[s] * out[s]; n++;
            if (b > 1500 && std::fabs(l2) > worst) worst = std::fabs(l2);
        }
    }
    std::printf("DC blocker: preset 8, below 10 Hz after 0.5 s: %.4f (output rms %.4f)\n", worst, std::sqrt(ss / n));
    CHECK(worst < 0.087 * 0.196 * 1.5, "preset 8 still has %.4f below 10 Hz", worst);
}

// The four cartridges (objects/dexed_syx, tools/make_dexed_banks.sh): valid
// DX7 dumps, every voice in range and playable (the builder's criterion:
// bare peak 0.1 .. 1.0 at C4, basses C2, velocity 100); then the
// navigation over the favourites and the cartridges.
static void test_library() {
    static const char *const files[4] = {"objects/dexed_syx/1_epiano.syx", "objects/dexed_syx/2_rhodes.syx",
                                         "objects/dexed_syx/3_proph.syx", "objects/dexed_syx/4_bass.syx"};
    uint8_t f[4104];
    for (int c = 0; c < 4; c++) {
        FILE *fp = std::fopen(files[c], "rb");
        CHECK(fp, "%s missing (run from the repo root)", files[c]);
        if (!fp) return;
        const long got = (long)std::fread(f, 1, sizeof f, fp);
        std::fclose(fp);
        CHECK(dx7_bulk_header_ok(f, got), "%s: not a DX7 32-voice dump", files[c]);
        CHECK(dx7_checksum(f + 6) == f[4102], "%s: bad checksum", files[c]);
        std::memcpy(g_carts[c], f + 6, 4096);
        int quiet = 0;
        for (int v = 0; v < 32; v++) {
            for (int e = 0; e < NUM_DX_ENGINES; e++) {  // both engines
                const float pk = dx_bare_peak(g_carts[c] + 128 * v, c == 3 ? 36 : 60, 100, 1.0f, e);
                if (!(pk >= 0.1f && pk <= 1.0f)) quiet++;
            }
        }
        CHECK(quiet == 0, "%s: %d voices outside 0.1 .. 1.0", files[c], quiet);
        // No amplitude modulation: every AMS operator costs a double exp() per
        // block on the board (tests/make_dexed_banks.cpp); 12 such voices took
        // the patch to 100 % DSP.
        for (int v = 0; v < 32; v++)
            for (int op = 0; op < 6; op++)
                CHECK((g_carts[c][128 * v + 17 * op + 13] & 3) == 0, "%s voice %d op %d has AMS > 0", files[c], v + 1, 6 - op);
    }
    DxLibrary &l = dxlib();
    l.carts = &g_carts[0][0];
    l.count = 4;
    CHECK(dx_num_voices(l) == 136 && dx_num_groups(l) == 17, "136 voices in 17 groups");
    DexedCtl c;
    c.init();
    c.midi(0x99, 42, 100);  // top pad 3
    CHECK(c.preset == 2, "top pad 3 in the favourites: %d", c.preset);
    c.midi(0xBF, 105, 127);  // button right of the pads, lower: next group
    CHECK(c.preset == 10, "next group: %d", c.preset);
    c.midi(0xBF, 104, 127); c.midi(0xBF, 104, 127);  // previous group, twice: wraps
    CHECK(c.preset == 130, "previous group wraps to the last: %d", c.preset);
    c.midi(0x99, 45, 100);  // bottom pad 6: cartridge 2 (Rhodes)
    CHECK(c.preset == 40, "bottom pad 6 = cartridge 2: %d", c.preset);
    c.tick();
    uint8_t u[156];
    dx7_unpack(g_carts[1], u);
    CHECK(std::memcmp(dxbus().voice, u, 156) == 0, "the bus voice is not Rhodes 1");
    c.midi(0x99, 43, 100);  // top pad 4: this group
    CHECK(c.preset == 43, "top pad 4 in the group: %d", c.preset);
    c.apply_preset(135);
    c.midi(0xB0, 19, 127);  // Arm/Select at the last voice
    CHECK(c.preset == 0, "Arm/Select wraps to voice 1: %d", c.preset);
    l.count = 3;
    c.midi(0x99, 47, 100);  // bottom pad 8 with no fourth cartridge
    CHECK(c.preset == 0, "a missing cartridge moved the voice: %d", c.preset);
    Event e;
    bool nocart = false;
    while (c.pop_event(e)) nocart = nocart || (e.type == EV_DX_NOCART && e.a == 3);
    CHECK(nocart, "no log event for the missing cartridge");
    std::printf("library: 4 cartridges, 128 voices playable (bare peak 0.1 .. 1.0), navigation checked\n");
    l.count = 0;
}

// Clicks the tours found (2026-12-05), each scene scored on the old code and
// required under 4 now (tests/click_metric.h; the clicks found anywhere
// scored 20-1600):
//  - the output filter switched in under a held chord (RESONANCE off 0, or
//    CUTOFF off 127): it started from rest, a transient (favourite 8 1886 /
//    2195, E.PIANO 1 35.9 / 41.6); now crossfaded in over kDxFilterXf;
//  - a voice chosen while a note rings: the note was re-voiced at once
//    (PROPHET 5 with a long release: 69 to 592); now it keeps its voice;
//  - the algorithm (Track >) on held notes (favourite 8: 552) and a FEEDBACK
//    step on a held bass (SYN.BASS 1): both are now kept by the sounding
//    notes and apply from the next note.
static std::vector<float> dx_scene(int voice, const int *keys, int nk, int vel, long on_b, long off_b, long blocks,
                                   const std::function<void(DexedCtl &, long)> &act) {
    static DexedVoices dv;
    static DexedCtl c;
    dv.init();
    c.init();
    c.apply_preset(voice);
    c.tick();
    std::vector<float> y;
    for (long b = 0; b < blocks; b++) {
        if (b == on_b) for (int k = 0; k < nk; k++) c.midi(0x90, (uint8_t)keys[k], (uint8_t)vel);
        if (b == off_b) for (int k = 0; k < nk; k++) c.midi(0x80, (uint8_t)keys[k], 0);
        act(c, b);
        c.tick();
        float o[16];
        dv.block(dxbus(), o);
        y.insert(y.end(), o, o + 16);
    }
    return y;
}
static double dx_click(const std::vector<float> &y, long at) { return click_ratio(y.data(), y.size(), (at - 30) * 16, (at + 300) * 16); }

static void test_clicks() {
    DxLibrary &l = dxlib();
    l.carts = &g_carts[0][0];
    l.count = 4;
    const int cm9[5] = {36, 51, 55, 58, 62};
    // 1. the filter switched in, 0.4 s into the chord; and out again 0.5 s later
    double fin = 0.0, fout = 0.0, none = 0.0;
    const int fv[2] = {7, 0};
    for (int vi : fv)
        for (int cc = 73; cc <= 74; cc++) {  // faders 3, 4: CUTOFF, RESONANCE
            const long at = 1200;
            const uint8_t rest = cc == 73 ? 127 : 0, moved = cc == 73 ? 126 : 1;
            const std::vector<float> y = dx_scene(vi, cm9, 5, 92, 30, 1000000, at + 1800, [&](DexedCtl &c, long b) {
                if (b == at - 3) c.midi(0xB0, (uint8_t)cc, rest);  // the fader where it is: picked up
                if (b == at) c.midi(0xB0, (uint8_t)cc, moved);
                if (b == at + 1500) c.midi(0xB0, (uint8_t)cc, rest);
            });
            const std::vector<float> y0 = dx_scene(vi, cm9, 5, 92, 30, 1000000, at + 1800, [](DexedCtl &, long) {});
            fin = std::max(fin, dx_click(y, at));
            fout = std::max(fout, dx_click(y, at + 1500));
            none = std::max(none, dx_click(y0, at));
        }
    std::printf("clicks: output filter in %.1f, out %.1f (no move %.1f)\n", fin, fout, none);
    CHECK(fin < 4.0 && fout < 4.0, "the output filter clicks: in %.1f, out %.1f", fin, fout);

    // 2. PROPHET 5 (cartridge 3, pad 3), carriers' ATTACK 118 and RELEASE 104, an E flat
    // chord held 2.2 s; another voice chosen 0.3 to 1.5 s after the release
    double vch = 0.0;
    const int eb[4] = {51, 58, 63, 67};
    const long rel = 30 + 6600;
    for (double wait : {0.3, 1.0, 1.5})
        for (int pad : {47, 44}) {
            const long at = rel + (long)(wait * 3000);
            const std::vector<float> y = dx_scene(74, eb, 4, 96, 30, rel, at + 600, [&](DexedCtl &c, long b) {
                if (b == 1) { c.midi(0xB0, 21, 64); c.midi(0xB0, 21, 118); c.midi(0xB0, 24, 64); c.midi(0xB0, 24, 104); }
                if (b == at) { c.midi(0x99, (uint8_t)pad, 100); c.midi(0x99, (uint8_t)pad, 0); }
            });
            vch = std::max(vch, dx_click(y, at));
        }
    std::printf("clicks: a voice chosen while a note rings %.1f\n", vch);
    CHECK(vch < 4.0, "a voice chosen while a note rings clicks: %.1f", vch);

    // 3. Track > on a held chord (favourite 8), and FEEDBACK one step down on a held
    // E2 of SYN.BASS 1 (voice 130, transposed two octaves down: key E4)
    const int k3[3] = {48, 55, 63};
    const std::vector<float> ya = dx_scene(7, k3, 3, 100, 30, 1000000, 3000, [](DexedCtl &c, long b) {
        if (b == 1500) c.midi(0xBF, 103, 127);
    });
    const int e4[1] = {64};
    double fb = 0.0;
    for (int f = 2; f <= 6; f++) {  // FEEDBACK f -> f + 1 (fader 6: 16 f + 8 -> 16 f + 24) on the held note
        const std::vector<float> yf = dx_scene(130, e4, 1, 100, 30, 1000000, 3000, [&](DexedCtl &c, long b) {
            if (b == 1) { c.midi(0xB0, 76, c.ed.knob[DXK_FEEDBACK]); c.midi(0xB0, 76, (uint8_t)(16 * f + 8)); }
            if (b == 1500) c.midi(0xB0, 76, (uint8_t)(16 * f + 24));
        });
        fb = std::max(fb, dx_click(yf, 1500));
    }
    const double alg = dx_click(ya, 1500);
    std::printf("clicks: algorithm on held notes %.1f, a FEEDBACK step on a held bass %.1f\n", alg, fb);
    CHECK(alg < 4.0 && fb < 4.0, "an algorithm or feedback change on held notes clicks: %.1f, %.1f", alg, fb);

    // 4. eight notes on six voices: PROPHET 5 with ATTACK 118 and RELEASE 80, a
    // D flat chord (4 notes) held 2.2 s, an E flat chord (4 notes) struck in the
    // block the first is released: two voices of the first chord are taken
    // while loud. msfa restarts a taken voice's envelopes from 0, a cut (the
    // tour: 184.4); now such a voice fades out over 2 ms first.
    const int db4[4] = {49, 56, 60, 65}, eb4[4] = {51, 58, 63, 67};
    const long sw = 30 + 6600;
    const std::vector<float> ys = dx_scene(74, db4, 4, 96, 30, sw, sw + 1500, [&](DexedCtl &c, long b) {
        if (b == 1) { c.midi(0xB0, 21, 64); c.midi(0xB0, 21, 118); c.midi(0xB0, 24, 64); c.midi(0xB0, 24, 80); }
        if (b == sw) for (int k = 0; k < 4; k++) c.midi(0x90, (uint8_t)eb4[k], 96);
    });
    const double steal = dx_click(ys, sw);
    std::printf("clicks: 8 notes on 6 voices, two loud voices taken %.1f\n", steal);
    CHECK(steal < 4.0, "taking a sounding voice clicks: %.1f", steal);
    l.count = 0;
}

int main() {
    msfa::msfa_init(48000.0);
    test_sin_exact();
    test_mul_exact();
    test_osc_tables();
    test_carriers();
    test_mki_tables();
    test_unpack_and_edit();
    test_ctl();
    test_panel();
    test_voices();
    test_dc();
    test_library();
    test_engines();
    test_mki_onsets();
    test_clicks();
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("dexed: all tests passed\n");
    return 0;
}
