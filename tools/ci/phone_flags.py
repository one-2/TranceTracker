#!/usr/bin/env python3
"""The phone test builds are Android Debug builds. Every file of the app itself must compile with -O2
or better there, or the screens are drawn unoptimised.

Configures native/ as Android on this machine, with a stand-in for Oboe and for one NDK source file,
and reads the compile commands. Nothing is built and no NDK is needed, so the NDK's own flags are not
part of the check.
"""
import json
import pathlib
import re
import shlex
import subprocess
import sys
import tempfile

NATIVE = pathlib.Path(__file__).resolve().parents[2] / "native"
SHELL = NATIVE.parent / "shell"


def main():
    with tempfile.TemporaryDirectory() as tmp:
        tmp = pathlib.Path(tmp)
        (tmp / "oboe").mkdir()
        (tmp / "oboe" / "oboeConfig.cmake").write_text("add_library(oboe::oboe INTERFACE IMPORTED)\n")
        (tmp / "ndk" / "sources" / "android" / "cpufeatures").mkdir(parents=True)
        (tmp / "ndk" / "sources" / "android" / "cpufeatures" / "cpu-features.c").touch()
        done = subprocess.run(
            ["cmake", "-S", str(NATIVE), "-B", str(tmp / "build"), "-DANDROID=ON", f"-DANDROID_NDK={tmp / 'ndk'}",
             f"-Doboe_DIR={tmp / 'oboe'}", "-DCMAKE_BUILD_TYPE=Debug", "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON"],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, check=False)
        if done.returncode != 0:
            print(done.stdout)
            print("FAIL: native/ does not configure")
            return 1
        commands = json.loads((tmp / "build" / "compile_commands.json").read_text())

    checked, slow = {}, []
    for entry in commands:
        source = pathlib.Path(entry["file"]).resolve()
        if source.is_relative_to(SHELL):
            part = "shell"
        elif source.is_relative_to(NATIVE) and source.relative_to(NATIVE).parts[0] != "vendor":
            part = source.relative_to(NATIVE).parts[0]
        else:
            continue
        flags = [f for f in shlex.split(entry["command"]) if re.fullmatch(r"-O\w*", f)]
        checked[part] = checked.get(part, 0) + 1
        if not flags or flags[-1] not in ("-O2", "-O3"):   # the last one wins
            slow.append(str(source.relative_to(NATIVE.parent)))

    missing = [part for part in ("songcore", "ui", "tabletop", "shell") if not checked.get(part)]
    if missing:
        print(f"FAIL: no file checked in {', '.join(missing)}")
        return 1
    if slow:
        print(f"FAIL: {len(slow)} file(s) of the phone test build without -O2:")
        print("\n".join(sorted(slow)))
        return 1
    print(f"ok: {sum(checked.values())} files of the phone test build compile with -O2 or -O3")
    return 0


if __name__ == "__main__":
    sys.exit(main())
