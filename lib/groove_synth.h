// groove_synth.h: the groove patch's 4-voice synth for chords, after the
// Juno and the Prophet: two band-limited oscillators (saw, triangle, pulse
// or sine, the LFO moving each one's shape: 2026-12-03), a sub an octave
// down, a 4-pole resonant low-pass with its own envelope and the LFO on its
// cutoff, an amp envelope, a lo-fi crusher and a Juno-style stereo chorus.
//
// Header-only, C++11, no libm, every struct a POD.
#ifndef GROOVE_SYNTH_H
#define GROOVE_SYNTH_H

#include <stdint.h>

#include "freak_dsp.h"

namespace freak {

const int kSynthVoices = 4;

// The waves (the Track < button steps through them) and what the LFO does
// to each one's shape at the "shape" levels (Track >: 0..3, mod = level/3):
//   saw       a second saw shifted by up to half a cycle (0 .. 1/2 mod):
//             the classic phasing; at half a cycle, the saw an octave up
//   triangle  its peak moved by up to +-0.42 cycle (symmetry: towards a saw)
//   pulse     its width from 1/2 down to 0.08 (PWM, as before)
//   sine      phase-modulated by itself, index 0 .. 2 mod (brightness)
enum { OSC_SAW, OSC_TRI, OSC_PULSE, OSC_SINE, NUM_OSC };
static const char *const kOscNames[NUM_OSC] = {"saw", "triangle", "pulse", "sine"};

// What the voices read, set by the controller once per block.
struct SynthParams {
    int osc;           // OSC_*
    float mod;         // 0..1: how far the LFO moves the wave's shape (see above)
    float detune;      // 0..1: oscillator B fades in over the first 1/8, then detunes up to 25 cents
    float cutoff_oct;  // cutoff = 20 Hz * 2^cutoff_oct (at note 60, before the envelope)
    float lfo_cut;     // octaves the LFO moves the cutoff, either way (LFO DEPTH)
    float reso;        // 0..1 -> ladder feedback 0..3.6 (4 self-oscillates)
    float env_amt;     // octaves the filter envelope opens, 0..6
    float f_a, f_d, f_s, f_r;  // filter envelope: s, s, level, s
    float a_a, a_d, a_s, a_r;  // amp envelope
    bool sub, velcut;
    float bend;        // semitones
    float vib;         // vibrato depth, semitones
    float lfo;         // shared LFO, -1..1 (the shapes, the cutoff, vibrato)
};

// PolyBLEP residual of a saw's falling step at phase 0: subtracted from the
// naive saw 2p - 1 it band-limits the discontinuity (as freak_voice.h).
// idt = 1/dt, precomputed per block.
inline float poly_blep(float p, float dt, float idt) {
    if (p < dt) { const float t = p * idt; return t + t - t * t - 1.0f; }
    if (p > 1.0f - dt) { const float t = (p - 1.0f) * idt; return t * t + t + t + 1.0f; }
    return 0.0f;
}
inline float blep_saw(float p, float dt, float idt) { return 2.0f * p - 1.0f - poly_blep(p, dt, idt); }
inline float wrap01(float p) { return p >= 1.0f ? p - 1.0f : p; }
// Pulse of width w in (0, 1) as the difference of two band-limited saws,
// saw(p) - saw(p - w): it is 2w - 2 for p < w and 2w after, so its mean is
// (2w - 2) w + 2w (1 - w) = 0, with no DC whatever the width.
inline float blep_pulse(float p, float w, float dt, float idt) {
    return blep_saw(p, dt, idt) - blep_saw(wrap01(p + 1.0f - w), dt, idt);
}
// 4-point BLAMP, as quartet_voice.h's q_blamp4 (whose header derives it):
// the residual of a unit slope change at t = 0, t in samples, support (-2, 2).
inline float g_blamp4(float t) {
    const float a = t < 0.0f ? -t : t;
    if (a < 1.0f) return 7.0f / 30.0f + a * (-0.5f + a * (1.0f / 3.0f + a * a * (-1.0f / 12.0f + a * (1.0f / 40.0f))));
    const float u = 2.0f - a, u2 = u * u;
    return u2 * u2 * u * (1.0f / 120.0f);
}
// The residuals of the corners at phase 0 within two samples, the one just
// passed and the next (as q_corner).
inline float g_corner(float p, float idt) {
    const float ta = p * idt, tb = (p - 1.0f) * idt;
    float r = 0.0f;
    if (ta < 2.0f) r += g_blamp4(ta);
    if (tb > -2.0f) r += g_blamp4(tb);
    return r;
}
// sin(2 pi p) for p in [0, 1): a parabola through its zeros and peaks, then
// the usual correction y + 0.225 (y|y| - y): error below 1.1e-3 of full scale.
inline float sin_cyc(float p) {
    const float x = p < 0.5f ? p : p - 1.0f;
    const float y = 8.0f * x - 16.0f * x * (x < 0.0f ? -x : x);
    return y + 0.225f * (y * (y < 0.0f ? -y : y) - y);
}

// The shape of one block's wave (the LFO is constant over a block).
struct OscShape {
    int osc;
    float pw;            // pulse width
    float shift;         // saw: the second saw's phase offset
    float w, iw, iw1, dw;  // triangle: peak phase, 2/w, 2/(1 - w), the corners' slope jump 2/(w(1 - w))
    float pm;            // sine: modulation index / (2 pi), in cycles
};
inline OscShape osc_shape(const SynthParams &sp, float dt_max) {
    OscShape s;
    s.osc = sp.osc;
    const float m = clampf(sp.mod, 0.0f, 1.0f), l = clampf(sp.lfo, -1.0f, 1.0f), u = 0.5f + 0.5f * l;
    s.pw = 0.5f - 0.42f * m * u;
    s.shift = 0.5f * m * u;
    // The triangle's corners stay over 2 samples apart (g_corner sees one at a time).
    const float lo = 3.0f * dt_max > 0.08f ? 3.0f * dt_max : 0.08f;
    s.w = clampf(0.5f + 0.42f * m * l, lo, 1.0f - lo);
    s.iw = 2.0f / s.w;
    s.iw1 = 2.0f / (1.0f - s.w);
    s.dw = 2.0f / (s.w * (1.0f - s.w));
    s.pm = 2.0f * m * u * (1.0f / 6.28318531f);
    return s;
}
// One block of the wave into x, the phase p advanced. One plain loop per
// wave, so that no loop carries a switch (and -O3 does not copy the voice's
// whole loop four times: SRAM1).
inline void osc_block(const OscShape &s, float &p, float dt, float idt, float *x) {
    float q = p;
    switch (s.osc) {
    case OSC_TRI:  // -1 at 0, +1 at w, back to -1 at 1; slope jumps +-dw at the corners
        for (int i = 0; i < kBlock; i++) {
            float r = q - s.w;
            if (r < 0.0f) r += 1.0f;
            const float naive = q < s.w ? -1.0f + q * s.iw : 1.0f - (q - s.w) * s.iw1;
            x[i] = naive + s.dw * dt * (g_corner(q, idt) - g_corner(r, idt));
            q = wrap01(q + dt);
        }
        break;
    case OSC_PULSE:
        for (int i = 0; i < kBlock; i++) { x[i] = blep_pulse(q, s.pw, dt, idt); q = wrap01(q + dt); }
        break;
    case OSC_SINE:
        for (int i = 0; i < kBlock; i++) {
            float r = q + s.pm * sin_cyc(q);
            if (r < 0.0f) r += 1.0f;
            else if (r >= 1.0f) r -= 1.0f;
            x[i] = sin_cyc(r);
            q = wrap01(q + dt);
        }
        break;
    default:  // saw, and a second one shifted when the shape asks for it
        if (s.shift > 0.0f)
            for (int i = 0; i < kBlock; i++) {
                x[i] = 0.5f * (blep_saw(q, dt, idt) + blep_saw(wrap01(q + s.shift), dt, idt));
                q = wrap01(q + dt);
            }
        else
            for (int i = 0; i < kBlock; i++) { x[i] = blep_saw(q, dt, idt); q = wrap01(q + dt); }
    }
    p = q;
}

struct SynthVoice {
    float pa, pb, ps;   // phases of oscillators A, B and the sub
    float s1, s2, s3, s4;  // ladder stage states
    Env amp, flt;
    uint8_t note;
    float vel;
    bool gate;
    uint32_t age;       // when it was struck (voice stealing)
    float gain_prev;

    void init() {
        pa = pb = ps = 0.0f;
        s1 = s2 = s3 = s4 = 0.0f;
        amp.init();
        flt.init();
        note = 60;
        vel = 0.0f;
        gate = false;
        age = 0;
        gain_prev = 0.0f;
    }
    bool idle() const { return amp.stage == Env::IDLE && !gate; }

    // Add one block to out (mono, nominally within +-0.5 per voice).
    //
    // Filter: a 4-pole ladder of trapezoidal one-poles (Zavalishin, "The Art
    // of VA Filter Design", ch. 5). A stage with state s and G = g/(1+g),
    // g = tan(pi fc/fs), gives y = G x + (1 - G) s. Four in a row from input
    // u give y4 = G^4 u + S with S = (1-G)(G^3 s1 + G^2 s2 + G s3 + s4), so
    // the feedback u = x - k y4 solves in closed form as
    // u = (x - k S) / (1 + k G^4): no unit delay in the loop. For k < 4 the
    // analog ladder is stable, and the trapezoidal (bilinear) map keeps it
    // so. u is soft-clipped, which bounds the resonance and adds drive.
    void render(const SynthParams &sp, float *out) {
        const float menv = flt.tick(gate, sp.f_a, sp.f_d, sp.f_s, sp.f_r, false);
        const float aenv = amp.tick(gate, sp.a_a, sp.a_d, sp.a_s, sp.a_r, false);
        if (amp.stage == Env::IDLE && aenv <= 0.0f && gain_prev <= 0.0f) return;

        const float semis = (float)note - 69.0f + sp.bend + sp.vib * sp.lfo;
        const float fa = 440.0f * fast_exp2(semis * (1.0f / 12.0f));
        const float cents = 25.0f * clampf(sp.detune, 0.0f, 1.0f);
        const float lb = clampf(8.0f * sp.detune, 0.0f, 1.0f);  // oscillator B level
        const float dta = clampf(fa / kSampleRate, 1e-5f, 0.45f);
        const float dtb = clampf(dta * fast_exp2(cents * (1.0f / 1200.0f)), 1e-5f, 0.45f);
        const float dts = 0.5f * dta;
        const float ia = 1.0f / dta, ib = 1.0f / dtb, is = 1.0f / dts;
        const OscShape shp = osc_shape(sp, dta > dtb ? dta : dtb);
        float xa[kBlock], xb[kBlock];
        osc_block(shp, pa, dta, ia, xa);
        if (lb > 0.0f) osc_block(shp, pb, dtb, ib, xb);
        const float sub = sp.sub ? 0.5f : 0.0f;
        const float norm = 0.45f / (1.0f + 0.6f * lb + sub);

        // Cutoff: base, envelope (scaled by velocity with VELO -> CUTOFF),
        // key tracking at half an octave per octave around note 60.
        const float amt = sp.env_amt * (sp.velcut ? 0.4f + 0.6f * vel : 1.0f);
        const float oct = sp.cutoff_oct + amt * menv + sp.lfo_cut * sp.lfo + 0.5f * ((float)note - 60.0f) / 12.0f;
        const float fc = clampf(20.0f * fast_exp2(oct), 20.0f, 0.45f * kSampleRate);
        const float g = fast_tan_pi(fc / kSampleRate);
        const float G = g / (1.0f + g);
        const float G2 = G * G, G3 = G2 * G, G4 = G2 * G2, H = 1.0f - G;
        const float k = 3.6f * clampf(sp.reso, 0.0f, 1.0f);
        const float ik = 1.0f / (1.0f + k * G4);
        const float comp = 1.0f + 0.5f * k;  // part of the pass-band loss 1/(1+k) back

        const float gain = aenv * (0.3f + 0.7f * vel) * 0.5f;  // the sum is soft-clipped (groove_synth_block)
        const float step = (gain - gain_prev) * (1.0f / kBlock);
        float gg = gain_prev;
        for (int i = 0; i < kBlock; i++) {
            float x = xa[i];
            if (lb > 0.0f) x += lb * xb[i];
            if (sub > 0.0f) x += sub * blep_pulse(ps, 0.5f, dts, is);
            x *= norm;
            ps = wrap01(ps + dts);

            const float S = H * (G3 * s1 + G2 * s2 + G * s3 + s4);
            const float u = soft_clip((x - k * S) * ik);
            float v = (u - s1) * G; const float y1 = v + s1; s1 = y1 + v;
            v = (y1 - s2) * G; const float y2 = v + s2; s2 = y2 + v;
            v = (y2 - s3) * G; const float y3 = v + s3; s3 = y3 + v;
            v = (y3 - s4) * G; const float y4 = v + s4; s4 = y4 + v;
            gg += step;
            out[i] += gg * comp * y4;
        }
        gain_prev = gain;
    }
};

struct Synth {
    SynthVoice v[kSynthVoices];
    uint32_t clock;
    float crush_ph, crush_y;  // the crusher's hold phase and held sample
    // groove_synth_block's state (groove_ctl.h): the parameters the voices
    // play (the bus's, held during a switch's dip), the chorus mode they go
    // through, the chords' level and the dip at the last block's end, the
    // blocks spent at the bottom of a dip.
    SynthParams cur;
    int cur_chorus, hold, dipn;  // dipn: the dip, 0 (silent) .. kDipBlocks (full)
    float gain_s;
    bool primed;

    void init() {
        for (int i = 0; i < kSynthVoices; i++) v[i].init();
        clock = 0;
        crush_ph = crush_y = 0.0f;
        primed = false;
    }
    // CRUSH (fader 8, 0..1; 2026-12-03, in place of DECAY): the chords held
    // at a lower rate (each sample kept for 1 .. 22.6 samples: 48 down to
    // 2.1 kHz, aliasing on purpose) and rounded to fewer levels (15 bits down
    // to 4). 0 leaves them as they are.
    void crush(float c, float *x) {
        if (c <= 0.0f) return;
        const float rate = fast_exp2(-4.5f * c), iq = fast_exp2(15.0f - 11.0f * c), q = 1.0f / iq;
        float ph = crush_ph, y = crush_y;
        for (int i = 0; i < kBlock; i++) {
            ph += rate;
            if (ph >= 1.0f) {
                ph -= 1.0f;
                const float t = x[i] * iq;
                y = (float)(int)(t + (t >= 0.0f ? 0.5f : -0.5f)) * q;
            }
            x[i] = y;
        }
        crush_ph = ph;
        crush_y = y;
    }
    // A note: the voice already on that note, else an idle one, else the
    // oldest released one, else the oldest of all.
    int pick_voice(int note) const {
        for (int i = 0; i < kSynthVoices; i++) if (!v[i].idle() && v[i].note == note) return i;
        for (int i = 0; i < kSynthVoices; i++) if (v[i].idle()) return i;
        int pick = -1;
        for (int i = 0; i < kSynthVoices; i++)
            if (!v[i].gate && (pick < 0 || v[i].age < v[pick].age)) pick = i;
        if (pick >= 0) return pick;
        pick = 0;
        for (int i = 1; i < kSynthVoices; i++) if (v[i].age < v[pick].age) pick = i;
        return pick;
    }
    void note_on(int note, int vel127) {
        SynthVoice &s = v[pick_voice(note)];
        s.note = (uint8_t)note;
        s.vel = (float)vel127 * (1.0f / 127.0f);
        s.gate = true;
        s.age = ++clock;
        // The envelopes start on a rising gate. If they already saw the
        // gate high (the same note again, or a held voice stolen), restart
        // them here.
        if (s.amp.gate) { s.amp.stage = Env::ATTACK; s.flt.stage = Env::ATTACK; }
    }
    void note_off(int note) {
        for (int i = 0; i < kSynthVoices; i++) if (v[i].note == note) v[i].gate = false;
    }
    void all_off() {
        for (int i = 0; i < kSynthVoices; i++) v[i].gate = false;
    }
    void render(const SynthParams &sp, float *out) {
        for (int i = 0; i < kBlock; i++) out[i] = 0.0f;
        for (int i = 0; i < kSynthVoices; i++) v[i].render(sp, out);
    }
};

// Juno-style chorus: a short delay swept by a triangle LFO, read twice in
// opposite phase for left and right, mixed with the dry signal. Modes after
// the Juno-60: I (0.5 Hz) and II (0.8 Hz), sweeping 1.7..5.3 ms; I+II a fast
// shallow vibrato (9.75 Hz).
const int kChorusLen = 512;  // 10.7 ms
struct Chorus {
    float buf[kChorusLen];
    int w;
    float phase;
    void init() { for (int i = 0; i < kChorusLen; i++) buf[i] = 0.0f; w = 0; phase = 0.0f; }
    // d samples ago, 1 <= d <= kChorusLen - 2 (N = kChorusLen; the modes
    // read 81.6 .. 254.4). With w in [0, N - 1], rp = w - d rounds into
    // [-(N - 2), N - 2]; a negative rp plus N rounds into [2, N], and to N
    // itself when -rp is under half an ulp of N (2026-12-05: w = 100,
    // d = 100.00001f read buf[512], past the array, once in about ten
    // minutes of play). So i = (int)rp is in [0, N], f = rp - i is exact
    // (Sterbenz) and in [0, 1), and f = 0 when i = N. The masks (N a power
    // of two) keep both indices in [0, N - 1] for any i, and map i = N to 0,
    // the same point of the circle.
    float read(float d) {
        static_assert((kChorusLen & (kChorusLen - 1)) == 0, "the masks need a power of two");
        float rp = (float)w - d;
        if (rp < 0.0f) rp += (float)kChorusLen;
        const int i = (int)rp;
        const float f = rp - (float)i;
        const int i0 = i & (kChorusLen - 1), j = (i + 1) & (kChorusLen - 1);
        return buf[i0] + f * (buf[j] - buf[i0]);
    }
    void process(int mode, const float *in, float *l, float *r) {
        if (mode <= 0) {  // off; the line keeps filling, so a switch to on reads the last 10 ms, never stale samples
            for (int i = 0; i < kBlock; i++) {
                l[i] = r[i] = in[i];
                buf[w] = in[i];
                if (++w >= kChorusLen) w = 0;
            }
            return;
        }
        const float rate = mode == 1 ? 0.513f : mode == 2 ? 0.863f : 9.75f;
        const float centre = (mode == 3 ? 3.3f : 3.5f) * 0.001f * kSampleRate;
        const float depth = (mode == 3 ? 0.3f : 1.8f) * 0.001f * kSampleRate;
        const float dp = rate / kSampleRate;
        for (int i = 0; i < kBlock; i++) {
            buf[w] = in[i];
            const float tri = 4.0f * absf(phase - 0.5f) - 1.0f;
            const float wl = read(centre + depth * tri), wr = read(centre - depth * tri);
            l[i] = 0.7f * (in[i] + wl);
            r[i] = 0.7f * (in[i] + wr);
            phase += dp;
            if (phase >= 1.0f) phase -= 1.0f;
            if (++w >= kChorusLen) w = 0;
        }
    }
};

}  // namespace freak

#endif
