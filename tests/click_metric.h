// click_metric.h: the click measure the tests use (2026-12-05, after Nuno
// heard clicks in the newest patches). A click is an isolated spike of the
// second difference d2[n] = x[n] - 2 x[n-1] + x[n-2]: a sample whose |d2| is
// the largest within +-1 ms and exceeds the largest |d2| elsewhere in the
// 20 ms around it (outside +-1 ms) by the returned ratio. A bright periodic
// waveform repeats its edges inside 20 ms, so it scores near 1; a step or an
// isolated impulse scores far above (the clicks found: 20 to 1600). Samples
// whose |d2| is below floor_ are ignored (silence, soft detail).
//   click_ratio(x, n, from, to): the worst ratio for spikes in [from, to).
// Heuristic, not a proof: the tests use it on scenes built around the event
// that clicked (a preset change, a switch, a key), with a margin.
#ifndef CLICK_METRIC_H
#define CLICK_METRIC_H

#include <cmath>
#include <cstddef>
#include <vector>

inline double click_ratio(const float *x, size_t n, size_t from, size_t to, float floor_ = 0.01f) {
    const size_t W = 960, E = 48;  // 20 ms, 1 ms at 48 kHz
    std::vector<float> d(n, 0.0f);
    for (size_t i = 2; i < n; i++) d[i] = std::fabs(x[i] - 2.0f * x[i - 1] + x[i - 2]);
    double worst = 0.0;
    if (from < W) from = W;
    if (to + W > n) to = n > W ? n - W : 0;
    for (size_t i = from; i < to; i++) {
        if (d[i] < floor_) continue;
        bool peak = true;
        for (size_t j = i - E; j <= i + E; j++)
            if (d[j] > d[i]) { peak = false; break; }
        if (!peak) continue;
        float mx = 1e-6f;
        for (size_t j = i - W; j < i + W; j++)
            if ((j + E < i || j > i + E) && d[j] > mx) mx = d[j];
        const double r = d[i] / mx;
        if (r > worst) worst = r;
    }
    return worst;
}

#endif
