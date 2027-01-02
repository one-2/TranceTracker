#!/usr/bin/env python3
"""pt-tracker and pt-tabletop do not include each other (docs/SPLIT-TABLETOP.md).

Reads the two libraries' source lists from native/CMakeLists.txt. A library's files are its sources, the
headers beside them and, for pt-tabletop, native/tabletop and its headers under native/ui. Only direct
includes count: both reach the other's headers through pt-kit's (input_dispatcher.h).
"""
import re
import sys
from pathlib import Path

native = Path(__file__).resolve().parents[2] / "native"
cmake = (native / "CMakeLists.txt").read_text(encoding="utf-8")


def files(lib, extra=()):
    block = re.search(r"add_library\(%s STATIC\n(.*?)\n\)" % lib, cmake, re.S)
    if not block:
        sys.exit("FAIL: no add_library(%s STATIC ...) in native/CMakeLists.txt" % lib)
    out = set(block.group(1).split()) | set(extra)
    out |= {f[:-4] + ".h" for f in out if f.endswith(".cpp") and (native / (f[:-4] + ".h")).exists()}
    return out


tracker = files("pt-tracker")
tabletop = files("pt-tabletop", [p.relative_to(native).as_posix() for p in (native / "tabletop").glob("*.h")]
                 + ["ui/tabletop_map.h", "ui/dispatch/tabletop_controller.h", "ui/dispatch/tabletop_host.h"])

bad = []
for own, other in ((tracker, tabletop), (tabletop, tracker)):
    for f in sorted(own):
        for inc in re.findall(r'^\s*#include "([^"]+)"', (native / f).read_text(encoding="utf-8"), re.M):
            if inc in other:
                bad.append("%s includes %s" % (f, inc))
print("\n".join(bad))
if bad:
    sys.exit("FAIL: pt-tracker and pt-tabletop include each other")
print("ok: no include between pt-tracker (%d files) and pt-tabletop (%d files)" % (len(tracker), len(tabletop)))
