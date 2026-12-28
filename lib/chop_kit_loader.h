// chop_kit_loader.h: board side of the loop sculptor's samples. A thread
// reads /chop/L1*.wav .. L6*.wav (one-bar loops) and /chop/P01*.wav ..
// P16*.wav (the pads' hits) into SDRAM while the patch already plays; each
// is silent until its file is in. No sample comes with the patch: they are
// the player's own files. Included only by objects/chop_kit.axo.
#ifndef CHOP_KIT_LOADER_H
#define CHOP_KIT_LOADER_H

#include "chop_engine.h"
#include "grains_bank.h"
#include "sd_files.h"

namespace freak {

struct ChopLoad { volatile bool go; volatile int32_t state; int32_t status, loops, pads, failed; uint32_t bytes, ms; };
static ChopLoad g_chop_load;
inline ChopLoad &chop_load() { return g_chop_load; }
// In the patch's SRAM2, as groove's and grit's (groove_kit_loader.h says why).
inline uint8_t *chop_stage() {
    static uint8_t buf[kMaxBlockAlign + kStage] __attribute__((section(".sram2.chopstage"), aligned(4)));
    return buf;
}
FREAK_COLD inline void chop_load_all(ChopLoad &k, uint8_t *stage) {
    k.state = BANK_LOADING;
    const systime_t t0 = chVTGetSystemTimeX();
    const int kMax = 32;
    char names[kMax][13];
    const int n = fs_ready ? scan_wav_dir("/chop", names, kMax) : -1;
    ChopBank &b = chop_bank();
    for (int i = 0; i < n && !chThdShouldTerminateX(); i++) {
        const char *f = names[i];
        const char c = upper_ascii(f[0]);
        const int d1 = f[1] - '0', d2 = f[1] ? f[2] - '0' : -1;
        const int l = c == 'L' && d1 >= 1 && d1 <= kCLoops ? d1 - 1 : -1;
        const int two = d1 >= 0 && d1 <= 1 && d2 >= 0 && d2 <= 9 ? 10 * d1 + d2 : 0;
        const int p = c == 'P' && two >= 1 && two <= kCPads ? two - 1 : -1;
        if (l < 0 && p < 0) { k.failed++; continue; }
        volatile uint8_t &ok = l >= 0 ? b.loop_ok[l] : b.pad_ok[p];
        if (ok) { k.failed++; continue; }  // a second file for the same place
        char path[20] = "/chop/";  // 6 + an 8.3 name (12) + NUL
        strncat(path, f, 12);
        FIL fil;
        if (f_open(&fil, path, FA_READ | FA_OPEN_EXISTING) != FR_OK) { k.failed++; continue; }
        FatReader rd = {&fil};
        SdramAlloc alloc = {0};
        const GrainSource s = load_wav(rd, f_size(&fil), stage, alloc);
        f_close(&fil);
        if (s.len >= 256) {
            chop_publish(l >= 0 ? b.loop[l] : b.pad[p], ok, s);
            if (l >= 0) k.loops++; else k.pads++;
            k.bytes += (uint32_t)s.len * 2;
        } else {
            if (alloc.last) sdram_free(alloc.last);
            k.failed++;
        }
    }
    k.status = !fs_ready ? BANK_NO_CARD : (n < 0 ? BANK_NO_DIR : BANK_OK);
    k.ms = ST2MS(chVTGetSystemTimeX() - t0);
    k.state = BANK_DONE;
}

}  // namespace freak

#endif
