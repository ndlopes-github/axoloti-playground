# duo: a duophonic two-oscillator synth (Nuno, 2026-12-05), switcher slot 3 (11 until 2026-12-16);
# its sheet is in the Makefile's SHEETS, so in the binder. Included by the Makefile.
#   make test_duo       host tests
#   make render_duo     host render of the eight presets (tests/render_duo out.wav)
#   make duo_sheet      docs/duo_cheatsheet.pdf and docs/duo_cheatsheet_ipad.pdf
#   make demo_duo       docs/audio/duo.mp3 (ffmpeg, bc)

DUO_DEPS = lib/duo_ctl.h lib/duo_voice.h lib/raw_voice.h lib/quartet_voice.h lib/ladder_nl.h lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h lib/patch_pads.h lib/freak_dsp.h

NEW_TESTS += test_duo

tests/run_duo: tests/test_duo.cpp tests/duo_ctl_ref.h tests/duo_osc_ref.h $(DUO_DEPS) tests/click_metric.h
	$(CXX) $(CXXFLAGS) -o $@ $<

test_duo: tests/run_duo
	./tests/run_duo

render_duo: tests/render_duo
tests/render_duo: tests/render_duo.cpp $(DUO_DEPS)
	$(CXX) $(CXXFLAGS) -o $@ $<

# The sheet: A4 landscape and the iPad page (also bound in docs/cheatsheets*.pdf).
duo_sheet: docs/duo_cheatsheet.pdf docs/duo_cheatsheet_ipad.pdf

docs/duo_cheatsheet.pdf: docs/duo_cheatsheet.tex docs/sheet_layout.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error duo_cheatsheet.tex >/dev/null && latexmk -c duo_cheatsheet.tex >/dev/null

docs/duo_cheatsheet_ipad.pdf: docs/duo_cheatsheet.tex docs/sheet_layout.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error -usepretex='\def\ipad{}' -jobname=duo_cheatsheet_ipad duo_cheatsheet.tex >/dev/null && \
	  { ../tools/check_overfull.sh duo_cheatsheet_ipad.log || { rm -f duo_cheatsheet_ipad.pdf; exit 1; }; } && \
	  latexmk -c -jobname=duo_cheatsheet_ipad duo_cheatsheet.tex >/dev/null

# The demo, as tools/make_demos.sh makes the others: normalised to a -1 dBFS
# peak, LAME VBR quality 4. The scratch directory comes from mktemp; the
# removal refuses an empty name.
demo_duo: tests/render_duo
	@S=$$(mktemp -d) && trap 'rm -rf "$${S:?}"' EXIT && \
	  ./tests/render_duo "$$S/duo.wav" && \
	  mx=$$(ffmpeg -hide_banner -i "$$S/duo.wav" -af volumedetect -f null - 2>&1 | sed -n 's/.*max_volume: \(-\{0,1\}[0-9.]*\) dB/\1/p') && \
	  gain=$$(echo "-1 - ($$mx)" | LC_ALL=C bc -l) && \
	  ffmpeg -hide_banner -loglevel error -y -i "$$S/duo.wav" -af "volume=$${gain}dB" -codec:a libmp3lame -q:a 4 -map_metadata -1 docs/audio/duo.mp3 && \
	  echo "docs/audio/duo.mp3: peak $$mx dB, gain $$gain dB"

.PHONY: test_duo render_duo duo_sheet demo_duo
