#!/usr/bin/env python3
"""Checks the bundled demo song:  demo_check.py <demo.ptp> <resaved.json> <render.wav>

resaved.json and render.wav come from tools/tests/demo_test.cpp. Exit status 1 on a failure.
Levels are over 0.5 s windows, both channels, in dB below full scale.
It also checks the owner's rule, no chiptune, as far as a file check can: sampled drums, no FM or MACRO
instrument, only saws on the synths, and each POLY tone filtered and with an effect. It does not judge the
notes. A file check does not hear: listen before you call the song good.
"""
import array
import json
import math
import operator
import pathlib
import sys
import wave

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / "demo"))
import meter   # noqa: E402  (tools/demo/meter.py)

WINDOW_S = 0.5
SILENT_DB = -45.0       # a window below this is silent
MAX_SILENT_S = 1.0      # the one intended break is one beat (0.43 s)
CLIP_LEVEL = 32700      # of 32767
MAX_CLIPPED = 0.001     # the share of samples at CLIP_LEVEL or above
MAX_RMS_DB = -6.0       # the whole song: louder than this is a limiter held down
LUFS_RANGE = (-14.0, -11.0)   # integrated, ITU-R BS.1770: the master's target is -12.5
MAX_PEAK_DB = -1.0      # sample peak
MIN_SECTION_DB = -36.0  # every 8-bar song row
DRUMS = ("KICK", "HAT", "SNARE", "OPEN HAT", "CLAP", "CRASH")   # each a factory sample
SOUND_LIST = pathlib.Path(__file__).resolve().parents[2] / "sounds" / "SOURCES.tsv"

failures = []


def check(ok, what):
    if not ok:
        failures.append(what)


def missing(want, got, where):
    """The first place where `want` is not in `got`: the loader dropped or changed it."""
    if isinstance(want, dict):
        if not isinstance(got, dict):
            return where
        for key, value in want.items():
            if key not in got:
                return f"{where}.{key}"
            found = missing(value, got[key], f"{where}.{key}")
            if found:
                return found
    elif isinstance(want, list):
        if not isinstance(got, list) or len(got) < len(want):
            return where
        for i, value in enumerate(want):
            found = missing(value, got[i], f"{where}[{i}]")
            if found:
                return found
    elif want != got:
        return f"{where}: {want!r} became {got!r}"
    return None


def check_instruments(song):
    """No chiptune, and every sound the song names ships with the app."""
    shipped = {line.split("\t")[0] for line in SOUND_LIST.read_text(encoding="utf-8").splitlines()
               if line and not line.startswith("#")}
    for i in song["instruments"]:
        name, kind = i["name"], i.get("instrumentType", "SAMPLER")
        check(kind not in ("MACRO", "FM"), f"{name}: a {kind} instrument")
        for key in ("sampleFilePath", "soundfontPath"):
            check(key not in i or i[key] in shipped, f"{name}: {i.get(key)} is not a factory sound")
        params = i.get("va", {}).get(kind, {}).get("params", {})
        if kind == "POLY":   # SWITCH's low digit is the waveform; 0 (and 8) is the saw
            check(params.get("SWITCH", 0x12) & 7 == 0, f"{name}: not a saw")
            filtered = params.get("CUTOFF", 0xA0) < 0xC0
            wet = i.get("reverbSend", 0) or i.get("delaySend", 0) or any(i.get("fxSends", []))
            check(filtered and wet, f"{name}: a dry or open synth tone")
        if kind == "ACID":
            check(params.get("WAVE", 0) == 0, f"{name}: not a saw")
        if kind == "MONO":   # OSC: saw level, pulse level
            check(params.get("OSC", 0xF0) & 0x0F == 0, f"{name}: has a pulse wave")
        if name in DRUMS:
            check("sampleFilePath" in i, f"{name}: not a sample")
    check(set(DRUMS) <= {i["name"] for i in song["instruments"]}, "a drum is missing")


def check_song(song):
    phrases, chains, tracks = song["phrases"], song["chains"], song["tracks"]
    instruments = {i["id"] for i in song["instruments"]}
    check(len(phrases) <= 256 and len(chains) <= 256, "more than 256 phrases or chains")
    check(1 <= len(tracks) <= 8, "not 1 to 8 tracks")
    check(136 <= song["tempo"] <= 142, "tempo is not 136 to 142 BPM")
    check([p["id"] for p in phrases] == list(range(len(phrases))), "phrase ids are not their places")
    check([c["id"] for c in chains] == list(range(len(chains))), "chain ids are not their places")
    for p in phrases:
        check(len(p["steps"]) == 16, f"phrase {p['id']}: not 16 steps")
        for step in p["steps"]:
            note = step.get("note")
            if note and note["pitch"] >= 0:
                check(note["pitch"] < 12 and 0 <= note["octave"] <= 8, f"phrase {p['id']}: note out of range")
                check(step.get("instrument", 0) in instruments, f"phrase {p['id']}: no such instrument")
            check(0 <= step.get("volume", 127) <= 127, f"phrase {p['id']}: volume out of range")
            for n in (1, 2, 3):
                check(0 <= step.get(f"fx{n}Value", 0) <= 255, f"phrase {p['id']}: command value out of range")
    for c in chains:
        check(all(-1 <= r < len(phrases) for r in c["phraseRefs"]), f"chain {c['id']}: no such phrase")
    rows = {len(t["chainRefs"]) for t in tracks}
    check(len(rows) == 1 and max(rows) <= 256, "the tracks do not have one number of song rows")
    for t in tracks:
        # A cell without a chain stops its track in SONG mode, so every cell has one.
        check(all(0 <= r < len(chains) and chains[r]["phraseRefs"][0] >= 0 for r in t["chainRefs"]),
              f"track {t['id']}: a song row without a chain")

    bars = 0
    for r in tracks[0]["chainRefs"]:
        bars += sum(1 for ref in chains[r]["phraseRefs"] if ref >= 0)
    return bars, max(rows)


def decibels(square_sum, count):
    return 10 * math.log10(square_sum / count / 32768.0 ** 2) if square_sum else -120.0


def check_audio(path, song_seconds, rows):
    with wave.open(path, "rb") as w:
        check(w.getsampwidth() == 2, "the render is not 16-bit")
        channels, rate = w.getnchannels(), w.getframerate()
        frames = w.getnframes()
        window = int(rate * WINDOW_S)
        levels, squares, clipped, total = [], 0, 0, 0
        peaks = []   # per window: (highest sample, samples at full scale)
        while True:
            samples = array.array("h", w.readframes(window))
            if not samples:
                break
            if sys.byteorder == "big":
                samples.byteswap()
            s = sum(map(operator.mul, samples, samples))
            levels.append((s, len(samples)))
            squares += s
            total += len(samples)
            top, full = max(max(samples), -min(samples)), 0
            if top >= CLIP_LEVEL:
                full = sum(1 for v in samples if v >= CLIP_LEVEL or v <= -CLIP_LEVEL)
                clipped += full
            peaks.append((top, full))

    seconds = frames / rate
    check(300 <= song_seconds <= 420, f"the song is {song_seconds:.0f} s, not 5 to 7 minutes")
    check(song_seconds - 1 <= seconds <= song_seconds + 31, f"the render is {seconds:.1f} s for {song_seconds:.1f} s")

    in_song = levels[:int(song_seconds / WINDOW_S)]
    run = longest = 0
    for s, n in in_song:
        run = run + 1 if decibels(s, n) < SILENT_DB else 0
        longest = max(longest, run)
    check(longest * WINDOW_S <= MAX_SILENT_S, f"silence of {longest * WINDOW_S:.1f} s")

    per_row = len(in_song) / rows
    sections = []
    for row in range(rows):
        part = in_song[int(row * per_row):int((row + 1) * per_row)]
        level = decibels(sum(s for s, _ in part), sum(n for _, n in part) or 1)
        sections.append(level)
        check(level >= MIN_SECTION_DB, f"song row {row:02X} is at {level:.1f} dB")

    rms = decibels(squares, total or 1)
    share = clipped / (total or 1)
    check(share <= MAX_CLIPPED, f"{share:.4%} of samples are at full scale")
    check(rms <= MAX_RMS_DB, f"the level is {rms:.1f} dB: the limiter is overdriven")

    print(f"{seconds:.1f} s, {channels} channels at {rate} Hz, level {rms:.1f} dB, "
          f"at full scale {share:.4%}, longest silence {longest * WINDOW_S:.1f} s")
    print("level of each song row, dB: " + " ".join(f"{v:.1f}" for v in sections))
    print("row  level dB  peak dB  samples at full scale")
    for row, level in enumerate(sections):
        part = peaks[int(row * per_row):int((row + 1) * per_row)]
        peak = 20 * math.log10(max(t for t, _ in part) / 32768 or 1e-6)
        print(f"{row:02X}  {level:8.1f}  {peak:7.1f}  {sum(f for _, f in part):6}")


def main():
    demo, resaved, render = sys.argv[1:4]
    with open(demo, encoding="utf-8") as f:
        song = json.load(f)
    with open(resaved, encoding="utf-8") as f:
        lost = missing(song, json.load(f), "demo")
    check(lost is None, f"the loader did not keep {lost}")
    check_instruments(song)
    bars, rows = check_song(song)
    check_audio(render, bars * 4 * 60 / song["tempo"], rows)
    loudness, peak = meter.measure(*meter.read_wav(render))
    check(LUFS_RANGE[0] <= loudness <= LUFS_RANGE[1], f"{loudness:.1f} LUFS, not {LUFS_RANGE[0]} to {LUFS_RANGE[1]}")
    check(peak <= MAX_PEAK_DB, f"the peak is {peak:.1f} dBFS, over {MAX_PEAK_DB}")
    print(f"{loudness:.2f} LUFS integrated, sample peak {peak:.2f} dBFS")
    for what in failures[:30]:
        print(f"::error::demo song: {what}")
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
