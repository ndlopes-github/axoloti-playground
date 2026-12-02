// dexed_library.h: every voice the dexed patch can play, numbered: 0-7 the
// eight built-in presets (lib/dexed_presets.h, the "favourites"), then 32 per
// cartridge loaded from the SD card (/dexed/*.syx, in name order; the four in
// objects/dexed_syx go there with the patch: 1 e-pianos, 2 Rhodes, 3 Prophets,
// 4 FM basses). Groups of 8 are what the top pads reach: group 0 is the
// favourites, groups 1-4 the first cartridge, and so on.
//
// The cartridges are written by the loader thread (lib/dexed_bank_loader.h,
// board only) and read by the controller. A cartridge is complete before
// `count` covers it (the loader stores it, then a compiler barrier, then the
// count), and the controller reads only cartridges below `count`, so it
// never sees a partial one. Single core: no hardware reordering to fear.
// Header-only, C++11.
#ifndef DEXED_LIBRARY_H
#define DEXED_LIBRARY_H

#include <stdint.h>

#include "dexed_presets.h"

namespace freak {

const int kDxMaxCarts = 12;  // 48 KB of SDRAM for the voices (lib/dexed_bank_loader.h)
enum { DXLIB_WAIT, DXLIB_LOADING, DXLIB_DONE };
enum { DXLIB_OK, DXLIB_NO_CARD, DXLIB_NO_DIR, DXLIB_NO_MEM };

struct DxLibrary {
    const uint8_t *carts;         // kDxMaxCarts x 4096 bytes: 32 packed voices each
    volatile int count;           // complete cartridges
    char names[kDxMaxCarts][13];  // their file names (8.3)
    volatile uint8_t state;       // DXLIB_*
    uint8_t status;
    uint8_t found, failed, badsum;
    uint32_t ms;
    volatile bool go;             // set by the first DSP tick
};

static DxLibrary g_dxlib;  // one per patch
inline DxLibrary &dxlib() { return g_dxlib; }

inline int dx_num_voices(const DxLibrary &l) { return kNumDexedPresets + 32 * l.count; }
inline int dx_num_groups(const DxLibrary &l) { return dx_num_voices(l) / 8; }
// Packed voice i (0 <= i < dx_num_voices).
inline const uint8_t *dx_voice_packed(const DxLibrary &l, int i) {
    if (i < kNumDexedPresets) return kDexedVoices[i];
    const int j = i - kNumDexedPresets;
    return l.carts + (j >> 5) * 4096 + (j & 31) * 128;
}
// The first voice of cartridge c, or -1 if it is not loaded.
inline int dx_cart_first(const DxLibrary &l, int c) { return c < l.count ? kNumDexedPresets + 32 * c : -1; }
// The cartridge of voice i, or -1 for the favourites.
inline int dx_cart_of(int i) { return i < kNumDexedPresets ? -1 : (i - kNumDexedPresets) >> 5; }

}  // namespace freak

#endif
