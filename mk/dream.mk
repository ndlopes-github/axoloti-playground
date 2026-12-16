# dream: a generative patch that plays by itself (Nuno, 2026-12-05: "add a
# generative dreamy patch somehow"), switcher slot 11 (13 until 2026-12-16); its sheet is in the
# Makefile's SHEETS, so in the binder. Included by the Makefile.
#   make test_dream       host tests
#   make render_dream     host render of the eight presets (tests/render_dream out.wav)
#   make dream_sheet      docs/dream_cheatsheet.pdf and docs/dream_cheatsheet_ipad.pdf
#   make demo_dream       docs/audio/dream.mp3 (ffmpeg, bc)

DREAM_DEPS = lib/dream_ctl.h lib/dream_gen.h lib/dream_voice.h lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h lib/patch_pads.h lib/freak_dsp.h

NEW_TESTS += test_dream

tests/run_dream: tests/test_dream.cpp $(DREAM_DEPS)
	$(CXX) $(CXXFLAGS) -o $@ $<

test_dream: tests/run_dream
	./tests/run_dream

# The render includes the patch's delay (fx_delay_st's code, freak_dsp.h)
# and reverb (fx_reverb's: the Elements reverb from the firmware tree), as
# the patch plays: a generative patch is mostly its tails. TEST: stmlib's
# portable C instead of its ARM saturation instructions.
render_dream: tests/render_dream
tests/render_dream: tests/render_dream.cpp $(DREAM_DEPS) tests/click_metric.h
	$(CXX) -std=c++11 -O2 -w -DTEST -I$(FW) -I$(FW)/mutable_instruments -o $@ $<

# The sheet: A4 landscape and the iPad page (also bound in docs/cheatsheets*.pdf).
dream_sheet: docs/dream_cheatsheet.pdf docs/dream_cheatsheet_ipad.pdf

docs/dream_cheatsheet.pdf: docs/dream_cheatsheet.tex docs/sheet_layout.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error dream_cheatsheet.tex >/dev/null && latexmk -c dream_cheatsheet.tex >/dev/null

docs/dream_cheatsheet_ipad.pdf: docs/dream_cheatsheet.tex docs/sheet_layout.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error -usepretex='\def\ipad{}' -jobname=dream_cheatsheet_ipad dream_cheatsheet.tex >/dev/null && \
	  { ../tools/check_overfull.sh dream_cheatsheet_ipad.log || { rm -f dream_cheatsheet_ipad.pdf; exit 1; }; } && \
	  latexmk -c -jobname=dream_cheatsheet_ipad dream_cheatsheet.tex >/dev/null

# The demo, as tools/make_demos.sh makes the others: normalised to a -1 dBFS
# peak, LAME VBR quality 4.
demo_dream: tests/render_dream
	@S=$$(mktemp -d) && trap 'rm -rf "$$S"' EXIT && \
	  ./tests/render_dream "$$S/dream.wav" && \
	  mx=$$(ffmpeg -hide_banner -i "$$S/dream.wav" -af volumedetect -f null - 2>&1 | sed -n 's/.*max_volume: \(-\{0,1\}[0-9.]*\) dB/\1/p') && \
	  gain=$$(echo "-1 - ($$mx)" | LC_ALL=C bc -l) && \
	  ffmpeg -hide_banner -loglevel error -y -i "$$S/dream.wav" -af "volume=$${gain}dB" -codec:a libmp3lame -q:a 4 -map_metadata -1 docs/audio/dream.mp3 && \
	  echo "docs/audio/dream.mp3: peak $$mx dB, gain $$gain dB"

.PHONY: test_dream render_dream dream_sheet demo_dream
