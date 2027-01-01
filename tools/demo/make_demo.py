#!/usr/bin/env python3
"""Writes shell/web/demo.ptp, the demo song of the browser preview. Standard library only.

    python3 tools/demo/make_demo.py [out.ptp]

The style is early-1990s Frankfurt trance: minor mode, no melody line. Short figures of one or two bars
repeat. The change is slow: filters open and close, a layer comes or goes every 8 or 16 bars.
The notes, figures and form of the first 7 song rows (56 bars) stay: the owner of the fork likes them.

The mix (measured on the render with tools/demo/meter.py; demo_check.py holds the first two):
  about -12.5 LUFS integrated, drops -11 to -12 LUFS, breakdown 3 to 7 LU below the drops;
  sample peak under -1 dBFS (the limiter's own ceiling is near -3 dB, plus what its attack lets by);
  the kick is the loudest part; below 200 Hz it stands about 6 dB over the bass.

How to change the song:
  TEMPO, the chords and the figures are data near the top.
  Each part (kick, bass, ...) is a function that returns one bar: a dict {step: cell}, step 0..15.
  SECTIONS at the bottom says which parts play in each block of 8 bars.
The script packs equal bars into one phrase and equal 8-bar blocks into one chain.
The song uses the factory sounds (sounds/): the app copies them into Samples/ and Soundfonts/.
⚠️ No chiptune (owner's rule): sampled drums, no raw pulse or square tones, no fast arpeggios; synth tones
are saws, filtered and with chorus, delay or reverb.
Every track is POST (the fader turns the sends too). So each send level below is divided by its track's
fader, and the reverb and chorus returns are raised where a send would pass FF.
The format is native/songcore/model.h. A key at its default value is left out, as the app writes it.
"""
import json
import math
import pathlib
import sys

TEMPO = 138
BLOCK = 8          # bars in one song row (one chain)
TRACKS = 8

# ── effect codes (native/songcore/effect_codes.h) ─────────────────────────────────────────────
HOP, KIL, VOL, RPT, REV, DEL, AUS, AUF, LPF, HPF, LEG = 0x08, 0x0B, 0x16, 0x12, 0x20, 0x21, 0x2D, 0x2E, 0x33, 0x34, 0x40

# ── instruments ───────────────────────────────────────────────────────────────────────────────
(ACID, BASS, PUMP, STAB, KICK, HAT, SNARE, OPEN, CLAP, STRINGS, PULSE, RISER, CRASH, RIDE, TOM_LO,
 BOOM, TOM_MID, TOM_HI, SNARE_ROLL) = range(19)

SOUNDFONT = "Soundfonts/Factory.sf2"

# ── EQ slots ──────────────────────────────────────────────────────────────────────────────────
EQ_KICK, EQ_BASS, EQ_CYMBAL = range(3)
EQ_LOW_CUT, EQ_BELL, EQ_HIGH_SHELF = 2, 3, 4   # EqBandType, native/effects/modules/eq-band-math.h


def band(kind, hz, db=0, q=None):
    """The file's bytes: FREQ 20 Hz to 20 kHz on a log scale, GAIN 120 = 0 dB in steps of 0.1 dB.
    Q: a bell runs 0.1 to 10 (80 = 1); a cut or a shelf is smooth at 80."""
    freq = round(255 * math.log(hz / 20) / math.log(1000))
    return {"type": kind, "freq": freq, "gain": round(120 + 10 * db),
            "q": 128 if q is None else round(255 * math.log(q / 0.1) / math.log(100))}


def eq_presets():
    defaults = {"type": 0, "freq": 128, "gain": 120, "q": 128}   # left out, as the app writes it
    off_band = {}
    slots = {
        # The kick: its body, less box, its click.
        EQ_KICK: [band(EQ_BELL, 60, 4, 1.2), band(EQ_BELL, 320, -3, 1.0), band(EQ_BELL, 3500, 9, 0.8)],
        # The bass leaves the bottom to the kick and has its own note, around 100 Hz.
        EQ_BASS: [band(EQ_LOW_CUT, 45), band(EQ_BELL, 100, 4, 1.0), off_band],
        # Cymbals: no low end in the mix, less edge.
        EQ_CYMBAL: [band(EQ_LOW_CUT, 450), band(EQ_HIGH_SHELF, 9000, -3), off_band],
    }
    return [{"id": i, "bands": [{k: v for k, v in b.items() if v != defaults[k]} for b in slots[i]]}
            for i in sorted(slots)]


def va(name, iid, engine, params, **more):
    return {"id": iid, "name": name, "instrumentType": engine,
            **({"va": {engine: {"params": params}}} if params else {}), **more}


def sample(name, iid, file, **more):
    return {"id": iid, "name": name, "sampleFilePath": f"Samples/Factory/{file}", **more}


def soundfont(name, iid, preset, **more):
    return {"id": iid, "name": name, "instrumentType": "SOUNDFONT", "soundfontPath": SOUNDFONT,
            **({"sfPreset": preset} if preset else {}), **more}


# POLY's SWITCH 10 is a saw, the filter's low cut off.
PAD_PARAMS = {"SWITCH": 0x10, "SUB": 0x20, "CUTOFF": 0x78, "RESO": 0x20, "ENV": 0x90,
              "ATK": 0x48, "DEC": 0x40, "SUS": 0xD0, "REL": 0x30}

# fxSends: buses 3..8. Bus 3 is a chorus, bus 4 is a flanger.
INSTRUMENTS = [
    va("ACID 303", ACID, "ACID", {"CUTOFF": 0x40, "RESO": 0xA8, "ENVMOD": 0x78, "DECAY": 0x60,
                                  "ACCENT": 0xA0}, delaySend=0x74, reverbSend=0x4C),
    va("MONO BASS", BASS, "MONO", {"SUB": 0x20, "CUTOFF": 0x44, "RESO": 0x30, "ENV": 0x50, "DECAY": 0x48},
       eqSlot=EQ_BASS),
    va("PUMP PAD", PUMP, "POLY", PAD_PARAMS, reverbSend=0xAE, fxSends=[0xFF, 0, 0, 0, 0, 0]),
    va("SAW STAB", STAB, "POLY", {"SWITCH": 0x10, "SUB": 0x20, "CUTOFF": 0x68, "RESO": 0x30, "ENV": 0xB0,
                                  "DEC": 0x34, "SUS": 0x40, "REL": 0x28},
       pan=0x58, delaySend=0x94, reverbSend=0x7D, fxSends=[0x97, 0, 0, 0, 0, 0]),
    sample("KICK", KICK, "Kicks/bd_tek.flac", volume=0xD8, drive=0x70, eqSlot=EQ_KICK),
    sample("HAT", HAT, "Hats/hat_zild.flac", pan=0x58, reverbSend=0x10),
    sample("SNARE", SNARE, "Snares/drum_snare_hard.flac", volume=0xD0, reverbSend=0x3F),
    # The same snare for the roll: its track's fader is lower than the hats'.
    sample("SNARE ROLL", SNARE_ROLL, "Snares/drum_snare_hard.flac", volume=0xD0, reverbSend=0x4F),
    sample("OPEN HAT", OPEN, "Hats/drum_cymbal_open.flac", volume=0xA8, pan=0xA4, eqSlot=EQ_CYMBAL, reverbSend=0x10),
    sample("CLAP", CLAP, "Claps/clap_group.wav", volume=0xD0, reverbSend=0x47),
    soundfont("STRINGS", STRINGS, 48, reverbSend=0xFE, fxSends=[0x7F, 0, 0, 0, 0, 0]),
    # The second 303: one high note, again and again, off centre, with echoes.
    va("ACID PULSE", PULSE, "ACID", {"CUTOFF": 0x48, "RESO": 0xA0, "ENVMOD": 0x60, "DECAY": 0x30},
       pan=0xA8, delaySend=0xEF, reverbSend=0x86),
    # A loop inside an open cymbal: an even wash for the build-ups.
    sample("RISER", RISER, "Hats/drum_cymbal_open.flac", loopMode="png", loopStart=0x30, loopEnd=0x60,
           reverbSend=0x96, fxSends=[0, 0x30, 0, 0, 0, 0]),
    sample("CRASH", CRASH, "Cymbals/drum_splash_hard.flac", volume=0xA8, eqSlot=EQ_CYMBAL, reverbSend=0x60),
    sample("RIDE", RIDE, "Cymbals/ride_tri.flac", pan=0xB0, reverbSend=0x20),
    sample("TOM LO", TOM_LO, "Percussion/drum_tom_lo_hard.flac", pan=0x60, reverbSend=0x58),
    sample("TOM MID", TOM_MID, "Percussion/drum_tom_mid_hard.flac", reverbSend=0x58),
    sample("TOM HI", TOM_HI, "Percussion/drum_tom_hi_hard.flac", pan=0xA0, reverbSend=0x58),
    sample("BOOM", BOOM, "FX/misc_cineboom.flac", reverbSend=0x3C),
]

# PUMP PAD's table: the volume ducks on each beat. 8 rows of half a step, then HOP back to row 0.
PUMP_VOLUMES = [0x20, 0x40, 0x70, 0xA0, 0xC8, 0xE4, 0xF4, 0xFF]


def tables():
    out = [{"id": i, "rows": [{} for _ in range(16)]} for i in range(PUMP + 1)]
    rows = out[PUMP]["rows"]
    for i, volume in enumerate(PUMP_VOLUMES):
        rows[i] = {"volume": volume}
    rows[len(PUMP_VOLUMES)] = {"fx1Type": HOP}
    return out


# ── notes and cells ───────────────────────────────────────────────────────────────────────────
NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]


def midi(name):
    """'C#4' -> 61."""
    return NAMES.index(name[:-1]) + (int(name[-1]) + 1) * 12


def note(number, instrument, volume=127, *fx):
    cell = {"note": {"pitch": number % 12, "octave": number // 12 - 1}}
    if instrument:
        cell["instrument"] = instrument
    if volume != 127:
        cell["volume"] = volume
    return add_fx(cell, *fx)


def off():
    return {"note": {"pitch": -2, "octave": 0}}


def add_fx(cell, *fx):
    """Each fx is (code, value); it takes the next free FX column."""
    for code, value in fx:
        slot = next(n for n in (1, 2, 3) if f"fx{n}Type" not in cell)
        cell[f"fx{slot}Type"] = code
        if value:
            cell[f"fx{slot}Value"] = value
    return cell


def pair(b):
    """0, 0, 2, 2, ...: a filter move in steps of 2 bars. Equal bars share one phrase (the format has 256)."""
    return b - b % 2


def ramp(a, b, n, i):
    """Value i of n on a line from a to b."""
    return round(a + (b - a) * i / max(1, n - 1))


# ── harmony (F# minor) ────────────────────────────────────────────────────────────────────────
# name: (bass root, third above the root, the pad's two notes)
CHORDS = {
    "F#m": ("F#2", 3, "A3", "C#4"), "D": ("D2", 4, "A3", "D4"), "Bm": ("B1", 3, "B3", "D4"),
    "E": ("E2", 4, "G#3", "B3"), "C#4sus": ("C#2", 5, "G#3", "C#4"),
}
DROP = ["F#m", "F#m", "D", "D", "Bm", "Bm", "E", "E"]   # song rows 04-06
# After row 06 the bass and the 303 stay on F#. Only the pad's two notes move, one chord for 8 bars.

# ── parts: each returns {step: cell} for one bar ──────────────────────────────────────────────
HIT = midi("C4")   # a sample instrument plays its file as recorded on this note


def kick(volume=127, steps=(0, 4, 8, 12)):
    return {s: note(HIT, KICK, volume) for s in steps}


def hats(style):
    """Track 8: hats and claps."""
    bar = {}
    if style == "sparse":
        bar = {s: note(HIT, HAT, 104) for s in (2, 6, 10, 14)}
    elif style == "open":
        bar = {s: note(HIT, OPEN, 96) for s in (2, 6, 10, 14)}
    else:
        for s in range(16):
            if s % 4 == 2:
                bar[s] = note(HIT, OPEN, 100)
            elif s % 4:
                bar[s] = note(HIT, HAT, 108 if s % 2 else 88)
        if style == "ride":
            for s in (0, 8):
                bar[s] = note(HIT, RIDE, 80)
        if style in ("clap", "fill", "ride"):
            bar[4] = note(HIT, CLAP, 127)
            bar[12] = note(HIT, CLAP, 127)
    if style == "fill":
        for i, s in enumerate((10, 12, 13, 14, 15)):
            bar[s] = note(HIT, SNARE, 72 + 12 * i)
    return bar


def bass(chord, style, sweep=None):
    """MONO: one note at a time. 'off' plays the off-beat, 'roll' plays three 16ths after each kick."""
    root = midi(CHORDS[chord][0])
    bar = {}
    for beat in range(4):
        b = beat * 4
        if style == "off":
            bar[b] = off()
            bar[b + 2] = note(root, BASS, 112)
        else:
            bar[b] = off()
            bar[b + 1] = note(root, BASS, 84)
            bar[b + 2] = note(root, BASS, 112)
            bar[b + 3] = note(root + (12 if beat % 2 else 0), BASS, 92)
    if sweep is not None:
        for cell in bar.values():
            if cell["note"]["pitch"] >= 0:
                add_fx(cell, (LPF, sweep))
    return bar


# step: (semitones above the root, accent, slide). 'T' is the chord's third.
ACID_A = {0: (0, 1, 0), 2: (12, 0, 1), 3: (0, 0, 0), 5: (7, 1, 0), 6: (10, 0, 1), 7: (12, 0, 0),
          9: (0, 0, 0), 10: (12, 1, 0), 11: ("T", 0, 1), 13: (7, 0, 0), 14: (0, 1, 0), 15: (10, 0, 1)}
ACID_B = {0: (0, 1, 0), 1: (0, 0, 0), 2: ("T", 0, 1), 4: (12, 1, 0), 5: (7, 0, 0), 6: (0, 0, 0),
          7: (19, 0, 1), 8: (12, 1, 0), 10: (7, 0, 1), 11: (10, 0, 0), 12: (0, 1, 0), 14: (15, 0, 1),
          15: (12, 0, 1)}


def acid(chord, pattern, cutoff):
    """cutoff = (first, last): the instrument low-pass over the bar."""
    root, third = midi(CHORDS[chord][0]), CHORDS[chord][1]
    bar = {}
    for s, (interval, accent, slide) in pattern.items():
        interval = third + 12 if interval == "T" else interval
        fx = ([(LEG, 6)] if slide else []) + [(LPF, ramp(cutoff[0], cutoff[1], 16, s))]
        bar[s] = note(root + interval, ACID, 118 if accent else 80, *fx)
    for s in range(1, 16):   # end a note where the pattern rests, unless the next note slides
        if s not in bar and s - 1 in pattern and not (s + 1 in pattern and pattern[s + 1][2]):
            bar[s] = off()
    return bar


def pad(chord, voice, instrument, volume, sweep=None):
    """One of the pad's two notes (voice 0 or 1). sweep = (from, to): the low-pass opens over the bar."""
    cell = note(midi(CHORDS[chord][2 + voice]), instrument, volume)
    if sweep is None:
        return {0: cell}
    add_fx(cell, (LPF, sweep[0]), (AUS, 0x80))
    return {0: cell, 15: {"fx2Type": AUF, "fx2Value": sweep[1]}}   # AUF sits in the column of its AUS


def stabs(chord, busy=False):
    root = midi(CHORDS[chord][0]) + 24
    bar = {}
    for s in ((3, 6, 11, 14) if busy else (6, 14)):
        bar[s] = note(root if s != 14 else root + 7, STAB, 104)
        bar[s + 1] = off()
    return bar


def riser(i, n):
    """Bar i of n: the cymbal wash; the high-pass and the level go up."""
    at = lambda s: (i * 16 + s) / (n * 16 - 1)
    bar = {0: note(HIT, RISER, 100, (VOL, round(0x40 + 0xB0 * at(0))), (HPF, round(0x20 + 0xA0 * at(0))))}
    for s in (4, 8, 12):
        bar[s] = add_fx({}, (VOL, round(0x40 + 0xB0 * at(s))), (HPF, round(0x20 + 0xA0 * at(s))))
    return bar


def roll(i, n):
    """Snare roll, bar i of n: quarters, then 8ths, then 16ths, then 32nds."""
    stage = i * 8 // n   # 0..7
    every = 4 if stage < 3 else 2 if stage < 5 else 1
    bar = {s: note(HIT, SNARE_ROLL, round(48 + 76 * (i * 16 + s) / (n * 16))) for s in range(0, 16, every)}
    if stage == 7:
        for cell in bar.values():
            add_fx(cell, (RPT, 0x60))
    return bar


def crash():
    return {0: note(HIT, CRASH, 127)}


def boom():
    return {0: note(HIT, BOOM, 96)}


def pulse(b, cutoff):
    """The second 303: a figure of 3 steps against the beat. Every second bar ends one note lower."""
    bar = {}
    for s in (0, 3, 6, 9, 12):
        name = "E4" if b % 2 and s == 12 else "F#4"
        bar[s] = note(midi(name), PULSE, 112 if s == 0 else 84, (LPF, cutoff))
        bar[s + 2] = off()
    return bar


# Two bars of toms: (step, instrument, volume).
TOMS = [[(3, TOM_LO, 100), (6, TOM_MID, 80), (11, TOM_LO, 100), (14, TOM_HI, 72)],
        [(3, TOM_LO, 100), (6, TOM_MID, 80), (10, TOM_MID, 72), (13, TOM_HI, 88), (14, TOM_LO, 96)]]


def toms(b):
    return {s: note(HIT, instrument, volume) for s, instrument, volume in TOMS[b % 2]}


def held(chord, voice, b, cutoff):
    """A string note for 4 bars. Between the notes, only the filter moves."""
    if b % 4 == 0:
        return {0: note(midi(CHORDS[chord][2 + voice]), STRINGS, 100, (LPF, cutoff))}
    return {0: add_fx({}, (LPF, cutoff))}


# ── the arrangement ───────────────────────────────────────────────────────────────────────────
# Tracks (0-based): 0 ACID, 1 MONO bass, 2+3 pad/strings, 4 ACID PULSE, 5 stab/toms/riser/crash,
# 6 kick/roll/boom, 7 hats/claps/ride.
T_ACID, T_BASS, T_PAD1, T_PAD2, T_PULSE, T_FX, T_KICK, T_HATS = range(TRACKS)

SECTIONS = []   # (name, function(bar 0..7) -> {track: {step: cell}})


def section(name):
    def register(f):
        SECTIONS.append((name, f))
        return f
    return register


def pads(c, instrument, volume, sweep=None):
    return {T_PAD1: pad(c, 0, instrument, volume, sweep), T_PAD2: pad(c, 1, instrument, volume, sweep)}


@section("intro: kick and hats")
def intro_a(b):
    return {T_KICK: kick(112), T_HATS: hats("sparse")}


@section("intro: open hats")
def intro_b(b):
    return {T_KICK: kick(), T_HATS: hats("open") if b != 7 else hats("fill"), T_FX: crash() if b == 0 else {}}


@section("intro: bass comes in")
def intro_c(b):
    return {T_KICK: kick(), T_HATS: hats("open"), T_BASS: bass("F#m", "off", ramp(0x50, 0xF0, 8, pair(b)))}


@section("build: acid and clap")
def build_a(b):
    return {T_KICK: kick(), T_HATS: hats("clap"), T_BASS: bass("F#m", "off"),
            T_ACID: acid("F#m", ACID_A, (ramp(0x38, 0x80, 8, pair(b)), ramp(0x40, 0x88, 8, pair(b))))}


@section("build: pad, riser, fill")
def build_b(b):
    c = DROP[b]
    return {T_KICK: kick(steps=(0, 4, 8, 12) if b < 7 else (0, 4, 8)), T_HATS: hats("clap" if b < 7 else "fill"),
            T_BASS: bass(c, "off"), T_ACID: acid(c, ACID_A, (ramp(0x80, 0xE8, 8, pair(b)), ramp(0x90, 0xF0, 8, pair(b)))),
            T_FX: riser(b - 4, 4) if b >= 4 else {}, **pads(c, PUMP, 88)}


def drop_bar(b, chords, pattern=ACID_A, roll_bass="roll", fill=True):
    c = chords[b]
    return {T_KICK: kick(), T_HATS: hats("fill" if fill and b == 7 else "clap"), T_BASS: bass(c, roll_bass),
            T_ACID: acid(c, pattern, (0xC0, 0xE0) if b % 2 == 0 else (0xF0, 0xB0)),
            T_FX: {**(stabs(c, busy=b % 4 == 3)), **(crash() if b == 0 else {})}}


@section("first drop")
def drop1_a(b):
    return drop_bar(b, DROP, roll_bass="off", fill=False)


@section("first drop: pad")
def drop1_b(b):
    return {**drop_bar(b, DROP, roll_bass="off"), **pads(DROP[b], PUMP, 88)}


# ── from here: no melody. One bass note, two 303 figures, a slow pad. ─────────────────────────

def moving(lo, hi, b):
    """The 303 filter for bar b of a row: from lo to hi over the 8 bars, a new value every 2 bars."""
    v = ramp(lo, hi, 4, b // 2)
    return (v, min(0xFF, v + 8))


def groove(b, lo, hi, pattern=ACID_A, style="roll", hat="clap"):
    """Kick, hats, bass and the 303 on F#."""
    return {T_KICK: kick(), T_HATS: hats(hat), T_BASS: bass("F#m", style), T_ACID: acid("F#m", pattern, moving(lo, hi, b))}


def held_pads(chord, b, lo, hi):
    cutoff = ramp(lo, hi, 4, b // 2)
    return {T_PAD1: held(chord, 0, b, cutoff), T_PAD2: held(chord, 1, b, cutoff)}


@section("groove: the 303 closes and opens")
def groove_a(b):
    return {**groove(b, 0x58, 0x90, style="off", hat="clap" if b < 7 else "fill"), **pads("F#m", PUMP, 88),
            T_FX: crash() if b == 0 else {}}


@section("groove: rolling bass and pulse")
def groove_b(b):
    return {**groove(b, 0x90, 0xB8), **pads("F#m", PUMP, 88), T_PULSE: pulse(b, ramp(0x50, 0x88, 4, b // 2))}


@section("groove: stab")
def groove_c(b):
    return {**groove(b, 0xB8, 0xD8), **pads("D", PUMP, 88), T_PULSE: pulse(b, ramp(0x88, 0xB0, 4, b // 2)),
            T_FX: stabs("F#m")}


@section("groove: ride, the 303 wide open")
def groove_d(b):
    return {**groove(b, 0xD8, 0xF4, ACID_B, hat="ride" if b < 7 else "fill"), **pads("Bm", PUMP, 88),
            T_PULSE: pulse(b, 0xB0), T_FX: stabs("F#m", busy=b % 4 == 3)}


@section("strip: toms")
def strip_a(b):
    return {**groove(b, 0xC0, 0x78, style="off"), T_FX: {**toms(b), **(crash() if b == 0 else {})}}


@section("strip: toms and pulse")
def strip_b(b):
    bar = {**groove(b, 0x70, 0x40, style="off", hat="open"), T_FX: toms(b),
           T_PULSE: pulse(b, ramp(0x40, 0x78, 4, b // 2))}
    if b >= 6:   # the kick and the bass leave before the breakdown
        del bar[T_KICK], bar[T_BASS]
    return bar


@section("breakdown: strings and pulse")
def break_a(b):
    return {T_FX: crash() if b == 0 else {}, T_KICK: boom() if b == 0 else {},
            T_PULSE: pulse(b, ramp(0x70, 0x38, 4, b // 2)), **held_pads("F#m", b, 0x70, 0x84)}


@section("breakdown: the 303 returns, closed")
def break_b(b):
    return {T_ACID: acid("F#m", ACID_A, moving(0x30, 0x58, b)), **held_pads("D", b, 0x88, 0x9C),
            T_PULSE: pulse(b, 0x38) if b >= 4 else {}}


@section("return: hats, the 303 opens")
def break_c(b):
    return {T_ACID: acid("F#m", ACID_A, moving(0x60, 0x98, b)), T_HATS: hats("sparse" if b < 4 else "open"),
            T_BASS: {0: note(midi("F#2"), BASS, 72, (LPF, ramp(0x40, 0x90, 4, b // 2)))},
            T_PULSE: pulse(b, ramp(0x40, 0x80, 4, b // 2)), **held_pads("Bm", b, 0xA0, 0xB4)}


@section("riser: snare roll, then one beat of silence")
def rise(b):
    bar = {T_KICK: roll(b, 8), T_FX: riser(b, 8), T_ACID: acid("F#m", ACID_B, moving(0x98, 0xF4, b)),
           T_PULSE: pulse(b, ramp(0x80, 0xC0, 4, b // 2)), **held_pads("C#4sus", b, 0xB4, 0xF0)}
    if b == 7:   # the intended break: every track stops on beat 4
        for track, cells in bar.items():
            bar[track] = {s: cell for s, cell in cells.items() if s < 12}
            bar[track][12] = add_fx(off(), (KIL, 0))   # KIL also ends the roll's repeat
    return bar


@section("main drop")
def main_a(b):
    return {**groove(b, 0xA8, 0xC8), **pads("F#m", PUMP, 88), T_FX: crash() if b == 0 else {}}


@section("main drop: stab and pulse")
def main_b(b):
    return {**groove(b, 0xC8, 0xF4), **pads("D", PUMP, 88), T_PULSE: pulse(b, ramp(0x70, 0xA8, 4, b // 2)),
            T_FX: stabs("F#m")}


@section("main drop: ride")
def main_c(b):
    return {**groove(b, 0xF4, 0xC0, ACID_B, hat="ride" if b < 7 else "fill"), **pads("Bm", PUMP, 88),
            T_PULSE: pulse(b, 0xB8), T_FX: stabs("F#m", busy=b % 4 == 3)}


@section("strip: the 303 alone with toms")
def strip_c(b):
    return {**groove(b, 0x50, 0xF4, hat="open" if b < 4 else "clap"), T_FX: {**toms(b), **(crash() if b == 0 else {})}}


@section("peak: every layer")
def peak(b):
    bar = {**groove(b, 0xF4, 0xD0, hat="ride" if b < 7 else "fill"), **pads("F#m", PUMP, 88),
           T_PULSE: pulse(b, 0xC0)}
    bar[T_FX] = {**stabs("F#m", busy=True), **(crash() if b == 0 else {})}
    return bar


@section("outro: layers leave")
def outro_a(b):
    return {**groove(b, 0xC8, 0x90, style="off"), **pads("D", PUMP, ramp(88, 40, 4, b // 2)),
            T_PULSE: pulse(b, ramp(0x90, 0x48, 4, b // 2)) if b < 4 else {}, T_FX: crash() if b == 0 else {}}


@section("outro: bass, kick, hats")
def outro_b(b):
    return {T_KICK: kick(), T_HATS: hats("open"), T_BASS: bass("F#m", "off", ramp(0xE0, 0x50, 8, pair(b))),
            T_ACID: acid("F#m", ACID_A, (ramp(0x90, 0x30, 8, pair(b)), ramp(0x88, 0x28, 8, pair(b)))) if b < 4 else {}}


@section("outro: kick and hats")
def outro_c(b):
    if b == 7:
        return {T_KICK: kick(steps=(0,)), T_FX: crash()}
    return {T_KICK: kick(ramp(120, 88, 7, b)), T_HATS: hats("sparse")}


# ── packing ───────────────────────────────────────────────────────────────────────────────────
HOLDS = (T_ACID, T_BASS, T_PAD1, T_PAD2, T_PULSE, T_FX)   # tracks whose note can sound on into a rest


def bars():
    """[track][bar] -> {step: cell}."""
    song = [[] for _ in range(TRACKS)]
    for _, make in SECTIONS:
        for b in range(BLOCK):
            parts = make(b)
            for t in range(TRACKS):
                song[t].append({s: c for s, c in parts.get(t, {}).items() if s < 16})
    # A track that goes quiet lets its last note go.
    for t in HOLDS:
        sounding = False
        for bar in song[t]:
            if not bar and sounding:
                bar[0] = off()
                sounding = False
            for s in sorted(bar):
                if "note" in bar[s]:
                    sounding = bar[s]["note"]["pitch"] >= 0
    return song


def build():
    phrases, chains, seen_phrases, seen_chains, tracks = [], [], {}, {}, []
    volumes = [0xE8, 0xFF, 0x98, 0x98, 0xA8, 0xB8, 0x98, 0xFF]
    for t, track_bars in enumerate(bars()):
        refs = []
        for start in range(0, len(track_bars), BLOCK):
            block = []
            for bar in track_bars[start:start + BLOCK]:
                steps = [bar.get(s, {}) for s in range(16)]
                key = json.dumps(steps, sort_keys=True)
                if key not in seen_phrases:
                    seen_phrases[key] = len(phrases)
                    phrases.append({"id": len(phrases), "steps": steps})
                block.append(seen_phrases[key])
            key = tuple(block)
            if key not in seen_chains:
                seen_chains[key] = len(chains)
                chains.append({"id": len(chains), "phraseRefs": block + [-1] * (16 - BLOCK),
                               "transposeValues": [0] * 16})
            refs.append(seen_chains[key])
        level = {"volume": volumes[t]} if volumes[t] != 0xFF else {}   # FF is the default
        tracks.append({"id": t, "chainRefs": refs, **level, "sendPost": True})
    if len(phrases) > 256 or len(chains) > 256 or len(SECTIONS) > 256:
        sys.exit(f"over the format's limits: {len(phrases)} phrases, {len(chains)} chains")

    return {
        "version": 3, "name": "DEMO", "tempo": TEMPO,
        # LIM 10 is 1.5 dB into the limiter; it takes at most about 2.5 dB off a peak.
        "limiterPreGain": 0x10,   # the master fader stays at FF, its default
        "reverbFeedback": 0x90, "reverbWet": 0x78, "reverbSize": 0x90,
        "delayTime": 10, "delaySync": True, "delayWet": 0x60,
        "delayReverbSend": 0x1E, "delayPong": True,
        "phrases": phrases, "chains": chains, "tracks": tracks,
        "instruments": sorted(INSTRUMENTS, key=lambda i: i["id"]), "tables": tables(),
        "eqPresets": eq_presets(),
        "fxSlots": [{}, {}, {"type": 5, "chorusMode": 2, "wet": 0xE6},
                    {"type": 6, "flangeRate": 0x30, "flangeDepth": 0xA0}],
    }


def main():
    out = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else \
        pathlib.Path(__file__).resolve().parents[2] / "shell" / "web" / "demo.ptp"
    song = build()
    out.write_text(json.dumps(song, separators=(",", ":")) + "\n", encoding="utf-8", newline="\n")
    total = len(SECTIONS) * BLOCK
    seconds = total * 4 * 60 / TEMPO
    print(f"{out}: {total} bars, {int(seconds // 60)}:{int(seconds % 60):02d} at {TEMPO} BPM, "
          f"{len(song['phrases'])} phrases, {len(song['chains'])} chains, {out.stat().st_size} bytes")
    for i, (name, _) in enumerate(SECTIONS):
        print(f"  row {i:02X}  bars {i * BLOCK + 1:3}-{(i + 1) * BLOCK:3}  {name}")


if __name__ == "__main__":
    main()
