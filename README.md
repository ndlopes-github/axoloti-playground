<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/img/banner-dark.svg">
    <img alt="axoloti-playground: sixteen instruments on the Launchkey's PATCH pads, top row 1 to 8, bottom row 9 to 16" src="docs/img/banner-light.svg" width="100%">
  </picture>
</p>

<p align="center">
  <b>A portable, versatile instrument for rehearsal, experiments, live and studio work.</b><br>
  An original Axoloti Core and a Novation Launchkey 49 MK3: sixteen instruments on the SD card,<br>
  switched from the pads, every control mapped, one layout for all. No laptop on stage.
</p>

<p align="center">
  <a href="https://ndlopes-github.github.io/axoloti-playground/"><b>▶&nbsp;Listen in the browser</b></a> &nbsp;·&nbsp;
  <a href="docs/cheatsheets.pdf">Manuals (PDF)</a> &nbsp;·&nbsp;
  <a href="docs/cheatsheets_ipad.pdf">iPad edition</a> &nbsp;·&nbsp;
  <a href="docs/overlays_strips.pdf">Label strips</a> &nbsp;·&nbsp;
  <a href="docs/overlays.pdf">Overlays</a>
</p>

> [!IMPORTANT]
> **Work in progress.** Some patches already sound very good; others do not
> yet: many presets are still set from what the parameters mean, not tuned by
> ear, and the patches keep changing.

> [!NOTE]
> **The demos are host sound, not the board.** Every file in `docs/audio/` is
> rendered on a computer from the patch's own code (the same C++, sample rate
> and block size the board runs; `make demos`, `tools/make_demos.sh`). None is
> a recording of the Axoloti: on the board the sound also passes through its
> converter and output stage, and a patch with effects has them. The presets
> demos play every preset in turn, in pad order; the tours move the controls
> as a hand would, with the MIDI the Launchkey sends. All are dry (no delay or
> reverb) unless said, each file normalised to a peak of -1 dBFS (the levels
> within a file as the patch plays them, not between patches).

> [!TIP]
> **Inspired, not replicas.** Each patch names what inspired it: an
> instrument, a technique or an idea. None is meant as an exact replica:
> each keeps what makes the original worth playing and changes the rest to
> suit one small board and the Launchkey's controls.

## Built for

| | |
|---|---|
| 🎛️ **Rehearsal**<br>Power on and play: quartet starts from the card; the other fifteen are one gesture away on the PATCH pads. | 🧪 **Experiments**<br>dream composes by itself, howl sings through feedback, colony's patterns live, aeolian is physics you play. |
| 🎤 **Live**<br>One layout for every instrument, presets on the Drum pads, HOLD on Play, four grooveboxes that loop, vary, dirty and chop what you play. | 🎚️ **Studio**<br>The audio input runs through quartet's and raw's filters and into howl's resonances; 136 FM voices, spectral pads, string ensembles. |

## The sixteen instruments

Pads 1–8 are the top row of the PATCH pads, 9–16 the bottom row, in four groups of four.
**▶** opens the instrument on the listening page; *presets* and *tour* are the MP3s (host renders).

| Pad | Instrument | Voices | Listen |
|:-:|---|:-:|---|
| | **Analog emulations** | | |
| **1** | **quartet**: four-voice analog-style polysynth; the audio input straight out or through its filters; the startup patch<br><sub>Inspired by the Roland Jupiter-4 (four voices, its ensemble, S&H and assign modes), with the VCA gate switch of the Juno</sub> | 4 | [▶](https://ndlopes-github.github.io/axoloti-playground/#quartet) [presets](docs/audio/quartet.mp3) · [tour](docs/audio/quartet_tour.mp3) |
| **2** | **raw**: two-oscillator monosynth with a high-pass and a low-pass that scream; filters the audio input<br><sub>Inspired by the Korg MS-20: its two filters, after T. E. Stinchcombe's study of the MS-10/MS-20 circuits</sub> | mono | [▶](https://ndlopes-github.github.io/axoloti-playground/#raw) [presets](docs/audio/raw.mp3) · [tour](docs/audio/raw_tour.mp3) |
| **3** | **duo**: duophonic two-oscillator synth, sync, a ring modulator, sample and hold, a filter in two types<br><sub>Inspired by the ARP Odyssey: its duophonic keyboard, sync, ring modulator, S/H and both filter revisions, after Paul Till's notes on them</sub> | 2 | [▶](https://ndlopes-github.github.io/axoloti-playground/#duo) [presets](docs/audio/duo.mp3) · [tour](docs/audio/duo_tour.mp3) |
| **4** | **strings**: divide-down string ensemble, every key sounds, four sections as drawbars, a three-phase ensemble<br><sub>Inspired by the divide-down string ensembles of the 1970s as a family (the Solina, the Korg Delta and their kin), not one machine</sub> | 12 keys | [▶](https://ndlopes-github.github.io/axoloti-playground/#strings) [presets](docs/audio/strings.mp3) · [tour](docs/audio/strings_tour.mp3) |
| | **Digital** | | |
| **5** | **dexed**: 6-operator FM on Dexed's engines, 136 voices of electric pianos, poly brass and FM basses<br><sub>Inspired by the Yamaha DX7, through the engines of the Dexed plugin; the voices are DX7 patches</sub> | 6 | [▶](https://ndlopes-github.github.io/axoloti-playground/#dexed) [presets](docs/audio/dexed.mp3) · [tour](docs/audio/dexed_tour.mp3) |
| **6** | **freak**: multi-engine digital synth, 34 oscillator shapes, filter, two envelopes, LFO, delay, reverb<br><sub>Inspired by the Arturia MicroFreak; its oscillators are Mutable Instruments Braids (the original code)</sub> | 3 | [▶](https://ndlopes-github.github.io/axoloti-playground/#freak) [presets](docs/audio/freak.mp3) · [tour](docs/audio/freak_tour.mp3) |
| **7** | **pads**: spectral pads from wavetables the board builds itself, bandwidth and brightness live<br><sub>Inspired by the PADsynth algorithm of Nasca Octavian Paul (ZynAddSubFX)</sub> | 5 | [▶](https://ndlopes-github.github.io/axoloti-playground/#pads) [presets](docs/audio/pads.mp3) · [tour](docs/audio/pads_tour.mp3) |
| **8** | **grains**: granular synth on samples from the SD card<br><sub>Inspired by the MicroFreak's granular engines, and granular synthesis in general</sub> | mono, 20 grains | [▶](https://ndlopes-github.github.io/axoloti-playground/#grains) [presets](docs/audio/grains.mp3) · [tour](docs/audio/grains_tour.mp3) |
| | **Experimental, dreamy, drony** | | |
| **9** | **westcoast**: complex oscillators into low-pass gates<br><sub>Inspired by Buchla's 259 complex oscillator, 292 low-pass gate, 281 function generator and 266 Source of Uncertainty</sub> | 4 | [▶](https://ndlopes-github.github.io/axoloti-playground/#westcoast) [presets](docs/audio/westcoast.mp3) · [tour](docs/audio/westcoast_tour.mp3) |
| **10** | **howl**: a feedback network that sings by itself, six loops tuned by the keys<br><sub>Inspired by feedback delay networks and feedback instruments: sound that sustains itself through a loop</sub> | 6 loops | [▶](https://ndlopes-github.github.io/axoloti-playground/#howl) [presets](docs/audio/howl.mp3) · [tour](docs/audio/howl_tour.mp3) |
| **11** | **dream**: generative, it plays by itself, slowly, with no beat; a touch sets the harmony<br><sub>Inspired by music from loops of unrelated lengths that never line up again, the idea behind Brian Eno's <i>Music for Airports</i></sub> | 12 | [▶](https://ndlopes-github.github.io/axoloti-playground/#dream) [presets](docs/audio/dream.mp3) · [tour](docs/audio/dream_tour.mp3) |
| **12** | **aeolian**: wind harp, eight strings driven by the wind<br><sub>Inspired by the aeolian harp, a string instrument played by the wind (the wake-oscillator model of Facchinetti and de Langre)</sub> | 8 strings | [▶](https://ndlopes-github.github.io/axoloti-playground/#aeolian) [presets](docs/audio/aeolian.mp3) · [tour](docs/audio/aeolian_tour.mp3) |
| | **Grooveboxes** | | |
| **13** | **groove**: real-time looper, a drum-machine kit in 16 broken-beat styles, three more banks of 16 (jungle and drum and bass; soul, funk, hip-hop and broken beat; hip-hop and trip-hop) on kits of your own, and a chord synth<br><sub>Inspired by MPC-style pads, swing and loop recording, broken beat, jungle and drum and bass, soul, funk, hip-hop and trip-hop; the chord synth after the Juno and the Prophet</sub> | 4 + drums | [▶](https://ndlopes-github.github.io/axoloti-playground/#groove) [loop](docs/audio/groove_demo.mp3) · [16 styles](docs/audio/groove_tour.mp3) · [bank 2](docs/audio/groove_jungle.mp3) · [bank 3](docs/audio/groove_soul.mp3) · [bank 4](docs/audio/groove_hiphop.mp3) · [perform](docs/audio/groove_perform.mp3) · [jazz](docs/audio/groove_jazz.mp3) |
| **14** | **colony**: a groovebox whose patterns live, a cellular automaton plays eight synthesized tracks<br><sub>Inspired by Conway's Game of Life and its relatives (HighLife, Seeds, Day & Night) as a sequencer, Euclidean rhythms (Toussaint) as anchors, and the groovebox</sub> | 8 tracks | [▶](https://ndlopes-github.github.io/axoloti-playground/#colony) [presets](docs/audio/colony.mp3) · [tour](docs/audio/colony_tour.mp3) |
| **15** | **grit**: a dirty drum-and-bass box: 16 pads of drum-machine samples and a mono bass in two-bar patterns, crushed, flanged and driven<br><sub>Inspired by the Boss DR-202 (drums and a bass in patterns, with a lo-fi edge); drum and bass, jungle and broken beat</sub> | mono bass + 6 drums | [▶](https://ndlopes-github.github.io/axoloti-playground/#grit) [presets](docs/audio/grit.mp3) · [tour](docs/audio/grit_tour.mp3) |
| **16** | **chop**: a one-bar loop sculpted on the keys: slices, repeats, reverses and tape stops while the loop runs on underneath, with 16 hits on the pads<br><sub>Inspired by PSI Drum 2, the drum machine for Jeskola Buzz with an effect on every step, and the breakbeat chopped on a sampler</sub> | a loop + 6 hits | [▶](https://ndlopes-github.github.io/axoloti-playground/#chop) [patterns](docs/audio/chop.mp3) · [tour](docs/audio/chop_tour.mp3) |

The printed reference is [`docs/cheatsheets.pdf`](docs/cheatsheets.pdf): a
cover page with the shared layout, then a short manual for each instrument.
For reading on an iPad, [`docs/cheatsheets_ipad.pdf`](docs/cheatsheets_ipad.pdf) has
the same text on pages the size of the screen (landscape). It opens on the
PATCH pads drawn as sixteen tiles: tap the pad you tapped on the Launchkey
and that patch's panel opens, with every knob page, fader and pad labelled;
◀ patches, bottom left of every page, brings the tiles back.
[`docs/overlays.pdf`](docs/overlays.pdf) holds cut-out overlays that label
the controls on the Launchkey itself; [`docs/overlays_strips.pdf`](docs/overlays_strips.pdf)
has the same labels as strips that lie between the rows of controls.

<details>
<summary><b>Contents</b></summary>

1. [What you need](#1-what-you-need)
2. [One-time set-up](#2-one-time-set-up)
3. [Playing](#3-playing)
4. [The instruments](#4-the-instruments)
5. [Troubleshooting](#5-troubleshooting)
6. [For developers](#6-for-developers)
7. [Licence](#7-licence)

</details>

---

## 1. What you need

**Hardware**

- An original Axoloti Core (not a Ksoloti board).
- A Novation Launchkey 49 MK3 on the Axoloti's USB *host* port. The board
  powers it.
- A microSD card in the Axoloti. Its other contents are left alone: uploads
  only add files.
- An audio output. quartet, raw and howl also use the audio input.
- Optional: a sustain pedal on the Launchkey. Every patch holds its keys with it but aeolian (its keys retune the harp, which rings on) and colony.

**Software, on a computer, for setting up only**

- **Ksoloti Patcher 1.1.0**, in Firmware Mode *Axoloti Core*. Version 1.1.0
  is needed for its 64 KB SRAM3 patch region (1.0.12 gives patches 44 + 8 KB).
- **Novation Components**, to write the Launchkey's custom modes once. On
  Linux the desktop app does not exist; use the web version in Chrome,
  Chromium, Edge or Opera, which have Web MIDI. Firefox cannot reach the
  Launchkey.

---

## 2. One-time set-up

### 2.1 The patcher

1. Install the Ksoloti Patcher and run `platform_linux_x64/add_udev_rules.sh`.
   Set *File → Preferences → Firmware Mode* to **Axoloti Core**, then restart.
2. Register this repository as a library: *Preferences → Libraries → Add*,
   type local, or add this to `ksoloti.prefs` while the patcher is closed:
   ```xml
   <filelib>
     <Id>axoloti-playground</Id>
     <Type>local</Type>
     <LocalLocation>/path/to/axoloti-playground</LocalLocation>
     <Enabled>true</Enabled>
   </filelib>
   ```
   The patches refer to their objects by name. Relative object paths do not
   resolve inside embedded subpatches.
3. Flashing the 1.1.0 firmware over 1.0.12 needs Rescue Mode (DFU). If the
   board's S1 button is hard to reach, see [`tools/axo_dfu`](#toolsaxo_dfu).

### 2.2 The Launchkey (Novation Components)

Plug the Launchkey into the computer, open Components, select the Launchkey
MK3 and open **Custom Modes**. Set every control's channel explicitly, not
"Global". Full details: [`docs/launchkey_custom_modes.md`](docs/launchkey_custom_modes.md).

| Custom mode | Controls | Send | Channel |
|---|---|---|---|
| Pots 1 (SOUND) | knobs 1–8 | CC 21–28 (the factory mode: check, don't change) | 1 |
| Pots 2 (MOD) | knobs 1–8 | CC 41–48 | 1 |
| Pots 3 (FX) | knobs 1–8 | CC 51–58 | 1 |
| Pots 4 (groove's BEAT, duo's MOD, colony's ANCHOR, grit's GRIT) | knobs 1–8 | CC 81–88 (not 61–68: CC 64 is the pedal) | 1 |
| Pads 1 (PATCH) | top row, momentary | notes C3 D3 E3 F3 G3 A3 B3 C4 (MIDI 60–72, the white keys) | 15 |
| | bottom row, momentary | the same notes | 14 |
| Faders | leave the factory mode | faders CC 71–79, buttons CC 11–19 (Toggle) | 1 |

Do not edit Pots 4, Pads 2–4 or Faders 2–4. The custom modes are stored in
the keyboard; plug it back into the Axoloti afterwards. Without this set-up
the patches still play, but the MOD and FX knob pages and the PATCH pads
need it. The set-up was checked message by message on 2026-12-02 (the
results are in the same document).

### 2.3 The SD card

Open each patch (`patches/<name>/<name>_v1.axp`) in the patcher, with the
board connected, and use **Upload to SD Card**. That writes:

- `/<name>_v1/patch.bin`, the patch, which the switcher loads;
- `/slots.txt`, the switcher's slot list (from `patches/slots.txt`; every
  patch writes it, and skips it when the card's copy is the same);
- the files a patch needs: `/grains/*.wav` (grains), `/kit/*.wav` (groove; and your own, never written by an upload: `/mykit`, `/kit2` ... `/kit16`),
  `/dexed/*.syx` (dexed);
- a dated backup of the patch source (`*.axp.backup…`), which the patcher
  adds on every upload.

Then use **Upload to SD Card as Startup** on quartet (`/start.bin`): that is
the patch the board starts when the card is in. Upload quartet both ways,
since its pad (1) loads `/quartet_v1/patch.bin`, not `/start.bin`.

Every patch carries the patch switcher. At each switch it reads the slot
list on the card, `/slots.txt`: one line per slot, 1–16 in order, a folder
name (`quartet_v1` loads `/quartet_v1/patch.bin`) or `-` for a free slot;
`#` starts a comment, blank lines count as free slots. Without the file the
list built into each patch decides. So a new patch later means a line in
`patches/slots.txt` and an upload of that patch alone (its upload writes the
new list). The 16-slot switcher itself (2026-12-05) changed the code in
every patch: upload all of them once more, quartet both ways.

Without a card, the board starts the patch stored in its own flash (freak).
To reach the card from the computer, use *Board → Enter Card Reader Mode*.

Saved presets (3.2) go in `/presets/<patch>.bin`, a folder no upload
writes or deletes: re-uploading a patch keeps them. To go back to the
built-in presets, delete that patch's file (or use Device Select + the pad,
one preset at a time). A save writes `<patch>.new`, reads it back, then
renames it over `<patch>.bin`; a power cut at any point leaves one of the
two whole, and the patch loads the newer good one.

---

## 3. Playing

### 3.1 Switching instruments

- **PATCH pad mode**: press **Shift + bottom pad 5**. The top row then loads
  instrument 1–8, the bottom row instrument 9–16 (the table above).
  **Shift + the pad marked Drum** goes back to playing; its top pads are the
  presets.
- Or, from the playing layer: **hold both buttons left of the pads and tap a
  pad**: a top pad loads 1–8, a bottom pad 9–16.

A free slot, or a patch that is not on the card, is ignored (the patcher log
says so when it is connected). Patches with files (grains, groove, dexed) play at once and
load their files in the background.

### 3.2 The shared layout

All the instruments use one layout, so the same control does the same
kind of thing everywhere. Where an instrument has no such control, the
nearest one stands in (see its cheat sheet).

| Control | What it does |
|---|---|
| **Knob pages** | the pot mode is the page: Shift + top pad **5** = SOUND, **6** = MOD, **7** = FX. An instrument without a MOD page puts FX on pot mode 2 too. The Launchkey's screen shows the mode. |
| Faders 1–4 | LFO rate, LFO depth, cutoff, resonance: the controls played most are on sliders |
| Faders 5–8 | the instrument's other played controls (levels, timbre, portamento); fader 8 INPUT, the board's audio input, where the instrument has one |
| Fader 9 | volume |
| SOUND knobs 1–4 | the amplitude envelope: attack, decay, sustain, release (a second envelope on knobs 5–8) |
| FX knobs 1–6 | glide, delay time, feedback, mix, reverb, reverb time |
| Fader buttons | 1 LFO wave (under LFO rate), 5 glide, 6 key track, 7 velocity, 8 the effect on/off, 9 (Arm/Select) next preset. Every press acts; the light only alternates. |
| Track ◀ ▶ | the instrument's main selector (shape, source, algorithm, tuning, wave, range) |
| Capture MIDI, Click, Undo | dice (random sound), tap tempo, back to preset 1 |
| Play, Quantise, Loop | HOLD, freeze, cycling envelope |
| Pads (Drum mode) | top row: presets 1–8; bottom row: performance pads, while held, harder = more |
| Device Lock / Device Select, held + a top pad | save the panel as that preset / give the preset its built-in back |
| Mod wheel, pitch bend | more LFO (or vibrato), bend ±2 semitones |

The layout came from quartet (2026-12-18): sliders are easier to play in
real time than knobs, so the faders carry what moves during a piece and the
knobs what is set and left. A switch sits under the fader it modifies.
The exceptions: the grooveboxes (groove, colony, grit) keep the mix on the
faders and groove's transport runs its loop; aeolian's faders and buttons
are its eight strings; westcoast plays its timbre on the faders; chop is
played on the keys (section 4, chop), its faders tempo, pitch, levels and the loop's
sound; dexed's
controls edit the FM voice. quartet's VOLUME and INPUT are level up to 119
(unity) and gain from 120 to 127; the other instruments' volume is as it
was.

**Pickup.** After a preset or page change, a knob or fader keeps the stored
value until you move it past that value; then it follows. Nothing jumps.

**Your own presets.** Hold **Device Lock** (right of the knobs) and tap a
top pad: the panel as it is becomes that preset. Hold **Device Select** and
tap it: the built-in preset comes back. groove saves its synth preset with
NEXT PRESET instead of a pad (the current one); dexed saves nothing. A save
holds what a preset sets (knobs, faders, switches; colony also its grid as
it is, howl its three notes, dream its harmony, and the generative patches
their seed), not the volume, the INPUT fader or held keys. Saves live on the card in `/presets/<patch>.bin`, written in
the background (about 0.1 s); power-on and the pad recall them. Uploading
a patch again keeps them, and a later version of a patch still reads them:
each value is stored under a tag naming its control, so a new control
starts at its built-in value and only a removed one is lost. freak started
from flash (no card) has no saves.

**Power-on.** The pads come up in Drum mode. The knobs come up in the pot
mode last used, so leave the Launchkey on pot mode 1 (Shift + top pad 5)
before switching off.

### 3.3 Cheat sheets and overlays

- [`docs/cheatsheets.pdf`](docs/cheatsheets.pdf): page 1 is the shared
  layout and each instrument on it; then a short manual per instrument, in
  the switcher's order: quartet 2–5, raw 6–9, dexed 10–14 (page 13 lists
  all its voices), groove 15–18, freak 19–22, grains 23–26, aeolian 27–30,
  westcoast 31–34. Each starts with the panel and a quick start. Landscape
  A4.
- [`docs/cheatsheets_ipad.pdf`](docs/cheatsheets_ipad.pdf): the same, for an iPad
  (9th generation, landscape): each page is the screen at its real size
  (208 × 156 mm), so the text shows at the size it has on paper, in two
  columns, the panel across the page. The contents link to each
  instrument, every page links back to the contents (bottom left), and
  the bookmarks list each instrument's chapters. Built from the same
  sources as the A4 version (`docs/sheet_layout.tex`).
- [`docs/overlays.pdf`](docs/overlays.pdf): two blocks per instrument, one
  for the knobs and pads, one for the faders and their buttons. Print at
  100 % (a 100 mm ruler on each page checks it), cut out the grey windows
  and the outline, and lay them over the panel. The spacing was measured on
  the unit: knob 1 → knob 8 = 165 mm, fader 1 → Master = 195 mm, centre to
  centre. If the windows drift on another unit, measure those two and set
  `\Pmm` (a seventh) and `\Fmm` (an eighth) in `docs/overlays.tex`.
- [`docs/overlays_strips.pdf`](docs/overlays_strips.pdf): the same labels as
  strips, three per instrument and a card (3 pages): A between the knobs and
  the top pads (knob labels by pot mode, preset names), B under the bottom
  pads, C between the fader slots and their buttons; the card holds Track,
  the wheels, the PATCH pads and the transport. Print at 100 % and cut along
  the outlines; page 3 says where each strip goes. Both versions read their
  labels from `docs/overlay_labels.tex` and the spacing from `\Pmm` / `\Fmm`.

### 3.4 With the computer connected

With the patcher open and a patch live, the instruments log what they do in
the patcher's window: the knob page, the preset, a knob catching up, the
dexed voice and engine, a CC that has no function. The log is rate-limited
(one message per burst).

---

## 4. The instruments

Each instrument has a full map on its cheat-sheet pages. Presets marked
"not tuned by ear" were set from the parameter meanings.

### 1 quartet

> **Inspired by** the Roland Jupiter-4 (four voices, its ensemble, S&H and assign modes), with the VCA gate switch of the Juno. Not a replica.

`patches/quartet/quartet_v1.axp`, the startup patch. A four-voice
analog-style polysynth: a VCO (triangle at power-on, square, pulses of 40, 20
and 10 % as the original's, PWM, saw), a sub-oscillator in four levels, noise and the audio input (the
INPUT fader: each held key filters the input through its voice), a 1-pole
high-pass and a 4-pole low-pass. The original's resonance self-oscillates
from 7-8 of 10 (its service notes); here the RESONANCE fader is an even
rise of the peak at the cutoff to +24 dB at 119, and its top steps,
120-127, are the original's from that onset to the top: the filter sings
on its own. CUTOFF ends at 10 kHz (2026-12-18: the controls were too touchy
to play). An OTA first
stage that slews loud edges is in the code but off: four voices with it took
90.5-93.5 % DSP. At power-on the audio input goes straight out, unchanged
(INPUT BYPASS, bottom pad 1), so the board works as a mixer for an external
instrument, and the presets are the card's bank SET1.
One ADSR per voice drives the cutoff (either polarity) and the VCA, or the
VCA follows the gate. One LFO with a delay, a sample-and-hold on the cutoff,
the Ensemble (a stereo chorus), POLY or UNISON (a solo, all four voices on the
last key; UNISON 2 in fifths), portamento at a steady rate as the
original's (up to 1 s an octave). The voices are exactly in tune; DRIFT
(MOD knob 4, 0 in every preset) lets each wander slowly, up to ±3 cents. No arpeggiator
(the Launchkey has one) and no delay or reverb (an external pedal). Presets
2–8 not tuned by ear.

Listen (host render): [`docs/audio/quartet.mp3`](docs/audio/quartet.mp3) (0:45): the eight
presets, each C minor 7, F minor 7 and a four-note line, with the Ensemble
where the preset has it.

Tour (host render): [`docs/audio/quartet_tour.mp3`](docs/audio/quartet_tour.mp3) (1:12): 0:00 WAVE stepped through triangle, square, pulse, PWM and saw, then SUB; 0:10 CUTOFF, RES to its top, ENV>VCF and DECAY on a bass line; 0:23 ENSEMBLE off, then on, with VCF<LFO and LFO RATE; 0:34 S&H: TRIG RATE slower and faster, S&H DEPTH deeper, then S&H off; 0:45 UNISON 1 with DETUNE wider and PORTA longer; 0:55 UNISON 2: a line in fifths, returning to a held C; 1:02 stabs on VCA GATE, ENV polarity flipped, VCA GATE off, HPF up.

### 2 raw

> **Inspired by** the Korg MS-20: its two filters, after T. E. Stinchcombe's study of the MS-10/MS-20 circuits. Not a replica.

`patches/raw/raw_v1.axp`. A two-oscillator monosynth. VCO1 (triangle,
saw, pulse with width, noise) and VCO2 (saw, square, narrow pulse, ring)
go through a resonant high-pass (6 dB/oct) and a resonant low-pass (12
dB/oct), both a Sallen-Key circuit with diodes in its signal path, so loud input
distorts and holds the resonance down; DRIVE sets how hard the mixer drives
them; self-oscillating from 91 % of PEAK. Then the VCA. An MG, EG1 and EG2
modulate pitch and both cutoffs. The audio input joins the mixer at the
INPUT fader (8), so it goes through both filters. Mono keys with last-note
priority, legato and hold. The faders play the MG, both filters and VCO2's
pitch; three knob pages (SOUND: the envelopes and VCO2's level, MOD, FX); the pads are
presets and gestures (scream, open, dive, S&H). The presets are eight round
leads (2026-12-03), three of them with the LPF on the MG's sample and hold,
all without reverb and with the delay off; not tuned by ear.

Listen (host render): [`docs/audio/raw.mp3`](docs/audio/raw.mp3) (1:04): the eight presets,
each eight overlapping keys and a held one.

Tour (host render): [`docs/audio/raw_tour.mp3`](docs/audio/raw_tour.mp3) (0:55): 0:00 LPF CUT closed and opened, LPF PEAK to the edge of self-oscillation; 0:09 HPF PEAK and HPF CUT against a falling LPF CUT: two peaks, legato; 0:18 MG S&H stepping the low-pass: MG RATE slower then fast, LPF<MG deeper; 0:27 DRIVE up, then the SCREAM pad pressed harder; 0:36 GLIDE longer, VCO2 PITCH from a fifth to unison to a minor third; 0:45 PITCH<EG1 zaps with a longer EG1 ATTACK, then VCO2 on RING.

### 3 dexed

> **Inspired by** the Yamaha DX7, through the engines of the Dexed plugin; the voices are DX7 patches. Not a replica.

`patches/dexed/dexed_v1.axp`. Six voices of 6-operator FM on the engines of
Dexed, with two engines to choose from (**fader button 3**, for new notes):
**Modern** (msfa, at power-on) and **Mark I** (Dexed's own default).

- **136 voices in groups of 8.** Group 0 is eight favourites built in:
  three factory electric pianos (E.PIANO 1–3), three more electric pianos and
  two poly brass voices. Then four cartridges from the card (`/dexed`):
  **E-PIANOS**, **E-PIANOS 2**, **POLY BRASS**, **FM BASSES**, 32 each (4
  groups), the most widespread distinct sounds of each kind in a public-domain
  voice library (see the licence section).
  The dexed manual in the cheat sheets lists them all.
- **Choosing a voice:** top pads = voices 1–8 of the current group; the two
  buttons right of the pads = previous / next group; bottom pads 5–8
  = the first voice of each cartridge; Arm/Select = the next voice, through
  all 136; Undo = favourite 1.
- **Editing the voice** (a new voice undoes the edits): faders 1–8 LFO
  rate, LFO depth, cutoff and resonance of an output low-pass (open and
  0 = bypassed), brightness (the modulators' levels), feedback, detune,
  velocity sensitivity. SOUND knobs 1–4 the carriers' envelope, 5–8 the
  modulators'; the centre is the voice as stored. Track ◀ ▶ steps through
  the 32 algorithms; Capture MIDI rolls algorithm, feedback, brightness and
  detune.
- Sustain pedal and HOLD (Play); bottom pads 1–4: sustain, vibrato
  (pressure), delay throw, reverb swell.
- **Your own cartridges:** any 32-voice `.syx` from Dexed placed in
  `/dexed` (8.3 file names) loads too, up to 12, in name order. Avoid voices
  that use amplitude modulation (AMS): each such operator costs about a
  voice's worth of processing, and six notes can overload the board.

Listen (host render): [`docs/audio/dexed.mp3`](docs/audio/dexed.mp3) (0:42): the eight
favourites (top pads), each Fm9, Bb13 and a short line, on the Modern engine (the power-on engine).

Tour (host render): [`docs/audio/dexed_tour.mp3`](docs/audio/dexed_tour.mp3) (0:57): cartridge voices beyond the favourites: 0:00 WURLIZER 1 (E-PIANOS) comping with a bass and a line, 0:11 'Rhodes!!! (E-PIANOS 2) with BRIGHT up, then down, 0:22 "PROPHET 5" (POLY BRASS) stabs, then the carriers' ATTACK and RELEASE knobs up for swells, 0:34 SYN.BASS 1 (FM BASSES): a bass line, then the modulators' DECAY knob and BRIGHT up, 0:45 "Prophet 8" (POLY BRASS) chords under the output filter: RESONANCE up, CUTOFF down and up again.

### 4 groove

> **Inspired by** MPC-style pads, swing and loop recording, broken beat, jungle and drum and bass; the chord synth after the Juno and the Prophet. Not a replica.

`patches/groove/groove_v1.axp`. A real-time looper for drums and chords. The
pads play a kit of 16 dry drum-machine sounds (TR-808, 909, 707, 727; CC0,
`objects/kit_bb/`; a sound of your own, `/mykit/NN_name.wav` on the card,
replaces pad NN, and uploads never touch `/mykit`; no bank-1 style plays pad 11, so
it is free for one); the keys play a 4-voice analog-style synth (saw, triangle, pulse or sine on Track <, the LFO moving its shape on
Track >, LFO rate and depth on knobs 1-2, a lo-fi CRUSH on fader 8). The transport runs the loop (4 bars): record, overdub, capture,
undo, quantise, click (40-180 BPM). Drums can also be written in 16
broken-beat styles with variations (bruk, swung, percussion, half time, four
to the floor): a 4-bar loop, its last bar with a fill; a style sets tempo,
swing and drunk too. The styles come in banks of 16: both buttons right of
the pads held + pad n pick bank n, then the STYLE button + a pad writes that
bank's style. Bank 1 is the broken beat above; bank 2 jungle (pads 1-8) and
drum and bass (9-16) at 160-175 BPM; bank 3 soul and funk (1-6), hip-hop
(7-11) and broken beat on an acoustic kit (12-16) at 82-122 BPM; bank 4
hip-hop (1-8) and trip-hop (9-16) at 70-98 BPM. Banks 5-16 are room for
more (refused until they have styles). Bank b's styles play kit b, your own
sounds in `/kit<b>/NN_name.wav` on the card (uploads never touch those
folders; a pad without a file plays the first kit's, so a bank works
without one), and a bank-1 style brings the first kit back. Banks 2-4 write
pad 11 for a sound of the kit's own, once a phrase, optional.
The faders are the mix: drum groups, chords, effect
sends (the drums start dry). Knob pages: SYNTH (pot mode 1), PROGRESSION
(pot mode 2: the patch plays chord progressions on the loop's clock: eleven
progressions of four chords, or WANDER (major, minor or soft), a new one each cycle drawn chord by
chord from the harmonic functions; how often the chords change, their
colour (triads to thirteenths), voicing (close, drop 2, spread, fourths;
each chord moves as little as it can from the last), register, a rhythm of
16ths, variation (substitutions, a ii before a dominant, chromatic chords)
and length; the lowest octave of keys sets the key, the keys above play
over the chords), GROOVE (pot mode 3). Two more Launchkey custom modes
(`docs/launchkey_custom_modes.md`): the BEAT knob page (pot mode 4: density,
evolve, ghosts, accent, hat swing, kick and snare tune, hat decay) and the
PERFORM pads (pad mode 2: busy, sparse, beat repeat, fill, kills, four
scenes, variation).

Listen (host renders: the kit and the synth as the board computes them, with delay and reverb on the
chords):

- [`docs/audio/groove_demo.mp3`](docs/audio/groove_demo.mp3) (1:14): chords
  recorded over "broken beat" in the first loop, then one 4-bar loop per
  setting: 0:08 as written, 0:16 SPARSE, 0:24 BUSY, 0:32 EVOLVE, 0:40 a
  variation, 0:48 the recorded chords erased and PROGRESSION 1 (ii–V–I–VI)
  in E♭ played by the patch, 0:56 pushed changes in drop 2 on an off-beat
  rhythm, 1:04 WANDER major: two chords a bar, thirteenths, spread, eighths.
  (`./tests/render_groove out.wav objects/kit_bb 0 demo`)
- [`docs/audio/groove_tour.mp3`](docs/audio/groove_tour.mp3) (2:15): the 16
  styles in pad order, one loop each, drums only.
  (`./tests/render_groove out.wav objects/kit_bb 0 tour`)
- [`docs/audio/groove_jungle.mp3`](docs/audio/groove_jungle.mp3) (1:39): bank
  2, the 16 jungle and drum and bass styles in pad order, one loop each,
  drums only, on the repo's kit (the board plays them on `/kit2`, your own
  sounds, which the repo does not hold).
  (`./tests/render_groove out.wav objects/kit_bb 0 jungle [kits folder]`,
  a folder holding `kit2` ... `kit16` as the card does)
- [`docs/audio/groove_soul.mp3`](docs/audio/groove_soul.mp3) (2:43): bank
  3, soul and funk, hip-hop and broken beat, the same way (the board: `/kit3`).
  (`./tests/render_groove out.wav objects/kit_bb 0 soul [kits folder]`)
- [`docs/audio/groove_hiphop.mp3`](docs/audio/groove_hiphop.mp3) (3:12): bank
  4, hip-hop and trip-hop, the same way (the board: `/kit4`).
  (`./tests/render_groove out.wav objects/kit_bb 0 hiphop [kits folder]`)
- [`docs/audio/groove_perform.mp3`](docs/audio/groove_perform.mp3) (1:06): chords recorded over broken beat in the first loop, then the synth and the performance controls: 0:08 WAVE triangle, 0:12 pulse with SHAPE 2 (the LFO moves its width), 0:16 sine with SHAPE 3 and LFO RATE rising, 0:24 saw with LFO DEPTH on the cutoff, 0:28 CRUSH; 0:32 BEAT page: KICK TUNE down, SNARE TUNE up, HAT DECAY short; 0:40 PERFORM pads: REPEAT 1/4, 1/8, 1/16, 0:44 KILL KICK and SNARE, then FILL; 0:48 SCENE 1 stored and broken congas written, 0:56 SCENE 1 back on the bar line, 1:00 SCENE 2.
  (`./tests/render_groove out.wav objects/kit_bb 0 perform`)
- [`docs/audio/groove_jazz.mp3`](docs/audio/groove_jazz.mp3) (1:08): the PROGRESSION page, nothing recorded: four broken-beat styles, each under a progression in four-note voicings that the patch plays itself, two loops each: 0:00 ii–V–I–VI in C (Dm9 G9 Cmaj9 A7alt, rootless, close) over broken ride, synth dark keys, 0:08 struck on the pushes with a short LENGTH; 0:16 i–iv–♭VII–♭III in F (a low F sets the key: Fm7 B♭m7 E♭7 A♭maj7 in drop 2) over broken deep, soft pad, 0:24 a melody on the keys above, the chords giving up their fifth and root to it; 0:33 IV–iii–ii–V in D, pushed, in fourths, over broken triplet, reso sweep, 0:41 on eighths with VARIATION; 0:49 WANDER minor in C, two chords a bar, thirteenths spread over the root, over broken dusty, warm brass, 0:57 on the 16th figure with VARIATION 1 and CRUSH.
  (`./tests/render_groove out.wav objects/kit_bb 0 jazz`)

### 5 freak

> **Inspired by** the Arturia MicroFreak; its oscillators are Mutable Instruments Braids (the original code). Not a replica.

`patches/freak/freak_v1.axp`. Three voices, each a digital
oscillator with 34 shapes (Track ◀ ▶) into a state-variable filter (low,
band or high pass) with an amplitude envelope (SOUND knobs 1–4), a
modulation envelope (SOUND knobs 5–8, to cutoff and timbre) and glide. One
LFO with five waves and four targets, a delay and a reverb. Faders 1–8: LFO
rate, LFO amount, cutoff, resonance, timbre, colour, spice (per-note
variation), envelope amount. Also stored in the board's flash.

Listen (host render): [`docs/audio/freak.mp3`](docs/audio/freak.mp3) (0:45): the eight
presets, each two three-note chords and a line; dry, so the presets made for
the delay and reverb (granular weather, chord stabs) sound thin here.

Tour (host render): [`docs/audio/freak_tour.mp3`](docs/audio/freak_tour.mp3) (1:05): 0:00 the power-on saw swarm under chords: TIMBRE (detune) up, RESONANCE up, CUTOFF down and up, 0:11 vowel pad: TIMBRE through the vowels and back, COLOR up, a line over a held fifth, 0:22 FM bass: a line, then MOD > TIMBRE on, TIMBRE and COLOR up, 0:32 glass mallets: an arpeggio, SPICE up, 0:43 Track ▶ to wavetables: chords, TIMBRE sweeping the table, then the LFO on it, 0:54 chaotic drone: a low chord, LFO RATE up, the DIVE and VIBRATO pads.

### 6 grains

> **Inspired by** the MicroFreak's granular engines, and granular synthesis in general. Not a replica.

`patches/grains/grains_v1.axp`. A mono granular synth: up to 20 grains (SCAN, CLOUD or HIT) from a sample in SDRAM,
into a stereo filter and amp, with freak's envelopes, LFO and effects and a
GRAIN knob page; freak's panel, with POSITION and SIZE on faders 5 and 6
in TIMBRE's and COLOR's places. Sources: a built-in one plus the WAV files in `/grains`. A
starter bank of 8, rendered with freak's oscillators, is in
`objects/grains_wav/` and goes to the card with the patch. Presets not
tuned by ear.

Listen (host render): [`docs/audio/grains.mp3`](docs/audio/grains.mp3) (0:32): the eight
presets on the starter bank, each C4 held with a short phrase over it.

Tour (host render): [`docs/audio/grains_tour.mp3`](docs/audio/grains_tour.mp3) (1:08): 0:00 init cloud on source 1 (vowels), POSITION from start to end; 0:12 SIZE short (9 ms) then long (0.6 s), DENSITY up, SPRAY up; 0:24 source 2 (chords), a legato line with POSITION drifting through the chords; 0:38 HIT on source 4 (bells): a burst per note, SPICE up, the REVERSE pad; 0:51 SCAN on source 7 (arpeggio): 0:52 real time, 0:56 a fifth of it, 0:59 FREEZE with the OCTAVE pad, 1:03 backwards.

### 7 aeolian

> **Inspired by** the aeolian harp, a string instrument played by the wind (the wake-oscillator model of Facchinetti and de Langre). Not a replica.

`patches/aeolian/aeolian_v1.axp`. A wind harp. Eight waveguide strings are
never played directly: a wind blows across them. Each string sheds vortices
at the Strouhal frequency 0.2 U/d, modelled as a van der Pol wake
oscillator coupled to the string; near one of the string's harmonics the
wake locks in and that harmonic sings. The wind is steady, gusty
(Ornstein–Uhlenbeck) or chaotic (Lorenz-63). The keys tune the harp
(unison, harmonic series, fifths, chord), the faders set the eight string
diameters, the pads are gusts, calm, storm, pluck and mute. Presets not
tuned by ear.

Listen (host render): [`docs/audio/aeolian.mp3`](docs/audio/aeolian.mp3) (1:36): the eight
presets, the first 12 s of each (the wind on its tuning, a new key at 8 s).

Tour (host render): [`docs/audio/aeolian_tour.mp3`](docs/audio/aeolian_tour.mp3) (1:28): the wind and your hands, from the power-on preset (breeze): 0:00 STEADY air, WIND up from 2.5 to 11 m/s and back (the strings climb their harmonics and come down), 0:16 GUSTY, GUSTS and GUST RATE up, the GUST pad pressed harder and harder, then CALM, 0:32 GLIDE up, TUNING HARMONIC, keys D2 G2 A2 retune it gliding, then FIFTHS, 0:50 CHORD with four more keys, strings 8 to 3 off (each rings out), strings 1 and 2 thicker and thinner, the strings back on, 1:06 LORENZ, COUPLING up, the mod wheel, HOLD WIND, PLUCK ALL, the bend slackens the strings, 1:20 RING longer and CALM held: the wind dies, a last PLUCK ALL rings out.

### 8 westcoast

> **Inspired by** Buchla's 259 complex oscillator, 292 low-pass gate, 281 function generator and 266 Source of Uncertainty. Not a replica.

`patches/westcoast/westcoast_v1.axp`. Four voices of west-coast style
synthesis: a complex oscillator (a modulation oscillator morphing sine,
triangle and square, through-zero FM of a sine, a wavefolder with symmetry)
into a vactrol low-pass gate that pings on each key or follows a function
generator (rise, fall; transient, sustain or cycle), with random values per
note and a slow random drift. The faders play the timbre: ratio, FM, shape,
fold, symmetry, rise, fall, gate decay. Presets not tuned by ear.

Listen (host render): [`docs/audio/westcoast.mp3`](docs/audio/westcoast.mp3) (0:34): the
eight presets, each a five-note line and a held fifth.

Tour (host render): [`docs/audio/westcoast_tour.mp3`](docs/audio/westcoast_tour.mp3) (1:13): 0:00 folded lead: TIMBRE (the fold) and SYMMETRY moving over a line, 0:11 bell arpeggio: RATIO free (inharmonic), then RATIO SNAP on and RATIO up through the simple ratios, FM up, 0:22 marimba: the gate struck by each key, DECAY longer, 0:32 PING off and FUNC MODE to CYCLE: the function pulses the gate, FALL and FUNC>TIMBRE moving, 0:42 uncertain plonk: UNCERTAINTY off then full, the RANDOM pad, 0:52 low thump: a bass line with the FOLD and FM pads pressed harder and softer, 1:02 metal drone held (HOLD): TIMBRE up, LPG BIAS open and back.

### 9 pads

> **Inspired by** the PADsynth algorithm of Nasca Octavian Paul (ZynAddSubFX).

`patches/pads/pads_v1.axp`. Five voices of spectral pads. Each sound is a
set of long wavetables the board builds itself: every partial of a harmonic
profile becomes a band of frequencies with random phases, and one large
Fourier transform turns it into a seamless 2.7 s loop that sounds like many
players on one note (the PADsynth algorithm). The BUILD knob page
(bandwidth, its growth up the spectrum, stretch, brightness, odd/even, a
formant, harmonics) rebuilds the sound in the background a quarter second
after the knobs rest; held notes morph into it. Track ◀ ▶ picks the profile
(saw, soft, hollow, organ, choir, bell). The played controls are on the
faders (LFO rate, LFO > cutoff, cutoff, resonance, vibrato, width, env >
cutoff, low cut), the amp and filter envelopes on SOUND knobs 1–8.
Stereo delay and reverb. No files
on the card. Presets not tuned by ear. Board (2026-12-05): idle 38.5 %, five
voices held 64 %, all five struck again together 85 % (a crossfading voice
reads two tables; six voices took 68.5 % and 95 %, eight would pass 100 %);
a rebuild crossfades at most two voices at once. A table takes about 0.6 s
to build while playing, the whole sound about 4 s.

Listen (host render): [`docs/audio/pads.mp3`](docs/audio/pads.mp3) (1:01): the eight
presets, the usual phrase played slower (2 s chords), dry.

Tour (host render): [`docs/audio/pads_tour.mp3`](docs/audio/pads_tour.mp3) (1:12): 0:00 warm pad chords: CUTOFF down and up, RESONANCE up, 0:11 BANDWIDTH narrow (clear), then very wide (wind), each time under a held chord that morphs as the board rebuilds the sound, 0:26 BRIGHT up, then HARMONICS down to a few partials, 0:42 PROFILE to CHOIR, then BELL with STRETCH and a struck envelope, 1:01 dark drone: LFO>CUTOFF up, the TREMOLO pad.

### 10 strings

> **Inspired by** the divide-down string ensembles of the 1970s as a family (the Solina, the Korg Delta and their kin), not one machine. Not a replica.

`patches/strings/strings_v1.axp`. A divide-down string ensemble: every key
sounds (12 at once, releases included), each with its own envelope; twelve
free-running clocks, one per pitch class, give every key a 16', 8' and 4'
saw, octaves locked as on a top-octave generator. Four sections on faders
5–8 as drawbars (bass below a split key, cello, viola, violin), one resonant
low-pass with a shared swell envelope, and a three-phase ensemble (SLOW,
FULL, FAST on Track ◀ ▶) into the delay and reverb. The played controls
are on faders 1–4 (LFO rate, vibrato, cutoff, resonance), every key's
envelope on SOUND knobs 1–4. Presets not tuned by
ear. Board (2026-12-05): idle 49.5 %, a chord 59.5 %, 8 keys 72 %, all 12
key slots with every section, the deepest ensemble and the delay 83 % (16
slots took 93.5 %).

Listen (host render): [`docs/audio/strings.mp3`](docs/audio/strings.mp3) (0:45): the eight
presets, dry.

Tour (host render): [`docs/audio/strings_tour.mp3`](docs/audio/strings_tour.mp3) (1:09): 0:00 the sections as drawbars: VIOLA and CELLO down and back, VIOLIN down; 0:14 ENSEMBLE off, then on, ENS MODE SLOW, then FAST, ENS DEPTH up; 0:27 BASS below SPLIT under a left-hand line, then BASS on every key; 0:38 RES and ENV>CUT up, then a shorter ATTACK; 0:51 accents by VELOCITY, then a longer DECAY (pizzicato); 0:59 VIBRATO deeper and slower, the SWELL pad on the last note.

### 11 duo

> **Inspired by** the ARP Odyssey: its duophonic keyboard, sync, ring modulator, S/H and both filter revisions, after Paul Till's notes on them. Not a replica.

`patches/duo/duo_v1.axp`. A duophonic two-oscillator synth: the lowest key
plays VCO1, the highest VCO2 (one key plays both). Saw and pulse with PWM,
VCO2 hard-synced on demand, a digital ring modulator (the XOR of the two
pulses), white and pink noise, a three-slider mixer with a source switch
under each fader, a resonant low-pass in two types (since 2026-12-05 TYPE I
is the first module's 2-pole OTA filter, two saturating OTA integrators that
keep the bass and whistle loudly, and TYPE II a 4-pole transistor ladder whose
bass thins with resonance; both whistle from RESONANCE 1/2), a fixed high-pass, the
AR or the ADSR on the VCA, an LFO that restarts at each key, a sample and
hold with lag, portamento on the low key. The faders play the LFO, the VCF
and the mixer; four knob pages (SOUND: the ADSR, then what moves the VCF and opens the VCA;
the fourth on pot mode 4, CC 81–88, as groove's BEAT page); two-sided
controls replace the original's slider switches. No effects, no velocity. Presets not tuned by
ear. Board (2026-12-05, the new filters): idle and two keys 57 %, the
costliest settings 71–71.5 %.

Listen (host render): [`docs/audio/duo.mp3`](docs/audio/duo.mp3) (0:45): the eight
presets, dry.

Tour (host render): [`docs/audio/duo_tour.mp3`](docs/audio/duo_tour.mp3) (0:52): 0:00 a held low key on VCO 1 under a line on VCO 2, then PORTAMENTO on and the low part glides; 0:11 SYNC: VCO 2 COARSE swept, its ADSR sweep deeper, VCO 1's saw faded in; 0:21 ring-modulator bells with VCO 2 FINE swept, then a held low key: the ring of two notes; 0:31 S/H on the VCF: LFO FREQ slower then fast, LAG, DECAY; 0:41 VCF TYPE II with RESONANCE up to a whistle, then TYPE I with RESONANCE and VCF FREQ.

### 12 dream

> **Inspired by** music from loops of unrelated lengths that never line up again, the idea behind Brian Eno's *Music for Airports*.

`patches/dream/dream_v1.axp`. A generative patch that plays by itself,
slowly, with no beat. Eight loops in four layers (deep, mid, high, air)
each return to one note on their own long cycle; the cycles never quite
line up, so the music hardly repeats. Touch a chord and it plays those
notes; touch one key and it plays a scale on it (Track ◀ ▶ picks the
scale); the harmony stays until the next touch. Faders 5–8 set the layers
like drawbars, faders 1–4 the drift and the low-pass (the envelope is on
SOUND knobs 1–4); the GEN knob page (pot mode 2) sets density, cycle length,
spread, range, register, how often notes wander, dynamics and shimmer.
Twelve soft phase-modulation voices with slow drift, a low-pass, delay and
reverb. Stop pauses it; Quantise freezes it. Presets not tuned by ear.
Board (2026-12-05): idle 48 %, densest 57 %, every voice sounding 79 %
(sixteen voices took 91.5 %; the presets never keep more than 11 busy).

Listen (host render): [`docs/audio/dream.mp3`](docs/audio/dream.mp3) (1:28): the presets
playing by themselves, rendered **through the patch's delay and reverb**
(unlike the other demos: a generative patch is mostly its tails).

Tour (host render): [`docs/audio/dream_tour.mp3`](docs/audio/dream_tour.mp3) (1:26): through its delay and reverb: 0:00 slow tide; one key (C) sets C lydian, 0:07 Track ▶ C dorian; 0:14 a chord (A♭ C E♭ G) becomes the harmony, DENSITY up, CYCLE shorter; 0:28 a new chord (F A♭ C E♭ G), MUTATE up, RANGE wider; 0:42 MID and HIGH off (DEEP and AIR alone), TIMBRE up, COLOR to 3.5 (bell), 0:49 MID back; 0:56 the pads SHIMMER, SCATTER, WARBLE and BLOOM held in turn; 1:10 FREEZE with SWELL held, 1:18 PAUSE: it rings out.

### 13 howl

> **Inspired by** feedback delay networks and feedback instruments: sound that sustains itself through a loop.

`patches/howl/howl_v1.axp`. A feedback network that sings by itself, as a
mixing desk patched back into its own inputs. Six channels, each a delay
line tuned by the keys, a band-pass and a saturator (soft, diode, fold,
hard), feed themselves and, through a coupling that morphs from pairs to a
ring to all-to-all to random, each other. Up to three keys set the notes
(two channels each, the second SPREAD away) and strike them. SOUND knobs
1–4 shape the feedback, not the level, so a held key blooms into a howl and
dies away when released; DRONE lets it sing alone. A spiral (a frequency
shift in one loop), warp, breathing (it chokes when loud and swells back),
FLIP (an octave down, hollow), the audio input through the loops. No
reverb: the network makes its own space. Presets not tuned by ear. Board
(2026-12-05): 69.5 % droning, 84.5 % at the costliest settings.

Listen (host render): [`docs/audio/howl.mp3`](docs/audio/howl.mp3) (1:04): the eight
presets, dry, each fading in and out.

Tour (host render): [`docs/audio/howl_tour.mp3`](docs/audio/howl_tour.mp3) (1:23): 0:00 gestures: one key (its octave and twelfth), two keys, three, one, each blooming while held and dying on release, 0:17 struck room: a chord struck, then held while FEEDBACK comes up until it howls, 0:30 DRONE: it sings alone; LINK up, MATRIX from PAIRS through RING and ALL to RANDOM, MOTION, 0:44 SPREAD to a fifth, SPIRAL (a rising stair), WARP, 0:57 DRIVE, the four SATURATORS, BREATHE (it pumps), 1:09 a new gesture, the FLIP pad (an octave down, hollow), SHORT and SMEAR, OCTAVE down, SCREAM, 1:21 SILENCE.

### 14 colony

> **Inspired by** Conway's Game of Life and its relatives (HighLife, Seeds, Day & Night) as a sequencer, Euclidean rhythms (Toussaint) as anchors, and the groovebox.

`patches/colony/colony_v1.axp`. A groovebox whose patterns live. The 8
tracks × 16 steps grid is a cellular automaton on a torus: every 1, 2, 4 or
8 bars it steps a generation under the rule on Track ◀ ▶ (LIFE, HIGHLIFE,
SEEDS, DAY & NIGHT, MOVE, 34 LIFE, and two of its own, SPARSE and PULSE),
and a live cell is a hit, played by its track's LIFE (pot mode 2). Each
track also has Euclidean anchors (pot mode 4: 0–16 hits) that always
play, so it stays a groove; when the colony dies or repeats itself, a
glider reseeds it. Eight synthesized tracks, no samples: kick, snare, clap,
hat, open hat (choked by the hat), perc, metal (an FM bell) and a mono bass
that plays the held keys as an arpeggio. Timing exact to the sample,
40–180 BPM, swing; faders are the tracks' levels with their mutes below;
a top pad starts a preset, a bottom pad drops a glider into its track's
row (harder: a roll), Capture rolls a new colony, Quantise freezes it.
Presets not tuned by ear. Measured on the board: stopped 37 %, preset 1
58.5 %, every track on every step at 180 BPM 67.5 %.

Listen (host render): [`docs/audio/colony.mp3`](docs/audio/colony.mp3) (1:14): the eight
presets from their top pads, 9 s each, dry.

Tour (host render): [`docs/audio/colony_tour.mp3`](docs/audio/colony_tour.mp3) (1:18): one groove living for 38 bars: 0:00 first colony from its top pad, GENERATION every bar; 0:12 DICE (a new colony) and LIFE up on six tracks; 0:25 RULE ▶ HIGHLIFE, SEEDS, DAY & NIGHT; 0:37 gliders into SNARE and CLAP (bottom pads), FREEZE, KICK and BASS muted for two bars; 0:50 back in, more ANCHOR hits, new bass notes from the keys (A1 C2 E2 G2), the BASS tone opening; 1:02 FREEZE off, TEMPO up to 140, SWING, RULE to SPARSE, then PULSE with the MOD wheel up.

### 15 grit

> **Inspired by** the Boss DR-202 (drums and a bass in patterns, with a lo-fi edge); drum and bass, jungle and broken beat.

`patches/grit/grit_v1.axp`. A dirty drum-and-bass box. A pattern is two
bars of 16ths: 16 drum rows, a bass line (notes, accents, slides) and the
moves of every BASS and DRUMS knob. Sixteen patterns written for it (PATTERN
held + a pad, at the next bar line, with their tempo and swing; BPM LOCK
keeps the tempo): 1–8 drum and bass and jungle (162–174 BPM), 9–16 broken
beat (118–128 BPM). The drums: 16 pads of TR-8 samples (CC0, `objects/kit_grit`,
on the card as `/grit`), up to 6 sounding at once, one low-pass on the kit,
CRUSH and RATE (fewer bits, a lower sample rate), a flanger; a pad pressed
harder rolls at 1/8, 1/16 or 1/32. The bass: one voice, SAW, SQUARE, SINE or
REESE (two saws 14 cents apart), a sub an octave down, a resonant 4-pole
low-pass (quartet's ladder) with its envelope, accents that build up, an LFO
on the beat, DRIVE; the keys play it two octaves down (velocity 100 or more
an accent, legato a slide) and the lowest octave transposes the pattern's
line. Then LOW BOOST and DIRT on everything, a tempo-synced delay and the
reverb on two sends. Record overdubs pads, keys and knob moves; Undo takes
a take back; ERASE + a pad, a key, Record or a knob clears. Four knob pages
(BASS, DRUMS, FX, GRIT on pot mode 4), the faders the mix. Presets are the
sound (NEXT PRESET), patterns are chosen apart; edited patterns are not
saved to the card. Presets and patterns not tuned by ear. Measured on the
board: idle 46.5 %, a pattern playing 52 %, the busiest (four pads rolling
in 32nds, every effect at its costliest, the bass sounding) 80 % at its
peak, a palm on all 16 pads at once 84 %.

Listen (host render): [`docs/audio/grit.mp3`](docs/audio/grit.mp3) (0:46): the eight
presets on pattern 1 (two step), four bars each, changed on the bar line, with the
patch's own delay, reverb and flanger as the presets set them.

Tour (host render): [`docs/audio/grit_tour.mp3`](docs/audio/grit_tour.mp3) (1:42): one take from power-on: 0:00 two step with preset sub; 0:05 Track ▶ REESE, CUTOFF opening, RESONANCE and ENV MOD up; 0:11 LFO RATE 1/8 and the MOD wheel: a wobble; 0:16 CLAP and BONGO played on top, a pressed SNARE rolls in 1/16, then ROLL 1/32; 0:22 PATTERN + pad 2: amen chop on the bar line, KICK TUNE down, SNARE DECAY short; 0:33 GRIT page: CRUSH and RATE on the drums, LOW BOOST, the DIRT fader up and down; 0:45 DELAY LEVEL and FEEDBACK, the FLANGER on the drums, FILL; 0:57 a bass line from the keys (accents, slides), TRANSPOSE +3 and back; 1:08 HALF TIME, KICK and BASS muted for a break; 1:20 PATTERN + pad 9: broken at 124 BPM, NEXT PRESET reese; 1:28 claps recorded into the pattern, then UNDO.

### 16 chop

> **Inspired by** PSI Drum 2, the drum machine for Jeskola Buzz with an effect on every step (from its help file, not its code), and the breakbeat chopped on a sampler.

`patches/chop/chop_v1.axp`. A one-bar loop, sculpted on the keys. The loop
never stops: a held key only bends where it is read, so on release it is back
in time. The lowest octave is the left hand, effects while held: repeats at
1/8, 1/16, 1/32 and 1/64 and two triplet rates, BACK (it plays on, jumping back
half way), REVERSE, FALL, HALF speed, RISE, STOP. From C3 the white keys are
the loop's 16 slices, two held go round between them, and the black keys play
the slice to their left backwards; the top six white keys pick one of six
loops. The pads are 16 hits, pressed hard they roll. Pitch bend down brakes the
tape. Everything on the keys lands on the 16th grid. The faders: TEMPO, PITCH,
LOOP, HITS, CUTOFF, RESONANCE, CRUSH, DELAY (on the loop) and volume.

Record keeps each step's gesture and hits in a two-bar pattern; Undo takes it
back. PATTERN (the upper button right of the pads) held + a pad: one of 16
patterns, at the next bar line (1–8 jungle and drum and bass, 9–16 breakbeat,
funk and hip-hop; BPM LOCK keeps the tempo). Both buttons held + a pad: one of
16 kits, loaded from the card while the old one plays. Device Lock + a pad
saves the pattern there, Device Select + a pad gives the built-in back.

**It needs samples, and comes with none.** On the card, kit 1 is `/chop`, kits
2–16 are `/chop/02` to `/chop/16`; in each, `L1*.wav` to `L6*.wav` are loops of
exactly one bar and `P01*.wav` to `P16*.wav` the hits (kicks on 1, 5, 9, 10,
snares on 2, 3, 6, 8, 11, hats on 4 and 7, a cymbal on 12, if the patterns are
to fit). `make chop_starter` builds a kit from grit's CC0 drums in
`build/chop`, to copy to the card as `/chop`.

Patterns not tuned by ear. Measured on the board: the loop playing 13–15 %, the
costliest (1/64 repeats, six pads rolling, every effect) 29–31 %, the same
while a kit loads; a kit of 1 to 2 MB loads in 0.7 to 1.1 s.

Listen (host render): [`docs/audio/chop.mp3`](docs/audio/chop.mp3) (0:58): the
sixteen patterns in pad order, two bars each, on the starter kit.

Tour (host render): [`docs/audio/chop_tour.mp3`](docs/audio/chop_tour.mp3) (0:32): one take on the starter kit: 0:00 the loop alone; 0:03 slice keys; 0:06 repeats, 1/16 to 1/64; 0:09 backwards; 0:12 two keys, a span goes round; 0:15 BACK, HALF, the tape brake; 0:18 other loops, hits on the pads; 0:20 Record, two bars; 0:23 the pattern plays them, hands on top; 0:29 a snare faster and faster, falling.

### Out of the switcher

prism (slot 16 until 2026-12-05, a spectral sculpture: an STFT that pulls
noise and the input onto the keys' harmonics) left the switcher: to Nuno it
was "almost all noise". Its sources, tests, sheet and demo stay
(`patches/prism/`, `make prism_sheet`, `docs/audio/prism.mp3`); open it in
the patcher to play it.

soliton (slot 15 until 2026-12-17) left the switcher for grit (Nuno chose
soliton and plate to make room for two new grooveboxes). Its sources, tests, sheet and demos stay
(`patches/soliton/`, `make docs/soliton_cheatsheet.pdf`,
`docs/audio/soliton*.mp3`, off the listening page); open it in the patcher, or
upload it and give it a line in `/slots.txt`. plate (slot 16 until
2026-12-28) left for chop in the same way (`make plate_sheet`,
`docs/audio/plate*.mp3`).

#### soliton

> **Inspired by** soliton physics: the Korteweg–de Vries, Burgers, Kuramoto–Sivashinsky and nonlinear Schrödinger equations.

`patches/soliton/soliton_v1.axp` (slot 4 until 2026-12-02, back as slot 12 on
2026-12-05, slot 15 from 2026-12-16; out of the switcher since 2026-12-17, see
above). Three voices whose oscillator is a wave field on a ring
evolving under a nonlinear PDE (Burgers, KdV, Kuramoto–Sivashinsky or
focusing NLS); the field's time moves the timbre, and pads freeze, rewind,
speed up or strike it. Track ◀ ▶ picks the equation; the FIELD page sets
its time, size, seed and damping. Play is free here (no HOLD: the keys go
straight to the voices). Presets not tuned by ear.

Listen (host render): [`docs/audio/soliton.mp3`](docs/audio/soliton.mp3) (0:40): the eight
presets, each C3 and then G3 and C4 over it, dry.

Tour (host render): [`docs/audio/soliton_tour.mp3`](docs/audio/soliton_tour.mp3) (1:07): the four equations under one held chord, then the time pads and a line: 0:00 SOLITON, TIMBRE up, the chord again from a bump (COLOR), RATE up, 0:12 SHOCK under the held chord (COLOR is now DRIVE: a steady saw), TIMBRE down and up, 0:22 CHAOS, COLOR down (the pulses break into chaos), TIMBRE down (fewer cells), 0:33 ROGUE (the notes start again), TIMBRE up, COLOR to carrier 3, 0:44 one note: FREEZE, REWIND, FAST, KICK, 0:55 preset shock pluck, SPICE: a line in C minor.

#### plate

> **Inspired by** modal synthesis (an object as a sum of ringing modes) and sound sculpture.

`patches/plate/plate_v1.axp`. A resonant-object sculpture by modal
synthesis: each key strikes its own copy of an object tuned to it (three
at once, twelve partials each; PLACE turns the keyboard into one object's surface, edge to middle).
Track ◀ ▶ picks the geometry (string, bar, drum, plate, bell, stretched,
squeezed, chaos); MORPH (or the MOD wheel) bends it towards the next one
while it rings; MATERIAL, POSITION, CRACK and a slow BREATH reshape it.
Struck by a mallet (single, bounce, roll), bowed, scraped, fed with the
audio input, or fed back into itself until it sings. Presets not tuned by
ear. Board (2026-12-05): idle 41.5 %, three struck 64 %, bowed 76 %, every
exciter on all three 81.5 % (four copies of 20 partials overloaded it).

Listen (host render): [`docs/audio/plate.mp3`](docs/audio/plate.mp3) (0:45): the eight
presets, dry.

Tour (host render): [`docs/audio/plate_tour.mp3`](docs/audio/plate_tour.mp3) (1:11): 0:00 the eight GEOMETRIES (string to chaos), the same three notes on each, 0:13 a bell chord rings while MORPH bends it and back, 0:23 bars: an arpeggio while MATERIAL goes from wood to metal, POSITION from the edge to the middle, CRACK up, 0:35 a drum: PLACE (the keys strike one object from edge to middle), MALLET bounce, then roll, GRIT and HARDNESS up, 0:45 a plate bowed (BOW fader, BOW SPEED, PRESSURE), then SCRAPE, 0:56 a bell fifth that sings by itself (FEED), FEED TONE down and up, MORPH on the mod wheel.

---

## 5. Troubleshooting

| Symptom | What to do |
|---|---|
| No sound | Volume fader (9) up? Cutoff not closed (knob 7, SOUND page)? In dexed, cutoff fully right is the voice as stored. |
| Sound stops or drops out while playing | The board mutes when its DSP load passes 100 %. The patcher log says "High DSP load". Play fewer notes, or in dexed avoid voices with amplitude modulation (see 4). |
| Knobs change the wrong things | Check the pot mode on the Launchkey's screen: Shift + top pad 5 = SOUND. The Launchkey powers up in the mode last used. |
| A knob does nothing at first | Pickup: move it past the stored value. |
| PATCH pads do nothing | The pads must be in PATCH mode (Shift + bottom pad 5). A patch uploaded before 2026-12-05 knows only slots 1–8 on the top row (its bottom row recalled presets): upload every patch again. |
| Pad 7 loads an old quartet | quartet was uploaded only "as Startup": upload it once more without "as Startup". |
| dexed has only 8 voices | The cartridges are not in `/dexed`: Upload to SD Card from the dexed patch. The log says why. |
| The patcher says "Core not responding", or the board hangs | Unplug the board's USB cable and plug it back in. |
| Upload fails: "Core did not acknowledge chunk receipt within timeout" | Try again (plate needed three tries once). Check which file failed: if `patch.bin` reached "Done uploading file", only the source backup failed, and the patch is on the card. If `patch.bin` itself failed, the patcher deletes the half-written file, so that pad does nothing (the switch skips a missing patch) until an upload succeeds. |
| Components does not see the Launchkey | Use Chrome or Chromium, and plug the Launchkey into the computer, not into the Axoloti. |
| The overlay windows don't line up | Print at 100 %, check the 100 mm ruler, then measure and set `\Pmm` / `\Fmm` (see 3.3). |

---

## 6. For developers

### 6.1 How it is built

Each instrument is a controller object (the Launchkey mapping, one C++
header in `lib/`, also the single source of truth for its cheat sheet) and
DSP objects that read the controller's settings from a control bus, not
through wires. Headers are tested on the host before they reach the board.

```bash
make test             # every host test (ASan, UBSan)
make cheatsheet       # docs/cheatsheets.pdf and docs/cheatsheets_ipad.pdf
make overlays         # docs/overlays.pdf and docs/overlays_strips.pdf
make dexed_banks      # dexed's four cartridges, from the library at a pinned commit
make kit              # groove's drum kit, from pinned CC0 sources
make bank             # grains' starter bank
make render           # host render of freak's voice (needs the Ksoloti firmware tree)
```

There are host renderers for most instruments (`make render_grains`,
`render_groove`, `render_grit`, `render_soliton`, `render_aeolian`, `render_raw`,
`render_quartet`); see the `Makefile`.

### 6.2 Measuring on the board

<details>
<summary>Measured DSP load and memory, patch by patch</summary>

`Ksoloti -runTest <patch.axp | dir>` compiles, uploads, runs for 1 s and
logs the DSP load. Close the GUI patcher first, since it holds the USB
connection. `patches/bench_*` are silent benchmarks; `objects/dev/*_cycles`
count CPU cycles with the DWT counter.

| Patch | DSP load | Patch RAM (SRAM1) |
|---|---|---|
| empty | 1 % | 0.6 KB |
| 1 Braids voice | 2.5–8.5 %, depending on shape (worst: harmonics) | 25 KB |
| 3 Braids voices, worst shape | 23 % | 25.8 KB, code shared |
| `freak_v0` (3 voices + Elements reverb) | 33 % | 31 KB |
| `freak_v1` (3 voices with filter and envelopes + delay + reverb) | 58.5 % | 42.9 KB (95 %, Braids at -Os) |
| `grains_v1`, idle / all 20 grains (stereo delay + reverb) | 41 % / 75.5 % | 28.2 KB (controller at -Os) |
| grain engine, per live grain | 1.76 % | |
| `groove_v1`, idle / beat + 4-voice chord (delay, reverb, chorus) / the same with the BEAT page at its costliest / a progression with the BEAT page at its costliest (`bench_groove/beat`, `beat_worst`, `prog_worst`) | 50 % / 79.5–80.5 % / 84.5–86 % / 87–87.5 % (2026-12-14; 2026-12-03, one bank: 46 % / 82 % / 85 %) | 41.8 KB (controller and sequencer at -Os); CCM 47.6 of 50 KB (the four scenes take 18.5 KB); SRAM3 27.6 KB (styles, progressions); SRAM2 4.2 KB (the kit loader's read buffer) |
| `groove_v1`, bank 2 (jungle roll, 8 parts, 166 BPM) + chord / the same with the BEAT page at its costliest (`bench_groove/bank2`, `bank2_worst`) | 81.5–82.5 % / 87.5–92 % | |
| groove kit load from SD (/kit, /mykit, /kit2: 31 files, 1.26 MB, background thread) | 0.75 s (1.7 MB/s); its peak DSP load 94 % (`bench_groove/trace_bank2_worst`; 126–127 % for a few ms while the read buffer was in SDRAM) | |
| `soliton_v1`, idle (delay + reverb) | 37.5–38 % | 36.4 KB |
| 3 soliton voices + delay + reverb, all sounding (`bench_soliton`) | 61.5–68.5 % (89–90.5 % before the voices took turns) | 35.9 KB |
| soliton field, one work item (cycles, worst of ~1300, interrupts included) | 4,600–12,900 cycles | |
| 128-point real FFT / complex FFT (CMSIS radix 8, firmware bit reversal) | 5,700 / 9,300 cycles (radix 2 before: 14,000 / 22,000) | |
| `aeolian_v1` (8 strings, stereo delay, reverb), constant | 75.5 % (104.5 % before the string loop was rewritten) | 20.8 KB |
| `raw_v1` (mono voice at 96 kHz, mono delay, reverb), constant | 72–80 % (by preset; most with VCO2 on ring; the diode filters, 2026-12-03; 70.5–79.5 % with the former filters) | 23.4 KB |
| `quartet_v1`, idle / four voices / every source, full resonance, Ensemble | 10.5 % / 74–75 % / 75–76 % (2026-12-05, Ladder4; with the OTA stage on, 90.5 % / 93.5 %: off, see kQOtaFilter) | 22.3 KB |
| `westcoast_v1`, idle / four voices held (gate open) | 13 % / 74.5 % | 15.3 KB |
| `pads_v1`, idle / five voices held in one table / all five struck again together every 43 ms, each crossfading (`bench_pads/held8`, `restrike`; 2026-12-05) | 38.5 % / 64 % / 85 % (six voices: 68.5 % / 95 %) | 30.8 KB |
| pads voice, per block (`bench_pads/cycles`) / one table build | 2,919 cycles, crossfading 4,914 (first version 4,584) / 75 M cycles (inverse FFT 59.8 M; 0.6 s a table while playing) | |
| `strings_v1`, idle / chord / 8 keys / all 12 key slots, every section, deepest ensemble, delay (`bench_strings`, 2026-12-05) | 49.5 % / 59.5 % / 72 % / 83 % (16 slots: 100.5 % at first, 93.5 % after the saw and section loops were sped up) | 24.2 KB |
| `duo_v1`, idle / two keys / the costliest settings, TYPE I and II (`bench_duo`, 2026-12-05) | 57 % / 57 % / 71–71.5 % (the new filters, 2026-12-05) | 26.4 KB |
| `plate_v1`, idle / three struck / bowed / every exciter (`bench_plate`, 2026-12-05) | 41.5 % / 64 % / 76 % / 81.5 % (four copies of 20 partials: 87–112.5 %, so three of 12) | 30.9 KB |
| `howl_v1`, droning / the costliest settings (`bench_howl`, 2026-12-05) | 69.5 % / 84.5 % (the controller recomputes only what changed: 3730 -> 1822 cycles a tick) | 28.9 KB |
| `colony_v1`, stopped / preset 1 playing / every track on every step at 180 BPM, delay on (`bench_colony`, 2026-12-05) | 37 % / 58.5 % / 67.5 % (the first engine: 47.5 / 71 / 79.5 %, state in members and float compares) | 32.3 KB |
| colony engine, per block (`bench_colony/cycles`) | silent 1,222; every track sounding and retriggered (two instances each) 31,731 at most; controller tick 2,646 at most; one generation 2,477 | |
| `grit_v1`, idle / a pattern playing / the costliest (four pads rolling in 32nds, every effect, the bass sounding) / a palm on all 16 pads every 8th (`bench_grit`, trace peaks, 2026-12-17) | 46.5 % / 52 % / 80 % / 84 % (before the cuts: 67.5 / 76.5 / 101.5 %; all 16 pads rolling, uncapped: 116 %) | 36.4 KB; CCM 14.5 KB, SRAM3 11.3 KB, SRAM2 4.2 KB |
| grit engine, per block (`bench_grit/cycles`, `grit_palm_prof`) | stopped 20,780; a bass note 7,407; a drum voice 650–710 a block in the patch (a fade in its plain loop costs about the same); a palm's 16 triggers 5,169 (26,146 when each trigger scanned the voices); controller tick mean 2,205 | |
| `chop_v1`, the loop playing / the costliest (1/64 repeats, six pads rolling, every effect) / the same while kits load from the card (`bench_chop`, three to six readings each, 2026-12-28) | 13–15 % / 30–31 % / 29–30.5 % | 37.2 KB; CCM 5.9 KB, SRAM3 8.5 KB, SRAM2 4.2 KB |
| `prism_v1` (out of the switcher since 2026-12-05) | not measured (estimate 72–77 %) | 36.8 KB (offline) |
| `dream_v1`, idle / densest / every voice sounding, delay (`bench_dream`, 2026-12-05) | 48 % / 57 % / 79–81 % (sixteen voices: 91.5 %) | 24.0 KB |
| `dexed_v1`, idle (delay + reverb) / six voices held + delay (`bench_dexed/held8`, Mark I; `held8_modern`) | 34 % / 84.5 % Mark I, 82 % Modern (eight voices on Modern: 95.5 %; without the reverb, idle 12 %) | 39.0 KB |
| FM voice, per 16-sample block / per note-on (`bench_dexed/cycles`) | Modern 2,400–5,900 / 2,700–3,900 cycles (before the msfa changes: 2,700–6,400 / 18,300–44,900, a double exp and log per operator at note-on); Mark I 3,800–5,900 (5,100–8,800 before its branch-free sine) | |
| dexed cartridges load from SD (4 files, background thread) | 32 ms | |
| quartet low-pass, per sample (board) | 178 cycles (the full OTA model with saturating stages: 641; a voice 449 cycles) | |
| aeolian string, per sample (board) | ~150 cycles (265 at first: a division, int/float conversions and member reloads per sample) | |
| grains bank load from SD (8 files, 3000 KB, background thread) | 1.06 s (2.8 MB/s) | |
| Elements reverb / diffuser / string / tube | 19.5 / 7.5 / 5 / 4.5 % | ~0 (code in firmware) |
| Warps | 46 % | ~0 |
| Clouds | 79–103 % | ~0, too heavy next to voices |

</details>

### 6.3 Repository layout

<details>
<summary>Every file and folder</summary>

| Path | What |
|---|---|
| `lib/launchkey_ctl.h` | The whole Launchkey mapping and the common ground every patch shares (pot modes as pages, PATCH pads): pages, soft takeover, toggles, pads, tap tempo, LFO. It publishes everything on a control bus. Single source of truth for the cheat sheet. |
| `lib/patch_pads.h` | The PATCH pad mode's notes (the white keys C3–C4, MIDI 60–72, as logged from the Launchkey), shared by the switcher and every controller. |
| `lib/freak_dsp.h` | Envelopes, TPT state-variable filter, LFO, glide, delay, and fast exp2/sin/tan (no libm). Error bounds are in the comments and checked by the tests. |
| `lib/grains.h` | The granular engine: a fixed grain pool, 32.32 fixed-point positions, the window, and the fast and careful read loops. Correctness arguments are in the comments. |
| `lib/grains_ctl.h`, `lib/grains_voice.h` | The grains mapping (mono keys, three knob pages, pads, modes, presets) and its voice. The mapping is the single source of truth for the grains cheat sheet. |
| `lib/wav.h`, `lib/grains_bank.h`, `lib/grains_loader.h` | WAV parsing and conversion, the source bank with its built-in source, and the board-side loader thread (FatFs, sector-aligned reads). |
| `objects/grains_*.axo`, `fx_delay_st.axo` | The grains objects (control hub, bank, voice) and a stereo delay. |
| `tests/test_grains*.cpp`, `tests/render_grains.cpp`, `tests/render_bank.cpp` | Host tests for the engine, loader, controller and voice; a preset renderer; the starter-bank renderer (`make bank`). |
| `lib/groove_seq.h` | The groove looper: 960-PPQ clock, the 4-bar loop (record, skip-once, undo/redo, capture), swing and drunk, and the 32 drum styles in two banks (16 broken beat; 16 jungle and drum and bass, played on the second kit) with apc-chord's variation rules; the table in SRAM3. |
| `lib/groove_prog.h` | The PROGRESSION page: eleven progressions and WANDER major, minor and soft (chords drawn by harmonic function), substitutions, four colours and four voicings with minimal voice leading, the keyboard split and the voice budget that lets a melody play over the chords; cold code in SRAM3. |
| `lib/groove_synth.h`, `lib/groove_drums.h`, `lib/groove_mix.h`, `lib/groove_ctl.h` | The 4-voice synth (PolyBLEP oscillators, zero-delay-feedback ladder, a stereo chorus), the drum sampler and its two kits, the mixer (delay, Elements reverb, click), and the Launchkey mapping. |
| `lib/sd_files.h`, `lib/groove_kit_loader.h` | SD-card file helpers shared by the grains, groove and dexed loaders, and the kit loader (`/mykit/NN_name.wav`, your own sounds, then `/kit/NN_name.wav`; bank b's kit from `/kit<b>/NN_name.wav`, b = 2..16, while SDRAM lasts). |
| `objects/groove_*.axo`, `objects/kit_bb/` | The groove objects (hub, kit, drums, synth, mix) and the drum kit with its credits. |
| `tools/make_kit.sh`, `tests/test_groove.cpp`, `tests/render_groove.cpp`, `patches/dev/groove_autoplay*.axp`, `patches/bench_groove/` | The kit builder (`make kit`, from pinned CC0 sources), the groove tests, a host render of a recorded broken-beat loop (`make render_groove`; mode `tour` plays every style for one lap), and the DSP-load benchmarks (`groove_ctl`'s autoplay attribute: beat, beat + chord, or both with the BEAT page at its costliest, a progression, bank 2's jungle roll; `bench_groove` has them without probes, the drum render's cycles and a DSP-load trace through the kit load). |
| `lib/msfa.h`, `third_party/msfa/`, `lib/msfa_mki.h`, `third_party/dexed_mki/` | The FM engines. msfa (Google's Music Synthesizer for Android as modified in Dexed, Apache-2.0) and Dexed's Mark I (GPL-3.0), vendored at a pinned Dexed commit and compiled in their own namespace with -fwrapv semantics. Every change (16-sample blocks, 12-TET only, osc_freq's tables, a 32-bit sine interpolation, an SMULL gain multiply, Mark I's tables without libm, a branch-free Mark I sine, amplitude ramps for level jumps) is listed in their READMEs with its exactness argument. |
| `lib/dexed_presets.h`, `lib/dexed_ctl.h`, `lib/dexed_voices.h`, `objects/dexed_*.axo` | The dexed patch: the eight favourite voices (bytes and provenance) and the bulk-format unpacker; the Launchkey mapping, which edits the voice (the single source of truth for the dexed cheat sheet), voice allocation with sustain and HOLD; the six voices with note-on pacing, live re-voicing, the engine choice, the DC blocker and the output low-pass. |
| `lib/dexed_library.h`, `lib/dexed_bank_loader.h`, `objects/dexed_bank.axo`, `objects/dexed_syx/` | The voice library: the favourites, then the cartridges in `/dexed` on the SD card, loaded into SDRAM by a thread (the four in `objects/dexed_syx` go to the card with the patch). |
| `tools/make_dexed_banks.sh`, `tests/make_dexed_banks.cpp`, `tests/dexed_render.h`, `docs/dexed_banks.tex` | `make dexed_banks`: the four cartridges (and the voice lists for the cheat sheet) from the CC0 library at a pinned commit: per category the 32 most widespread distinct sounds under a matching name, from banks with a valid checksum, without amplitude modulation, each rendered to check it plays. |
| `tests/test_dexed.cpp`, `objects/dev/dexed_cycles.axo`, `patches/bench_dexed/` | Exact checks of every engine change (the sine lookup at all 2^24 phases, the SMULL formula, the tables, Mark I's sine for all inputs), the onsets of both engines over all 136 voices, the edits, allocation, pacing, navigation and every voice audible; cycle counts on the board and the DSP-load benchmarks. |
| `lib/soliton_field.h` | The soliton oscillator: the four PDEs, Fourier pseudo-spectral (128 points, 42 modes), Strang splitting with RK4 (Cayley rotation for NLS), the step limits, a step cut into 12 work items, the band-limited playback table. Numerics and their justification are in the comments. |
| `lib/pde_fft.h`, `third_party/cmsis_fft/` | Real and complex FFTs for the solver: CMSIS-DSP 1.6's radix-8 FFT (Apache-2.0, vendored, split so one FFT spreads over ticks), the real-transform splits, accurate twiddles and `sincos_unit`. |
| `lib/soliton_ctl.h`, `lib/soliton_voice.h`, `objects/soliton_*.axo` | The soliton mapping (three knob pages, engines, time pads, presets), its voice (field, SVF, envelopes) and objects. The mapping is the single source of truth for the soliton cheat sheet. |
| `tests/test_soliton.cpp`, `tests/render_soliton.cpp` | Tests against exact results (FFT vs DFT, KdV energy, Burgers slope vs characteristics, KS and NLS growth rates vs linear theory, resolution over the knob range, rewind, mapping, voice bounds) and a preset renderer (`make render_soliton`), whose `probe` mode prints what `objects/dev/probe.axo` logs on the board. |
| `objects/dev/soliton_cycles*.axo`, `patches/bench_soliton/` | Cycle counts of the solver's pieces on the board (DWT counter) and the DSP-load benchmarks. |
| `lib/aeolian_harp.h`, `lib/aeolian_ctl.h`, `objects/aeolian_*.axo` | The wind harp: waveguide strings tuned exactly (the loss filter's phase delay compensated), van der Pol wakes at the Strouhal frequency with lock-in, OU and Lorenz wind, sound box and level control; its Launchkey mapping (the single source of truth for the aeolian cheat sheet) and objects. |
| `tests/test_aeolian.cpp`, `tests/render_aeolian.cpp`, `objects/dev/aeolian_cycles.axo` | Tests against exact results (tuning, ring time, the van der Pol limit cycle at the Strouhal frequency, lock-in and its hysteresis, the gusts' statistics, bounds, mapping), a preset renderer (`make render_aeolian`, with a `probe` mode), and cycle counts on the board. |
| `lib/raw_voice.h`, `lib/raw_ctl.h`, `objects/raw_*.axo` | The raw monosynth: band-limited oscillators (PolyBLEP, PolyBLAMP), the diode filters (zero-delay feedback, the diode stage as a table of its exact curve, a scalar solve per sample, its uniqueness and stability arguments in the comments), the half-band decimator, the envelopes; its Launchkey mapping (the single source of truth for the raw cheat sheet) and objects. |
| `tests/test_raw.cpp`, `tests/render_raw.cpp`, `objects/dev/raw_cycles.axo`, `patches/bench_raw/` | Tests against exact results (the filters against the bilinear transform, the self-oscillation threshold and amplitude, the solve, the decimator's bands, aliasing, envelope timing, the mono key logic, the mapping), a preset renderer (`make render_raw`, with a `probe` mode), cycle counts on the board and the DSP-load benchmarks. |
| `lib/quartet_voice.h`, `lib/quartet_ctl.h`, `objects/quartet_*.axo` | The quartet voices: 4-point BLEP oscillators and the flip-flop sub, the 4-pole low-pass (since 2026-12-05 lib/ladder_nl.h's OtaCascade: the first OTA stage saturating, solved with the limited feedback, exactly one root, its boundedness argument; the 2026-12-03 linear-stage version and the full OTA model kept as references), ADSR and gate, LFO, S&H, the Ensemble; its Launchkey mapping (the single source of truth for the quartet cheat sheet), voice assignment, presets and objects. |
| `tests/test_quartet.cpp`, `tests/render_quartet.cpp`, `objects/dev/quartet_cycles.axo`, `patches/bench_quartet/` | Tests against exact results (the low-pass against the bilinear ladder, the threshold k = 4, self-oscillation at the cutoff, the solve, the full model against a double-precision implicit solve, aliasing, envelope timing, the Ensemble, key assignment, presets, pickup), a scene renderer (`make render_quartet`), cycle counts on the board and the DSP-load benchmarks. |
| `lib/west_voice.h`, `lib/west_ctl.h`, `objects/west_*.axo`, `tests/test_west.cpp` | The westcoast voices (complex oscillator, wavefolder, vactrol low-pass gate, function generator, drift; 96 kHz with one shared decimator), its Launchkey mapping and objects, and tests against exact results (the folder's harmonics against Bessel functions, through-zero FM sidebands, every preset audible). |
| `patches/slots.txt` | The switcher's slot list, written to the card as `/slots.txt` by every patch's upload (a file-depends of `objects/patch_switch.axo`). |
| `lib/pads_ctl.h`, `lib/pads_voice.h`, `lib/pads_build.h`, `lib/pads_build_board.h`, `lib/pad_fft.h`, `objects/pads_*.axo`, `tests/test_pads.cpp`, `tests/render_pads.cpp`, `patches/bench_pads/`, `mk/pads.mk` | The pads patch: the controller, the voices, the PADsynth table builder (spectrum, a real inverse FFT of 2^17 points, the board thread), tests and the demo render. |
| `lib/strings_ctl.h`, `lib/strings_voice.h`, `objects/strings_*.axo`, `objects/dev/strings_cycles.axo`, `tests/test_strings.cpp`, `tests/render_strings.cpp`, `patches/bench_strings/`, `mk/strings.mk` | The strings patch: the divide-down clocks, the per-key envelopes, the sections, the three-phase ensemble; tests and the demo render. |
| `lib/duo_voice.h`, `lib/duo_ctl.h`, `lib/ladder_nl.h`, `objects/duo_*.axo`, `tests/test_duo.cpp`, `tests/duo_ctl_ref.h`, `tests/duo_osc_ref.h`, `tests/render_duo.cpp`, `mk/duo.mk` | The duo patch: two oscillators with time-ordered BLEP events (saw, pulse, sync, the XOR ring), noise, sample and hold, the two filter types (lib/ladder_nl.h: the 2-pole OTA filter and the transistor ladder, shared with quartet's OTA cascade), AR and ADSR, the duophonic keyboard and portamento memory; tests (with frozen copies of the controller and the oscillators, which the current ones must match bit for bit) and the demo render. |
| `lib/plate_voice.h`, `lib/plate_ctl.h`, `objects/plate_*.axo`, `objects/dev/plate_cycles.axo`, `tests/test_plate.cpp`, `tests/render_plate.cpp`, `patches/bench_plate/`, `mk/plate.mk` | The plate patch: three voices of twelve modes as decaying phasors (geometries, morph, the exciters: mallet, bow, scrape, input, feedback), its controller; tests and the demo render. |
| `lib/colony_seq.h`, `lib/colony_voice.h`, `lib/colony_ctl.h`, `objects/colony_*.axo`, `objects/dev/colony_cycles.axo`, `tests/test_colony.cpp`, `tests/render_colony.cpp`, `patches/bench_colony/`, `mk/colony.mk` | The colony groovebox (slot 14): the cellular automaton (bit-sliced, eight rules, the guard), the Euclidean anchors and the sample-exact clock; the eight synthesized tracks, declicked by construction; the controller (Launchkey mapping, presets, the bass from the keys); tests and the demo render. |
| `lib/grit_seq.h`, `lib/grit_voice.h`, `lib/grit_ctl.h`, `lib/grit_kit_loader.h`, `objects/grit_*.axo`, `objects/kit_grit/`, `objects/dev/grit_*`, `objects/dev/load_trace.axo`, `tests/test_grit.cpp`, `tests/grit_ref.h`, `tests/render_grit.cpp`, `patches/bench_grit/`, `mk/grit.mk` | The grit box (slot 15): the patterns, the sample-exact clock, recording and knob motion; the drum sampler (per-block voice limits, fades), the band-limited bass through quartet's ladder, the dirt, delay and reverb; the controller; frozen references for the optimised loops (bit-identical tests); the kit loader; the DSP benches (`load_trace` logs the peak load per 50 ms in any patch) and the demo render. |
| `lib/chop_engine.h`, `lib/chop_ctl.h`, `lib/chop_patterns.h`, `lib/chop_kit_loader.h`, `objects/chop_*.axo`, `tests/test_chop.cpp`, `tests/render_chop.cpp`, `patches/bench_chop/`, `mk/chop.mk` | The chop patch (slot 16): the loop's phase and the gestures that bend its reading, the two banks of samples and their swap; the controller, with patterns, undo and saves; the 16 patterns; the kit loader; tests, the demo renders and the starter kit. |
| `lib/prism_fft.h`, `lib/prism_engine.h`, `lib/prism_ctl.h`, `objects/prism_*.axo`, `objects/dev/prism_cycles.axo`, `tests/test_prism.cpp`, `tests/render_prism.cpp`, `patches/bench_prism/`, `mk/prism.mk` | The prism patch (out of the switcher since 2026-12-05): the STFT (1024 points, hop 256), the bin-by-bin engine (tune to the comb, freeze, blur, smear, gate, shift, stretch), the sources and controller; tests and the demo render. |
| `lib/howl_net.h`, `lib/howl_ctl.h`, `objects/howl_*.axo`, `objects/dev/howl_cycles.axo`, `tests/test_howl.cpp`, `tests/render_howl.cpp`, `patches/bench_howl/`, `mk/howl.mk` | The howl patch: six feedback channels (delay line, damping, band-pass at the note, saturator) coupled by a morphing matrix, the output limiter and DC blocker; its controller; tests and the demo render. |
| `lib/dream_gen.h`, `lib/dream_voice.h`, `lib/dream_ctl.h`, `objects/dream_*.axo`, `tests/test_dream.cpp`, `tests/render_dream.cpp`, `mk/dream.mk` | The dream patch: the generator (eight loops in four layers, the harmony mask), sixteen phase-modulation voices, the controller; tests (note rate, gaps, determinism) and the demo render (with the Elements reverb: needs the firmware tree). |
| `lib/patch_switch.h`, `objects/patch_switch.axo`, `tests/test_switch.cpp` | The patch switcher (in every patch): a pad in the PATCH pad mode (top row slots 1–8, bottom row 9–16), or hold both buttons left of the pads + a pad; it reads `/slots.txt` at each switch (the parser is host-tested; the reader runs from SRAM3), tested on the host; the object checks the card and calls the firmware's `LoadPatch` from k-rate code. |
| `objects/dev/sd_list.axo`, `load_test.axo`, `patches/dev/switch_test.axp` | Read-only card listing, a load-by-file-name test, and the switcher alone (send it the gesture over USB MIDI with `amidi` during `-runTest`). |
| `tests/test_freak.cpp` | Host unit tests for freak's mapping and DSP. |
| `objects/launchkey_ctl.axo`, `freak_voice.axo`, `fx_delay.axo`, `fx_reverb.axo` | freak's objects: control hub, one voice, delay, reverb. They talk through the control bus, not through wires. |
| `objects/braids_osc.axo` | Stand-alone Braids digital macro-oscillator, with inlets: pitch, trig (strike), timbre, colour, shape and `shapecv`. |
| `third_party/braids/` | Upstream Braids `digital_oscillator.cc` (MIT), adapted to Ksoloti's firmware headers. The changes are listed in its README. |
| `docs/launchkey_custom_modes.md`, `docs/launchkey49mk3_map.md` | The Launchkey set-up all patches share (what to write in Components, the gestures, each patch on the common ground, the checks) and the MIDI map recorded from the unit. |
| `docs/cheatsheets.tex`, `.pdf` | All the cheat sheets in one document (`make cheatsheet`): a cover page, then the instruments in the switcher's order. The per-patch sources are `docs/*cheatsheet.tex`; their PDFs are build steps, not tracked. `docs/cheatsheets_ipad.pdf` is the same for an iPad's screen: `docs/sheet_layout.tex` gives each sheet both page layouts, and `tools/check_overfull.sh` fails the build if an iPad page overflows. |
| `docs/overlays.tex`, `.pdf`; `docs/overlays_strips.tex`, `.pdf`; `docs/overlay_labels.tex` | The cut-out overlays and the label strips (`make overlays`); both read the labels from `overlay_labels.tex`. |
| `docs/audio/`, `tools/make_demos.sh`, `tests/render_dexed.cpp`, `render_west.cpp`, `render_quartet_presets.cpp` | The sound demos, one per patch (groove: the demo and the style tour), MP3, and how they are made (`make demos`; ffmpeg, bc). |
| `patches/bench_*` | Silent DSP-load benchmarks. |
| `patches/dev/midi_monitor.axp`, `objects/dev/` | Forwards the USB-host controller's MIDI to the laptop, for mapping controllers. |
| `tools/axo_dfu.c` | Puts the board into Rescue Mode (DFU) over USB, without pressing S1. |

</details>

### 6.4 Notes and pitfalls

<details>
<summary>Lessons learned the hard way</summary>

- **No SD card access, and no logging, in a MIDI handler.** The MIDI handlers
  run in firmware threads with 256-byte stacks (USB device MIDI, serial
  MIDI), and FatFs puts a 512-byte long-file-name buffer on the caller's
  stack (`_USE_LFN 2`). An `f_stat` in `patch_switch`'s first MIDI handler
  hung the board. The handler now only records the request; the k-rate code
  (DSP thread, 7.3 KB of stack) does the card access and `LoadPatch`.
- **Objects must be trivially destructible.** A member with a user-provided
  destructor made the generated code register it with newlib's `atexit()`,
  and that patch hung the board at start. `braids_osc` and the dexed engines
  build their objects with placement new into raw storage. Before uploading,
  `grep -c 'bl.*<atexit>' <build>.lst` must be 0.
- **libm costs patch RAM.** newlib's `sin`, `log2f`, `roundf` and `tanf`
  added about 9 KB of code to dexed (SRAM1 overflowed); the same values
  without them fit. Check the map before guessing.
- **SRAM3 is part of the patch image**: the patch makefile's objcopy sets
  `.sram3` to load. A large zero buffer there is uploaded with every load;
  runtime buffers belong in SDRAM (`sdram_malloc` in init).
- Braids' tables assume 96 kHz. The object transposes up an octave, so pitch is
  right at 48 kHz. Time constants that do not depend on pitch (envelopes, grain
  rates) run half as fast.
- The full Elements object (`fx/lmnts`) needs sample data on the SD card. Run
  without it, it hangs the board, and a USB replug recovers.
- **Two buffer overruns in Ksoloti 1.1.0's Mutable Instruments code** (found
  here, not yet reported upstream):
  - The factory `fx/lmnts/reverb` allocates 32768 *bytes*, but its engine
    `FxEngine<32768, FORMAT_16_BIT>` uses 32768 *16-bit words* and zero-fills
    them. So it writes 32 KB into whatever was allocated next. freak v1's
    delay line sat there, and that turned the output into noise.
    `objects/fx_reverb.axo` allocates the full 64 KB.
  - `braids/digital_oscillator.h`'s `Init()` allocates 8200 bytes for delay
    lines that need 16384, because of the comb shape. AddressSanitizer
    reports it on the host. `lib/braids_init.h` reserves the rest
    contiguously; the SDRAM allocator is a bump allocator.
  The fx/lmnts object family has the same 32 KB/64 KB pattern
  (`ELEMENTS_SZ = 32768` for the full Elements part).
- **Checking a patch on the board without listening:** `objects/dev/probe.axo`
  logs RMS, peak, zero-crossing rate and saturated-sample counts over 0.9 s
  to the patcher log. `patches/dev/chain/` probes every stage of the chain;
  run it with `-runTest`.
- **Reading files from the SD card in a patch** (`lib/sd_files.h`):
  - The firmware builds the SD driver without unaligned-buffer support. Every
    read of a sector or more must start at a 512-byte file offset and land in
    a 4-byte-aligned buffer, which the SD card's DMA can reach (not CCM).
  - `sdram_malloc` returns the SDRAM *base* when it runs out, not null, so check
    `sdram_get_free()` first. It is not thread-safe either: a loader thread
    must wait until every object's init has run.
  - `-runTest` does not copy an object's `file-depends` to the card. Going Live
    in the GUI or *Upload to SD Card* does.
- **The GUI patcher caches object definitions**: after editing an `.axo`,
  reopen the patch or restart the patcher (`lib/` headers are read fresh).
  A file passed to a second `./Ksoloti` opens in the running instance when
  run in the foreground.
- **Checking the voice on the host:** `make render`, then
  `./tests/render_freak out.wav <shape> <note>` renders the same voice code
  with the real Braids oscillator, under AddressSanitizer, and prints level
  and fundamental.

</details>

### `tools/axo_dfu`

```bash
cc -O2 -Wall -o tools/axo_dfu tools/axo_dfu.c -l:libusb-1.0.so.0
tools/axo_dfu      # 1.0.12-era firmware ("AxoD")
tools/axo_dfu -n   # 1.1.0 firmware ("Axou")
```

Close the patcher first. Then replug the board and run the tool within a few
seconds, because the firmware's command parser can be left mid-command by a
previous host. The board then shows up as `0483:df11`; flash it with *Board →
Firmware → Flash (Rescue)*.

---

## 7. Licence

The code in this repository is under the MIT licence (`LICENSE`).

- `third_party/braids/` is © Emilie Gillet, MIT, with its notices kept.
- `third_party/msfa/` (the FM engine of Dexed: Google, Pascal Gauthier and
  others) and `third_party/cmsis_fft/` (Arm) are Apache-2.0. Their licence
  headers are kept; the full text is in `third_party/msfa/LICENSE`.
- `third_party/dexed_mki/` (Dexed's Mark I engine, © Pascal Gauthier) is
  GPL-3.0, with its licence text. The dexed patch compiles it in, so a built
  **dexed patch is a GPL-3.0 work**; the rest of the repository stays MIT.
- The voices in `lib/dexed_presets.h` and `objects/dexed_syx/` come from
  the Yamaha-DX7-patch-library, labelled CC0 (see those files).
- The drum kit in `objects/kit_bb/` is CC0 (credits in that folder).
- The patches depend on the Ksoloti firmware and objects (GPL), which are not
  included here.
