// dexed_render.h: host helpers shared by tests/test_dexed.cpp and
// tests/make_dexed_banks.cpp: DX7 bulk-file checks and a bare-voice render
// (one msfa note, Dexed's output scaling, no gain, no filter).
#ifndef DEXED_RENDER_H
#define DEXED_RENDER_H

#include <cmath>
#include <cstring>
#include <new>

#include "../lib/msfa_mki.h"
#include "../lib/dexed_presets.h"

// A DX7 32-voice bulk dump: F0 43 0n 09 20 00, 4096 data bytes, checksum, F7.
// The checksum makes the 7-bit sum of the data bytes and itself 0.
inline int dx7_checksum(const uint8_t *data4096) {
    unsigned s = 0;
    for (int i = 0; i < 4096; i++) s += data4096[i];
    return (int)((128 - s % 128) % 128);
}
inline bool dx7_bulk_header_ok(const uint8_t *f, long size) {
    return size == 4104 && f[0] == 0xF0 && f[1] == 0x43 && (f[2] & 0xF0) == 0x00 && f[3] == 0x09 && f[4] == 0x20 &&
           f[5] == 0x00 && f[4103] == 0xF7;
}

// Peak of one note (key before the voice's transpose, velocity vel): held
// hold_s seconds, then released for 0.5 s; engine 0 = Modern (msfa's
// FmCore), 1 = Mark I. Returns -1 if the output is not finite.
inline float dx_bare_peak(const uint8_t packed[128], int key, int vel, float hold_s, int engine = 0) {
    static msfa::FmCore core;
    static uint32_t mki_mem[(sizeof(msfa::EngineMkI) + 3) / 4];
    static msfa::EngineMkI *mki = new (mki_mem) msfa::EngineMkI();
    static msfa::TuningState ts;
    msfa::Controllers ctrls;  // set up as lib/dexed_voices.h does
    ctrls.pitch_cc = 0x2000;
    ctrls.pitch_range_up = ctrls.pitch_range_dn = 2;
    ctrls.pitch_step = 0;
    ctrls.masterTune = 0;
    ctrls.modwheel_cc = ctrls.foot_cc = ctrls.breath_cc = ctrls.aftertouch_cc = 0;
    ctrls.portamento_enable_cc = false;
    ctrls.portamento_cc = 0;
    ctrls.portamento_gliss_cc = false;
    ctrls.mpeEnabled = false;
    ctrls.core = engine ? (msfa::FmCore *)mki : &core;
    ctrls.refresh();
    uint8_t v[156];
    freak::dx7_unpack(packed, v);
    static uint32_t mem[(sizeof(msfa::Dx7Note) + 3) / 4];
    std::memset(mem, 0, sizeof mem);
    msfa::Dx7Note &n = *new (mem) msfa::Dx7Note(&ts, nullptr);
    msfa::Lfo lfo;
    lfo.reset(v + 137);
    lfo.keydown();
    int k = key + v[144] - 24;
    k = k < 0 ? 0 : (k > 127 ? 127 : k);
    n.init(v, k, vel, 1, &ctrls);
    const int hold = (int)(hold_s * 48000.0f) / msfa::N, total = hold + 24000 / msfa::N;
    float peak = 0.0f;
    int32_t buf[msfa::N];
    for (int b = 0; b < total; b++) {
        if (b == hold) n.keyup();
        std::memset(buf, 0, sizeof buf);
        n.compute(buf, lfo.getsample(), lfo.getdelay(), &ctrls);
        for (int j = 0; j < msfa::N; j++) {
            const float x = std::fabs((float)(buf[j] >> 4) * (1.0f / 16777216.0f));
            if (!std::isfinite(x)) return -1.0f;
            if (x > peak) peak = x;
        }
    }
    return peak;
}

#endif
