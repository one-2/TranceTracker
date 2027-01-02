#!/usr/bin/env python3
"""The only touch input is on the simulated buttons: no tap, drag or click on the screen acts.

Fails when a source file takes a touch or mouse event anywhere but the places listed below.
tools/tests/screen_test.cpp checks what those places do with a touch on the screen.

  input_check.py [repository root]
"""
import pathlib
import re
import sys

# Where each kind of event may be named: (file glob, what finds a handler, the lines that are allowed).
RULES = [
    # SDL: the finger goes to the simulated buttons (sdl-touch.cpp). No mouse, no gesture.
    (("shell/**/*.cpp", "shell/**/*.h", "native/ui/**/*.cpp", "native/ui/**/*.h", "native/*.cpp", "native/*.h",
      "native/tabletop/**/*.cpp", "native/tabletop/**/*.h"),
     r"SDL_(MOUSE|FINGER|TOUCH|MULTIGESTURE|DOLLAR)|SDL_Get\w*(Mouse|Touch)|SDL_HINT_\w*(MOUSE|TOUCH)|"
     r"emscripten_set_(mouse|touch|click|dblclick|wheel|pointer)\w*_callback",
     {"shell/sdl/sdl-touch.cpp": None, "shell/sdl/sdl-touch.h": None,   # None: the whole file
      "shell/app.cpp": ["} else if (e.type == SDL_FINGERDOWN || e.type == SDL_FINGERUP || "
                        "e.type == SDL_FINGERMOTION) {"]}),
    # Android: SDL's own activity turns touches into SDL fingers. The app adds no listener.
    (("app/src/**/*.kt", "app/src/**/*.java"),
     r"onTouch|onInterceptTouch|dispatchTouchEvent|OnTouchListener|OnClickListener|OnLongClickListener|"
     r"GestureDetector|onGenericMotionEvent|dispatchGenericMotionEvent|OnGenericMotionListener|OnHoverListener",
     {}),
    # The web pages: page buttons beside the screen only.
    (("shell/web/*.html", "shell/web/*.js", "shell/web/stream/*.html", "shell/web/stream/*.js"),
     r"""['"](on)?(click|dblclick|auxclick|contextmenu|wheel|mouse\w+|pointer\w+|touch\w+|drag\w*|drop)['"]|"""
     r"""\.on(click|dblclick|wheel|mouse\w+|pointer\w+|touch\w+|drag\w*|drop)\s*=|"""
     r"""\son(click|dblclick|contextmenu|wheel|mouse\w+|pointer\w+|touch\w+|drag\w*|drop)=""",
     {"shell/web/index.html": [
          """<canvas id="canvas" width="640" height="480" tabindex="-1" oncontextmenu="event.preventDefault()"></canvas>""",
          # The three faders beside the screen: simulated hardware, like the buttons.
          "track.addEventListener('pointerdown', (e) => {",
          "track.addEventListener('pointermove', (e) => {",
          "for (const type of ['pointerup', 'pointercancel']) track.addEventListener(type, () => { f.grab = null; });",
          "window.addEventListener('pointerdown', resumeAudio, true);",   # a browser's gesture before sound
          "$('reload').addEventListener('click', () => {"],
      "shell/web/stream/page.js": ["$('mute').onclick = () => {", "$('play').onclick = () => {"]}),
]


def main():
    root = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path(__file__).resolve().parents[2])
    found, seen = [], 0
    for globs, pattern, allowed in RULES:
        files = sorted({f for g in globs for f in root.glob(g)})
        if not files:
            found.append(f"no file matches {globs}: the check looks in the wrong place")
        for f in files:
            name = f.relative_to(root).as_posix()
            if f.name == "smoke.mjs" or "/vendor/" in name:
                continue
            seen += 1
            ok = allowed.get(name, [])
            for number, line in enumerate(f.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
                if re.search(pattern, line) and ok is not None and line.strip() not in ok:
                    found.append(f"{name}:{number}: {line.strip()}")
    for line in found:
        print(f"touch or mouse handler: {line}")
    if found:
        print("The only touch input is on the simulated buttons (AGENTS.md).")
        return 1
    print(f"ok: no touch or mouse handler outside the allowed lines ({seen} files)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
