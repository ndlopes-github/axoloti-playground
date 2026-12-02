# Dexed's "Mark I" engine (GPL-3.0)

Fetched from <https://github.com/asb2m10/dexed>, `source/engine/EngineMkI.cpp`
and `.h`, at commit `c314161a25409519dcb9eb15011273f6f554dde1` (2026-11-25),
the same commit as `third_party/msfa`. Copyright (C) 2015-2017 Pascal
Gauthier; GNU General Public License version 3 or later (text in `LICENSE`).
It is Dexed's default engine: each operator is a log-sine table lookup plus
the envelope (an attenuation) and an exp table, in integer arithmetic, after
the OPL3 maths; it subclasses msfa's `FmCore`.

**Licence of the dexed patch.** `lib/msfa_mki.h` compiles this file into the
dexed patch, so a built dexed patch is a GPL-3.0 work (Nuno's decision,
2026-12-02). The rest of the repository stays MIT; the MIT and Apache-2.0
parts it combines with are GPL-3.0-compatible.

Used through `lib/msfa_mki.h` (inside `namespace msfa`, `-fwrapv` semantics,
like msfa) by `lib/dexed_voices.h`: fader button 1 switches new notes between
this engine and msfa's ("Modern").

## Changes (marked `axoloti-playground` in the source)

1. `#include "msfa/..."` became `"../msfa/..."` (the vendored msfa).
2. `render`: `min((feedback_shift+2), 16)` casts its first argument to `int`
   (newlib's `int32_t` is `long`, so `min(long, int)` found no template). The
   value is at most 16 + 2, so the cast changes nothing.
3. The constructor fills its two tables without libm's `sin`, `log2f` and
   `roundf`: those pulled about 6 KB of code into the patch, and SRAM1 (44
   KB) overflowed by 3.5 KB. sin is its Taylor series in double (12 terms;
   the first omitted one is under 1e-22 on [0, pi/2]), log2f is the double
   `log` over log 2 rounded to float, roundf of a value >= 0 is
   `floor(v + 0.5)` in double. `tests/test_dexed.cpp` checks all 2 x 1024
   entries against the upstream expressions (glibc): equal. With this and
   `fast_tan_pi` instead of `tanf` in the output filter, the dexed patch
   with both engines and the cartridge loader takes 39.5 KB of SRAM1
   (39.0 KB measured in the final build).
4. `mkiSinFast` replaces `mkiSin` in every kernel: no branches, the same
   value for every input (the argument is in its comment; the test compares
   the two for all 4096 relevant phases x 65536 attenuations). Two tables
   built from upstream's own `sinLog` and `sinExpTable` (10 KB of CCM).
   Measured on the board (patches/bench_dexed): the eight favourites took
   50,426 cycles per block with `mkiSin`, 34,061 with `mkiSinFast` (msfa's
   Modern: 31,628); six keys held with the delay: 108 % DSP -> 84.5 %
   (Modern 82 %).
5. A level change of more than 6 dB within one block ramps in amplitude
   (`mkiLinRamp`), not in decibels. Upstream ramps the attenuation linearly
   over the block; from silence to a note's attack level the amplitude then
   stays near 0 and rises in the last 2-3 samples. With 16-sample blocks
   (Dexed: 64) every note start clicked (Nuno, 2026-12-02); the host render
   showed the largest step at an onset up to 4x the largest anywhere later
   in the note (E.PIANO 3: 0.133 vs 0.032). Now, over all 136 voices, the
   largest onset step on Mark I is at most 1.21x the larger of Modern's
   onset step and Mark I's later steps (`tests/test_dexed.cpp` bounds it by
   1.3). Blocks with smaller changes (nearly all) run upstream's loop
   unchanged. The ramp's ends come from Mark I's own exp table; each
   sample's attenuation from `mkiLog2` (atanh series, error under 2e-5
   octave, checked).
6. In `compute_fb2` / `compute_fb3` (algorithms 6 and 4 with feedback),
   upstream holds operators 2 and 3 of the chain at their new level for the
   whole block, a step at every block boundary, including from silence at
   the onset. A jump over 6 dB now ramps there too (`mkiHoldAtt`); smaller
   changes keep upstream's hold. This departs from Dexed for those two
   algorithms (8 cartridge voices, no favourite).

Cost (estimated, not measured): only blocks with a jump pay, about 16
divisions and log series per operator, roughly 3,000 cycles per voice at a
note start (two note starts at most per block).

## Checked

- Every dexed favourite and cartridge voice renders on this engine (host,
  `tests/test_dexed.cpp`), and the favourites peak within 0.5 dB of the
  Modern engine (measured: 0.1 dB at most). The two engines differ by 38-53
  dB below the signal on the favourites (host render, one second at C4).
- The table arithmetic stays in range: `sinLog` is at most 10,600 plus the
  sign bit, the attenuation at most 2^14, so their 16-bit sum never carries
  into the sign bit, and the exp shift is at most 31.
