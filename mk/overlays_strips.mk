# The overlays as label strips (Nuno, 2026-12-05; the panels, docs/overlays.pdf,
# stay): print at actual size, cut out. Both read docs/overlay_labels.tex.
# The strips' build fails on an overfull box or on a strip taller than the
# free room estimated for its place ("Package strips Warning" in the log).
overlays: docs/overlays_strips.pdf
docs/overlays.pdf: docs/overlay_labels.tex
docs/overlays_strips.pdf: docs/overlays_strips.tex docs/overlay_labels.tex docs/overlays.tex
	cd docs && latexmk -pdf -interaction=nonstopmode -halt-on-error overlays_strips.tex >/dev/null && \
	  { ../tools/check_overfull.sh overlays_strips.log && ! grep -A1 'Package strips Warning' overlays_strips.log || \
	    { rm -f overlays_strips.pdf; exit 1; }; } && \
	  latexmk -c overlays_strips.tex >/dev/null
