// howl_ctl_ref.h: a frozen copy of HowlCtl as it was before 2026-12-05 (its
// publish recomputed every value every tick). tests/test_howl.cpp checks that
// the current HowlCtl, which recomputes the slow values only when their
// inputs change, puts the same bytes on the buses after every tick. Not
// built into any patch. 2026-12-18: its panel (which control moves which
// value: kHPanelKnob, kHPanelFader; pickup per value) follows HowlCtl's, so
// the two take the same messages; the publish stays as it was frozen.
#ifndef HOWL_CTL_REF_H
#define HOWL_CTL_REF_H
#include "../lib/howl_ctl.h"
namespace freak {
#pragma GCC push_options
#pragma GCC optimize("Os")
struct HowlCtlRef {
    HMidi ring[kHRing];
    volatile uint8_t rhead, rtail;
    uint8_t knob[NUM_HPAGES][8];
    uint8_t fader[NUM_HF];
    bool picked[NUM_HV];
    int16_t anchor_phys[NUM_HV];
    uint8_t anchor_val[NUM_HV];
    uint8_t phys[8];
    bool phys_known[8];
    uint8_t fphys[NUM_HF];
    bool fphys_known[NUM_HF];
    int page, preset, sat, lfo_wave, octave, trim;
    bool flip, delay_on, drone, bfast, thru, freeze, hold, pedal;
    float bend, modwheel, tap_s;
    float perf[NUM_HPERF];
    uint8_t down[128], latched[128], pedaled[128];
    int ndown;                     // keys down (a gesture starts at 0 -> 1)
    uint8_t chord[kHNotes];        // the gesture's keys, in order played
    int nchord;
    float note[kHNotes];           // the latched notes (MIDI numbers)
    float kick[kHCh];              // kick envelopes
    float strike[kHCh];            // this tick's strikes (keys pressed in it)
    uint32_t strikes;              // counts the ticks with a strike
    bool struck;
    float smear[kHCh];             // each channel's way apart for SMEAR, [-1, 1]
    float T[NUM_HTOP][kHCh][kHCh];
    uint32_t seed, rng;
    Env fenv;
    Lfo lfo;
    float lfo_out;
    uint32_t reset;
    uint32_t ticks, last_tap;
    HEvent events[kHEvents];
    uint8_t ev_head, ev_count;
    uint32_t unmapped_seen[16][4];

    void push_event(uint8_t type, uint8_t a, uint8_t b = 0, uint8_t c = 0) {
        if (ev_count == kHEvents) return;
        HEvent &e = events[(ev_head + ev_count) % kHEvents];
        e.type = type; e.a = a; e.b = b; e.c = c;
        ev_count++;
    }
    bool pop_event(HEvent &e) {
        if (ev_count == 0) return false;
        e = events[ev_head];
        ev_head = (uint8_t)((ev_head + 1) % kHEvents);
        ev_count--;
        return true;
    }

    // ---- presets and pickup
    void set_notes_from_root(int a) {
        note[0] = (float)a; note[1] = (float)(a + 12); note[2] = (float)(a + 19);
    }
    void load(const HowlPreset &p) {
        for (int g = 0; g < NUM_HPAGES; g++)
            for (int k = 0; k < 8; k++) knob[g][k] = p.knob[g][k];
        for (int f = 0; f < 8; f++)
            if (f != HF_INPUT) fader[f] = p.fader[f];  // the input level is not part of a preset
        sat = p.sat; lfo_wave = p.lfo_wave; octave = p.octave; trim = p.trim;
        drone = p.flags & HP_DRONE; bfast = p.flags & HP_BFAST; flip = p.flags & HP_FLIP;
        delay_on = p.flags & HP_DELAY; thru = p.flags & HP_THRU;
        tap_s = 0.0f;
        if (nchord == 0) set_notes_from_root(p.root);
    }
    uint8_t &val(int id) { return id < HV_FADER ? knob[id >> 3][id & 7] : fader[id - HV_FADER]; }
    void anchor(int id, bool known, uint8_t pos) {
        const int d = (int)pos - (int)val(id);
        picked[id] = known && d >= -2 && d <= 2;
        anchor_phys[id] = known ? pos : -1;
        anchor_val[id] = val(id);
    }
    void reanchor_knobs(int g) {
        for (int k = 0; k < 8; k++) anchor(kHPanelKnob[g][k], phys_known[k], phys[k]);
    }
    void reanchor_faders() {
        for (int f = 0; f < 8; f++) anchor(kHPanelFader[f], fphys_known[f], fphys[f]);
    }
    void reanchor_value(int id) {
        for (int f = 0; f < NUM_HF; f++)
            if (kHPanelFader[f] == id) { anchor(id, fphys_known[f], fphys[f]); return; }
        for (int g = 0; g < NUM_HPAGES; g++)
            for (int k = 0; k < 8; k++)
                if (kHPanelKnob[g][k] == id) { anchor(id, phys_known[k], phys[k]); return; }
    }
    void apply_preset(int i) {
        preset = i;
        nchord = 0;  // a preset tunes to its own root until the next gesture
        load(kHPresets[i]);
        for (int g = 0; g < NUM_HPAGES; g++) reanchor_knobs(g);
        reanchor_faders();
        push_event(HEV_PRESET, (uint8_t)i);
    }
    void hard_reset() {
        reset++;
        for (int c = 0; c < kHCh; c++) kick[c] = 0.0f;
        fenv.init();
        apply_preset(0);
        push_event(HEV_RESET, 0);
    }

    void init() {
        rhead = rtail = 0;
        for (int k = 0; k < 8; k++) { phys[k] = 0; phys_known[k] = false; }
        for (int f = 0; f < NUM_HF; f++) { fphys[f] = 0; fphys_known[f] = false; }
        page = HPAGE_SOUND;
        hold = pedal = freeze = false;
        bend = modwheel = 0.0f;
        for (int i = 0; i < NUM_HPERF; i++) perf[i] = 0.0f;
        for (int n = 0; n < 128; n++) down[n] = latched[n] = pedaled[n] = 0;
        ndown = 0;
        nchord = 0;
        for (int c = 0; c < kHCh; c++) kick[c] = strike[c] = 0.0f;
        strikes = 0;
        struck = false;
        seed = 0x5EED0001u;
        rng = 0x1234567u;
        for (int c = 0; c < kHCh; c++) smear[c] = h_uni(rng);
        h_topologies(T, seed);
        fenv.init();
        lfo.init();
        lfo_out = 0.0f;
        reset = 0;
        ticks = last_tap = 0;
        ev_head = ev_count = 0;
        for (int c = 0; c < 16; c++)
            for (int w = 0; w < 4; w++) unmapped_seen[c][w] = 0;
        preset = 0;
        fader[HF_INPUT] = 0;
        load(kHPresets[0]);
        fader[HF_VOL] = kHVolumeInit;
        for (int id = 0; id < NUM_HV; id++) {
            picked[id] = id < HV_NET || id >= HV_FADER;
            anchor_phys[id] = -1;
            anchor_val[id] = val(id);
        }
        publish();
    }

    // ---- MIDI in: queued here, handled in tick()
    void midi(uint8_t s, uint8_t d1, uint8_t d2) {
        const uint8_t next = (uint8_t)((rtail + 1) % kHRing);
        if (next == rhead) return;  // full: drop
        ring[rtail].s = s; ring[rtail].d1 = d1; ring[rtail].d2 = d2;
        __asm__ volatile("" ::: "memory");
        rtail = next;
    }

    // ---- keys
    bool is_held(int n) const { return down[n] || latched[n] || pedaled[n]; }
    bool any_held() const {
        for (int n = 0; n < 128; n++)
            if (is_held(n)) return true;
        return false;
    }
    void retune() {
        const int k = nchord;
        if (k <= 0) return;
        const float a = chord[0];
        if (k == 1) set_notes_from_root(chord[0]);
        else if (k == 2) { note[0] = a; note[1] = chord[1]; note[2] = a + 12; }
        else for (int i = 0; i < kHNotes; i++) note[i] = chord[i];
        push_event(HEV_NOTES, (uint8_t)k, chord[k - 1]);
    }
    void key_on(int n, uint8_t v = 100) {
        if (ndown == 0) nchord = 0;  // a new gesture
        if (!down[n]) ndown++;
        down[n] = 1;
        if (hold) latched[n] = 1;
        if (pedal) pedaled[n] = 1;
        if (nchord < kHNotes) chord[nchord++] = (uint8_t)n;
        else {  // the last three
            for (int i = 0; i + 1 < kHNotes; i++) chord[i] = chord[i + 1];
            chord[kHNotes - 1] = (uint8_t)n;
        }
        retune();
        // the kick: the channels of the key's pitch class (all if none)
        const float amt = h_unit(knob[HPAGE_NET][HN_KICK]) * (0.3f + 0.7f * h_unit(v));
        bool hit = false;
        for (int c = 0; c < kHCh; c++) {
            const int nn = (int)(note[c >> 1] + 0.5f);
            if (((nn - n) % 12 + 12) % 12 == 0) { hit_channel(c, amt); hit = true; }
        }
        if (!hit)
            for (int c = 0; c < kHCh; c++) hit_channel(c, amt);

    }
    // a kick (noise burst) and a strike (the band-pass rings at once)
    void hit_channel(int c, float amt) {
        kick[c] = kick[c] > amt ? kick[c] : amt;
        strike[c] = strike[c] > amt ? strike[c] : amt;
        struck = true;
    }
    void key_off(int n) {
        if (!down[n]) return;
        down[n] = 0;
        if (ndown > 0) ndown--;
    }
    void set_hold(bool on) {
        hold = on;
        push_event(HEV_HOLD, on);
        for (int n = 0; n < 128; n++) latched[n] = on ? down[n] : 0;
    }
    void set_pedal(bool on) {
        if (on == pedal) return;
        pedal = on;
        for (int n = 0; n < 128; n++) pedaled[n] = on ? down[n] : 0;
    }
    void all_off() {
        for (int n = 0; n < 128; n++) down[n] = latched[n] = pedaled[n] = 0;
        ndown = 0;
    }
    void silence() {
        all_off();
        hold = false;
        drone = false;
        push_event(HEV_SILENCE, 0);
    }

    // ---- controls
    void set_page(int p, uint8_t src) {
        if (p != page) push_event(HEV_PAGE, (uint8_t)p, src);
        page = p;
        reanchor_knobs(p);
    }
    void on_knob(int k, uint8_t v) {
        const int id = kHPanelKnob[page][k];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(HEV_PICKED, (uint8_t)page, (uint8_t)k, val(id));
        phys[k] = v;
        phys_known[k] = true;
        if (id == HV_FX + HX_DTIME) tap_s = 0.0f;
    }
    // Knob CC from pot mode p (pot_cc): 1 = SOUND, 2 = NET, 3 = FX.
    void on_pot(int pc, uint8_t v, uint8_t cc) {
        const int pg = pc >> 3;
        if (pg != page) set_page(pg, cc);
        on_knob(pc & 7, v);
    }
    void on_fader(int f, uint8_t v) {
        const int id = kHPanelFader[f];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(HEV_PICKED, kHPickedFader, (uint8_t)f, val(id));
        fphys[f] = v;
        fphys_known[f] = true;
    }
    void toggle(bool &x, uint8_t which) { x = !x; push_event(HEV_TOGGLE, which, x); }
    void new_seed() {
        seed = h_mix32(rng);
        h_topologies(T, seed);
        push_event(HEV_SEED, (uint8_t)(seed & 0xff));
    }
    void on_button(int b) {  // fader buttons, on every message (each press)
        switch (b) {
        case HB_FLIP: toggle(flip, HT_FLIP); break;
        case HB_SEED: new_seed(); break;
        case HB_LFOWAVE: lfo_wave = (lfo_wave + 1) % 5; push_event(HEV_LFOWAVE, (uint8_t)lfo_wave); break;
        case HB_DELAY: toggle(delay_on, HT_DELAY); break;
        case HB_DRONE: toggle(drone, HT_DRONE); break;      // under FEEDBACK
        case HB_BREATHE: toggle(bfast, HT_BFAST); break;    // under BREATHE
        case HB_THRU: toggle(thru, HT_THRU); break;         // under INPUT
        case HB_SAT: sat = (sat + 1) % NUM_HSAT; push_event(HEV_SAT, (uint8_t)sat); break;  // under DRIVE
        case HB_PRESET: apply_preset((preset + 1) % kNumHPresets); break;
        default: break;
        }
    }
    void step_octave(int d) {
        const int o = octave + d;
        if (o < -2 || o > 2) return;
        octave = o;
        push_event(HEV_OCTAVE, (uint8_t)(o + 2));
    }
    // DICE: a new topology and the network's character at random, within
    // playable ranges (the levels, envelope and effects stay).
    void dice() {
        new_seed();
        uint8_t *s = knob[HPAGE_SOUND], *nt = knob[HPAGE_NET];
        auto r = [&](int lo, int hi) { return (uint8_t)(lo + (int)((h_uni(rng) * 0.5f + 0.5f) * (float)(hi - lo) + 0.5f)); };
        s[HK_MATRIX] = r(0, 127);
        s[HK_SPREAD] = r(0, 127);
        s[HK_RES] = r(30, 100);
        nt[HN_SKEW] = r(0, 70);
        nt[HN_WARP] = r(0, 90);
        nt[HN_LINK] = r(0, 110);
        nt[HN_DAMP] = r(0, 70);
        sat = (int)(h_mix32(rng) % NUM_HSAT);
        for (int k = 0; k < 8; k++) {
            reanchor_value(HV_SOUND + k);
            reanchor_value(HV_NET + k);
        }
        push_event(HEV_DICE, (uint8_t)sat);
    }
    void on_tap() {
        // two taps 0.05 .. 1.5 s apart set the delay time
        const uint32_t dt = ticks - last_tap;
        if (last_tap != 0 && dt >= (uint32_t)(0.05f * kControlRate) && dt <= (uint32_t)(1.5f * kControlRate)) {
            tap_s = (float)dt / kControlRate;
            push_event(HEV_TAP, (uint8_t)clampf(tap_s * 100.0f, 0.0f, 255.0f));
        }
        last_tap = ticks == 0 ? 1 : ticks;
    }
    void on_pad(uint8_t n, uint8_t v, bool pressure) {
        const int i = Launchkey::pad_index(n);
        if (i < 0) return;
        if (i < 8) {
            if (!pressure && v > 0) apply_preset(i);
            return;
        }
        perf[i - 8] = h_unit(v);  // strike sets the amount, pressure then follows
    }
    void unmapped(uint8_t ch, uint8_t num, uint8_t v) {
        uint32_t &w = unmapped_seen[ch][num >> 5];
        const uint32_t bit = 1u << (num & 31);
        if (w & bit) return;
        w |= bit;
        push_event(HEV_UNMAPPED, (uint8_t)(ch + 1), num, v);
    }

    void handle(uint8_t status, uint8_t d1, uint8_t d2) {
        const uint8_t type = status & 0xF0, ch = status & 0x0F;
        if (type == 0x90 && ch == 0) {
            if (d2 > 0) key_on(d1 & 127, d2); else key_off(d1 & 127);
        } else if (type == 0x80 && ch == 0) {
            key_off(d1 & 127);
        } else if (type == 0xB0 && ch == 0) {
            const int pc = pot_cc(d1);
            if (pc >= 0) on_pot(pc, d2, d1);                     // pot mode = page
            else if (d1 >= 71 && d1 <= 79) on_fader(d1 - 71, d2);
            else if (d1 >= 11 && d1 <= 19) on_button(d1 - 11);  // each press acts
            else if (d1 == 1) modwheel = h_unit(d2);
            else if (d1 == 64) set_pedal(d2 >= 64);
            else if (d1 == 123 || d1 == 120) all_off();
            else unmapped(ch, d1, d2);
        } else if (type == 0xE0 && ch == 0) {
            bend = clampf(((float)(((int)d2 << 7) | d1) - 8192.0f) / 8191.0f, -1.0f, 1.0f);
        } else if (type == 0x90 && ch == 9) {
            on_pad(d1, d2, false);
        } else if (type == 0x80 && ch == 9) {
            on_pad(d1, 0, false);
        } else if (type == 0xA0 && ch == 9) {
            on_pad(d1, d2, true);
        } else if (type == 0xB0 && ch == 15 && d2 > 0) {
            switch (d1) {
            case 102: step_octave(-1); break;  // track <
            case 103: step_octave(+1); break;  // track >
            case 74: dice(); break;            // Capture MIDI
            case 75: toggle(freeze, HT_FREEZE); break;  // Quantise
            case 76: on_tap(); break;          // Click
            case 77: hard_reset(); break;      // Undo
            case 115: set_hold(!hold); break;  // Play
            case 116: silence(); break;        // Stop
            case 51: case 52: case 104: case 105: case 106: case 107:  // free (106 + 107: the patch switch)
            case 117: case 118: break;
            default: unmapped(ch, d1, d2);
            }
        } else if (type == 0xB0 && ch != 15) {
            unmapped(ch, d1, d2);
        }
    }

    // Once per block: MIDI in, the envelopes, then the buses.
    void tick() {
        ticks++;
        for (int c = 0; c < kHCh; c++) strike[c] = 0.0f;
        struck = false;
        while (rhead != rtail) {
            const HMidi m = ring[rhead];
            __asm__ volatile("" ::: "memory");
            rhead = (uint8_t)((rhead + 1) % kHRing);
            handle(m.s, m.d1, m.d2);
        }
        const bool gate = drone || hold || any_held();
        fenv.tick(gate, h_attack(fader[HF_A]), h_decay(fader[HF_D]), h_unit(fader[HF_S]), h_decay(fader[HF_R]), false);
        // the kick envelopes: 99 % down in BURST; the KICK pad holds them up
        const float kd = 1.0f - one_pole_coef(h_burst(knob[HPAGE_NET][HN_BURST]), kControlRate, kLog2_100);
        const float kp = perf[HPERF_KICK];
        for (int c = 0; c < kHCh; c++) {
            kick[c] *= kd;
            if (kick[c] < kp) kick[c] = kp;
        }
        if (!freeze) {
            const float rate = h_rate(knob[HPAGE_SOUND][HK_RATE]);
            lfo_out = lfo.tick(rate, lfo_wave);
        }
        publish();
    }

    void publish() {
        HowlParams &P = hbus().P;
        const uint8_t *s = knob[HPAGE_SOUND], *nt = knob[HPAGE_NET], *x = knob[HPAGE_FX];
        const float *pf = perf;
        // tuning: channel 2k on note k, 2k+1 on note k + SPREAD; SMEAR
        // detunes the channels apart, SHORT shortens every loop
        const float sp = h_spread(s[HK_SPREAD]);
        const float base = 12.0f * (float)octave + 2.0f * bend - 69.0f;
        const float shortf = 1.0f + 3.0f * pf[HPERF_SHORT];
        const float tilt = h_bip(nt[HN_TILT]);
        const float fb = h_feedback(fader[HF_FEEDBACK]) * fenv.x;
        const float gbase = fb * (1.0f - 0.9f * pf[HPERF_CHOKE]) + 0.5f * pf[HPERF_SCREAM];
        const bool fl = flip != (pf[HPERF_FLIP] > 0.5f);
        const float sign = fl ? -1.0f : 1.0f;
        for (int c = 0; c < kHCh; c++) {
            float st = note[c >> 1] + ((c & 1) ? sp : 0.0f) + base + 0.5f * pf[HPERF_SMEAR] * smear[c];
            float hz = 440.0f * fast_exp2(st * (1.0f / 12.0f)) * shortf;
            for (int k = 0; k < 8 && hz > kHMaxHz; k++) hz *= 0.5f;  // fold into range by octaves
            for (int k = 0; k < 8 && hz < kHMinHz; k++) hz *= 2.0f;
            P.hz[c] = hz;
            const float tl = clampf(1.0f + tilt * h_log2(hz * (1.0f / 262.0f)) * (1.0f / 3.0f), 0.0f, 1.5f);
            P.g[c] = sign * clampf(gbase * tl, 0.0f, kHGainMax);
            P.kick[c] = kick[c];
            P.strike[c] = strike[c];
        }
        // coupling: the topology morph (moved by MOTION and the mod wheel;
        // SMEAR pulls it towards RANDOM) times LINK
        const float depth = h_motion(s[HK_MOTION]) + 1.5f * modwheel;
        float pos = h_matrix(s[HK_MATRIX]) + depth * lfo_out;
        pos += pf[HPERF_SMEAR] * (3.0f - pos);
        pos = clampf(pos, 0.0f, 3.0f);
        int t0 = (int)pos;
        if (t0 > 2) t0 = 2;
        const float fr = pos - (float)t0;
        const float lk = sign * h_link(nt[HN_LINK]);
        for (int i = 0; i < kHCh; i++)
            for (int j = 0; j < kHCh; j++)
                P.M[i][j] = lk * (T[t0][i][j] + fr * (T[t0 + 1][i][j] - T[t0][i][j]));
        P.skew = h_unit(nt[HN_SKEW]);
        P.glide = h_glide(x[HX_GLIDE]);
        P.q = h_q(s[HK_RES]);
        P.damp = h_unit(nt[HN_DAMP]);
        P.drive = clampf(h_drive(fader[HF_DRIVE]) * (1.0f + 3.0f * pf[HPERF_SCREAM]), 1.0f, 10.0f);
        P.sat = sat;
        P.shift_hz = h_spiral(s[HK_SPIRAL]) + 20.0f * pf[HPERF_SPIRAL];
        P.warp = h_unit(nt[HN_WARP]);
        P.noise = h_sq(nt[HN_NOISE]);
        P.input = h_input(fader[HF_INPUT]);
        P.thru = thru;
        P.breathe = h_unit(fader[HF_BREATHE]);
        P.breathe_fast = bfast;
        P.width = h_unit(s[HK_WIDTH]);
        P.cut_hz = h_cut(s[HK_CUT]);
        P.level = 0.8f * fast_exp2((float)trim * (1.0f / 6.0206f));
        P.reset = reset;
        if (struck) { strikes++; struck = false; }
        P.strikes = strikes;
        // freak's Bus: delay and volume (fx_delay_st, the master gain)
        Bus &b = bus();
        const float dr = pf[HPERF_DROWN];
        b.delay_on = delay_on || dr > 0.0f;
        b.delay_t = tap_s > 0.0f ? tap_s : 0.01f * fast_exp2(7.22881869f * h_unit(x[HX_DTIME]));  // 10 ms .. 1.5 s
        b.delay_fb = clampf(0.95f * h_unit(x[HX_DFB]) + 0.4f * dr, 0.0f, 0.95f);
        b.delay_mix = dr > 0.0f ? clampf(h_unit(x[HX_DMIX]) + 0.6f * dr, 0.0f, 1.0f) : h_unit(x[HX_DMIX]);
        b.master = h_sq(fader[HF_VOL]);  // as every patch: gain/vca, 1 at the top
    }
};
#pragma GCC pop_options
}  // namespace freak
#endif
