// Dexed's "Mark I" engine (third_party/dexed_mki, GPL-3.0) on top of msfa
// (lib/msfa.h): an FmCore that renders each operator with a log-sine table
// and an exp table in integer arithmetic, closer to the DX7's chips. It is
// Dexed's default engine. Compiled like lib/msfa.h: inside namespace msfa,
// with -fwrapv semantics (its phases wrap as msfa's do).
//
// LICENCE: this header pulls GPL-3.0 code into the patch. A dexed patch
// built with it is a GPL-3.0 work (Nuno's decision, 2026-12-02); the rest of
// the repository stays MIT.
#ifndef AXOLOTI_MSFA_MKI_H
#define AXOLOTI_MSFA_MKI_H

#include "msfa.h"

#pragma GCC push_options
#pragma GCC optimize ("wrapv")
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"  // upstream code, as is
namespace msfa {
#include "../third_party/dexed_mki/EngineMkI.cpp"
}  // namespace msfa
#pragma GCC diagnostic pop
#pragma GCC pop_options

#endif  // AXOLOTI_MSFA_MKI_H
