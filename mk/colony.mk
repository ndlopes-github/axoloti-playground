# colony: a groovebox whose patterns live (Nuno, 2026-12-05: "think the last
# patch as a new kind of groovebox"), switcher slot 14 (16 until 2026-12-16); its sheet is in the
# Makefile's SHEETS, so in the binder. Included by the Makefile.
#   make test_colony      host tests
#   make render_colony    host render of the eight presets (tests/render_colony out.wav)
#   make colony_sheet     docs/colony_cheatsheet.pdf and docs/colony_cheatsheet_ipad.pdf
#   make demo_colony      docs/audio/colony.mp3 (ffmpeg, bc)

COLONY_DEPS = lib/colony_ctl.h lib/colony_seq.h lib/colony_voice.h lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h lib/patch_pads.h lib/freak_dsp.h

NEW_TESTS += test_colony

tests/run_colony: tests/test_colony.cpp $(COLONY_DEPS)
	$(CXX) $(CXXFLAGS) -o $@ $<

test_colony: tests/run_colony
	./tests/run_colony

render_colony: tests/render_colony
tests/render_colony: tests/render_colony.cpp $(COLONY_DEPS) tests/click_metric.h
	$(CXX) $(CXXFLAGS) -o $@ $<

# The sheet: A4 landscape and the iPad page (also bound in docs/cheatsheets*.pdf).
colony_sheet: docs/colony_cheatsheet.pdf docs/colony_cheatsheet_ipad.pdf

docs/colony_cheatsheet.pdf: docs/colony_cheatsheet.tex docs/sheet_layout.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error colony_cheatsheet.tex >/dev/null && latexmk -c colony_cheatsheet.tex >/dev/null

docs/colony_cheatsheet_ipad.pdf: docs/colony_cheatsheet.tex docs/sheet_layout.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error -usepretex='\def\ipad{}' -jobname=colony_cheatsheet_ipad colony_cheatsheet.tex >/dev/null && \
	  { ../tools/check_overfull.sh colony_cheatsheet_ipad.log || { rm -f colony_cheatsheet_ipad.pdf; exit 1; }; } && \
	  latexmk -c -jobname=colony_cheatsheet_ipad colony_cheatsheet.tex >/dev/null

# The demo, as tools/make_demos.sh makes the others: dry, normalised to a
# -1 dBFS peak, LAME VBR quality 4.
demo_colony: tests/render_colony
	@S=$$(mktemp -d) && trap 'rm -rf "$$S"' EXIT && \
	  ./tests/render_colony "$$S/colony.wav" && \
	  mx=$$(ffmpeg -hide_banner -i "$$S/colony.wav" -af volumedetect -f null - 2>&1 | sed -n 's/.*max_volume: \(-\{0,1\}[0-9.]*\) dB/\1/p') && \
	  gain=$$(echo "-1 - ($$mx)" | LC_ALL=C bc -l) && \
	  ffmpeg -hide_banner -loglevel error -y -i "$$S/colony.wav" -af "volume=$${gain}dB" -codec:a libmp3lame -q:a 4 -map_metadata -1 docs/audio/colony.mp3 && \
	  echo "docs/audio/colony.mp3: peak $$mx dB, gain $$gain dB"

.PHONY: test_colony render_colony colony_sheet demo_colony
