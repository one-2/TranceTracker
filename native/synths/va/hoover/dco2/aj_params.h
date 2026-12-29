// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 Conte Audio Lab
// From DCO-2 app/engine/aj_params.h (../README.md). Changed 2026-12-29 for TranceTracker: only the parameter numbers, the program and the encoder.

#pragma once
#include <cstdint>

#include "aj_engine.h"

namespace synth::va::dco2 {

/* the parameters by their number on the dial, less one */
enum {
    P_DCO_RANGE, P_DCO_LFO, P_DCO_ENV, P_DCO_ENV_MODE, P_DCO_AFTER, P_BEND_RANGE,
    P_PULSE, P_SAW, P_SUB, P_SUB_LEVEL, P_NOISE, P_PW_DEPTH, P_PWM_RATE,
    P_HPF, P_CUTOFF, P_RESO, P_VCF_ENV, P_VCF_ENV_MODE, P_VCF_LFO, P_VCF_KEY, P_VCF_AFTER,
    P_VCA_LEVEL, P_VCA_ENV_MODE, P_VCA_AFTER, P_CHORUS, P_CHORUS_RATE, P_LFO_RATE, P_LFO_DELAY,
    P_T1, P_L1, P_T2, P_L2, P_T3, P_L3, P_T4, P_ENV_KEY,
    AJ_NPARAM
};

#define AJ_NAME_LEN 10
typedef struct {
    uint8_t p[AJ_NPARAM];      /* as the dial shows them: 0-127, 0-15 for the four-bit ones, 0-12 BENDER RANGE */
    char name[AJ_NAME_LEN + 1];   /* the tone's charset (AJ_CHARS), space padded */
} aj_program_t;

/* the record (AJ_TONE_BYTES; a bulk dump's 32nd byte is zero) */
void aj_program_encode(const aj_program_t *p, uint8_t rec[AJ_TONE_BYTES]);

}  // namespace synth::va::dco2
