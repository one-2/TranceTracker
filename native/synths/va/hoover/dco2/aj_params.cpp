// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 Conte Audio Lab
// From DCO-2 app/engine/aj_params.c (../README.md). Changed 2026-12-29 for TranceTracker: only aj_program_encode and what it reads.

#include "aj_params.h"

#include <cstring>

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4146 4244 4245 4305 4310 4389 4456)
#endif

namespace synth::va::dco2 {

static const char AJ_CHARS[65] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 -";

/* bytes 0-2: two four-bit parameters each, high nibble first */
static const uint8_t NIBBLE[3][2] = {{P_DCO_AFTER, P_VCF_KEY}, {P_VCF_AFTER, P_VCA_AFTER}, {P_ENV_KEY, P_BEND_RANGE}};
/* bytes 3-20: one seven-bit parameter each */
static const uint8_t SEVEN[18] = {P_DCO_LFO, P_DCO_ENV, P_PW_DEPTH, P_PWM_RATE, P_CUTOFF, P_RESO, P_VCF_ENV,
                                  P_VCF_LFO, P_VCA_LEVEL, P_LFO_RATE, P_LFO_DELAY, P_T1, P_L1, P_T2, P_L2, P_T3,
                                  P_L3, P_T4};
/* the switch bits b00-b22, in bit 7 of bytes 4-26, most significant first: the parameter and its width */
static const uint8_t SWITCH[11][2] = {{P_CHORUS, 1},   {P_DCO_ENV_MODE, 2}, {P_VCF_ENV_MODE, 2}, {P_VCA_ENV_MODE, 2},
                                      {P_SUB, 3},      {P_SAW, 3},          {P_PULSE, 2},        {P_HPF, 2},
                                      {P_DCO_RANGE, 2}, {P_SUB_LEVEL, 2},   {P_NOISE, 2}};

static int char_index(char c)
{
    int i;
    for (i = 0; i < 64; i++)
        if (AJ_CHARS[i] == c)
            return i;
    return -1;
}

void aj_program_encode(const aj_program_t *p, uint8_t rec[AJ_TONE_BYTES])
{
    int i, k, bit = 0, rate = p->p[P_CHORUS_RATE];
    memset(rec, 0, AJ_TONE_BYTES);
    for (i = 0; i < 3; i++)
        rec[i] = (uint8_t)((p->p[NIBBLE[i][0]] & 0x0F) << 4 | (p->p[NIBBLE[i][1]] & 0x0F));
    for (i = 0; i < 18; i++)
        rec[3 + i] = (uint8_t)(p->p[SEVEN[i]] & 0x7F);
    for (i = 0; i < 11; i++) {
        int width = SWITCH[i][1], v = p->p[SWITCH[i][0]];
        for (k = width - 1; k >= 0; k--, bit++)
            rec[4 + bit] |= (uint8_t)((v >> k & 1) << 7);
    }
    for (i = 0; i < AJ_NAME_LEN; i++) {
        int c = char_index(p->name[i]);
        rec[21 + i] |= (uint8_t)(c < 0 ? 62 : c);    /* (a character outside the set: a space) */
    }
    for (k = 0; k < 4; k++)
        rec[27 + k] |= (uint8_t)((rate >> (2 * k) & 1) << 6 | (rate >> (2 * k + 1) & 1) << 7);
}

}  // namespace synth::va::dco2

#ifdef _MSC_VER
#pragma warning(pop)
#endif
