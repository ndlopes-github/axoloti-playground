// grit_kit_loader.h: board side of the grit kit (lib/grit_voice.h). A
// thread reads /grit/NN_name.wav (NN = 01..16, the pad; objects/kit_grit,
// which an upload writes there) into SDRAM while the patch already plays;
// a pad is silent until its file is in. Own sounds: replace a file in /grit
// on the card (an upload writes the kit's files again, by name). Included
// only by objects/grit_kit.axo: it needs the firmware (see sd_files.h for
// the constraints).
#ifndef GRIT_KIT_LOADER_H
#define GRIT_KIT_LOADER_H

#include "grains_bank.h"
#include "grit_voice.h"
#include "sd_files.h"

namespace freak {

// The read stage in the patch's SRAM2 (NOLOAD, reachable by the SD DMA), as
// groove's (groove_kit_loader.h, 2026-12-14: a stage in SDRAM, written by
// the DMA while the drum voices read SDRAM, gave 1 s DSP readings of
// 123-132 % during the load).
inline uint8_t *grit_stage() {
    static uint8_t buf[kMaxBlockAlign + kStage] __attribute__((section(".sram2.gritstage"), aligned(4)));
    return buf;
}

// The pad a file name gives: its first two characters as 01..16, else -1.
inline int grit_pad_of(const char *name) {
    if (name[0] < '0' || name[0] > '9' || name[1] < '0' || name[1] > '9') return -1;
    const int n = (name[0] - '0') * 10 + (name[1] - '0');
    return n >= 1 && n <= kGPads ? n - 1 : -1;
}

// Cold code (SRAM3): it runs once, in the loader thread.
FREAK_COLD inline void grit_load_all(GritKit &k, uint8_t *stage) {
    k.state = BANK_LOADING;
    const systime_t t0 = chVTGetSystemTimeX();
    char names[2 * kGPads][13];
    const int n = fs_ready ? scan_wav_dir("/grit", names, 2 * kGPads) : -1;
    for (int i = 0; i < n && !chThdShouldTerminateX(); i++) {
        const int pad = grit_pad_of(names[i]);
        if (pad < 0 || k.ok[pad]) { k.failed++; continue; }  // not NN_, or a second file for the pad
        char path[20] = "/grit/";  // 6 + an 8.3 name (12) + NUL
        strncat(path, names[i], 12);
        FIL fil;
        if (f_open(&fil, path, FA_READ | FA_OPEN_EXISTING) != FR_OK) { k.failed++; continue; }
        FatReader rd = {&fil};
        SdramAlloc alloc = {0};
        const GrainSource s = load_wav(rd, f_size(&fil), stage, alloc);
        f_close(&fil);
        if (s.len > 1) {
            grit_kit_publish(k, pad, s);
            k.loaded++;
            k.bytes += (uint32_t)s.len * 2;
        } else {
            if (alloc.last) sdram_free(alloc.last);
            k.failed++;
        }
    }
    k.status = !fs_ready ? BANK_NO_CARD : (n < 0 ? BANK_NO_DIR : BANK_OK);
    k.found = n > 0 ? n : 0;
    k.ms = ST2MS(chVTGetSystemTimeX() - t0);
    k.state = BANK_DONE;
}

}  // namespace freak

#endif
