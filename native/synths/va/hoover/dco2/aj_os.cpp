// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 Conte Audio Lab
// From DCO-2 app/engine/aj_os.c (../README.md). Changed 2026-12-29 for TranceTracker: the ROM loader, the MIDI interrupt, the note
// queue, the voice allocator, hold and tone presets are removed; one note goes to voice 1 (aj_os_note_on). The tick's
// arithmetic is unchanged.

/* A model of the Alpha Juno-2's behaviour, written from our own research notes: a port of the models engine.py (the
 * tick, `$0800`), env.py (the envelope, `$0D62`) and control.py (the MIDI interrupt `$2975`, the queue consumer
 * `$0281`, the tone load `$2CB2`), reproducing the same results step by step. No Roland code is used here. Those
 * models equal the OS in the 8031 emulator; tools/check_firmware.py checks this port
 * against them tick by tick, and tests/test_engine.c keeps a checksum of that comparison. Mono mode and chord memory
 * are not modelled: a mono-on message only turns all notes off. */
#include "aj_engine.h"

#include <cstring>

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4146 4244 4245 4305 4310 4389 4456)
#endif

namespace synth::va::dco2 {

/* internal RAM */
enum {
    QUEUE = 0x80, QUEUE_END = 0x9C, QUEUE_WRITE = 0x1E, QUEUE_READ = 0x1F, LAST_STATUS = 0x53,
    TARGET = 0xC8, KEY = 0xCF, VELOCITY = 0xDC, FREE = 0xD5,
    GATES = 0x54, KEYS = 0x55, ENV_FLAGS = 0x24, ATTACK_DONE = 0x25, T2_DONE = 0x26,
    FLAGS_20 = 0x20, FLAGS_21 = 0x21, FLAGS_22 = 0x22, DIRS = 0x23, HOLD_FLAGS = 0x27, FLAGS_28 = 0x28,
    FLAGS_29 = 0x29, MODE = 0x2A, FLAGS_2E = 0x2E, SWITCHES = 0x2F, WAVES = 0x30, RANGES = 0x31, CHORUS_RATE = 0x32,
    TONE = 0x33, MODULATION = 0x72, PORTA_TIME = 0x6C, VOLUME = 0x71, BENDER = 0x73, AFTERTOUCH = 0x74,
    PRESET_BEND = 0x6F, PROGRAM = 0x7B, TONE_NUMBER = 0x7C, PITCH = 0x5F, LEVEL = 0xE8, OUTPUT = 0xF4
};
#define LOWEST_PITCH 0x3BB6    /* the pitch (note.fraction) that is the word table's semitone 0 */
#define SEMITONES 0x6B

static int bit(const uint8_t *ram, int a, int b) { return ram[a] >> b & 1; }

static void setbit(uint8_t *ram, int a, int b, int on)
{
    if (on)
        ram[a] = (uint8_t)(ram[a] | 1 << b);
    else
        ram[a] = (uint8_t)(ram[a] & ~(1 << b));
}

static int w16(const uint8_t *ram, int hi, int lo) { return ram[hi] << 8 | ram[lo]; }

static void put16(uint8_t *ram, int hi, int lo, int v)
{
    ram[hi] = (uint8_t)(v >> 8);
    ram[lo] = (uint8_t)v;
}

/* ------------------------------------------------------------------ the envelope (env.py) --- */

static int target(int level) { return level << 8 | ((2 * level + 1) & 0xFF); }

/* T' in 8 bits (`$0F0E`): 0 when it is 0 or negative, else 1-127 */
static int scaled_time(int t, int key_follow, int note)
{
    int r3 = key_follow << 4;
    int a = (((r3 >> 2) & 0x3F) - ((r3 * note) >> 8)) & 0xFF;
    int r = (a + t) & 0xFF;
    if ((a ^ r) & (t ^ r) & 0x80)
        return 127;
    if (r == 0 || (r & 0x80))
        return 0;
    return r;
}

/* `$0EF1`: the 16 x 16 product's top half, without the low partial product */
static int env_mul(int level, int k)
{
    int lh = level >> 8, ll = level & 0xFF, kh = k >> 8, kl = k & 0xFF;
    return (kh * lh + ((ll * kh) >> 8) + ((kl * lh) >> 8)) & 0xFFFF;
}

typedef struct {
    int t1, l1, t2, l2, t3, l3, t4, key_follow;
} env_params_t;

typedef struct {
    int level, attack_done, t2_done;
} env_state_t;

static void env_attack(const aj_rom_t *rom, env_state_t *s, const env_params_t *p, int note)
{
    int goal = target(p->l1), ts = scaled_time(p->t1, p->key_follow, note);
    if (ts) {
        int nw = s->level + ((~rom->time[ts] & 0xFFFF) >> 1);
        if (nw > 0xFFFF)
            nw = 0x8000 | (nw & 0xFF);
        if (nw < goal) {
            s->level = nw;
            return;
        }
    }
    s->level = goal;
    s->attack_done = 1;
}

static void env_t2(const aj_rom_t *rom, env_state_t *s, const env_params_t *p, int note)
{
    int goal = target(p->l2), ts = scaled_time(p->t2, p->key_follow, note);
    if (ts) {
        int step = (~rom->time[ts] & 0xFFFF) >> 1, nw;
        if (s->level >= goal) {
            nw = s->level - step;
            if (nw < 0)
                nw = 0;
            if (nw >= goal) {
                s->level = nw;
                return;
            }
        } else {
            nw = s->level + step;
            if (nw > 0xFFFF)
                nw = 0x8000 | (nw & 0xFF);
            if (nw < goal) {
                s->level = nw;
                return;
            }
        }
    }
    s->level = goal;
    s->t2_done = 1;
}

static void env_tick(const aj_rom_t *rom, env_state_t *s, const env_params_t *p, int gate, int note)
{
    if (!s->attack_done) {
        if (gate)
            env_attack(rom, s, p, note);
        else
            s->level = env_mul(s->level, rom->time[scaled_time(p->t4, p->key_follow, note)]);
    } else if (!s->t2_done) {
        env_t2(rom, s, p, note);
    } else {
        int goal = target(p->l3), k = rom->time[scaled_time(p->t3, p->key_follow, note)];
        if (s->level >= goal)
            s->level = (goal + env_mul(s->level - goal, k)) & 0xFFFF;
        else
            s->level = (goal - env_mul(goal - s->level, k)) & 0xFFFF;
    }
}

/* ------------------------------------------------------------------ the tick (engine.py) --- */

static int dac_7bit(int v) { return (129 * v >> 2) & 0xFFF; }
static int dac_16bit(int x) { return (x >> 3) & 0xFFF; }

/* the triangles' step: the complement of the time table's entry for 127 - rate * scale / 256 */
static int rate_step(const aj_rom_t *rom, int rate, int scale)
{
    int t = (0x7F - (rate * scale >> 8)) & 0xFF;
    return ~rom->time[((t << 1) & 0xFF) >> 1] & 0xFFFF;
}

static int vca(const uint8_t *ram, int v)
{
    if (bit(ram, SWITCHES, 0)) {               /* gate mode: velocity (or full) while the key is down */
        int x = bit(ram, SWITCHES, 1) ? ram[VELOCITY + v] : 0x7F;
        int hi = ((x >> 1) | 0x40) + x, lo = (x & 1) * 128 + x;
        int val = ((hi << 8 | lo) >> 4) & 0xFFF;
        return (ram[ENV_FLAGS] >> v & 1) ? val : 0;
    }
    {
        int level = w16(ram, LEVEL + 1 + 2 * v, LEVEL + 2 * v), o, s;
        if (!bit(ram, SWITCHES, 1))
            return (level >> 3) & 0xFFF;
        o = w16(ram, OUTPUT + 1 + 2 * v, OUTPUT + 2 * v);
        s = (((level >> 1) + o) & 0xFFFF) >> 1;
        s = ((s + o) & 0xFFFF) >> 1;
        return (s >> 2) & 0xFFF;
    }
}

static void gates_and_lfo_delay(aj_os_t *os)
{
    uint8_t *ram = os->ram;
    int gates = bit(ram, FLAGS_22, 3) ? (ram[ENV_FLAGS] | ram[GATES]) : ram[GATES], amount, t, s;
    ram[ENV_FLAGS] = (uint8_t)gates;
    if (gates == 0) {
        setbit(ram, DIRS, 7, 1);               /* all keys up: the next key restarts the delay */
    } else if (bit(ram, DIRS, 7)) {
        ram[DIRS] &= 0x1F;
        ram[0x58] = ram[0x59] = 0;
    }
    if (bit(ram, DIRS, 5)) {
        amount = 0xFF;
    } else {
        t = ram[0x40];
        if (!bit(ram, DIRS, 6)) {              /* the wait: a 16-bit count, (complement of k) / 4 a tick */
            int step = (~os->rom->time[t & 0x7F] & 0xFFFF) >> 2;
            put16(ram, 0x58, 0x59, (w16(ram, 0x58, 0x59) + step) & 0xFFFF);
            if (!(ram[0x58] & 0xC0)) {
                ram[0x5A] = 0;
                return;
            }
            setbit(ram, DIRS, 6, 1);
            ram[0x58] = 0;
        }
        /* the fade-in: the amount rises by 256 - k's high byte a tick, to 255 */
        s = ram[0x58] + ((0x100 - (os->rom->time[t & 0x7F] >> 8)) & 0xFF);
        ram[0x58] = (uint8_t)s;
        if (s > 0xFF) {
            setbit(ram, DIRS, 5, 1);
            amount = 0xFF;
        } else {
            amount = s;
        }
    }
    ram[0x5A] = (uint8_t)amount;
}

static void portamento(aj_os_t *os)
{
    uint8_t *ram = os->ram;
    int step = os->rom->porta[ram[PORTA_TIME] & 0x7F] << 1;
    int glide = ram[PORTA_TIME] != 0 && bit(ram, MODE, 2), v;
    for (v = 0; v < AJ_VOICES; v++) {
        int hi = PITCH + 2 * v, lo = hi + 1;
        int goal = ram[TARGET + v] & 0x7F, cur = w16(ram, hi, lo), nw = goal << 8;
        if (glide) {
            if ((cur >> 8) < goal) {
                int up = cur + step;
                if (((up >> 8) & 0xFF) < goal)      /* the high byte wraps, as in the OS */
                    nw = up & 0xFFFF;
            } else {
                int down = cur - step;
                if (down >= 0 && (down >> 8) >= goal)
                    nw = down;
            }
        }
        put16(ram, hi, lo, nw);
    }
}

static void envelopes(aj_os_t *os)
{
    uint8_t *ram = os->ram;
    env_params_t p;
    int v;
    p.t1 = ram[0x41], p.l1 = ram[0x42], p.t2 = ram[0x43], p.l2 = ram[0x44];
    p.t3 = ram[0x45], p.l3 = ram[0x46], p.t4 = ram[0x47], p.key_follow = ram[0x35] >> 4;
    for (v = 0; v < AJ_VOICES; v++) {
        int b = 1 << v, o;
        env_state_t s;
        s.level = w16(ram, LEVEL + 1 + 2 * v, LEVEL + 2 * v);
        s.attack_done = (ram[ATTACK_DONE] & b) != 0;
        s.t2_done = (ram[T2_DONE] & b) != 0;
        env_tick(os->rom, &s, &p, (ram[ENV_FLAGS] & b) != 0, ram[PITCH + 2 * v]);
        put16(ram, LEVEL + 1 + 2 * v, LEVEL + 2 * v, s.level);
        if (s.attack_done)
            ram[ATTACK_DONE] = (uint8_t)(ram[ATTACK_DONE] | b);
        if (s.t2_done)
            ram[T2_DONE] = (uint8_t)(ram[T2_DONE] | b);
        o = (s.level * ram[VELOCITY + v]) >> 8;
        put16(ram, OUTPUT + 1 + 2 * v, OUTPUT + 2 * v, o);
    }
}

static int vca_aftertouch(const aj_os_t *os)
{
    const uint8_t *ram = os->ram;
    int after = (ram[0x34] & 0x0F) * 8 * ram[AFTERTOUCH];
    int base = (~os->rom->curve[~ram[VOLUME] & 0x7F] & 0x7F) * 0xC0;
    int x = (after + base) & 0xFFFF;
    if (x & 0x8000)
        x = 0x7FFF;
    return dac_16bit(x);
}

/* `$0CA5`: the DCO's pulse width, PW/PWM DEPTH alone or swept by the PWM triangle */
static int pulse_width(const uint8_t *ram, int tri)
{
    int depth = (ram[0x38] << 1) & 0xFF, a, pw;
    if (ram[0x39] == 0)
        return depth;
    a = bit(ram, DIRS, 2) ? (0x7F - tri) & 0xFF : (0x7F + tri) & 0xFF;
    pw = (a * depth) >> 8;
    return pw ? pw : 1;
}

/* a triangle at hi:lo, rising while dir_bit is clear; at the bottom it toggles sign_bit */
static void triangle(uint8_t *ram, int hi_a, int step, int dir_bit, int sign_bit)
{
    int acc = w16(ram, hi_a, hi_a + 1);
    if (!bit(ram, DIRS, dir_bit)) {
        acc += step;
        if (acc & 0x8000) {
            setbit(ram, DIRS, dir_bit, 1);
            acc = 0x7FFF;
        }
    } else {
        acc -= step;
        if (acc < 0) {
            acc = 0;
            setbit(ram, DIRS, dir_bit, 0);
            ram[DIRS] ^= (uint8_t)(1 << sign_bit);
        }
    }
    put16(ram, hi_a, hi_a + 1, acc & 0xFFFF);
}

static int pwm_triangle(aj_os_t *os)
{
    triangle(os->ram, 0x5B, rate_step(os->rom, os->ram[0x39], 0xD0), 3, 2);
    return pulse_width(os->ram, os->ram[0x5B]);
}

/* `$0C65`: $C00C again halfway through the PWM's next step (not stored) */
static int pwm_halfway(aj_os_t *os)
{
    const uint8_t *ram = os->ram;
    int step = rate_step(os->rom, ram[0x39], 0xD0) >> 1, acc = w16(ram, 0x5B, 0x5C), hi;
    if (!bit(ram, DIRS, 3)) {
        hi = (acc + step) >> 8;
        if (hi & 0x80)
            hi = ram[0x5B];
    } else {
        int nxt = acc - step;
        hi = nxt < 0 ? ram[0x5B] : nxt >> 8;
    }
    return pulse_width(ram, hi);
}

static int chorus_triangle(aj_os_t *os)
{
    uint8_t *ram = os->ram;
    int step = rate_step(os->rom, ram[CHORUS_RATE], 0xD0) >> 2, hi = ram[0x5D], lo = ram[0x5E], lo_out;
    if (!bit(ram, DIRS, 4)) {
        int s = lo + (step & 0xFF);
        lo_out = s & 0xFF;
        ram[0x5E] = (uint8_t)lo_out;
        hi = hi + (step >> 8) + (s >> 8);
        if (hi & 0x80) {
            setbit(ram, DIRS, 4, 1);
            hi = 0x7F;
            ram[0x5E] = 0xFF;
        }
    } else {
        int d = lo - (step & 0xFF);
        lo_out = d & 0xFF;
        ram[0x5E] = (uint8_t)lo_out;
        hi = hi - (step >> 8) - (d < 0 ? 1 : 0);
        if (hi < 0) {
            hi = 0;
            ram[0x5E] = 0;
            setbit(ram, DIRS, 4, 0);
        }
    }
    ram[0x5D] = (uint8_t)hi;
    return dac_16bit((hi << 8 | lo_out) & 0xFFFF);
}

/* depth (0-127) times the LFO, signed by the LFO's half-cycle: 10 bits */
static int lfo_term(const uint8_t *ram, int depth)
{
    int m = ((depth * w16(ram, 0x56, 0x57)) >> 8 >> 4) & 0x3FF;
    return bit(ram, DIRS, 0) ? m : -m;
}

/* The tick keeps two values by direct addressing at $CA and $CC-$CD: the 80C32's timer 2 registers, not the RAM that
 * $C8 + v reaches through @R0 (the voices' target notes). Here they are the tick's locals. */

/* the pitch offset common to the six voices: master tune, LFO with its delay, modulation and aftertouch, bender;
 * *env_depth: DCO ENV MOD DEPTH through the curve ($CA) */
static int pitch_modulation(aj_os_t *os, int *env_depth)
{
    const uint8_t *ram = os->ram;
    const aj_rom_t *rom = os->rom;
    int base, mod, after, lfo, depth, x, p, bend;
    *env_depth = rom->curve[ram[0x37] & 0x7F];
    base = 0x3180 + ram[0x6E];
    mod = (ram[MODULATION] * ram[0x6D]) >> 8;
    after = ((ram[0x33] >> 4) * 8 * ram[AFTERTOUCH]) >> 8;
    lfo = (rom->curve[ram[0x36] & 0x7F] * ram[0x5A]) >> 8;
    depth = after + lfo;
    if (depth & 0x80)
        depth = 0x7F;
    depth += mod;
    if (depth & 0x80)
        depth = 0x7F;
    x = (base + lfo_term(ram, depth)) & 0xFFFF;
    p = (ram[0x35] & 0x0F) * ram[BENDER];
    bend = p + (p >> 8);
    return (bit(ram, FLAGS_22, 5) ? x + bend : x - bend) & 0xFFFF;
}

/* the cutoff, its aftertouch and LFO: the voices' common part ($CC-$CD) */
static int vcf_base(const uint8_t *ram)
{
    int cutoff = 129 * ram[0x3A] >> 2, after = (ram[0x34] >> 4) * ram[AFTERTOUCH];
    int d = (ram[0x3D] * ram[0x5A]) >> 8;
    return (cutoff + after + lfo_term(ram, d)) & 0xFFFF;
}

static int env_source(const uint8_t *ram, int which, int v) { return w16(ram, which + 1 + 2 * v, which + 2 * v); }

/* voice v's cutoff CV (channel v): the common part, the envelope (or velocity), the key follow */
static int vcf(const uint8_t *ram, int base, int v)
{
    int mode3 = bit(ram, SWITCHES, 3), mode2 = bit(ram, SWITCHES, 2);
    int x = base, k, kf;
    if (mode3 && mode2) {                       /* velocity alone */
        x += ((ram[VELOCITY + v] >> 1) * ram[0x3C]) >> 2;
    } else {
        int src = env_source(ram, mode3 ? OUTPUT : LEVEL, v), d = mode3 ? ram[0x3C] : ram[0x3C] >> 1;
        int e = ((src * d) >> 8) >> 1;
        x = mode2 ? x - e : x + e;
    }
    x &= 0xFFFF;
    k = w16(ram, PITCH + 2 * v, PITCH + 1 + 2 * v) - 0x4000;
    kf = (((k < 0 ? -k : k) * ((ram[0x33] & 0x0F) * 8)) >> 8) >> 2;
    x = (k < 0 ? x - kf : x + kf) & 0xFFFF;
    if (x & 0xC000)
        return 0;
    if (x & 0x3000)
        return 0xFFF;
    return x;
}

static void voices(aj_os_t *os, int pitch_mod, int env_depth, int vcf_common, aj_writes_t *w)
{
    const uint8_t *ram = os->ram;
    int dco_src = bit(ram, SWITCHES, 5) ? OUTPUT : LEVEL;
    int dco_depth = bit(ram, SWITCHES, 5) ? env_depth : env_depth >> 1, v;
    for (v = 0; v < AJ_VOICES; v++) {
        int e = (env_source(ram, dco_src, v) * dco_depth) >> 8;
        int mod = bit(ram, SWITCHES, 4) ? pitch_mod - e : pitch_mod + e;
        int note = w16(ram, PITCH + 2 * v, PITCH + 1 + 2 * v);
        int p = (int)((unsigned)(note + mod) & 0xFFFF) - LOWEST_PITCH, n, frac;
        if (p < 0)
            p = 0;
        if ((p >> 8) >= SEMITONES)
            p = (SEMITONES - 1) << 8 | 0xFF;
        n = p >> 8, frac = p & 0xFF;
        w->word[v] = (uint16_t)(os->rom->word[n] + ((os->rom->slope[n] * frac) >> 8));
        if (v < 2)
            w->dac[8 + v] = (uint16_t)vca(ram, v);
        w->dac[v] = (uint16_t)vcf(ram, vcf_common, v);
    }
}

void aj_os_tick(aj_os_t *os, aj_writes_t *w)
{
    uint8_t *ram = os->ram;
    int pitch_mod, env_depth;
    w->dac[13] = (uint16_t)vca(ram, 5);         /* voice F's VCA first, from the previous tick's envelope */
    gates_and_lfo_delay(os);
    portamento(os);
    w->dac[6] = (uint16_t)dac_7bit(ram[0x3B]);  /* resonance */
    envelopes(os);
    w->dac[7] = (uint16_t)dac_7bit(~ram[0x3E] & 0x7F);   /* VCA level, inverted */
    ram[GATES] &= ram[KEYS];
    if (!bit(ram, FLAGS_22, 3)) {
        ram[ATTACK_DONE] &= ram[KEYS];
        ram[T2_DONE] &= ram[KEYS];
    }
    w->dac[14] = (uint16_t)vca_aftertouch(os);
    w->pw[0] = (uint8_t)pwm_triangle(os);
    pitch_mod = pitch_modulation(os, &env_depth);
    w->dac[15] = (uint16_t)chorus_triangle(os);
    voices(os, pitch_mod, env_depth, vcf_base(ram), w);
    triangle(ram, 0x56, rate_step(os->rom, ram[0x3F], 0xF5), 1, 0);   /* the LFO */
    w->pw[1] = (uint8_t)pwm_halfway(os);
    w->dac[10] = (uint16_t)vca(ram, 2);
}

static void retrigger(uint8_t *ram, int v)    /* the attack restarts on a voice that sounds, or while holding */
{
    int mask = 1 << v;
    if (bit(ram, FLAGS_22, 3) || (ram[GATES] & mask)) {
        ram[ATTACK_DONE] &= (uint8_t)~mask;
        ram[T2_DONE] &= (uint8_t)~mask;
    }
}

/* TranceTracker: one note on voice 1, in place of the MIDI interrupt, the note queue and the allocator. The writes are
 * note_on's and note_off's; `note` is the OS's (MIDI note + 4). */
void aj_os_note_on(aj_os_t *os, int note, int velocity)
{
    uint8_t *ram = os->ram;
    ram[KEY] = (uint8_t)note;
    ram[TARGET] = (uint8_t)(note | 0x80);
    retrigger(ram, 0);
    ram[GATES] |= 1;
    ram[KEYS] |= 1;
    ram[VELOCITY] = (uint8_t)velocity;
}

void aj_os_note_off(aj_os_t *os)
{
    os->ram[KEY] |= 0x80;
    os->ram[KEYS] &= (uint8_t)~1;
}

/* ------------------------------------------------------------------ the tone --- */

static void unpack_tone(uint8_t *ram, const uint8_t *rec)
{
    int i, g, rate = 0;
    for (i = 0; i < 3; i++)
        ram[TONE + i] = rec[i];
    for (g = 0; g < 3; g++) {                   /* bytes 3-26: bit 7 of each, first byte highest */
        int bits = 0;
        for (i = 0; i < 8; i++) {
            int b = rec[3 + 8 * g + i];
            bits = bits << 1 | b >> 7;
            ram[TONE + 3 + 8 * g + i] = (uint8_t)(b & 0x7F);
        }
        ram[SWITCHES + g] = (uint8_t)bits;
    }
    for (i = 0; i < 4; i++) {                   /* bytes 27-30: bits 7 and 6 are c(2i+1) and c(2i) */
        int b = rec[27 + i];
        ram[TONE + 27 + i] = (uint8_t)(b & 0x3F);
        rate |= (b >> 6 & 3) << 2 * i;
    }
    ram[CHORUS_RATE] = (uint8_t)rate;
}

void aj_os_set_tone(aj_os_t *os, const uint8_t rec[AJ_TONE_BYTES]) { unpack_tone(os->ram, rec); }

static int latch(const uint8_t *ram)
{
    int b = (~ram[MODE] & 0x0F) | (ram[RANGES] & 0xC0) >> 1 | (ram[SWITCHES] & 0x40) >> 2;
    int led = bit(ram, MODE, 3) ? bit(ram, FLAGS_22, 6) : !bit(ram, MODE, 5);
    return (b & ~0x08) | led << 3;
}

/* ------------------------------------------------------------------ the main loop --- */

void aj_os_init(aj_os_t *os, const aj_rom_t *rom)
{
    uint8_t *ram = os->ram;
    int v;
    memset(os, 0, sizeof *os);
    os->rom = rom;
    /* the RAM the boot leaves (the emulator after --init), less the panel's and the registers' */
    ram[QUEUE_WRITE] = ram[QUEUE_READ] = QUEUE;
    ram[FLAGS_20] = 0x70;                       /* poly, omni off */
    ram[FLAGS_22] = 0x21;                       /* the bender at its centre */
    ram[FLAGS_28] = 0x20;                       /* exclusive off: the app takes SysEx */
    ram[FLAGS_29] = 0x10;
    ram[PORTA_TIME] = 0x14;
    ram[0x6D] = 0x20;                           /* modulation depth */
    ram[0x6E] = 0x80;                           /* master tune */
    ram[PRESET_BEND] = 0x02;
    ram[VOLUME] = 0x7F;
    ram[PROGRAM] = ram[TONE_NUMBER] = 0x40;     /* preset 11, taken: the app loads the first tone */
    for (v = 0; v < AJ_VOICES; v++) {
        ram[TARGET + v] = ram[KEY + v] = 0xC0;
        ram[FREE + v] = (uint8_t)(v + 1);
    }
    ram[TARGET + AJ_VOICES] = 0xC0;
}

void aj_os_half_loop(aj_os_t *os, aj_writes_t *w)
{
    uint8_t *ram = os->ram;
    w->dac[11] = (uint16_t)vca(ram, 3);         /* `$2C7D`: voices D and E, from the last tick */
    w->dac[12] = (uint16_t)vca(ram, 4);
    w->c00e = ram[WAVES];
    w->c00f = ram[RANGES] & 0x3F;
    w->latch = (uint8_t)latch(ram);
    aj_os_tick(os, w);
}

}  // namespace synth::va::dco2

#ifdef _MSC_VER
#pragma warning(pop)
#endif
