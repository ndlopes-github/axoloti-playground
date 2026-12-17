// patch_switch.h: switch between the patches on the SD card from the
// Launchkey, without touching the firmware. Every patch on the card carries
// one objects/patch_switch.axo.
//
// Sixteen slots (Nuno, 2026-12-05: "the loading of 16 patches thru the
// custom mode 1 for pads"): 1 quartet, 2 raw, 3 dexed, 4 groove, 5 freak,
// 6 grains, 7 aeolian, 8 westcoast (Nuno's order, 2026-12-03; before:
// freak, grains, groove, dexed, aeolian, raw, quartet, westcoast; dexed
// replaced soliton on 2026-12-02), 9 pads, 10 strings, 11 duo, 12 soliton
// (back), 13 dream, 14 plate, 15 howl, 16 colony (prism until 2026-12-05;
// a free slot, or a patch
// missing from the card, is logged and ignored). The card's /slots.txt overrides this table
// (below).
// Gesture: hold both buttons left of the pads and tap a pad: top pad n
// loads slot n (works on the Launchkey, Nuno, 2026-11-13), bottom pad n
// slot 8 + n. The code arms
// on CC 107 held; holding both buttons makes sure it is. Holding one of
// them alone did not switch for Nuno, so the button that sends 107 may be
// the upper one, not the lower one as docs/launchkey49mk3_map.md has it
// (conjecture, not logged; the Programmer's Reference figure also puts 107
// on the lower one). Since 2026-12-01 those buttons do nothing else in any
// patch (the knob pages are the pot modes), so the gesture changes no
// sound. The switch is armed only while CC 107 is held: from its press
// (value > 0) to its release (value 0), and at most kHoldMax after the
// press. So a press of the button alone followed later by a preset pad
// never loads a patch, if the button sends its release (assumed, not
// logged; the cap bounds the armed time either way). (The earlier
// gesture, Device Select + Device Lock, then a pad, is gone: Nuno asked for
// another.)
// Or, in one tap: Pad Custom Mode 1, PATCH (Shift + bottom pad 5; see
// lib/launchkey_ctl.h and docs/launchkey_custom_modes.md): its top row
// sends ch 15 notes, its bottom row ch 14 (lib/patch_pads.h); top pad n
// loads slot n at once, bottom pad n slot 8 + n (Nuno's design, 2026-11-25,
// built 2026-12-01; the bottom row recalled presets until 2026-12-05: the
// presets are on the Drum mode's top pads). Only a note on with velocity > 0
// loads, so the pad's release does nothing.
// Shift + a key was the first idea, but Shift sends no MIDI in standalone
// mode, and while it is held the keys send nothing either (observed
// 2026-11-13).
//
// Loading (objects/patch_switch.axo, on the board): the firmware's
// LoadPatch("/dir/patch.bin"), the same call as the factory patch/load
// object. It stops the running patch and loads the file in the DSP thread.
// A load by file name that fails leaves the board silent (no fallback, unlike
// a load by index), so the object first checks that the file exists with
// f_stat; a missing patch is logged and ignored. "Upload to SD Card" in the
// patcher writes a patch to /<name>/patch.bin, with the files it depends on.
//
// Threads: the MIDI handlers run in threads with 256-byte stacks (USB device
// MIDI, serial MIDI), and FatFs puts a 512-byte long-file-name buffer on the
// stack (_USE_LFN 2): f_stat in a MIDI handler hung the board. So the
// handler only runs PatchSwitch::midi (arithmetic) and posts the slot; the
// object's k-rate code (the DSP thread, 7.3 KB of stack) does the f_stat,
// the log and LoadPatch.
//
// The slot list on the card (Nuno, 2026-12-05: "do the slot list on the
// card"): /slots.txt, written by every patch's Upload to SD Card or Live
// (a file-depends of objects/patch_switch.axo; the repo copy is
// patches/slots.txt). At a switch, the k-rate code reads it and loads
// /<name>/patch.bin for the slot asked for; without the file, the compiled
// table kSwitchSlots decides. So a new patch later means editing slots.txt
// and uploading that patch, not every patch again. The format, one line
// per slot, 1-16 in order:
//   quartet_v1          a folder: the slot loads /quartet_v1/patch.bin
//   -                   a free slot (so is an empty or blank line)
//   # a comment         not a slot; text after a name's "#" is a comment too
// A name has 1-31 characters from A-Z a-z 0-9 _ -. A line with anything else
// keeps its slot free (the slots after it keep their numbers) and is
// counted for the log; lines after the sixteenth slot are counted and
// ignored. CR LF line ends work. Only the first kSlotFileMax bytes are
// read. SlotLookup parses as the file streams in, keeping one line, so it
// needs no buffer for the file and no allocation.
// The reads: FatFs is built with _FS_TINY, so a read shorter than a sector
// is copied from the file system's sector window; the DSP thread's stack is
// in CCM, which the SD card's DMA cannot reach, so the object reads in
// chunks of kSlotChunk (< 512) bytes into a stack buffer.
//
// Header-only, C++11, PODs; the logic is tested on the host.
#ifndef PATCH_SWITCH_H
#define PATCH_SWITCH_H

#include <stdint.h>

#include "patch_pads.h"

namespace freak {

// Slots: top pads left to right (1-8), then bottom pads (9-16); 0 = free.
static const char *const kSwitchSlots[] = {
    // 1-4 analog emulations, 5-8 digital (Nuno, 2026-12-16)
    "/quartet_v1/patch.bin", "/raw_v1/patch.bin", "/duo_v1/patch.bin", "/strings_v1/patch.bin",
    "/dexed_v1/patch.bin", "/freak_v1/patch.bin", "/pads_v1/patch.bin", "/grains_v1/patch.bin",
    // 9-12 experimental, dreamy, drony; 13-16 grooveboxes (grit took 15 from
    // soliton, 2026-12-17; plate holds 16 until the second new groovebox)
    "/westcoast_v1/patch.bin", "/howl_v1/patch.bin", "/dream_v1/patch.bin", "/aeolian_v1/patch.bin",
    "/groove_v1/patch.bin", "/colony_v1/patch.bin", "/grit_v1/patch.bin", "/plate_v1/patch.bin",
};
const int kNumSwitchSlots = sizeof(kSwitchSlots) / sizeof(kSwitchSlots[0]);
const int kNumSlotsMax = 16;  // slots in /slots.txt (top and bottom pads)
const uint8_t kSwitchButton = 107;  // a button left of the pads (ch 16); see above
const uint8_t kSwitchChannel = kPatchPadChannel;    // PATCH pad mode, top row: ch 15 (0-based 14), slots 1-8
const uint8_t kSwitchChannel2 = kPatchPadChannel2;  // bottom row: ch 14 (0-based 13), slots 9-16

// ---- the slot list on the card (see above)
const int kSlotNameMax = 31;     // characters in a folder name
const int kSlotFileMax = 4096;   // bytes of /slots.txt read
const int kSlotChunk = 128;      // bytes per read (less than a sector)
const int kSlotPathMax = 1 + kSlotNameMax + 10 + 1;  // "/" name "/patch.bin" NUL
enum { SLOT_NAME, SLOT_FREE };

inline bool slot_name_char(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
}

// Run once per switch, so compiled for size and, on the board, placed in
// SRAM3 (SLOT_CODE): SRAM1 holds 44 KB and groove's code fills 43.4 KB of
// it. At -O3 in SRAM1 the parser and the reader took 1.3 KB, at -Os 0.9 KB.
// The patch's SRAM3 part goes to the card as patch.bin_sram3 (the patcher's
// Upload to SD Card) and the firmware's sdcard_loadPatch1 loads it with
// patch.bin.
#if defined(__arm__)
#define SLOT_CODE __attribute__((noinline, section(".sram3")))
#else
#define SLOT_CODE
#endif
#pragma GCC push_options
#pragma GCC optimize("Os")
// Finds one slot's folder in a slot list streamed in pieces.
//   begin(slot); feed(piece, n) ...; finish(path)
// finish returns SLOT_NAME (path = "/<name>/patch.bin") or SLOT_FREE (a
// free, blank, missing or bad line). bad: lines with a bad name or past the
// sixteenth slot, anywhere in the file; first_bad: the first one's line
// number (1-based), 0 = none.
struct SlotLookup {
    int want;            // slot asked for, 0-based
    int slot;            // slot lines seen so far
    int line;            // lines seen so far
    int len;             // characters kept of the current line (before a #)
    bool comment;        // a # seen on this line
    bool over;           // the line is longer than a name can be
    char cur[kSlotNameMax + 2];  // the current line's text before any #
    int result;
    char name[kSlotNameMax + 1];
    int bad, first_bad;

    void begin(int w) {
        want = w; slot = 0; line = 0; len = 0; comment = false; over = false;
        result = SLOT_FREE; name[0] = 0; bad = 0; first_bad = 0;
    }
    void mark_bad() { bad++; if (!first_bad) first_bad = line; }
    // The end of a line: trim, then decide what it is.
    SLOT_CODE void end_line() {
        line++;
        int a = 0, b = len;
        while (a < b && (cur[a] == ' ' || cur[a] == '\t')) a++;
        while (b > a && (cur[b - 1] == ' ' || cur[b - 1] == '\t')) b--;
        const bool empty = a == b && !over;
        if (empty && comment) { len = 0; comment = false; over = false; return; }  // a comment line
        const int s = slot++;
        if (s >= kNumSlotsMax) { mark_bad(); len = 0; comment = false; over = false; return; }
        int kind = SLOT_FREE;
        if (!empty && !(b - a == 1 && cur[a] == '-')) {
            bool ok = !over && b - a <= kSlotNameMax;
            for (int i = a; ok && i < b; i++) ok = slot_name_char(cur[i]);
            if (ok) kind = SLOT_NAME;
            else mark_bad();
        }
        if (s == want) {
            result = kind;
            if (kind == SLOT_NAME) {
                for (int i = a; i < b; i++) name[i - a] = cur[i];
                name[b - a] = 0;
            }
        }
        len = 0; comment = false; over = false;
    }
    SLOT_CODE void feed(const char *p, int n) {
        for (int i = 0; i < n; i++) {
            const char c = p[i];
            if (c == '\n') { end_line(); continue; }
            if (c == '\r' || comment) continue;  // CR of a CR LF; the rest of a comment
            if (c == '#') { comment = true; continue; }
            if (len < kSlotNameMax + 2) cur[len++] = c;
            else over = true;
        }
    }
    SLOT_CODE int finish(char *path) {
        if (len > 0 || comment || over) end_line();  // a last line without its newline
        path[0] = 0;
        if (result != SLOT_NAME) return SLOT_FREE;
        int k = 0;
        path[k++] = '/';
        for (int i = 0; name[i]; i++) path[k++] = name[i];
        const char *tail = "/patch.bin";
        for (int i = 0; tail[i]; i++) path[k++] = tail[i];
        path[k] = 0;
        return SLOT_NAME;
    }
};
#pragma GCC pop_options

// What a switch loads: r from reading /slots.txt (1 = path holds the slot's
// patch, 0 = the file keeps the slot free, -1 = no file: the compiled table
// decides). 0 = nothing (the slot is free).
inline const char *slot_choice(int r, const char *path, int s) {
    return r > 0 ? path : (r == 0 || s < 0 || s >= kNumSwitchSlots ? 0 : kSwitchSlots[s]);
}

struct PatchSwitch {
    static const uint32_t kHoldMax = 9000;  // 3 s of control ticks (3 kHz)
    uint32_t t;            // control ticks (written by the DSP thread only)
    uint32_t held_since;   // press of the button, 0 = not held

    void init() { t = 1; held_since = 0; }
    void tick() { t++; }

    // Raw MIDI. Returns the slot to load (0-based; it may be free: the
    // caller checks kSwitchSlots), or -1.
    int midi(uint8_t status, uint8_t d1, uint8_t d2) {
        const uint8_t type = status & 0xF0, ch = status & 0x0F;
        const int pp = type == 0x90 && d2 > 0 && (ch == kSwitchChannel || ch == kSwitchChannel2) ? patch_pad(d1) : -1;
        if (pp >= 0) {
            const int s = ch == kSwitchChannel ? pp : 8 + pp;  // PATCH pad mode, top / bottom row
            if (s >= kNumSwitchSlots) return -1;
            held_since = 0;
            return s;
        }
        if (type == 0xB0 && ch == 15 && d1 == kSwitchButton) {
            held_since = d2 > 0 ? t : 0;
            return -1;
        }
        if (type == 0x90 && ch == 9 && d2 > 0 && held_since && t - held_since <= kHoldMax) {
            // Drum mode: top row notes 40-43, 48-51 = slots 1-8; bottom row
            // 36-39, 44-47 = slots 9-16
            int pad = -1;
            if (d1 >= 40 && d1 <= 43) pad = d1 - 40;
            else if (d1 >= 48 && d1 <= 51) pad = d1 - 44;
            else if (d1 >= 36 && d1 <= 39) pad = 8 + d1 - 36;
            else if (d1 >= 44 && d1 <= 47) pad = 12 + d1 - 44;
            if (pad < 0 || pad >= kNumSwitchSlots) return -1;
            held_since = 0;  // one load per hold
            return pad;
        }
        return -1;
    }
};

}  // namespace freak

#endif
