// preset_store.h: saved presets, every patch on the SD card but dexed
// (Nuno, 2026-12-07: "just to replace some of the present presets by
// tweaked ones, if I like one that I want to keep for a song").
//
// The gesture, in every patch: hold Device Lock (ch 16 CC 52) and strike a
// preset pad: the panel as it is now becomes that preset, kept on the card.
// Device Select (CC 51) + a preset pad gives the slot its built-in preset
// back. groove has no preset pads: Device Lock / Select + NEXT PRESET act on
// the current synth preset. A press arms the gesture until its release, or
// for 3 s if no release comes (assumed: the Launchkey sends one, as the
// buttons right of the pads do; not yet logged for CC 51/52); a strike
// consumes it.
//
// What a save holds: what a preset sets, as the panel has it now (each
// controller's save_fields / recall_fields, the inverse of each other).
// Recalling slot k: the built-in preset k is loaded, then the saved values
// are laid over it. Values are records [tag, length, bytes] (little-endian,
// as host and board are), so a later version of a patch still reads an
// older save: a control the save lacks keeps its built-in value, a record
// whose tag is unknown or whose length differs is skipped, and every value
// is range-checked before use (a file can never index out of a table).
// Rule for later changes: a control whose meaning or range changes gets a
// new tag; tags are never reused.
//
// The file /presets/<patch>.bin is the image below, byte for byte. It lives
// outside the patch folders, which "Upload to SD Card" writes, and no patch
// lists a file there as a file-depend, so uploading a patch again keeps the
// saves (the patcher deletes on the card only a failed upload's own target
// and what its file manager is told to delete: SCmdUploadFile,
// FileManagerFrame in Ksoloti.jar's sources). Loading never writes it.
//
// A save (ps_write) writes /presets/<patch>.new whole, reads it back and
// compares, deletes the .bin, renames the .new. Interrupted at any point
// (power cut, a patch switch cannot: the patch waits for the writer), one
// valid file remains with every completed save in it: before the .new is
// complete the old .bin is untouched (and the .new fails its checksum);
// after the read-back both are valid until the rename, and the loader takes
// the one with more saves (the .new: its count is one higher). Assumed:
// FatFs and the card keep the old file's clusters intact while another file
// is written (FAT has no journal; a power cut inside a FAT update can still
// lose clusters, which the checksum then reports as an invalid file).
//
// Threads: the controller changes the image (ps_save, ps_clear) on one
// thread only, the DSP thread (controllers that handle MIDI in the MIDI
// threads defer it to their tick); the writer thread copies it under a
// sequence lock (ps_snapshot). Both run on one core, so compiler barriers
// suffice: the writer runs only while the DSP thread is not running.
//
// Header-only, C++11, host-testable: the card is a template parameter (the
// board's FatFs adapter is in preset_board.h, the tests have a fake).
#ifndef PRESET_STORE_H
#define PRESET_STORE_H

#include <stdint.h>
#include <string.h>

#include "freak_dsp.h"

// Cold code: for size, out of line, on the board in SRAM3 (groove's and
// freak's SRAM1 are nearly full), each function in a section of its own:
// GCC 9 refuses functions of different linkage kinds (an in-class member, a
// namespace inline function, a static one) in one named section ("section
// type conflict", tried), and ramlink_axoloti.ld gathers .sram3.* too.
// GCC 9 also drops the section of a template's instantiation (ps_load went
// to SRAM1, seen in the map), and leaves small helpers out of line in
// SRAM1: so the templates and helpers are PS_INLINE, and are called only
// from PS_COLD functions, into which they are inlined (a controller saves
// through its own PS_COLD save_slot, preset_board.h loads and writes from
// PS_COLD members).
#if defined(__arm__)
#define PS_COLD(n) __attribute__((noinline, optimize("Os"), section(".sram3.ps." #n)))
#else
#define PS_COLD(n) __attribute__((noinline, optimize("Os")))
#endif
#if defined(__arm__)
#define PS_STR(n) __attribute__((section(".sram3.ps.str." #n)))
#else
#define PS_STR(n)
#endif
#define PS_INLINE __attribute__((always_inline)) inline

namespace freak {

// ---- the image
// header (16 bytes): 'A' 'X' 'P' 'S', version, slots, slot bytes (u16),
// saves (u32, +1 per write), checksum (u32, FNV-1a over everything else);
// then kPsSlots slots of kPsSlotBytes: used bytes (u16, 0 = the built-in),
// then records [tag u8, length u8, bytes].
// A patch may set other sizes before the include (chop_ctl.h does); its files
// then have them, and a file of another number of slots is refused.
#ifndef PS_SLOTS
#define PS_SLOTS 8
#endif
#ifndef PS_SLOT_BYTES
#define PS_SLOT_BYTES 256
#endif
const int kPsSlots = PS_SLOTS;  // at most 16 (preset_board.h's list)
const uint32_t kPsHeader = 16;
const uint32_t kPsSlotBytes = PS_SLOT_BYTES;  // each controller's test checks that its records fit
const uint32_t kPsImageBytes = kPsHeader + kPsSlots * kPsSlotBytes;  // 2064
const uint8_t kPsVersion = 1;

PS_INLINE uint32_t ps_get16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
PS_INLINE uint32_t ps_get32(const uint8_t *p) { return ps_get16(p) | ps_get16(p + 2) << 16; }
PS_INLINE void ps_put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
PS_INLINE void ps_put32(uint8_t *p, uint32_t v) { ps_put16(p, v); ps_put16(p + 2, v >> 16); }

PS_COLD(ps_checksum) inline uint32_t ps_checksum(const uint8_t *img, uint32_t n) {
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < n; i++)
        if (i < 12 || i >= 16) h = (h ^ img[i]) * 16777619u;
    return h;
}

PS_COLD(ps_empty) inline void ps_empty(uint8_t *img, uint32_t saves) {
    memset(img, 0, kPsImageBytes);
    img[0] = 'A'; img[1] = 'X'; img[2] = 'P'; img[3] = 'S';
    img[4] = kPsVersion;
    img[5] = (uint8_t)kPsSlots;
    ps_put16(img + 6, kPsSlotBytes);
    ps_put32(img + 8, saves);
}

// The records of one slot, used bytes long, are a chain that ends exactly.
PS_COLD(ps_chain_ok) inline bool ps_chain_ok(const uint8_t *rec, uint32_t used) {
    uint32_t i = 0;
    while (i < used) {
        if (i + 2 > used) return false;
        i += 2 + (uint32_t)rec[i + 1];
    }
    return i == used;
}

// A file's bytes: PSV_OK (then ps_adopt), PSV_BAD (not ours, short, a bad
// checksum or a broken slot), PSV_NEWER (a later format: never overwritten).
enum { PSV_OK, PSV_BAD, PSV_NEWER };
PS_COLD(ps_validate) inline int ps_validate(const uint8_t *f, uint32_t n) {
    if (n < kPsHeader || f[0] != 'A' || f[1] != 'X' || f[2] != 'P' || f[3] != 'S') return PSV_BAD;
    if (f[4] > kPsVersion) return PSV_NEWER;
    if (f[4] != kPsVersion || f[5] != kPsSlots) return PSV_BAD;
    const uint32_t sb = ps_get16(f + 6);
    if (sb < 2 || n != kPsHeader + kPsSlots * sb) return PSV_BAD;
    if (ps_checksum(f, n) != ps_get32(f + 12)) return PSV_BAD;
    for (int k = 0; k < kPsSlots; k++) {
        const uint8_t *s = f + kPsHeader + (uint32_t)k * sb;
        const uint32_t used = ps_get16(s);
        if (used > sb - 2 || !ps_chain_ok(s + 2, used)) return PSV_BAD;
    }
    return PSV_OK;
}

// A valid file into the image, in this build's slot size (a slot whose
// records do not fit is dropped: possible only if kPsSlotBytes shrank).
PS_COLD(ps_adopt) inline void ps_adopt(const uint8_t *f, uint8_t *img) {
    ps_empty(img, ps_get32(f + 8));
    const uint32_t sb = ps_get16(f + 6);
    for (int k = 0; k < kPsSlots; k++) {
        const uint8_t *s = f + kPsHeader + (uint32_t)k * sb;
        const uint32_t used = ps_get16(s);
        if (used > kPsSlotBytes - 2) continue;
        uint8_t *d = img + kPsHeader + (uint32_t)k * kPsSlotBytes;
        memcpy(d, s, 2 + used);
    }
}

// ---- records
struct PsWriter {
    uint8_t *p;     // 0: count only
    uint32_t room;
    bool ok;
    PS_INLINE void raw(uint8_t tag, const void *v, uint32_t n) {
        if (!ok || n > 255 || n + 2 > room) { ok = false; return; }
        if (p) {
            p[0] = tag;
            p[1] = (uint8_t)n;
            memcpy(p + 2, v, n);
            p += n + 2;
        }
        room -= n + 2;
    }
    PS_INLINE void u8(uint8_t tag, int v) { const uint8_t b = (uint8_t)v; raw(tag, &b, 1); }
};

struct PsReader {
    const uint8_t *rec;
    uint32_t used;
    // The value of tag if its length is n, else 0 (absent, or another shape).
    PS_COLD(find) const uint8_t *find(uint8_t tag, uint32_t n) const {
        uint32_t i = 0;
        while (i + 2 <= used) {
            const uint32_t len = rec[i + 1];
            if (i + 2 + len > used) return 0;
            if (rec[i] == tag) return len == n ? rec + i + 2 : 0;
            i += 2 + len;
        }
        return 0;
    }
    // 0 <= v < lim
    template <class T> PS_INLINE bool u8(uint8_t tag, T &dst, int lim) const {
        const uint8_t *v = find(tag, 1);
        if (!v || (int)*v >= lim) return false;
        dst = (T)*v;
        return true;
    }
    // lo <= v <= hi, stored as a signed byte
    template <class T> PS_INLINE bool s8(uint8_t tag, T &dst, int lo, int hi) const {
        const uint8_t *v = find(tag, 1);
        if (!v) return false;
        const int x = (int)(int8_t)*v;
        if (x < lo || x > hi) return false;
        dst = (T)x;
        return true;
    }
    PS_INLINE bool flag(uint8_t tag, bool &dst) const {
        const uint8_t *v = find(tag, 1);
        if (!v || *v > 1) return false;
        dst = *v != 0;
        return true;
    }
    // n bytes, each < lim (all or nothing)
    PS_COLD(bytes) bool bytes(uint8_t tag, uint8_t *dst, uint32_t n, int lim) const {
        const uint8_t *v = find(tag, n);
        if (!v) return false;
        for (uint32_t i = 0; i < n; i++)
            if ((int)v[i] >= lim) return false;
        memcpy(dst, v, n);
        return true;
    }
    // n bytes, any values (seeds, bit masks)
    PS_INLINE bool raw(uint8_t tag, void *dst, uint32_t n) const {
        const uint8_t *v = find(tag, n);
        if (!v) return false;
        memcpy(dst, v, n);
        return true;
    }
};

// ---- the store, shared by the controller and the writer thread
enum { PS_ABSENT, PS_READY, PS_READONLY };  // no store (no card, a bench, the host); saving; loaded nothing, saving off
struct PresetStore {
    uint8_t *image;             // kPsImageBytes; 0 while absent
    const char *name;           // /presets/<name>.bin
    volatile uint8_t state;
    volatile uint32_t seq;      // odd while the controller changes the image
    volatile uint32_t want;     // changes made (ps_save, ps_clear)
    volatile uint32_t written;  // the changes on the card
    volatile uint32_t saves;    // file writes, the header's count
    volatile uint32_t failures;
    volatile int32_t last_err;  // the step and FatFs result of the last failure (ps_write)
    volatile int8_t last_slot;  // what the last change did, for the log: slot,
    volatile int8_t last_op;    //   and PSG_SAVE or PSG_RESTORE
};
static PresetStore g_pstore;
inline PresetStore &pstore() { return g_pstore; }

PS_INLINE uint8_t *ps_slot(int k) { return g_pstore.image + kPsHeader + (uint32_t)k * kPsSlotBytes; }
PS_INLINE bool ps_saved(int k) {
    return g_pstore.state == PS_READY && g_pstore.image && k >= 0 && k < kPsSlots && ps_get16(ps_slot(k)) > 0;
}
PS_INLINE PsReader ps_reader(int k) {
    const uint8_t *s = ps_slot(k);
    PsReader r = {s + 2, ps_get16(s)};
    return r;
}

// ---- the gesture
enum { PSG_NONE, PSG_SAVE, PSG_RESTORE };
const uint32_t kPsArmTicks = 9000;  // 3 s at the control rate (kControlRate 3000 Hz)
struct PsGesture {
    uint8_t mode;
    uint32_t since;
    void init() { mode = PSG_NONE; since = 0; }
    // ch 16 CC 51 (Device Select) / 52 (Device Lock), any value; false for other CCs
    bool cc(uint8_t d1, uint8_t d2, uint32_t now) {
        if (d1 != 51 && d1 != 52) return false;
        const uint8_t m = d1 == 52 ? PSG_SAVE : PSG_RESTORE;
        if (d2 > 0) { mode = m; since = now; }
        else if (mode == m) mode = PSG_NONE;
        return true;
    }
    // At a preset pad: the armed gesture, consumed.
    PS_INLINE int take(uint32_t now) {
        const int m = (mode != PSG_NONE && now - since <= kPsArmTicks) ? (int)mode : (int)PSG_NONE;
        mode = PSG_NONE;
        return m;
    }
};

// ---- changes to the image (the DSP thread)
PS_INLINE void ps_begin() {
    g_pstore.seq = g_pstore.seq + 1;
    __asm__ volatile("" ::: "memory");
}
PS_INLINE void ps_end(int k, int op) {
    __asm__ volatile("" ::: "memory");
    g_pstore.seq = g_pstore.seq + 1;
    g_pstore.last_slot = (int8_t)k;
    g_pstore.last_op = (int8_t)op;
    g_pstore.want = g_pstore.want + 1;
}
// The controller's panel into slot k (c.save_fields). False, and nothing
// changed, without a store or if the records do not fit (the tests check
// that every controller's fit).
template <class C> PS_INLINE bool ps_save(const C &c, int k) {
    if (g_pstore.state != PS_READY || !g_pstore.image || k < 0 || k >= kPsSlots) return false;
    PsWriter n = {0, kPsSlotBytes - 2, true};  // count first: a save that does not fit keeps the old one
    c.save_fields(n);
    if (!n.ok) return false;
    uint8_t *s = ps_slot(k);
    ps_begin();
    PsWriter w = {s + 2, kPsSlotBytes - 2, true};
    c.save_fields(w);
    ps_put16(s, kPsSlotBytes - 2 - w.room);
    memset(w.p, 0, w.room);  // the rest zero: the file depends on the records only
    ps_end(k, PSG_SAVE);
    return true;
}
// Slot k back to its built-in; false if it was not saved.
PS_COLD(ps_clear) inline bool ps_clear(int k) {
    if (!ps_saved(k)) return false;
    ps_begin();
    memset(ps_slot(k), 0, kPsSlotBytes);
    ps_end(k, PSG_RESTORE);
    return true;
}

// ---- the writer's side
// A consistent copy of the image (the sequence lock). The writer runs below
// the DSP thread, which can preempt its copy with a change: seq then differs
// after the copy, and it copies again. An odd seq (a change in progress)
// cannot be seen while only a higher-priority thread changes the image;
// wait() covers it anyway.
template <class Wait> PS_INLINE void ps_snapshot(uint8_t *stage, Wait wait) {
    for (;;) {
        const uint32_t q = g_pstore.seq;
        __asm__ volatile("" ::: "memory");
        if (q & 1) { wait(); continue; }
        memcpy(stage, g_pstore.image, kPsImageBytes);
        __asm__ volatile("" ::: "memory");
        if (g_pstore.seq == q) return;
    }
}
// The copy's header for the card: one more save, the checksum.
PS_COLD(ps_seal) inline void ps_seal(uint8_t *stage, uint32_t saves) {
    ps_put32(stage + 8, saves);
    ps_put32(stage + 12, ps_checksum(stage, kPsImageBytes));
}

// ---- the card, through Fs:
//   int read(const char *path, uint8_t *buf, uint32_t max, uint32_t *got)
//       PS_OK (got = the file's size), PS_NOFILE, PS_TOOBIG, or PS_ERR
//   int write(const char *path, const uint8_t *buf, uint32_t n)   PS_OK or PS_ERR (whole file, closed)
//   int unlink(const char *path)   PS_OK, PS_NOFILE or PS_ERR
//   int rename(const char *from, const char *to)   PS_OK or PS_ERR
//   int mkdir(const char *path)   PS_OK, PS_EXISTS or PS_ERR
enum { PS_OK, PS_NOFILE, PS_EXISTS, PS_TOOBIG, PS_ERR };

// /presets/<name><ext>; name at most 20 characters.
PS_STR(dir) static const char kPsDir[] = "/presets";  // in SRAM3 (strings in .rodata cost SRAM1)
PS_STR(bin) static const char kPsBin[] = ".bin";
PS_STR(new) static const char kPsNew[] = ".new";
PS_INLINE void ps_path(char *out, const char *name, const char *ext) {
    int n = 0;  // loops, not strcat: newlib's string functions would be linked into SRAM1
    for (const char *p = kPsDir; *p; p++) out[n++] = *p;
    out[n++] = '/';
    for (int i = 0; i < 20 && name[i]; i++) out[n++] = name[i];
    for (const char *p = ext; *p; p++) out[n++] = *p;
    out[n] = 0;
}

// Loading at the patch's start: the valid file with the most saves, .bin or
// .new (an interrupted save). PS_READY with it, or empty if there is none
// and nothing failed to read; PS_READONLY (empty, saving off) if a file
// could not be read or has a later format, so a file this build cannot
// read is never replaced. a, b: two buffers of kPsImageBytes.
template <class Fs> PS_INLINE int ps_load(Fs &fs, const char *name, uint8_t *image, uint8_t *a, uint8_t *b) {
    char path[40];
    uint32_t na = 0, nb = 0;
    ps_path(path, name, kPsBin);
    const int ra = fs.read(path, a, kPsImageBytes, &na);
    ps_path(path, name, kPsNew);
    const int rb = fs.read(path, b, kPsImageBytes, &nb);
    const int va = ra == PS_OK ? ps_validate(a, na) : (ra == PS_TOOBIG ? PSV_BAD : -1);
    const int vb = rb == PS_OK ? ps_validate(b, nb) : (rb == PS_TOOBIG ? PSV_BAD : -1);
    if (va == PSV_NEWER || vb == PSV_NEWER) { ps_empty(image, 0); return PS_READONLY; }
    const uint8_t *pick = 0;
    if (va == PSV_OK) pick = a;
    if (vb == PSV_OK && (!pick || ps_get32(b + 8) > ps_get32(a + 8))) pick = b;
    if (pick) { ps_adopt(pick, image); return PS_READY; }
    ps_empty(image, 0);
    return (ra == PS_ERR || rb == PS_ERR) ? PS_READONLY : PS_READY;
}

// One save: stage (sealed) to the card, then checked. PS_OK, or the failing
// step x 16 + the Fs result (steps 1 mkdir, 2 write, 3 read back, 4 compare,
// 5 unlink, 6 rename). *dir_ok caches the folder for the session.
template <class Fs> PS_INLINE int ps_write(Fs &fs, const char *name, const uint8_t *stage, uint8_t *check, bool *dir_ok) {
    char pnew[40], pbin[40];
    ps_path(pnew, name, kPsNew);
    ps_path(pbin, name, kPsBin);
    int r;
    if (!*dir_ok) {
        r = fs.mkdir(kPsDir);
        if (r != PS_OK && r != PS_EXISTS) return 16 + r;
        *dir_ok = true;
    }
    r = fs.write(pnew, stage, kPsImageBytes);
    if (r != PS_OK) return 32 + r;
    uint32_t got = 0;
    r = fs.read(pnew, check, kPsImageBytes, &got);
    if (r != PS_OK) return 48 + r;
    if (got != kPsImageBytes) return 64 + PS_ERR;
    for (uint32_t i = 0; i < kPsImageBytes; i++)  // a loop, not memcmp: newlib's would be linked into SRAM1
        if (stage[i] != check[i]) return 64 + PS_ERR;
    r = fs.unlink(pbin);
    if (r != PS_OK && r != PS_NOFILE) return 80 + r;
    r = fs.rename(pnew, pbin);
    if (r != PS_OK) return 96 + r;
    return PS_OK;
}

}  // namespace freak

#endif
