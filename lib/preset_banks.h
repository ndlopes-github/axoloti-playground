// preset_banks.h: banks of presets on the SD card, over the saved presets of
// lib/preset_store.h. quartet's (Nuno, 2026-12-11: "Could we have banks of
// presets in the sd-card and load them as with the Dexed Patch?"); written
// for any controller with save_fields / recall_fields, used by quartet only.
//
// Bank 0 is what there was before: the built-in presets, with the saves over
// them (/presets/<patch>.bin). Banks 1..n are the files <dir>/*.BIN (quartet:
// /quartet), in name order, at most kPbMax. Each is an image in the store's
// own format (8 slots of records), made on the computer from the
// controller's own save_fields (tests/make_quartet_banks.cpp), so a slot
// holds what a save on the board would hold; they go to the card with the
// patch, as file-depends, the way dexed's cartridges do. The board never
// writes them: a save over bank b goes to a file of its own,
// /presets/<patch>_<BANK>.bin (a new upload rewrites the shipped bank, never
// a save: no patch has a file-depend into /presets). Recalling slot k of
// bank b loads built-in k, lays the shipped slot's records over it, then the
// saved slot's: so Device Select + the pad (the save dropped) gives the
// shipped preset back, and an empty shipped slot is built-in k.
//
// The store (g_pstore) always serves the current bank: switching swaps its
// image, name, save count and state with the bank's (pb_select). The writer
// thread reads the image and the name only while a change is pending, and it
// sets written = want only after the write: so with want == written no write
// is under way, and none starts before the DSP thread's next change, which
// comes after the swap. pb_select runs only then (pb_idle); the controller
// defers a switch asked for while a save is being written (about 80 ms).
// The save count travels with its bank: each file keeps its own (the loader
// picks the copy with more saves after an interrupted save).
//
// Loading: a thread of the patch (lib/preset_banks_board.h) fills bank
// count+1, then a compiler barrier, then the count; the DSP thread reads
// banks up to count only, so it never sees one half loaded. Single core: no
// hardware reordering to fear (as lib/dexed_library.h).
//
// Header-only, C++11, host-testable (the card is preset_store.h's Fs).
#ifndef PRESET_BANKS_H
#define PRESET_BANKS_H

#include "preset_store.h"

namespace freak {

// 8 banks of 8 presets: 33 KB of SDRAM for the images (2 x 2064 B a bank).
// A choice: one bank is in use; more costs only SDRAM.
const int kPbMax = 8;
const int kPbStoreName = 21;  // ps_path takes names of at most 20 characters
enum { PB_WAIT, PB_LOADING, PB_DONE };
enum { PB_OK, PB_NO_STORE, PB_NO_DIR, PB_NO_MEM };

struct PbBank {
    char name[13];               // the shipped file's short name, without ".BIN"
    char store[kPbStoreName];    // its saves: /presets/<store>.bin
    uint8_t *ship;               // the shipped image (adopted: this build's slot size)
    uint8_t *over;               // the saves' image (the store's while current)
    uint8_t state;               // the store state of its saves (PS_READY, PS_READONLY)
    uint32_t saves;              // its saves' count
};

struct PresetBanks {
    PbBank bank[kPbMax + 1];     // 0: the built-ins; its fields are kept only while another bank is current
    volatile int count;          // banks loaded beyond bank 0
    int cur;                     // the bank the store serves
    volatile uint8_t state;      // PB_*
    uint8_t status, found, failed, toolong;
    uint32_t ms;
    volatile bool go;            // set by the first DSP tick
};
static PresetBanks g_pbanks;  // one per patch
inline PresetBanks &pbanks() { return g_pbanks; }

// Nothing loaded, bank 0 current (the patch's init, and the tests).
PS_COLD(pb_init) inline void pb_init(PresetBanks &b) {
    memset(&b, 0, sizeof b);
    b.state = PB_DONE;
    b.status = PB_NO_STORE;
}

// The writer has written every change: a switch is safe.
PS_INLINE bool pb_idle() { return g_pstore.want == g_pstore.written; }

// Make bank i the store's (0 <= i <= count, with pb_idle()). The current
// bank's fields go back to its entry first.
PS_COLD(pb_select) inline bool pb_select(int i) {
    PresetBanks &b = g_pbanks;
    if (i == b.cur) return true;
    if (i < 0 || i > b.count || !pb_idle()) return false;
    PbBank &o = b.bank[b.cur];
    PresetStore &s = g_pstore;
    o.over = s.image;
    o.state = s.state;
    o.saves = s.saves;
    if (b.cur == 0) {  // bank 0's name is the patch's, kept as a pointer elsewhere: copy it
        int n = 0;
        for (; s.name && s.name[n] && n < kPbStoreName - 1; n++) o.store[n] = s.name[n];
        o.store[n] = 0;
    }
    const PbBank &t = b.bank[i];
    __asm__ volatile("" ::: "memory");
    s.image = t.over;
    s.name = t.store;
    s.saves = t.saves;
    s.state = t.state;
    __asm__ volatile("" ::: "memory");
    b.cur = i;
    return true;
}

// The shipped records of slot k in the current bank, if it has any.
PS_COLD(pb_shipped) inline bool pb_shipped(int k, PsReader &r) {
    const PresetBanks &b = g_pbanks;
    if (b.cur <= 0 || b.cur > b.count || k < 0 || k >= kPsSlots) return false;
    const uint8_t *s = b.bank[b.cur].ship + kPsHeader + (uint32_t)k * kPsSlotBytes;
    const uint32_t used = ps_get16(s);
    if (used == 0) return false;
    r.rec = s + 2;
    r.used = used;
    return true;
}

// The display name of bank i ("" for bank 0).
inline const char *pb_name(int i) {
    const PresetBanks &b = g_pbanks;
    return (i > 0 && i <= b.count) ? b.bank[i].name : "";
}

// Load one shipped bank, <dir>/<file> (file: a short name, "SET1.BIN"),
// into the next entry, with its saves (/presets/<patch>_<base>.bin), and
// publish it. ship, over: kPsImageBytes each, this entry's own; a, c: two
// buffers of kPsImageBytes. False (nothing published) if the file is not a
// valid bank of this format, or the names are too long.
template <class Fs>
PS_INLINE bool pb_load_bank(Fs &fs, const char *dir, const char *file, const char *patch, uint8_t *ship, uint8_t *over,
                            uint8_t *a, uint8_t *c) {
    PresetBanks &b = g_pbanks;
    if (b.count >= kPbMax) return false;
    PbBank &e = b.bank[b.count + 1];
    char path[48];
    int n = 0, base = 0;
    for (const char *p = dir; *p && n < 30; p++) path[n++] = *p;
    path[n++] = '/';
    for (const char *p = file; *p && base < 12; p++, base++) path[n++] = *p;
    path[n] = 0;
    int stem = 0;  // the name without its extension
    while (stem < base && file[stem] != '.') stem++;
    int pl = 0;
    while (patch[pl]) pl++;
    if (stem == 0 || pl + 1 + stem > kPbStoreName - 1) { b.toolong++; return false; }
    uint32_t got = 0;
    if (fs.read(path, a, kPsImageBytes, &got) != PS_OK || ps_validate(a, got) != PSV_OK) return false;
    ps_adopt(a, ship);
    for (int i = 0; i < stem; i++) e.name[i] = file[i];
    e.name[stem] = 0;
    for (int i = 0; i < pl; i++) e.store[i] = patch[i];
    e.store[pl] = '_';
    for (int i = 0; i < stem; i++) e.store[pl + 1 + i] = file[i];
    e.store[pl + 1 + stem] = 0;
    e.state = (uint8_t)ps_load(fs, e.store, over, a, c);
    e.saves = ps_get32(over + 8);
    e.ship = ship;
    e.over = over;
    __asm__ volatile("" ::: "memory");  // the bank before the count
    b.count = b.count + 1;
    return true;
}

}  // namespace freak

#endif
