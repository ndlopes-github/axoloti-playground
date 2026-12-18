// duo_ctl_ref.h: a frozen copy of DuoCtl as it was before 2026-12-05 (it
// published every tick). tests/test_duo.cpp checks that the current
// DuoCtl, which publishes only after a change, puts the same bytes on the
// bus after every tick. Not built into any patch.
// 2026-12-18: its controls moved to the panel DuoCtl has since then
// (kDPanelKnob, kDPanelFader, pickup per value), as DuoCtl's were: the
// test compares publishing, so both must move the same values; publish()
// and the rest stay frozen.
#ifndef DUO_CTL_REF_H
#define DUO_CTL_REF_H
#include "../lib/duo_ctl.h"
namespace freak {
struct DuoCtlRef {
    DMidi ring[kDRing];
    volatile uint8_t rhead, rtail;
    uint8_t knob[NUM_DPAGES][8];
    uint8_t fader[NUM_DF];
    bool picked[NUM_DI];
    int16_t anchor_phys[NUM_DI];
    uint8_t anchor_val[NUM_DI];
    uint8_t phys[8];
    bool phys_known[8];
    uint8_t fphys[NUM_DF];
    bool fphys_known[NUM_DF];
    int page, preset, nr_src, repeat, vcf_type, transpose;  // transpose in octaves
    bool lf1, sh_kbd, sync, sq1, sq2, porta, hold, pedal;
    float bend, modwheel, tap_hz;
    float perf[NUM_DPERF];
    uint8_t down[128], latched[128], pedaled[128];
    uint8_t last_lo;
    uint32_t trig, ticks, last_tap, dice_seed;
    DEvent events[kDEvents];
    uint8_t ev_head, ev_count;
    uint32_t unmapped_seen[16][4];

    void push_event(uint8_t type, uint8_t a, uint8_t b = 0, uint8_t c = 0) {
        if (ev_count == kDEvents) return;
        DEvent &e = events[(ev_head + ev_count) % kDEvents];
        e.type = type; e.a = a; e.b = b; e.c = c;
        ev_count++;
    }
    bool pop_event(DEvent &e) {
        if (ev_count == 0) return false;
        e = events[ev_head];
        ev_head = (uint8_t)((ev_head + 1) % kDEvents);
        ev_count--;
        return true;
    }

    // ---- presets and pickup
    void load(const DuoPreset &p) {
        const uint8_t input = knob[DPAGE_MOD][DM_INPUT];  // not part of a preset
        for (int g = 0; g < NUM_DPAGES; g++)
            for (int k = 0; k < 8; k++) knob[g][k] = p.knob[g][k];
        knob[DPAGE_MOD][DM_INPUT] = input;
        for (int f = 0; f < 8; f++) fader[f] = p.fader[f];
        nr_src = p.nr_src;
        repeat = p.repeat;
        transpose = p.transpose / 2;
        lf1 = p.flags & DP_LF1; sh_kbd = p.flags & DP_SHKBD; sync = p.flags & DP_SYNC;
        sq1 = p.flags & DP_SQ1; sq2 = p.flags & DP_SQ2; porta = p.flags & DP_PORTA;
        vcf_type = (p.flags & DP_TYPE2) ? DUO_TYPE2 : DUO_TYPE1;
        tap_hz = 0.0f;
    }
    uint8_t &val(int id) { return id < DI_FADER ? knob[id >> 3][id & 7] : fader[id - DI_FADER]; }
    void anchor(int id, bool known, uint8_t pos) {
        const int d = (int)pos - (int)val(id);
        picked[id] = known && d >= -2 && d <= 2;
        anchor_phys[id] = known ? pos : -1;
        anchor_val[id] = val(id);
    }
    void reanchor_knobs(int g) {
        for (int k = 0; k < 8; k++) anchor(kDPanelKnob[g][k], phys_known[k], phys[k]);
    }
    void reanchor_faders() {
        for (int f = 0; f < NUM_DF; f++)
            if (kDPanelFader[f] != DI_FADER + DF_VOL) anchor(kDPanelFader[f], fphys_known[f], fphys[f]);
    }
    void reanchor_all() {
        for (int g = 0; g < NUM_DPAGES; g++) reanchor_knobs(g);
        reanchor_faders();
    }
    void apply_preset(int i) {
        preset = i;
        load(kDPresets[i]);
        reanchor_all();
        push_event(DEV_PRESET, (uint8_t)i);
    }

    void init() {
        rhead = rtail = 0;
        for (int k = 0; k < 8; k++) { phys[k] = 0; phys_known[k] = false; }
        for (int f = 0; f < NUM_DF; f++) {
            fphys[f] = 0;
            fphys_known[f] = false;
        }
        page = DPAGE_SOUND;
        hold = pedal = false;
        bend = modwheel = 0.0f;
        for (int i = 0; i < NUM_DPERF; i++) perf[i] = 0.0f;
        for (int n = 0; n < 128; n++) down[n] = latched[n] = pedaled[n] = 0;
        last_lo = 48;
        trig = ticks = last_tap = 0;
        dice_seed = 0x6D2B79F5u;
        ev_head = ev_count = 0;
        for (int c = 0; c < 16; c++)
            for (int w = 0; w < 4; w++) unmapped_seen[c][w] = 0;
        preset = 0;
        knob[DPAGE_MOD][DM_INPUT] = 0;  // the input is off at power-on
        load(kDPresets[0]);
        fader[DF_VOL] = kDVolumeInit;
        for (int id = 0; id < NUM_DI; id++) {
            picked[id] = id < DI_VCO1 || id >= DI_FADER;  // the SOUND page and the faders jump at power-on
            anchor_phys[id] = -1;
            anchor_val[id] = val(id);
        }
        publish();
    }

    // ---- MIDI in: queued here, handled in tick()
    void midi(uint8_t s, uint8_t d1, uint8_t d2) {
        const uint8_t next = (uint8_t)((rtail + 1) % kDRing);
        if (next == rhead) return;  // full: drop
        ring[rtail].s = s; ring[rtail].d1 = d1; ring[rtail].d2 = d2;
        __asm__ volatile("" ::: "memory");
        rtail = next;
    }

    // ---- keys: the lowest and the highest held key
    bool is_held(int n) const { return down[n] || latched[n] || pedaled[n]; }
    int lowest() const {
        for (int n = 0; n < 128; n++) if (is_held(n)) return n;
        return -1;
    }
    int highest() const {
        for (int n = 127; n >= 0; n--) if (is_held(n)) return n;
        return -1;
    }
    void key_on(int n) {
        down[n] = 1;
        if (hold) latched[n] = 1;
        if (pedal) pedaled[n] = 1;
        trig++;  // every key depression makes a trigger [SM 2.4.8]
    }
    void key_off(int n) { down[n] = 0; }
    void set_hold(bool on) {
        hold = on;
        push_event(DEV_HOLD, on);
        for (int n = 0; n < 128; n++) latched[n] = on ? down[n] : 0;
    }
    void set_pedal(bool on) {
        if (on == pedal) return;
        pedal = on;
        for (int n = 0; n < 128; n++) pedaled[n] = on ? down[n] : 0;
    }
    void all_off() {
        for (int n = 0; n < 128; n++) down[n] = latched[n] = pedaled[n] = 0;
    }

    // ---- controls
    void set_page(int p, uint8_t src) {
        if (p != page) push_event(DEV_PAGE, (uint8_t)p, src);
        page = p;
        reanchor_knobs(p);
    }
    void on_knob(int p, int k, uint8_t v, uint8_t cc) {
        if (p != page) set_page(p, cc);
        const int id = kDPanelKnob[p][k];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(DEV_PICKED, (uint8_t)p, (uint8_t)k, val(id));
        phys[k] = v;
        phys_known[k] = true;
        if (id == DI_SOUND + DK_LFO) tap_hz = 0.0f;
    }
    void on_fader(int f, uint8_t v) {
        const int id = kDPanelFader[f];
        if (Launchkey::follow(val(id), picked[id], anchor_phys[id], anchor_val[id], v))
            push_event(DEV_PICKED, kDPickedFader, (uint8_t)f, val(id));
        fphys[f] = v;
        fphys_known[f] = true;
        if (id == DI_SOUND + DK_LFO) tap_hz = 0.0f;
    }
    void toggle(bool &x, uint8_t which) { x = !x; push_event(DEV_TOGGLE, which, x); }
    void on_button(int b) {  // fader buttons, on every message (each press)
        switch (b) {
        case DB_LF1: toggle(lf1, DT_LF1); break;
        case DB_SHTRIG: toggle(sh_kbd, DT_SHKBD); break;
        case DB_SYNC: toggle(sync, DT_SYNC); break;
        case DB_TYPE: vcf_type = vcf_type == DUO_TYPE1 ? DUO_TYPE2 : DUO_TYPE1; push_event(DEV_TYPE, (uint8_t)vcf_type); break;
        case DB_NR: nr_src = (nr_src + 1) % NUM_DUO_NR; push_event(DEV_NR, (uint8_t)nr_src); break;  // under its fader
        case DB_SQ1: toggle(sq1, DT_SQ1); break;      // under VCO1's fader
        case DB_SQ2: toggle(sq2, DT_SQ2); break;      // under VCO2's fader
        case DB_PORTA: toggle(porta, DT_PORTA); break;  // under the PORTAMENTO fader
        default: apply_preset((preset + 1) % kNumDPresets); break;  // 9: next preset
        }
    }
    void step_transpose(int d) {
        const int t = transpose + d;
        if (t < -1 || t > 1) return;
        transpose = t;
        push_event(DEV_TRANSPOSE, (uint8_t)(t + 1));
    }
    void on_tap() {
        // two taps 0.04 .. 10 s apart set the LFO's period
        const uint32_t dt = ticks - last_tap;
        if (last_tap != 0 && dt >= (uint32_t)(0.04f * kControlRate) && dt <= (uint32_t)(10.0f * kControlRate)) {
            tap_hz = kControlRate / (float)dt;
            push_event(DEV_TAP, (uint8_t)clampf(tap_hz * 10.0f, 0.0f, 255.0f));
        }
        last_tap = ticks == 0 ? 1 : ticks;
    }
    // Dice (Capture MIDI): the oscillators, the mixer and the VCF at random
    // within playable ranges; the envelopes, the VCA and the volume stay.
    uint32_t rnd() {
        dice_seed ^= dice_seed << 13;
        dice_seed ^= dice_seed >> 17;
        dice_seed ^= dice_seed << 5;
        return dice_seed;
    }
    uint8_t rnd_in(int lo, int hi) { return (uint8_t)(lo + (int)(rnd() % (uint32_t)(hi - lo + 1))); }
    void dice() {
        static const int8_t intervals[8] = {0, 0, 7, 12, -12, 5, 19, 24};
        uint8_t *v1 = knob[DPAGE_VCO1], *v2 = knob[DPAGE_VCO2], *s = knob[DPAGE_SOUND];
        v1[DV_COARSE] = 64;
        v2[DV_COARSE] = (uint8_t)(64 + (int)((float)intervals[rnd() & 7] * 63.0f / 36.0f + 0.5f));
        v2[DV_FINE] = rnd_in(54, 74);
        v1[DV_PW] = rnd_in(0, 100); v2[DV_PW] = rnd_in(0, 100);
        v1[DV_PWM] = (rnd() & 1) ? rnd_in(30, 64) : 64;
        v2[DV_FMSH] = (rnd() & 3) == 0 ? rnd_in(64, 110) : 64;
        v2[DV_FMMIX] = (rnd() & 3) == 0 ? rnd_in(0, 50) : 0;
        sync = (rnd() & 3) == 0;
        sq1 = rnd() & 1; sq2 = rnd() & 1;
        nr_src = (int)(rnd() % NUM_DUO_NR);
        fader[DF_NR] = (rnd() & 1) ? rnd_in(0, 90) : 0;
        fader[DF_V1] = rnd_in(40, 115); fader[DF_V2] = rnd_in(40, 115);
        s[DK_FREQ] = rnd_in(35, 100);
        s[DK_RES] = rnd_in(0, 70);
        s[DK_FENV] = rnd_in(64, 115);
        vcf_type = (rnd() & 1) ? DUO_TYPE2 : DUO_TYPE1;
        reanchor_all();
        push_event(DEV_DICE, 0);
    }
    void on_pad(uint8_t n, uint8_t v, bool pressure) {
        const int i = Launchkey::pad_index(n);
        if (i < 0) return;
        if (i < 8) {
            if (!pressure && v > 0) apply_preset(i);
            return;
        }
        perf[i - 8] = d_unit(v);  // strike sets the amount, pressure then follows
    }
    void unmapped(uint8_t ch, uint8_t num, uint8_t v) {
        uint32_t &w = unmapped_seen[ch][num >> 5];
        const uint32_t bit = 1u << (num & 31);
        if (w & bit) return;
        w |= bit;
        push_event(DEV_UNMAPPED, (uint8_t)(ch + 1), num, v);
    }

    void handle(uint8_t status, uint8_t d1, uint8_t d2) {
        const uint8_t type = status & 0xF0, ch = status & 0x0F;
        if (type == 0x90 && ch == 0) {
            if (d2 > 0) key_on(d1 & 127); else key_off(d1 & 127);
        } else if (type == 0x80 && ch == 0) {
            key_off(d1 & 127);
        } else if (type == 0xB0 && ch == 0) {
            const int pc = pot_cc(d1);  // pot modes 1-3 (0..23), the page is the mode
            if (pc >= 0) on_knob(pc >> 3, pc & 7, d2, d1);
            else if (d1 >= kDPot4CC && d1 < kDPot4CC + 8) on_knob(DPAGE_MOD, d1 - kDPot4CC, d2, d1);
            else if (d1 >= 71 && d1 <= 79) on_fader(d1 - 71, d2);
            else if (d1 >= 11 && d1 <= 19) on_button(d1 - 11);  // each press acts
            else if (d1 == 1) modwheel = d_unit(d2);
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
            case 102: step_transpose(-1); break;  // track <
            case 103: step_transpose(+1); break;  // track >
            case 115: set_hold(!hold); break;     // Play
            case 118: repeat = (repeat + 1) % NUM_DUO_REP; push_event(DEV_REPEAT, (uint8_t)repeat); break;  // Loop
            case 74: dice(); break;               // Capture MIDI
            case 76: on_tap(); break;             // Click
            case 77: apply_preset(0); push_event(DEV_RESET, 0); break;  // Undo
            case 51: case 52: case 104: case 105: case 106: case 107:  // free (106 + 107: the patch switch)
            case 75: case 116: case 117: break;   // Quantise, Stop, Record
            default: unmapped(ch, d1, d2);
            }
        } else if (type == 0xB0 && ch != 15) {
            unmapped(ch, d1, d2);
        }
    }

    // Once per block: MIDI in, then the bus.
    void tick() {
        ticks++;
        while (rhead != rtail) {
            const DMidi mm = ring[rhead];
            __asm__ volatile("" ::: "memory");
            rhead = (uint8_t)((rhead + 1) % kDRing);
            handle(mm.s, mm.d1, mm.d2);
        }
        publish();
    }

    // The pitch wheel as the Odyssey-II knob: +-1 octave, a dead zone of 3 %
    // of the travel at the centre [SM 2.4.3], linear beyond it.
    static float bend_st(float w) {
        const float dz = 0.03f;
        if (w > dz) return 12.0f * (w - dz) / (1.0f - dz);
        if (w < -dz) return 12.0f * (w + dz) / (1.0f - dz);
        return 0.0f;
    }

    void publish() {
        DuoBus &B = duobus();
        const uint8_t *s = knob[DPAGE_SOUND], *v1 = knob[DPAGE_VCO1], *v2 = knob[DPAGE_VCO2], *md = knob[DPAGE_MOD];
        const float *pf = perf;
        // keys
        const int lo = lowest(), hi = highest();
        if (lo >= 0) last_lo = (uint8_t)lo;
        B.cv_lo = (float)last_lo;
        B.diff = (lo >= 0 && hi > lo) ? (float)(hi - lo) : 0.0f;
        B.gate = lo >= 0;
        B.trig = trig;
        B.glide_tau = (porta || pf[DPERF_PORTA] > 0.0f) ? d_porta(fader[DF_PORTA]) : 0.0f;
        B.transpose = 24.0f * (float)transpose;
        B.bend = bend_st(bend) - 5.0f * pf[DPERF_DOWN] + 5.0f * pf[DPERF_UP];
        B.vib = clampf(modwheel + pf[DPERF_VIB], 0.0f, 1.0f);  // up to 1 semitone
        // VCOs
        B.lf1 = lf1;
        B.lf_hz = d_lfhz(v1[DV_COARSE]);
        B.tune1 = (lf1 ? 0.0f : (float)d_coarse(v1[DV_COARSE])) + d_fine(v1[DV_FINE]);
        B.tune2 = (float)d_coarse(v2[DV_COARSE]) + d_fine(v2[DV_FINE]);
        B.fm1_sin = 0.5f * d_left(v1[DV_FMLFO]) * d_left(v1[DV_FMLFO]);  // +-1/2 octave
        B.fm1_sq = 1.5f * d_right(v1[DV_FMLFO]) * d_right(v1[DV_FMLFO]);  // +1.5 octaves
        B.fm1_sh = 2.0f * d_left(v1[DV_FMSH]) * d_left(v1[DV_FMSH]);      // +-2 octaves
        B.fm1_adsr = 9.0f * d_right(v1[DV_FMSH]) * d_right(v1[DV_FMSH]);  // +9 octaves
        B.fm2_sin = 0.5f * d_left(v2[DV_FMLFO]) * d_left(v2[DV_FMLFO]);
        B.fm2_sq = 1.5f * d_right(v2[DV_FMLFO]) * d_right(v2[DV_FMLFO]);
        B.fm2_sh = 2.0f * d_left(v2[DV_FMSH]) * d_left(v2[DV_FMSH]);
        B.fm2_adsr = 9.0f * d_right(v2[DV_FMSH]) * d_right(v2[DV_FMSH]);
        B.fm2_mix = 2.0f * d_sq(v2[DV_FMMIX]);                            // +-2 octaves per unit (assumed)
        B.pw1 = d_pw(v1[DV_PW]);
        B.pw2 = d_pw(v2[DV_PW]);
        B.pwm1_lfo = 0.15f * d_left(v1[DV_PWM]);   // +-15 %
        B.pwm1_adsr = 0.45f * d_right(v1[DV_PWM]); // 45 %
        B.pwm2_lfo = 0.15f * d_left(v2[DV_PWM]);
        B.pwm2_adsr = 0.45f * d_right(v2[DV_PWM]);
        B.sync = sync;
        // mixer
        B.nr_src = nr_src;
        B.sq1 = sq1;
        B.sq2 = sq2;
        B.lvl_nr = d_unit(fader[DF_NR]);
        B.lvl1 = d_unit(fader[DF_V1]);
        B.lvl2 = d_unit(fader[DF_V2]);
        B.input = d_input(md[DM_INPUT]);
        // S/H
        B.shm_saw1 = d_left(md[DM_SHA]);
        B.shm_sq1 = d_right(md[DM_SHA]);
        B.shm_noise = d_left(md[DM_SHB]);
        B.shm_sq2 = d_right(md[DM_SHB]);
        B.sh_kbd = sh_kbd;
        B.sh_lag = d_lag(md[DM_LAG]);
        // LFO
        B.lfo_hz = tap_hz > 0.0f ? tap_hz : d_lfohz(s[DK_LFO]);
        // VCF
        B.vcf_type = vcf_type;
        B.vcf_oct = d_freq(s[DK_FREQ]) + 4.0f * pf[DPERF_PEDAL];
        B.res = d_unit(s[DK_RES]);
        B.f_kbd = d_right(s[DK_FKBD]);
        B.f_shmix = 3.0f * d_left(s[DK_FKBD]) * d_left(s[DK_FKBD]);
        B.f_sh = 3.0f * d_left(s[DK_FSHLFO]) * d_left(s[DK_FSHLFO]) + 3.0f * pf[DPERF_SH];
        B.f_lfo = 3.0f * d_right(s[DK_FSHLFO]) * d_right(s[DK_FSHLFO]);
        B.f_ar = 10.0f * d_left(s[DK_FENV]) * d_left(s[DK_FENV]);
        B.f_adsr = 10.0f * d_right(s[DK_FENV]) * d_right(s[DK_FENV]);
        // HPF, VCA
        B.hpf_hz = d_hpf(md[DM_HPF]);
        B.vca_ar = d_left(s[DK_VCAENV]);
        B.vca_adsr = d_right(s[DK_VCAENV]);
        B.vca_gain = clampf(d_unit(s[DK_VCAGAIN]) + pf[DPERF_DRONE], 0.0f, 1.0f);
        // envelopes
        B.a_a = d_att_adsr(fader[DF_A]);
        B.a_d = d_dec_adsr(fader[DF_D]);
        B.a_s = d_unit(fader[DF_S]);
        B.a_r = d_rel_adsr(fader[DF_R]);
        B.r_a = d_att_ar(md[DM_ARA]);
        B.r_r = d_rel_ar(md[DM_ARR]);
        B.repeat = pf[DPERF_REPEAT] > 0.0f ? DUO_AREPEAT : repeat;
        B.level = 1.0f;
        // freak's Bus: the master gain (gain/vca), as every patch
        bus().master = d_sq(fader[DF_VOL]);
    }
};
}  // namespace freak
#endif
