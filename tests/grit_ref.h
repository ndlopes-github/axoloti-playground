// tests/grit_ref.h: frozen copies of grit's voices (lib/grit_voice.h) as of
// 2026-12-17, before the board's cycle cuts: test_grit compares the
// optimised renders with them sample for sample (bit-identical).
//   GritBassRef: the per-sample oscillator switch, q_saw / q_pulse / q_tanh
//   and the "p -= 1 if p >= 1" wraps; with the silent pause and the sub's
//   snap to 0 copied in (changes of behaviour, tested on their own).
//   GritDrumsRef: one interpolating loop for every voice, the fade test
//   per sample.
//   ref_publish: the controller's bus, every value every tick (no cache).
#ifndef GRIT_REF_H
#define GRIT_REF_H
#include "../lib/grit_ctl.h"
namespace ref {
using namespace freak;
struct GritBassRef {
    float p1, p2, ps;
    float pitch, target;
    bool gate;
    float amp, envf, acc_pulse, acc_s;
    float acc_gain;
    GRamp accr, gainr, subr;  // gains that multiply the signal: ramped
    GRamp2 kr, compr, drr, dnr;  // the resonance, its level compensation, the drive and its: two poles (see GRamp2)
    float env_s, acc_os, lfo_s;  // the cutoff's depths, smoothed (tau 5 ms)
    Ladder4 lad;
    float G;
    int wave, wave_old;
    float xf;
    float cut_s;
    bool primed;

    void init() {
        p1 = p2 = ps = 0.0f;
        pitch = target = 36.0f;
        gate = false;
        amp = envf = acc_pulse = acc_s = 0.0f;
        acc_gain = 1.0f;
        accr.init();
        gainr.init();
        subr.init(); kr.init(); compr.init(); drr.init(); dnr.init();
        env_s = acc_os = lfo_s = 0.0f;
        lad.init();
        G = 0.5f;
        wave = wave_old = GW_SAW;
        xf = 1.0f;
        cut_s = 0.0f;
        primed = false;
    }
    void event(const GNote &e, const GritParams &P) {
        if (e.type == GN_OFF) { gate = false; return; }
        target = (float)e.note;
        acc_gain = 1.0f + 0.7f * P.accent * (float)e.accent;
        if (e.accent) acc_pulse = 1.0f;
        if (amp < 0.02f) { accr.cur = acc_gain; accr.step = 0.0f; }
        if (e.type == GN_ON || !gate) {
            pitch = target;
            envf = 1.0f;
        }
        gate = true;
    }
    float osc(int w, float idt, float idt2) {
        switch (w) {
        case GW_SQUARE: return q_pulse(p1, 0.5f, idt);
        case GW_SINE: return g_sin01(p1);
        case GW_REESE: return 0.5f * (q_saw(p1, idt) + q_saw(p2, idt2));
        default: return q_saw(p1, idt);
        }
    }
    void render(const GritParams &P, const GBlock &blk, float *out) {
        if (P.wave != wave && P.wave >= 0 && P.wave < NUM_GWAVES) {
            wave_old = xf < 1.0f ? wave_old : wave;
            wave = P.wave;
            xf = 0.0f;
        }
        const float cg = P.glide_s > 0.0f ? one_pole_coef(P.glide_s, kControlRate, kLog2_100) : 1.0f;
        pitch += cg * (target - pitch);
        envf -= envf * one_pole_coef(P.decay_s, kControlRate, kLog2_E);
        acc_pulse -= acc_pulse * one_pole_coef(kGAccTau, kControlRate, kLog2_E);
        acc_s += one_pole_coef(kGAccLag, kControlRate, kLog2_E) * (acc_pulse - acc_s);
        const float k_t = kGResMax * clampf(P.res, 0.0f, 1.0f);
        if (!primed) {
            cut_s = P.cut_oct; env_s = P.env_oct; acc_os = P.acc_oct; lfo_s = P.lfo_oct;
            primed = true;
        }
        cut_s += kGSlew * (P.cut_oct - cut_s);
        env_s += kGSlew * (P.env_oct - env_s);
        acc_os += kGSlew * (P.acc_oct - acc_os);
        lfo_s += kGSlew * (P.lfo_oct - lfo_s);
        const float lfo = g_sin01(P.lfo_ph < 0.0f ? 0.0f : P.lfo_ph);
        const float oct = cut_s + env_s * envf + acc_os * acc_s + lfo_s * lfo;
        const float G1 = q_G(kGBassCutLo * fast_exp2(clampf(oct, -1.0f, 9.5f)));
        const float dG = (G1 - G) * (1.0f / kBlock);
        kr.block(k_t);  // k moves per sample: Ladder4's output depends on k at once (zero-delay feedback), so a k step per block stepped it
        const float ilim = 1.0f / lad.lim;
        compr.block(1.0f + 0.3f * k_t);
        const float f = 440.0f * fast_exp2((pitch + P.bend_st - 69.0f) * (1.0f / 12.0f));
        const float dt = clampf(f / kSampleRate, 1e-6f, kQMaxDt);
        const bool reese = wave == GW_REESE || (xf < 1.0f && wave_old == GW_REESE);
        const float dt1 = reese ? dt * (1.0f - kGReese) : dt;
        const float dt2 = clampf(dt * (1.0f + kGReese), 1e-6f, kQMaxDt);
        const float dts = 0.5f * dt;
        const float idt1 = 1.0f / dt1, idt2 = 1.0f / dt2, idts = 1.0f / dts;
        subr.block(clampf(P.sub, 0.0f, 1.0f));
        subr.idle(clampf(P.sub, 0.0f, 1.0f));  // (copied from the new code: the snap)
        const float drive = clampf(P.drive, 0.0f, 1.0f), dr_t = 1.0f + 9.0f * drive * drive;
        drr.block(dr_t);
        dnr.block(1.0f / fast_sqrt(dr_t));
        accr.block(acc_gain);
        gainr.block(P.bass_gain);
        if (!gate && blk.nnotes == 0 && amp < 1e-5f) {  // the silent pause (copied from the new code)
            amp = 0.0f;
            for (int i = 0; i < kBlock; i++) out[i] = 0.0f;
            G = G1;
            accr.end(); gainr.end(); subr.end(); kr.end(); compr.end(); drr.end(); dnr.end();
            return;
        }
        int e = 0;
        float g = G;
        for (int i = 0; i < kBlock; i++) {
            while (e < blk.nnotes && blk.note[e].off <= i) event(blk.note[e++], P);
            float x = osc(wave, idt1, idt2);
            if (xf < 1.0f) {
                x = xf * x + (1.0f - xf) * osc(wave_old, idt1, idt2);
                xf += kGWaveXf;
                if (xf > 1.0f) xf = 1.0f;
            }
            x += subr.at(i) * q_pulse(ps, 0.5f, idts);
            g += dG;
            { const float kk = kr.at(i); lad.k = kk; lad.kl = kk * ilim; }  // set_k(kk) without its division (kk >= 0: a smoothing of k_t >= 0)
            float y = lad.process(kGBassLvl * compr.at(i) * x, g);
            y = q_tanh(drr.at(i) * y) * dnr.at(i);
            amp += (gate ? kGAmpA : kGAmpR) * ((gate ? 1.0f : 0.0f) - amp);
            out[i] = y * amp * accr.at(i) * gainr.at(i);
            p1 += dt1;
            if (p1 >= 1.0f) p1 -= 1.0f;
            p2 += dt2;
            if (p2 >= 1.0f) p2 -= 1.0f;
            ps += dts;
            if (ps >= 1.0f) ps -= 1.0f;
        }
        while (e < blk.nnotes) event(blk.note[e++], P);
        G = G1;
        accr.end();
        gainr.end();
        subr.end(); kr.end(); compr.end(); drr.end(); dnr.end();
    }
};
struct GritDrumsRef {
    GDVoice v[2 * kGPads];  // pad p, and its fade slot p + 16
    float buf[NUM_GGROUPS][2][kBlock];
    void init() {
        for (int i = 0; i < 2 * kGPads; i++) v[i].on = false;
    }
    // Move the pad's playing voice to its fade slot, fading over n samples.
    void fade(int p, int n) {
        GDVoice &a = v[p];
        if (!a.on) return;
        GDVoice &f = v[p + kGPads];
        f = a;
        if (f.lin == 0.0f) f.lin = 1.0f / (float)n;
        a.on = false;
    }
    void trigger(const GritKit &k, int pad, int vel, int off, float tune, float dk) {
        if (pad < 0 || pad >= kGPads || !k.ok[pad]) return;
        const GrainSource s = k.src[pad];
        if (s.len < 2) return;
        fade(pad, kGFadeN);
        if (g_chokes_ohat(pad)) fade(GP_OHAT, kGChokeN);
        GDVoice &d = v[pad];
        d.data = s.data;
        d.len = s.len;
        d.pos = 0;
        d.frac = 0;
        const float r = clampf(tune * (s.ratio > 0.0f ? s.ratio : 1.0f), 0.25f, 4.0f);
        d.inc = (uint32_t)(r * 65536.0f);
        const float g = g_vel_gain(vel) * (1.0f / 32768.0f);
        const float ang = 0.25f * kPi * (kGPadInfo[pad].pan + 1.0f);  // equal power
        d.gl = g * g_sin01(0.25f - ang * (1.0f / (2.0f * kPi)));  // cos(ang)
        d.gr = g * g_sin01(ang * (1.0f / (2.0f * kPi)));          // sin(ang)
        d.env = 1.0f;
        d.dk = dk;
        d.lin = 0.0f;
        d.wait = off;
        d.group = kGPadInfo[pad].group;
        d.on = true;
    }
    // The voices into the group buffers (overwritten).
    void render() {
        for (int g = 0; g < NUM_GGROUPS; g++)
            for (int c = 0; c < 2; c++)
                for (int i = 0; i < kBlock; i++) buf[g][c][i] = 0.0f;
        for (int n = 0; n < 2 * kGPads; n++) {
            GDVoice &d = v[n];
            if (!d.on) continue;
            float *L = buf[d.group][0], *R = buf[d.group][1];
            const int16_t *src = d.data;
            int32_t pos = d.pos;
            uint32_t frac = d.frac;
            const uint32_t inc = d.inc;
            float env = d.env, fg = 1.0f;
            const float dk = d.dk, lin = d.lin, gl = d.gl, gr = d.gr;
            const int32_t len = d.len;
            int i0 = d.wait;
            d.wait = 0;
            bool live = true;
            for (int i = i0; i < kBlock; i++) {
                if (pos + 1 >= len) { live = false; break; }
                const float a = (float)src[pos], b = (float)src[pos + 1];
                const float x = (a + (b - a) * (float)(frac & 0xFFFFu) * (1.0f / 65536.0f)) * env * fg;
                L[i] += gl * x;
                R[i] += gr * x;
                env *= dk;
                if (lin != 0.0f) fg = fg > lin ? fg - lin : 0.0f;  // a fade stops at 0, never past it
                frac += inc;
                pos += (int32_t)(frac >> 16);
                frac &= 0xFFFFu;
            }
            // the end of a fade or a decay: checked once a block
            if (lin != 0.0f) {
                d.env = env * fg;
                d.lin = fg > 0.0f ? lin / fg : lin;  // the same fall per sample, relative to the new env
                if (fg <= 0.0f) live = false;
            } else {
                d.env = env;
            }
            if (env < 1e-4f) live = false;
            d.pos = pos;
            d.frac = frac;
            d.on = live;
        }
    }
};

// GritCtl::publish (lib/grit_ctl.h) as of 2026-12-17, before its cache: every
// value from the controller's state, every tick, into P; lfo_ph is the
// reference's own copy of the stopped LFO's phase.
inline void ref_publish(const GritCtl &c, GritParams &P, float &lfo_ph) {
    const float kt = g_tune(c.knob[GPG_GRIT][GT_KITTUNE]);
    const float kdk = g_decay_dk(c.eff(GPG_DRUMS, GD_DECAY));
    const float ktune = g_tune(c.eff(GPG_DRUMS, GD_KICKTUNE)), stune = g_tune(c.eff(GPG_DRUMS, GD_SNARETUNE));
    const float kdec = g_decay_dk(c.eff(GPG_DRUMS, GD_KICKDECAY)), sdec = g_decay_dk(c.eff(GPG_DRUMS, GD_SNAREDECAY));
    const float hdec = g_decay_dk(c.eff(GPG_DRUMS, GD_HATDECAY));
    for (int p = 0; p < kGPads; p++) {
        const int g = kGPadInfo[p].group;
        P.tune[p] = kt * (g == GG_KICK ? ktune : (g == GG_SNARE ? stune : 1.0f));
        P.dk[p] = kdk * (g == GG_KICK ? kdec : (g == GG_SNARE ? sdec : (g == GG_HATS ? hdec : 1.0f)));
    }
    for (int g = 0; g < NUM_GGROUPS; g++) P.group_gain[g] = c.mute[g] ? 0.0f : kGGroupGain * g_sq(c.fader[g]);
    P.dcut_oct = 3.3f + 6.5f * g_unit(c.eff(GPG_DRUMS, GD_CUTOFF));
    P.dres = g_unit(c.eff(GPG_DRUMS, GD_RESO));
    const uint8_t *t = c.knob[GPG_GRIT];
    P.crush_bits = t[GT_CRUSH] ? 12.0f - 9.0f * g_unit(t[GT_CRUSH]) : 0.0f;
    P.crush_hold = t[GT_RATE] ? fast_exp2(4.5849625f * g_unit(t[GT_RATE])) : 1.0f;
    const uint8_t *x = c.knob[GPG_FX];
    P.flanger = g_unit(x[GX_FLANGER]);
    P.flange_hz = 0.05f * fast_exp2(7.0f * g_unit(x[GX_FRATE]));
    P.wave = c.wave;
    P.sub = g_unit(t[GT_SUB]);
    P.cut_oct = 9.3f * g_unit(c.eff(GPG_BASS, GK_CUTOFF));
    P.res = g_unit(c.eff(GPG_BASS, GK_RESO));
    P.env_oct = 6.0f * g_unit(c.eff(GPG_BASS, GK_ENVMOD));
    P.accent = g_unit(c.eff(GPG_BASS, GK_ACCENT));
    P.acc_oct = 3.0f * P.accent;
    P.decay_s = 0.03f * fast_exp2(6.4f * g_unit(c.eff(GPG_BASS, GK_DECAY)));
    P.drive = g_unit(c.eff(GPG_BASS, GK_DRIVE));
    P.glide_s = 0.01f * fast_exp2(5.64f * g_unit(x[GX_GLIDE]));
    P.lfo_oct = clampf(3.0f * g_unit(c.eff(GPG_BASS, GK_LFODEPTH)) + 3.0f * c.modwheel, 0.0f, 4.0f);
    const int z = g_zone(c.eff(GPG_BASS, GK_LFORATE), 10);
    const float L16 = (float)kGStepUnits / (float)c.tempo10();
    const float div3 = (float)kGLfoDiv3[z];
    P.lfo_inc = 3.0f / (div3 * L16);
    if (c.seq.running && c.seq.ticks > 0) {
        const uint32_t k3 = ((c.seq.ticks - 1) * 3u) % kGLfoDiv3[z];
        const float fr = (float)(int32_t)(c.seq.now - c.seq.tick_at) / L16;
        float ph = ((float)k3 + 3.0f * fr) / div3;
        ph -= (float)(int)ph;
        if (ph < 0.0f) ph += 1.0f;
        lfo_ph = ph;
    } else {
        lfo_ph += P.lfo_inc * (float)kBlock;
        lfo_ph -= (float)(int)lfo_ph;
    }
    P.lfo_ph = lfo_ph;
    P.bend_st = 2.0f * c.bend;
    P.bass_gain = c.mute[4] ? 0.0f : kGBassGain * g_sq(c.fader[GF_BASS]);
    P.boost_db = 12.0f * g_unit(t[GT_BOOST]);
    P.dirt = c.dirt_on ? g_unit(c.fader[GF_DIRT]) : 0.0f;
    P.drum_send = g_sq(c.fader[GF_DSEND]);
    P.bass_send = g_sq(c.fader[GF_BSEND]);
    const float step_s = L16 / kSampleRate;
    P.delay_t = clampf(step_s * (float)kGDelaySteps[x[GX_DTIME] >> 4], 0.02f, 1.95f);
    P.delay_fb = 0.95f * g_unit(x[GX_DFB]);
    P.delay_level = g_unit(x[GX_DLEVEL]);
    P.rev_level = g_unit(x[GX_RLEVEL]);
    P.rev_time = g_unit(x[GX_RTIME]);
    P.master = g_sq(c.fader[GF_MASTER]);
}

}  // namespace ref
#endif
