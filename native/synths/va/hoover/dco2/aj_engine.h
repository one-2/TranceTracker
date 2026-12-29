// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 Conte Audio Lab
// From DCO-2 app/engine/aj_engine.h (../README.md). Changed 2026-12-29 for TranceTracker: cut to what one voice uses.

/* DCO-2's engine: the Alpha Juno-2's OS (v2.5U) and a model of its voice board.
 *
 * Exact (aj_os.cpp, a port of the models engine.py, env.py and control.py, which equal the OS in the 8031
 * emulator): the sound engine's tick on the OS's own 256 bytes of internal RAM (LFOs, delay, envelopes,
 * every CV and DCO word).
 *
 * Modelled (aj_dco.cpp, marked MODEL where a constant is a choice): the MB87123 DCO's waves (mb87123.py), the IR3R05
 * VCF (ir3r05.py, fitted to recordings) and VCA, the HPF (hpf.py, exact for the schematic's parts). */
#pragma once
#include <cstdint>

namespace synth::va::dco2 {

#define AJ_VOICES 6
#define AJ_TONE_BYTES 31       /* the packed tone record */
#define AJ_DAC_CHANNELS 16

/* ------------------------------------------------------------------ the OS's tables --- */
typedef struct {
    uint16_t time[128];        /* envelope and LFO time coefficients */
    uint8_t curve[128];        /* a 0-127 response curve (depths, volume) */
    uint8_t porta[128];        /* portamento time to rate */
    uint16_t word[107];        /* the DCO word at each semitone */
    uint16_t slope[107];       /* the difference to the next semitone */
} aj_rom_t;

extern const aj_rom_t AJ_OWN_ROM;   /* aj_tables.cpp */

/* ------------------------------------------------------------------ the OS (aj_os.cpp) --- */
/* What one half of the main loop wrote: every DAC channel, the DCO words, $C00C twice (early in the tick and halfway),
 * the wave switches and the latch. */
typedef struct {
    uint16_t dac[AJ_DAC_CHANNELS];
    uint16_t word[AJ_VOICES];
    uint8_t pw[2];
    uint8_t c00e, c00f;        /* SUB << 5 | SAW << 2 | PULSE; RANGE << 4 | SUB LEVEL << 2 | NOISE LEVEL */
    uint8_t latch;             /* $D000: bit 4 CHORUS, bits 5-6 HPF, bits 0-3 LEDs */
} aj_writes_t;

typedef struct {
    uint8_t ram[256];          /* the 80C32's internal RAM, at the OS's own addresses */
    const aj_rom_t *rom;
} aj_os_t;

#define AJ_RAM_MASTER_TUNE 0x6E   /* 0x80: A4 = 442.0 Hz; 0x6C: 440.0 */
void aj_os_init(aj_os_t *os, const aj_rom_t *rom);   /* as after boot */
void aj_os_note_on(aj_os_t *os, int note, int velocity);
void aj_os_note_off(aj_os_t *os);
/* one half of the main loop: voices D and E's VCAs, the wave switches and the latch, then the sound engine's tick */
void aj_os_half_loop(aj_os_t *os, aj_writes_t *w);
void aj_os_tick(aj_os_t *os, aj_writes_t *w);
void aj_os_set_tone(aj_os_t *os, const uint8_t rec[AJ_TONE_BYTES]);   /* unpacks the record: no restart */

/* ------------------------------------------------------------------ the voice board (aj_dco.cpp) --- */
#define AJ_TICK_CYCLES_A 4018  /* the two halves of the main loop, in machine cycles (1 us at 12 MHz): the */
#define AJ_TICK_CYCLES_B 4108  /* emulator's most common lengths (the panel's code moves them by a few cycles) */

/* The pitch scale: a word is an increment at the DCO's 12 MHz clock, 2^27 a cycle at 8'. */
#define AJ_HZ_PER_WORD_8 (12.0e6f / 134217728.0f)

typedef struct {
    float fc_at_cv_0, cv_per_octave;      /* the cutoff law (ir3r05.py) */
    float k_at_cv_0, k_per_full_scale, k_max;
    float hz_per_word_8;
} aj_model_t;

/* The MB87123's waves (mb87123.py): the wave's shape is one table of breakpoints over the 10-bit counter, rebuilt when
 * the registers change. It is read band-limited: the waves are piecewise linear in the counter, so each jump gets a
 * polyBLEP and each change of slope a polyBLAMP (one sample of latency). */
#define AJ_MAX_BREAKS 80
#define AJ_FRAC 22             /* the counter's fraction bits */
typedef struct {
    uint32_t pos;              /* the counter position, 10 bits on top of 22 fraction bits */
    float jump, slope;         /* the value's jump; the slope's change, per count */
} aj_break_t;

typedef struct {
    uint8_t c00e, c00f, pw;
    uint8_t pulse, saw, sub;   /* the registers' fields */
    float sub_level, noise_level;
    int nbreak;
    aj_break_t brk[AJ_MAX_BREAKS];
} aj_wave_t;

typedef struct {
    uint32_t phase;            /* the counter, 10 bits on top of 22 fraction bits */
    uint32_t inc;
    int next;                  /* the next breakpoint's index */
    float prev;                /* the previous sample, still taking corrections */
} aj_dco_t;

typedef struct {
    float s[4];                /* the four one-pole stages' states (TPT) */
    float hp_x, hp_y;          /* the 6 Hz coupling high-pass (C20 into R23 + R24) */
} aj_vcf_t;

typedef struct {
    float b[3], a[3];          /* the HPF's biquad (hpf.py bilinear) */
    float x1, x2, y1, y2;
} aj_hpf_t;

void aj_hpf_coefs(int setting, float rate, float b[3], float a[3]);
float aj_hpf_step(aj_hpf_t *h, float x);
float aj_cutoff_hz(float vcf_cv);
float aj_feedback(float res_cv);
float aj_dco_hz(uint16_t word, int range_code);
void aj_wave_set(aj_wave_t *w, uint8_t c00e, uint8_t c00f, uint8_t pw);
float aj_wave_level(const aj_wave_t *w, uint32_t counter);   /* the naive wave at an integer counter */
void aj_dco_start(aj_dco_t *d, const aj_wave_t *w);           /* after the wave changed: find the next breakpoint */
float aj_dco_next(aj_dco_t *d, const aj_wave_t *w);           /* one band-limited sample */
float aj_vcf_step(aj_vcf_t *f, float x, float g, float k);

}  // namespace synth::va::dco2
