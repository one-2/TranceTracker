#!/usr/bin/env python3
"""Checks sounds/, the factory sounds:  sounds_check.py [sounds]

Every file under Samples/ and Soundfonts/ is in SOURCES.tsv with its SHA-256, a licence and a source, is
audio (no program, no pickle), and all of sounds/ is under the size limit. Exit status 1 on a failure.
"""
import hashlib
import pathlib
import sys

MAX_BYTES = 45 * 1000 * 1000
MAGIC = {".flac": b"fLaC", ".wav": b"RIFF", ".sf2": b"RIFF"}   # what each kind of file starts with


def main():
    root = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path(__file__).resolve().parents[2] / "sounds"
    failures = []
    listed = {}
    for line in (root / "SOURCES.tsv").read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#"):
            continue
        fields = line.split("\t")
        if len(fields) != 4 or not all(fields):
            failures.append(f"SOURCES.tsv: not four fields: {line}")
            continue
        listed[fields[0]] = fields[1]
    found = {p.relative_to(root).as_posix() for folder in ("Samples", "Soundfonts")
             for p in (root / folder).rglob("*") if p.is_file()}
    failures += [f"{name}: not in SOURCES.tsv" for name in sorted(found - set(listed))]
    failures += [f"{name}: listed, not there" for name in sorted(set(listed) - found)]
    for name in sorted(found & set(listed)):
        data = (root / name).read_bytes()
        if hashlib.sha256(data).hexdigest() != listed[name]:
            failures.append(f"{name}: SHA-256 differs")
        if not data.startswith(MAGIC.get(pathlib.Path(name).suffix.lower(), b"\xff\xff\xff\xff")):
            failures.append(f"{name}: not a FLAC, WAV or SF2 file")
    size = sum(p.stat().st_size for p in root.rglob("*") if p.is_file())
    if size > MAX_BYTES:
        failures.append(f"{size} bytes, over {MAX_BYTES}")
    if not (root / "LICENSE-CC0.txt").is_file():
        failures.append("LICENSE-CC0.txt is missing")
    for what in failures:
        print(f"::error::factory sounds: {what}")
    print(f"factory sounds: {len(found)} files, {size} bytes")
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
