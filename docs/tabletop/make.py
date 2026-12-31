#!/usr/bin/env python3
"""Writes the mock-up PNGs of docs/TABLETOP.md. Needs a C++17 compiler; no other package.

    python3 docs/tabletop/make.py
"""
import os
import struct
import subprocess
import tempfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))


def png(ppm_path, png_path):
    with open(ppm_path, "rb") as f:
        assert f.readline() == b"P6\n"
        width, height = map(int, f.readline().split())
        assert f.readline() == b"255\n"
        rgb = f.read()

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    stride = width * 3
    rows = b"".join(b"\0" + rgb[y * stride:(y + 1) * stride] for y in range(height))
    with open(png_path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def main():
    native = os.path.join(ROOT, "native")
    with tempfile.TemporaryDirectory() as tmp:
        program = os.path.join(tmp, "mockups")
        subprocess.check_call([os.environ.get("CXX", "c++"), "-std=c++17", "-O2", "-Wall", "-Wextra",
                               "-I", native, "-I", os.path.join(native, "ui"),
                               os.path.join(HERE, "mockups.cpp"), os.path.join(native, "ui", "canvas.cpp"),
                               "-o", program])
        subprocess.check_call([program, tmp])
        for name in sorted(os.listdir(tmp)):
            if name.endswith(".ppm"):
                png(os.path.join(tmp, name), os.path.join(HERE, name[:-4] + ".png"))


if __name__ == "__main__":
    main()
