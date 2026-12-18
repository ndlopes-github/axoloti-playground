// quartet_set1.h: the presets of quartet's bank SET1, pads 1-6 (Nuno,
// 2026-12-11: "I only need 6 presets"). The bank file
// objects/quartet_banks/set1.bin is made from this table by
// `make quartet_banks` (tests/make_quartet_banks.cpp), and the quartet tests
// check that the committed file is exactly what the table gives.
//
// Pad 1 is Nuno's choice by ear (2026-12-11; he tweaks it on the board).
// Pad 2 is a starting point (POLY, saw, sub off, LPF 2.15 kHz, resonance k 2.0, KYBD 10 %;
// the envelope pad 1's; not yet heard). Pads 3-6 are starting points Nuno
// tunes by ear: the assign mode he named (and the square LFO wave
// on pad 5, its depths 0), the rest pad 1's. Pads 7-8 are empty: the
// built-ins 7 and 8.
// LPF and RES were converted to the laws of 2026-12-18 (lib/quartet_ctl.h
// kQOld*: 102 -> 113, 31 -> 35; 86 -> 96, 48 -> 52), so the pads sound as tuned.
// The names say only the sound: what each pad is for stays out of this
// public repo (Nuno, 2026-12-11).
#ifndef QUARTET_SET1_H
#define QUARTET_SET1_H

#include <cstring>

#include "../lib/preset_banks.h"
#include "../lib/quartet_ctl.h"

namespace freak {

struct QSetPreset {
    QuartetPreset p;
    uint8_t sub;          // 0..3 (OFF, LOW, MID, HIGH): a built-in has only OFF and MID
    const char *status;
};

// The values by group (lib/quartet_ctl.h: kQPanel* say which control moves which).
// knob[SOUND]: lfo rate, vcf<lfo, vco<lfo, vca<lfo, lfo delay, env->vcf, lpf, res
// knob[MOD]:   trig rate, s&h depth, feedback (64: off), -, bend->vco, bend->vcf, bend->vca, vibrato
// fader:       attack, decay, sustain, release, hpf, (input), detune, portamento time
static const QSetPreset kQSet1[] = {
    {{"unison thin", QWS_SAW, 1, QL_SINE, 2, QMODE_UNISON, 0,
      {{50, 0, 0, 0, 0, 0, 113, 35}, {60, 64, 64, 0, 21, 0, 0, 60}},
      {30, 70, 127, 60, 70, 0, 30, 30}},
     0, "Nuno's choice by ear (HPF 570 Hz, LPF 5 kHz at B3, sub off)"},
    {{"poly saw", QWS_SAW, 0, QL_SINE, 2, QMODE_POLY, 0,
      {{50, 0, 0, 0, 0, 0, 96, 52}, {60, 64, 64, 0, 21, 0, 0, 60}},
      {30, 70, 127, 60, 0, 0, 30, 30}},
     0, "a starting point: POLY, saw, sub off, LPF 2.15 kHz at C4, resonance k 2.0, KYBD 10 %; envelope pad 1's"},
    {{"unison 3", QWS_SAW, 1, QL_SINE, 2, QMODE_UNISON, 0,
      {{50, 0, 0, 0, 0, 0, 113, 35}, {60, 64, 64, 0, 21, 0, 0, 60}},
      {30, 70, 127, 60, 70, 0, 30, 30}},
     0, "a starting point, tuned by ear: UNISON, else pad 1"},
    {{"unison 4", QWS_SAW, 1, QL_SINE, 2, QMODE_UNISON, 0,
      {{50, 0, 0, 0, 0, 0, 113, 35}, {60, 64, 64, 0, 21, 0, 0, 60}},
      {30, 70, 127, 60, 70, 0, 30, 30}},
     0, "a starting point, tuned by ear: UNISON, else pad 1"},
    {{"unison sq LFO", QWS_SAW, 1, QL_SQUARE, 2, QMODE_UNISON, 0,
      {{50, 0, 0, 0, 0, 0, 113, 35}, {60, 64, 64, 0, 21, 0, 0, 60}},
      {30, 70, 127, 60, 70, 0, 30, 30}},
     0, "a starting point, tuned by ear: UNISON, LFO square (depths 0), else pad 1"},
    {{"unison 6", QWS_SAW, 1, QL_SINE, 2, QMODE_UNISON, 0,
      {{50, 0, 0, 0, 0, 0, 113, 35}, {60, 64, 64, 0, 21, 0, 0, 60}},
      {30, 70, 127, 60, 70, 0, 30, 30}},
     0, "a starting point, tuned by ear: UNISON, else pad 1"},
};
const int kNumQSet1 = sizeof(kQSet1) / sizeof(kQSet1[0]);

// Entry k as the panel: load() and the sub's level.
inline void qset1_panel(QuartetCtl &c, int k) {
    c.load(kQSet1[k].p);
    c.sub = kQSet1[k].sub;
}

// The bank's image (kPsImageBytes): slot k holds entry k's records, as a
// save on the board writes them (save_fields through ps_save), sealed with
// a save count of 1. The store is borrowed and given back.
inline void qset1_image(uint8_t *img) {
    PresetStore keep;
    memcpy((void *)&keep, (const void *)&pstore(), sizeof keep);
    PresetStore &s = pstore();
    s.image = img;
    s.name = "set1";
    s.state = PS_READY;
    ps_empty(img, 0);
    static QuartetCtl c;  // zeroed, and no init(): it would select bank 0 in the borrowed store.
    c.fader[QF_INPUT] = 0;  // the only saved field load() leaves alone (recall ignores it)
    for (int k = 0; k < kNumQSet1; k++) {
        qset1_panel(c, k);
        ps_save(c, k);
    }
    ps_seal(img, 1);
    memcpy((void *)&pstore(), (const void *)&keep, sizeof keep);
}

}  // namespace freak

#endif
