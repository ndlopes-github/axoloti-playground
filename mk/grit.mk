# grit: a dirty drum-and-bass box (Nuno, 2026-12-16), switcher slot 15. Its
# sheet is in the Makefile's SHEETS, so in the binder. Included by the Makefile.
#   make test_grit      host tests (the engine includes Elements' reverb: -DTEST
#                       and the firmware's paths, as dream's renderer)
#   make render_grit    host renders: tests/render_grit <dir> (presets, tour)
#   make grit_sheet     docs/grit_cheatsheet.pdf and docs/grit_cheatsheet_ipad.pdf
#   make grit_kit       objects/kit_grit/ from the pinned CC0 source (network)

GRIT_DEPS = lib/grit_ctl.h lib/grit_seq.h lib/grit_voice.h lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h \
  lib/patch_pads.h lib/freak_dsp.h lib/quartet_voice.h lib/ladder_nl.h lib/grains.h tests/grit_ref.h tests/click_metric.h

NEW_TESTS += test_grit

tests/run_grit: tests/test_grit.cpp $(GRIT_DEPS)
	$(CXX) $(CXXFLAGS) -DTEST -I$(FW) -I$(FW)/mutable_instruments -o $@ $<

test_grit: tests/run_grit
	./tests/run_grit

render_grit: tests/render_grit
tests/render_grit: tests/render_grit.cpp $(GRIT_DEPS) lib/grains_bank.h
	$(CXX) -std=c++11 -O1 -g -fsanitize=address -w -DTEST -I$(FW) -I$(FW)/mutable_instruments -o $@ $<

grit_sheet: docs/grit_cheatsheet.pdf docs/grit_cheatsheet_ipad.pdf

docs/grit_cheatsheet.pdf: docs/grit_cheatsheet.tex docs/sheet_layout.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error grit_cheatsheet.tex >/dev/null && latexmk -c grit_cheatsheet.tex >/dev/null

docs/grit_cheatsheet_ipad.pdf: docs/grit_cheatsheet.tex docs/sheet_layout.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error -usepretex='\def\ipad{}' -jobname=grit_cheatsheet_ipad grit_cheatsheet.tex >/dev/null && \
	  { ../tools/check_overfull.sh grit_cheatsheet_ipad.log || { rm -f grit_cheatsheet_ipad.pdf; exit 1; }; } && \
	  latexmk -c -jobname=grit_cheatsheet_ipad grit_cheatsheet.tex >/dev/null

grit_kit:
	tools/make_kit.sh objects/kit_grit grit

.PHONY: test_grit render_grit grit_sheet grit_kit
