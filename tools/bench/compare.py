#!/usr/bin/env python3
"""Compare two builds: speed with pt-bench, audio bytes with render_ptp.

  compare.py --bench BASE HEAD [--runs N] [--seconds S]
  compare.py --render BASE HEAD SONG.ptp...

Prints Markdown. The speed runs alternate base and head (AB BA), so that a change of the machine's
speed reaches both. It is a report: a slower head or a different byte does not fail it.
"""
import argparse
import filecmp
import json
import os
import pathlib
import platform
import statistics
import subprocess
import sys
import tempfile

LOADS = ("standard", "heavy")
METRICS = (("mean_us", "mean"), ("p99_us", "p99"))
STEM_MODES = (0, 1, 2, 9, 10)     # as .github/workflows/engine-tests.yml
SOUNDS = pathlib.Path(__file__).resolve().parents[2] / "sounds"


def bench_once(binary, load, seconds, tmp):
    out = tmp / "run.json"
    subprocess.run([binary, "--load", load, "--seconds", str(seconds), "--runs", "1", "--warmup", "1",
                    "--json", str(out)], check=True, stdout=subprocess.DEVNULL)
    return json.loads(out.read_text())["loads"][0]


def verdict(base, head):
    if max(head) < min(base):
        return "faster"
    if min(head) > max(base):
        return "slower"
    return "inside spread"


def spread(values):
    return f"{statistics.median(values):.1f} ({min(values):.1f} to {max(values):.1f})"


def compare_speed(binaries, runs, seconds, tmp):
    results = {(load, side): [] for load in LOADS for side in binaries}
    before = os.getloadavg()[0]
    for run in range(runs):
        order = list(binaries) if run % 2 == 0 else list(binaries)[::-1]
        for load in LOADS:
            for side in order:
                results[load, side].append(bench_once(binaries[side], load, seconds, tmp))

    print(f"{runs} runs of {seconds} s for each side. {platform.machine()}, {os.cpu_count()} CPUs. "
          f"Load average {before:.1f} before, {os.getloadavg()[0]:.1f} after.\n")
    print("Time of one block in µs: median (min to max) of the runs. Less is faster.\n")
    print("| load | value | base | head | change of median | result |")
    print("|---|---|---|---|---|---|")
    for load in LOADS:
        for key, label in METRICS:
            base, head = ([r[key] for r in results[load, side]] for side in binaries)
            change = 100 * (statistics.median(head) / statistics.median(base) - 1)
            print(f"| {load} | {label} | {spread(base)} | {spread(head)} | {change:+.1f} % | {verdict(base, head)} |")


def render(binary, song, mode, out):
    # From sounds/: a song names the factory samples relative to it. The engine's log is shown on failure.
    done = subprocess.run([binary, str(song.resolve()), str(out), str(mode)], cwd=SOUNDS,
                          capture_output=True, text=True, errors="replace")
    if done.returncode != 0:
        sys.exit(f"{song.name}, stem mode {mode}: render failed\n{done.stderr[-2000:]}")


def compare_audio(binaries, songs, tmp):
    different = []
    total = 0
    for song in songs:
        for mode in STEM_MODES:
            total += 1
            outputs = []
            for side, binary in binaries.items():
                outputs.append(tmp / f"{side}.wav")
                render(binary, song, mode, outputs[-1])
            if not filecmp.cmp(*outputs, shallow=False):
                different.append(f"{song.name}, stem mode {mode}")
    print(f"Audio: {total - len(different)} of {total} renders have the same bytes "
          f"({len(songs)} songs, stem modes {' '.join(map(str, STEM_MODES))}).")
    for name in different:
        print(f"- different: {name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    what = parser.add_mutually_exclusive_group(required=True)
    what.add_argument("--bench", nargs=2, metavar=("BASE", "HEAD"), help="two pt-bench binaries")
    what.add_argument("--render", nargs=2, metavar=("BASE", "HEAD"), help="two render_ptp binaries")
    parser.add_argument("songs", nargs="*", type=pathlib.Path, help="projects for --render")
    parser.add_argument("--runs", type=int, default=10)
    parser.add_argument("--seconds", type=int, default=5)
    args = parser.parse_args()
    if args.render and not args.songs:
        parser.error("--render needs songs")

    paths = args.bench or args.render
    binaries = {"base": str(pathlib.Path(paths[0]).resolve()), "head": str(pathlib.Path(paths[1]).resolve())}
    with tempfile.TemporaryDirectory() as tmp:
        if args.bench:
            compare_speed(binaries, args.runs, args.seconds, pathlib.Path(tmp))
        else:
            compare_audio(binaries, args.songs, pathlib.Path(tmp))


if __name__ == "__main__":
    main()
