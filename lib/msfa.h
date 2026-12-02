// The DX7 engine (msfa: Google's Music Synthesizer for Android, as modified
// in Dexed; Apache-2.0, third_party/msfa) compiled into the patch's one
// translation unit, inside namespace msfa.
//
// Why a namespace: the engine's names are global upstream (Sin, Exp2, Env,
// Lfo, sintab, exp2tab, lut, ...), and a patch links against the firmware's
// symbols, so a clash is possible (CMSIS's arm_* names did clash, see
// third_party/cmsis_fft). Every system header the engine includes is
// included here first, outside the namespace; inside it the engine's own
// #includes of them are then no-ops (include guards).
//
// Call msfa_init(sample_rate) once before the first note: it fills the
// tables (about 30 KB of bss; Tanh is never used and is not initialised).
#ifndef AXOLOTI_MSFA_H
#define AXOLOTI_MSFA_H

#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <cmath>
#include <cstdlib>

// The engine relies on two's-complement wraparound of int32 phases and
// gains (phase += freq; upstream is built that way everywhere). In C++ that
// is undefined behaviour, so the engine is compiled with -fwrapv semantics,
// which makes it defined; UBSan flagged it in the host test otherwise.
#pragma GCC push_options
#pragma GCC optimize ("wrapv")
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"  // upstream code, as is
namespace msfa {
#include "../third_party/msfa/synth.h"
#include "../third_party/msfa/exp2.cc"
#include "../third_party/msfa/sin.cc"
#include "../third_party/msfa/freqlut.cc"
#include "../third_party/msfa/env.cc"
#include "../third_party/msfa/pitchenv.cc"
#include "../third_party/msfa/lfo.cc"
#include "../third_party/msfa/porta.cpp"
#include "../third_party/msfa/fm_op_kernel.cc"
#include "../third_party/msfa/fm_core.cc"
#include "../third_party/msfa/dx7note.cc"

inline void msfa_init(double sample_rate) {
    Exp2::init();
    Sin::init();
    Freqlut::init(sample_rate);
    Env::init_sr(sample_rate);
    PitchEnv::init(sample_rate);
    Lfo::init(sample_rate);
    Porta::init_sr(sample_rate);
    TuningState ts;
    Dx7Note::initTables(&ts);  // osc_freq's tables (third_party/msfa/README.md)
}
}  // namespace msfa
#pragma GCC diagnostic pop
#pragma GCC pop_options

#endif  // AXOLOTI_MSFA_H
