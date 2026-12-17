// grit_profile.h: grit's engine with its stage marks on (lib/grit_voice.h,
// GRIT_MARK): for objects/dev/grit_cycles.axo only.
#ifndef GRIT_PROFILE_H
#define GRIT_PROFILE_H
#define GRIT_PROFILE() (DWT->CYCCNT)
#include "../../lib/grit_ctl.h"
namespace freak {
uint32_t grit_prof[12];
}
#endif
