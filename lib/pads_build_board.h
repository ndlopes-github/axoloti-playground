// pads_build_board.h: board side of the pads patch's table builder: the
// thread that turns the controller's requests (PadBus::spec) into tables
// (lib/pads_build.h) and publishes them to the voices (lib/pads_voice.h).
// Included only by objects/pads_build.axo: it needs ChibiOS.
//
// Memory (SDRAM, taken by the object's init: sdram_malloc is a bump
// allocator and not thread-safe, so not by the thread): two buffers of the
// 7 tables (3.5 MB), the FFT's work array (512 KB) and the sine table
// (128 KB): kPadMemBytes, 4.3 MB of the 8 MB. With fx_delay_st (600 KB)
// and fx_reverb (64 KB) the patch takes 5 MB.
//
// The thread runs below every firmware thread (NORMALPRIO - 20): it only
// takes time nothing else wants, so it never delays the DSP or the USB
// link; how long a build takes depends on the DSP load. It polls
// chThdShouldTerminateX inside the FFT (pad_fft: every 2048 butterfly
// pairs), so stopping the patch waits for at most one spectrum (bounded by
// 128 partials x 12288 bins) and a few milliseconds of FFT.
#ifndef PADS_BUILD_BOARD_H
#define PADS_BUILD_BOARD_H

#include "pads_ctl.h"

namespace freak {

const uint32_t kPadTabBytes = kPadN * sizeof(int16_t);
const uint32_t kPadMemBytes = 2 * kPadOct * kPadTabBytes + kPadM * sizeof(Cpx) + (kPadN / 4 + 1) * sizeof(float) + 8;

// Times as differences of system ticks, converted to ms only as differences:
// ST2MS of an absolute time overflows 32 bits after minutes of uptime.
inline uint32_t pad_ms(systime_t a, systime_t b) { return ST2MS((systime_t)(b - a)); }

struct PadThreadStop {
    bool operator()() const { return chThdShouldTerminateX(); }
};

// mem: kPadMemBytes from sdram_malloc, or 0 (then nothing is built and the
// voices stay silent).
inline void pad_mem_init(PadTables &T, uint8_t *mem) {
    pad_tables_init(T);
    if (!mem) {
        T.status = PADT_NO_MEM;
        return;
    }
    uint8_t *p = (uint8_t *)(((uintptr_t)mem + 7) & ~(uintptr_t)7);
    T.work = (Cpx *)p;
    p += kPadM * sizeof(Cpx);
    T.sintab = (float *)p;
    p += (kPadN / 4 + 1) * sizeof(float);
    p = (uint8_t *)(((uintptr_t)p + 3) & ~(uintptr_t)3);
    for (int b = 0; b < 2; b++)
        for (int o = 0; o < kPadOct; o++) {
            T.tab[b][o] = (int16_t *)p;
            p += kPadTabBytes;
        }
    T.status = PADT_OK;
}

// The thread's body: wait for the first DSP tick (every object's init has
// run), make the sine table, then build whatever the controller asks for,
// the most-played octaves first. A newer request abandons the build after
// the table in hand (the octaves already published keep the newer sound
// only when the request that made them is still the latest).
inline void pad_build_loop(PadTables &T, const PadBus &b) {
    while (!T.go) {
        if (chThdShouldTerminateX()) return;
        chThdSleepMilliseconds(5);
    }
    if (T.status != PADT_OK) return;
    pad_sin_table(T.sintab, kPadN);
    uint32_t done = 0;
    while (!chThdShouldTerminateX()) {
        PadSpec sp;
        const uint32_t g = pad_read_spec(b, sp);
        if (g == done) {
            chThdSleepMilliseconds(10);
            continue;
        }
        const systime_t t0 = chVTGetSystemTimeX();
        bool all = true;
        for (int k = 0; k < kPadOct; k++) {
            if (b.spec_gen != g) { all = false; break; }
            const int o = kPadOrder[k];
            // the buffer about to be written stopped being the front one at
            // the last publication: let the voices finish their crossfade
            while (T.gen[o] != 0 && pad_ms((systime_t)T.pub_t[o], chVTGetSystemTimeX()) < kPadRewriteMs) {
                if (chThdShouldTerminateX()) return;
                chThdSleepMilliseconds(5);
            }
            const int buf = pad_back(T, o);
            const systime_t ta = chVTGetSystemTimeX();
            pad_spectrum(sp, o, T.work);
            pad_phases(sp, o, T.work, T.sintab);
            const systime_t tb = chVTGetSystemTimeX();
            if (!pad_real_ifft(T.work, kPadN, T.sintab, kPadN, PadThreadStop())) return;
            const systime_t tc = chVTGetSystemTimeX();
            pad_to_table(T.work, T.tab[buf][o]);
            const systime_t td = chVTGetSystemTimeX();
            pad_publish(T, o, buf);
            T.pub_t[o] = (uint32_t)td;
            T.ms_spec = pad_ms(ta, tb);
            T.ms_fft = pad_ms(tb, tc);
            T.ms_conv = pad_ms(tc, td);
            T.last_oct = (int8_t)o;
            T.oct_done = T.oct_done + 1;
        }
        if (all) {
            done = g;
            T.last_ms = pad_ms(t0, chVTGetSystemTimeX());
            T.builds = T.builds + 1;
        }
    }
}

}  // namespace freak

#endif
