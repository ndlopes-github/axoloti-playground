// Host tests for the patch switcher's gesture (lib/patch_switch.h). make test
#include <cstdio>
#include <cstring>
#include <string>

#include "../lib/patch_switch.h"

using namespace freak;

static int failures = 0;
#define CHECK(cond, ...)                                    \
    do {                                                    \
        if (!(cond)) {                                      \
            failures++;                                     \
            std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            std::printf(__VA_ARGS__);                       \
            std::printf("\n");                              \
        }                                                   \
    } while (0)

static PatchSwitch ps;
static int cc16(uint8_t n, uint8_t v) { return ps.midi(0xBF, n, v); }
static int pad(uint8_t note, uint8_t v = 100) { return ps.midi(0x99, note, v); }
static void wait_ms(int ms) { for (int i = 0; i < ms * 3; i++) ps.tick(); }

// The slot list (/slots.txt): look slot s up in text fed in pieces of
// `piece` bytes (0 = all at once), as the object reads it.
struct Look { int r; char path[kSlotPathMax]; int bad, first; };
static Look look(const char *text, int s, int piece = 0) {
    Look o;
    SlotLookup L;
    L.begin(s);
    const int n = (int)std::strlen(text);
    if (piece <= 0) L.feed(text, n);
    else for (int i = 0; i < n; i += piece) L.feed(text + i, n - i < piece ? n - i : piece);
    o.r = L.finish(o.path);
    o.bad = L.bad;
    o.first = L.first_bad;
    return o;
}

static void test_slot_file() {
    // the repo's patches/slots.txt names exactly the compiled table
    {
        FILE *fp = std::fopen("patches/slots.txt", "rb");
        CHECK(fp, "patches/slots.txt missing (run from the repo root)");
        static char text[kSlotFileMax + 1];
        const size_t n = fp ? std::fread(text, 1, kSlotFileMax, fp) : 0;
        if (fp) std::fclose(fp);
        text[n] = 0;
        CHECK(n < (size_t)kSlotFileMax, "patches/slots.txt is longer than the %d bytes read", kSlotFileMax);
        for (int sl = 0; sl < kNumSlotsMax; sl++) {
            const Look o = look(text, sl, kSlotChunk);
            const char *want = kSwitchSlots[sl];
            CHECK(o.bad == 0, "patches/slots.txt: %d bad line(s), first %d", o.bad, o.first);
            CHECK((want == 0 && o.r == SLOT_FREE) || (want && o.r == SLOT_NAME && std::strcmp(o.path, want) == 0),
                  "slot %d: slots.txt says %s, the compiled table %s", sl + 1, o.r == SLOT_NAME ? o.path : "free",
                  want ? want : "free");
        }
    }
    // comments, blank and dash lines, a trailing comment, CR LF, no final newline
    {
        const char *t = "# header\r\n  # indented comment\r\nquartet_v1   # startup\r\n\r\n-\r\n \t \r\nraw-2_v1\t\r\nlast_v1";
        static const char *const want[] = {"/quartet_v1/patch.bin", 0, 0, 0, "/raw-2_v1/patch.bin", "/last_v1/patch.bin", 0};
        for (int piece : {0, 1, 3, 7, 128})
            for (int sl = 0; sl < 7; sl++) {
                const Look o = look(t, sl, piece);
                CHECK(o.bad == 0, "comments file: %d bad", o.bad);
                CHECK((want[sl] == 0 && o.r == SLOT_FREE && o.path[0] == 0) ||
                          (want[sl] && o.r == SLOT_NAME && std::strcmp(o.path, want[sl]) == 0),
                      "comments file, piece %d, slot %d: %s", piece, sl + 1, o.r == SLOT_NAME ? o.path : "free");
            }
    }
    // names: 31 characters pass, 32 do not; bad characters; the slots after a
    // bad line keep their numbers
    {
        char t[256];
        const char *n31 = "abcdefghijklmnopqrstuvwxyz01234";
        std::snprintf(t, sizeof t, "%s\n%sX\nmy patch\na/b\nok_v1\n\xc3\xa9t\xc3\xa9\n..\nend_v1\n", n31, n31);
        Look o = look(t, 0);
        char want[kSlotPathMax];
        std::snprintf(want, sizeof want, "/%s/patch.bin", n31);
        CHECK(o.r == SLOT_NAME && std::strcmp(o.path, want) == 0, "a 31-character name: %s", o.path);
        CHECK(o.bad == 5 && o.first == 2, "bad lines %d (want 5), first %d (want 2)", o.bad, o.first);
        for (int sl : {1, 2, 3, 5, 6}) CHECK(look(t, sl).r == SLOT_FREE, "slot %d (a bad name) is not free", sl + 1);
        o = look(t, 4);
        CHECK(o.r == SLOT_NAME && std::strcmp(o.path, "/ok_v1/patch.bin") == 0, "slot 5 after bad lines: %s", o.path);
        o = look(t, 7);
        CHECK(o.r == SLOT_NAME && std::strcmp(o.path, "/end_v1/patch.bin") == 0, "slot 8: %s", o.path);
        // a very long line (a comment after it does not rescue it)
        std::string longline(300, 'a');
        longline += " # x\nnext_v1\n";
        o = look(longline.c_str(), 0, 5);
        CHECK(o.r == SLOT_FREE && o.bad == 1 && o.first == 1, "a 300-character line: r %d bad %d", o.r, o.bad);
        o = look(longline.c_str(), 1, 5);
        CHECK(o.r == SLOT_NAME && std::strcmp(o.path, "/next_v1/patch.bin") == 0, "the line after it: %s", o.path);
    }
    // more than 16 slot lines: the rest are counted and ignored; fewer: free
    {
        std::string t;
        for (int i = 0; i < 18; i++) t += "p" + std::to_string(i) + "\n";
        const Look o = look(t.c_str(), 15);
        CHECK(o.r == SLOT_NAME && std::strcmp(o.path, "/p15/patch.bin") == 0 && o.bad == 2 && o.first == 17,
              "18 slot lines: slot 16 %s, bad %d first %d", o.path, o.bad, o.first);
        CHECK(look(t.c_str(), 16).r == SLOT_FREE, "a 17th slot was found");
        CHECK(look("a_v1\n", 5).r == SLOT_FREE && look("", 0).r == SLOT_FREE, "slots past the file are not free");
    }
    // what a switch loads: the file's patch, a slot the file keeps free, or
    // without the file (r = -1) the compiled table
    {
        const char *p = "/x_v1/patch.bin";
        CHECK(slot_choice(1, p, 3) == p, "the file's patch");
        CHECK(slot_choice(0, p, 0) == 0, "a slot the file keeps free loaded something");
        for (int sl = 0; sl < kNumSwitchSlots; sl++)
            CHECK(slot_choice(-1, p, sl) == kSwitchSlots[sl], "no file: slot %d is not the compiled one", sl + 1);
        CHECK(slot_choice(-1, p, 16) == 0 && slot_choice(-1, p, -1) == 0, "out-of-range slot");
    }
}

int main() {
    test_slot_file();
    // The slots (Nuno, 2026-12-16): top pads 1-4 analog emulations, 5-8
    // digital; bottom pads 9-12 experimental, dreamy, drony, 13-16
    // grooveboxes (15 grit since 2026-12-17; 16 plate until the second new
    // groovebox);
    // the docs list them so.
    {
        static const char *const want[] = {"quartet", "raw", "duo", "strings",
                                           "dexed", "freak", "pads", "grains",
                                           "westcoast", "howl", "dream", "aeolian", "groove", "colony", "grit", "plate"};
        CHECK(kNumSwitchSlots == 16, "%d slots", kNumSwitchSlots);
        for (int i = 0; i < 16 && i < kNumSwitchSlots; i++) {
            if (!want[i]) {
                CHECK(kSwitchSlots[i] == 0, "slot %d should be free: %s", i + 1, kSwitchSlots[i]);
                continue;
            }
            char path[40];
            std::snprintf(path, sizeof path, "/%s_v1/patch.bin", want[i]);
            CHECK(kSwitchSlots[i] && std::strcmp(kSwitchSlots[i], path) == 0, "slot %d is %s, not %s", i + 1,
                  kSwitchSlots[i] ? kSwitchSlots[i] : "free", path);
        }
    }
    ps.init();
    wait_ms(1000);
    // hold the button, tap pad 2 (note 41): slot 1, raw
    cc16(107, 127);
    wait_ms(300);
    CHECK(pad(41) == 1, "held + pad 2 should load slot 1");
    CHECK(pad(41) == -1, "one load per hold");
    cc16(107, 0);

    // pad 6 (note 49) = slot 5, freak; pad 5 (note 48) = slot 4, dexed
    cc16(107, 127);
    CHECK(pad(49) == 5, "pad 6 = freak");
    cc16(107, 0);
    cc16(107, 127);
    CHECK(pad(48) == 4, "pad 5 = dexed");
    cc16(107, 0);

    // a page change (press and release), then a preset pad: no load
    cc16(107, 127);
    wait_ms(80);
    cc16(107, 0);
    wait_ms(200);
    CHECK(pad(40) == -1, "a preset pad after a page change loaded a patch");

    // held for more than 3 s: no load (a lost release cannot arm for long)
    cc16(107, 127);
    wait_ms(3100);
    CHECK(pad(40) == -1, "loaded after 3 s of holding");
    cc16(107, 0);

    // while held: a pad release does nothing, and the hold stays for a pad;
    // top pads 7, 8 are pads, grains
    cc16(107, 127);
    CHECK(pad(40, 0) == -1, "a pad release loaded a patch");
    CHECK(pad(51) == 7, "pad 8 = grains");
    cc16(107, 127);
    CHECK(pad(50) == 6, "pad 7 = pads");
    cc16(107, 127);
    CHECK(pad(40) == 0, "then pad 1 = quartet");
    cc16(107, 0);

    // held + a bottom pad: slots 9-16 (notes 36-39 = bottom pads 1-4, 44-47 = 5-8)
    {
        static const uint8_t bottom[8] = {36, 37, 38, 39, 44, 45, 46, 47};
        for (int i = 0; i < 8; i++) {
            cc16(107, 127);
            CHECK(pad(bottom[i]) == 8 + i, "held + bottom pad %d should be slot %d", i + 1, 9 + i);
            cc16(107, 0);
        }
        CHECK(pad(36) == -1, "a bottom pad without the button loaded a patch");
        cc16(107, 127);
        CHECK(pad(52) == -1 && pad(35) == -1, "a note outside the pads loaded a patch");
        cc16(107, 0);
    }
    // the other buttons, and the old gesture, do nothing
    cc16(51, 127); cc16(52, 127); cc16(106, 127);
    CHECK(pad(40) == -1, "Device Select + Device Lock no longer arm");
    cc16(51, 0); cc16(52, 0); cc16(106, 0);
    // the button on another channel does not arm
    ps.midi(0xB0, 107, 127);
    CHECK(pad(40) == -1, "CC 107 on channel 1 armed");
    ps.midi(0xB0, 107, 0);

    // The PATCH pads' notes (lib/patch_pads.h, logged 2026-12-02): exactly
    // the white keys 60..72 are pads, in order, and patch_pad_note inverts.
    {
        int pads = 0, last = -1;
        for (int n = 0; n < 128; n++) {
            const int p = patch_pad((uint8_t)n);
            if (p < 0) continue;
            pads++;
            CHECK(p == last + 1, "note %d is pad %d, expected %d", n, p, last + 1);
            CHECK(patch_pad_note(p) == n, "patch_pad_note(%d) = %d, not %d", p, patch_pad_note(p), n);
            last = p;
        }
        CHECK(pads == 8, "%d notes are pads, not 8", pads);
        const uint8_t white[8] = {60, 62, 64, 65, 67, 69, 71, 72};
        for (int i = 0; i < 8; i++) CHECK(patch_pad(white[i]) == i, "note %d is not pad %d", white[i], i + 1);
    }
    // PATCH pad mode: the top row (ch 15) loads at once, no button held
    for (int n = 0; n < 8; n++) CHECK(ps.midi(0x9E, patch_pad_note(n), 90) == n, "PATCH pad %d", n + 1);
    CHECK(ps.midi(0x9E, patch_pad_note(3), 0) == -1 && ps.midi(0x8E, patch_pad_note(3), 0) == -1,
          "a PATCH pad release loaded a patch");
    CHECK(ps.midi(0xAE, patch_pad_note(3), 90) == -1, "PATCH pad pressure loaded a patch");
    CHECK(ps.midi(0x9E, 61, 90) == -1 && ps.midi(0x9E, 3, 90) == -1 && ps.midi(0x9E, 59, 90) == -1 &&
          ps.midi(0x9E, 73, 90) == -1, "a ch 15 note that is not a pad loaded");
    // the bottom row (ch 14) loads slots 9-16 at once (presets until 2026-12-05)
    for (int n = 0; n < 8; n++) CHECK(ps.midi(0x9D, patch_pad_note(n), 90) == 8 + n, "PATCH bottom pad %d", n + 1);
    CHECK(ps.midi(0x9D, patch_pad_note(3), 0) == -1 && ps.midi(0x8D, patch_pad_note(3), 0) == -1 &&
          ps.midi(0xAD, patch_pad_note(3), 90) == -1 && ps.midi(0x9D, 61, 90) == -1,
          "a ch 14 release, pressure or black key loaded a patch");
    CHECK(ps.midi(0x9C, patch_pad_note(2), 90) == -1 && ps.midi(0x99, patch_pad_note(2), 90) == -1,
          "ch 13 or ch 10 (no button held) loaded a patch");
    // the last three: plate, howl, colony (a free slot is returned as asked for;
    // patch_switch.axo logs it and loads nothing: slot_choice below)
    for (int n = 5; n < 8; n++) CHECK(ps.midi(0x9D, patch_pad_note(n), 90) == 8 + n && kSwitchSlots[8 + n],
                                      "PATCH bottom pad %d: slot %d", n + 1, 9 + n);

    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("patch switch: all tests passed\n");
    return 0;
}
