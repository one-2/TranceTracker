// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 Conte Audio Lab
// From DCO-2 app/engine/aj_voice.c (../README.md). Changed 2026-12-29 for TranceTracker: kept are the laws, the HPF, the DCO and the VCF;
// the six-voice synth, the chorus and the decimator are removed (../engine.cpp runs one voice). aj_model is const.

#include "aj_engine.h"
#include "aj_math.h"

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4146 4244 4245 4305 4310 4389 4456)
#endif

namespace synth::va::dco2 {

static const aj_model_t aj_model = {
    11.2f, 360.0f,             /* ir3r05.py: the cutoff at CV 0, DAC steps per octave */
    1.0f, 2.5f, 3.98f,         /* ir3r05.py: the feedback at CV 0, per full scale, its ceiling */
    AJ_HZ_PER_WORD_8,          /* the pitch scale: the DCO's clock */
};

#define FRAC AJ_FRAC

/* ------------------------------------------------------------------ laws --- */

float aj_cutoff_hz(float vcf_cv) { return aj_model.fc_at_cv_0 * aj_exp2f(vcf_cv / aj_model.cv_per_octave); }

float aj_feedback(float res_cv)
{
    float k = aj_model.k_at_cv_0 + aj_model.k_per_full_scale * res_cv / 4096.0f;
    return k < aj_model.k_max ? k : aj_model.k_max;
}

float aj_dco_hz(uint16_t word, int range_code)
{
    static const float octave[4] = {2.0f, 1.0f, 0.5f, 0.25f};   /* 4' 8' 16' 32' */
    return (float)word * aj_model.hz_per_word_8 * octave[range_code & 3];
}

/* ------------------------------------------------------------------ the HPF (hpf.py) --- */

#define R11 27e3f
#define R16 1e6f
#define R17 1e6f
#define R18 47e3f
#define R19 10e3f
#define R20 47e3f
#define C5 0.015e-6f
#define C6 0.0047e-6f
#define C7 0.1e-6f
#define C10 100e-12f

/* the s-domain transfer function's coefficients, s^2 s 1: -Zf(s) Y(s), Zf = R18 / (1 + s R18 C10) */
static void hpf_analog(int setting, float num[3], float den[3])
{
    float yn1, yn0, yd1, yd0;                  /* Y = (yn1 s + yn0) / (yd1 s + yd0) */
    if (setting == 0) {                        /* X0 (1/R20) and Y0's low-pass, R11-C7-R19 */
        yn1 = R11 * R19 * C7, yn0 = R11 + R19 + R20;
        yd1 = R20 * R11 * R19 * C7, yd0 = R20 * (R11 + R19);
    } else if (setting == 1) {
        yn1 = 0.0f, yn0 = 1.0f, yd1 = 0.0f, yd0 = R20;
    } else {                                   /* C into R (to ground) and R20 */
        float c = setting == 2 ? C5 : C6, r = setting == 2 ? R16 : R17;
        yn1 = c, yn0 = 0.0f, yd1 = R20 * c, yd0 = R20 / r + 1.0f;
    }
    num[0] = 0.0f, num[1] = -R18 * yn1, num[2] = -R18 * yn0;
    den[0] = R18 * C10 * yd1, den[1] = R18 * C10 * yd0 + yd1, den[2] = yd0;
}

void aj_hpf_coefs(int setting, float rate, float b[3], float a[3])
{
    float num[3], den[3], k = 2.0f * rate, kk = k * k, a0;
    hpf_analog(setting & 3, num, den);
    a0 = den[0] * kk + den[1] * k + den[2];
    b[0] = (num[0] * kk + num[1] * k + num[2]) / a0;
    b[1] = (2.0f * num[2] - 2.0f * num[0] * kk) / a0;
    b[2] = (num[0] * kk - num[1] * k + num[2]) / a0;
    a[0] = 1.0f;
    a[1] = (2.0f * den[2] - 2.0f * den[0] * kk) / a0;
    a[2] = (den[0] * kk - den[1] * k + den[2]) / a0;
}

float aj_hpf_step(aj_hpf_t *h, float x)
{
    float y = h->b[0] * x + h->b[1] * h->x1 + h->b[2] * h->x2 - h->a[1] * h->y1 - h->a[2] * h->y2;
    h->x2 = h->x1, h->x1 = x, h->y2 = h->y1, h->y1 = y;
    return y;
}

/* ------------------------------------------------------------------ the DCO (mb87123.py) --- */

static int cbit(uint32_t c, int k) { return (int)(c >> k & 1); }

/* the wave on a stretch where the counter's bits are those of c and the PWM gate is `gate`: const + saw_on x ramp */
static float wave_const(const aj_wave_t *w, uint32_t c, int gate, int *saw_on)
{
    int b4 = cbit(c, 4), b5 = cbit(c, 5), b6 = cbit(c, 6), b7 = cbit(c, 7), b8 = cbit(c, 8), b9 = cbit(c, 9);
    int pulse = 0, saw = 0, sub = 0;
    switch (w->pulse) {
    case 1: pulse = b7; break;
    case 2: pulse = b7 & b6; break;
    case 3: pulse = b7 & gate; break;
    default: break;
    }
    switch (w->saw) {
    case 1: saw = 1; break;
    case 2: saw = b6; break;
    case 3: saw = gate; break;
    case 4: saw = b4; break;
    case 5: saw = b6 & b4; break;
    default: break;
    }
    switch (w->sub) {
    case 0: sub = b8; break;
    case 1: sub = b8 & b7; break;
    case 2: sub = b8 & b6; break;
    case 3: sub = b8 & b5; break;
    case 4: sub = b9; break;
    case 5: sub = b9 & b8; break;
    default: break;
    }
    *saw_on = saw;
    return (float)pulse + (float)sub * w->sub_level;
}

/* the PWM gate at a position in half counts: high from pw / 2 counts into each half cycle on */
static int gate_at(const aj_wave_t *w, uint32_t half_counts) { return (int)(half_counts % 256u) >= (int)w->pw; }

float aj_wave_level(const aj_wave_t *w, uint32_t counter)
{
    int saw;
    float k;
    counter &= 0x3FF;
    k = wave_const(w, counter, gate_at(w, counter * 2u), &saw);
    return k + (float)saw * (float)(counter & 0xFF) / 256.0f;
}

/* the value (continuous ramp) just before (side -1) or after (+1) a position in half counts */
static float value_beside(const aj_wave_t *w, uint32_t x2, int side, int *saw)
{
    uint32_t q = (x2 * 2u + 4096u + (uint32_t)side) % 4096u;   /* in quarter counts: never on a breakpoint */
    float k = wave_const(w, q / 4u, gate_at(w, q / 2u), saw);
    float ramp = (float)((x2 % 512u)) / 512.0f;                       /* the saw: (x mod 256) / 256 */
    if (side < 0 && x2 % 512u == 0)
        ramp = 1.0f;
    return k + (float)*saw * ramp;
}

void aj_wave_set(aj_wave_t *w, uint8_t c00e, uint8_t c00f, uint8_t pw)
{
    uint32_t block, off, gate_off = pw;        /* the gate's threshold in half counts within each 128 */
    w->c00e = c00e, w->c00f = c00f, w->pw = pw;
    w->pulse = c00e & 3, w->saw = c00e >> 2 & 7, w->sub = c00e >> 5 & 7;
    w->sub_level = (float)(c00f >> 2 & 3) / 3.0f;
    w->noise_level = (float)(c00f & 3) / 3.0f;
    w->nbreak = 0;
    for (block = 0; block < 8; block++) {
        for (off = 0; off < 256; off++) {      /* half counts: multiples of 16 counts, and the gate's threshold */
            uint32_t x2 = block * 256u + off;
            int sa, sb;
            float jump, slope;
            if (off % 32u != 0 && off != gate_off)
                continue;
            jump = value_beside(w, x2, 1, &sa) - value_beside(w, x2, -1, &sb);
            slope = (float)(sa - sb) / 256.0f;
            if (jump != 0.0f || slope != 0.0f) {
                aj_break_t *b = &w->brk[w->nbreak++];
                b->pos = x2 << (FRAC - 1);
                b->jump = jump;
                b->slope = slope;
            }
        }
    }
}

void aj_dco_start(aj_dco_t *d, const aj_wave_t *w)
{
    int i;
    d->next = 0;
    for (i = 0; i < w->nbreak; i++)            /* the first breakpoint past the counter */
        if (w->brk[i].pos > d->phase) {
            d->next = i;
            return;
        }
}

float aj_dco_next(aj_dco_t *d, const aj_wave_t *w)
{
    uint32_t p0 = d->phase, p1 = p0 + d->inc, c = p1 >> FRAC;
    int saw, n;
    float cur = wave_const(w, c, gate_at(w, p1 >> (FRAC - 1)), &saw), out;
    float inc = (float)d->inc, counts = inc * (1.0f / (float)(1u << FRAC));
    cur += (float)saw * (float)(p1 & ((256u << FRAC) - 1u)) * (1.0f / (float)(256u << FRAC));
    for (n = 0; n < w->nbreak; n++) {         /* each breakpoint once at most: a sample spans fewer */
        {
            const aj_break_t *b = &w->brk[d->next];
            uint32_t dist = b->pos - p0;       /* counts to the breakpoint, past the counter's wrap */
            float t, u, m;
            if (dist - 1u >= d->inc)
                break;          /* (dist 0: passed in the last sample) */
            t = (float)(d->inc - dist) / inc;  /* the sample's time after the breakpoint, 0-1 */
            u = 1.0f - t;
            m = b->slope * counts;             /* the slope's change, per sample */
            d->prev += b->jump * 0.5f * t * t + m * t * t * t * (1.0f / 6.0f);
            cur += -b->jump * 0.5f * u * u + m * u * u * u * (1.0f / 6.0f);
            if (++d->next == w->nbreak)
                d->next = 0;
        }
    }
    d->phase = p1;
    out = d->prev;
    d->prev = cur;
    return out;
}

/* ------------------------------------------------------------------ the VCF (ir3r05.py) --- */

/* the 4-pole low-pass with feedback k, zero-delay (trapezoidal, g = tan(pi fc / rate)); out: the passband 1 / (1 + k) */
float aj_vcf_step(aj_vcf_t *f, float x, float g, float k)
{
    float G = g / (1.0f + g), b = 1.0f - G, G2 = G * G, G4 = G2 * G2, u, v;
    float S = b * (G * G2 * f->s[0] + G2 * f->s[1] + G * f->s[2] + f->s[3]);
    int i;
    u = x - k * (G4 * x + S) / (1.0f + k * G4);
    for (i = 0; i < 4; i++) {
        v = (u - f->s[i]) * G;
        u = v + f->s[i];
        f->s[i] = u + v;
    }
    return u;
}

}  // namespace synth::va::dco2

#ifdef _MSC_VER
#pragma warning(pop)
#endif
