# axoloti-playground: context for Claude

Standalone instrument on an **original Axoloti Core** (not a Ksoloti board),
played from a **Launchkey 49 MK3** (not an MK2) on the board's USB host
port. **The goal** (Nuno, 2026-12-05): "take full advantage of the board and
novation controller. Making this a portable, and very versatile instrument
for rehearsal, experimentations, live and studio works": sixteen patches on
one SD card, switched from the Launchkey, no laptop. It began as a
**Freak-style synth** (multi-engine digital oscillator, filter, modulation,
effects, "strange" sounds; freak, at most 3 voices; no Rhodes and no drums
there, other gear covers them: dexed and groove have them at Nuno's request).
Do not frame it with
musical styles or genres in docs or the cheat sheet (groove's broken beat
is Nuno's own brief). The README has the setup and measurements.

**Nuno's own music stays out of this repo** (2026-12-11: "I don't want the
songs or its names to go public"; the repo is public): no titles, no
recordings or stems, nothing taken from them (notes, chords, analyses,
listening pages), not even that a preset comes from a song. Presets made
for his music carry names that say only the sound; which song each serves
is kept outside the repo.

**Inspirations, by name, only in the README and the listening page**
(docs/index.html), always as inspiration with no exact replica intended
(Nuno, 2026-12-05: "state the inspirations for each patch but not exact
replica is intended"; until then, 2026-12-03, "the patches are inspired
but not really imitations" meant naming none). The cheat sheets, overlays,
guides and the objects' descriptions stay neutral: "four-voice analog-style
polysynth", not "after the Jupiter-4". Name only what the code or Nuno's
requests support (the lib/*.h headers' "after the ..."); for a patch with
no instrument behind it, the idea and its lineage (incommensurate loops,
cellular automata, feedback delay networks), never an invented model. No
artists or bands (Nuno, 2026-12-05: groove says "broken beat", not the West
London names he gave for its styles). Both say the project is a work in
progress: some patches sound very good, others not yet. What
stays everywhere: code credits where a licence or honesty needs them
(Braids, Elements, Dexed/msfa), the dexed voices' own names (data: RHODES
8, PROPHET-1), the source library's name, the drum kit's sample names. Code
comments and this file keep the engineering sources (service notes,
papers) as they are.

## Toolchain (identical layout on both machines)

- Ksoloti Patcher 1.1.0 at `~/.local/opt/ksoloti-1.1.0/ksoloti-1.1.0`, set to
  Firmware Mode "Axoloti Core".   (12 two-op PM voices, uint32 phases, 1024-point table, |I| <= 3 rad sot bundles a JRE, arm-none-eabi-gcc 9.3.1 and
  dfu-util in `platform_linux_x64/bin`.
- Object libraries live in `~/ksoloti/1.1.0/`. This repo is registered as a
  local library, `<filelib>` "axoloti-playground", in `ksoloti.prefs`.
- Patch compile flags and memory map: `firmware/Makefile.patch.mk` and
  `firmware/ramlink_axoloti.ld`. 44 KB SRAM1 holds code, rodata and data;
  64 KB SRAM3 is loadable; 50 KB CCM holds bss; 8 MB SDRAM is filled at
  runtime only.

## Working method

- **Measure on the board headless:** `./Ksoloti -runTest <file.axp|dir>`
  compiles, uploads, runs for 1 s and logs "DSP load". Close the GUI patcher
  first, since it holds the USB connection.
  - Test through `.axp` files, not bare `.axo`: a bare object becomes embedded
    and loses its relative includes.
  - If the board hangs, `-runTest` still compiles and keeps the build files
    under `~/ksoloti/1.1.0/build/<abs path>/`. Inspect `.cpp`, `.lst` and
    `.map` there without touching the board.
- **Recovering a hung board** ("Core not responding") takes a USB replug, which
  only Nuno can do. Ask for it once and arm a watcher that runs the next test
  on replug.
- **GUI:** launch detached with the log at `~/.cache/ksoloti/patcher.log`.
  Passing a file to a second `./Ksoloti` invocation opens it in the running
  instance: run it in the foreground, one file at a time, and check the log
  for "Main instance opening file" (hand-overs launched detached with
  `setsid ... &` were lost, 2026-12-02). `./Ksoloti` is a shell wrapper:
  killing it leaves the Java patcher running (2026-12-13), so a "restart"
  only hands the file over; stop the java child (or ask Nuno to close the
  window). A new `> patcher.log` while the old instance still writes leaves
  NUL bytes in the log: read it with `tr -d '\000'`.
- **Upload to SD Card without the GUI** (2026-12-18): `tools/sd_upload.sh
  <file.axp> ...` (`start:<file.axp>` also writes /start.bin) runs the
  patcher's own Patch.UploadToSDCard after the start-up of its -runTest
  mode (a class in package axoloti, `tools/sd_upload/`, compiled with the
  bundled JDK against Ksoloti.jar): patch.bin, patch.bin_sram3, the
  file-depends unless size and date match, the .axp backup, as the GUI
  writes them; then it reads the card's list back and compares each
  binary's size with the build's (exit 1 on a mismatch). Close the GUI
  first. An upload stops the running patch: the board plays again after
  a power cycle (it boots /start.bin) or a patch switch.
- **SD card from the laptop:** Board > Enter Card Reader Mode (only Nuno
  can click it) mounts the card at /media/nuno/0021-0000; copy, `sync`,
  `udisksctl unmount -b /dev/sda1` and `power-off -b /dev/sda`: the board
  comes back as Axoloti Core, and a patcher started before needs a restart
  to reconnect.
- **Controller MIDI:** with `patches/dev/midi_monitor.axp` live, log the
  laptop side with `aseqdump -p "Axoloti Core"`.
- **Sound demos** (README, `docs/audio/*.mp3`, Nuno asked 2026-12-03): host
  renders with the board's code, labelled as host sound, not the board
  (Nuno, 2026-12-05), dry unless the README says so, each file normalised
  to a -1 dBFS peak. Per patch two (2026-12-05, Nuno: "more sound
  examples"): `<patch>.mp3`, every preset on one phrase, and
  `<patch>_tour.mp3`, one take from power-on where the controls move as a
  hand moves them, every move the MIDI the Launchkey sends (CC ramps
  through the controller's own pickup, fader buttons, pads with pressure);
  groove also `groove_perform` and `groove_jazz` (Nuno: "groove loops with
  some jazzy chord progressions": four 4-note voicings over four styles;
  since 2026-12-07 the PROGRESSION page plays them, nothing recorded).
  A script's negative beats are a silent pre-roll before Play, cut from
  the file: a knob "turned" before Play in one message only anchors the
  pickup and never moves the value.
  After changing a patch's sound or presets, `make demos`
  (tools/make_demos.sh; ffmpeg, bc) and commit the MP3s with it; it also
  runs tools/make_peaks.sh (the waveforms and durations of the listening
  page). Every renderer is repeatable run to run and across rebuilds: no
  seed may come from an address (`this`): freak and soliton seeded from
  their addresses until 2026-12-05 (four presets each changed with every
  build); now from the voices' init order.
- **The listening page** `docs/index.html` (GitHub Pages from main /docs;
  Nuno asked 2026-12-05: GitHub plays no MP3 in a README): one file, the
  patches and demos in its DATA list (chapters [seconds, label]: keep them in
  step with the renderers' scene times and the README's scene lists), the
  waveforms from `docs/audio/peaks.js`. The README's banner is
  `docs/img/banner-{light,dark}.svg` (tools/make_banner.sh, names from
  patches/slots.txt). Edit these files with Edit or UTF-8-aware tools: a
  perl one-liner without -CSD double-encoded every non-ASCII character
  once (repaired byte for byte). In perl `s|...|...|`, `\|` in the
  pattern is an alternation, not a literal bar: an empty branch matched
  at offset 0 and pasted the replacement before `<objdefs` (2026-12-07).
  In a sed replacement, `&` is the whole match (not in perl): a LaTeX
  table row `a & b` pasted the old line into the new one; write `\&`.

## Rules learned the hard way

- **Clicks** (Nuno, 2026-12-05: the newest patches "are very click"). Two
  causes, both found and fixed: (1) DSP overload: near 100 % the firmware
  mutes (plate 4 x 20 modes 106-112 %, quartet's OTA stage 90-93.5 %);
  measure every bench before shipping. (2) Steps in the signal: a sustain
  level set at once (quartet, duo, dream: a preset moved a held note's
  VCA from 0 to 1), gains and VCA weights per block (duo), an HPF switched
  out (duo), a filter switched in from rest (duo), a strike jumping a
  filter state (howl), a preset's level, Q, drive or saturator at once
  (howl), Elements' reverb applying its amount (and diffusion) per block
  (every patch with fx_reverb), a delay time jump racing the read point at
  24 samples a sample (freak::Delay). Rule: anything that multiplies the
  signal moves in milliseconds (a one-pole per block plus a ramp per
  sample), a sustain level slews, a switch crossfades (duo's filters, 5 ms)
  or dips the output (howl's saturator, 2 + 2 ms), an excitation is spread
  (howl: into the low-pass state over a quarter period), a delay's read
  point moves at most kDelaySlew = 0.25 samples a sample. tests/click_metric.h
  measures isolated spikes of the second difference (a bright waveform
  repeats its edges and scores near 1; the clicks found scored 20-1600);
  each patch's test has click scenes that failed on the code before.
  A demo renderer that cuts a ringing preset dead clicks in the demo, not in
  the patch: fade the section's end (render_plate).
  The tours (2026-12-05) found more, all fixed with a failing test each:
  aeolian skipped a switched-off string 40 ms after the button while its
  waveguide still rang (now it rings out and is skipped only once its
  stored values are below -100 dB, proved to stay there undriven); groove's
  chorus read buf[512] when w - d rounded to exactly 512 (masked index),
  a retriggered drum or a choked open hat cut dead (a fade slot per pad,
  2 / 4 ms), drum group, mute, KILL and chords levels per block (5 ms
  one-pole + ramp), a preset on a ringing chord (dip 2 ms, switch, rise);
  dexed's output filter switched in from rest (5 ms crossfade), a new
  voice, algorithm or FEEDBACK re-voiced ringing notes (now from the next
  note: sounding notes keep what they started with); freak's FILTER MODE
  switched at once (LP/BP/HP weights over 15 blocks, the fade code in
  .sram3); westcoast's LPG MODE switched at once (5 ms) and LP mode cut
  its own low-passed tail when the light closed (gain fades first);
  strings' ENS MODE moved the delays 7 samples a sample (depths slew 1
  sample a block: <= 0.229 per sample); soliton played its stale SVF
  state before a fresh note. Not clicks but bugs of the same hunt: howl's
  FLIP silenced every preset (negative gain puts the resonances at odd
  multiples of h/2; the band-pass stays at h: now it moves to h/2, loop
  length at the new centre), duo's TYPE I reached 4.4 x full scale at VOL
  127 and audio/out hard-clips: the volume now multiplies inside
  duo_voice, then a soft limiter (bit-identical below 0.8, < 0.995 always;
  duo_v1.axp has no gain/vca any more). Lesson: a scripted tour through
  every control finds what preset demos never touch; measure each control
  change on a sounding note.

- Objects used in **polyphonic subpatches** must be trivially destructible.
  Otherwise the generated `static voice v[N]` calls newlib `atexit()`, which
  hung the board. Before uploading, `grep -c 'bl.*<atexit>' <build>.lst` must
  be 0. Use placement new into raw storage, as `objects/braids_osc.axo` does.
- Ksoloti stripped the Mutable Instruments oscillator code from the firmware
  tree but kept the headers and tables. Vendor upstream sources from commit
  `6165129…` so they match. Ksoloti's Braids header moved the delay lines
  into SDRAM, and its `Init()` allocates them; see `third_party/braids/README.md`.
- The firmware contains Clouds, Warps and Elements code (free in patch memory)
  and Braids' tables. Clouds costs 79–103 % DSP, so it is unusable alongside
  voices.
- Elements (`fx/lmnts`) needs `/shared/elements/*.raw` on the SD card, or it
  hangs the board.
- The Launchkey MK3 lights its pads only in DAW mode, through its second USB
  port. That port is not yet tested through the Axoloti host.

- Inlet and outlet names: the patcher doubles underscores in the generated
  identifiers (`rev_amount` → `outlet_rev__amount`), so use names without `_`.
- freak v1 architecture: `launchkey_ctl` (one per patch) writes
  `freak::bus()`, a namespace-scope POD in `lib/launchkey_ctl.h`. The patch is
  one translation unit, so there is one instance. `freak_voice` and
  `fx_delay` read it, with no wires. Change the mapping in the header, keep
  `tests/` and `docs/cheatsheet.tex` in step, and run `make test cheatsheet`.
- **One Launchkey layout for every patch** (Nuno, 2026-12-01; the
  common ground is in `lib/launchkey_ctl.h`, the Components set-up in
  `docs/launchkey_custom_modes.md`):
  - Knob pages are the pot Custom Modes (Shift + top pad 5/6/7): CC 21-28
    SOUND, 41-48 MOD, 51-58 FX, ch 1 (`pot_cc`). A two-page patch puts its
    second page on modes 2 and 3. No button selects a page any more:
    the buttons right of the pads are free (groove keeps its held buttons
    there), the two left of the pads only switch patches, Device Select /
    Lock held + a preset pad give a preset its built-in back / save it
    (since 2026-12-07; see Open items, saved presets).
  - Since 2026-12-18 (quartet's concert panel carried to the others; Nuno:
    "The sliders are preferable to edit in realtime than pots"): faders
    1-4 = LFO rate, LFO depth, cutoff, resonance; faders 5-8 the patch's
    other played controls (INPUT on 8 where there is one); SOUND knobs 1-4
    the amp envelope, 5-8 a second envelope or what is set and left; FX
    knobs 1-6 = glide, delay time/fb/mix, reverb, reverb time; fader 9
    volume (its law per patch; only quartet's has unity at 119 and gain
    above); buttons 1 LFO wave (under LFO rate; it was 3 until later on
    2026-12-18, Nuno: "move LFO WAVE to button 1"), 5 glide, 6 key track,
    7 velocity, 8 the effect, 9 next preset; Play = HOLD; a switch sits under the slider it
    modifies (Nuno, 2026-12-05). Exceptions, whose faders already carry
    what is played: the grooveboxes (groove, colony, grit: the mix),
    aeolian (its strings), westcoast (its timbre). soliton and prism (out
    of the switcher) keep the old layout: SOUND knobs 1-2 LFO, 7-8 cutoff
    and resonance, faders 1-4 the amp envelope. Before 2026-12-18 that
    old layout was everyone's.
  - Fader buttons act on **every** CC 11-19 message: the factory buttons
    toggle 127/0, so each press acts (Nuno asked). Keep the faders' custom
    mode at the factory Toggle: Momentary would act twice per press.
  - PATCH pad mode (pad Custom Mode 1): top row ch 15 = patches 1-8,
    bottom row ch 14 = patches 9-16 (`lib/patch_switch.h`; Nuno,
    2026-12-05: "16 patches thru the custom mode 1 for pads"; it recalled
    presets until then, and `preset_note` is gone from every controller:
    presets are the Drum mode's top pads, groove's synth presets NEXT
    PRESET only).
    Nuno wrote the pads as the white keys C3..C4 in Components, which is
    MIDI 60 62 64 65 67 69 71 72 (Components names middle C "C3"; logged
    with aseqdump 2026-12-02, with velocity and poly pressure); the
    mapping is `lib/patch_pads.h`.
  - Remapping presets: permute the preset tables with a script, then diff
    every preset's published bus, old headers (`git show HEAD:lib/...`)
    against new: all eight controllers came out bit-identical, apart from
    the intended quartet wave changes.
  - The cheat sheets are one document (Nuno, 2026-12-01):
    `docs/cheatsheets.pdf` = a cover page (contents, the Launchkey set-up,
    the common ground, each patch on it) + the eight sheets, bound with
    pdfpages (`make cheatsheet`). Each patch keeps its own
    `docs/*cheatsheet.tex`; those PDFs are untracked build steps.
  - iPad version (Nuno, 2026-12-04: "fits well in iPad format 9th
    generation"): `docs/cheatsheets_ipad.pdf`, built by `make cheatsheet`
    from the same sources with `\def\ipad{}` (jobname `*_ipad`). Each page
    is the screen at its real size, 208 x 156 mm landscape (2160 x 1620 px
    at 264 ppi), so 9.2 pt shows as 9.2 pt; landscape was my choice (the
    panel keeps 70 % of its size, 51 % in portrait). The layout lives in
    `docs/sheet_layout.tex`: sheets write `\begin{blk}{w}` (A4 minipage,
    iPad a run of a 2-column flow), `\nextblk`, `\pg` (A4 page break; on
    the iPad chapters run on), `\panel{tikz}` (full width, scaled),
    `\widestart`/`\wideend`, `\ipadnewpage`, `\onipad{iPad}{A4}`; the ctl
    tables break between rows there. A big unbreakable table can still
    overflow a short column: `make cheatsheet` fails on any box > 3 pt
    over (`tools/check_overfull.sh`); fix with `\ipadnewpage` or
    `\onipad`. The binder opens on a picker (Nuno, 2026-12-07: the labels
    at hand when changing patch): the PATCH pads as 16 tiles, each a link
    to its patch's panel page; "◀ patches" and "contents" links on every
    page, and a
    bookmark per chapter (`*_ipad.chap`). The A4 output stayed
    pixel-identical through the conversion (150 dpi, every page).
  - The overlays (`docs/overlays.pdf`, Nuno 2026-12-01) are two blocks
    per patch, laid over the panel with the windows cut out: knobs + pads
    (+ the buttons beside them), faders + fader buttons (+ a transport
    legend). Positions come from the user guide's top-view photo
    (p. 9, thresholded), in units of the pad pitch P and fader pitch F.
    P and F measured by Nuno (2026-12-02): knob 1 -> 8 = 165 mm (P =
    23.57 mm), fader 1 -> Master = 195 mm (F = 24.375 mm). The photo-based
    estimate (27 mm) had been 13 % too big: measure before trusting a
    scale taken from photos. At that size the left legend got one line
    shorter (the hold-gesture line went; it is on the PATCH label).
  - Label strips too (Nuno, 2026-12-05: "the complete panels do not add
    much"; both kept): `docs/overlays_strips.pdf`, per patch strip A
    (knobs + presets, between the knobs and the top pads), B (bottom
    pads), C (fader names on top, button labels below, between the fader
    slots and the buttons) and a card (track, wheels, transport). Labels
    live once, in `docs/overlay_labels.tex` (`\Lab<patch>`), read by both
    documents; the strips take `\Pmm`/`\Fmm` from `docs/overlays.tex`.
    The overlays stayed pixel-identical through the move (150 dpi, 16
    pages). Rules in `mk/overlays_strips.mk` (the Makefile includes
    `mk/*.mk`: patches and documents on trial keep their rules there).
- **Do not trust Ksoloti's Mutable Instruments wrappers to size buffers
  correctly.** The factory fx/lmnts/reverb (32 KB allocated, 64 KB used) and
  the Braids delay lines (8200 bytes allocated, 16384 used) both overran.
  sdram_malloc is a bump allocator, so an overrun silently corrupts the next
  object's memory, and the result depends on init order. Check each engine's
  real buffer size (`sizeof`, FxEngine template size) and run `make render`
  under ASan.
- If the board "sounds wrong", probe before guessing: put `dev/probe` (id
  attribute) at each stage and run `-runTest`; the probe logs are staggered,
  because the log keeps only one message per burst. Compare with the host
  render (`make render`).
- Inside a polyphonic subpatch the generated code has a class named `voice`,
  so never name an object member `voice`.
- SRAM1 is at 92 % (41.6 of 44 KB) with freak v1 (2026-12-01; 95 % before the page buttons went); the next addition needs code moved to SRAM3. Braids is compiled at -Os by a pragma in third_party/braids/digital_oscillator.cc (17 KB instead of 24 KB; about +1 % DSP per voice). The next code growth has to
  go to SRAM3 (`__attribute__((section(".sram3")))`), or Braids has to shrink.

- grains (SD-card patch): the engine costs **1.76 % DSP per live grain** on the
  board. The cost is mostly compute, not SDRAM: a CCM-resident source saved only
  0.2 % per grain. The pool is 20 grains (idle 41 %, full 75.5 %).
  `GrainsCtl` is compiled at -Os by a pragma in lib/grains_ctl.h; at -O3 it was
  17 KB of SRAM1.
- SD file reads from a patch: sector-aligned file offsets and 4-byte-aligned
  buffers only (`STM32_SDC_SDIO_UNALIGNED_SUPPORT FALSE`). `sdram_malloc`
  returns the SDRAM base when it is full (check `sdram_get_free()`) and is not
  thread-safe (the loader waits for the first DSP tick). `-runTest` does not
  copy `file-depends`; Live in the GUI or Upload to SD Card does. ChibiOS is
  3.2.1: use `THD_WORKING_AREA`, `chThdShouldTerminateX`, `ST2MS`.
- Two patches: grains on the SD card (`/start.bin`, plus `/grains/*.wav`),
  freak in flash. The board boots the SD one when a card is in, so pulling the
  card always recovers freak.

- groove (third patch, its own SD card): Nuno asked for drums and a broken-beat
  groove for this patch (2026-11-11), so the "no drums / no genre framing"
  rules above apply to freak and grains, not to groove. Kit: CC0 only (the repo
  is public); `tools/make_kit.sh` pins the source commits. Nuno found the
  acoustic kit too reverby: the kit is drum machines only (dry). 2026-12-03
  (Nuno): all 16 styles broken beat ("4hero, Bugz in the Attic, Mark de
  Clive-Lowe, Domu, Seiji, Dego and Kaidi Tatham"; 12 new, the first four on
  pads 13-16), the drum send 0 at power-on (no reverb or delay on the drums
  by default), and features on the free custom modes: BEAT page (pot mode
  4, CC 81-88, not 61-68: CC 64 is the pedal) and PERFORM pads (pad mode 2,
  ch 13/12). Beat repeat, scenes (4 x 4.6 KB, bss) and the fill live in
  the sequencer and controller; drum voices tune and decay (16.16 read with
  interpolation; the plain copy path at rate 1). Board, first version (one
  1 s reading each): idle 46 %, beat + 4-voice chord 82 % (80.5 % before),
  BEAT page at its costliest 85 % (`patches/dev/groove_autoplay_beat.axp`).
  - Later on 2026-12-03 Nuno played it: "the evolve and density are not
    working, the busy and sparse also. The drum loop seems to have only two
    bars. the pattern variations are not working". Measured: they acted on
    the style's few optional strokes only (per 4-bar lap of 66-129
    strokes, DENSITY 0 / 1 changed 0-12 / 2-9, a variation 0-12, bars 3-4
    vs 1-2 0-2), and EVOLVE did nothing at DENSITY's centre (a bug: the lap
    draw was never consulted there). **Lesson: measure how much a
    "variation" control changes before shipping it.**
  - Rewritten as ranks (`loop_bar`, `Groove::plays`): every stroke 1..255
    (skeleton 255; written strokes 128+, so bars 1-2 of a new style still
    play exactly as written at the centre, tested; generated candidates
    below 128: hats, ghost snares, kicks, percussion). The rank sits in the
    event's vel byte (EVF_GEN; velocity from pad and class), so the event
    arrays did not grow: CCM had 7 KB left. DENSITY is a threshold (255,
    128, 1 at 0, 1/2, 1: nested sets); EVOLVE moves ranks by up to
    80 x evolve, a new draw each lap; bar 3 re-ranked +-36, bar 4 too plus
    a fill; a variation re-ranks +-40 and moves kicks. Per lap now: DENSITY
    0 -52..-110, BUSY (0.8) +42..+104, EVOLVE 1/2 8-20 changes, a variation
    14-31, bars 3-4 vs 1-2 4-15.
  - CHORDS page (2026-12-03, pot mode 2: rhythm, arp, length, transpose,
    octave, variation, velocity, lay back on the recorded chords) is gone:
    Nuno, 2026-12-07: "the chords modifiers with custom mode pots 2 are not
    working properly. Instead use this pots to make auto chord
    progressions", then chose a keyboard split, a WANDER mode and no arps.
    PROGRESSION page (`lib/groove_prog.h`, CC 41-48): PROGRESSION (off, 8
    progressions, WANDER major/minor by harmonic function), CHANGES (2 bars,
    bar, pushed, half bar), COLOUR, VOICING (close, drop 2, spread,
    fourths; least motion, the voicing's mean within +-6 of REGISTER),
    REGISTER, RHYTHM (held or kRhythms), VARIATION, LENGTH. Keys below
    MIDI 48 (the lowest octave at the default octave) set the key, silent;
    keys above and the loop's notes are the melody: the progression keeps
    clamp(4 - m, 2, 4) tones (3rd and 7th first), so with up to 2 melody
    notes no gate-on voice is stolen (proved in the header, tested on a
    400k-block stress). Harmony moves only on even 16ths, so swing never
    moves it. The loop's notes now play as recorded (no modifier).
    Engine and tables in SRAM3 (FREAK_COLD, `.sram3.prog`): groove_v1
    offline SRAM1 43.8 KB (97.15 %, was 98.35 %), SRAM3 4.5 KB. Board
    (2026-12-07, probe-free copies of the autoplay benches, 2 readings
    each): HEAD held chord + BEAT worst 84.5-85.5 %, new 86-86.5 %; the
    busiest progression (autoplay 4: WANDER minor, 2 a bar, the 16th
    figure, BEAT worst) 88 %. The 4 probes add about 6.5 % (92.5 / 94 %),
    and HEAD with them overflowed SRAM1 (100.28 %): compare benches
    without probes. A pushed change is silent when nothing sounds and the
    rhythm has no strike on the 14th 16th (by design: a change ties only
    what sounds); the off-beats and pushes rhythms strike there.
    The pending queue is ordered (a release and the next strike at one
    tick must not swap). Tempo 40-180 BPM (Nuno).
  - The synth (Nuno, 2026-12-03): SYNTH knobs 1-2 are LFO rate and depth
    (the common ground; depth = +-3 octaves on the cutoff); Track < steps
    the wave (saw, triangle, pulse, sine), Track > the shape level 0-3 (how
    far the LFO moves pulse width, triangle symmetry, a second saw's phase,
    the sine's self-PM); presets moved to NEXT PRESET and the PATCH pads.
    Fader 8 is CRUSH (sample hold + rounding on the chords; was DECAY, now
    the preset's). The oscillator fills a block buffer with one plain loop
    per wave: a switch inside the voice loop would be unswitched by -O3
    into four copies of it. Triangle: quartet's 4-point BLAMP at both
    corners (-76 / -72 dB aliasing at 2090 Hz symmetric / skewed, naive
    -42 / -39). Offline ARM build: **SRAM1 43.4 of 44 KB (96.4 %)**: the
    next groove code must go to SRAM3. DSP not yet measured.
  - The cheat sheets are short manuals (Nuno, 2026-12-03/04: "more concise
    but readable ... more like a manual"): groove first, then the other
    seven on its template (\head, \sect, \body, the ctl table; page 1 the
    panel and a quick start). 4 pages each, dexed 5; the binder 34. The
    rewrite corrected several old statements against the code.
  The loop is always 4 bars: Nuno asked
  (a length button with no display is guesswork). The hub drains
  MIDI from a ring in `tick()`, so the looper state has one writer. The
  sequencer and controller are at -Os; per-sample code stays at -O3.
  `make render_groove` with mode `tour` renders every style for one lap.

- soliton (fourth patch 2026-11-12 to 2026-12-02, when dexed took switcher
  slot 4; back as slot 12 on 2026-12-05, its sheet rewritten as a manual;
  Play is free in it, no HOLD: its keys go to midi/in/keyb in the
  polyphonic subpatch, not through the controller):
  each voice's oscillator is a periodic field evolving under Burgers, KdV,
  Kuramoto–Sivashinsky or focusing NLS (`lib/soliton_field.h`; numerics and
  their reasons are in its header). Lessons:
  - **FFT cost on the board** (DWT cycle counter, `objects/dev/soliton_cycles*`):
    radix-2 was 22,000 cycles for 128 complex points. CMSIS-DSP 1.6's radix 8
    (vendored in `third_party/cmsis_fft`, namespaced, because the firmware's
    `arm_*` symbols would clash) plus the firmware's assembly
    `arm_bitreversal_32` (declared `extern "C"`) take 9,300; a 128-point real
    FFT takes 5,700.
  - **DSP load is a 2 ms moving average**, and above the limit the firmware
    mutes the output. So per-tick work must be bounded: a field step is 12
    work items of at most ~8,000 cycles, and the voices take turns by the
    parity of the controller's tick (`SolBus::tick`, global, so idle voices
    cannot fall into step). One item per tick for all 3 voices measured
    89–90.5 %; taking turns, 61.5–68.5 %.
  - Integrating-factor RK4 blew up on KdV at large dispersion; Strang
    splitting (exact linear flow, RK4 on the nonlinear term) fixed it. Split-step
    NLS resonates when the top mode's linear phase per substep nears pi
    (Weideman–Herbst): the step bounds it at 2.5 rad.
  - `./tests/render_soliton <dir> probe` and `patches/bench_soliton/probe_c3.axp`
    printed identical RMS, peak and zero-crossing numbers: host and board agree.

- aeolian (fifth patch, 2026-11-12; on the card): a wind harp. Nuno asked
  for "something wild, droning or ambient, out of the box"; I proposed and
  built it. Eight waveguide strings, each driven by a van der Pol wake at the
  Strouhal frequency (Facchinetti–de Langre wake-oscillator model, velocity
  coupling normalised by the lift so the loop gain does not depend on U or d).
  Lessons:
  - A per-sample division, int/float conversions and member reloads made a
    string cost 265 cycles per sample (104.5 % DSP). Locals, integer
    indices with power-of-two buffers, a division-free damping polynomial and
    round-robin parameter updates: ~150 cycles, 75.5 %.
  - The loss filter must be pitch-relative (kappa = T60 at 4 kHz / T60 of
    the fundamental, b solved per string): a fixed b killed dark high strings.
  - Gaussian draws for the wind interleaved with other draws from one
    xorshift stream biased the gusts by 4 standard errors: separate
    splitmix32 stream.
  - The controller publishes every other tick; init() publishes too, and the
    renderer mirrors the object's init + one tick, or the (chaotic) host and
    board runs diverge. They then match to the digit.

- raw (sixth patch, 2026-11-13; on the card): a monosynth after the MS-20,
  Nuno's request ("raw monosynth, like a Korg MS-20"). HPF + LPF: the
  Korg-35 (since 2026-12-03, below; ZDF, one scalar solve per sample;
  uniqueness and BIBO arguments in `lib/raw_voice.h`), the
  voice at 96 kHz with a 55-tap half-band decimator. 2026-12-01 (Nuno):
  the audio input joins the mixer (before both filters) at
  the INPUT fader (6, as in quartet; Nuno chose to give up EG1 DELAY,
  0 in every preset, now fixed at 0), upsampled 48 -> 96 kHz by linear
  interpolation (passband cos^2(pi f / 96 kHz): -1 dB at 10 kHz; images
  above 24 kHz, removed by the decimator). SRAM1 22.6 -> 23.2 KB; DSP not
  re-measured (estimate < +0.5 %). Lessons:
  - DSP: the voice is 40-48 % (constant), the patch 70.5-79.5 %. One filter
    sample is ~167 cycles: three VDIVs (14 cycles each) and their dependency
    chain dominate. A branch-free clamp version of the clip was slower.
    `fast_sin`'s range reduction has a division: a dedicated G = s/(s+c)
    on [0, pi/4] halved the coefficient cost. 1/dt interpolated per
    sub-block instead of divided per sample. Mono `fx_delay` instead of
    `fx_delay_st`: -4 %.
  - Newton from the previous output had a 2e-2 local error at saw edges;
    starting from the secant linearisation through the origin brought it to
    6e-5 for one extra division.
  - MS-20 EG1 has no decay, so EG1 -> pitch would detune held notes; here
    PITCH<EG1 sweeps into the note (offset = amount (1 - EG1)). A departure
    from the panel, flagged to Nuno.
  - `./tests/render_raw <dir> probe` and `patches/bench_raw/probe_c3.axp`
    print identical RMS and peak (zero crossings differ by one: the probe
    starts its count against 0).
  - 2026-12-03 (Nuno asked to bring raw closer to the MS-20): the filters
    follow T. E. Stinchcombe, "A Study of the Korg MS10 & MS20 Filters"
    (2006, free PDF; not in the repo). The Korg-35 has its 1N4148 diodes
    in the FORWARD path (the later OTA filter has them in the feedback,
    which is what raw had modelled); loaded Sallen-Key, R1 = R2/3,
    C1 = 3 C2: oscillation from K = 7/3; the HPF is 6 dB/oct (the input
    on C2). The diode stage is a 1024-segment table of its exact curve
    (built at init, 8 KB CCM). Assumed, to tune by ear: the gain staging
    (kRawStage 2: one VCO at full reaches the knee) and kPeakMax = 1.1 x
    7/3. DRIVE is now the filters' input level (the cubic drive stage is
    gone). Not modelled: the transistor resistors' own non-linearity
    (asymmetric resonance, sec. 4), the cutoff converter's top end.
  - **On the M4, float compares cost a VMRS stall each**: the first table
    lookup (range test, sign, three compares and branches) made a filter
    sample 258 cycles and the patch 90.5 % DSP. Integer compare on the
    float's bits, the sign copied as a bit, {m, b} pairs, one lookup less:
    190 cycles (the cubic model was 165), patch 72-80 % (was 70.5-79.5 %).
    Read the .lst of a cycles bench before guessing.
  - Interpolating the filter coefficients 1/D, 1/a per sub-block (to save
    a division) broke their consistency with g at S&H cutoff jumps: the
    random-settings voice test's peak rose from 0.96 to 1.44. Coefficients
    are exact per sample, from the interpolated g.
  - Newton from the previous sample's tangent: 1e-2 to 0.27 local error at
    saw edges; two fixed-point steps from V = A, then two Newton steps:
    3e-5. Host and board probe still agree.

- quartet (seventh patch, 2026-11-13/14; on the card, the startup patch):
  four voices after the Roland Jupiter-4, which Nuno owns ("very
  unpractical"). He asked to go slowly (one step per review) and decided:
  no factory presets, POLY and UNISON only, one ADSR shared by VCF and VCA
  with a VCA GATE switch (Juno style), no arpeggiator (the Launchkey has
  one), no delay or reverb (an external pedal), the S&H pad a switch, the
  sub in four levels. Sources: Roland's spec page (403 for fetches; Nuno
  pasted it), the owner's manual OCR on archive.org/stream (fetchable),
  AMSynths' AM8104 page (4-pole OTA LPF + 1-pole HPF). Lessons:
  - **Estimate cycles, then measure early**: the first board run was
    123.5 % DSP (estimated ~30 %). The full OTA model (four saturating
    stages, predictor-corrector, 6 divisions) cost 641 cycles/sample per
    voice: ~450 instructions, 125 vmul. The board filter is `Ladder4`
    (linear stages + the diode-like limiter, one scalar solve): 178
    cycles. The full model stays in the header as the host reference.
  - Any per-sample saturation inside the resonance loop evaluated from the
    previous sample (lag-one, extrapolated, first stage only) detuned the
    self-oscillation with frequency (0.88 -> 0.96 fc). Only a corrector
    pass fixed it; with linear stages and a memoryless limiter the
    oscillation sits exactly at fc.
  - 4-point BLEP (integrated cubic B-spline) beat the 2-point PolyBLEP by
    13 dB of aliasing at every pitch, for a few multiplies.
  - The voice's hot state goes into locals for the sample loop (stores to
    out[] force member reloads), as in aeolian.
  - A -80 dB noise floor at the filter input lets self-oscillation start
    with every source off.
  - DSP: idle 8.5 %, four voices 64.5 %, worst + Ensemble 72 %. With the
    triangle, the input path and the voice cards (2026-12-03, one 1 s
    reading each): 11 %, 70 %, 73 %; SRAM1 21.9 KB, atexit 0. The benches
    have no `audio/in` object (the input path runs on silence).
  - 2026-12-01 (Nuno): a triangle as the power-on wave (4-point BLAMP, the
    BLEP's integral: -89/-78/-76 dB aliasing at C4/C6/C7, naive -69/-50/-42);
    WAVE (button 1) cycles TRI, SQUARE, PULSE 40/30/20/10 %, PWM, SAW, OFF
    (Nuno chose widths then PWM; the PW knob is gone); the audio input
    (`audio/in stereo` -> quartet_voices inl/inr, L + R) into every
    sounding voice's filters at the INPUT fader (6), not part of a
    preset. SRAM1 18.7 -> 20.0 KB. DSP estimate < +1 %; measured
    (2026-12-03, with the voice cards) +5.5 % with four voices: the
    estimate was low.
    Patches with room for the input through a filter: raw (done, below),
    westcoast (through the LPGs), grains, soliton; freak only just (SRAM1
    92 %), groove hardly (82-85 % DSP), aeolian has no filter.
  - 2026-12-03, the JP-4 against its sources (owner's manual, archive.org
    `synthmanual-roland-jp-4-owners-manual`; Service Notes 2nd ed. 1981,
    archive.org `roland_JP-4_SERVICE_NOTES`; Roland's spec page, Wayback):
    TWO ADSRs per voice (VCF and VCA; quartet shares one, Nuno's choice);
    pulse widths 50/40/20/10 % (quartet: 40/30/20/10, Nuno's choice: to
    check on his panel), PWM depth in the same 4 steps; sub on/off only
    (quartet: 4 levels, Nuno asked); no triangle (Nuno asked for one);
    sliders in 6-bit steps even in MANUAL (64 steps, "digital steps");
    voices differ (envelopes 0 to +40 % slower than the fastest, filters
    track worse than the oscillators); assign modes POLY-1, POLY-2 (fill
    from A), UNISON-1, UNISON-2 (1 key 4 voices, 2 keys 2+2, 3-4 one each);
    LEVEL overload distorts by design; HPF 40 Hz-5 kHz 1-pole; LFO and S&H
    as quartet has them. AMSynths (a clone maker, not Roland) adds: a
    stepped saw (CMOS divider: 16 steps per cycle at 16', fewer higher), a
    pulse derived from it (width depends on range), the sub through an RC
    low-pass at 482 Hz. Done: voice cards (kQEnvCard 1.00-1.35, kQCutCard
    +-0.012 octave, by voice), POLY 2 and UNISON 2 on bottom pads 4 and 5.
    Proposed to Nuno, not done: two ADSRs, the 50/40/20/10 widths (done
    2026-12-18), 6-bit steps, the stepped saw and the sub's RC, a LEVEL
    overload.
  - 2026-12-18 (Nuno: "look for the jupiter 4 service manual ... closer to
    the original"): the Service Notes' OCR (`JP-4_SERVICE_NOTES_djvu.txt`)
    read through by a fetch agent (OCR text, garbled in places; quotes in
    the session, not re-checked by me). Facts beyond the list above: spec
    table "PORTAMENTO (1 sec/8va.)" and adjustment sec. 3, C0 -> C4 steady
    in "4-5 sec" (so a constant rate, about 1 s an octave: inferred; quartet
    glided in a constant time, 0-2 s, until the same day: now the rate); "CONTROLLER: VCO over +-1 Oct., VCF
    over +-2 Oct. (RESONANCE PITCH), VCA over +12 dB" are the bender's
    ranges (quartet's BEND>VCO/VCF/VCA tops match), not a LEVEL overload;
    VCO RANGE 16', 8', 4' (quartet adds 32'); TUNING +-50 cents. VCF:
    four vari-gm OTAs, BA662 selected, from Feb 1981 an IR3109; IC17 sets
    the Q; sec. 11-A: all modules "begin resonating simultaneously when RES
    is raised to 7-8"; sec. 12 tunes the filter by its oscillation at RES
    10 (A2 = 880 Hz; tracking within 10 beats a second). Envelopes: two
    per voice, made by counting pulses (IC25 flip-flop, IC22 switch, C20);
    calibrated (the slider setting not reported) the shortest module 5 s
    attack, 4 s decay / release (to 1/10 of the peak), the others 0 to +40 % (quartet's
    cards 1.00-1.35). The saw: a 555 one-shot, a divider (IC6), a
    multiplexer (IC7) and a saw generator synchronised to the selected
    division, its level held by switched resistors (R18-R24): the text does
    not say it is stepped (AMSynths' stepped saw is not confirmed). Ensemble:
    two MN3004 BBDs, trimmed so that "distortions occur at the same time and
    symmetrically to both peaks" as LEVEL rises (the overload: symmetric,
    in the chorus); its clock and rate not given. Sliders: 6-bit A/D, a
    setting between two steps "jitters". Not found: curves, the VCF's slope
    and cutoff range, the ensemble's rate and depth.
  - 2026-12-05 (Nuno: "improve the filters ... capture the character"):
    the board low-pass is `OtaCascade` (`lib/ladder_nl.h`): stage 1 an OTA
    (cubic tanh stand-in) solved together with the limited feedback (one
    equation, phi' >= 1, exactly one root; bracket and a state clamp make
    it bounded for any solve error), stages 2-4 linear. Service Notes
    (sec. 11-A): onset at RES 7-8, so kQResMax 5.333 (the presets' RES
    scaled by 4.6/5.333 to keep their feedback). kQDrive 0.75, kQFbLim
    1.5 assumed (the scan shows no attenuators): a saw + sub at C3 through
    300 Hz slews 8 % rms from linear (the full four-stage model 11.5 %).
    Lessons: the self-oscillation's detune is set by drive x limit and is
    flat across the cutoff range, so dividing g (not fc) by the measured
    ratio (kQCal 0.9672) puts it on the cutoff at every cutoff (0.1 % from
    100 Hz to 14 kHz at RES 1; up to 2.4 % sharp just past the onset).
    Two Newton steps leave up to 5e-2 in stage 1 at isolated saw edges but
    1e-6 rms at the output (three linear poles follow): test the output,
    not the residual. A plain-Newton reference root diverged: bisect.
    Board (2026-12-05, one reading each): four voices 90.5 %, every source
    + full RES + Ensemble 93.5 % (the estimate was +11 %: the start divides
    once more when stage 1 saturates; the cycles bench, on a steady input,
    said 268 against Ladder4's 179 cycles a sample). Near 100 % the firmware
    mutes, which Nuno heard as clicks: so `kQOtaFilter = false`, Ladder4
    plays (74-76 %), the OTA stage stays tested in the code. One Newton step
    instead of two, or a chord-Newton second step, fails the solve tests at
    RES 1 (2.7e-1, 3.6e-2 rms from the exact root): a cheaper OTA needs a
    better start, not fewer steps.

- westcoast (eighth patch, 2026-11-25; switcher slot 8): Nuno asked for
  "a last west-coast type of patch". Four voices, each a complex oscillator
  (modulation oscillator morphing sine/triangle/square, through-zero FM of
  a sine, a sine wavefolder with symmetry) into a vactrol low-pass gate
  (ping or function), a function generator and uncertainty, after Buchla's
  259/292/281/266. `lib/west_voice.h`, `lib/west_ctl.h`. Lessons:
  - All voices run at 96 kHz and are summed before one half-band decimator
    (raw_voice.h's), so decimation is paid once.
  - Polynomial sines with branches cost 717 cycles/sample per voice; a
    1024-point sine table (bss, linear interpolation, error < 1e-5) and
    locals brought it to 542. Coefficients every 8 samples instead of 4:
    four voices held 80.5 % -> 74.5 % DSP (idle 13 %).
  - **A preset that makes no sound is a bug the tests must catch**: the
    pinged COMBO presets peaked at -26 dB (a 2 ms strike only opened the
    vactrol to 0.59). The strike now drives it to the key's velocity, and
    `tests/test_west.cpp` renders every preset and fails below -20 dBFS.

- dexed (fourth patch, switcher slot 4, slot 3 since 2026-12-03; 2026-12-02; Nuno: "replace the
  soliton patch by a Dexed version", presets three classic e-pianos, three
  Rhodes, two Prophet-1): six DX7 voices, msfa (Dexed's Apache-2.0
  engine, `third_party/msfa`, its README lists every change and its
  exactness argument; Dexed's Mark I and OPL engines are GPL, not used).
  Presets: DX7 ROM1A/1B E.PIANO 1-3 and five voices from the CC0
  Yamaha-DX7-patch-library (4-7 byte-identical to Nuno's Dexed cartridges in
  ~/.local/share/DigitalSuburban/Dexed/Cartridges, which came from that
  library). Pad 8 (Nuno's pick, 2026-12-02: "PROPHET-1", "slightly detuned,
  slight slow LFO feeling") is the library's other PROPHET-1: its bank's
  checksum fails (bytes in range, unverified); its four carriers are fixed
  at 1 Hz, hence the slow motion, and up to 0.17 FS below 10 Hz: dexed's
  output has a 5 Hz DC blocker. The controls edit the DX7 voice (`dx_edit`, centre = preset).
  Lessons:
  - **Measure note-on cost, not only per-sample cost**: msfa's `osc_freq`
    does a double `exp` + `log` per operator: 18-45 k cycles per note-on
    (a block is 56 k). Tabulated (identical values): 2.7-3.9 k. Note-ons
    are also paced, at most 2 per block.
  - GCC 9 spills `((int64_t)a * b) >> n` to the stack in tight loops; a
    32-bit product where provably exact, or SMULL by inline asm, fixed it.
  - `virtual ~X() {}` in vendored code needs `operator delete`, which the
    firmware lacks: link error. Remove it (also makes X trivially
    destructible).
  - msfa leaves `Dx7Note::fb_buf_` uninitialised: zero the storage, or the
    host renders are not even deterministic.
  - Budget: the patch idles at 33 % (Elements reverb 21 %), a sounding
    voice adds ~7.8 %: 8 voices + delay hit 95.5 %, so 6 voices (79.5 %).
    Eight would need a cheaper reverb or a faster engine.
  - More voices (Nuno, 2026-12-02: "exactly the E-Pianos, Rhodes, Prophets,
    FM Basses, as much as possible", Arm/Select to cycle): 136 voices in
    groups of 8 = the 8 favourites + Dexed cartridges in `/dexed/*.syx`
    on the card (`lib/dexed_library.h`, loaded into SDRAM by a thread,
    `objects/dexed_bank.axo`; up to 12). The four in `objects/dexed_syx`
    (file-depends: Upload to SD Card / Live copy them; `-runTest` does
    not) come from `make dexed_banks` (tools/make_dexed_banks.sh, pinned
    library commit): per category the 32 most widespread distinct sounds
    counting only copies under a matching name (any-name matching pulled
    in "E.BASS B" as a Rhodes), valid-checksum banks only, each rendered
    (bare peak 0.1-1.0). Top pads = group voices, buttons right of the pads (CC
    104/105) = group -/+, bottom pads 5-8 = cartridge 1-4, Arm/Select
    (fader button 9, CC 19) = next voice. Loader compiled and linked with
    the patcher's makefile (offline, GUI open); not yet run on the board.
  - **Amplitude modulation is expensive**: per operator with AMS > 0,
    msfa's compute() calls a double exp() every block (software double,
    about a voice's worth of cycles; estimated from the note-on
    measurements, not measured itself). Nuno saw 100 % DSP on 12 cartridge
    voices with AMS; the builder now skips AMS voices (test_dexed checks).
    A cartridge Nuno adds may still have them; a float or table exp in
    dx7note.cc would remove the cost (not done: he asked to replace them).
  - Two engines (Nuno, 2026-12-02, accepted GPL-3.0 for dexed): Dexed's
    Mark I (`third_party/dexed_mki`, GPL-3.0, Dexed's default) and msfa's
    Modern (power-on here since 2026-12-05, Nuno's choice; Mark I until then); fader button 1 (3 since 2026-12-18) switches the engine for new
    notes (each Dx7Note keeps the engine it started with: the engines keep
    gain_out on different scales). Levels match within 0.1 dB; the sound
    differs 38-53 dB below the signal. Board (patches/bench_dexed): Mark
    I as upstream wrote it took 1.6x Modern (its sine lookup branches on
    quadrant and sign): six keys held 108 % DSP. A branch-free lookup with
    full-cycle tables (identical for all inputs, tested exhaustively):
    84.5 % (Modern 82 %); per block for the 8 favourites 34,061 vs
    31,628 cycles.
  - Mark I clicked at every note start (Nuno): upstream ramps an
    operator's level in decibels across a block, so from silence the
    amplitude rose in the last 2-3 samples; 16-sample blocks (Dexed 64)
    made it 4x steeper. Jumps over 6 dB in a block now ramp in amplitude
    (third_party/dexed_mki change 5; algorithms 4/6 feedback ops too,
    change 6); onset steps now match Modern (test over all 136 voices).
    Lesson: when a block-based engine runs at a smaller block than it was
    written for, check its per-block interpolation at onsets.
  - **libm costs SRAM1**: Mark I's table set-up (sin, log2f, roundf)
    pulled ~6 KB of newlib code, tanf ~2.8 KB: SRAM1 overflowed by 3.5 KB.
    Same values without them (Taylor sin, double log already linked,
    floor; tests compare all entries) and fast_tan_pi: 39.5 KB. Check
    the map (`--print-memory-usage`, nm --size-sort) before guessing.
  - **SRAM3 is in the patch image**: `ramlink_axoloti.ld` marks .sram3
    NOLOAD, but the patch makefile's objcopy sets it to load,contents, so
    a 53 KB buffer there became 53 KB of zeros uploaded with every load.
    Runtime buffers go in SDRAM (`sdram_malloc` in init); SRAM3 is for
    code and initialised data.
- pads (slot 9, 2026-12-05; Nuno: "implement first the PADSynth and string
  machine"): PADsynth tables built on the board by a thread
  (`lib/pads_build.h`, `lib/pads_build_board.h`, `objects/pads_build.axo`,
  NORMALPRIO-20), 7 octaves x 2^17 int16, double-buffered in SDRAM (4.33
  MB); voices crossfade when a table's generation changes (43 ms). Board
  (2026-12-05): a voice 2,919 cycles a block (four int16 reads from SDRAM
  a sample dominate; the first version 4,584), a crossfading voice 4,914
  (it reads two tables); idle 38.5 %; five voices held 64 %, all five
  struck again together 85 % (`bench_pads/restrike`); six 68.5 % / 95 %,
  eight about 110 %: so kPadVoices = 5. A rebuild starts at most
  kPadMaxFades = 2 crossfades at once (a voice waits <= kPadMaxWait = 256
  blocks on its old buffer, which the builder now leaves alone for
  kPadRewriteMs = 200 ms > 386 blocks; tested). A table build is 75 M
  cycles (inverse FFT 59.8 M), about 0.6 s while playing. Lessons:
  - Hot loops writing to the output buffers keep filter state in locals:
    writes to L and R made the compiler reload the voice's members each
    sample.
  - The real inverse FFT runs as a complex FFT of half the size, two
    radix-2 stages per pass over SDRAM; the sine table's size is passed
    apart from the transform's (a small transform given the big table's
    size was wrong while the full-size checks passed).
  - Round each table's fundamental to a bin, or narrow bands land up to 7
    cents off at 45 Hz.
  - `ST2MS` of an absolute `chVTGetSystemTimeX()` overflows after about 7
    minutes at 10 kHz ticks; convert tick differences only.
  - `-runTest` uploads whenever the board is connected: an "offline"
    compile is offline only while it is unplugged (check `lsusb` first).
- strings (slot 10, 2026-12-05; generic divide-down, not modelled on a
  machine): `lib/strings_voice.h`, `lib/strings_ctl.h`. Twelve uint32
  counters at the lowest octave; a note 12o+c reads `acc[c] << o`, so octave
  lock and no reset at a key press are exact integer facts (tested against
  independent counters). The BLEP's near-the-edge tests are integer
  compares on the phase (no VMRS stall), bit-identical to `q_saw`. The
  saw's two windows are one unsigned compare, `ph + w - 1 < 2w - 1`, with
  `__builtin_expect` (no taken branch in the common case), and the
  section filters run one at a time with their state in locals: 16 keys
  100.5 % -> 93.5 % on the board, the output bit-identical
  (`tests/strings_ref.h` keeps the old engine; test_engine_ref compares
  them sample for sample). Then kSSlots 16 -> 12: all 12 slots, every
  section, the deepest ensemble and the delay 83 %; idle 49.5 %, chord
  59.5 %, 8 keys 72 % (2026-12-05). A key costs about 1,470 cycles a block
  (2.6 %). Tried and dropped (no gain, +2 KB): all three footages of a
  key in one loop, and 2p - 1 from one integer conversion. Lesson: the
  cycles bench struck four keys twice (a repeated key retriggers its own
  slot), so its "16 keys" were 12 and its numbers 20 % low; a DWT timer
  around render inside the real patch found it. When a bench and the
  patch disagree, time the code inside the patch. Offline: SRAM1 24.2
  KB, CCM 5.6 KB, atexit 0. Button 5 (under the BASS fader) = bass
  split/all.
- duo (2026-12-05, Nuno: "Add one Arp Odyssey patch (as faithful as it
  can be)"; slot 11): `lib/duo_voice.h` (sources: owner's manual 1976
  [OM], service manual models 2800-2823 [SM], graded in its header),
  `lib/duo_ctl.h`, rules in `mk/duo.mk`. The keyboard as the original's:
  VCO1 = lowest key through the portamento memory (frozen with no key),
  VCO2 = memory + (highest - lowest) at once. Every step of saw, pulse, sync
  reset and the XOR ring is an event ordered in time within the sample,
  each with a 2-point PolyBLEP, so coincident sync and pulse edges get the
  right heights. The filters were raw's diode filter (TYPE I) and quartet's
  ladder (TYPE II) until later on 2026-12-05 (see Filters below). Four knob
  pages, the fourth on pot mode 4 (CC 81-88, as groove's BEAT); no FX, no
  velocity. Offline: SRAM1 26.6 KB, CCM 11.0 KB, atexit 0. Board
  (2026-12-05): idle 66 %, two keys 62.5 %, the costliest settings
  77-77.5 % (the estimate was 30-40 %); a controller tick 3,778 cycles
  (6.7 %) and DuoOsc::step's 68 float compares are where to look if it
  must get cheaper. After the new filters and the controller publishing
  only after a change (later on 2026-12-05): idle and two keys 57 %, the
  costliest 71-71.5 %. Click guards (same day): gains, VCA weights and the
  HPF corner ramped per sample, the HPF never switched out (5 Hz at FREQ
  0), the sustain level slewing, the filters crossfaded in 5 ms at a TYPE
  switch (the fading one keeps its own coefficient ramp). Lesson: offline without
  uploading = the patcher makefile run by hand on an adapted translation
  unit (-runTest uploads whenever the board is connected).
  - Filters, 2026-12-05 (Nuno: "improve the filters ... capture the
    character"): P. Till's 40235 (till.com/arptech/40235: schematic and
    notes; it re-creates the 4023 and 4035) settled TYPE I: the 4023 is
    a 2-pole OTA biquad (two CA3080 integrators, damping around OTA 2, a
    diode path adding damping near 10 V, no pass-band loss, a loud
    whistle). TYPE I = `OtaSvf`, TYPE II = `TransistorLadder` (input
    pair saturating: in tune at any level) in `lib/ladder_nl.h`. At the
    diode knee the circuit drives OTA 2 to z 1.27, so its whistle runs at
    0.658 fc: `kDuoCal1` divides g by it, as the 40235's trimmer does
    (1 % to 8 kHz; up to 6 % sharp near the threshold). CCM 11.0 -> 2.9
    KB (raw's diode table gone). Budget: the controller publishes only
    after a change (a dirty flag in every mutator; a frozen copy,
    `tests/duo_ctl_ref.h`, gave the same bus bytes over 66,490 ticks)
    and DuoOsc compares its phases as integer bits (exact for non-negative
    floats with no -0; frozen copy `tests/duo_osc_ref.h`, 2 M samples
    bit-identical). DSP not re-measured: `patches/bench_duo/cycles.axp`
    now logs each VCF alone and a publish.
- plate (2026-12-05, slot 14; Nuno: "be wild regarding sound sculpture"):
  `lib/plate_voice.h` (3 voices x 12 modes as decaying phasors; a rotation
  scaled by r, rescaled by a Newton step so |(c, s)| = r <= 1 - 1e-6, which
  a retune or morph cannot change in amplitude; geometry tables recomputed
  in double by the tests; continuous exciters scaled by the voice's 1 - r at
  RING, so loop gain and bounds do not depend on RING), `lib/plate_ctl.h`,
  rules in `mk/plate.mk`. Offline: SRAM1 30.9 KB, CCM 5.6 KB, atexit 0.
  Board (2026-12-05): 4 x 20 modes struck 87 %, bowed 106 %, worst 112.5 %
  (the estimate was 57 / 70 / 77 %: a mode costs about 21 cycles a sample,
  not 9-11); 3 x 16 still 88.5 % worst; 3 x 12: idle 41.5 %, struck 64 %,
  bowed 76 %, worst 81.5 % (the geometry tables keep 20 entries, kPlTab).
  Lessons: an optimize pragma around engine code
  blocks inlining of freak_dsp.h helpers (attribute mismatch): leave hot
  code at the patch's -O3; with -ffp-contract=off each multiply-add is two
  instructions, so count before choosing mode counts.
- howl (2026-12-05, slot 15): `lib/howl_net.h` (6 channels: delay line ->
  damping one-pole -> TPT band-pass at the note -> saturator; u_i = g_i f_i
  + sum M_ij f_j + noise + input; the band-pass's zero at DC means DC
  cannot circulate; output limiter then DC blocker, provably within +-1;
  tuning 0.03 cents in the tests), `lib/howl_ctl.h` (gestures set 3 notes,
  keys strike; faders 1-4 an envelope on the loop gain), rules in
  `mk/howl.mk`. Offline: SRAM1 28.9 KB, CCM 3.5 KB, atexit 0. Board
  (2026-12-05): droning 72.5 %, costliest 85 %; after the click guards 90.5 %;
  the controller then caches its slow values on their exact inputs (3730 ->
  1822 cycles a tick, the bus bytes equal to a frozen copy's over 120,000
  random ticks, tests/howl_ctl_ref.h; compare cached floats as bits: -0 and
  0 are equal floats, not equal bytes): droning 69.5 %, costliest 84.5 %. Lessons: channels fed shared
  or mirrored noise cancel exactly when they share a pitch (the network
  howled inside, -158 dB at the output): give each channel its own noise;
  a limiter after the DC blocker makes DC from asymmetric waveforms:
  limiter first; `absf` compiles to vcmp + vmrs in a hot loop (use
  __builtin_fabsf) and __builtin_lrintf became a libm call; budget: delay +
  reverb + base measured about 33 % on strings and dream, so eight
  channels became six and the reverb went.
- prism (2026-12-05, slot 16 for a few hours; out of the switcher since:
  Nuno played it and found it "almost all noise"; sources, tests, sheet
  and demo kept, built by `mk/prism.mk`, out of the binder): `lib/prism_fft.h`, `lib/prism_engine.h`,
  `lib/prism_ctl.h`, rules in `mk/prism.mk`. STFT N = 1024, H = 256, Hann
  before and after: the overlap-add is exact (sum of w^2 over 4 shifts =
  3/2), so the neutral engine returns its input (5.6e-5) after 1264
  samples. Phases vocoded and relocked to the analysis phase when nothing
  modifies them. TUNE reads a per-bin map (nearest partial of the latched
  comb), rebuilt in steps only when the chord or comb type changes. The
  hop's work is a list of modelled-cost steps spread over its 16 blocks
  (bound proved by construction). Bins above 383 (18 kHz) are not
  processed; WIDTH is a time-domain decorrelator. Offline: SRAM1 36.8 KB,
  CCM 38.1 KB, atexit 0; estimate 72-77 % DSP (unmeasured;
  bench_prism/cycles.axp logs per-step cycles against the model). Lesson:
  read the instruction counts of each step (compile each step alone,
  noinline) before trusting a cost model; bit-pattern compares and
  compare-free rounding removed 38 float-compare stalls from the synthesis
  loop.
- colony (2026-12-05, slot 16; Nuno: "rethink this one, you may even
  think the last patch as a new kind of groovebox"): `lib/colony_seq.h`
  (the 8 x 16 grid a cellular automaton on a torus, bit-sliced neighbour
  count, eight rules as B/S masks, two of them mine: SPARSE B3/S2, PULSE
  B25/S14; the guard TOGGLES (XOR) a glider into the quietest row when the
  grid is empty or has equalled the last or the one before for 4
  generations: OR could not change a full grid, which Day & Night keeps
  full forever, the first test run's failure; Euclidean anchors (j k mod
  16 < k); the clock: an accumulator of tenths of a BPM, step k at sample
  ceil(7,200,000 k / b10) exactly, no drift), `lib/colony_voice.h` (eight
  synthesized tracks, two instances per drum track, attack ramps, 2 ms
  fades on retrigger, 4 ms choke, track gains smoothed with tau 5 ms: a
  mute or a preset jumped a ringing kick's gain in one sample before),
  `lib/colony_ctl.h`, rules in `mk/colony.mk`. Board (2026-12-05): stopped
  37 %, preset 1 58.5 %, every track every step at 180 BPM 67.5 %; SRAM1
  32.3 KB, CCM 8.9 KB, atexit 0. Lessons:
  - The first engine kept each instance's state in members and tested the
    attack, fade and end with float compares per sample: 150-340 cycles a
    sample per track on the board (full 79.5 %). Locals in each loop,
    integer counters for the ramps, the end of a decay tested once per
    block, an integer phase for the bass: full 67.5 %. Both lessons were
    already here (aeolian, raw); count a track's cycles on the board before
    trusting an estimate.
  - A silent track must cost nothing: zeroing, mixing and limiting every
    track each block was 7,000 cycles (12.5 %) with nothing playing.
  - The click scan (second difference against the local median) flags
    noise onsets and bright saw edges as clicks; check a flag by looking
    at the waveform. The one real click it found was a gain jump at a
    preset change.
- dream (2026-12-05, slot 13; Nuno: "add a generative dreamy patch
  somehow"): `lib/dream_gen.h` (8 loops, 2 per layer, periods CYCLE x
  layer x (1 + SPREAD frac(k phi)) +-3 %; MUTATE random walk, DENSITY
  strike draw, a splitmix32 stream per kind of draw), `lib/dream_voice.h`
  (16 two-op PM voices, uint32 phases, 1024-point table, |I| <= 3 rad so
  the offset fits an int32), `lib/dream_ctl.h` (keys set the harmony as a
  12-bit pitch-class mask: one pitch class = a scale on it, more = a chord,
  latched per gesture; buttons 5-8 mute the layers). Guarantees proved in
  the header and tested on long runs: <= 16 notes/s (T >= 1.55 s), gaps <=
  G + T_max with a gap guard, same seed same output. Offline: SRAM1 23.8
  KB, CCM 9.2 KB, atexit 0. Board (2026-12-05): 16 voices sounding 91.5 %,
  so kDVoices = 12: every voice sounding 79 %, idle 48 %, densest 57 %; a
  voice 1,626 cycles a block; over 3 minutes each preset keeps at most 11
  busy. Its demo is rendered through the delay
  and reverb (the Elements reverb from the firmware tree, -DTEST). Lessons:
  a test that queues more than the controller's 64-entry MIDI ring before
  a tick drops messages (it looked like stuck notes); make the first
  arrival after a preset strike for sure, or a probabilistic generator can
  stay silent for its first cycle.
- grit (slot 15 since 2026-12-17; Nuno: "Think of Boss DR-202 as classic
  dirty one", then "go ahead with the DR-202 box first"): `lib/grit_seq.h`
  (two-bar patterns of 16ths: 16 drum rows, a 303-style bass line, a
  motion lane per BASS/DRUMS knob; colony's sample-exact clock; 16 patterns
  in SRAM3, 1-8 drum and bass and jungle, 9-16 broken beat; recording,
  HALF TIME, FILL, TRANSPOSE from the lowest octave), `lib/grit_voice.h`
  (a 16-pad sampler with fade slots, one kit low-pass for all pads
  (superposition), CRUSH/RATE, a flanger; a band-limited bass through
  quartet's Ladder4 and DRIVE; LOW BOOST, DIRT, GDelay2 (one stereo delay
  with freak::Delay's slew) and the Elements reverb), `lib/grit_ctl.h`,
  `lib/grit_kit_loader.h` (the kit `objects/kit_grit`, TR-8 CC0, to
  `/grit`), rules in `mk/grit.mk`, `tests/render_grit.cpp` (presets,
  tour; the demos include its own delay, reverb, flanger). Board
  (2026-12-17, trace peaks): idle 46.5 %, playing 52 %, four pads rolling
  in 32nds with every effect 80 %, a palm on all 16 pads every 8th 84 %;
  SRAM1 36.4 KB, CCM 14.5 KB, SRAM3 11.3 KB, atexit 0. Nuno uploaded it
  (2026-12-17 01:22, Upload to SD Card from a freshly started patcher;
  /slots.txt with grit in slot 15 went with it). Lessons:
  - First compile 101.5 % worst (estimate far lower). The cuts, each
    bit-identical to a frozen copy in `tests/grit_ref.h`: the bass's
    oscillator one plain loop per wave, compare-free twins of quartet's
    helpers (g_tanh, g_knee, g_saw: integer bit compares, exact on 4 M
    inputs), the bass silent once its level is below 1e-5 after the gate
    (a paused voice costs nothing), the drum loop split four ways (plain
    and interpolating, with or without a fade), the publish cached on its
    inputs (memcmp; tick mean 2,970 -> 2,205), the flanger's sweep linear
    within a block, one stereo delay instead of two.
  - Copying a voice's SDRAM span to a local buffer first was slower than
    reading SDRAM per sample (784 vs 651 cycles a voice-block); the first
    try was worse still (1,056): GCC's loop-idiom recognition turned the
    word-copy loop into a newlib memcpy call through a flash veneer.
  - The cycles bench's minimum misled (blocks where voices start mid-block
    render fewer samples); time the code inside the patch
    (`objects/dev/grit_engine_prof.axo`, marks in GRIT_MARK, a no-op
    unless GRIT_PROFILE is defined).
  - Click scenes passed by phase luck: RESONANCE and DRIVE moved per
    block (k into a zero-delay loop steps its output at once). k now moves
    per sample through GRamp2 (two poles: the slope starts at 0); every
    scene runs at four start phases and keeps the worst.
  - Polyphony (Nuno, 2026-12-17: "why are you testing 16 pads at once,
    reduce the voice number"): at most 4 pads roll (the hardest pressed),
    6 sound and 6 fade; a steal fades the quietest over 2 ms, a stolen hit
    that never sounded stops. Enforced once a block in GritDrums::limit():
    checked in every trigger (three scans each) a palm's 16 triggers cost
    26,146 cycles in one block, once a block 5,169. 8 + 8 voices: palm 95 %;
    16 + 16: 108-117 %. `patches/bench_grit/grit_palm_*` (grit_ctl test
    mode 4) is the palm.
  - `objects/dev/load_trace.axo` (any patch): the peak dspLoad200 per 50 ms
    through the first second; a single -runTest reading misses the spikes.
  - The click metric flags REESE at F1 (each saw drops once per 23 ms
    period: no other edge within 20 ms) and an accent's 6 kHz resonant
    ring: both checked on the waveform, both the sound.
  To do: Nuno plays it; presets, patterns and the voice limits by ear.
  Patterns edited on the board are not saved (v1).
- chop (slot 16 since 2026-12-28, in plate's place; Nuno: "envision a way
  of using the keyboard in order to sculpt the loop in realtime", then
  "kits and preset patterns following the spirit of the other patches"):
  `lib/chop_engine.h` (a 64-bit bar phase that is never bent; a gesture, a
  ChopRow per 16th, bends only the read position; two sample banks, the
  loader fills the spare one, swapped at a bar line), `lib/chop_ctl.h` (its
  head comment is the key map), `lib/chop_patterns.h` (16 patterns, SRAM3),
  `lib/chop_kit_loader.h`, `mk/chop.mk`, `tests/render_chop.cpp`. Its
  faders are not the common ground's; its keys are not notes. Samples:
  Nuno's own on the card (/chop, /chop/02-16), licences unknown, **never in
  the repo**, nor renders of them; the public demos use the starter kit
  (`make chop_starter`, from kit_grit, CC0). Board: 13-15 % playing, 31 %
  the costliest, SRAM1 37,176 B (82.5 %), CCM 5,904 B, SRAM3 8,505 B,
  atexit 0; all 16 kits load whole (0.65-1.07 s each).
  - Saves: 16 slots of 512 B; preset_store.h's PS_SLOTS / PS_SLOT_BYTES,
    set before its include (the other patches keep 8 of 256).
  - Uploading many WAVs over USB: files of 56 bytes mod 64 failed now and
    then ("Core did not acknowledge chunk", 4 of 330, all but one of that
    size; probably chunk + 8-byte header filling the last USB packet).
    Two samples more and they went through. Check every size after a copy.
  To do: Nuno judges kits and patterns by ear; reverb, tap tempo (SRAM1 is
  getting full).

- Launchkey and the board, learned 2026-11-13:
  - **Shift sends no MIDI** in standalone mode, and while it is held the keys
    send nothing either (the Launchkey keeps Shift + key for itself).
  - `-runTest` stops the patch when its second is over: a dev patch cannot
    keep logging afterwards. To log the controller, open
    `patches/dev/midi_monitor.axp` in the GUI, Live, and `aseqdump`.
  - **Fader buttons toggle** (Nuno observed it): one press lights green,
    the next turns the light off. Since 2026-12-01 the patches act on
    every message, so each press acts. Values not logged.
  - The GUI patcher **caches object definitions**: after editing an `.axo`,
    a running patcher still compiles the old object code (the `lib/` headers
    are read fresh). Reopen the patch or restart the patcher.

- patch switcher (2026-11-12, Nuno's request; gesture changed 2026-11-13,
  Nuno asked for another): `objects/patch_switch.axo` in every patch.
  **Order since 2026-12-16 (Nuno: analog emulations first, then the
  others grouped): 1-4 analog emulations quartet, raw, duo, strings;
  5-8 digital dexed, freak, pads, grains; 9-12 experimental, dreamy,
  drony westcoast, howl, dream, aeolian; 13-16 grooveboxes groove,
  colony, grit (since 2026-12-17, in soliton's place), chop (since
  2026-12-28, in plate's place)** (Nuno chose
  soliton and plate to leave; they stay in the repo as prism did:
  soliton's and plate's sheets and demos built apart, off the binder and
  the listening page). Before: 2026-12-03 1 quartet, 2 raw,
  3 dexed, 4 groove, 5 freak, 6 grains, 7 aeolian, 8 westcoast;
  2026-12-05 9 pads, 10 strings, 11 duo, 12 soliton, 13 dream, 14 plate,
  15 howl, 16 colony. (`kSwitchSlots`; `tests/test_switch.cpp` checks
  it against `patches/slots.txt`; the cheat-sheet binder (\patchlist,
  \patchrows, \bindsheet), each sheet's slot list, the overlays, the
  README's instruments, the listening page's DATA and the banner follow
  it.) A reorder needs only `/slots.txt` on the card (any patch's upload
  writes it, or copy it in card reader mode); the compiled table only
  matters without the file. The slot list on the card (Nuno, 2026-12-05): at each switch the
  object reads `/slots.txt` (one folder name per slot line, `-` or blank
  = free, `#` comments; `patches/slots.txt` is the source, a file-depends
  of `objects/patch_switch.axo`, so any patch's Upload to SD Card or Live
  writes it; the patcher skips it when size and date match) and falls
  back to the compiled table without it. So a new patch later = a line in
  `patches/slots.txt` + uploading that patch; the 16-slot change itself
  needed every patch uploaded again. Lessons from it:
    - The DSP thread's stack is in CCM (`.ccmramend`), which the SD DMA
      cannot reach: a file read from k-rate code goes in chunks under
      512 bytes, which FatFs (_FS_TINY) copies from its sector window.
    - SRAM1 is nearly full in groove (43.4 of 44 KB): the switch code
      (`do_switch`, the parser) is `-Os` and in `.sram3` (720 B there,
      +40 B of SRAM1); at -O3 in SRAM1 it was 1.3 KB. The patcher uploads
      a patch's SRAM3 part as `patch.bin_sram3` and `sdcard_loadPatch1`
      loads it (read in the sources); the first code we put in SRAM3, so
      not yet seen working on the board.
    - `LoadPatch` copies the name (`strcpy` into a 64-byte buffer), so a
      stack path is fine.
  The gesture:
  hold both buttons left of the pads and tap a pad, top n = slot n,
  bottom n = slot 8 + n (first tried with
  7 slots: freak, grains, groove, soliton, aeolian, raw, quartet; Nuno:
  works, holding one alone did not;
  the code arms on CC 107) loads `/<name>_v1/patch.bin`
  with the firmware's `LoadPatch` ("Upload to SD Card" writes exactly
  that path, per the patcher's source in Ksoloti.jar `main/java`).
  - **Never touch the SD card (or LogTextMessage) in a MIDI handler**: those
    threads have 256-byte stacks, FatFs LFN needs 512 bytes of stack. It
    hung the board; the k-rate code does it now.
  - Load by file name (marked "TODO: must test!!" in the firmware) works:
    `/start.bin` loaded from k-rate code, grains came up with its bank.
  - Laptop MIDI reaches a running patch: `amidi -p hw:1,0,0 -S "BF 33 7F ..."`
    during `-runTest` (port "Axoloti Core Axoloti MIDI").
  - The card in the board also holds Nuno's other Axoloti material; only
    add files, never rename or delete without asking.
  - Which physical button sends CC 107 is not logged: docs/launchkey49mk3_map.md
    says lower (so does the Programmer's Reference figure, p. 5), but
    holding the lower alone did not switch (conjecture: it is the upper). The gesture also relies on CC 107 sending a release
    (value 0) when the button comes up: assumed, not yet seen in a log. Without
    it, the 3 s cap still bounds the armed time. Checked on the board over
    USB MIDI: hold + pad 6 found that /raw_v1 is missing; release + pad 1
    did nothing.
  - Nuno uploaded all six patches to the card with this switcher (2026-11-13),
    then quartet as the startup; a patch uploaded before a slot was added
    does not know that slot: adding one means re-uploading the others.

## Open items

- Saved presets (2026-12-07; Nuno: "just to replace some of the present
  presets by tweaked ones, if I like one that I want to keep for a song";
  SD-card patches only; "you can skip dexed"): built in the 15 switcher
  patches other than dexed (not in prism, out of the switcher). Hold Device Lock
  (ch 16 CC 52) + a top pad: the panel becomes that preset; Device Select
  (CC 51) + the pad: its built-in back; groove: + NEXT PRESET on the
  current synth preset (no step). Power-on, the pads, NEXT PRESET and
  Undo recall saves. `lib/preset_store.h` (host-testable: format, records,
  gesture, seqlock snapshot, the file protocol), `lib/preset_board.h`
  (FatFs, the writer thread at NORMALPRIO-20, the log), each controller's
  save_fields / recall_fields (tags documented there, never reused: a
  changed meaning gets a new tag), each .axo's `presets` attribute
  (built-in only / `_t<name>` test file). The file `/presets/<patch>.bin`:
  8 slots x 256 B, tagged records [tag, len, bytes], checksum, save
  count; a save writes `.new`, reads it back, unlinks `.bin`, renames; the
  load takes the valid file with the higher count (a power cut at any
  step leaves one whole: tested at every operation). Loading never
  writes. Saves survive re-uploads (the patcher deletes on the card only a
  failed upload's own target and what the File Manager deletes:
  SCmdUploadFile, FileManagerFrame), so no patch may ever have a
  file-depend into /presets. Not saved: volume, INPUT, taps, held keys;
  saved beyond load(): colony's live grid, howl's three notes, dream's
  harmony, aeolian's latched chord, the generative seeds (plate's and
  howl's too, which no built-in sets). Controllers that take MIDI in the
  MIDI threads (raw, aeolian, soliton, grains, freak) queue the op in
  `ps_req` and run it at the top of tick(), before publishing, so the
  built-in is never published in between. Tests: per controller,
  coverage (preset i's records over slot j give preset i's bus, all 64
  pairs), 300 random panels through the gesture, Select, power-on, Undo,
  no store; each checked by a mutation that must fail.
  Board (2026-12-07): all 15 compile, fit, atexit 0, log "presets: <name>:
  no saved presets"; quartet and raw saved / loaded / restored through
  `objects/dev/midi_script.axo` (writes 86-97 ms). SRAM1 +150-300 B per
  patch, freak -2 KB (apply_preset was inlined into the MIDI handler
  several times; now cold), groove 97.75 %. DSP: A/B against HEAD's
  controller (pads, strings, grains) within the run spread; aeolian
  76 -> 80 %, and HEAD's controller + 28 B of padding alone gave 80 %:
  the controller grew 28 B, every later object's members moved, and GCC
  chose other base registers and loop padding in the string loops. Lesson:
  when a patch's DSP moves after a change outside its hot code, A/B with
  padding before blaming the code; the layout lottery is a few %. Each
  PS_COLD function still costs SRAM1: an 8 B veneer from SRAM1 plus its
  .ARM.exidx / .extab entries. Template instantiations ignore a section
  attribute (always_inline, called only from cold code); string literals
  go to .rodata (PS_STR arrays); newlib memcmp / strncat link into SRAM1.
  Earlier board test (`patches/dev/sd_write_test.axp`): the protocol 8 of
  8 cycles, about 80 ms a save, no DSP effect beyond the spread; the
  first f_mkdir("/presets") on a card took over 0.5 s. Under -runTest a
  patch runs about 1.6 s, so a test can log until about 1.4 s. A save
  holds the FatFs volume lock ~80 ms (the switcher's /slots.txt read
  would wait; only at a switch). The card has `/presets/_sdtest.bin`,
  `_tquartet.bin`, `_traw.bin` (ours, test files). To do: Nuno uploads the
  15 patches again and tries the gesture with the Launchkey's own
  buttons (their release value 0 is assumed, not logged; a 3 s cap
  bounds the armed time).

- quartet's preset banks (2026-12-11; Nuno: "Could we have banks of presets
  in the sd-card and load them as with the Dexed Patch?", then "build it",
  quartet only): `lib/preset_banks.h` (host-testable), its board side
  `lib/preset_banks_board.h` (a loader thread, as dexed's cartridges). Bank
  0 = the built-ins + /presets/quartet.bin, as before; banks 1..8 =
  /quartet/*.BIN in name order, each an image in the saved-preset format
  (8 slots of records), shipped as file-depends of quartet_ctl.axo and never
  written on the board; saves over bank B go to /presets/quartet_<B>.bin
  (outside every file-depend, so uploads keep them). Recall in a bank:
  built-in k, then the shipped slot, then the save; Select + pad gives the
  shipped slot back. The buttons right of the pads (CC 104/105) step banks
  on the same pad, round (as dexed's groups); Undo = bank 0 preset 1. The
  store serves the current bank (image, name, count, state swapped); a
  switch waits until the writer has written every change (want == written)
  and lands on the pad struck meanwhile. quartet's records gained tag 16,
  the name (16 bytes), for the log. The bank SET1: `tests/quartet_set1.h`
  -> `make quartet_banks` -> objects/quartet_banks/set1.bin (the test
  checks the file is the table's, byte for byte); `./tests/make_quartet_banks
  dump <file>` prints a bank or its saves. Pad 1 is Nuno's by ear; pads
  2-6 are starting points he tunes by ear (pad 2: POLY, saw, sub off, LPF
  86, RES 48, KYBD 10 %). The names say only the sound (see "Nuno's own
  music" above). Board (2026-12-11, -runTest, no /quartet on the card
  yet): compiles, SRAM1 22,680 B (50.34 %, +588 B), log "no bank folder";
  idle DSP A/B against HEAD 14.0/14.0 vs 14.0/14.5 %. Nuno uploaded it
  (22:07); at 22:51 the board logged "1 bank(s) from /quartet in 37 ms".
  To do: Nuno tries BANK + and a save in SET1.

- quartet's INPUT BYPASS (2026-12-11; Nuno: "a bypass button in order to
  have the input only controlled by the volume"; then his choices: bottom
  pad 1, the INPUT fader alone, dry stereo): the audio input skips the
  voices and goes straight out, left to left, at q_input(INPUT) (unity at
  half travel, +12 dB at the top since the drive entry below), added after
  the Ensemble, so VOLUME (the voices' VCA) does not touch it; the voices
  get no input meanwhile. Not in a preset, off at power-on. The gain follows
  its target at kQSusSlew a sample (3 ms), so switching or moving INPUT does
  not click (QBypass in quartet_voice.h, test_bypass). Board (-runTest):
  compiles, SRAM1 22,744 B (50.48 %), CCM 6,000 B (+136 B: the two input
  copies), idle DSP 14.5 %. Nuno uploaded it (22:07); not heard yet.

- quartet's drive and FEEDBACK (2026-12-11; Nuno: "slider at half would be
  current full volume, from half to top it could work as gain for input,
  and for synth a gain with overdrive", after the JP-4's "VCA Out Level
  with an Overload Indicator"; no indicator: "skip the led blinking"; and
  "a feedback loop ... sending the output to the input (old trick on the
  block, activated with another pad)"). VOLUME and INPUT: q_halfgain, the
  old square law over the lower half (64 = the old 127), then even in dB
  to +18 dB (VOLUME, kQDriveMax) / +12 dB (INPUT, kQInGainMax);
  kQVolumeInit 100 -> 50 (same level, -0.14 dB). The output stage
  (q_out_stage, after the Ensemble and the bypass, per channel): q_knee,
  linear to 0.7, soft (q_tanh) to 1.0, so nothing clips hard; every
  built-in's C minor 7 at VOLUME half peaks below the knee (worst -3.6 dB,
  resonance keys; knee -3.1). The board's filter is Ladder4 (linear
  stages; the saturating OtaCascade is off for DSP), so the overdrive is
  this stage, not the filter. FEEDBACK (bottom pad 2 = note 37, amount MOD
  knob 3 = QM_FB, loop gain -1..1 (two-way, below), tag 17 in saves, QP_FEEDBACK for
  built-ins, all off): per voice, the output after the VCA's envelope
  (not the level), DC-blocked at 5 Hz, back into the filter input one
  sample later, through a mixer knee (1.0 -> 2.0) that bounds the loop;
  the loop gain ramps over a block (without the ramp, toggling clicked:
  ratio 17.6). Two-way knob (Nuno, after the polarity was put to him:
  "make the feedback a two-way knob"): q_fb, 64 = off, the ends -1 / +1;
  built-ins and SET1 have knob 3 at 64; a save without tag 17 (older) gets
  it centred (it was free, 0, which would now be the full - loop).
  Measured (test_feedback, one voice, A2 saw, cutoff 80, rms from off):
  RESONANCE 0: +1 +12.7 dB, -1 -5.2 dB; RESONANCE 0.8: +1 -10.7 dB (it
  tames the ring: the 4-pole's 180 degrees at the cutoff turn the loop
  negative there), -1 +6.6 dB (it feeds the ring). Feedback off:
  bit-identical renders to the voice before it (four scenes); make demos
  byte-identical after the knob change. Board (-runTest 22:51): compiles, SRAM1 24,196 B (53.70 %,
  +1,452 B), CCM 6,056 B, idle DSP 15.5 % (14.5 before; one reading
  each). DSP with feedback on four held voices not measured (estimate a
  few %).

- quartet's UNISON modes as solos (2026-12-14; Nuno: UNISON 1 "should
  still all voices when a new key is pressed up or down ... like a solo
  mode", UNISON 2 "two voices to the key pressed + two voices one fifth
  up, along with the detune"): both last-note priority (`latest_held()`,
  the largest kstamp): a new key, up or down, takes all four with a new
  attack; releasing it returns legato to the latest key still held. UNISON
  2: A, B on the key, C, D +7 semitones (equal-tempered; above 127 a
  fourth below, same pitch class), each pair +-1/2 DETUNE. Departures
  from the JP-4 (low-note UNISON-1, voice-sharing UNISON-2), flagged.
  Saves keep the mode index (an old UNISON 2 save now plays fifths; no
  built-in or SET1 preset uses it). Tests rewritten (trill, release
  order, the top-of-range fourth, mode changes with a key held; three
  mutations fail). Demos: quartet_tour's UNISON 2 scene is now a line in
  fifths (chapter renamed); quartet.mp3 changed in preset 4's slot only
  (16.8-21.9 s: its chords into UNISON 1 sound the last key sent, E flat
  and C, no longer the lowest); the other 35 demos byte-identical.
  The overlay also gained labels missed on 2026-12-11 (BYPASS, FEEDBACK
  pad and knob, BANK -/+). Board (-runTest 2026-12-15): SRAM1 24,056 B
  (-140), CCM 6,052 B, atexit 0, idle 15.5 %. Nuno uploaded quartet
  (2026-12-15 00:10, Upload to SD Card and as Startup, from a freshly
  started patcher; the same SRAM1, CCM and SRAM3 bytes). To do: Nuno
  plays both modes.

- quartet's sustain pedal (2026-12-16; Nuno: "the sustain pedal should
  work as such"; CC 64 was unmapped there): duo's and dream's pattern, a
  `pedaled[]` set beside HOLD's `latched[]`: the keys down when it goes
  down and every key played until it comes up; only a change across 64
  acts (a continuous pedal's repeated values would re-take only the keys
  down); HOLD and the pedal each keep their own; `held` stays the count
  of is_held keys (recount_held at HOLD off and pedal up), so a key under
  a kept one is no fresh key (no LFO-delay restart). test_pedal; seven
  mutations fail. Without CC 64 every changed expression reduces to the
  old one: both quartet demo renders byte-identical to HEAD's. Board
  (-runTest 2026-12-16): SRAM1 24,200 B (+144), CCM 6,180 B (+128),
  atexit 0, idle 15.5 %. To do: Nuno uploads quartet (and as Startup)
  and tries the pedal.
  The other patches (same day; Nuno: "check the other patches about the
  sustain pedal, and update as well"): raw (a `pedal` flag beside
  `hold`: the gate closes only with both off and no key down) and
  westcoast (quartet's pattern) added, each with a test that fails on
  five or six mutations; raw's and westcoast's demos byte-identical to
  HEAD's. Already right: dexed and pads (voice-level: release_free on
  pedal up, repeated values harmless), dream, strings, plate, howl
  (polls any_held), groove (deferred note-offs), grains, duo. freak and
  soliton get it from the polyphonic subpatch's generated allocator
  (Patch.java in Ksoloti.jar: note-offs withheld while CC 64 > 0, the
  unpressed voices released at 0; read in the source, not tried on the
  board). No pedal: aeolian (releases do nothing, the harp keeps its
  tuning) and colony (to be rethought). raw and westcoast compiled for
  the board not yet (the patcher held the USB connection).

- quartet's concert panel (2026-12-18; Nuno, preparing a concert, board
  unplugged): (1) the ADSR (and DETUNE) on SOUND knobs 1-5, the played
  controls on the faders: 1 LFO RATE, 2 VCF<LFO, 3 CUTOFF, 4 RESONANCE,
  5 HPF, 6 VCO<LFO, 7 PORTA time, 8 INPUT, 9 VOLUME; buttons 7 PORTA
  (under its fader), 8 ENV POLARITY. The values keep their storage groups
  (knob[2][8], fader[9]); kQPanelKnob / kQPanelFader say which control
  moves which value, pickup is per value id (QV_*), so presets, SET1 and
  saves keep their meaning. Nuno: this layout is to become every patch's
  common ground (done the same day: "the common ground" in Open items). (2) Ranges ("small changes ... produce a very big
  difference in sound ... make tests on the ranges"): CUTOFF 20 Hz - 10
  kHz at C4 (was 20 kHz); RESONANCE even in dB of the peak at the cutoff,
  E = (1+k)/(4-k) exact for four poles, -12 to +24 dB over 0-119 (k up
  to 3.70, 0.30 dB a step); the old law self-oscillated from 96 (k =
  5.33 v/127 >= 4 iff v >= 95.25), with steps up to 14 dB of emphasis
  just below. Later that day (Nuno chose it after the JP-4 notes):
  120-127 the self-oscillation zone, k = 4 + (kQResMax - 4)(v - 119)/8,
  4.17 to 5.33 (the original's RES from its onset 7-8 to 10); host, C3,
  sources off: 119 -109 dB rms, 120 -27.2, 127 -21.4 (level rising with
  k, the same at any cutoff); from the -80 dB floor alone, at a 130 Hz
  cutoff, -6 dB of the final level after 1.08 s (120) / 0.18 s (127),
  0.1 s or less at 1.2 kHz; VCF<LFO +-1.5 octaves (was 4). Measured
  (test_ranges, one saw voice): old cutoff steps up to 1.85 dB and 0.71
  st of centroid, new 1.66 dB / 0.64 st (7-bit MIDI bounds what a range
  can do: only 10 % finer); resonance steps 0.87 dB / 0.89 st -> 0.18 /
  0.25 (below self-oscillation, 0-95 old, 0-119 new). Old values convert
  through kQOldLpf/Res/VcfLfo (nearest in octaves / dB / depth; an old
  RES with k >= 4 the zone value nearest in k; recomputed in double by
  the test); saves carry tag 18 (laws 2), older saves convert on load.
  Laws 2 was redefined the same day (the zone, the widths): no laws-2
  save existed (never uploaded). Built-ins converted; preset 7 (resonance
  keys) is again sources off, self-oscillating (RES 123, k 4.67; 4.62 in
  HEAD): within 0.53 dB per third octave of HEAD's render.
  (2b) Also from the JP-4 notes (Nuno: "build the portamento and the
  self-oscillation zone, set the pulse widths to the original"):
  PORTAMENTO at a constant rate, kQPortaMax q_sq(v) s an octave (1 s at
  the top, the spec's "1 sec/8va", assumed to be the top), per block,
  never past the note, landing exactly (test_porta: n octaves in n T to a
  block, up and down); the fader values kept (the mean pitch lag equals
  the old one-pole's at 10.4 semitones). Pulse widths 50 (SQUARE), 40,
  20, 10 %: NUM_QWS 9 -> 8; a laws-1 save's wave step converts through
  kQOldWave (30 % -> 40 %, the nearer in log width; old OFF 8 -> 7). Twelve
  mutations each fail the tests. (3) VOLUME and INPUT: 0-119 square law, unity
  exactly at 119 (kQUnity), 120-127 gain (+18 / +12 dB, 2.26 / 1.51 dB a
  step); kQVolumeInit 93 = the old level within 0.01 dB. (4) BYPASS on at
  power-on with INPUT at 119, and moved after the output stage: with the
  voices silent every 24-bit input word comes out unchanged through the
  patch's own conversions (test_bypass, all 2^24; codec words assumed
  left-justified 24-bit); QBypass now lands exactly on its target (it
  stalled 4e-6 below 1). (5) Power-on bank SET1 (kQStartBank 1) once the
  banks are loaded (start_wait; a pad, bank button or NEXT PRESET before
  that cancels it; RESET = SET1 pad 1); its LPF/RES converted (102/31 ->
  113/35, 86/48 -> 96/52), set1.bin regenerated. Nine mutations each fail
  the tests. Demos: only quartet.mp3 (presets 1-5 within 0.6 dB per third
  octave of the morning's, which were within 0.35 dB of HEAD's; preset 7
  HEAD's sound again) and quartet_tour.mp3 changed (scene 2's RES top, old
  99, is 120: it sings as in HEAD; scene 5's portamento); the renderer now
  runs the output stage (identity below the knee). Sheet v5 (back to 4
  A4 pages: page 1 had spilled onto an unnumbered page since 2026-12-11),
  overlays, README, listening page, set-up doc. Offline board build (after
  2b): SRAM1 24,748 B (54.9 %), CCM 6,184 B, SRAM3 7,593 B, atexit 0;
  DSP not measured. Uploaded 2026-12-18 18:14 (tools/sd_upload.sh, with
  the common ground: also as /start.bin, /quartet/set1.bin updated; sizes
  checked on the card). To do: Nuno plays the ranges.
- The common ground (2026-12-18; Nuno: "Update the common ground interface
  for the other patches. The sliders are preferable to edit in realtime
  than pots"): quartet's panel carried to freak, grains, dexed, pads, raw,
  strings, duo, dream, howl and plate (five forks, two patches each; the
  rule above, per patch in docs/launchkey_custom_modes.md). Every one keeps
  its storage (preset tables, save tags, the bus) and adds a panel map
  (k<P>PanelKnob / k<P>PanelFader to value ids; names carry a patch prefix,
  as every controller includes launchkey_ctl.h) with pickup per value, as
  quartet. Per patch: freak faders LFO RATE, LFO AMT, CUTOFF, RESO, TIMBRE,
  COLOR, SPICE, ENV AMT, knobs amp + mod ADSR (DICE re-anchors the faders);
  grains the same with POSITION, SIZE on 5-6; dexed faders LFO RATE, LFO
  DEPTH, CUTOFF, RESO, BRIGHT, FEEDBACK, DETUNE, VELOCITY, knobs carriers'
  + modulators' ADSR; pads faders LFO RATE, LFO>CUT, CUTOFF, RESO, VIBRATO,
  WIDTH, ENV>CUT, LOW CUT, knobs amp + filter ADSR; raw faders MG RATE,
  LPF<MG, LPF CUT, LPF PEAK, VCO2 PITCH, HPF CUT, HPF PEAK, INPUT (was 6),
  knobs EG2 ADSR, HOLD, EG1 ATK, REL, VCO2 LVL; strings and dream faders
  1-4 (LFO RATE, VIBRATO / DRIFT RATE, DRIFT; CUTOFF, RES), 5-8 kept (the
  sections / the layers), knobs the ADSR then ENS DEPTH, ENS SPEED, SPLIT,
  ENV>CUT / TIMBRE, COLOR, DETUNE, WIDTH; duo faders 1-4 LFO FREQ, VCF
  S/H<>LFO, VCF FREQ, RES, 5-8 kept, knobs ADSR, VCF AR<>ADSR, MIX<>KYBD,
  VCA AR<>ADSR, VCA GAIN; howl faders MOTION RATE, MOTION, CUTOFF, RESO,
  FEEDBACK, BREATHE, DRIVE, INPUT, knobs gain ADSR, MATRIX, SPREAD, SPIRAL,
  WIDTH, buttons 7 saturator / 8 input thru (swapped with their faders);
  plate faders BREATH RATE, BREATH, BRIGHT, RING, MALLET, FEED, BOW, INPUT,
  knobs ADSR, MORPH, MATERIAL, POSITION, CRACK, buttons 6 feed / 8 input.
  The frozen reference copies (duo_ctl_ref.h, howl_ctl_ref.h) got the same
  panel: their bus comparisons still hold (66,490 and 120,000 ticks).
  Tests: a test_panel per patch (each value one control, every CC against
  a table written in the test, pickup per value after a preset, page change
  and DICE); 61 mutations (14, 10, 12, 13, 12 by fork), each fails. Demos: 32 of 37 byte-identical; the
  tours of grains (20.5-36.5 s), duo (35-41 s), dream (from 47 s), howl
  (from 51.6 s) and plate (from 41.6 s) changed, durations kept. Lesson:
  a remapped panel keeps a scripted tour identical only if no physical
  control served two moved values: scaled pickup starts each ramp where
  the hand last left that control (each cause proved with a probe or a
  trace; dream's COLOR target 82 -> 83 so it lands). Sheets: A4 page counts
  kept, iPad binder 99 -> 100 (pads' iPad sheet 6 pages); overlays and
  strips rebuilt (32 + 9 pages). Offline board builds (all ten, atexit 0;
  the build folder keeps only the last -runTest's files: check each .lst
  right after its compile): SRAM1 freak 40,616, grains 28,956, dexed
  41,925 (93.05 %), pads 31,020, raw 24,264, strings 24,500, duo 30,020,
  dream 24,300, howl 31,248, plate 32,608 B. DSP not measured (controller
  only; no hot code changed). Then (Nuno: "move LFO WAVE to button 1")
  fader buttons 1 and 3 swapped wherever button 3 was the LFO's wave, so
  the wave sits under LFO RATE: quartet (VCO WAVE to 3), freak, grains
  and pads (FILTER MODE to 3), dexed (ENGINE to 3), raw (MG S&H to 1,
  VCO1 SCALE to 3), strings (3 free), dream (DRIFT shape to 1, KEYS to 3),
  howl (MOTION wave to 1, FLIP to 3), plate (BREATH wave to 1, KEYS to
  3); duo has no LFO-wave button. freak's and grains' list is FB_* in
  launchkey_ctl.h (soliton keeps B_*, the old order). Each swap a test
  (CC 11 the wave and nothing else, CC 13 the other job) that fails
  with the buttons swapped back; every demo byte-identical. README's grit row and an en dash in its table had double-
  encoded characters since 462ef5c: repaired.
  Uploaded 2026-12-18 18:13-18:14 with tools/sd_upload.sh: the ten and
  duo (its faders moved in the first commit), quartet also as /start.bin;
  every patch.bin and patch.bin_sram3 on the card has the build's size.
  To do: Nuno plays them.
- quartet's DRIFT (2026-12-28/29; Nuno: "sometimes it feels out of tune",
  then "noticable with: portamento off, vco<lfo at 0, unison mode,
  ensemble off, detune 0. It comes in cicles", then "add the drift knob,
  set all presets without drift"). Every voice had drifted +-3 cents,
  always (my addition of 2026-11-13, no source behind it): a new random
  target every 1.5 s, reached in about 0.5 s, voices struck together
  re-targeting in the same block. Host, Nuno's setting through the
  controller: four unison voices 0.5-5.6 cents apart, the level swinging
  2.9 dB (C3) / 6.6 dB (C4) in 50 ms windows; without drift 0.6 / 0.3 dB.
  A slower, smaller drift (+-1 cent, 15 s) swung 5-7 dB: near-equal voices
  beat slower but as deep, so only no drift removes the cycles. Now DRIFT
  on MOD knob 4 (QM_DRIFT, free before; q_drift linear, 0 to +-3 cents):
  each voice's wander x in [-1, 1] runs whatever the knob and the pitch
  moves by P.drift x (DRIFT 0: on the note, bit for bit); new targets
  10-20 s apart, drawn per voice, the first hold random from power-on; a
  3 s one-pole (at most 2 cents a second at the top). 0 in every built-in
  and in SET1; laws 3 (record 18): an older save's MOD knob 4 recalls as 0;
  set1.bin regenerated (the laws byte of each slot and the checksum, no
  other byte). Found on the way: FEEDBACK's loop gain moved within one
  block (0.33 ms); swept over 64 switch moments, +1 reached click ratio
  4.4 (limit 4) with the drift or without, and without it -1 at exactly
  1 s scored 7.7 (A2 exactly 110 Hz: the switch on the triangle's corner).
  Now kQFbSlew (5 ms), and the test sweeps 64 moments: 0.0 at every one.
  Lesson: a click scene at one moment passes or fails by phase, and exact
  tuning moves every phase. The oscillator's increment ramps to a new
  value in quarter steps and can stop short by < 2 ulps (4e-4 cents);
  voices that move alike stay identical to the bit. Tests: test_drift,
  test_pitch to 2e-4 (was 2.5e-3, for the drift), the sweep; ten
  mutations, each modelling a bug, fail (twelve runs: two modelled none). Demos: quartet.mp3 and
  quartet_tour.mp3 changed (no drift), durations kept, the others
  byte-identical. Board (-runTest 2026-12-29): SRAM1 25,052 B (+304),
  SRAM3 7,605 B, atexit 0, idle 13.5-14 % (HEAD the same); chord_all
  (every source, full RES, Ensemble) 81.5-83 % against HEAD's 80 %.
  Not data layout (HEAD + 4 B in QuartetParams: 79.5-80 %), not the
  sound (HEAD with kQDriftCents 0: 80 %), not FEEDBACK's ramp (without
  it 82-82.5 %), not the draws inlined in render (moved to a noinline
  method: 82-82.5 %, reverted): unexplained, probably the voice loop's
  code generation (render has 41 more instructions, 3 more stack
  accesses). Uploaded 2026-12-29 00:14 (again 00:16) with tools/sd_upload.sh, also as
  /start.bin, /quartet/set1.bin with it; sizes checked on the card. To do:
  Nuno plays it (the cycles gone in UNISON at DETUNE 0; DRIFT by ear).
- groove's BPM LOCK (2026-12-16; Nuno: "have something like a bpm lock,
  so one can switch pattern preserving the bpm"; styles stay on their
  pads, his choice): Loop (ch 16 CC 118, unused until then) toggles it,
  off at power-on, logged. On, STYLE + a pad writes the style (swing and
  drunk from it) and puts the tempo back: set_bpm writes only bpm and
  inc, both functions of its argument, so the clock is exactly as before
  (tested: bpm, inc and the TEMPO knob unchanged; off again, a style sets
  its own tempo; two mutations fail). No renderer sends CC 118 (the
  "118" in render_groove is a beat time), so the demos cannot change.
  The sheet's iPad build overflowed with BPM LOCK in the Transport row
  and the quick start too: it is on the panel, in the looper section and
  in the MIDI reference. Not compiled for the board yet; the running
  patcher caches the old groove_ctl.axo (restart it before uploading).

- groove's scenes (2026-12-17; Nuno: "I can't make them work"): the code
  is STYLE (CC 104) held + a bottom PERFORM pad (pad mode 2, ch 12) =
  store the loop (drums and recorded notes, its style and kit; not knobs,
  mutes, tempo, progression), a tap = recall at the next bar line (at once
  when stopped), empty scenes do nothing, nothing is saved to the card.
  The sheet now says all that, with a "try" recipe and the set-up (pad
  Custom Mode 2, Momentary: Toggle acts on every other tap). Unverified:
  that CC 104 reaches the patch while the pads are in a custom mode (a
  log with aseqdump would settle it). Nuno to try again.

- Two new grooveboxes and colony rethought (2026-12-16, Nuno): "Think of
  two machines for drum and bass and broken beat. Think of Boss DR-202
  as classic dirty one, and an elektron box as modern reference" (his
  brief: genre framing allowed in their briefs as for groove; names
  only in the README and the listening page, as inspirations). colony:
  "hard to steer" and "wrong concept": a new concept. They take slots
  15 and 16 (soliton, plate leave the switcher then) and colony keeps
  14. grit (the DR-202 one) built 2026-12-17, below; the Elektron one
  and colony's new concept (my proposal: a breakbeat cutter): designs
  to put to Nuno first.

- groove's PROGRESSION page (2026-12-07, pushed 1bcbd2c): Nuno re-uploads
  groove from a freshly started patcher (axo cache) and tries it on the
  Launchkey: the split at MIDI 48, WANDER, the voicings by ear. My
  choices to confirm: two WANDER zones (major, minor), the split at 48,
  the progression keeping at least 2 tones under a melody, CHANGES and
  the other 4-zone mappings, sus -> altered as its substitute, fourths
  ignoring COLOUR, the loop's notes always as recorded.

- groove's broken deep, progressions 9-11 and WANDER soft (2026-12-13,
  Nuno's request; pushed): style pad 16 "broken deep" replaces
  "broken swing" (Nuno's choice; 112 BPM, swing 45, drunk 30; the tempo
  is a guess Nuno accepted); PROGRESSION 9 IV-I-IV-Vsus, 10
  IV-iii-III-vi, 11 I-IV-iii-iv and WANDER soft (major, a sus V 3 times
  in 4, borrowed chords at VARIATION): the knob has 15 zones (11
  before). Tests: hand-spelled chords, 11's parallel iii -> iv (close and
  drop 2, every colour and register), soft's Vsus share, the style's
  strokes; each failed on a mutation. Demos: only groove_tour and
  groove_jazz changed (the rest byte-identical). Offline (board
  unplugged): SRAM1 44,120 B (97.92 %, +78 B), tables in .sram3.prog
  (384 B), atexit 0; DSP not measured (no hot code changed). Nuno
  re-uploads groove from a freshly started patcher (axo cache) and judges
  them by ear.

- groove's own sounds and bank 2 (2026-12-13, Nuno's requests; pushed
  committed): `/mykit/NN_name.wav` on the card overrides first-kit pad NN
  (Nuno's own samples: their licences are unknown, so they never enter the
  repo, whose kit stays CC0); no style plays pad 11 (the snap layer of bruk
  rim moved to the clap; tested over 50 variations of every style), room
  for one. Pad 7 was the 808 rim for a day (Fischer rs8, as pad 12; Nuno chose
  it, then found the two rims the same: the 909 rim again, 2026-12-14). A second bank of 16 styles (jungle 1-8 at 160-168 BPM, drum and
  bass 9-16 at 170-175; both buttons right of the pads held + a pad, either
  pressed first) plays a second kit, `/kit2/NN_name.wav`, pad by pad, else
  the first kit's pad (`kit_slot`); a scene keeps its style's kit
  (`Groove::kit_bank`, into each block's BlockOut after the MIDI). Uploads
  write neither folder. The style table moved to SRAM3 (`.sram3.styles`,
  char arrays: a pointer to a literal leaves the literal in SRAM1): offline
  board build SRAM1 44,120 -> 40,384 B (89.63 %), SRAM3 image 8,285 ->
  15,980 B (the table 7,232 B), CCM 44,512 -> 45,148 B (88.17 %), atexit
  0; the loader's body in SRAM3 too. Bank 1 bit-identical: all 35 demos and
  peaks.js unchanged by the move. DSP not measured (per strike one load and
  a branch more). The kit files themselves stay off the repo: a private
  script outside it builds Nuno's second kit (levels as make_kit.sh's, -3.5
  dB more to sit level with bank 1: rms 0.086 -> 0.057). Offline build
  method: the patcher's makefile on its own generated .cpp, axoloti_home,
  axoloti_firmware and axoloti_libraries set, FWOPTIONDEF=FW_NORMAL (empty
  gives a bare -D that eats the next -I); it rebuilt the uploaded
  patch.bin byte for byte. Nuno uploaded groove (2026-12-13 23:37; the
  patcher reported the same CCM, SRAM1 and SRAM3 bytes as the offline
  build; again 23:45). /mykit (1 file) and /kit2 (14) copied to the card
  in card reader mode (2026-12-13 23:43, compared byte for byte). To do: Nuno
  plays it (the board should log "kit 16 of 16 pads ..., 1 from /mykit,
  kit 2 14 from /kit2") and
  judges the jungle styles and the kit by ear.

- groove's 16 banks (2026-12-14; Nuno: "consider at least 16 banks", "two
  buttons + pad chooses the bank, style + pad chooses the style"; banks 3
  and 4 for kits of his own: "a mix" of soul and funk, hip-hop and broken
  beat; hip-hop and trip-hop): both buttons right
  of the pads + pad n = bank n (GrooveCtl::bank, GEV_BANK; nothing written,
  the style and kit stay until STYLE + a pad), banks with no styles refused
  (kStyleBanks 4 of kNumBanks 16); STYLE + pad = style bank*16 + pad. Bank
  b plays `/kit<b>` (b = 2..16, `Kit::bank`, `kit_pick`, loaded while SDRAM
  lasts; the log lists bank:pads). kMaxParts 6 -> 8; role R_SOUND for pad
  11 (only as written: no candidates, not a backbeat; bank 1 never writes
  it, so /mykit keeps it); a cross-stick backbeat goes on pad 12 (R_BACK),
  not pad 7 (R_PERC ranks 168 and leaves at low DENSITY). Bank 2 gained
  parts only (all 79 old parts and headers kept, checked): the other kick
  pad under the kicks, pad 10 at ghost level under the jungle backbeats, a
  shaker, pad 11 once a phrase in five styles. Banks 3 (82-122 BPM) and 4
  (70-98) written from the genres' conventions. Offline board build (board
  unplugged, -runTest, before the delay fix below): SRAM1 41,004 B (91.01
  %), SRAM3 27,588 B (styles 64 x 8 parts), CCM 47,464 B (92.70 %: the 15
  bank-kit tables), atexit 0; DSP below. Demos: groove_soul and
  groove_hiphop (CC0 kit; pad 11 is the snap there), groove_tour (pad 7) and
  groove_jungle changed, the other 34 byte-identical. Cheat sheet 5 pages
  (banks 3-4 a page of their own). Kits 2-4 are Nuno's own samples, built
  by a private script outside the repo (as /mykit); each kit +3..+6 dB so
  its bank plays as loud as kit 1 plays the same styles (rms over the
  bank's tour, within 0.5 dB; peak normalisation alone left them 3-6 dB
  under).
  Found on the way, by render_groove under ASan at 70 BPM: freak::Delay
  read buf[n] when w - t was in (-2^-8, 0) (rp + n rounds to n); the
  quartet and strings ensembles read buf[512] (the member w) the same way;
  each now reads buf[0] (f = 0), with a test that fails on the old code.
  Board, 2026-12-14 (probe-free benches in patches/bench_groove, 4-8
  readings each, final code): idle 50 %; bank 1 beat + chord 79.5-80.5 %,
  BEAT worst 84.5-86 %, progression + BEAT worst 87-87.5 %; bank 2's
  jungle roll + chord 81.5-82.5 %, BEAT worst 87.5-92 % (its 8 parts).
  SRAM1 41,844 B (92.87 %), CCM 47,592 B, SRAM2 4,160 B, SRAM3 27,588 B,
  atexit 0. **Lesson: a bimodal -runTest reading is a short spike, not a
  state.** About half the 1 s readings were 123-132 % (HEAD too); a trace
  of the DSP load (dev/groove_load_trace: the peak per 25/50 ms through
  the first second, bench_groove/trace_bank2_worst) showed 85-95 % all
  through the kit load but one spike of 126-127 % at the same moment in 5
  of 5 runs, while /kit2 loaded; whether the single reading caught it was
  luck. It came from the loader's read stage in SDRAM (the SD DMA writing
  SDRAM while the drum voices read it): held back, loaded before the
  reading, or read through FatFs's window, no spike. The stage is now in
  the patch's SRAM2 (8 KB, NOLOAD, DMA-reachable; kit_stage() in
  groove_kit_loader.h): 8 of 8 traces peak at 94 % or less, and the load
  is faster (751-811 ms for 1.26 MB, was 902-953). grains' loader still
  stages in SDRAM (load at start, before playing: not measured).
  The trace's tick clock and the loader's ST2MS disagree (kit done at
  ~700 ms in ticks, 790-810 ms by the loader): unexplained, not needed.
  Drum render (dev/groove_cycles, bench_groove/cycles.axp, cycles a
  block): 16 tuned voices 18,336 -> 14,858 after the per-block exits (end
  tests once a block when no voice can end in it, steady gains without
  the ramp; bit-identical to tests/groove_drums_ref.h, the frozen old
  loop, over 200k random blocks and a 3000-decay sweep; three mutations
  fail), 16 + 16 fading 26,342 -> 24,111, 16 plain 9,250. -runTest after
  a killed run can fail with "Existing Patcher instance found ...
  Connection refused" for about a minute: wait, then run again.
  The overlays label the bank gesture on ERASE ("+ STYLE: bank").
  Done 2026-12-14: Nuno uploaded groove (18:10, from a freshly started
  patcher; the card's patch.bin and patch.bin_sram3 equal the build byte
  for byte, /kit/07_rim.wav the 909 rim again); in card reader mode I
  copied /kit2 (15 files, the old 14 overwritten), /kit3 and /kit4 (16
  each), all 47 compared byte for byte. To do: Nuno plays banks 2-4 and
  judges the kits and styles by ear (the board should log "bank kits
  (bank:pads) 2:15 3:16 4:16"); the delay and ensemble fixes reach a
  patch only when it is uploaded again (every patch with fx_delay,
  fx_delay_st or groove_mix; strings; quartet has them since its
  upload of 2026-12-15).

- After the tours' fixes (2026-12-05, evening): Nuno uploaded all 16 from
  a freshly started patcher (23:38-23:45, quartet also as Startup; groove
  last, SRAM1 98.35 % as the offline build said). plate's
  patch.bin failed twice ("Core did not acknowledge chunk receipt", chunk
  1; the board answered the directory command just before) and went up at
  the third try: after a failed patch.bin the patcher deletes the file, so
  the slot is missing until an upload succeeds. freak's flash copy is the
  old one (flash it if the no-card fallback should have the fixes).
  Measure on the board (all estimated): groove (fade slots,
  ramps; +0.5-1 %, SRAM1 98.35 %, 744 B free), freak (FILTER MODE fade from
  .sram3, about +6 % for 5 ms with three voices; SRAM1 98.53 %, 664 B
  free), dexed (steal fade, level per voice; about +0.5 %; SRAM1 92.9 %),
  aeolian (a switched-off string now computed until silent: up to +0.9 %),
  howl, strings, duo, westcoast (each estimated +0.1-0.3 %). Open choice:
  dexed's steal starts the new note from a zeroed note (operator phases at
  0); a three-line Dx7Note::hush() in third_party/msfa would keep the
  phases (vendored code: ask Nuno). GitHub Pages is on (main, /docs, since
  e8a19b0): https://ndlopes-github.github.io/axoloti-playground/

- 16 slots (2026-12-05): Nuno uploaded all 16 with Upload to SD Card
  (18:44-18:48, patcher log: every patch.bin and patch.bin_sram3, no
  errors; /slots.txt written by the first, skipped as identical by the
  rest) and quartet as Startup (/start.bin + /start.bin_sram3). To try:
  the PATCH bottom row and the gesture with a bottom pad, and a switch
  reading /slots.txt (the reader runs from SRAM3: first code there;
  tested over USB 2026-12-05: a tap on a missing slot logged and went
  on). pads, strings, duo, dream, plate, howl and colony were measured
  with -runTest (2026-12-05; worst cases 85, 83, 71.5, 81, 81.5, 84.5,
  67.5 %; voice counts lowered to fit: pads 5, strings 12 keys, dream 12,
  plate 3 x 12): Nuno to play them and judge the voice counts by ear.

- SD card: `/start.bin` is quartet (2026-11-13); grains' bank is `/grains/01..08.wav`. Standalone boot
  from the card was confirmed by Nuno on 2026-11-05. Reach the card via *Board →
  Enter Card Reader Mode*, since the laptop has no SD reader.
- grains presets are set from the parameter meanings and not yet tuned by ear.
- soliton: presets are set from the parameter meanings, not tuned by ear.
- soliton: Nuno (2026-11-12): "the 4 engines sound similar but ok".
- aeolian: presets not tuned by ear.
- raw: presets not tuned by ear (Nuno played it live 2026-11-13). Check by ear
  the new Korg-35 filters (2026-12-03; the gain staging and the PEAK top
  are assumptions) and the new presets (2026-12-03, Nuno: "round lead type
  sound, no reverb, no delay, some of them with s&h": 8 round leads, 3 with
  S&H on the LPF; held C5 rms 0.12-0.17, brightness 1.0-2.5 x f0), and
  PITCH<EG1 (sweeps into the note; no preset uses it now). raw must be
  re-uploaded to the card.
- quartet: presets 2-8 not tuned by ear; the Ensemble rate and depth are
  guesses (0.6 Hz, 4 +- 2.2 ms) to tune against Nuno's Jupiter-4; its
  self-oscillation and filter drive were not compared with the real unit.
- westcoast: presets set from the parameter meanings, not tuned by ear. In
  the switcher as slot 8: Nuno re-uploaded all eight patches (quartet as
  the startup) and confirmed pad 8 works (2026-11-25).
- Common Launchkey layout (2026-12-01): the Components set-up is checked
  (2026-12-02, aseqdump with the Launchkey on the laptop; results in
  docs/launchkey_custom_modes.md): Shift + pad sends nothing, pot modes
  1/2/3 send 21-28/41-48/51-58, PATCH pads ch 15/14 white keys 60-72, one
  message per fader-button press, Arm/Select CC 19, buttons right of the pads CC
  104/105 (press and release), pedal CC 64; the pots power up in the mode
  last used. Nuno played dexed on the board ("everything is working").
  Nuno re-uploaded all eight (2026-12-02). raw's patch.bin went up at the
  second try ("Core did not acknowledge chunk receipt", chunk 1); its .axp
  backup failed twice (harmless: the patch is patch.bin). quartet went up
  as Startup only, so /quartet_v1/patch.bin (then pad 7) was the old build
  until a plain Upload to SD Card. 2026-12-03: new pad order (above): all
  eight must be uploaded again (quartet both ways). To do: that, then try
  the PATCH pads and the pot pages in each patch.
- dexed: played by Nuno (2026-12-02: works; Mark I clicked at note
  starts, fixed in change 5, to confirm by ear); presets are the DX7 voices as Dexed has them
  (only the output gain kDxGain 0.5 is ours). Check by ear the macros
  (BRIGHT, the envelope faders) and the level against the other patches.
- Patch switcher: works on the Launchkey (Nuno, 2026-11-12; new gesture
  2026-11-13). The eight patches are on the card (/<name>_v1/patch.bin;
  quartet is /start.bin), all with slots 1-8 (Nuno, 2026-11-25);
  /start.bin must be a patch that contains the switcher (Upload to SD Card as Startup), or nothing switches.
- Next sound work: multimode filter, cycling envelope, LFO → timbre on the mod
  wheel, pitch bend, pad LEDs through the DAW port.
- Plaits port (speech, modal and chord engines): ≈36 KB code + 12 KB tables
  for ARM. Needs its own namespace-renamed stmlib.
