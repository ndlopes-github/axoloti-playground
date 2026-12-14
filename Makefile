# Host-side builds: unit tests, the DFU tool and the cheat sheet.
# Patches are compiled by the Ksoloti patcher (see README).

CXX ?= g++
CXXFLAGS = -std=c++11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined

# Patches and documents being tried before they join the card and the binder
# (Nuno, 2026-12-05) keep their rules in mk/<name>.mk; their test targets
# add themselves to NEW_TESTS.
.DEFAULT_GOAL := all
NEW_TESTS =
-include mk/*.mk

all: test tools/axo_dfu

test: tests/run_tests tests/run_grains tests/run_grains_ctl tests/run_groove tests/run_soliton tests/run_aeolian tests/run_switch tests/run_raw tests/run_quartet tests/run_west tests/run_dexed tests/run_presets $(NEW_TESTS)
	./tests/run_tests
	./tests/run_grains
	./tests/run_grains_ctl
	./tests/run_groove
	./tests/run_soliton
	./tests/run_aeolian
	./tests/run_switch
	./tests/run_raw
	./tests/run_quartet
	./tests/run_west
	./tests/run_dexed
	./tests/run_presets

tests/run_tests: tests/test_freak.cpp lib/freak_dsp.h lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h lib/patch_pads.h tests/click_metric.h
	$(CXX) $(CXXFLAGS) -o $@ $<

tests/run_grains: tests/test_grains.cpp lib/grains.h lib/freak_dsp.h
	$(CXX) $(CXXFLAGS) -o $@ $<

tests/run_grains_ctl: tests/test_grains_ctl.cpp lib/grains_voice.h lib/grains_ctl.h lib/grains_bank.h lib/wav.h lib/grains.h lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h lib/patch_pads.h lib/freak_dsp.h
	$(CXX) $(CXXFLAGS) -o $@ $<

tests/run_groove: tests/test_groove.cpp tests/groove_drums_ref.h lib/groove_ctl.h lib/groove_seq.h lib/groove_prog.h lib/groove_synth.h lib/groove_drums.h lib/grains.h lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h lib/patch_pads.h lib/freak_dsp.h tests/click_metric.h
	$(CXX) $(CXXFLAGS) -o $@ $<

SOLITON_DEPS = lib/soliton_voice.h lib/soliton_ctl.h lib/soliton_field.h lib/pde_fft.h third_party/cmsis_fft/cmsis_cfft.h lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h lib/patch_pads.h lib/freak_dsp.h

tests/run_soliton: tests/test_soliton.cpp $(SOLITON_DEPS)
	$(CXX) $(CXXFLAGS) -o $@ $<

AEOLIAN_DEPS = lib/aeolian_ctl.h lib/aeolian_harp.h lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h lib/patch_pads.h lib/freak_dsp.h

tests/run_aeolian: tests/test_aeolian.cpp $(AEOLIAN_DEPS) tests/click_metric.h
	$(CXX) $(CXXFLAGS) -o $@ $<

tests/run_presets: tests/test_presets.cpp lib/preset_store.h lib/preset_banks.h tests/preset_test.h lib/freak_dsp.h
	$(CXX) $(CXXFLAGS) -o $@ $<

tests/run_switch: tests/test_switch.cpp lib/patch_switch.h lib/patch_pads.h
	$(CXX) $(CXXFLAGS) -o $@ $<

tools/axo_dfu: tools/axo_dfu.c
	$(CC) -O2 -Wall -o $@ $< -l:libusb-1.0.so.0

SHEETS = docs/cheatsheet.pdf docs/grains_cheatsheet.pdf docs/groove_cheatsheet.pdf docs/dexed_cheatsheet.pdf docs/aeolian_cheatsheet.pdf docs/raw_cheatsheet.pdf docs/quartet_cheatsheet.pdf docs/westcoast_cheatsheet.pdf \
  docs/pads_cheatsheet.pdf docs/strings_cheatsheet.pdf docs/duo_cheatsheet.pdf docs/soliton_cheatsheet.pdf docs/dream_cheatsheet.pdf \
  docs/plate_cheatsheet.pdf docs/howl_cheatsheet.pdf docs/colony_cheatsheet.pdf

# All the cheat sheets in one document (a cover page, then the sheets in
# slot order); the per-patch PDFs are its build steps. Twice, from the same
# sources: landscape A4, and the iPad's screen (docs/sheet_layout.tex).
cheatsheet: docs/cheatsheets.pdf docs/cheatsheets_ipad.pdf

docs/cheatsheets.pdf: docs/cheatsheets.tex $(SHEETS)
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error cheatsheets.tex >/dev/null && latexmk -c cheatsheets.tex >/dev/null

$(SHEETS): docs/sheet_layout.tex

# The iPad versions flow in columns, so a later edit can push a table into
# the footer or the next column: the build fails on any box more than 3 pt
# (about 1 mm) too big, so it shows up here and not on the iPad.
IPAD_SHEETS = $(SHEETS:.pdf=_ipad.pdf)
IPAD_TEX = cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error -usepretex='\def\ipad{}'

docs/cheatsheets_ipad.pdf: docs/cheatsheets.tex $(IPAD_SHEETS)
	$(IPAD_TEX) -jobname=cheatsheets_ipad cheatsheets.tex >/dev/null && \
	  { ../tools/check_overfull.sh cheatsheets_ipad.log || { rm -f cheatsheets_ipad.pdf; exit 1; }; } && \
	  latexmk -c -jobname=cheatsheets_ipad cheatsheets.tex >/dev/null

docs/%_ipad.pdf: docs/%.tex docs/sheet_layout.tex
	$(IPAD_TEX) -jobname=$*_ipad $*.tex >/dev/null && \
	  { ../tools/check_overfull.sh $*_ipad.log || { rm -f $*_ipad.pdf; exit 1; }; } && \
	  latexmk -c -jobname=$*_ipad $*.tex >/dev/null

docs/dexed_cheatsheet_ipad.pdf: docs/dexed_banks.tex

# Panel overlays for the Launchkey (print at actual size, cut out)
overlays: docs/overlays.pdf

docs/overlays.pdf: docs/overlays.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error overlays.tex >/dev/null && latexmk -c overlays.tex >/dev/null

docs/cheatsheet.pdf: docs/cheatsheet.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error cheatsheet.tex >/dev/null && latexmk -c cheatsheet.tex >/dev/null

docs/grains_cheatsheet.pdf: docs/grains_cheatsheet.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error grains_cheatsheet.tex >/dev/null && latexmk -c grains_cheatsheet.tex >/dev/null

.PHONY: all test cheatsheet overlays

# Host render of one voice with the real Braids code (needs the Ksoloti firmware tree):
#   make render && ./tests/render_freak out.wav <shape> <midi note>
FW ?= $(HOME)/.local/opt/ksoloti-1.1.0/ksoloti-1.1.0/firmware
render: tests/render_freak

tests/render_freak: tests/render_freak.cpp lib/freak_voice.h lib/freak_dsp.h lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h lib/patch_pads.h lib/braids_init.h third_party/braids/digital_oscillator.cc tests/click_metric.h
	$(CXX) -std=c++11 -O1 -g -fsanitize=address -w -I$(FW) -I$(FW)/mutable_instruments -o $@ tests/render_freak.cpp third_party/braids/digital_oscillator.cc $(FW)/mutable_instruments/braids/braids_resources.cpp $(FW)/mutable_instruments/stmlib/utils/random.cpp

.PHONY: render

# Starter bank for the grains patch (objects/grains_wav/*.wav), rendered with
# freak's voice and the real Braids code: make bank
bank: tests/render_bank
	./tests/render_bank objects/grains_wav

tests/render_bank: tests/render_bank.cpp lib/freak_voice.h lib/freak_dsp.h lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h lib/patch_pads.h lib/braids_init.h third_party/braids/digital_oscillator.cc
	$(CXX) -std=c++11 -O1 -g -fsanitize=address -w -I$(FW) -I$(FW)/mutable_instruments -o $@ tests/render_bank.cpp third_party/braids/digital_oscillator.cc $(FW)/mutable_instruments/braids/braids_resources.cpp $(FW)/mutable_instruments/stmlib/utils/random.cpp

.PHONY: bank

# Drum kit for the groove patch (objects/kit_bb), from CC0 sources: make kit
kit:
	tools/make_kit.sh objects/kit_bb

.PHONY: kit

# Host render of the grains presets with the starter bank (no FX):
#   make render_grains && ./tests/render_grains <out dir>
render_grains: tests/render_grains

tests/render_grains: tests/render_grains.cpp lib/grains_voice.h lib/grains_ctl.h lib/grains_bank.h lib/wav.h lib/grains.h lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h lib/patch_pads.h lib/freak_dsp.h tests/click_metric.h
	$(CXX) $(CXXFLAGS) -o $@ $<

.PHONY: render_grains

# Host render of the groove patch (kit, looper, synth, mixer with the Elements
# reverb): make render_groove && ./tests/render_groove out.wav [kit dir] [preset]
render_groove: tests/render_groove

tests/render_groove: tests/render_groove.cpp lib/groove_mix.h lib/groove_ctl.h lib/groove_seq.h lib/groove_prog.h lib/groove_synth.h lib/groove_drums.h lib/grains_bank.h lib/grains.h lib/wav.h lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h lib/patch_pads.h lib/freak_dsp.h tests/click_metric.h
	$(CXX) -std=c++11 -O1 -g -fsanitize=address -w -DTEST -I$(FW) -I$(FW)/mutable_instruments -o $@ tests/render_groove.cpp

.PHONY: render_groove

docs/groove_cheatsheet.pdf: docs/groove_cheatsheet.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error groove_cheatsheet.tex >/dev/null && latexmk -c groove_cheatsheet.tex >/dev/null

# Host render of the soliton presets (3 voices, dry): make render_soliton &&
#   ./tests/render_soliton <out dir>          one WAV per preset
#   ./tests/render_soliton <out dir> probe    the numbers dev/probe logs on the board
render_soliton: tests/render_soliton

tests/render_soliton: tests/render_soliton.cpp $(SOLITON_DEPS) tests/click_metric.h
	$(CXX) $(CXXFLAGS) -o $@ $<

.PHONY: render_soliton

docs/soliton_cheatsheet.pdf: docs/soliton_cheatsheet.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error soliton_cheatsheet.tex >/dev/null && latexmk -c soliton_cheatsheet.tex >/dev/null

# Host render of the aeolian presets (dry): make render_aeolian &&
#   ./tests/render_aeolian <out dir>          one stereo WAV per preset, 20 s
#   ./tests/render_aeolian <out dir> probe    the numbers dev/probe logs on the board
render_aeolian: tests/render_aeolian

tests/render_aeolian: tests/render_aeolian.cpp $(AEOLIAN_DEPS) tests/click_metric.h
	$(CXX) $(CXXFLAGS) -o $@ $<

.PHONY: render_aeolian

docs/aeolian_cheatsheet.pdf: docs/aeolian_cheatsheet.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error aeolian_cheatsheet.tex >/dev/null && latexmk -c aeolian_cheatsheet.tex >/dev/null

RAW_DEPS = lib/raw_ctl.h lib/raw_voice.h lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h lib/patch_pads.h lib/freak_dsp.h

tests/run_raw: tests/test_raw.cpp $(RAW_DEPS)
	$(CXX) $(CXXFLAGS) -o $@ $<

# Host render of the raw presets (dry): make render_raw &&
#   ./tests/render_raw <out dir>          one WAV per preset
#   ./tests/render_raw <out dir> probe    the numbers dev/probe logs on the board
render_raw: tests/render_raw

tests/render_raw: tests/render_raw.cpp $(RAW_DEPS)
	$(CXX) $(CXXFLAGS) -o $@ $<

.PHONY: render_raw

docs/raw_cheatsheet.pdf: docs/raw_cheatsheet.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error raw_cheatsheet.tex >/dev/null && latexmk -c raw_cheatsheet.tex >/dev/null

QUARTET_DEPS = lib/quartet_ctl.h lib/quartet_voice.h lib/ladder_nl.h lib/launchkey_ctl.h lib/preset_store.h lib/preset_banks.h tests/quartet_set1.h tests/preset_test.h lib/patch_pads.h lib/freak_dsp.h

tests/run_quartet: tests/test_quartet.cpp $(QUARTET_DEPS) tests/click_metric.h
	$(CXX) $(CXXFLAGS) -o $@ $<

# Host render of the quartet voice (dry), for comparing by ear:
#   make render_quartet && ./tests/render_quartet <out dir>
render_quartet: tests/render_quartet

tests/render_quartet: tests/render_quartet.cpp $(QUARTET_DEPS)
	$(CXX) $(CXXFLAGS) -o $@ $<

.PHONY: render_quartet

# quartet's preset banks for the SD card (lib/preset_banks.h): the bank SET1
# from tests/quartet_set1.h into objects/quartet_banks/, which the patch takes
# to /quartet (a file-depend). A bank, or the saves over one, as text:
#   ./tests/make_quartet_banks dump <file.bin>
quartet_banks: tests/make_quartet_banks
	mkdir -p objects/quartet_banks && ./tests/make_quartet_banks objects/quartet_banks/set1.bin
tests/make_quartet_banks: tests/make_quartet_banks.cpp $(QUARTET_DEPS)
	$(CXX) $(CXXFLAGS) -o $@ $<
.PHONY: quartet_banks

docs/quartet_cheatsheet.pdf: docs/quartet_cheatsheet.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error quartet_cheatsheet.tex >/dev/null && latexmk -c quartet_cheatsheet.tex >/dev/null

WEST_DEPS = lib/west_ctl.h lib/west_voice.h lib/raw_voice.h lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h lib/patch_pads.h lib/freak_dsp.h

tests/run_west: tests/test_west.cpp $(WEST_DEPS)
	$(CXX) $(CXXFLAGS) -o $@ $<

docs/westcoast_cheatsheet.pdf: docs/westcoast_cheatsheet.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error westcoast_cheatsheet.tex >/dev/null && latexmk -c westcoast_cheatsheet.tex >/dev/null

DEXED_DEPS = lib/msfa_mki.h $(wildcard third_party/dexed_mki/*.cpp third_party/dexed_mki/*.h) lib/dexed_voices.h lib/dexed_ctl.h lib/dexed_presets.h lib/dexed_library.h tests/dexed_render.h $(wildcard objects/dexed_syx/*.syx) lib/msfa.h $(wildcard third_party/msfa/*.h third_party/msfa/*.cc third_party/msfa/*.cpp) lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h lib/patch_pads.h lib/freak_dsp.h

tests/run_dexed: tests/test_dexed.cpp $(DEXED_DEPS)
	$(CXX) $(CXXFLAGS) -o $@ $<

docs/dexed_cheatsheet.pdf: docs/dexed_cheatsheet.tex docs/dexed_banks.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error dexed_cheatsheet.tex >/dev/null && latexmk -c dexed_cheatsheet.tex >/dev/null

# The dexed patch's cartridges (objects/dexed_syx, docs/dexed_banks.tex) from
# the CC0 Yamaha-DX7-patch-library at a pinned commit: make dexed_banks
dexed_banks:
	tools/make_dexed_banks.sh

.PHONY: dexed_banks

# Host renders of dexed's favourites, westcoast's and quartet's presets (dry),
# and the sound demos in docs/audio/ (tools/make_demos.sh: ffmpeg, bc).
render_dexed: tests/render_dexed
tests/render_dexed: tests/render_dexed.cpp $(DEXED_DEPS) tests/click_metric.h
	$(CXX) $(CXXFLAGS) -o $@ $<
render_west: tests/render_west
tests/render_west: tests/render_west.cpp $(WEST_DEPS) tests/click_metric.h
	$(CXX) $(CXXFLAGS) -o $@ $<
render_quartet_presets: tests/render_quartet_presets
tests/render_quartet_presets: tests/render_quartet_presets.cpp $(QUARTET_DEPS)
	$(CXX) $(CXXFLAGS) -o $@ $<
demos:
	tools/make_demos.sh
.PHONY: render_dexed render_west render_quartet_presets demos
