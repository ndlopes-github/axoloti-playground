# chop: a loop sculpted on the keys (Nuno, 2026-12-28), meant for switcher slot
# 16. First step: the engine and the key layout, on the host only (no patch yet).
#   make test_chop      host tests
#   make render_chop    tests/render_chop <samples dir> <out.wav>: a performance
#                       played through the controller. The samples are private
#                       and stay outside the repo, and so do the renders.

CHOP_DEPS = lib/chop_ctl.h lib/chop_engine.h lib/freak_dsp.h lib/grains.h tests/click_metric.h

NEW_TESTS += test_chop

tests/run_chop: tests/test_chop.cpp $(CHOP_DEPS)
	$(CXX) $(CXXFLAGS) -o $@ $<

test_chop: tests/run_chop
	./tests/run_chop

render_chop: tests/render_chop
tests/render_chop: tests/render_chop.cpp $(CHOP_DEPS) lib/wav.h
	$(CXX) -std=c++11 -O1 -g -fsanitize=address,undefined -w -o $@ $<

.PHONY: test_chop render_chop
