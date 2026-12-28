# chop: a loop sculpted on the keys (Nuno, 2026-12-28), switcher slot 16. Its
# sheet is in the Makefile's SHEETS, so in the binder.
#   make test_chop      host tests
#   make render_chop    tests/render_chop <samples dir> <out.wav>: a performance
#                       played through the controller. The samples are private
#                       and stay outside the repo, and so do the renders.
#   make chop_starter   build/chop: a starter kit from grit's CC0 drums, to
#                       copy to the card as /chop
#   make demo_chop      docs/audio/chop.mp3, chop_tour.mp3, on the starter kit
#   make chop_sheet     docs/chop_cheatsheet.pdf and docs/chop_cheatsheet_ipad.pdf

CHOP_DEPS = lib/chop_ctl.h lib/chop_engine.h lib/chop_patterns.h lib/preset_store.h tests/preset_test.h lib/freak_dsp.h lib/grains.h tests/click_metric.h

NEW_TESTS += test_chop

tests/run_chop: tests/test_chop.cpp $(CHOP_DEPS)
	$(CXX) $(CXXFLAGS) -o $@ $<

test_chop: tests/run_chop
	./tests/run_chop

render_chop: tests/render_chop
tests/render_chop: tests/render_chop.cpp $(CHOP_DEPS) lib/wav.h
	$(CXX) -std=c++11 -O1 -g -fsanitize=address,undefined -w -o $@ $<

build/chop/L1_break.wav: tests/render_chop
	mkdir -p build/chop && ./tests/render_chop starter objects/kit_grit build/chop
chop_starter: build/chop/L1_break.wav

chop_sheet: docs/chop_cheatsheet.pdf docs/chop_cheatsheet_ipad.pdf

docs/chop_cheatsheet.pdf: docs/chop_cheatsheet.tex docs/sheet_layout.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error chop_cheatsheet.tex >/dev/null && latexmk -c chop_cheatsheet.tex >/dev/null

docs/chop_cheatsheet_ipad.pdf: docs/chop_cheatsheet.tex docs/sheet_layout.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error -usepretex='\def\ipad{}' -jobname=chop_cheatsheet_ipad chop_cheatsheet.tex >/dev/null && \
	  { ../tools/check_overfull.sh chop_cheatsheet_ipad.log || { rm -f chop_cheatsheet_ipad.pdf; exit 1; }; } && \
	  latexmk -c -jobname=chop_cheatsheet_ipad chop_cheatsheet.tex >/dev/null

# The demos, as tools/make_demos.sh makes the others: a -1 dBFS peak, LAME VBR
# quality 4.
demo_chop: build/chop/L1_break.wav
	@S=$$(mktemp -d) && ./tests/render_chop build/chop "$$S/chop.wav" - && ./tests/render_chop build/chop "$$S/chop_tour.wav" && \
	  for n in chop chop_tour; do \
	    mx=$$(ffmpeg -hide_banner -i "$$S/$$n.wav" -af volumedetect -f null - 2>&1 | sed -n 's/.*max_volume: \(-\{0,1\}[0-9.]*\) dB/\1/p'); \
	    gain=$$(echo "-1 - ($$mx)" | LC_ALL=C bc -l); \
	    ffmpeg -hide_banner -loglevel error -y -i "$$S/$$n.wav" -af "volume=$${gain}dB" -codec:a libmp3lame -q:a 4 -map_metadata -1 docs/audio/$$n.mp3; \
	  done && tools/make_peaks.sh

.PHONY: test_chop render_chop chop_starter chop_sheet demo_chop
