// patch_pads.h: the PATCH pad mode's notes (pad Custom Mode 1).
//
// Nuno wrote the mode in Novation Components (2026-12-02) with each row
// playing the white keys C3..C4 in Components' naming. Logged from the
// Launchkey with aseqdump (2026-12-02), every pad sends a note on with
// velocity > 0, a note off, and polyphonic aftertouch while held:
//   top row    (patches 1-8):  ch 15, notes 60 62 64 65 67 69 71 72
//   bottom row (patches 9-16): ch 14, the same notes (presets 1-8 until
//              2026-12-05; the presets are on the Drum mode's top pads)
// So Components' C3 is MIDI note 60.
//
// Header-only, C++11.
#ifndef PATCH_PADS_H
#define PATCH_PADS_H

#include <stdint.h>

namespace freak {

const uint8_t kPatchPadChannel = 14;   // top row, ch 15 (0-based): slots 1-8
const uint8_t kPatchPadChannel2 = 13;  // bottom row, ch 14 (0-based): slots 9-16

// The pad (0..7, left to right) that sends this note, or -1.
inline int patch_pad(uint8_t note) {
    static const int8_t kPad[13] = {0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6, 7};
    return note >= 60 && note <= 72 ? kPad[note - 60] : -1;
}

// The MIDI note of pad i (0..7): the inverse of patch_pad, for tests.
inline uint8_t patch_pad_note(int i) {
    static const uint8_t kNote[8] = {60, 62, 64, 65, 67, 69, 71, 72};
    return kNote[i & 7];
}

}  // namespace freak

#endif
