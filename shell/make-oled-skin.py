#!/usr/bin/env python3
"""Draw the OLED button skin: app/src/main/assets/themes/oled/*.png.

    python3 shell/make-oled-skin.py

Needs Pillow. No build runs this: the outputs are committed. Every pixel is drawn here; no other
image is read.

The panels around the screen and behind the buttons are pure black (#000000), so an OLED screen
leaves them unlit. A key is black with a thin dim outline. A pressed key has a dim fill, a brighter
outline and sits lower.

The key shapes keep the outline of the label area of the other skins (skin/portrait2.cpp places the
labels): the same image sizes, the same cap rectangle, and the same drop when pressed.
"""
from pathlib import Path

from PIL import Image, ImageDraw

OUT = Path(__file__).resolve().parent.parent / "app/src/main/assets/themes/oled"

BLACK = (0, 0, 0, 255)
CLEAR = (0, 0, 0, 0)
SS = 4  # drawn this much larger, then scaled down: smooth corners

OUTLINE = (58, 58, 58, 255)          # a key at rest
FILL_DOWN = (44, 44, 44, 255)        # a pressed key
OUTLINE_DOWN = (168, 168, 168, 255)

WIDTH_PX = 3       # the outline, in pixels of the finished image
RADIUS = 24        # the corner
DROP = 8           # how far a pressed cap moves down

# name -> (image size, cap box at rest: left, top, right, bottom)
KEYS = {
    "btn_square": ((265, 265), (27, 10, 238, 220)),
    "btn_wide": ((528, 264), (30, 10, 502, 220)),
}


def key(size, box, fill, outline, drop):
    w, h = size
    img = Image.new("RGBA", (w * SS, h * SS), CLEAR)
    left, top, right, bottom = box
    ImageDraw.Draw(img).rounded_rectangle(
        [left * SS, (top + drop) * SS, right * SS - 1, (bottom + drop) * SS - 1],
        radius=RADIUS * SS, fill=fill, outline=outline, width=WIDTH_PX * SS)
    return img.resize(size, Image.LANCZOS)


def save(img, name):
    img.save(OUT / name, "PNG", optimize=True)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    # The panels are stretched to their bands, so a small black square is enough.
    panel = Image.new("RGB", (16, 16), BLACK[:3])
    for name in ("bg_top_panel", "bg_branding_panel", "bg_button_backing", "bg_screen_bezel"):
        save(panel, name + ".png")

    for name, (size, box) in KEYS.items():
        normal = key(size, box, BLACK, OUTLINE, 0)
        pressed = key(size, box, FILL_DOWN, OUTLINE_DOWN, DROP)
        save(normal, name + "_normal.png")
        save(pressed, name + "_pressed.png")
        if name == "btn_square":  # A and B: the same key
            save(normal, name + "_normal_dark.png")
            save(pressed, name + "_pressed_dark.png")


if __name__ == "__main__":
    main()
