// dexed_presets.h: the dexed patch's eight voices (DX7 voice data) and the
// unpacking of the DX7 bulk format into the 156-byte voice msfa plays.
//
// Nuno's choice (2026-12-02): three classic e-pianos, three Rhodes, two
// Prophet-1 voices, one per preset pad. Bytes copied verbatim from the
// Yamaha-DX7-patch-library (github.com/visualizersdotnl/Yamaha-DX7-patch-
// library, commit 6b17188f, labelled CC0-1.0), file and slot below. 4-7 are
// the first three voices of Nuno's "Rhodes Classics" Dexed cartridge and
// voice 3 of his "Prophet-1 (12 versions)" cartridge (the most widespread
// sounds of those names in the library), byte-identical to the sources
// below. The checksums of the banks of 1-7 were verified.
//   8 (Nuno, 2026-12-02: "another Prophet one", "PROPHET-1", "a slightly
//   detuned patch with a slight slow LFO feeling") is the only other
//   distinct voice named PROPHET-1 in the library, one copy, in a brass
//   bank whose checksum does NOT match (stored 43, computed 35): its 118
//   bytes are all in range, but their integrity cannot be checked. Its four
//   carriers are fixed at 1 Hz (fixed mode, coarse 0, fine 0): their slow
//   phase rotation against the modulators is the LFO-like movement. It
//   replaced "PROPHET  1" (Aminet/051.syx #1, transpose -24).
//   1-3 are Yamaha's factory voices (DX7 ROM1A/ROM1B). The library labels
//   everything CC0, but the uploader could not waive rights Yamaha may hold
//   in them; their legal status as data is unclear. Flagged to Nuno.
//
// Packed format (DX7 32-voice bulk dump, 128 bytes a voice; Yamaha DX7
// MIDI data format): six 17-byte operator blocks, OP6 first, then 26 bytes
// of voice data and the 10-character name. Unpacked (the single-voice VCED
// layout, 155 bytes, plus msfa's byte 155 = operator on/off mask):
// 21 bytes per operator, OP6 first, then the voice parameters at 126.
//
// Header-only, C++11.
#ifndef DEXED_PRESETS_H
#define DEXED_PRESETS_H

#include <stdint.h>

namespace freak {

const int kNumDexedPresets = 8;

static const uint8_t kDexedVoices[kNumDexedPresets][128] = {
    // 1: "E.PIANO 1 "  Original Yamaha/DX7 ROM1/ROM1A.syx #11
    {
         95,  29,  20,  50,  99,  95,   0,   0,  41,   0,  19,   0, 115,  24,  79,   2,   0,
         95,  20,  20,  50,  99,  95,   0,   0,   0,   0,   0,   0,   3,   0,  99,   2,   0,
         95,  29,  20,  50,  99,  95,   0,   0,   0,   0,   0,   0,  59,  24,  89,   2,   0,
         95,  20,  20,  50,  99,  95,   0,   0,   0,   0,   0,   0,  59,   8,  99,   2,   0,
         95,  50,  35,  78,  99,  75,   0,   0,   0,   0,   0,   0,  59,  28,  58,  28,   0,
         96,  25,  25,  67,  99,  75,   0,   0,   0,   0,   0,   0,  83,   8,  99,   2,   0,
         94,  67,  95,  60,  50,  50,  50,  50,   4,   6,  34,  33,   0,   0,  56,  24,  69,
         46,  80,  73,  65,  78,  79,  32,  49,  32,
    },
    // 2: "E.PIANO 2 "  Original Yamaha/DX7 ROM1/ROM1B.syx #3
    {
         94,  99,   0,  85,  99,  99,   0,   0,  34,   0,  40,   2,  60,   0,  86,   2,   0,
         94,  38,  34,  68,  87,  55,   0,   0,   0,   0,   0,   4,  75,  24,  53,  22,   0,
         95,  61,  50,  78,  99,   0,   0,   0,   0,   0,   0,  12,   3,  28,  93,   0,   2,
         80,  70,  35,  55,  99,  90,   0,   0,   0,   0,   0,   8,  66,  12,  99,   2,   0,
         85,  85,  20,  54,  99,  93,   0,   0,  32,   0,   0,   2,  82,   8,  75,   2,   0,
         90,  85,  20,  54,  99,  93,   0,   0,   0,   0,   0,   3,  50,   4,  99,   2,   0,
         75,  80,  75,  60,  50,  50,  50,  50,  11,   7,  17,   0,   0,   0,  24,  24,  69,
         46,  80,  73,  65,  78,  79,  32,  50,  32,
    },
    // 3: "E.PIANO 3 "  Original Yamaha/DX7 ROM1/ROM1B.syx #4
    {
         90,  52,  25,  54,  99,  60,   0,   0,   7,   0,   0,   0,  58,  28,  75,   6,   0,
         95,  78,  20,  57,  99,  95,   0,   0,   0,   0,   0,   0,  59,   8,  99,   2,   0,
         97,  68,  13,  54,  99,  81,   0,   0,   0,   0,   0,   0,  59,  16,  32,  28,   0,
         95,  31,  20,  54,  99,  80,   0,   0,  36,  36,   0,   0,  59,   4,  99,   2,   0,
         95,   0,  25,  54,  99,  75,   0,   0,   0,   0,   0,   0,  59,   8,  74,   4,   0,
         96,  33,  27,  54,  99,  75,   0,   0,   0,   0,   0,   0,  59,   8,  98,   2,   0,
         94,  67,  95,  60,  50,  50,  50,  50,   4,   7,  34,  33,   0,   0,  32,  24,  69,
         46,  80,  73,  65,  78,  79,  32,  51,  32,
    },
    // 4: "RHODES--- "  Aminet/101.syx #13
    {
         95,  29,  20,  50,  99,  95,   0,   0,  41,   0,  19,   0, 115,  24,  84,   2,   0,
         95,  20,  20,  50,  99,  95,   0,   0,   0,   0,   0,   0,   3,   0,  99,   2,   0,
         95,  29,  20,  50,  99,  95,   0,   0,   0,   0,   0,   0,  43,  24,  92,   2,   0,
         95,  20,  20,  50,  99,  95,   0,   0,   0,   0,   0,   0,  67,   8,  99,   2,   0,
         95,  50,  35,  78,  99,  75,   0,   0,   0,   0,   0,   0,  75,  28,  64,  28,   0,
         96,  25,  25,  67,  99,  75,   0,   0,   0,   0,   0,   0,  67,   8,  99,   2,   0,
         94,  67,  95,  60,  50,  50,  50,  50,   4,   6,  34,  33,   0,   0,  56,  24,  82,
         72,  79,  68,  69,  83,  45,  45,  45,  32,
    },
    // 5: "RHODES  8 "  Aminet/098.syx #30
    {
         95,  29,  20,  50,  99,  95,   0,   0,  29,   0,  26,   0, 119,  12,  99,   2,   0,
         95,  20,  20,  50,  99,  95,   0,   0,   0,   0,   0,   0,   3,   0,  67,   2,   0,
         95,  29,  20,  50,  99,  95,   0,   0,  31,   0,  22,   0,  59,  24,  99,   2,   0,
         95,  20,  20,  50,  99,  95,   0,   0,   0,   0,   0,   0,  59,   8,  99,   2,   0,
         95,  50,  35,  78,  99,  75,   0,   0,   0,   0,   0,   0,  59,  28,  75,  28,   0,
         96,  25,  25,  67,  99,  75,   0,   0,   0,   0,   0,   0,  83,   8,  99,   2,   0,
         94,  67,  95,  60,  50,  50,  50,  50,   6,   0,  34,  33,   0,   0,  56,  24,  82,
         72,  79,  68,  69,  83,  32,  32,  56,  32,
    },
    // 6: "F.RHODES 2"  Aminet/098.syx #16
    {
         95,  29,  20,  30,  99,  95,   0,   0,  41,   0,  19,   0, 112,  28,  99,   2,   0,
         95,  20,  20,  59,  99,  95,   0,   0,   0,   0,   0,   0,   1,   0,  99,   9,   6,
         95,  30,  20,  99,  99,  95,   0,   0,  41,   0,  10,   0,  56,  16,  94,   2,   0,
         95,  20,  20,  59,  99,  95,   0,   0,   0,   0,   0,   0,  57,   0,  99,  17,  30,
         95,  50,  35,  25,  99,  75,   0,   0,   0,   0,   0,   0,  59,  28,  77,  20,   0,
         96,  25,  25,  59,  99,  75,   0,   0,   0,   0,   0,   0,  81,   0,  99,   2,   0,
         94,  67,  95,  60,  50,  50,  50,  50,   4,   3,  34,  33,   0,   0,   8,  24,  70,
         46,  82,  72,  79,  68,  69,  83,  32,  50,
    },
    // 7: "PROPHET-1 "  Big Mamma/BIGMAMMA244.SYX #11
    {
         99,  99,  99,  99,  99,  99,  99,   0,   0,   0,   0,   0,  56,   0,   0,   2,   0,
         99,  99,   7,  99,  99,  99,   0,   0,   0,   0,   0,   0,  56,   0,   0,  48,   0,
         73,  99,  70,  59,  99,  98,  36,   0,  61,  99,  90,   4,  27,   0,  99,   8,   6,
         96,  70,  28,  59,  99,  98,  21,   0,   0,   0,  90,   4, 115,   0,  99,   2,   0,
         89,  99,  39,  52,  99,  99,  38,   0,  77,   5,   0,   0,  33,   8,  87,   2,   0,
         96,  99,  75,  59,  99,  98,  92,   0,   0,   0,   7,   4,   3,   0,  99,   2,   0,
         99,  99,  99,  99,  50,  50,  50,  50,  14,  14,  24,  41,  14,   0,  49,  12,  80,
         82,  79,  80,  72,  69,  84,  45,  49,  32,
    },
    // 8: "PROPHET-1 "  !Instruments/Misc/F1.syx #20
    {
         57,  44,  30,  70,  99,  81,  75,   0,   0,   0,   0,   0,  56,   0,  85,   2,   0,
         75,  99,  99,  66,  99,  99,  90,   0,   0,   0,   0,   0,  56,   0,  99,   1,   0,
         75,  99,  99,  66,  99,  99,  90,   0,   0,   0,   0,   0,  56,   0,  99,   1,   0,
         75,  99,  99,  66,  99,  99,  90,   0,   0,   0,   0,   0,  56,   0,  99,   1,   0,
         99,  50,  50,  53,  99,  60,  99,   0,   0,   0,   0,   0,  56,   0,  83,   2,   0,
         65,  50,  30,  62,  99,  77,  69,   0,   0,   0,   0,   0,  56,   0,  99,   1,   0,
         99,  99,  99,  99,  50,  50,  50,  50,  21,  14,  35,   0,   0,   0,  49,  12,  80,
         82,  79,  80,  72,  69,  84,  45,  49,  32,
    },
};

inline uint8_t dx7_clamp(uint8_t v, uint8_t hi) { return v > hi ? hi : v; }

// Packed 128-byte voice -> the 156 bytes Dx7Note::init and Lfo::reset read.
// Every field is clamped to its documented range, so a damaged voice cannot
// index past a table.
inline void dx7_unpack(const uint8_t p[128], uint8_t u[156]) {
    for (int op = 0; op < 6; op++) {
        const uint8_t *s = p + op * 17;
        uint8_t *d = u + op * 21;
        for (int i = 0; i < 8; i++) d[i] = dx7_clamp(s[i], 99);   // EG rates, levels
        d[8] = dx7_clamp(s[8], 99);                // break point
        d[9] = dx7_clamp(s[9], 99);                // left depth
        d[10] = dx7_clamp(s[10], 99);              // right depth
        d[11] = s[11] & 3;                         // left curve
        d[12] = (s[11] >> 2) & 3;                  // right curve
        d[13] = s[12] & 7;                         // rate scaling
        d[14] = s[13] & 3;                         // amp mod sensitivity
        d[15] = (s[13] >> 2) & 7;                  // key velocity sensitivity
        d[16] = dx7_clamp(s[14], 99);              // output level
        d[17] = s[15] & 1;                         // oscillator mode (1 = fixed)
        d[18] = (s[15] >> 1) & 31;                 // frequency coarse
        d[19] = dx7_clamp(s[16], 99);              // frequency fine
        d[20] = dx7_clamp((s[12] >> 3) & 15, 14);  // detune (7 = none)
    }
    for (int i = 0; i < 8; i++) u[126 + i] = dx7_clamp(p[102 + i], 99);  // pitch EG
    u[134] = p[110] & 31;                    // algorithm
    u[135] = p[111] & 7;                     // feedback
    u[136] = (p[111] >> 3) & 1;              // oscillator key sync
    u[137] = dx7_clamp(p[112], 99);          // LFO speed
    u[138] = dx7_clamp(p[113], 99);          // LFO delay
    u[139] = dx7_clamp(p[114], 99);          // LFO pitch mod depth
    u[140] = dx7_clamp(p[115], 99);          // LFO amp mod depth
    u[141] = p[116] & 1;                     // LFO key sync
    u[142] = dx7_clamp((p[116] >> 1) & 7, 5);  // LFO wave
    u[143] = (p[116] >> 4) & 7;              // pitch mod sensitivity
    u[144] = dx7_clamp(p[117], 48);          // transpose (24 = none)
    for (int i = 0; i < 10; i++) u[145 + i] = p[118 + i] & 0x7F;  // name
    u[155] = 0x3F;                           // all six operators on
}

}  // namespace freak

#endif
