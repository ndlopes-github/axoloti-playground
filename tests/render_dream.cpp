// Host renderer for the dream patch as it plays: the same controller,
// generator and engine as the board (lib/dream_ctl.h, lib/dream_gen.h,
// lib/dream_voice.h; the code of objects/dream_voices.axo), then the patch's
// stereo delay (fx_delay_st's code: freak::Delay, 1.6 s lines) and reverb
// (fx_reverb's: the Elements reverb from the firmware tree, 32768 words).
// Unlike the other demos this one is not dry: a generative patch is mostly
// its tails. One stereo WAV:
//   make render_dream && ./tests/render_dream out.wav
// Every preset in turn, 10.5 s each, one continuous performance (a preset
// change lets the old notes ring out, as on the board): at 0.2 s a C minor 7
// chord (48 51 55 58) is touched for 0.5 s (KEYS at SET + PLAY: it sounds
// once and becomes the harmony), at 5.4 s F minor 7 (53 56 60 63); the
// generator plays the rest. 4 s of tail at the end. Printed per preset:
// the notes struck, peak and rms after the effects.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <initializer_list>
#include <vector>

#include "../lib/dream_ctl.h"
#include "elements/dsp/fx/reverb.h"

using namespace freak;

static void write_wav2(const char *path, const std::vector<float> &l, const std::vector<float> &r) {
    FILE *f = std::fopen(path, "wb");
    if (!f) { std::perror(path); std::exit(1); }
    const uint32_t n = (uint32_t)l.size(), rate = (uint32_t)kSampleRate, bytes = n * 4;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32(rate); u32(rate * 4); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    for (uint32_t i = 0; i < n; i++)
        for (float s : {l[i], r[i]}) {
            const float c = s > 1.0f ? 1.0f : s < -1.0f ? -1.0f : s;
            u16((uint16_t)(int16_t)std::lrint(c * 32767.0f));
        }
    std::fclose(f);
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "dream.wav";
    static DreamCtl c;
    static DreamEngine e;
    static Delay dl, dr;
    static float bufl[76800], bufr[76800];
    static uint16_t rbuf[32768];
    static elements::Reverb reverb;
    c.init();
    e.init();
    dl.init(bufl, 76800);
    dr.init(bufr, 76800);
    reverb.Init(rbuf);
    float wet = 0.0f;
    float amt_s = -1.0f, amt_c = 0.0f, time_s = 0, diff_s = 0, lp_s = 0;  // fx_reverb's smoothed parameters
    struct Ev { float t; uint8_t s, n, v; };
    std::vector<Ev> phrase;
    const uint8_t c1[4] = {48, 51, 55, 58}, c2[4] = {53, 56, 60, 63};
    for (int i = 0; i < 4; i++) {
        phrase.push_back({0.2f, 0x90, c1[i], 80});
        phrase.push_back({0.7f, 0x80, c1[i], 0});
        phrase.push_back({5.4f, 0x90, c2[i], 76});
        phrase.push_back({5.9f, 0x80, c2[i], 0});
    }
    std::sort(phrase.begin(), phrase.end(), [](const Ev &a, const Ev &b) { return a.t < b.t || (a.t == b.t && a.s < b.s); });
    const long per = (long)(10.5f * kControlRate), tail = (long)(4.0f * kControlRate);
    std::vector<float> L, R;
    float bl[kBlock], br[kBlock];
    for (int p = 0; p <= kNumDPresets; p++) {
        const bool last = p == kNumDPresets;
        if (!last) c.apply_preset(p);
        else c.paused = true;  // the tail: no new notes
        const size_t from = L.size();
        const uint32_t s0 = c.gen.strikes;
        size_t next = 0;
        for (long b = 0; b < (last ? tail : per); b++) {
            const float t = (float)b / kControlRate;
            while (!last && next < phrase.size() && phrase[next].t <= t) {
                c.midi(phrase[next].s, phrase[next].n, phrase[next].v);
                next++;
            }
            c.tick();
            e.render(dbus(), bl, br);
            // fx_delay_st
            const Bus &bb = bus();
            const float d = bb.delay_t * kSampleRate;
            for (int i = 0; i < kBlock; i++) {
                wet += 0.002f * (bb.delay_mix - wet);
                const float xl = clampf(bl[i], -1.0f, 1.0f), xr = clampf(br[i], -1.0f, 1.0f);
                const float yl = dl.process(bb.delay_on ? xl : 0.0f, d, bb.delay_fb);
                const float yr = dr.process(bb.delay_on ? xr : 0.0f, d, bb.delay_fb);
                bl[i] = xl + wet * yl;
                br[i] = xr + wet * yr;
            }
            // fx_reverb
            if (amt_s < 0.0f) { amt_s = amt_c = bb.rev_amount; time_s = bb.rev_time; diff_s = bb.rev_diff; lp_s = bb.rev_lp; }
            amt_s += 0.2f * (bb.rev_amount - amt_s);
            time_s += 0.2f * (bb.rev_time - time_s);
            diff_s += 0.2f * (bb.rev_diff - diff_s);
            lp_s += 0.2f * (bb.rev_lp - lp_s);
            reverb.set_amount(1.0f);
            float dryl[kBlock], dryr[kBlock];
            for (int i = 0; i < kBlock; i++) { dryl[i] = bl[i]; dryr[i] = br[i]; }
            reverb.set_input_gain(0.5f);
            reverb.set_time(time_s);
            reverb.set_diffusion(diff_s);
            reverb.set_lp(lp_s);
            reverb.Process(bl, br, kBlock);
            const float da = (amt_s - amt_c) * (1.0f / kBlock);
            for (int i = 0; i < kBlock; i++) {
                amt_c += da;
                bl[i] = dryl[i] + (bl[i] - dryl[i]) * amt_c;
                br[i] = dryr[i] + (br[i] - dryr[i]) * amt_c;
            }
            for (int i = 0; i < kBlock; i++) { L.push_back(bl[i]); R.push_back(br[i]); }
        }
        double s2 = 0;
        float pk = 0;
        for (size_t i = from; i < L.size(); i++) {
            s2 += 0.5 * (L[i] * L[i] + R[i] * R[i]);
            pk = std::max(pk, std::max(std::fabs(L[i]), std::fabs(R[i])));
        }
        std::printf("%-17s %3u notes, peak %.3f rms %.3f\n", last ? "tail" : kDPresets[p].name, c.gen.strikes - s0, pk,
                    std::sqrt(s2 / (double)(L.size() - from)));
    }
    write_wav2(path, L, R);
    std::printf("%s: %.1f s\n", path, L.size() / kSampleRate);
    return 0;
}
