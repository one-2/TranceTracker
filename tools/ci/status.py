#!/usr/bin/env python3
"""Write status.json: the jobs' outputs (env NEEDS = toJSON(needs)), the bench rows and the checks.

  status.py <bench.json> <dir of check.py records>
"""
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
     "tests = engine smoke run under qemu; toolchain not verified against a publisher checksum; the SDL2 "
     "fork XK9274/sdl2_miyoo is gone (404) and no replacement is in use, so the package build fails"),
    ("Linux desktop x86-64", "linux-x64", "build", "tests", "tests = engine smoke run"),
    ("Windows x86-64", "windows-x64", "build", "tests", "tests = engine smoke run"),
]

# id (check.py), platform. A check with no record shows as 'not run'.
CHECKS = [
    ("android-emulator-start", "Android x86_64"),
    ("android-emulator-audio", "Android x86_64"),
    ("android-emulator-demo", "Android x86_64"),
    ("linux-x64-maxload", "Linux desktop x86-64"),
    ("portmaster-qemu-128mb", "Linux handheld PortMaster aarch64"),
    ("miyoo-qemu-128mb", "Miyoo Mini / Mini+ (armhf)"),
]


def read_checks(directory):
    checks = []
    for ident, platform in CHECKS:
        record = pathlib.Path(directory) / f"{ident}.json"
        found = (json.loads(record.read_text(encoding="utf-8")) if record.is_file()
                 else {"result": "not run", "detail": "no record: the job or step did not finish"})
        checks.append({"id": ident, "platform": platform, "result": found["result"], "detail": found["detail"]})
    return checks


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
    checks = read_checks(sys.argv[2])
    status = {"updated": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
              "platforms": platforms, "checks": checks, "bench": bench}
    pathlib.Path("status.json").write_text(json.dumps(status, indent=2) + "\n", encoding="utf-8")

    table = ["| platform | build | tests | device | note |", "|---|---|---|---|---|"]
    table += [f"| {p['name']} | {p['build']} | {p['tests']} | {p['device']} | {p['note']} |" for p in platforms]
    print("\n".join(table))
    print("\n| check | result | detail |\n|---|---|---|")
    for c in checks:
        print(f"| {c['id']} | {c['result']} | {c['detail'].replace('|', '/').replace(chr(10), ' ')} |")

    doc = (ROOT / "PLATFORMS.md").read_text(encoding="utf-8")
    missing = [p["name"] for p in platforms if f"| {p['name']} |" not in doc]
    if missing:
        print(f"::warning::PLATFORMS.md has no row for: {', '.join(missing)}", file=sys.stderr)


if __name__ == "__main__":
    main()
