// groove_kit_loader.h: board side of the groove kits (lib/groove_drums.h).
// A thread reads NN_name.wav (NN = 01..16, the pad) from the SD card into
// SDRAM: the first kit from /mykit, your own sounds, then from /kit, the
// kit the patch uploads (objects/kit_bb), a pad found in /mykit keeping it
// (/kit's file for that pad is skipped, not loaded); the second kit, which
// bank-2 styles play, from /kit2. Uploads write only /kit, so /mykit and
// /kit2 survive them (2026-12-13, Nuno: his own samples, which the public
// repo cannot hold; its kit is CC0 only). Included only by
// objects/groove_kit.axo: it needs the firmware (see sd_files.h for the
// constraints).
#ifndef GROOVE_KIT_LOADER_H
#define GROOVE_KIT_LOADER_H

#include "grains_bank.h"
#include "groove_drums.h"
#include "sd_files.h"

namespace freak {

static const char kOwnKitDir[] = "/mykit";
static const char kKit2Dir[] = "/kit2";
enum { KD_KIT, KD_OWN, KD_KIT2 };  // which folder kit_load_dir reads

// The pad a file name gives: its first two characters as 01..16, else -1.
inline int kit_pad_of(const char *name) {
    if (name[0] < '0' || name[0] > '9' || name[1] < '0' || name[1] > '9') return -1;
    const int n = (name[0] - '0') * 10 + (name[1] - '0');
    return n >= 1 && n <= kNumPads ? n - 1 : -1;
}

// One folder's pads: each NN_name.wav whose slot has no file yet; /kit2's
// go to the second kit's slots (kNumPads + pad). A slot already filed is a
// second file for the pad in /mykit or /kit2 (a failure); in /kit it is
// the user's pad (from /mykit) and is passed over. Returns the files
// found, -1 without the folder. Cold code (SRAM3): it runs once, in the
// loader thread.
FREAK_COLD inline int kit_load_dir(Kit &k, uint8_t *stage, const char *dir, int which) {
    char names[2 * kNumPads][13];
    const int n = scan_wav_dir(dir, names, 2 * kNumPads);
    const int base = which == KD_KIT2 ? kNumPads : 0;
    for (int i = 0; i < n && !chThdShouldTerminateX(); i++) {
        const int pad = kit_pad_of(names[i]);
        if (pad < 0) { k.failed++; continue; }  // not NN_
        const int slot = base + pad;
        if (k.from_file[slot]) { if (which != KD_KIT) k.failed++; continue; }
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
            kit_publish(k, slot, s);
            k.from_file[slot] = true;  // after the publish: kit_slot reads it
            for (int c = 0; c < 13; c++) k.name[slot][c] = names[i][c];
            if (which == KD_KIT2) k.second++;
            else k.loaded++;
            if (which == KD_OWN) k.own++;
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
    if (fs_ready) kit_load_dir(k, stage, kOwnKitDir, KD_OWN);
    const int n = fs_ready && !chThdShouldTerminateX() ? kit_load_dir(k, stage, "/kit", KD_KIT) : -1;
    if (fs_ready && !chThdShouldTerminateX()) kit_load_dir(k, stage, kKit2Dir, KD_KIT2);
    k.status = !fs_ready ? BANK_NO_CARD : (n < 0 ? BANK_NO_DIR : BANK_OK);
    k.found = n > 0 ? n : 0;
    k.ms = ST2MS(chVTGetSystemTimeX() - t0);
    k.state = BANK_DONE;
}

}  // namespace freak

#endif
