// groove_kit_loader.h: board side of the groove kits (lib/groove_drums.h).
// A thread reads NN_name.wav (NN = 01..16, the pad) from the SD card into
// SDRAM: the first kit (bank 1) from /mykit, your own sounds, then from
// /kit, the kit the patch uploads (objects/kit_bb), a pad found in /mykit
// keeping it (/kit's file for that pad is skipped, not loaded); then the
// kit of bank b = 2..16 from /kit<b> (2026-12-14: up to 16 banks; /kit2
// since 2026-12-13). Uploads write only /kit, so the other folders survive
// them (2026-12-13, Nuno: his own samples, which the public repo cannot
// hold; its kit is CC0 only). The banks load in order while SDRAM lasts:
// SdramAlloc refuses a file that would leave less than kSdramReserve, and
// the file counts as failed (the log gives SDRAM free). Included only by
// objects/groove_kit.axo: it needs the firmware (see sd_files.h for the
// constraints).
#ifndef GROOVE_KIT_LOADER_H
#define GROOVE_KIT_LOADER_H

#include "grains_bank.h"
#include "groove_drums.h"
#include "sd_files.h"

namespace freak {

static const char kOwnKitDir[] = "/mykit";

// The read stage: in the patch's SRAM2 (8 KB at 0x2001C000, NOLOAD: not in
// the patch image), not in SDRAM (2026-12-14). With the stage in SDRAM, the
// SD card's DMA wrote into SDRAM while the drum voices read their samples
// from it, and about half the 1 s DSP readings taken during the load were
// 123-132 % instead of 85-97 % (none with the load held back, none with it
// over before the reading, none of 16 with the reads through FatFs's window
// in internal SRAM): above 100 % the firmware mutes. The SDIO DMA reaches
// SRAM2 (the codec's DMA buffers are there). kMaxBlockAlign + kStage =
// 4,160 bytes; nothing else in groove uses the patch's SRAM2.
inline uint8_t *kit_stage() {
    static uint8_t buf[kMaxBlockAlign + kStage] __attribute__((section(".sram2.kitstage"), aligned(4)));
    return buf;
}

// The pad a file name gives: its first two characters as 01..16, else -1.
inline int kit_pad_of(const char *name) {
    if (name[0] < '0' || name[0] > '9' || name[1] < '0' || name[1] > '9') return -1;
    const int n = (name[0] - '0') * 10 + (name[1] - '0');
    return n >= 1 && n <= kNumPads ? n - 1 : -1;
}

// One folder's pads into bank (0: the first kit, from /mykit with own, then
// /kit; 1..15: /kit2 ... /kit16): each NN_name.wav whose pad has no file
// yet. A pad already filed is a second file for it (a failure), except in
// /kit, where it is the user's pad (from /mykit) and is passed over.
// Returns the files found, -1 without the folder. Cold code (SRAM3): it
// runs once, in the loader thread.
FREAK_COLD inline int kit_load_dir(Kit &k, uint8_t *stage, const char *dir, int bank, bool own) {
    char names[2 * kNumPads][13];
    const int n = scan_wav_dir(dir, names, 2 * kNumPads);
    for (int i = 0; i < n && !chThdShouldTerminateX(); i++) {
        const int pad = kit_pad_of(names[i]);
        if (pad < 0) { k.failed++; continue; }  // not NN_
        const bool filed = bank ? k.bank_file[bank - 1][pad] : k.from_file[pad];
        if (filed) { if (bank || own) k.failed++; continue; }
        char path[24];  // the longest: "/mykit/" (7) + an 8.3 name (12) + NUL
        int j = 0;
        while (dir[j] && j < 8) { path[j] = dir[j]; j++; }
        path[j++] = '/';
        path[j] = 0;
        strncat(path, names[i], 12);
        FIL fil;
        if (f_open(&fil, path, FA_READ | FA_OPEN_EXISTING) != FR_OK) { k.failed++; continue; }
        FatReader rd = {&fil};
        SdramAlloc alloc = {0};
        const GrainSource s = load_wav(rd, f_size(&fil), stage, alloc);
        f_close(&fil);
        if (s.len > 0) {
            if (bank) {
                kit_bank_publish(k, bank, pad, s);
            } else {
                kit_publish(k, pad, s);
                k.from_file[pad] = true;  // after the publish
                k.loaded++;
                if (own) k.own++;
            }
            k.pads[bank]++;
            k.bytes += (uint32_t)s.len * 2;
        } else {
            if (alloc.last) sdram_free(alloc.last);
            k.failed++;
        }
    }
    return n;
}

inline void kit_load_all(Kit &k, uint8_t *stage) {
    k.state = BANK_LOADING;
    const systime_t t0 = chVTGetSystemTimeX();
    if (fs_ready) kit_load_dir(k, stage, kOwnKitDir, 0, true);
    const int n = fs_ready && !chThdShouldTerminateX() ? kit_load_dir(k, stage, "/kit", 0, false) : -1;
    for (int b = 1; b < kKitBanks && fs_ready && !chThdShouldTerminateX(); b++) {
        char dir[8] = "/kit";  // "/kit" + 2..16 + NUL
        const int num = b + 1;
        if (num >= 10) { dir[4] = (char)('0' + num / 10); dir[5] = (char)('0' + num % 10); dir[6] = 0; }
        else { dir[4] = (char)('0' + num); dir[5] = 0; }
        kit_load_dir(k, stage, dir, b, false);
    }
    k.status = !fs_ready ? BANK_NO_CARD : (n < 0 ? BANK_NO_DIR : BANK_OK);
    k.found = n > 0 ? n : 0;
    k.ms = ST2MS(chVTGetSystemTimeX() - t0);
    k.state = BANK_DONE;
}

}  // namespace freak

#endif
