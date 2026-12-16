# pads: spectral pads, wavetables built on the board with the PADsynth
# algorithm (Nuno, 2026-12-05), switcher slot 7 (9 until 2026-12-16; bound in the binder: the
# Makefile lists its sheet in SHEETS). Included by the Makefile.
#   make test_pads       host tests (also part of make test)
#   make render_pads     host render of the eight presets (tests/render_pads out.wav)
#   make pads_sheet      docs/pads_cheatsheet.pdf and docs/pads_cheatsheet_ipad.pdf
#   make demo_pads       docs/audio/pads.mp3 (ffmpeg, bc)

PADS_DEPS = lib/pads_ctl.h lib/pads_voice.h lib/pads_build.h lib/pad_fft.h lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h lib/patch_pads.h lib/freak_dsp.h

NEW_TESTS += test_pads

tests/run_pads: tests/test_pads.cpp $(PADS_DEPS)
	$(CXX) $(CXXFLAGS) -o $@ $<

test_pads: tests/run_pads
	./tests/run_pads

render_pads: tests/render_pads
tests/render_pads: tests/render_pads.cpp $(PADS_DEPS) tests/click_metric.h
	$(CXX) $(CXXFLAGS) -o $@ $<

# The sheet: A4 landscape and the iPad page (also bound in docs/cheatsheets*.pdf).
pads_sheet: docs/pads_cheatsheet.pdf docs/pads_cheatsheet_ipad.pdf

docs/pads_cheatsheet.pdf: docs/pads_cheatsheet.tex docs/sheet_layout.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error pads_cheatsheet.tex >/dev/null && latexmk -c pads_cheatsheet.tex >/dev/null

docs/pads_cheatsheet_ipad.pdf: docs/pads_cheatsheet.tex docs/sheet_layout.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error -usepretex='\def\ipad{}' -jobname=pads_cheatsheet_ipad pads_cheatsheet.tex >/dev/null && \
	  { ../tools/check_overfull.sh pads_cheatsheet_ipad.log || { rm -f pads_cheatsheet_ipad.pdf; exit 1; }; } && \
	  latexmk -c -jobname=pads_cheatsheet_ipad pads_cheatsheet.tex >/dev/null

# The demo, as tools/make_demos.sh makes the others: normalised to a -1 dBFS
# peak, LAME VBR quality 4.
demo_pads: tests/render_pads
	@S=$$(mktemp -d) && trap 'rm -rf "$$S"' EXIT && \
	  ./tests/render_pads "$$S/pads.wav" && \
	  mx=$$(ffmpeg -hide_banner -i "$$S/pads.wav" -af volumedetect -f null - 2>&1 | sed -n 's/.*max_volume: \(-\{0,1\}[0-9.]*\) dB/\1/p') && \
	  gain=$$(echo "-1 - ($$mx)" | LC_ALL=C bc -l) && \
	  ffmpeg -hide_banner -loglevel error -y -i "$$S/pads.wav" -af "volume=$${gain}dB" -codec:a libmp3lame -q:a 4 -map_metadata -1 docs/audio/pads.mp3 && \
	  echo "docs/audio/pads.mp3: peak $$mx dB, gain $$gain dB"

.PHONY: test_pads render_pads pads_sheet demo_pads
