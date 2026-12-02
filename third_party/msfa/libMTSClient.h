// axoloti-playground: stands in for the MTS-ESP client header (no tuning
// master on the board). MTS_HasMaster is always false, so Dx7Note uses
// TuningState (tuning.h) and never calls MTS_NoteToFrequency.
#ifndef AXOLOTI_MTS_STUB_H
#define AXOLOTI_MTS_STUB_H

struct MTSClient;
static inline bool MTS_HasMaster(MTSClient *) { return false; }
static inline double MTS_NoteToFrequency(MTSClient *, int, int) { return 440.0; }

#endif
