// Host tests for the patch switcher's gesture (lib/patch_switch.h). make test
#include <cstdio>
#include <cstring>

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

int main() {
    // The slots, top pads 1-8 (Nuno's order, 2026-12-03); the docs list them so
    {
        static const char *const want[] = {"quartet", "raw", "dexed", "groove",
                                           "freak", "grains", "aeolian", "westcoast"};
        CHECK(kNumSwitchSlots == 8, "%d slots", kNumSwitchSlots);
        for (int i = 0; i < 8 && i < kNumSwitchSlots; i++) {
            char path[40];
            std::snprintf(path, sizeof path, "/%s_v1/patch.bin", want[i]);
            CHECK(std::strcmp(kSwitchSlots[i], path) == 0, "slot %d is %s, not %s", i + 1, kSwitchSlots[i], path);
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

    // pad 6 (note 49) = slot 5, grains; pad 5 (note 48) = slot 4, freak
    cc16(107, 127);
    CHECK(pad(49) == 5, "pad 6 = grains");
    cc16(107, 0);
    cc16(107, 127);
    CHECK(pad(48) == 4, "pad 5 = freak");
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

    // while held: bottom pads and pad releases
    // do nothing, and the hold stays for a top pad; pads 7, 8 are aeolian, westcoast
    cc16(107, 127);
    CHECK(pad(36) == -1, "bottom pad loaded a patch");
    CHECK(pad(40, 0) == -1, "a pad release loaded a patch");
    CHECK(pad(51) == 7, "pad 8 = westcoast");
    cc16(107, 127);
    CHECK(pad(50) == 6, "pad 7 = aeolian");
    cc16(107, 127);
    CHECK(pad(40) == 0, "then pad 1 = quartet");
    cc16(107, 0);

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
    CHECK(ps.midi(0x9D, patch_pad_note(2), 90) == -1 && ps.midi(0x99, patch_pad_note(2), 90) == -1,
          "ch 14 (presets) or ch 10 loaded a patch");

    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("patch switch: all tests passed\n");
    return 0;
}
