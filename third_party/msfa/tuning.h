// axoloti-playground: replaces Dexed's tuning.h, which needs the Surge tuning
// library, std::shared_ptr and std::string. Only Dexed's StandardTuning is
// kept (12-TET, A4 = 440 Hz): its table, base + step * note, computed inline.
// Same values as Dexed's tuning.cc StandardTuning, so is_standard_tuning()
// is always true and the scale-aware pitch-bend branch never runs.
#ifndef __SYNTH_TUNING_H
#define __SYNTH_TUNING_H

#include "synth.h"

struct TuningState {
    // (1 << 24) * (log2(440) - 69/12), and one semitone in Q24 log2 units
    int32_t midinote_to_logfreq(int midinote) {
        return 50857777 + ((1 << 24) / 12) * midinote;
    }
    bool is_standard_tuning() { return true; }
};

#endif  // __SYNTH_TUNING_H
