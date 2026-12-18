# Launchkey 49 MK3: one set-up for every patch

Set up 2026-12-01. Write it once with Novation Components; it lives on the
keyboard and serves every patch. The code side is `pot_cc` in
`lib/launchkey_ctl.h` and the PATCH notes in `lib/patch_pads.h` and
`lib/patch_switch.h`.

## What to set in Components

Open Components (web or desktop), select the Launchkey MK3, and use **Custom
Modes**. Set every control's channel **explicitly** (not "Global Channel"),
so a change of the global channel cannot move them. Channels are 1-based, as
Components shows them.

| Custom mode | Control | Message | Channel | Values | Behaviour |
|---|---|---|---|---|---|
| **Pots 1** (SOUND) | pots 1-8 | CC **21-28** | 1 | 0-127 | the factory mode: check, don't change |
| **Pots 2** (MOD) | pots 1-8 | CC **41-48** | 1 | 0-127 | |
| **Pots 3** (FX) | pots 1-8 | CC **51-58** | 1 | 0-127 | |
| **Pads 1** (PATCH) | top row, pads 1-8 | notes **C3 D3 E3 F3 G3 A3 B3 C4** (MIDI 60 62 64 65 67 69 71 72) | **15** | velocity | Momentary |
| | bottom row, pads 1-8 | the same notes | **14** | velocity | Momentary |
| Faders 1 | faders 1-9, buttons 1-9 | leave the factory mode (faders CC 71-79, buttons CC 11-19, ch 1) | | | buttons stay **Toggle** |
| **Pots 4** (groove's BEAT 2026-12-03, duo's MOD and colony's ANCHOR 2026-12-05) | pots 1-8 | CC **81-88** | 1 | 0-127 | not 61-68: CC 64 is the sustain pedal |
| **Pads 2** (PERFORM, groove only; 2026-12-03) | top row, pads 1-8 | notes **C3 D3 E3 F3 G3 A3 B3 C4** (MIDI 60 62 64 65 67 69 71 72) | **13** | velocity | **Momentary** (the pads act while held; with Toggle the scenes and VARIATION act on every other tap only) |
| | bottom row, pads 1-8 | the same notes | **12** | velocity | Momentary |

Pads are numbered left to right. Suggested pad colours for the PATCH mode,
so it can't be mistaken for the Drum layer: top row one colour (patches
1-8), bottom row another (patches 9-16).

Do not edit Pads 3-4 or Faders 2-4: no patch uses them. Pots 4 and Pads 2
only do something in groove; elsewhere they are ignored.

**Settings on the keyboard** (optional; firmware 1.2 or later, "Power On Modes"): pots
**Custom 1**, pads **Drum**, faders **Custom 1**. Then the keyboard always
comes up in the playing layer. Without it, it keeps the pot mode last used
(checked below). Leave "Ext. Feedback" off.

## Playing

| Gesture | What it does, in every patch |
|---|---|
| Shift + top pad 5 | knobs = **SOUND** page (pot mode 1) |
| Shift + top pad 6 | knobs = **MOD** page (pot mode 2; in a patch with no MOD page, its FX page) |
| Shift + top pad 7 | knobs = **FX** page (pot mode 3) |
| Shift + top pad 8 | knobs = pot mode 4: groove's **BEAT** page, duo's **MOD** page, colony's **ANCHOR** page |
| Shift + bottom pad 5 | pads = **PATCH** mode: top row loads patch 1-8, bottom row patch 9-16 (it recalled presets until 2026-12-05) |
| Shift + bottom pad 6 | pads = **PERFORM** mode (pad mode 2; groove only) |
| Shift + the pad marked **Drum** | pads = the playing layer: top row presets 1-8, bottom row performance pads |
| any fader button | acts on **every** press (the light only alternates) |
| hold both buttons left of the pads + a Drum-mode pad | loads patch 1-8 (top pads) or 9-16 (bottom pads) |

Shift + top pad 8 and Shift + bottom pad 6 follow the pattern of modes 1-3
(user guide p. 34-35: Shift + the top pads 5-8 select the pot custom modes,
the bottom pads 5-8 the pad custom modes); not yet checked on the keyboard.

So there are no page buttons and no held two-button chords left for pages,
and the pot mode the Launchkey shows is the page. Patches (Nuno,
2026-12-05: sixteen slots), PATCH mode and the two-button gesture alike:
top row 1 quartet, 2 raw, 3 dexed, 4 groove, 5 freak, 6 grains, 7 aeolian,
8 westcoast; bottom row 9 pads, 10 strings, 11 duo, 12 soliton, 13 dream,
14-16 free. The list is `/slots.txt` on the card (from `patches/slots.txt`;
every patch's Upload to SD Card or Live writes it): a new patch later means
a line there and an upload of that patch only. Without the file, the table
built into each patch (`kSwitchSlots`) decides.

Without this set-up the patches still play: pot mode 1 (factory) reaches
the SOUND page, the Drum pads, faders and buttons work, and the two-button
gesture switches patches. Only the MOD and FX pages and the PATCH pads need
it.

## The common ground

What a control means, as far as the patch has it.

| Control | Meaning in every patch |
|---|---|
| Pot mode 1, knobs 1-2 | LFO rate, LFO depth |
| Pot mode 1, knobs 7-8 | filter cutoff, resonance |
| Pot mode 3, knobs 1-6 | glide, delay time, delay feedback, delay mix, reverb, reverb time |
| Faders 1-4 | the amplitude envelope: attack, decay, sustain, release |
| Fader 6 (raw; quartet fader 8) | INPUT: the board's audio input through the filters (not part of a preset) |
| Fader 9 | volume |
| Fader buttons 3, 5, 6, 7, 8, 9 | LFO wave, glide / portamento / legato, key track, velocity, the effect on/off, next preset |
| Track < > | the patch's main selector (shape, source, engine, tuning, wave, range) |
| Capture MIDI, Click, Undo | dice, tap tempo, back to preset 1 |
| Play | HOLD |
| Quantise | freeze |
| Loop | cycling envelope |
| Pads, Drum mode | top row presets 1-8, bottom row performance pads |
| Device Lock / Select (ch 16 CC 52 / 51), held + a top pad | save the panel as that preset / give the preset its built-in back (`/presets/<patch>.bin` on the card; groove: + NEXT PRESET; not dexed) |

Per patch (pot mode 1 = SOUND knobs 1-8; "same" = the common ground):

| | SOUND knobs 1-8 | pot mode 2 | pot mode 3 | faders 1-8 | buttons 1-9 |
|---|---|---|---|---|---|
| freak | LFO rate, LFO amount, timbre, color, spice, env amt, cutoff, resonance | FX | FX: glide, delay time, fb, mix, reverb, time, diffusion, lowpass | amp ADSR, mod ADSR | filter mode, LFO target, LFO wave, mod > timbre, glide, key track, velocity > cutoff, delay, next preset |
| grains | LFO rate, LFO amount, position, size, spice, env amt, cutoff, resonance | GRAIN | FX (as freak) | amp ADSR, mod ADSR | as freak (4 = mod > position) |
| groove | LFO rate, LFO depth, detune, env amt, attack, release, cutoff, resonance | PROGRESSION: progression, changes, colour, voicing, register, rhythm, variation, length | GROOVE: tempo, delay time, fb, level, reverb level, time, swing, drunk | drum and chord levels, sends, crush | mutes, sub, velocity > cutoff, chorus, next synth preset |
| dexed | LFO rate, LFO depth, brightness, feedback, detune, velocity, cutoff, resonance (they edit the FM voice) | FX | FX (as freak) | carriers' A D S R, modulators' A D S R (centre = the preset) | -, -, LFO wave, -, glide, -, velocity, delay, next preset |
| aeolian | gust rate, gusts, wind, coupling, air, body, bright, ring | FX | FX (as freak) | string diameters | strings on/off, next preset |
| raw | MG rate, LPF<MG, VCO2 pitch, VCO2 level, HPF cutoff, HPF peak, LPF cutoff, LPF peak | MOD: MG shape, pitch<MG, VCO1 level, PW, HPF<MG, HPF<EG2, pitch<EG1, LPF<EG2 | FX: glide, delay time, fb, mix, reverb, time, drive, noise | EG2 A D S R, EG2 hold, INPUT, EG1 attack, release | VCO1 scale, VCO2 wave, MG S&H, VCO2 scale, legato, key track, velocity, delay, next preset |
| quartet | attack, decay, sustain, release, detune, VCA<LFO, LFO delay, env > VCF | MOD: trig rate, S&H depth, feedback, -, bend > VCO, VCF, VCA, vibrato | MOD | LFO rate, VCF<LFO, cutoff, resonance, HPF, VCO<LFO, portamento time, INPUT, volume (8-9: unity at 119, gain above) | wave, sub, LFO wave, noise, ensemble, kybd follow, portamento (under its time fader), env polarity, next preset |
| pads | LFO rate, LFO > cutoff, vibrato, width, env > cutoff, low cut, cutoff, resonance | BUILD: bandwidth, bw scale, stretch, brightness, odd/even, formant, formant depth, harmonics | FX (as freak) | amp ADSR, filter ADSR | filter mode, new take, LFO wave, -, glide, key track, velocity, delay, next preset |
| strings | LFO rate, vibrato, ensemble depth, ensemble speed, split, env > cutoff, cutoff, resonance | FX: width, delay time, fb, mix, reverb, time, diffusion, lowpass | FX | key ADSR; bass, cello, viola, violin | -, -, LFO wave, -, bass split / all, key track, velocity, ensemble, next preset |
| duo | LFO freq, VCF S/H<>LFO, VCF AR<>ADSR, VCF mix<>kybd, VCA AR<>ADSR, VCA gain, VCF freq, resonance (<> = two-sided knob) | VCO 1: coarse, fine, sin<>sq, S/H<>ADSR, PW, PWM LFO<>ADSR | VCO 2: the same, S/H mix; pot mode 4 MOD: saw1<>sq1, noise<>sq2, lag, AR attack, AR release, HPF, INPUT | ADSR; ring/noise, VCO 1, VCO 2; porta | VCO 1 kybd/LF, S/H trig, sync, VCF type, ring/white/pink, saw/sq 1, saw/sq 2, porta, next preset |
| soliton | LFO rate, LFO amount, timbre, color, spice, env amt, cutoff, resonance | FIELD: rate, amount, vel > amount, seed, mod > rate, damp, -, - | FX (as freak) | amp ADSR, mod ADSR | as freak |
| plate | breath rate, breath, morph, material, position, crack, bright, ring | OBJECT: size, spread, modes, hardness, bow speed, pressure, grit, feed tone | FX: width, delay time, fb, mix, reverb, time, diffusion, lowpass | ADSR; mallet, input, bow (or scrape), feed | keys pitch/place, release ring/damp, breath wave, -, mallet, input, bow/scrape, feed +/-, next preset |
| howl | motion rate, motion, matrix, spread, spiral, width, cutoff, resonance | NET: skew, damp, kick, burst, noise, warp, tilt, link | FX: glide, delay time, fb, mix, -, -, -, - (no reverb) | gain ADSR (on the loop gain); feedback, breathe, input, drive | flip, new seed, motion wave, delay, drone, breathe fast, input thru, saturator, next preset |
| colony | TONE: a tone per track (kick, snare, clap, hat, open hat, perc, metal, bass) | LIFE: per track | GROOVE: tempo, delay time, fb, mix, reverb, time, swing, generation (pot mode 4: ANCHOR, hits per track) | the eight tracks' levels | mute each track, next preset |
| dream | drift rate, drift, timbre, color, detune, width, cutoff, resonance | GEN: density, cycle, spread, range, register, mutate, dynamics, shimmer | FX (as freak) | key ADSR; deep, mid, high, air | keys mode, glide, drift shape, delay, deep, mid, high, air (on/off), next preset |
| westcoast | drift rate, drift > timbre, func > timbre, func > FM, uncertainty, glide, LPG bias, bend range (one page) | same page | same page | ratio, FM index, mod shape, timbre, symmetry, rise, fall, LPG decay | LPG mode, ratio snap, func mode, func response, -, MO track, ping, -, next preset |

Where a patch departs from the common ground, it is because the instrument
has no such control: aeolian's faders and buttons are its eight strings, and
westcoast plays its timbre on the faders, as a west-coast panel does.
quartet has the next common ground (2026-12-18, to be carried to the other
patches later): the played controls on the faders, the envelope on SOUND
knobs 1-4, INPUT and volume on faders 8 and 9 (0-119 level, unity at 119,
120-127 gain); its portamento switch is button 7, under the portamento
time fader (the Ensemble on 5): a switch sits under the slider it modifies. The
LFO-like controls stand in where there is no LFO: aeolian's gusts, raw's MG,
westcoast's drift; aeolian's brightness and ring, and westcoast's LPG bias,
stand in for cutoff and resonance.

## Checked on the Launchkey (2026-12-02)

Logged with `aseqdump` with the Launchkey on the laptop (what the keyboard
sends does not depend on the host), after Nuno wrote the modes in
Components:

1. Shift + a pad (top 5, 6, 7; bottom 5; Drum) sends nothing on its own.
2. Pot mode 1 sends CC 21-28, mode 2 CC 41-48, mode 3 CC 51-58, ch 1
   (knobs 1 and 8 checked in each).
3. PATCH pads: top row ch 15, bottom row ch 14, notes 60 62 64 65 67 69 71
   72 (C3..C4 white keys, as Nuno wrote them; `lib/patch_pads.h`), note on
   with velocity > 0, note off, poly pressure. Shift + Drum: top pad 1 sends
   note 40 on ch 10 again.
4. A fader button sends exactly one message per press, alternately 127 and
   0 (CC 11: 127, 0, 127 for three presses). Arm/Select (fader button 9):
   CC 19.
5. The buttons right of the pads: CC 104 (upper) and 105 (lower) on ch
   16, 127 on press and 0 on release. Sustain pedal: CC 64, 127 / 0.
6. Power-on: the pads came up in Drum mode; the pots came up in the pot
   mode last used (mode 2 after a session left there, mode 1 after one left
   on mode 1): the keyboard remembers it (two power cycles observed; the
   "Power On Modes" setting was not looked at). The patches follow
   whichever mode is active, so this only decides which page the knobs
   start on: leave it on Shift + top pad 5 (SOUND).

Sources: Novation's Launchkey MK3 User Guide v6, p. 34-35 (four custom
modes per surface, Shift + pads / fader buttons to select them; Device,
Volume, Pan and Sends modes are not available in standalone), the
Components guide (per-control CC, channel, range, Momentary / Toggle), and
the firmware 1.2 notes (Power On Modes, Ext. Feedback).
