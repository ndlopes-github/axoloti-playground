# howl: a feedback-network sculpture (Nuno, 2026-12-05: "be wild regarding
# sound sculpture"), switcher slot 10 (15 until 2026-12-16). Included by the Makefile.
#   make test_howl       host tests
#   make render_howl     host render of the eight presets (tests/render_howl out.wav)
#   make howl_sheet      docs/howl_cheatsheet.pdf and docs/howl_cheatsheet_ipad.pdf
#   make demo_howl       docs/audio/howl.mp3 (ffmpeg, bc)

HOWL_DEPS = lib/howl_ctl.h lib/howl_net.h lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h lib/patch_pads.h lib/freak_dsp.h

NEW_TESTS += test_howl

tests/run_howl: tests/test_howl.cpp $(HOWL_DEPS) tests/click_metric.h
	$(CXX) $(CXXFLAGS) -o $@ $<

test_howl: tests/run_howl
	./tests/run_howl

render_howl: tests/render_howl
tests/render_howl: tests/render_howl.cpp $(HOWL_DEPS) tests/click_metric.h
	$(CXX) $(CXXFLAGS) -o $@ $<

# The sheet: A4 landscape and the iPad page (also bound in docs/cheatsheets*.pdf: SHEETS).
howl_sheet: docs/howl_cheatsheet.pdf docs/howl_cheatsheet_ipad.pdf

docs/howl_cheatsheet.pdf: docs/howl_cheatsheet.tex docs/sheet_layout.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error howl_cheatsheet.tex >/dev/null && latexmk -c howl_cheatsheet.tex >/dev/null

docs/howl_cheatsheet_ipad.pdf: docs/howl_cheatsheet.tex docs/sheet_layout.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error -usepretex='\def\ipad{}' -jobname=howl_cheatsheet_ipad howl_cheatsheet.tex >/dev/null && \
	  { ../tools/check_overfull.sh howl_cheatsheet_ipad.log || { rm -f howl_cheatsheet_ipad.pdf; exit 1; }; } && \
	  latexmk -c -jobname=howl_cheatsheet_ipad howl_cheatsheet.tex >/dev/null

# The demo, as tools/make_demos.sh makes the others: normalised to a -1 dBFS
# peak, LAME VBR quality 4.
demo_howl: tests/render_howl
	@S=$$(mktemp -d) && trap 'rm -rf "$$S"' EXIT && \
	  ./tests/render_howl "$$S/howl.wav" && \
	  mx=$$(ffmpeg -hide_banner -i "$$S/howl.wav" -af volumedetect -f null - 2>&1 | sed -n 's/.*max_volume: \(-\{0,1\}[0-9.]*\) dB/\1/p') && \
	  gain=$$(echo "-1 - ($$mx)" | LC_ALL=C bc -l) && \
	  ffmpeg -hide_banner -loglevel error -y -i "$$S/howl.wav" -af "volume=$${gain}dB" -codec:a libmp3lame -q:a 4 -map_metadata -1 docs/audio/howl.mp3 && \
	  echo "docs/audio/howl.mp3: peak $$mx dB, gain $$gain dB"

.PHONY: test_howl render_howl howl_sheet demo_howl
