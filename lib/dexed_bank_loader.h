// dexed_bank_loader.h: board side of the dexed voice library
// (lib/dexed_library.h). A thread reads the DX7 cartridges /dexed/*.syx (32
// voices each, 4104 bytes, in name order, at most kDxMaxCarts) from the SD
// card into SDRAM. Included only by objects/dexed_bank.axo: it needs the
// firmware (see sd_files.h for the constraints).
//
// Memory: 53 KB of SDRAM, taken by the object's init (sdram_malloc is not
// thread-safe, so not by the thread). SDRAM is reachable by the SD card's
// DMA (CCM is not). Not SRAM3: a buffer there goes into the patch's SRAM3
// image, 53 KB of zeros uploaded with every load (checked: the patcher's
// objcopy sets .sram3 to load,contents). The whole file is read at file
// offset 0 into a 4-byte-aligned buffer, as FatFs needs here; then only its
// 4096 voice bytes are kept.
// A file whose header is not a DX7 32-voice dump is skipped; one whose
// checksum fails is loaded and counted (Dexed writes valid ones, so a bad
// one points at a damaged file, which the log reports).
#ifndef DEXED_BANK_LOADER_H
#define DEXED_BANK_LOADER_H

#include "dexed_library.h"
#include "sd_files.h"

namespace freak {

const uint32_t kDxLibBytes = kDxMaxCarts * 4096 + 4608 + 4;  // voices, the file stage, alignment
static uint8_t *g_dx_cart_mem, *g_dx_stage;

// mem: kDxLibBytes from sdram_malloc, or 0 (then nothing loads).
inline void dx_lib_init(DxLibrary &l, uint8_t *mem) {
    g_dx_cart_mem = mem ? (uint8_t *)(((uintptr_t)mem + 3) & ~(uintptr_t)3) : 0;
    g_dx_stage = mem ? g_dx_cart_mem + kDxMaxCarts * 4096 : 0;
    l.carts = g_dx_cart_mem;
    l.count = 0;
    l.state = mem ? DXLIB_WAIT : DXLIB_DONE;
    l.status = mem ? DXLIB_OK : DXLIB_NO_MEM;
    l.found = l.failed = l.badsum = 0;
    l.ms = 0;
    l.go = false;
}

inline void dx_lib_load_all(DxLibrary &l) {
    l.state = DXLIB_LOADING;
    const systime_t t0 = chVTGetSystemTimeX();
    char names[kDxMaxCarts][13];
    const int n = fs_ready ? scan_dir_ext("/dexed", ".SYX", names, kDxMaxCarts) : -1;
    l.status = !fs_ready ? DXLIB_NO_CARD : (n < 0 ? DXLIB_NO_DIR : DXLIB_OK);
    l.found = (uint8_t)(n > 0 ? n : 0);
    for (int i = 0; i < n && !chThdShouldTerminateX(); i++) {
        char path[24] = "/dexed/";
        strncat(path, names[i], 12);
        FIL fil;
        if (f_open(&fil, path, FA_READ | FA_OPEN_EXISTING) != FR_OK) { l.failed++; continue; }
        const uint32_t size = f_size(&fil);
        UINT got = 0;
        const bool ok = size == 4104 && f_read(&fil, g_dx_stage, 4104, &got) == FR_OK && got == 4104;
        f_close(&fil);
        const uint8_t *f = g_dx_stage;
        if (!ok || f[0] != 0xF0 || f[1] != 0x43 || (f[2] & 0xF0) != 0 || f[3] != 0x09 || f[4] != 0x20 ||
            f[5] != 0x00 || f[4103] != 0xF7) {
            l.failed++;
            continue;
        }
        unsigned sum = 0;
        for (int b = 0; b < 4096; b++) sum += f[6 + b];
        if ((sum + f[4102]) % 128 != 0) l.badsum++;
        const int c = l.count;
        memcpy(g_dx_cart_mem + c * 4096, f + 6, 4096);
        for (int k = 0; k < 13; k++) l.names[c][k] = names[i][k];
        __asm__ volatile("" ::: "memory");  // the cartridge and its name before the count
        l.count = c + 1;
    }
    l.ms = ST2MS(chVTGetSystemTimeX() - t0);
    l.state = DXLIB_DONE;
}

}  // namespace freak

#endif
