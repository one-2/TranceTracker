#!/usr/bin/env python3
"""Builds sounds/, the factory sounds, from four CC0 sample libraries. Standard library only.

    python3 tools/sounds/make_sounds.py <sonic-pi> <VSCO-2-CE> <VCSL> <sounds-tr808-fischer> [sounds]

The four arguments are checkouts at the commits in SOURCES below. The script reads only the files it
names. It writes:
    Samples/Factory/...       one-shot samples, copied byte for byte
    Samples/Factory/BOOM/     the BOOM drum machine: a TR-808, every knob at five positions
    Soundfonts/Factory.sf2    five instruments, built from recordings (General MIDI program numbers)
    SOURCES.tsv               every shipped file: SHA-256, licence, source. The app installs these.
    SOUNDFONT-SOURCES.tsv     the recordings inside Factory.sf2
"""
import array
import hashlib
import math
import pathlib
import shutil
import struct
import sys
import wave

LICENCE = "CC0-1.0"
SOURCES = {   # name: (repository, commit)
    "sonic-pi": ("https://github.com/sonic-pi-net/sonic-pi", "ddc9c1d963a89f4c46bed614676fae941a79fa89"),
    "VSCO-2-CE": ("https://github.com/sgossner/VSCO-2-CE", "52ceb8232052f43e60090dbdccc6eff7d0252ac2"),
    "VCSL": ("https://github.com/sgossner/VCSL", "7f9e4b50cf48d03092cbcb8091c77bc67cd81409"),
    # Michael Fischer's recordings. The CC0 label is the repository's: Fischer's own text says "ABSOLUTELY FREE".
    "tr808": ("https://github.com/tidalcycles/sounds-tr808-fischer", "85fbecf1bec32553395625ea659e2a56dfd7c0e1"),
}

# The folders of the TR-808 recordings; every WAV in them goes to Samples/Factory/BOOM.
TR808 = "bd sd lt mt ht lc mc hc rs cl cp ma cb cy oh ch"

# Samples/Factory/<folder>: sonic-pi file names (etc/samples/<name>.flac).
SONIC_PI = {
    "Kicks": "bd_haus bd_klub bd_tek bd_fat bd_808 drum_heavy_kick",
    "Snares": "sn_dolf sn_zome sn_generic drum_snare_hard drum_snare_soft perc_snap perc_snap2",
    "Hats": "hat_zild hat_cab hat_gnu hat_psych drum_cymbal_closed drum_cymbal_pedal drum_cymbal_open",
    "Cymbals": "drum_cymbal_hard drum_cymbal_soft drum_splash_hard ride_tri",
    "Percussion": "drum_tom_hi_hard drum_tom_mid_hard drum_tom_lo_hard drum_cowbell perc_bell",
    "Bass": "bass_trance_c bass_hard_c bass_thick_c bass_woodsy_c bass_voxy_c",
    "Pads": "tbd_pad_1 tbd_pad_2 tbd_pad_3 tbd_pad_4 tbd_highkey_c4 ambi_choir ambi_drone ambi_piano",
    "FX": "ambi_swoosh ambi_dark_woosh perc_swoosh vinyl_rewind misc_cineboom",
}
CLAPS = "Idiophones/Struck Idiophones/Claps/"
VCSL = {"Claps": {"clap_group.wav": CLAPS + "Clap_rr1.wav", "clap_solo.wav": CLAPS + "SoloClap_vl3.wav"}}

PIANO = "Keys/Upright Piano/Player_dyn2_rr1_%s.wav"
# Preset: (name, GM program, loop, seconds kept, release seconds, [(file, note)]). `note` is the MIDI
# number the file's name says; OCTAVE shifts it where the library counts octaves from another C.
PRESETS = [
    ("UPRIGHT PIANO", 0, False, 3.5, 0.4, [(PIANO % f"{i:03d}", 21 + 2 * i) for i in range(0, 45, 4)]),
    ("HARP", 46, False, 3.0, 0.8, [(f"Strings/Harp/KSHarp_{n}.wav", n.split("_")[0]) for n in
     "E1_f B1_mf F2_mf C3_mf G3_mf D4_mf A4_mf E5_mf B5_mf F6_mf".split()]),
    ("STRINGS", 48, True, 3.2, 0.6,
     [(f"Strings/Cello Section/susvib/susvib_{n}_v1_1.wav", n) for n in "C1 G1 D2 A2 E3".split()] +
     [(f"Strings/Violin Section/susVib/VlnEns_susVib_{n}_v1.wav", n) for n in "A3 E4 B4 D5".split()]),
    ("FRENCH HORN", 60, True, 2.6, 0.25,
     [(f"Brass/F Horn/sus/MOHorn_sus_{n}_v2_1.wav", n) for n in "C1 G1 D2 A2 C3".split()]),
    ("FLUTE", 73, True, 2.6, 0.2,
     [(f"Woodwinds/Flute/susvib/LDFlute_susvib_{n}_v1_1.wav", n) for n in "C3 A3 E4 C5 A5".split()]),
]
NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]


def midi(name):
    return NAMES.index(name[:-1]) + (int(name[-1]) + 1) * 12


def read_wav(path, seconds, held):
    """(mono float list, rate). The first `seconds` after the onset. A held note skips its slow swell."""
    with wave.open(str(path), "rb") as w:
        channels, width, rate = w.getnchannels(), w.getsampwidth(), w.getframerate()
        raw = w.readframes(int((seconds + 2.0) * rate))
    if width == 2:
        data = array.array("h", raw)
        if sys.byteorder == "big":
            data.byteswap()
        values = [v / 32768.0 for v in data]
    elif width == 3:
        values = [int.from_bytes(raw[i:i + 3], "little", signed=True) / 8388608.0 for i in range(0, len(raw), 3)]
    else:
        sys.exit(f"{path}: {8 * width}-bit WAV is not read")
    mono = [sum(values[i:i + channels]) / channels for i in range(0, len(values), channels)]
    peak = max(map(abs, mono))
    onset = next(i for i, v in enumerate(mono) if abs(v) > (0.2 if held else 0.04) * peak)
    onset = max(0, onset - int(0.003 * rate))
    return mono[onset:onset + int(seconds * rate)], rate


def correlation(x, start, lag, n):
    a, b = x[start:start + n], x[start + lag:start + lag + n]
    top = sum(p * q for p, q in zip(a, b))
    power = math.sqrt(sum(p * p for p in a) * sum(q * q for q in b))
    return top / power if power else 0.0


def detect(x, rate, note, at):
    """(note, cents): the octave of `note` that the recording plays, and how far off it is, `at` seconds in."""
    if note > 96:   # a period of a few samples: too short to measure this way
        return note, 0
    start, found = int(at * rate), []
    for octave in (-12, 0, 12, 24):
        period = rate / (440.0 * 2 ** ((note + octave - 69) / 12))
        lags = range(max(2, int(period * 0.965)), int(period * 1.035) + 2)
        if lags[-1] > rate // 25:
            continue
        scores = [(correlation(x, start, lag, 3000), lag) for lag in lags]
        best, lag = max(scores)
        found.append((best, lag, note + octave))
    top = max(score for score, _, _ in found)
    # A period repeats at twice the period too: the highest note that correlates nearly as well wins.
    score, lag, real = max((f for f in found if f[0] >= 0.9 * top), key=lambda f: f[2])
    left, right = correlation(x, start, lag - 1, 3000), correlation(x, start, lag + 1, 3000)
    bend = left - 2 * score + right
    exact = lag + (0.5 * (left - right) / bend if bend else 0.0)
    cents = 1200 * math.log2(rate / exact / (440.0 * 2 ** ((real - 69) / 12)))
    return real, max(-40, min(40, round(cents))) if score > 0.5 else 0


def make_loop(x, rate):
    """Cross-fades the end of a held note into an earlier place. Returns (samples, loop start, loop end)."""
    start = int(1.0 * rate)
    fade = int(0.35 * rate)
    target = len(x) - int(0.05 * rate)
    # The end whose last window looks most like the one before the loop start.
    n = 1500
    end = max(range(target - 1200, target, 3), key=lambda e: sum(
        x[e - n + i] * x[start - n + i] for i in range(0, n, 3)))
    y = x[:end]
    for i in range(fade):
        t = (i + 1) / fade
        y[end - fade + i] = x[end - fade + i] * (1 - t) + x[start - fade + i] * t
    # A loop player reads a few samples past the end: give it the ones after the start.
    return y + x[start:start + 46], start, end


def normalise(x, peak=0.7):
    top = max(map(abs, x)) or 1.0
    return [v * peak / top for v in x]


def chunk(tag, data):
    return tag + struct.pack("<I", len(data)) + data + (b"\0" if len(data) & 1 else b"")


def fixed(text):
    return text.encode("ascii")[:19].ljust(20, b"\0")


def timecents(seconds):
    return round(1200 * math.log2(seconds))


def write_sf2(path, presets):
    """presets: [(name, program, release s, [zone])], zone = (samples, rate, root, cents, loop or None)."""
    smpl, shdr, igen, ibag, inst, pgen, pbag, phdr = bytearray(), [], [], [], [], [], [], []
    for index, (name, program, release, zones) in enumerate(presets):
        inst.append(struct.pack("<20sH", fixed(name), len(ibag)))
        zones = sorted(zones, key=lambda z: z[2])
        for i, (x, rate, root, cents, loop) in enumerate(zones):
            low = 0 if i == 0 else (zones[i - 1][2] + root) // 2 + 1
            high = 127 if i == len(zones) - 1 else (root + zones[i + 1][2]) // 2
            begin = len(smpl) // 2
            pcm = array.array("h", (max(-32768, min(32767, round(v * 32767))) for v in x))
            if sys.byteorder == "big":
                pcm.byteswap()
            smpl += pcm.tobytes() + bytes(2 * 46)
            start, end = loop or (0, len(x))
            shdr.append(struct.pack("<20sIIIIIBbHH", fixed(f"{name[:12]} {root}"), begin, begin + len(x),
                                    begin + start, begin + end, rate, root, -cents, 0, 1))
            ibag.append(struct.pack("<HH", len(igen), 0))
            igen.append(struct.pack("<HBB", 43, low, high))                        # keyRange, first
            igen.append(struct.pack("<Hh", 38, timecents(release)))                # releaseVolEnv
            igen.append(struct.pack("<HH", 54, 1 if loop else 0))                  # sampleModes
            igen.append(struct.pack("<HH", 53, len(shdr) - 1))                     # sampleID, last
        phdr.append(struct.pack("<20sHHHIII", fixed(name), program, 0, len(pbag), 0, 0, 0))
        pbag.append(struct.pack("<HH", len(pgen), 0))
        pgen.append(struct.pack("<HH", 41, index))                                 # instrument
    # Each list ends with a terminal record.
    inst.append(struct.pack("<20sH", fixed("EOI"), len(ibag)))
    ibag.append(struct.pack("<HH", len(igen), 0))
    igen.append(bytes(4))
    phdr.append(struct.pack("<20sHHHIII", fixed("EOP"), 0, 0, len(pbag), 0, 0, 0))
    pbag.append(struct.pack("<HH", len(pgen), 0))
    pgen.append(bytes(4))
    shdr.append(struct.pack("<20sIIIIIBbHH", fixed("EOS"), 0, 0, 0, 0, 0, 0, 0, 0, 0))
    info = chunk(b"ifil", struct.pack("<HH", 2, 1)) + chunk(b"isng", b"EMU8000\0") + \
        chunk(b"INAM", b"Factory\0") + chunk(b"ICOP", b"CC0 1.0: VSCO 2 CE, Versilian Studios\0")
    pdta = b"".join(chunk(tag, b"".join(records)) for tag, records in (
        (b"phdr", phdr), (b"pbag", pbag), (b"pmod", [bytes(10)]), (b"pgen", pgen), (b"inst", inst),
        (b"ibag", ibag), (b"imod", [bytes(10)]), (b"igen", igen), (b"shdr", shdr)))
    body = b"sfbk" + chunk(b"LIST", b"INFO" + info) + chunk(b"LIST", b"sdta" + chunk(b"smpl", bytes(smpl))) + \
        chunk(b"LIST", b"pdta" + pdta)
    path.write_bytes(chunk(b"RIFF", body))


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def url(library, file):
    repo, commit = SOURCES[library]
    return f"{repo}/blob/{commit}/{file.replace(' ', '%20').replace('#', '%23')}"


def main():
    if len(sys.argv) < 5:
        sys.exit(__doc__)
    roots = dict(zip(("sonic-pi", "VSCO-2-CE", "VCSL", "tr808"), map(pathlib.Path, sys.argv[1:5])))
    out = pathlib.Path(sys.argv[5]) if len(sys.argv) > 5 else pathlib.Path(__file__).resolve().parents[2] / "sounds"
    for folder in ("Samples", "Soundfonts"):
        shutil.rmtree(out / folder, ignore_errors=True)

    shipped = []   # (path under sounds/, source URL)

    def copy(library, file, target):
        (out / target).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(roots[library] / file, out / target)
        shipped.append((target, url(library, file)))

    for folder, names in SONIC_PI.items():
        for name in names.split():
            copy("sonic-pi", f"etc/samples/{name}.flac", f"Samples/Factory/{folder}/{name}.flac")
    for folder, files in VCSL.items():
        for name, file in files.items():
            copy("VCSL", file, f"Samples/Factory/{folder}/{name}")
    for prefix in TR808.split():
        for file in sorted((roots["tr808"] / f"{prefix}8").glob("*.WAV")):
            copy("tr808", f"{prefix}8/{file.name}", f"Samples/Factory/BOOM/{file.name}")

    presets, inside = [], []
    for name, program, looped, seconds, release, files in PRESETS:
        zones = []
        for file, note in files:
            x, rate = read_wav(roots["VSCO-2-CE"] / file, seconds, looped)
            written = midi(note) if isinstance(note, str) else note
            root, cents = detect(x, rate, written, 1.2 if looped else 0.25)
            print(f"{name:14} {file.rsplit('/', 1)[1]:32} named {written:3} plays {root:3} {cents:+3} cents")
            loop = None
            if looped:
                x, a, b = make_loop(x, rate)
                loop = (a, b)
            else:
                tail = int(0.6 * rate)
                x = x[:]
                for i in range(tail):
                    x[len(x) - tail + i] *= 1 - (i + 1) / tail
            zones.append((normalise(x), rate, root, cents, loop))
            inside.append((name, sha256(roots["VSCO-2-CE"] / file), url("VSCO-2-CE", file)))
        presets.append((name, program, release, zones))

    (out / "Soundfonts").mkdir(parents=True, exist_ok=True)
    write_sf2(out / "Soundfonts" / "Factory.sf2", presets)
    shipped.append(("Soundfonts/Factory.sf2", "built by tools/sounds/make_sounds.py from SOUNDFONT-SOURCES.tsv"))

    with open(out / "SOURCES.tsv", "w", encoding="utf-8", newline="\n") as f:
        f.write("# file\tsha256\tlicence\tsource\n")
        for target, source in shipped:
            f.write(f"{target}\t{sha256(out / target)}\t{LICENCE}\t{source}\n")
    with open(out / "SOUNDFONT-SOURCES.tsv", "w", encoding="utf-8", newline="\n") as f:
        f.write("# preset\tsha256\tlicence\tsource\n")
        for preset, digest, source in inside:
            f.write(f"{preset}\t{digest}\t{LICENCE}\t{source}\n")

    size = sum((out / target).stat().st_size for target, _ in shipped)
    print(f"{out}: {len(shipped)} files, {size} bytes")


if __name__ == "__main__":
    main()
