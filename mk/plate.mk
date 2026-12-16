# plate: a resonant-object sculpture by modal synthesis (Nuno, 2026-12-05:
# "be wild regarding sound sculpture"), switcher slot 16 (14 until 2026-12-16); its sheet is in the
# Makefile's SHEETS, so in the binder. Included by the Makefile.
#   make test_plate         host tests
#   make render_plate       host render of the eight presets (tests/render_plate out.wav)
#   make plate_sheet        docs/plate_cheatsheet.pdf and docs/plate_cheatsheet_ipad.pdf
#   make demo_plate         docs/audio/plate.mp3 (ffmpeg, bc)

PLATE_DEPS = lib/plate_ctl.h lib/plate_voice.h lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h lib/patch_pads.h lib/freak_dsp.h

NEW_TESTS += test_plate

tests/run_plate: tests/test_plate.cpp $(PLATE_DEPS)
	$(CXX) $(CXXFLAGS) -o $@ $<

test_plate: tests/run_plate
	./tests/run_plate

render_plate: tests/render_plate
tests/render_plate: tests/render_plate.cpp $(PLATE_DEPS) tests/click_metric.h
	$(CXX) $(CXXFLAGS) -o $@ $<

# The sheet: A4 landscape and the iPad page.
plate_sheet: docs/plate_cheatsheet.pdf docs/plate_cheatsheet_ipad.pdf

docs/plate_cheatsheet.pdf: docs/plate_cheatsheet.tex docs/sheet_layout.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error plate_cheatsheet.tex >/dev/null && latexmk -c plate_cheatsheet.tex >/dev/null

docs/plate_cheatsheet_ipad.pdf: docs/plate_cheatsheet.tex docs/sheet_layout.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error -usepretex='\def\ipad{}' -jobname=plate_cheatsheet_ipad plate_cheatsheet.tex >/dev/null && \
	  { ../tools/check_overfull.sh plate_cheatsheet_ipad.log || { rm -f plate_cheatsheet_ipad.pdf; exit 1; }; } && \
	  latexmk -c -jobname=plate_cheatsheet_ipad plate_cheatsheet.tex >/dev/null

# The demo, as tools/make_demos.sh makes the others: normalised to a -1 dBFS
# peak, LAME VBR quality 4.
demo_plate: tests/render_plate
	@S=$$(mktemp -d) && trap 'rm -rf "$${S:?}"' EXIT && \
	  ./tests/render_plate "$$S/plate.wav" && \
	  mx=$$(ffmpeg -hide_banner -i "$$S/plate.wav" -af volumedetect -f null - 2>&1 | sed -n 's/.*max_volume: \(-\{0,1\}[0-9.]*\) dB/\1/p') && \
	  gain=$$(echo "-1 - ($$mx)" | LC_ALL=C bc -l) && \
	  ffmpeg -hide_banner -loglevel error -y -i "$$S/plate.wav" -af "volume=$${gain}dB" -codec:a libmp3lame -q:a 4 -map_metadata -1 docs/audio/plate.mp3 && \
	  echo "docs/audio/plate.mp3: peak $$mx dB, gain $$gain dB"

.PHONY: test_plate render_plate plate_sheet demo_plate
