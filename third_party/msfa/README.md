# msfa: the DX7 engine of Dexed (Apache-2.0)

Fetched from <https://github.com/asb2m10/dexed>, `source/msfa/`, at commit
`c314161a25409519dcb9eb15011273f6f554dde1` (2026-11-25). msfa is Google's
Music Synthesizer for Android (Raph Levien), as modified in Dexed by Pascal
Gauthier and others. Every file here carries the Apache License 2.0 (text in
`LICENSE`), which is compatible with this repo's MIT licence.

Not vendored, because they are GPL-3.0: Dexed's "Mark I" and "OPL" engines
(`source/engine/`), its plugin, UI and cartridge code. Dexed plays Mark I by
default; this is its "Modern" engine (msfa's `FmCore`), so a voice can sound
a little different from Dexed's default. Also not vendored: `tuning.cc` (it
needs the Surge tuning library and JUCE).

Used by `lib/msfa.h`, which compiles the engine into the patch's one
translation unit inside `namespace msfa` (a patch links against the
firmware's symbols; CMSIS's `arm_*` names clashed before, see
`third_party/cmsis_fft`), with `-fwrapv` semantics (`#pragma GCC optimize`):
the engine relies on two's-complement wraparound of int32 phases, which is
undefined behaviour in C++ without it; UBSan flagged it in the host test.

## Changes (each marked `axoloti-playground` in the source)

1. `synth.h`: `LG_N = 4`, 16-sample blocks (the Axoloti's k-rate block;
   upstream 6).
2. `controllers.h`, `env.cc`: Dexed's logger (`../debugger/Logger.h`) is not
   vendored; `TRACE` is a no-op. `<bitset>` (unused) removed.
3. `tuning.h` replaced: 12-TET only (Dexed's `StandardTuning`, the same
   values, computed inline), no `std::shared_ptr`, `std::string` or virtual
   calls; `libMTSClient.h` is a stub (no MTS-ESP master). `dx7note.*`: a raw
   `TuningState*` instead of `std::shared_ptr`, no `<memory>` or `<iostream>`.
4. `fm_core.cc`: `render`'s `feedback_shift` is `int32_t` as declared (newlib's
   `int32_t` is `long`, so `int` did not match on the board).
5. `fm_core.h`: `FmCore`'s virtual destructor removed. Its deleting
   destructor needs `operator delete`, which the firmware does not provide
   (link error), and Dexed only needs it to switch engines. `FmCore` is now
   trivially destructible (CLAUDE.md: static objects with non-trivial
   destructors register with `atexit`, which hung the board).
6. `exp2.h`, `freqlut.h`, `lfo.h`, `sin.h`: include guards (upstream compiles
   each `.cc` separately; one translation unit includes them repeatedly).
7. `dx7note.cc`, `dx7note.h`: `osc_freq`'s two transcendental terms are
   tabulated once by `Dx7Note::initTables` (called by `msfa_init`): the
   detune term `detuneRatio(logfreq) * logfreq` per MIDI note (128 doubles)
   and the fine term per fine value 0..99 (int32), each from the same double
   expression as upstream, so the values are identical; out-of-range notes
   and fine values (and the MTS path) fall back to the inline expressions.
   Measured on the board: a note-on cost 18,300-44,900 cycles (a double
   `exp` and `log` per operator, in software), 33-80 % of a 16-sample block,
   so a chord would overrun the block; with the tables, 2,700-3,900.
8. `sin.h`: `Sin::lookup`'s interpolation multiplies in 32 bits instead of
   64. Exact: the table's slopes satisfy |dy| <= 102,943 and lowbits < 2^14,
   so |dy * lowbits| < 1.69e9 < 2^31; the product and its shift are then
   the same integers. `tests/test_dexed.cpp` checks the bound and compares
   the lookup with the 64-bit expression at all 2^24 phases (it reads only
   phase bits 0..23, so that is every case).
9. `fm_op_kernel.cc`: `mul_q24(y, gain)` replaces `((int64_t)y * gain) >> 24`
   in the three kernels. On the Cortex-M4 it is one SMULL (the exact signed
   64-bit product as hi:lo) and `(hi << 8) | (lo >> 24)`, which is bits 24..55
   of the product: exactly the low 32 bits of `prod >> 24`, i.e. upstream's
   result after its conversion to `int32_t`. Elsewhere it is upstream's
   expression. `tests/test_dexed.cpp` checks the bit formula against the
   64-bit expression on edge and 2,000,000 random operands.

With 8 and 9, GCC 9 no longer spills the 64-bit products to the stack: the
kernel's inner loop went from 22 to 19 instructions; a voice from 2,700-4,100
to 2,400-3,600 cycles per block at best (patches/bench_dexed/cycles.axp).

## Checked

- On the host, a render of all eight presets at four keys (32 notes, 2 s
  each) is bit-identical, by a hash of every sample, between this engine and
  a copy with changes 7-9 undone, once the notes start from zeroed memory.
- msfa never initialises `Dx7Note::fb_buf_` (the feedback operator's last
  two samples), so a fresh note's first samples depend on whatever was in
  memory, and a reused voice continues the previous note's feedback state
  (as in Dexed, which allocates its notes on the heap). `lib/dexed_voices.h`
  zeroes the notes' storage before constructing them.
