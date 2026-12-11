// preset_banks_board.h: the board side of preset_banks.h. Board only: it
// needs the firmware (FatFs, ChibiOS 3, sdram_malloc); see sd_files.h. The
// controller object holds a PbBoard next to its PsBoard:
//   init:    psb.start(...); pbb.start("/quartet");   (after the store)
//   krate:   pbb.tick(ticks);                          (starts the loading, logs)
//   dispose: pbb.stop(); psb.stop();
//
// start() takes the SDRAM (sdram_malloc is not thread-safe: init only):
// kPbMax banks x 2 images, two file buffers, the thread's stack, 39 KB. The
// thread waits for the first DSP tick, then reads the bank folder's *.BIN in
// name order (names starting with '_' or '.' skipped, as sd_files.h's
// scan_dir_ext; a copy here, cold and without newlib's string functions,
// which would link into SRAM1), each with its saves: three file reads a
// bank, about 11 ms each (measured for the saves' file,
// objects/dev/sd_write_test.axo), so the patch plays at once and the banks
// arrive within about 35 ms each (estimated). Without a store (no card, no
// memory, the "built-in only" attribute) there are no banks.
#ifndef PRESET_BANKS_BOARD_H
#define PRESET_BANKS_BOARD_H

#include "preset_banks.h"
#include "preset_board.h"

namespace freak {

PS_STR(b1) static const char kPbLogNoDir[] = "presets: %s: no bank folder %s on the card: the built-ins only";
PS_STR(b2) static const char kPbLogNoMem[] = "presets: %s: no SDRAM left for banks";
PS_STR(b3) static const char kPbLogDone[] = "presets: %s: %d bank(s) from %s in %u ms (%d unreadable, %d names too long)";
PS_STR(b4) static const char kPbExt[] = ".BIN";

const uint32_t kPbStack = 2048;  // FatFs's 512-byte name buffer, as the writer's
const int32_t kPbSdramReserve = 16 * 1024;  // left free, as sd_files.h's kSdramReserve

PS_INLINE char pb_upper(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }
PS_INLINE int pb_cmp(const char *a, const char *b) {  // short names, without case
    for (;; a++, b++) {
        const char x = pb_upper(*a), y = pb_upper(*b);
        if (x != y || !x) return (int)(unsigned char)x - (int)(unsigned char)y;
    }
}

struct PbBoard {
    thread_t *thd;
    const char *dir;       // the bank folder
    const char *patch;     // the store's name at start: the saves are /presets/<patch>_<BANK>.bin
    uint8_t *mem;          // kPbMax x 2 images, then two buffers, then the stack
    bool logged;

    // The *.BIN short names in dir, sorted, at most kPbMax (the smallest);
    // -1 without the folder.
    PS_COLD(pb_scan) static int scan(const char *dir, char (*names)[13]) {
        DIR d;
        FILINFO fno;
        fno.lfname = 0;  // short names only
        fno.lfsize = 0;
        if (f_opendir(&d, dir) != FR_OK) return -1;
        int n = 0;
        while (f_readdir(&d, &fno) == FR_OK && fno.fname[0]) {
            if (fno.fattrib & (AM_DIR | AM_HID | AM_SYS)) continue;
            if (fno.fname[0] == '_' || fno.fname[0] == '.') continue;
            int e = 0;
            while (fno.fname[e] && fno.fname[e] != '.') e++;
            if (pb_cmp(fno.fname + e, kPbExt) != 0) continue;  // the extension, or "" without one
            int i = n < kPbMax ? n : kPbMax - 1;
            if (n == kPbMax && pb_cmp(fno.fname, names[i]) >= 0) continue;
            while (i > 0 && pb_cmp(fno.fname, names[i - 1]) < 0) {
                for (int c = 0; c < 13; c++) names[i][c] = names[i - 1][c];
                i--;
            }
            int c = 0;
            for (; c < 12 && fno.fname[c]; c++) names[i][c] = fno.fname[c];
            names[i][c] = 0;
            if (n < kPbMax) n++;
        }
        f_closedir(&d);
        return n;
    }

    PS_COLD(pb_loader) static void loader(void *arg) {
        PbBoard &p = *(PbBoard *)arg;
        PresetBanks &b = pbanks();
        while (!b.go) {
            if (chThdShouldTerminateX()) return;
            chThdSleepMilliseconds(5);
        }
        b.state = PB_LOADING;
        const systime_t t0 = chVTGetSystemTimeX();
        char names[kPbMax][13];
        const int n = scan(p.dir, names);
        if (n < 0) b.status = PB_NO_DIR;
        b.found = (uint8_t)(n > 0 ? n : 0);
        PsFat fs;
        uint8_t *a = p.mem + 2 * kPbMax * kPsImageBytes, *c = a + kPsImageBytes;
        for (int i = 0; i < n && !chThdShouldTerminateX(); i++) {
            uint8_t *ship = p.mem + 2 * b.count * kPsImageBytes, *over = ship + kPsImageBytes;  // the next entry's
            const uint8_t long0 = b.toolong;
            if (!pb_load_bank(fs, p.dir, names[i], p.patch, ship, over, a, c) && b.toolong == long0) b.failed++;
        }
        b.ms = ST2MS(chVTGetSystemTimeX() - t0);
        b.state = PB_DONE;
    }

    // In init, after the store's start.
    PS_COLD(pb_start) void start(const char *folder) {
        PresetBanks &b = pbanks();
        pb_init(b);
        thd = 0;
        dir = folder;
        patch = pstore().name;
        mem = 0;
        logged = false;
        if (!folder || !patch || pstore().state == PS_ABSENT || !fs_ready) return;  // status PB_NO_STORE
        const uint32_t need = (2 * kPbMax + 2) * kPsImageBytes + THD_WORKING_AREA_SIZE(kPbStack) + 16;
        if (sdram_get_free() < (int32_t)need + kPbSdramReserve) { b.status = PB_NO_MEM; return; }
        uint8_t *m = (uint8_t *)sdram_malloc(need);
        mem = (uint8_t *)(((uintptr_t)m + 7) & ~(uintptr_t)7);  // kPsImageBytes is a multiple of 8: all aligned
        uint8_t *wa = mem + (2 * kPbMax + 2) * kPsImageBytes;
        b.status = PB_OK;
        b.state = PB_WAIT;
        thd = chThdCreateStatic(wa, THD_WORKING_AREA_SIZE(kPbStack), NORMALPRIO - 20, loader, this);
    }

    PS_COLD(pb_stop) void stop() {
        if (thd) {
            chThdTerminate(thd);
            chThdWait(thd);
            thd = 0;
        }
    }

    // From krate: starts the loading; logs once what it found.
    PS_COLD(pb_tick) void tick(uint32_t ticks) {
        PresetBanks &b = pbanks();
        b.go = true;
        if (logged || b.state != PB_DONE || b.status == PB_NO_STORE || ticks < 300 || (ticks & 63) != 24) return;
        logged = true;
        if (b.status == PB_NO_MEM)
            LogTextMessage(kPbLogNoMem, patch);
        else if (b.status == PB_NO_DIR)
            LogTextMessage(kPbLogNoDir, patch, dir);
        else
            LogTextMessage(kPbLogDone, patch, b.count, dir, (unsigned)b.ms, b.failed, b.toolong);
    }
};

}  // namespace freak

#endif
