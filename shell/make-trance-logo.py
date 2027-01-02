#!/usr/bin/env python3
"""Regenerate the TranceTracker logos and icons from PocketTracker's artwork.

    python3 shell/make-trance-logo.py

Needs Pillow. No build runs this: the outputs are committed. It reads the originals from git
(SOURCE_REF), never from the working tree, so a second run gives the same files.

Wordmark: "pocket" becomes "trance". The c, e and t are the original glyphs. n and r are cut from
the p, and a is the e turned 180 degrees. The case, the stripes and TRACKER are not changed.

Isometric mark: the PT blocks become TT blocks, drawn on the same perspective grid.

App icon: the isometric mark of the start-up screen on its dark background. Android launcher, Play
Store, Windows, Linux window and Linux menu use it. TABLETOP has its own icon.
"""
import io
import subprocess
import struct
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

SOURCE_REF = "7eb13e43"  # PocketTracker, before this script first ran
ROOT = Path(__file__).resolve().parent.parent
K = 8  # supersampling of the 512 px master


def original(path):
    data = subprocess.run(["git", "-C", str(ROOT), "show", f"{SOURCE_REF}:{path}"],
                          check=True, capture_output=True).stdout
    return Image.open(io.BytesIO(data)).convert("RGBA")


# ─── the word ──────────────────────────────────────────────────────────────────────────────────

MASTER = "app/src/main/ic_launcher-playstore.png"
MASTER_BOX = (56, 180, 469, 267)  # "pocket" in the master, exclusive right and bottom
GLYPHS = {"p": (56, 198, 121, 247), "c": (204, 198, 267, 247),
          "e": (346, 198, 407, 247), "t": (414, 188, 469, 247)}
X_TOP, BASE = 198, 247
STEM_R = 73       # inner edge of the p stem
BOWL_R = 103.5    # inner edge of the p bowl


def word_mask():
    """The word "trance" as a mask of the 512 px master, K times larger."""
    big = original(MASTER).convert("L").resize((512 * K, 512 * K), Image.BICUBIC)
    big = big.point(lambda v: 255 if v >= 128 else 0)

    def cut(x0, y0, x1, y1):
        return big.crop((round(x0 * K), round(y0 * K), round(x1 * K), round(y1 * K)))

    g = {name: cut(*box) for name, box in GLYPHS.items() if name != "p"}
    p = GLYPHS["p"]
    stem_w = STEM_R - p[0]
    height = BASE - X_TOP

    def blank(w):
        return Image.new("L", (round(w * K), height * K), 0)

    def bar(img, x0, y0, x1, y1):
        ImageDraw.Draw(img).rectangle([round(x0 * K), round(y0 * K), round(x1 * K) - 1,
                                       round(y1 * K) - 1], fill=255)

    # n: the top half of p, then two legs
    n = blank(p[2] - p[0])
    n.paste(cut(p[0], X_TOP, p[2], 223), (0, 0))
    bar(n, 0, 222.5 - X_TOP, stem_w, height)
    bar(n, BOWL_R - p[0], 222.5 - X_TOP, p[2] - p[0], height)

    # r: the stem and the start of the shoulder, cut flat
    r = blank(48)
    r.paste(cut(p[0], X_TOP, p[0] + 48, 212), (0, 0))
    r.paste(cut(p[0], 212, p[0] + 26, 218), (0, (212 - X_TOP) * K))
    bar(r, 0, 217.5 - X_TOP, stem_w, height)

    # a: e turned 180 degrees, with a straight right stem down to a square corner
    a = g["e"].rotate(180)
    aw = a.width / K
    bar(a, aw - stem_w, height / 2, aw, height)

    order = [("t", g["t"], 188), ("r", r, X_TOP), ("a", a, X_TOP),
             ("n", n, X_TOP), ("c", g["c"], X_TOP), ("e", g["e"], X_TOP)]
    gaps = [8, 6, 10, 9, 8]
    width = sum(img.width for _, img, _ in order) + sum(gaps) * K
    x = (MASTER_BOX[0] + MASTER_BOX[2]) / 2 * K - width / 2
    mask = Image.new("L", (512 * K, 512 * K), 0)
    for i, (_, img, top) in enumerate(order):
        mask.paste(img, (round(x), top * K), img)
        x += img.width + (gaps[i] * K if i < len(gaps) else 0)
    return mask


def capsule(img):
    """The pixels of the largest black area: the capsule behind the word. {row: (left, right)}."""
    w, h = img.size
    rgba = img.load()
    black = bytearray(w * h)
    for y in range(h):
        for x in range(w):
            r, g, b, a = rgba[x, y]
            # Pure black only: the Miyoo box art has a dark margin at (18, 18, 22).
            black[y * w + x] = a > 200 and max(r, g, b) < 12
    best = []
    for start in range(w * h):
        if not black[start]:
            continue
        stack, black[start], area = [start], 0, []
        while stack:
            i = stack.pop()
            x, y = i % w, i // w
            area.append((x, y))
            for nx, ny in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)):
                j = ny * w + nx
                if 0 <= nx < w and 0 <= ny < h and black[j]:
                    black[j] = 0
                    stack.append(j)
        if len(area) > len(best):
            best = area
    rows = {}
    for x, y in best:
        left, right = rows.get(y, (x, x))
        rows[y] = (min(left, x), max(right, x))
    return rows


def word_box(img):
    """Where "pocket" sits: the white pixels between the capsule's two edges, row by row."""
    px = img.load()
    pts = [(x, y) for y, (left, right) in capsule(img).items() for x in range(left, right + 1)
           if min(px[x, y][:3]) > 200 and px[x, y][3] > 200]
    xs, ys = [p[0] for p in pts], [p[1] for p in pts]
    return (min(xs), min(ys), max(xs) + 1, max(ys) + 1)


def reword(img, mask, box):
    """Black out "pocket" at `box` and draw "trance" in the same place. Alpha is kept."""
    w, h = img.size
    sx = (box[2] - box[0]) / (MASTER_BOX[2] - MASTER_BOX[0])
    sy = (box[3] - box[1]) / (MASTER_BOX[3] - MASTER_BOX[1])
    ss = 4
    pad = max(1.0, 2.5 * sx)

    erase = Image.new("L", (w * ss, h * ss), 0)
    ImageDraw.Draw(erase).rectangle(
        [(box[0] - pad) * ss, (box[1] - pad) * ss, (box[2] + pad) * ss, (box[3] + pad) * ss], fill=255)
    # target pixel -> master pixel
    inverse = (K / (sx * ss), 0, (MASTER_BOX[0] - box[0] / sx) * K,
               0, K / (sy * ss), (MASTER_BOX[1] - box[1] / sy) * K)
    word = mask.transform((w * ss, h * ss), Image.AFFINE, inverse, Image.BILINEAR)

    erase = erase.resize((w, h), Image.LANCZOS)
    word = word.resize((w, h), Image.LANCZOS)
    alpha = img.getchannel("A")
    out = img.convert("RGB")
    out.paste((0, 0, 0), (0, 0), erase)
    out.paste((255, 255, 255), (0, 0), word)
    out = out.convert("RGBA")
    out.putalpha(alpha)
    return out


# ─── the isometric mark ────────────────────────────────────────────────────────────────────────

ISO = "docs/images/logo-iso.png"
# grid (column, row) -> the top-left corner of that face, read off the original at 1000 px
ISO_POINTS = [((0, 0), (270, 207)), ((1, 0), (418, 192)), ((1, 1), (385, 336)), ((2, 1), (537, 329)),
              ((3, 1), (697, 323)), ((1, 2), (350, 484)), ((2, 2), (508, 482)), ((3, 2), (668, 480)),
              ((2, 3), (472, 642)), ((0, 2), (196, 487))]
GAP = 0.15              # the space between two faces, in cells
EXTRUDE = (20, 24)      # the side of a block, in px at 1000
FACE, SIDE, BACK = (255, 255, 255, 255), (146, 158, 162, 255), (10, 10, 10, 255)

# (column, row, width, height) in cells: two letters T, the second lower and to the right
TT = [(0, 0, 1, 1), (1, 0, 1, 1), (2, 0, 1, 1), (1, 1, 1, 2),
      (3, 1, 1, 1), (4, 1, 1, 1), (5, 1, 1, 1), (4, 2, 1, 2)]


def solve(a, b):
    n = len(b)
    m = [row + [v] for row, v in zip(a, b)]
    for c in range(n):
        p = max(range(c, n), key=lambda r: abs(m[r][c]))
        m[c], m[p] = m[p], m[c]
        for r in range(n):
            if r != c:
                f = m[r][c] / m[c][c]
                m[r] = [u - f * v for u, v in zip(m[r], m[c])]
    return [m[i][n] / m[i][i] for i in range(n)]


def homography():
    rows, rhs = [], []
    for (u, v), (x, y) in ISO_POINTS:
        rows.append([u, v, 1, 0, 0, 0, -u * x, -v * x]); rhs.append(x)
        rows.append([0, 0, 0, u, v, 1, -u * y, -v * y]); rhs.append(y)
    ata = [[sum(r[i] * r[j] for r in rows) for j in range(8)] for i in range(8)]
    atb = [sum(r[i] * v for r, v in zip(rows, rhs)) for i in range(8)]
    h = solve(ata, atb)

    def project(u, v):
        d = h[6] * u + h[7] * v + 1
        return ((h[0] * u + h[1] * v + h[2]) / d, (h[3] * u + h[4] * v + h[5]) / d)
    return project


def rounded(u0, v0, u1, v1, radius=0.12, steps=6):
    """A rounded rectangle in grid coordinates, as a list of points."""
    import math
    pts = []
    for cx, cy, start in ((u1 - radius, v0 + radius, -90), (u1 - radius, v1 - radius, 0),
                          (u0 + radius, v1 - radius, 90), (u0 + radius, v0 + radius, 180)):
        for i in range(steps + 1):
            t = math.radians(start + 90 * i / steps)
            pts.append((cx + radius * math.cos(t), cy + radius * math.sin(t)))
    return pts


def iso_mark(blocks):
    """The mark on a clear 1000 px square, centred where the original sits."""
    project = homography()
    shapes = [[project(u, v) for u, v in rounded(c, r, c + w - GAP, r + h - GAP)]
              for c, r, w, h in blocks]
    xs = [x for s in shapes for x, _ in s]
    ys = [y for s in shapes for _, y in s]
    # the original covers x 126..852, y 185..815
    scale = min((852 - 126 - EXTRUDE[0]) / (max(xs) - min(xs)), (815 - 185 - EXTRUDE[1]) / (max(ys) - min(ys)))
    ox = (126 + 852 - EXTRUDE[0]) / 2 - scale * (min(xs) + max(xs)) / 2
    oy = (185 + 815 - EXTRUDE[1]) / 2 - scale * (min(ys) + max(ys)) / 2

    ss = 4
    img = Image.new("RGBA", (1000 * ss, 1000 * ss), (146, 158, 162, 0))
    d = ImageDraw.Draw(img)
    dx, dy = EXTRUDE[0] * scale, EXTRUDE[1] * scale
    for shape in shapes:
        face = [((x * scale + ox) * ss, (y * scale + oy) * ss) for x, y in shape]
        steps = 40
        for i in range(steps, 0, -1):
            d.polygon([(x + dx * ss * i / steps, y + dy * ss * i / steps) for x, y in face], fill=SIDE)
        d.polygon(face, fill=FACE)
    return img.resize((1000, 1000), Image.LANCZOS)


# ─── the app icon ──────────────────────────────────────────────────────────────────────────────

# Radius of the mark's enclosing circle, as a fraction of the icon's width. An adaptive icon is
# 108 dp: the launcher shows at most the middle 72 dp, and no mask cuts the middle 66 dp circle.
SAFE = 33 / 108            # the safe zone
FOREGROUND = 32.5 / 108    # half a dp inside it, for the soft edge
FLAT = 32.5 / 72           # Play Store and desktop: the same picture, cropped to the middle 72 dp
APP_ICON = "docs/images/icon-app.png"


def reach(img):
    """The distance from the image's centre to the farthest visible pixel, as a fraction of width."""
    a, w = img.getchannel("A").load(), img.width
    c = w / 2
    return max((x + 0.5 - c) ** 2 + (y + 0.5 - c) ** 2
               for y in range(img.height) for x in range(w) if a[x, y] > 16) ** 0.5 / w


def place(mark, size, radius):
    """The mark, centred on a clear square of `size` px, its farthest pixel at `radius` * size."""
    x0, y0, x1, y1 = mark.getchannel("A").point(lambda v: 255 if v > 16 else 0).getbbox()
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    half = max(x1 - cx, y1 - cy) + 1
    square = mark.transform((round(2 * half),) * 2, Image.EXTENT,
                            (cx - half, cy - half, cx + half, cy + half), Image.BICUBIC)
    side = round(square.width * reach(square) / radius)
    wide = Image.new("RGBA", (side, side), (146, 158, 162, 0))
    wide.paste(square, ((side - square.width) // 2,) * 2)
    return wide.resize((size, size), Image.LANCZOS)


def flat_icon(mark, size):
    img = Image.new("RGBA", (size, size), BACK)
    img.alpha_composite(place(mark, size, FLAT))
    return img


def write_launcher_icons(mark):
    res = "app/src/main/res"
    for density, size in (("mdpi", 108), ("hdpi", 162), ("xhdpi", 216), ("xxhdpi", 324),
                          ("xxxhdpi", 432)):
        img = place(mark, size, FOREGROUND)
        assert reach(img) <= SAFE, f"{density}: the mark leaves the safe zone"
        save(img, f"{res}/mipmap-{density}/ic_launcher_foreground.webp")
    (ROOT / res / "values/ic_launcher_background.xml").write_text(
        '<?xml version="1.0" encoding="utf-8"?>\n<resources>\n'
        '    <color name="ic_launcher_background">#%02X%02X%02X</color>\n'
        '</resources>' % BACK[:3], encoding="utf-8")
    for path in (MASTER, "fastlane/metadata/android/en-US/images/icon.png"):
        save(flat_icon(mark, 512), path)
    save(flat_icon(mark, 256), APP_ICON)


# ─── the outputs ───────────────────────────────────────────────────────────────────────────────

def png_bytes(img):
    b = io.BytesIO()
    img.save(b, "PNG", optimize=True)
    return b.getvalue()


def save(img, path):
    target = ROOT / path
    if target.suffix == ".webp":
        img.save(target, "WEBP", lossless=True)
    else:
        img.save(target, "PNG", optimize=True)


def write_ico(app, path):
    """16..128 as 32-bit DIBs and 256 as PNG, as shell/windows/make-icon.ps1 does."""
    entries = []
    for n in (16, 24, 32, 48, 64, 128, 256):
        frame = app.resize((n, n), Image.LANCZOS)
        if n == 256:
            entries.append((n, png_bytes(frame)))
            continue
        head = struct.pack("<IiiHHIIiiII", 40, n, n * 2, 1, 32, 0, 0, 0, 0, 0, 0)
        pixels = frame.transpose(Image.FLIP_TOP_BOTTOM).tobytes("raw", "BGRA")
        mask = bytes((n + 31) // 32 * 4 * n)
        entries.append((n, head + pixels + mask))
    offset = 6 + 16 * len(entries)
    out = struct.pack("<HHH", 0, 1, len(entries))
    for n, data in entries:
        out += struct.pack("<BBBBHHII", n % 256, n % 256, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    (ROOT / path).write_bytes(out + b"".join(d for _, d in entries))


def write_window_icon(app, path):
    data = png_bytes(app.resize((128, 128), Image.LANCZOS))
    lines = ["// shell/sdl/window_icon.h - GENERATED by shell/make-trance-logo.py. DO NOT EDIT.",
             "//",
             "// The TranceTracker mark (docs/images/icon-app.png) as a 128x128 PNG, embedded for",
             "// SDL_SetWindowIcon on the platforms that do not read the icon out of the executable",
             "// (desktop Linux). Decoded once at start-up in sdl-video.cpp.",
             "#ifndef POCKETTRACKER_WINDOW_ICON_H",
             "#define POCKETTRACKER_WINDOW_ICON_H",
             "",
             "static const unsigned char kWindowIconPng[] = {"]
    lines += ["    " + " ".join(f"0x{b:02x}," for b in data[i:i + 16]) for i in range(0, len(data), 16)]
    lines += ["};", f"static const unsigned int kWindowIconPngLen = {len(data)};", "",
              "#endif  // POCKETTRACKER_WINDOW_ICON_H", ""]
    (ROOT / path).write_text("\n".join(lines), encoding="utf-8")


def main():
    mask = word_mask()

    # Each file has the same artwork at its own size, so each is measured on itself.
    for path in ("docs/images/logo-app.png",
                 "docs/images/logo-dark.png",
                 "app/src/main/assets/themes/amiga/bg_branding_panel.png",
                 "app/src/main/assets/themes/amiga-2/bg_branding_panel.png",
                 "shell/miyoo/boxart.png"):
        img = original(path)
        save(reword(img, mask, word_box(img)), path)

    # The pre-Android 8 launcher icons (minSdk is 26, so no phone shows them): measured on the largest density, scaled to the others.
    res = "app/src/main/res"
    for name in ("ic_launcher", "ic_launcher_round"):
        big = original(f"{res}/mipmap-xxxhdpi/{name}.webp")
        box = word_box(big)
        for density in ("mdpi", "hdpi", "xhdpi", "xxhdpi", "xxxhdpi"):
            path = f"{res}/mipmap-{density}/{name}.webp"
            img = original(path)
            k = img.width / big.width
            save(reword(img, mask, tuple(v * k for v in box)), path)

    mark = iso_mark(TT)
    write_launcher_icons(mark)
    app = Image.open(ROOT / APP_ICON).convert("RGBA")
    write_ico(app, "shell/windows/PocketTracker.ico")
    write_window_icon(app, "shell/sdl/window_icon.h")

    save(mark, "docs/images/logo-iso-transp.png")
    flat = Image.new("RGBA", mark.size, BACK)
    flat.alpha_composite(mark)
    save(flat.convert("RGB"), "docs/images/logo-iso.png")
    for density in ("mdpi", "hdpi", "xhdpi", "xxhdpi"):
        path = f"{res}/drawable-{density}/ic_splash_logo.png"
        save(mark.resize(original(path).size, Image.LANCZOS), path)


if __name__ == "__main__":
    main()
