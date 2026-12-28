// chop_patterns.h: the loop sculptor's 16 preset patterns, written for this
// patch from the genres' conventions, not transcribed from records. Two bars
// of 16ths, a character a step:
//   key   0-f the slice struck, held while the character repeats; g-v slices
//         0-15 backwards; . none
//   fx    1-6 the repeats 1/8 1/8T 1/16 1/16T 1/32 1/64, b BACK, r REVERSE,
//         f FALL, h HALF, u RISE, s STOP; fx2 a second one with it
//   hit   1-9, a-g the pads 1-16 (kicks 1 5 9 10, snares 2 3 6 8 11, hats 4
//         7, cymbal 12, percussion and effects 13-16: every kit's layout);
//         hit2 a second pad
// The slices assume a kick on 0 and a backbeat on 4 and 12, as most breaks.
// In SRAM3 on the board (strings are arrays: a pointer's would be in SRAM1).
#ifndef CHOP_PATTERNS_H
#define CHOP_PATTERNS_H

#include "chop_engine.h"

namespace freak {

#if defined(__arm__)
#define CHOP_TAB __attribute__((section(".sram3.choppat")))
#else
#define CHOP_TAB
#endif
struct ChopPat { char name[16]; uint8_t bpm, loop, delay; char key[kCRows + 1], fx[kCRows + 1], fx2[kCRows + 1], hit[kCRows + 1], hit2[kCRows + 1]; };
const int kCPats = 16;
#define CP_0 "................"
static const ChopPat kChopPats[kCPats] CHOP_TAB = {
    // ---- jungle, drum and bass (1-8)
    {"snare rush", 165, 0, 0,
     CP_0 "........4444cccc", CP_0 "........3333555.", CP_0 CP_0,
     "1..............." CP_0, "c..............." CP_0},
    {"amen chop", 168, 0, 0,
     "0123..45..23cdef" "0123cd4545cdcccc", CP_0 "..............55", CP_0 CP_0,
     "1.........1....." "1.........1.....", CP_0 CP_0},
    {"backspin", 165, 0, 40,
     "........c......." "....4.....c.c...", "......rr......rr" "...rr.....55....", CP_0 CP_0,
     "1.........1....." "1.........1.....", CP_0 CP_0},
    {"ragga stop", 162, 0, 80,
     "00..4...00..c..." "00..4.4.4.4.cccc", "......s.......s." "............3355", CP_0 "..............ff",
     "1.......5......." "1.......5.......", CP_0 CP_0},
    {"ghost drop", 170, 0, 0,
     "0000....8888...." "0000....8888cccc", CP_0 "............1155", CP_0 "............ffff",
     "9.........9....." "9.........9.....", "7.7.7.7.7.7.7.7." "7.7.7.7.7.7.7.7."},
    {"two step", 174, 0, 0,
     "....4.......4..." "....4.......4.4.", CP_0 "..............55", CP_0 CP_0,
     "1...2.....1.2..." "1...2.....1.2...", "7.7.7.7.7.7.7.7." "7.7.7.7.7.7.7.74"},
    {"half time", 170, 0, 60,
     "0000....cccc...." "0000....ccccckkk", "hhhh............" "hhhh............", CP_0 CP_0,
     "9.......2......." "9.....9.2.......", CP_0 CP_0},
    {"drill", 172, 0, 0,
     "00..4422..cc7799" "00ee4422kkcc4444", "..33..55..44..66" "..55..34..66r555", CP_0 "............ffff",
     "1..............." "1...............", CP_0 CP_0},
    // ---- breakbeat, funk, hip-hop (9-16)
    {"funky plain", 103, 1, 0,
     CP_0 "............cc..", CP_0 "............33..", CP_0 CP_0,
     CP_0 CP_0, CP_0 CP_0},
    {"funky flip", 108, 1, 0,
     "0123444400234567" "01234444cdefccee", CP_0 "............3.3.", CP_0 CP_0,
     "1.......1......." "1.......1.......", CP_0 CP_0},
    {"stutter funk", 112, 1, 40,
     "0000..4...00..c." "0000..4...00ccc.", "33............5." "33..........555.", CP_0 CP_0,
     CP_0 CP_0, "7.7.7.7.7.7.7.7." "7.7.7.7.7.7.7.7."},
    {"dusty", 92, 1, 0,
     CP_0 CP_0, "..............bb" "............bbbb", CP_0 CP_0,
     "1......1..1....." "1......1..1..1..", "....2.......2..." "....2.......2..."},
    {"tape loop", 86, 1, 70,
     CP_0 CP_0, "............rrrr" "..........ffffff", CP_0 CP_0,
     "1.........1....." "1.........1.....", "....3.......3..." "....3.......3..."},
    {"big beat", 126, 1, 0,
     "0000....0000...." "0000....00004444", CP_0 "............3355", CP_0 "............uuuu",
     "1...2...1...2..." "1...2...1...2.22", "..4...4...4...4." "..4...4...4...4."},
    {"broken", 128, 1, 30,
     "00.44..00.4..cc." "00.44..00.44cc44", "............5..." "............5.5.", CP_0 CP_0,
     "1..1..2...1..2.." "1..1..2...1.2...", "7.77.7.77.77.7.7" "7.77.7.77.77.7.7"},
    {"rewind", 140, 0, 90,
     "0123....0123...." "0123............", CP_0 "....11113333rrrr", CP_0 "............ffff",
     "1.......1......." "1...............", "c..............." CP_0},
};
#undef CP_0

FREAK_COLD inline void chop_pattern(int n, ChopRow *row) {
    const ChopPat &p = kChopPats[n];
    static const char kFx[] = "123456brfhus";
    for (int i = 0; i < kCRows; i++) {
        ChopRow &r = row[i];
        r.clear();
        const char k = p.key[i];
        if (k != '.') {
            const int s = k <= '9' ? k - '0' : k - 'a' + 10;
            r.key = (uint8_t)(s & 15);
            r.back = s >= 16;
            r.vel = 127;
            r.fresh = p.key[(i + kCRows - 1) % kCRows] != k;
        }
        for (int j = 0; j < 12; j++)
            if (p.fx[i] == kFx[j] || p.fx2[i] == kFx[j]) r.fx |= (uint16_t)(1 << j);
        const char h[2] = {p.hit[i], p.hit2[i]};
        for (int j = 0; j < 2; j++)
            if (h[j] != '.') { r.hits |= (uint16_t)(1 << ((h[j] <= '9' ? h[j] - '0' : h[j] - 'a' + 10) - 1)); r.hvel = 100; }
    }
}

}  // namespace freak

#endif
