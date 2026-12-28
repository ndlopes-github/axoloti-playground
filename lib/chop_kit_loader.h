// chop_kit_loader.h: board side of the loop sculptor's kits. Kit 1 is /chop
// on the card, kits 2-16 are /chop/02 .. /chop/16, each with L1*.wav ..
// L6*.wav (one-bar loops) and P01*.wav .. P16*.wav (the pads' hits). A thread
// reads the kit asked for (chop_engine.h: ChopKit) into the arena of the
// spare bank while the other bank plays; the engine swaps them at a bar
// line. The arenas are taken once, so changing kits cannot fragment the
// SDRAM. No sample comes with the patch: they are the player's own files.
// Included only by objects/chop_kit.axo.
#ifndef CHOP_KIT_LOADER_H
#define CHOP_KIT_LOADER_H

#include "chop_engine.h"
#include "grains_bank.h"
#include "sd_files.h"

namespace freak {

const uint32_t kCArena = 3000000;  // bytes a kit may have; two of them, of 8 MB
struct ChopRep { int32_t status, kit, loops, pads, failed; uint32_t bytes, ms; };
struct ChopLoad : ChopRep { volatile bool go; volatile uint32_t done; ChopRep rep; uint8_t *mem[2]; };  // rep: the last finished load, for the log
static ChopLoad g_chop_load;
inline ChopLoad &chop_load() { return g_chop_load; }
struct ArenaAlloc {
    uint8_t *base;
    uint32_t used, last;
    void *operator()(uint32_t n) {
        n = (n + 3) & ~3u;
        last = used;
        if (n > kCArena - used) return 0;
        used += n;
        return base + last;
    }
    void undo() { used = last; }
};
// In the patch's SRAM2, as groove's and grit's (groove_kit_loader.h says why).
inline uint8_t *chop_stage() {
    static uint8_t buf[kMaxBlockAlign + kStage] __attribute__((section(".sram2.chopstage"), aligned(4)));
    return buf;
}
// Kit n into the spare bank. False if it was given up: another kit is wanted
// by now, or the patch is stopping.
FREAK_COLD inline bool chop_load_kit(ChopLoad &k, int n, uint8_t *stage) {
    const systime_t t0 = chVTGetSystemTimeX();
    ChopBank &b = chop_spare();
    for (int i = 0; i < kCLoops; i++) b.loop_ok[i] = 0;
    for (int i = 0; i < kCPads; i++) b.pad_ok[i] = 0;
    k.kit = n;
    k.loops = k.pads = k.failed = 0;
    k.bytes = 0;
    char path[24] = "/chop";  // + "/NN" + '/' + an 8.3 name (12) + NUL: 22
    int at = 5;
    if (n > 0) { path[at++] = '/'; path[at++] = (char)('0' + (n + 1) / 10); path[at++] = (char)('0' + (n + 1) % 10); path[at] = 0; }
    const int kMax = 32;
    char names[kMax][13];
    const int found = fs_ready ? scan_wav_dir(path, names, kMax) : -1;
    ArenaAlloc arena = {k.mem[g_chop_cur ^ 1], 0, 0};
    for (int i = 0; i < found; i++) {
        if (chThdShouldTerminateX() || chop_kit().want != n) return false;
        const char *f = names[i];
        const char c = upper_ascii(f[0]);
        const int d1 = f[1] - '0', d2 = f[1] ? f[2] - '0' : -1;
        const int l = c == 'L' && d1 >= 1 && d1 <= kCLoops ? d1 - 1 : -1;
        const int two = d1 >= 0 && d1 <= 1 && d2 >= 0 && d2 <= 9 ? 10 * d1 + d2 : 0;
        const int p = c == 'P' && two >= 1 && two <= kCPads ? two - 1 : -1;
        if (l < 0 && p < 0) { k.failed++; continue; }
        volatile uint8_t &ok = l >= 0 ? b.loop_ok[l] : b.pad_ok[p];
        if (ok) { k.failed++; continue; }  // a second file for the same place
        path[at] = '/'; path[at + 1] = 0;
        strncat(path, f, 12);
        FIL fil;
        if (f_open(&fil, path, FA_READ | FA_OPEN_EXISTING) != FR_OK) { k.failed++; continue; }
        FatReader rd = {&fil};
        const GrainSource s = load_wav(rd, f_size(&fil), stage, arena);
        f_close(&fil);
        if (s.len >= 256) {
            chop_publish(l >= 0 ? b.loop[l] : b.pad[p], ok, s);
            if (l >= 0) k.loops++; else k.pads++;
            k.bytes += (uint32_t)s.len * 2;
        } else { arena.undo(); k.failed++; }
    }
    if (chThdShouldTerminateX()) return false;
    k.status = !fs_ready ? BANK_NO_CARD : (found < 0 ? BANK_NO_DIR : BANK_OK);
    k.ms = ST2MS(chVTGetSystemTimeX() - t0);
    return true;
}
// The loader thread's body.
FREAK_COLD inline void chop_loader(ChopLoad &k, uint8_t *stage) {
    ChopKit &q = chop_kit();
    while (!chThdShouldTerminateX()) {
        if (!k.go || q.state != CKIT_ASK) { chThdSleepMilliseconds(5); continue; }
        q.state = CKIT_LOADING;
        for (;;) {
            const int n = q.want;
            if (!chop_load_kit(k, n, stage)) {
                if (chThdShouldTerminateX()) return;
                continue;
            }
            k.rep = k;
            __asm__ volatile("" ::: "memory");
            k.done = k.done + 1;
            q.loaded = (int8_t)n;
            __asm__ volatile("" ::: "memory");
            q.state = k.loops + k.pads > 0 ? CKIT_READY : CKIT_FAILED;
            break;
        }
    }
}

}  // namespace freak

#endif
