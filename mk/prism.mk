# prism: spectral sculpture (Nuno, 2026-12-05: "think of 3 more patches to
# complete it, be wild regarding sound sculpture"). It left the switcher and the
# binder on 2026-12-05 ("almost all noise", Nuno; its slot went to colony); kept
# buildable here, standalone. Included by the Makefile.
#   make test_prism       host tests
#   make render_prism     host render of the eight presets (tests/render_prism out.wav)
#   make prism_sheet      docs/prism_cheatsheet.pdf and docs/prism_cheatsheet_ipad.pdf
#   make demo_prism       docs/audio/prism.mp3 (ffmpeg, bc)

PRISM_DEPS = lib/prism_ctl.h lib/prism_engine.h lib/prism_fft.h lib/launchkey_ctl.h lib/preset_store.h tests/preset_test.h lib/patch_pads.h lib/freak_dsp.h

NEW_TESTS += test_prism

tests/run_prism: tests/test_prism.cpp $(PRISM_DEPS)
	$(CXX) $(CXXFLAGS) -o $@ $<

test_prism: tests/run_prism
	./tests/run_prism

# The render is dry (no delay, no reverb), as the other demos.
render_prism: tests/render_prism
tests/render_prism: tests/render_prism.cpp $(PRISM_DEPS)
	$(CXX) $(CXXFLAGS) -o $@ $<

# The sheet: A4 landscape and the iPad page.
prism_sheet: docs/prism_cheatsheet.pdf docs/prism_cheatsheet_ipad.pdf

docs/prism_cheatsheet.pdf: docs/prism_cheatsheet.tex docs/sheet_layout.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error prism_cheatsheet.tex >/dev/null && latexmk -c prism_cheatsheet.tex >/dev/null

docs/prism_cheatsheet_ipad.pdf: docs/prism_cheatsheet.tex docs/sheet_layout.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error -usepretex='\def\ipad{}' -jobname=prism_cheatsheet_ipad prism_cheatsheet.tex >/dev/null && \
	  { ../tools/check_overfull.sh prism_cheatsheet_ipad.log || { rm -f prism_cheatsheet_ipad.pdf; exit 1; }; } && \
	  latexmk -c -jobname=prism_cheatsheet_ipad prism_cheatsheet.tex >/dev/null

# The demo, as tools/make_demos.sh makes the others: normalised to a -1 dBFS
# peak, LAME VBR quality 4.
demo_prism: tests/render_prism
	@S=$$(mktemp -d) && trap 'rm -rf "$$S"' EXIT && \
	  ./tests/render_prism "$$S/prism.wav" && \
	  mx=$$(ffmpeg -hide_banner -i "$$S/prism.wav" -af volumedetect -f null - 2>&1 | sed -n 's/.*max_volume: \(-\{0,1\}[0-9.]*\) dB/\1/p') && \
	  gain=$$(echo "-1 - ($$mx)" | LC_ALL=C bc -l) && \
	  ffmpeg -hide_banner -loglevel error -y -i "$$S/prism.wav" -af "volume=$${gain}dB" -codec:a libmp3lame -q:a 4 -map_metadata -1 docs/audio/prism.mp3 && \
	  echo "docs/audio/prism.mp3: peak $$mx dB, gain $$gain dB"

.PHONY: test_prism render_prism prism_sheet demo_prism
