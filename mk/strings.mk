# strings: a divide-down string ensemble (Nuno, 2026-12-05), switcher slot 4 (10 until 2026-12-16)
# (its sheet is in the Makefile's SHEETS, so in the binder). Included by the Makefile.
#   make test_strings       host tests
#   make render_strings     host render of the eight presets (tests/render_strings out.wav)
#   make strings_sheet      docs/strings_cheatsheet.pdf and docs/strings_cheatsheet_ipad.pdf
#   make demo_strings       docs/audio/strings.mp3 (ffmpeg, bc)

STRINGS_DEPS = lib/strings_ctl.h lib/strings_voice.h lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h lib/patch_pads.h lib/freak_dsp.h

NEW_TESTS += test_strings

tests/run_strings: tests/test_strings.cpp tests/strings_ref.h tests/click_metric.h $(STRINGS_DEPS) lib/quartet_voice.h
	$(CXX) $(CXXFLAGS) -o $@ $<

test_strings: tests/run_strings
	./tests/run_strings

render_strings: tests/render_strings
tests/render_strings: tests/render_strings.cpp $(STRINGS_DEPS)
	$(CXX) $(CXXFLAGS) -o $@ $<

# The sheet: A4 landscape and the iPad page (also bound in docs/cheatsheets*.pdf).
strings_sheet: docs/strings_cheatsheet.pdf docs/strings_cheatsheet_ipad.pdf

docs/strings_cheatsheet.pdf: docs/strings_cheatsheet.tex docs/sheet_layout.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error strings_cheatsheet.tex >/dev/null && latexmk -c strings_cheatsheet.tex >/dev/null

docs/strings_cheatsheet_ipad.pdf: docs/strings_cheatsheet.tex docs/sheet_layout.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error -usepretex='\def\ipad{}' -jobname=strings_cheatsheet_ipad strings_cheatsheet.tex >/dev/null && \
	  { ../tools/check_overfull.sh strings_cheatsheet_ipad.log || { rm -f strings_cheatsheet_ipad.pdf; exit 1; }; } && \
	  latexmk -c -jobname=strings_cheatsheet_ipad strings_cheatsheet.tex >/dev/null

# The demo, as tools/make_demos.sh makes the others: normalised to a -1 dBFS
# peak, LAME VBR quality 4.
demo_strings: tests/render_strings
	@S=$$(mktemp -d) && trap 'rm -rf "$$S"' EXIT && \
	  ./tests/render_strings "$$S/strings.wav" && \
	  mx=$$(ffmpeg -hide_banner -i "$$S/strings.wav" -af volumedetect -f null - 2>&1 | sed -n 's/.*max_volume: \(-\{0,1\}[0-9.]*\) dB/\1/p') && \
	  gain=$$(echo "-1 - ($$mx)" | LC_ALL=C bc -l) && \
	  ffmpeg -hide_banner -loglevel error -y -i "$$S/strings.wav" -af "volume=$${gain}dB" -codec:a libmp3lame -q:a 4 -map_metadata -1 docs/audio/strings.mp3 && \
	  echo "docs/audio/strings.mp3: peak $$mx dB, gain $$gain dB"

.PHONY: test_strings render_strings strings_sheet demo_strings
