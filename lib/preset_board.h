// preset_board.h: the board side of preset_store.h. Board only: it needs
// the firmware (FatFs, ChibiOS 3, sdram_malloc); see sd_files.h for the
// constraints. Each controller object holds a PsBoard:
//   init:    psb.start("quartet");  before the controller's init, which
//            then recalls a saved preset 1 like any other
//   dispose: psb.stop();
//
// start() takes 8.3 KB of SDRAM (the image, two file buffers, the writer's
// stack: SDRAM is reachable by the SD card's DMA, CCM is not, and the
// patches' CCM is better kept), reads /presets/<name>.bin and .new at once
// (in init, before the DSP starts: about 11 ms per file, measured by
// objects/dev/sd_write_test.axo; the patch switcher reads the card from the
// DSP thread too), then starts the writer thread, which writes the image
// after each change. stop() lets the writer finish: a change made just
// before a patch switch is written before the patch goes (the switch waits,
// about 80 ms per save; the first save on a card also makes /presets,
// which took over 0.5 s once).
#ifndef PRESET_BOARD_H
#define PRESET_BOARD_H

#include "preset_store.h"

namespace freak {

// FatFs (R0.10, _FS_TINY, long names on the stack) as preset_store.h's Fs.
struct PsFat {
    PS_COLD(b_read) int read(const char *path, uint8_t *buf, uint32_t max, uint32_t *got) {
        FIL f;
        FRESULT r = f_open(&f, path, FA_READ | FA_OPEN_EXISTING);
        if (r == FR_NO_FILE || r == FR_NO_PATH) return PS_NOFILE;
        if (r != FR_OK) return PS_ERR;
        const uint32_t n = f_size(&f);
        if (n > max) { f_close(&f); return PS_TOOBIG; }
        UINT g = 0;
        r = f_read(&f, buf, n, &g);  // offset 0 into a 4-byte-aligned buffer
        const FRESULT rc = f_close(&f);
        if (r != FR_OK || rc != FR_OK || g != n) return PS_ERR;
        *got = n;
        return PS_OK;
    }
    PS_COLD(b_write) int write(const char *path, const uint8_t *buf, uint32_t n) {
        FIL f;
        FRESULT r = f_open(&f, path, FA_WRITE | FA_CREATE_ALWAYS);
        if (r != FR_OK) return PS_ERR;
        UINT put = 0;
        r = f_write(&f, buf, n, &put);
        const FRESULT rc = f_close(&f);  // flushes
        return (r == FR_OK && rc == FR_OK && put == n) ? PS_OK : PS_ERR;
    }
    PS_COLD(b_unlink) int unlink(const char *path) {
        const FRESULT r = f_unlink(path);
        return r == FR_OK ? PS_OK : ((r == FR_NO_FILE || r == FR_NO_PATH) ? PS_NOFILE : PS_ERR);
    }
    PS_COLD(b_rename) int rename(const char *from, const char *to) { return f_rename(from, to) == FR_OK ? PS_OK : PS_ERR; }
    PS_COLD(b_mkdir) int mkdir(const char *path) {
        const FRESULT r = f_mkdir(path);
        return r == FR_OK ? PS_OK : (r == FR_EXIST ? PS_EXISTS : PS_ERR);
    }
};

// The log's texts, in SRAM3 (string literals would go to .rodata, in SRAM1).
PS_STR(m1) static const char kPsLogSaved[] = "presets: %s slot %d %s, /presets/%s.bin written in %u ms";
PS_STR(m2) static const char kPsLogSave[] = "saved";
PS_STR(m3) static const char kPsLogRestore[] = "back to its built-in";
PS_STR(m4) static const char kPsLogFail[] = "presets: %s: writing /presets/%s.bin failed (step %d, result %d)";
PS_STR(m5) static const char kPsLogAbsent[] = "presets: %s: built-in only (no SD card or no memory)";
PS_STR(m6) static const char kPsLogRO[] = "presets: %s: /presets/%s.bin unreadable or newer: built-in presets, saving off";
PS_STR(m7) static const char kPsLogNone[] = "presets: %s: no saved presets";
PS_STR(m8) static const char kPsLogSome[] = "presets: %s: saved slots %s (/presets/%s.bin, %u saves)";

const uint32_t kPsStack = 2048;  // FatFs puts a 512-byte name buffer on the stack; LogTextMessage 251 + its printf

struct PsBoard {
    thread_t *thd;
    uint8_t *stage, *check;
    bool dir_ok, logged;
    int8_t load_state;

    PS_COLD(b_writer) static void writer(void *arg) {
        PsBoard &b = *(PsBoard *)arg;
        PresetStore &s = pstore();
        PsFat fs;
        for (;;) {
            const bool stopping = chThdShouldTerminateX();
            const uint32_t want = s.want;
            if (want != s.written) {
                ps_snapshot(b.stage, [] { chThdSleepMilliseconds(1); });
                const uint32_t saves = s.saves + 1;
                ps_seal(b.stage, saves);
                s.saves = saves;  // every attempt: a .new left by a failed one never ties with the next save
                const systime_t t0 = chVTGetSystemTimeX();
                const int r = ps_write(fs, s.name, b.stage, b.check, &b.dir_ok);
                const uint32_t ms = ST2MS(chVTGetSystemTimeX() - t0);
                if (r == PS_OK) {
                    LogTextMessage(kPsLogSaved, s.name, s.last_slot + 1, s.last_op == PSG_RESTORE ? kPsLogRestore : kPsLogSave,
                                   s.name, ms);
                } else {
                    s.failures = s.failures + 1;
                    s.last_err = r;
                    LogTextMessage(kPsLogFail, s.name,
                                   s.name, r >> 4, r & 15);
                }
                s.written = want;  // a failure is not retried until the next change
                continue;
            }
            if (stopping) return;
            chThdSleepMilliseconds(20);
        }
    }

    // In the controller object's init, before the controller's init.
    PS_COLD(b_start) void start(const char *name) {
        PresetStore &s = pstore();
        thd = 0;
        dir_ok = logged = false;
        s.image = 0;
        s.name = name;
        s.state = PS_ABSENT;
        s.seq = s.want = s.written = s.saves = s.failures = 0;
        s.last_err = 0;
        s.last_slot = -1;
        s.last_op = PSG_NONE;
        load_state = PS_ABSENT;
        if (!name || !fs_ready) return;
        const uint32_t need = 3 * kPsImageBytes + THD_WORKING_AREA_SIZE(kPsStack) + 16;
        if (sdram_get_free() < (int32_t)need + 16384) return;
        uint8_t *mem = (uint8_t *)sdram_malloc(need);
        uint8_t *p = (uint8_t *)(((uintptr_t)mem + 7) & ~(uintptr_t)7);
        uint8_t *image = p;
        stage = p + kPsImageBytes;
        check = stage + kPsImageBytes;
        uint8_t *wa = check + kPsImageBytes;  // kPsImageBytes is a multiple of 8: still aligned
        PsFat fs;
        const int st = ps_load(fs, name, image, stage, check);
        s.saves = ps_get32(image + 8);
        s.image = image;
        __asm__ volatile("" ::: "memory");
        s.state = (uint8_t)st;
        load_state = (int8_t)st;
        if (st == PS_READY)
            thd = chThdCreateStatic(wa, THD_WORKING_AREA_SIZE(kPsStack), NORMALPRIO - 20, writer, this);
    }

    // In dispose: the writer writes what is pending, then ends.
    PS_COLD(b_stop) void stop() {
        if (thd) {
            chThdTerminate(thd);
            chThdWait(thd);
            thd = 0;
        }
        pstore().state = PS_ABSENT;
    }

    // From krate, once: what start() found (the log keeps one message per burst).
    PS_COLD(b_report) void report(uint32_t ticks) {
        if (logged || ticks < 200 || (ticks & 63) != 40) return;
        logged = true;
        PresetStore &s = pstore();
        if (!s.name) return;
        if (load_state == PS_ABSENT) {
            LogTextMessage(kPsLogAbsent, s.name);
            return;
        }
        if (load_state == PS_READONLY) {
            LogTextMessage(kPsLogRO, s.name,
                           s.name);
            return;
        }
        char list[48];  // 1..9 take 2 characters, 10..16 three
        int n = 0;
        for (int k = 0; k < kPsSlots; k++)
            if (ps_saved(k)) {
                if (k >= 9) list[n++] = '1';
                list[n++] = (char)('0' + (k + 1) % 10);
                list[n++] = ' ';
            }
        list[n > 0 ? n - 1 : 0] = 0;
        if (n == 0)
            LogTextMessage(kPsLogNone, s.name);
        else
            LogTextMessage(kPsLogSome, s.name, list, s.name,
                           (unsigned)s.saves);
    }
};

}  // namespace freak

#endif
