#!/usr/bin/env python3
"""Writes shell/web/demo.ptp, the demo song of the browser preview. Standard library only.

    python3 tools/demo/make_demo.py [out.ptp]

How to change the song:
  TEMPO, the chord lists and the melodies are data near the top.
  Each part (kick, bass, ...) is a function that returns one bar: a dict {step: cell}, step 0..15.
  SECTIONS at the bottom says which parts play in each block of 8 bars.
The script packs equal bars into one phrase and equal 8-bar blocks into one chain.
The song uses the factory sounds (sounds/): the app copies them into Samples/ and Soundfonts/.
⚠️ No chiptune (owner's rule): sampled drums, no raw pulse or square tones, no fast arpeggios; synth tones
are saws, filtered and with chorus, delay or reverb.
The format is native/songcore/model.h. A key at its default value is left out, as the app writes it.
"""
import json
import pathlib
import sys

TEMPO = 138
BLOCK = 8          # bars in one song row (one chain)
TRACKS = 8

# ── effect codes (native/songcore/effect_codes.h) ─────────────────────────────────────────────
HOP, KIL, VOL, RPT, REV, DEL, AUS, AUF, LPF, HPF, LEG = 0x08, 0x0B, 0x16, 0x12, 0x20, 0x21, 0x2D, 0x2E, 0x33, 0x34, 0x40

# ── instruments ───────────────────────────────────────────────────────────────────────────────
(ACID, BASS, PUMP, STAB, KICK, HAT, SNARE, OPEN, CLAP, STRINGS, LEAD, RISER, CRASH, PIANO, HARP,
 BOOM) = range(16)

SOUNDFONT = "Soundfonts/Factory.sf2"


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
                                  "ACCENT": 0xA0}, delaySend=0x50, reverbSend=0x38),
    va("MONO BASS", BASS, "MONO", {"SUB": 0x20, "CUTOFF": 0x44, "RESO": 0x30, "ENV": 0x50, "DECAY": 0x48}),
    va("PUMP PAD", PUMP, "POLY", PAD_PARAMS, reverbSend=0x58, fxSends=[0xC0, 0, 0, 0, 0, 0]),
    va("SAW STAB", STAB, "POLY", {"SWITCH": 0x10, "SUB": 0x20, "CUTOFF": 0x68, "RESO": 0x30, "ENV": 0xB0,
                                  "DEC": 0x34, "SUS": 0x40, "REL": 0x28},
       delaySend=0x58, reverbSend=0x50, fxSends=[0x90, 0, 0, 0, 0, 0]),
    sample("KICK", KICK, "Kicks/bd_klub.flac"),
    sample("HAT", HAT, "Hats/hat_zild.flac", reverbSend=0x10),
    sample("SNARE", SNARE, "Snares/drum_snare_hard.flac", reverbSend=0x40),
    sample("OPEN HAT", OPEN, "Hats/drum_cymbal_open.flac", reverbSend=0x10),
    sample("CLAP", CLAP, "Claps/clap_group.wav", reverbSend=0x48),
    soundfont("STRINGS", STRINGS, 48, reverbSend=0x80, fxSends=[0x60, 0, 0, 0, 0, 0]),
    va("LEAD", LEAD, "POLY", {"SWITCH": 0x10, "CUTOFF": 0x88, "RESO": 0x30, "ENV": 0x98,
                              "ATK": 0x10, "DEC": 0x40, "SUS": 0x90, "REL": 0x34},
       delaySend=0x68, reverbSend=0x50, fxSends=[0x90, 0, 0, 0, 0, 0]),
    # A loop inside an open cymbal: an even wash for the build-ups.
    sample("RISER", RISER, "Hats/drum_cymbal_open.flac", loopMode="png", loopStart=0x30, loopEnd=0x60,
           reverbSend=0x60, fxSends=[0, 0x50, 0, 0, 0, 0]),
    sample("CRASH", CRASH, "Cymbals/drum_splash_hard.flac", reverbSend=0x60),
    soundfont("PIANO", PIANO, 0, delaySend=0x38, reverbSend=0x70),
    soundfont("HARP", HARP, 46, delaySend=0x48, reverbSend=0x60),
    sample("BOOM", BOOM, "FX/misc_cineboom.flac", reverbSend=0x30),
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
    "E": ("E2", 4, "G#3", "B3"), "A": ("A1", 4, "A3", "C#4"), "C#4sus": ("C#2", 5, "G#3", "C#4"),
    "C#": ("C#2", 4, "G#3", "F4"),
}
DROP = ["F#m", "F#m", "D", "D", "Bm", "Bm", "E", "E"]
TURN = ["F#m", "F#m", "D", "D", "A", "A", "E", "E"]
BREAK1 = ["Bm", "Bm", "D", "D", "F#m", "F#m", "E", "E"]
BREAK2 = ["Bm", "Bm", "D", "D", "C#4sus", "C#4sus", "C#", "C#"]

# ── melodies: one list per bar of (step, note, length in steps) ──────────────────────────────
SOFT, LOUD = 96, 112   # the lead's two levels

THEME = [  # over DROP
    [(0, "C#5", 3), (3, "B4", 3), (6, "F#4", 4), (10, "G#4", 2), (12, "A4", 4)],
    [(0, "C#5", 6), (6, "E5", 6), (12, "C#5", 4)],
    [(0, "D5", 3), (3, "C#5", 3), (6, "A4", 6), (12, "F#4", 4)],
    [(0, "A4", 8), (8, "B4", 4), (12, "C#5", 4)],
    [(0, "D5", 3), (3, "E5", 3), (6, "F#5", 6), (12, "D5", 4)],
    [(0, "B4", 6), (6, "D5", 6), (12, "F#5", 4)],
    [(0, "E5", 3), (3, "D5", 3), (6, "B4", 6), (12, "G#4", 4)],
    [(0, "B4", 4), (4, "G#4", 4), (8, "B4", 4), (12, "E5", 4)],
]
ANSWER = [  # over DROP, higher
    [(0, "F#5", 6), (6, "E5", 2), (8, "C#5", 4), (12, "A4", 2), (14, "B4", 2)],
    [(0, "C#5", 3), (3, "E5", 3), (6, "F#5", 6), (12, "A5", 4)],
    [(0, "F#5", 6), (6, "D5", 2), (8, "A4", 4), (12, "D5", 4)],
    [(0, "E5", 3), (3, "F#5", 3), (6, "A5", 6), (12, "F#5", 4)],
    [(0, "B5", 6), (6, "A5", 2), (8, "F#5", 4), (12, "D5", 4)],
    [(0, "D5", 3), (3, "F#5", 3), (6, "B5", 6), (12, "A5", 2), (14, "F#5", 2)],
    [(0, "G#5", 6), (6, "E5", 6), (12, "B4", 4)],
    [(0, "E5", 2), (2, "F#5", 2), (4, "G#5", 4), (8, "B5", 8)],
]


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
        if style in ("clap", "fill"):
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


def melody(notes, volume=LOUD, sparse=False, instrument=LEAD):
    """A melody on the lead or the piano. sparse: only the notes on beats 1 and 3, held."""
    if sparse:
        notes = [(s, n, 8) for s, n, _ in notes if s in (0, 8)] or [(0, notes[0][1], 16)]
    bar = {}
    for s, name, length in notes:
        bar[s] = note(midi(name), instrument, volume)
        if s + length < 16:
            bar.setdefault(s + length, off())
    return bar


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
    bar = {s: note(HIT, SNARE, round(48 + 76 * (i * 16 + s) / (n * 16))) for s in range(0, 16, every)}
    if stage == 7:
        for cell in bar.values():
            add_fx(cell, (RPT, 0x60))
    return bar


def crash():
    return {0: note(HIT, CRASH, 127)}


def boom():
    return {0: note(HIT, BOOM, 96)}


def harp(chord):
    """Broken chord in 8ths, over two octaves: up, then down."""
    root, third = midi(CHORDS[chord][0]) + 24, CHORDS[chord][1]
    steps = (0, 7, 12, 12 + third, 19, 12 + third, 12, 7)
    return {2 * i: note(root + up, HARP, 96 if i == 0 else 72) for i, up in enumerate(steps)}


# ── the arrangement ───────────────────────────────────────────────────────────────────────────
# Tracks (0-based): 0 ACID/harp, 1 MONO bass, 2+3 pad/strings, 4 lead/piano, 5 stab/riser/crash,
# 6 kick/roll/boom, 7 hats/claps.
T_ACID, T_BASS, T_PAD1, T_PAD2, T_LEAD, T_FX, T_KICK, T_HATS = range(TRACKS)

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


@section("first drop: theme, first half")
def drop1_c(b):
    lead = melody(THEME[b % 4], SOFT) if b % 8 < 4 else {}
    return {**drop_bar(b, DROP, ACID_B, "off"), **pads(DROP[b], PUMP, 88), T_LEAD: lead}


@section("first drop: rolling bass")
def drop1_d(b):
    return {**drop_bar(b, TURN, ACID_B), **pads(TURN[b], PUMP, 88)}


@section("first drop: strip down")
def drop1_e(b):
    c = DROP[b]
    bar = {T_KICK: kick(steps=(0, 4, 8, 12) if b < 6 else (0,)), T_HATS: hats("open" if b < 6 else "sparse"),
           T_ACID: acid(c, ACID_A, (ramp(0xD0, 0x40, 8, pair(b)), ramp(0xC8, 0x38, 8, pair(b)))) if b < 7 else {},
           **pads(c, PUMP, 88)}
    if b < 4:
        bar[T_BASS] = bass(c, "off", ramp(0xE0, 0x60, 4, b))
    return bar


@section("breakdown: strings")
def break_a(b):
    return {T_FX: crash() if b == 0 else {}, T_KICK: boom() if b == 0 else {},
            **pads(BREAK1[b], STRINGS, 100)}


@section("breakdown: piano, sparse")
def break_b(b):
    return {T_LEAD: melody(THEME[b], LOUD, sparse=True, instrument=PIANO), **pads(BREAK2[b], STRINGS, 100)}


@section("breakdown: piano theme and harp")
def break_c(b):
    return {T_LEAD: melody(THEME[b], LOUD, instrument=PIANO), T_ACID: harp(DROP[b]),
            **pads(DROP[b], STRINGS, 90)}


@section("breakdown: lead and bass return")
def break_d(b):
    held = note(midi(CHORDS[TURN[b]][0]), BASS, 72, (LPF, ramp(0x40, 0x90, 8, pair(b))))
    return {T_LEAD: melody(ANSWER[b], SOFT), T_BASS: {0: held}, T_ACID: harp(TURN[b]),
            T_HATS: hats("sparse") if b >= 4 else {}, **pads(TURN[b], STRINGS, 90)}


@section("riser: snare roll")
def rise_a(b):
    return {T_KICK: roll(b, 16), T_FX: riser(b, 16), T_LEAD: melody(THEME[b % 4], SOFT),
            T_ACID: acid(BREAK1[b], ACID_A, (ramp(0x30, 0x70, 8, pair(b)), ramp(0x38, 0x78, 8, pair(b)))),
            **pads(BREAK1[b], STRINGS, 90)}


@section("riser: peak, then one beat of silence")
def rise_b(b):
    bar = {T_KICK: roll(b + 8, 16), T_FX: riser(b + 8, 16), T_LEAD: melody(THEME[b % 4 + 4], SOFT),
           T_ACID: acid(BREAK2[b], ACID_B, (ramp(0x70, 0xF0, 8, pair(b)), ramp(0x80, 0xF8, 8, pair(b)))),
           **pads(BREAK2[b], STRINGS, 90)}
    if b == 7:   # the intended break: every track stops on beat 4
        for track, cells in bar.items():
            bar[track] = {s: cell for s, cell in cells.items() if s < 12}
            bar[track][12] = add_fx(off(), (KIL, 0))   # KIL also ends the roll's repeat
    return bar


@section("main drop: theme")
def main_a(b):
    return {**drop_bar(b, DROP, fill=False), **pads(DROP[b], PUMP, 88), T_LEAD: melody(THEME[b])}


@section("main drop: answer")
def main_b(b):
    return {**drop_bar(b, DROP, ACID_B), **pads(DROP[b], PUMP, 88), T_LEAD: melody(ANSWER[b])}


def split(notes):
    """The variation of a melody: a long note jumps an octave away and back."""
    out = []
    for s, name, length in notes:
        if length >= 6:
            octave = int(name[-1])
            high = name[:-1] + str(octave + 1 if octave < 5 else octave - 1)
            out += [(s, name, 2), (s + 2, high, 2), (s + 4, name, length - 4)]
        else:
            out.append((s, name, length))
    return out


@section("main drop: theme variation")
def main_c(b):
    bar = {**drop_bar(b, TURN, ACID_A, fill=False), **pads(TURN[b], PUMP, 88),
           T_LEAD: melody(split(THEME[b % 4]) if b < 4 else ANSWER[b - 4])}
    bar[T_FX] = {**stabs(TURN[b], busy=True), **(crash() if b == 0 else {})}
    return bar


@section("main drop: answer variation")
def main_d(b):
    return {**drop_bar(b, DROP, ACID_B), **pads(DROP[b], PUMP, 88), T_LEAD: melody(split(ANSWER[b]))}


@section("variation: acid solo")
def var_a(b):
    c = DROP[b]
    wave = (0x60, 0xF8) if b % 2 == 0 else (0xF8, 0x60)
    return {T_KICK: kick(), T_HATS: hats("open" if b < 4 else "clap"), T_BASS: bass(c, "off"),
            T_ACID: acid(c, ACID_B if b % 4 < 2 else ACID_A, wave), T_FX: crash() if b == 0 else {}}


@section("variation: theme returns")
def var_b(b):
    return {**drop_bar(b, TURN, ACID_B), **pads(TURN[b], PUMP, 88), T_LEAD: melody(split(THEME[b]))}


@section("outro: theme leaves")
def outro_a(b):
    bar = {**drop_bar(b, DROP, roll_bass="off"), **pads(DROP[b], PUMP, ramp(88, 40, 4, b // 2))}
    bar[T_LEAD] = melody(THEME[b], SOFT, sparse=True) if b < 4 else {}
    bar[T_FX] = crash() if b == 0 else {}
    return bar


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
HOLDS = (T_ACID, T_BASS, T_PAD1, T_PAD2, T_LEAD, T_FX)   # tracks whose note can sound on into a rest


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
    volumes = [0xB0, 0xE0, 0x78, 0x78, 0x98, 0x98, 0xC0, 0xF0]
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
        tracks.append({"id": t, "chainRefs": refs, "volume": volumes[t]})
    if len(phrases) > 256 or len(chains) > 256 or len(SECTIONS) > 256:
        sys.exit(f"over the format's limits: {len(phrases)} phrases, {len(chains)} chains")

    return {
        "version": 3, "name": "DEMO", "tempo": TEMPO,
        "reverbFeedback": 0x90, "reverbWet": 0x70, "reverbSize": 0x90,
        "delayTime": 10, "delaySync": True, "delayWet": 0x60,
        "delayReverbSend": 0x20, "delayPong": True,
        "phrases": phrases, "chains": chains, "tracks": tracks,
        "instruments": sorted(INSTRUMENTS, key=lambda i: i["id"]), "tables": tables(),
        "fxSlots": [{}, {}, {"type": 5, "chorusMode": 2},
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
