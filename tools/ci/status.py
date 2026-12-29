#!/usr/bin/env python3
"""Write status.json from the jobs' outputs (env NEEDS = toJSON(needs)) and the bench rows."""
import datetime
import json
import os
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]

# name, job, build output, tests output, note
PLATFORMS = [
    ("Android arm64-v8a", "android-arm64", "build", "tests",
     "tests = the Pixel 8 Pro job: standard-load bench within budget on an arm64 VM"),
    ("Android x86_64", "android-x86_64", "build", "tests", "tests = engine smoke run on the VM"),
    ("Linux handheld PortMaster aarch64", "portmaster", "build", "tests",
     "tests = engine smoke run under qemu"),
    ("TrimUI Brick / Smart Pro (NextUI)", "portmaster", "nextui", "tests",
     "same binary as PortMaster"),
    ("Miyoo Mini / Mini+ (armhf)", "miyoo", "build", "tests",
     "tests = engine smoke run under qemu; 128 MB limit not tested; toolchain not verified against a "
     "publisher checksum; the SDL2 fork upstream is gone (404), so the package build can fail"),
    ("Linux desktop x86-64", "linux-x64", "build", "tests", "tests = engine smoke run"),
    ("Windows x86-64", "windows-x64", "build", "tests", "tests = engine smoke run"),
]


def main():
    needs = json.loads(os.environ["NEEDS"])

    def output(job, key):
        # The arm64 test is the gate job itself, which fails for real: its result, not an output.
        if job == "android-arm64" and key == "tests":
            return {"success": "pass", "failure": "fail"}.get(needs.get("pixel", {}).get("result"), "not run")
        return needs.get(job, {}).get("outputs", {}).get(key) or "not run"

    platforms = [{"name": name, "build": output(job, build), "tests": output(job, tests),
                  "device": "not run", "note": note}
                 for name, job, build, tests, note in PLATFORMS]
    bench_file = pathlib.Path(sys.argv[1])
    bench = json.loads(bench_file.read_text(encoding="utf-8")) if bench_file.is_file() else []
    status = {"updated": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
              "platforms": platforms, "bench": bench}
    pathlib.Path("status.json").write_text(json.dumps(status, indent=2) + "\n", encoding="utf-8")

    table = ["| platform | build | tests | device | note |", "|---|---|---|---|---|"]
    table += [f"| {p['name']} | {p['build']} | {p['tests']} | {p['device']} | {p['note']} |" for p in platforms]
    print("\n".join(table))

    doc = (ROOT / "PLATFORMS.md").read_text(encoding="utf-8")
    missing = [p["name"] for p in platforms if f"| {p['name']} |" not in doc]
    if missing:
        print(f"::warning::PLATFORMS.md has no row for: {', '.join(missing)}", file=sys.stderr)


if __name__ == "__main__":
    main()
