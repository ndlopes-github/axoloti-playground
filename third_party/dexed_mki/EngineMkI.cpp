/*
 * Copyright (C) 2015-2017 Pascal Gauthier.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software Foundation,
 * Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
 *
 * The code is based on ppplay https://github.com/stohrendorf/ppplay and opl3
 * math documentation :
 * https://github.com/gtaylormb/opl3_fpga/blob/master/docs/opl3math/opl3math.pdf
 *
 */

#include "EngineMkI.h"
#include <cmath>
#include <cstdlib>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#include "../msfa/sin.h"  // axoloti-playground: was "msfa/sin.h"
#include "../msfa/exp2.h"  // axoloti-playground: was "msfa/exp2.h"

#ifdef DEBUG
    #include "time.h"
    //#define MKIDEBUG
#endif

#ifdef _WIN32
#if _MSC_VER < 1800
    double log2(double n)  {  
        return log(n) / log(2.0);  
    }
    double round(double n) {
        return n < 0.0 ? ceil(n - 0.5) : floor(n + 0.5);
    }
#endif
    __declspec(align(16)) const int zeros[N] = {0};
#else
    const int32_t __attribute__ ((aligned(16))) zeros[N] = {0};
#endif

static const uint16_t NEGATIVE_BIT = 0x8000;
static const uint16_t ENV_BITDEPTH = 14;

static const uint16_t SINLOG_BITDEPTH = 10;
static const uint16_t SINLOG_TABLESIZE = 1<<SINLOG_BITDEPTH;
static uint16_t sinLogTable[SINLOG_TABLESIZE];

static const uint16_t SINEXP_BITDEPTH = 10;
static const uint16_t SINEXP_TABLESIZE = 1<<SINEXP_BITDEPTH;
static uint16_t sinExpTable[SINEXP_TABLESIZE];

// axoloti-playground: tables for mkiSinFast (below), filled by the
// constructor from upstream's own sinLog and sinExpTable:
//   sinLogFull[phi] = sinLog(phi) for phi in 0..4095 (the quadrant mirroring
//     and the sign bit included; sinLog reads only phi's low 12 bits),
//   sinExpRev[k] = 4096 + sinExpTable[k ^ 0x3FF].
static uint16_t sinLogFull[4 * SINLOG_TABLESIZE];
static uint16_t sinExpRev[SINEXP_TABLESIZE];

const uint16_t ENV_MAX = 1<<ENV_BITDEPTH;

static inline uint16_t sinLog(uint16_t phi) {
    const uint16_t SINLOG_TABLEFILTER = SINLOG_TABLESIZE-1;
    const uint16_t index = (phi & SINLOG_TABLEFILTER);
    
    switch( ( phi & (SINLOG_TABLESIZE * 3) ) ) {
        case 0:
            return sinLogTable[index];
        case SINLOG_TABLESIZE:
            return sinLogTable[index ^ SINLOG_TABLEFILTER];
        case SINLOG_TABLESIZE * 2 :
            return sinLogTable[index] | NEGATIVE_BIT;
        default:
            return sinLogTable[index ^ SINLOG_TABLEFILTER] | NEGATIVE_BIT;
    }
}

// axoloti-playground: the tables are filled without libm's sin, log2f and
// roundf, which would add about 6 KB of code to the patch (its 44 KB of
// SRAM1 overflowed). Upstream, per entry:
//     float x1 = sin(((0.5+i)/bitReso) * M_PI/2.0);       sinLogTable[i] = round(-1024 * log2(x1));
//     float x1 = (pow(2, float(i)/bitReso)-1) * 4096;      sinExpTable[i] = round(x1);
// (log2 and round of a float are log2f and roundf). Here: sin by its Taylor
// series in double (|x| <= pi/2; the first omitted term is below 1e-22, far
// under a double's precision, and x1 is rounded to float as upstream), log2f
// as the double log over log 2 rounded to float, and roundf of a value >= 0
// as floor(v + 0.5) in double (exact for a float v). tests/test_dexed.cpp
// compares both tables with the upstream expressions, entry by entry.
static double mki_sin(double x) {
    const double x2 = x * x;
    double term = x, sum = x;
    for (int k = 1; k <= 12; k++) {
        term *= -x2 / ((2 * k) * (2 * k + 1));
        sum += term;
    }
    return sum;
}

EngineMkI::EngineMkI() {
    float bitReso = SINLOG_TABLESIZE;

    for(int i=0;i<SINLOG_TABLESIZE;i++) {
        float x1 = (float)mki_sin(((0.5+i)/bitReso) * M_PI/2.0);
        const float l2 = (float)(log((double)x1) / log(2.0));
        const float v = -1024 * l2;
        sinLogTable[i] = (uint16_t)floor((double)v + 0.5);
    }

    bitReso = SINEXP_TABLESIZE;
    for(int i=0;i<SINEXP_TABLESIZE;i++) {
        float x1 = (pow(2, float(i)/bitReso)-1) * 4096;
        sinExpTable[i] = (uint16_t)floor((double)x1 + 0.5);
    }

    // axoloti-playground: mkiSinFast's tables (see their declaration).
    for (int phi = 0; phi < 4 * SINLOG_TABLESIZE; phi++) sinLogFull[phi] = sinLog((uint16_t)phi);
    for (int k = 0; k < SINEXP_TABLESIZE; k++) sinExpRev[k] = (uint16_t)(4096 + sinExpTable[k ^ 0x3FF]);

#ifdef MKIDEBUG
    char buffer[4096];
    int pos = 0;
    
    TRACE("****************************************");
    for(int i=0;i<SINLOG_TABLESIZE;i++) {
        pos += sprintf(buffer+pos, "%d ", sinLogTable[i]);
        if ( pos > 90 ) {
            TRACE("SINLOGTABLE: %s" ,buffer);
            buffer[0] = 0;
            pos = 0;
        }
    }
    TRACE("SINLOGTABLE: %s", buffer);
    buffer[0] = 0;
    pos = 0;
    TRACE("----------------------------------------");    
    for(int i=0;i<SINEXP_TABLESIZE;i++) {
        pos += sprintf(buffer+pos, "%d ", sinExpTable[i]);
        if ( pos > 90 ) {
            TRACE("SINEXTTABLE: %s" ,buffer);
            buffer[0] = 0;
            pos = 0;
        }
    }
    TRACE("SINEXTTABLE: %s", buffer);
    TRACE("****************************************");
#endif
}

inline int32_t mkiSin(int32_t phase, uint16_t env) {
    uint16_t expVal = sinLog(phase >> (22 - SINLOG_BITDEPTH)) + (env);
    //int16_t expValShow = expVal;
    
    const bool isSigned = expVal & NEGATIVE_BIT;
    expVal &= ~NEGATIVE_BIT;
    
    const uint16_t SINEXP_FILTER = 0x3FF;
    uint16_t result = 4096 + sinExpTable[( expVal & SINEXP_FILTER ) ^ SINEXP_FILTER];
    
    //uint16_t resultB4 = result;
    result >>= ( expVal >> 10 ); // exp
    
#ifdef MKIDEBUG
    if ( ( time(NULL) % 5 ) == 0 ) {
        if ( expValShow < 0 ) {
            expValShow = (expValShow + 0x7FFF) * -1;
        }
        //TRACE(",%d,%d,%d,%d,%d,%d", phase >> (22 - SINLOG_BITDEPTH), env, expValShow, ( expVal & SINEXP_FILTER ) ^ SINEXP_FILTER, resultB4, result);
    }
#endif
    
    if( isSigned )
        return (-result - 1) << 13;
    else
        return result << 13;
}

// axoloti-playground: mkiSin without branches, the same value for every
// (phase, env) (tests/test_dexed.cpp checks all 4096 x 65536 that matter).
// On the board Mark I took 1.6x the cycles of msfa's kernel (the quadrant
// switch and the sign branch per sample) and six voices reached 108 % DSP.
//  - sinLog(phase >> 12) reads only bits 0..11 of its 16-bit argument, i.e.
//    bits 12..23 of phase: sinLogFull[(phase >> 12) & 4095] is the same value.
//  - 4096 + sinExpTable[(e & 0x3FF) ^ 0x3FF] is sinExpRev[e & 0x3FF].
//  - The sign: for a 16-bit result r promoted to int, upstream returns
//    (-r - 1) << 13 when signed; -r - 1 = ~r = r ^ -1 in two's complement,
//    so ((int)r ^ s) << 13 with s = 0 or -1 gives both cases.
static inline int32_t mkiSinFast(int32_t phase, uint16_t env) {
    uint16_t expVal = (uint16_t)(sinLogFull[(phase >> (22 - SINLOG_BITDEPTH)) & (4 * SINLOG_TABLESIZE - 1)] + env);
    const int32_t s = -(int32_t)(expVal >> 15);
    expVal &= 0x7FFF;
    const uint16_t result = (uint16_t)(sinExpRev[expVal & 0x3FF] >> (expVal >> 10));
    return ((int32_t)result ^ s) << 13;
}

// axoloti-playground: big level changes within a block ramp in amplitude.
// Upstream ramps an operator's attenuation (1/1024 octave units) linearly
// over the block: linear in decibels. From silence to a note's attack level
// (14 octaves in one block) the amplitude stays near 0 for most of the block
// and rises within its last 2-3 samples: with 16-sample blocks (Dexed: 64)
// every note start clicked (Nuno, 2026-12-02; host render: the largest step
// at an onset up to 4x the largest anywhere later in the note). So when the
// attenuation changes by more than kMkiJump (6 dB) in one block (onsets, very
// fast envelopes, stolen voices), the amplitude is ramped linearly between
// the block's ends, as msfa's Modern engine does; otherwise upstream's ramp
// runs unchanged. The ends' amplitudes come from Mark I's own exp table
// (mkiAmp); the attenuation of each sample from mkiLog2 (error under 2e-5
// octave, 0.02 unit; tests/test_dexed.cpp checks it), and the last sample
// is the block's end level exactly.
static const int32_t kMkiJump = 1024;
static inline bool mkiJump(int32_t g1, int32_t g2) {
    const int32_t d = g2 - g1;
    return d > kMkiJump || d < -kMkiJump;
}
static inline float mkiAmp(int32_t att) {  // 0 .. 8189
    if (att < 0) att = 0;
    if (att >= (16 << 10)) return 0.0f;
    return (float)(sinExpRev[att & 0x3FF] >> (att >> 10));
}
static inline float mkiLog2(float x) {  // x > 0, normal
    union { float f; uint32_t u; } v;
    v.f = x;
    const float e = (float)((int32_t)((v.u >> 23) & 255) - 127);
    v.u = (v.u & 0x007FFFFFu) | 0x3F800000u;  // the mantissa m, in [1, 2)
    // log2 m = (2 / ln 2) atanh s, s = (m - 1)/(m + 1) in [0, 1/3):
    // (2 / ln 2)(s + s^3/3 + s^5/5 + s^7/7) leaves out at most
    // (2 / ln 2) s^9 / (9 (1 - s^2)) <= (2 / ln 2)(1/3)^9 / 8 < 2e-5.
    const float s = (v.f - 1.0f) / (v.f + 1.0f), s2 = s * s;
    return e + 2.88539008f * s * (1.0f + s2 * (1.0f / 3.0f + s2 * (1.0f / 5.0f + s2 * (1.0f / 7.0f))));
}
static void mkiLinRamp(int32_t g1, int32_t g2, uint16_t *att) {
    const float a1 = mkiAmp(g1), a2 = mkiAmp(g2), l0 = mkiLog2(mkiAmp(0));
    for (int i = 0; i < N - 1; i++) {
        const float a = a1 + (a2 - a1) * (float)(i + 1) * (1.0f / N);
        int32_t g = ENV_MAX;
        if (a >= 1.0f) g = (int32_t)(1024.0f * (l0 - mkiLog2(a)) + 0.5f);
        att[i] = (uint16_t)(g < 0 ? 0 : (g > ENV_MAX ? ENV_MAX : g));
    }
    att[N - 1] = (uint16_t)g2;
}
// One operator's attenuations over a block: upstream's ramp (sample i gets
// g1 + (i + 1) dgain, as its loops compute it), or mkiLinRamp for a jump.
static void mkiBlockAtt(int32_t g1, int32_t g2, uint16_t *att) {
    if (mkiJump(g1, g2)) { mkiLinRamp(g1, g2, att); return; }
    const int32_t dgain = (g2 - g1 + (N >> 1)) >> LG_N;
    int32_t g = g1;
    for (int i = 0; i < N; i++) { g += dgain; att[i] = (uint16_t)g; }
}
// compute_fb2/3's ops 1 and 2: upstream holds the new level (g2) for the
// whole block; a jump from the previous level (g1) ramps instead.
static void mkiHoldAtt(int32_t g1, int32_t g2, uint16_t *att) {
    if (mkiJump(g1, g2)) { mkiLinRamp(g1, g2, att); return; }
    for (int i = 0; i < N; i++) att[i] = (uint16_t)g2;
}

void EngineMkI::compute(int32_t *output, const int32_t *input,
                        int32_t phase0, int32_t freq,
                        int32_t gain1, int32_t gain2, bool add) {
    int32_t dgain = (gain2 - gain1 + (N >> 1)) >> LG_N;
    int32_t gain = gain1;
    int32_t phase = phase0;
    const int32_t *adder = add ? output : zeros;

    if (mkiJump(gain1, gain2)) {  // axoloti-playground: see mkiLinRamp
        uint16_t att[N];
        mkiLinRamp(gain1, gain2, att);
        for (int i = 0; i < N; i++) {
            output[i] = mkiSinFast((phase+input[i]), att[i]) + adder[i];
            phase += freq;
        }
        return;
    }
    for (int i = 0; i < N; i++) {
        gain += dgain;
        int32_t y = mkiSinFast((phase+input[i]), gain);
        output[i] = y + adder[i];
        phase += freq;
    }
    
}

void EngineMkI::compute_pure(int32_t *output, int32_t phase0, int32_t freq,
                             int32_t gain1, int32_t gain2, bool add) {
    int32_t dgain = (gain2 - gain1 + (N >> 1)) >> LG_N;
    int32_t gain = gain1;
    int32_t phase = phase0;
    const int32_t *adder = add ? output : zeros;

    if (mkiJump(gain1, gain2)) {  // axoloti-playground: see mkiLinRamp
        uint16_t att[N];
        mkiLinRamp(gain1, gain2, att);
        for (int i = 0; i < N; i++) {
            output[i] = mkiSinFast(phase, att[i]) + adder[i];
            phase += freq;
        }
        return;
    }
    for (int i = 0; i < N; i++) {
        gain += dgain;
        int32_t y = mkiSinFast(phase , gain);
        output[i] = y + adder[i];
        phase += freq;
    }
}

void EngineMkI::compute_fb(int32_t *output, int32_t phase0, int32_t freq,
                           int32_t gain1, int32_t gain2,
                           int32_t *fb_buf, int fb_shift, bool add) {
    int32_t dgain = (gain2 - gain1 + (N >> 1)) >> LG_N;
    int32_t gain = gain1;
    int32_t phase = phase0;
    const int32_t *adder = add ? output : zeros;
    int32_t y0 = fb_buf[0];
    int32_t y = fb_buf[1];

    if (mkiJump(gain1, gain2)) {  // axoloti-playground: see mkiLinRamp
        uint16_t att[N];
        mkiLinRamp(gain1, gain2, att);
        for (int i = 0; i < N; i++) {
            int32_t scaled_fb = (y0 + y) >> (fb_shift + 1);
            y0 = y;
            y = mkiSinFast((phase+scaled_fb), att[i]);
            output[i] = y + adder[i];
            phase += freq;
        }
    } else
    for (int i = 0; i < N; i++) {
        gain += dgain;
        int32_t scaled_fb = (y0 + y) >> (fb_shift + 1);
        y0 = y;
        y = mkiSinFast((phase+scaled_fb), gain);
        output[i] = y + adder[i];
        phase += freq;
    }

    fb_buf[0] = y0;
    fb_buf[1] = y;
}

// exclusively used for ALGO 6 with feedback
void EngineMkI::compute_fb2(int32_t *output, FmOpParams *parms, int32_t gain01, int32_t gain02, int32_t *fb_buf, int fb_shift) {
    int32_t phase[2];
    int32_t y0 = fb_buf[0];
    int32_t y = fb_buf[1];

    phase[0] = parms[0].phase;
    phase[1] = parms[1].phase;

    // axoloti-playground: per-sample attenuations (mkiBlockAtt). Upstream
    // holds op 1 at its new level for the whole block (dgain 0); here a jump
    // over kMkiJump from its previous level ramps in amplitude instead.
    const int32_t prev1 = parms[1].gain_out == 0 ? (ENV_MAX-1) : parms[1].gain_out;
    parms[1].gain_out = (ENV_MAX-(parms[1].level_in >> (28-ENV_BITDEPTH)));
    const int32_t new1 = parms[1].gain_out == 0 ? (ENV_MAX-1) : parms[1].gain_out;
    uint16_t att0[N], att1[N];
    mkiBlockAtt(gain01, gain02, att0);
    mkiHoldAtt(prev1, new1, att1);

    for (int i = 0; i < N; i++) {
        int32_t scaled_fb = (y0 + y) >> (fb_shift + 1);

        // op 0
        y0 = y;
        y = mkiSinFast(phase[0]+scaled_fb, att0[i]);
        phase[0] += parms[0].freq;

        // op 1
        y = mkiSinFast(phase[1]+y, att1[i]);
        phase[1] += parms[1].freq;

        output[i] = y;
    }
    fb_buf[0] = y0;
    fb_buf[1] = y;
}

// exclusively used for ALGO 4 with feedback
void EngineMkI::compute_fb3(int32_t *output, FmOpParams *parms, int32_t gain01, int32_t gain02, int32_t *fb_buf, int fb_shift) {
    int32_t phase[3];
    int32_t y0 = fb_buf[0];
    int32_t y = fb_buf[1];

    phase[0] = parms[0].phase;
    phase[1] = parms[1].phase;
    phase[2] = parms[2].phase;

    // axoloti-playground: per-sample attenuations, as compute_fb2.
    const int32_t prev1 = parms[1].gain_out == 0 ? (ENV_MAX-1) : parms[1].gain_out;
    const int32_t prev2 = parms[2].gain_out == 0 ? (ENV_MAX-1) : parms[2].gain_out;
    parms[1].gain_out = (ENV_MAX-(parms[1].level_in >> (28-ENV_BITDEPTH)));
    parms[2].gain_out = (ENV_MAX-(parms[2].level_in >> (28-ENV_BITDEPTH)));
    const int32_t new1 = parms[1].gain_out == 0 ? (ENV_MAX-1) : parms[1].gain_out;
    const int32_t new2 = parms[2].gain_out == 0 ? (ENV_MAX-1) : parms[2].gain_out;
    uint16_t att0[N], att1[N], att2[N];
    mkiBlockAtt(gain01, gain02, att0);
    mkiHoldAtt(prev1, new1, att1);
    mkiHoldAtt(prev2, new2, att2);

    for (int i = 0; i < N; i++) {
        int32_t scaled_fb = (y0 + y) >> (fb_shift + 1);

        // op 0
        y0 = y;
        y = mkiSinFast(phase[0]+scaled_fb, att0[i]);
        phase[0] += parms[0].freq;

        // op 1
        y = mkiSinFast(phase[1]+y, att1[i]);
        phase[1] += parms[1].freq;

        // op 2
        y = mkiSinFast(phase[2]+y, att2[i]);
        phase[2] += parms[2].freq;

        output[i] = y;
    }
    fb_buf[0] = y0;
    fb_buf[1] = y;
}

void EngineMkI::render(int32_t *output, FmOpParams *params, int algorithm, int32_t *fb_buf, int32_t feedback_shift) {
    const int kLevelThresh = ENV_MAX-100;
    FmAlgorithm alg = algorithms[algorithm];
    bool has_contents[3] = { true, false, false };
    bool fb_on = feedback_shift < 16;

    switch(algorithm) {
        case 3 : case 5 :
            if ( fb_on )
                alg.ops[0] = 0xc4;
    }
    
    for (int op = 0; op < 6; op++) {
        int flags = alg.ops[op];
        bool add = (flags & OUT_BUS_ADD) != 0;
        FmOpParams &param = params[op];
        int inbus = (flags >> 4) & 3;
        int outbus = flags & 3;
        int32_t *outptr = (outbus == 0) ? output : buf_[outbus - 1].get();
        int32_t gain1 = param.gain_out == 0 ? (ENV_MAX-1) : param.gain_out;
        int32_t gain2 = ENV_MAX-(param.level_in >> (28-ENV_BITDEPTH));
        param.gain_out = gain2;
        
        if (gain1 <= kLevelThresh || gain2 <= kLevelThresh) {
            
            if (!has_contents[outbus]) {
                add = false;
            }
            
            if (inbus == 0 || !has_contents[inbus]) {
                // PG: this is my 'dirty' implementation of FB for 2 and 3 operators...
                if ((flags & 0xc0) == 0xc0 && fb_on) {
                    switch ( algorithm ) {
                        // three operator feedback, process exception for ALGO 4
                        case 3 :
                            compute_fb3(outptr, params, gain1, gain2, fb_buf, min((int)(feedback_shift+2), 16) /* axoloti-playground: (int), newlib int32_t is long */);
                            params[1].phase += params[1].freq << LG_N; // hack, we already processed op-5 - op-4
                            params[2].phase += params[2].freq << LG_N; // yuk yuk
                            op += 2; // ignore the 2 other operators
                            break;
                        // two operator feedback, process exception for ALGO 6
                        case 5 :
                            compute_fb2(outptr, params, gain1, gain2, fb_buf, min((int)(feedback_shift+2), 16) /* axoloti-playground: (int), newlib int32_t is long */);
                            params[1].phase += params[1].freq << LG_N;  // yuk, hack, we already processed op-5
                            op++; // ignore next operator;
                            break;
                        case 31 :
                            // one operator feedback, process exception for ALGO 32
                            compute_fb(outptr, param.phase, param.freq, gain1, gain2, fb_buf, min((int)(feedback_shift+2), 16) /* axoloti-playground: (int), newlib int32_t is long */, add);
                            break;
                        default:
                            // one operator feedback, normal process
                            compute_fb(outptr, param.phase, param.freq, gain1, gain2, fb_buf, feedback_shift, add);
                            break;
                    }
                } else {
                    compute_pure(outptr, param.phase, param.freq, gain1, gain2, add);
                }
            } else {
                compute(outptr, buf_[inbus - 1].get(), param.phase, param.freq, gain1, gain2, add);
            }
            
            has_contents[outbus] = true;
        } else if (!add) {
            has_contents[outbus] = false;
        }
        param.phase += param.freq << LG_N;
    }
}

