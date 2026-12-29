#!/usr/bin/env python3
"""Run pt-maxload's four variants on one target and record the check.

  load_check.py --id ID --bin pt-maxload --out out-checks [--qemu qemu-arm-static] [--cap 128M]
                [--smoke pt-bench] [--seconds 30] [--paced]

--cap runs every program in a cgroup (systemd-run, no swap) with that memory limit, after a control
that must be killed by it. The peak is the cgroup's memory.peak: under qemu it includes qemu itself.
--paced adds a second, real-time run of each variant (xruns).
"""
import argparse
import json
import pathlib
import subprocess
import sys

from check import record

HERE = pathlib.Path(__file__).resolve().parent
VARIANTS = ("sampler", "fm", "macro", "mixed")


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--id", required=True)
    p.add_argument("--bin", required=True)
    p.add_argument("--out", required=True)
    p.add_argument("--qemu")
    p.add_argument("--cap")
    p.add_argument("--smoke")
    p.add_argument("--seconds", type=float, default=30)
    p.add_argument("--paced", action="store_true")
    a = p.parse_args()

    out = pathlib.Path(a.out).resolve()
    work = out / f"{a.id}-files"
    work.mkdir(parents=True, exist_ok=True)
    emulator = [a.qemu] if a.qemu else []
    binary = str(pathlib.Path(a.bin).resolve())

    def run(command, name, timeout=1500):
        """(exit code, stdout, cgroup peak in MB or None)"""
        peak_file = work / f"{name}.peak"
        if a.cap:
            command = ["sudo", "systemd-run", "--scope", "--quiet", "-p", f"MemoryMax={a.cap}",
                       "-p", "MemorySwapMax=0", "-p", "OOMPolicy=continue",
                       "bash", str(HERE / "peak.sh"), str(peak_file), *command]
        try:
            done = subprocess.run(command, stdout=subprocess.PIPE, text=True, timeout=timeout, check=False)
            code, text = done.returncode, done.stdout
        except subprocess.TimeoutExpired:
            code, text = -1, ""
        print(f"--- {name}: exit {code}\n{text}", flush=True)
        peak = None
        if peak_file.is_file():
            peak = round(int(peak_file.read_text().strip() or 0) / 1048576, 1)
        return code, text, peak

    failures, parts = [], []
    if a.cap:
        code, _, _ = run(["python3", "-I", "-c", "b = bytearray(b'x') * (300 * 1024 * 1024)"], "control", 120)
        if code != 137:   # 137 = killed by SIGKILL, what the cgroup does
            failures.append(f"the control (300 MB under the {a.cap} cap) exited {code}, not killed: "
                            "the cap is not shown to be in force")
        _, _, base = run([*emulator, binary, "noop"], "noop", 120)
        parts.append(f"cap {a.cap}, baseline (program start only) {base} MB")
    if a.smoke:
        code, _, peak = run([*emulator, str(pathlib.Path(a.smoke).resolve()), "--smoke"], "smoke")
        parts.append(f"smoke exit {code}, peak {peak} MB")
        if code != 0:
            failures.append(f"smoke exit {code}")

    for variant in VARIANTS:
        ptp, wav = work / f"{variant}.ptp", work / f"{variant}.wav"
        code, _, _ = run([*emulator, binary, "gen", variant, str(ptp), str(wav)], f"gen-{variant}", 300)
        if code != 0:
            failures.append(f"{variant}: gen exit {code}")
            continue
        for paced in ([False, True] if a.paced else [False]):
            name = variant + ("-paced" if paced else "")
            result_file = work / f"{name}.json"
            command = [*emulator, binary, "run", str(ptp), "--seconds", str(a.seconds),
                       "--json", str(result_file)] + (["--paced"] if paced else [])
            code, _, peak = run(command, name)
            if code != 0 or not result_file.is_file():
                failures.append(f"{name}: exit {code}" + (" (killed: out of memory?)" if code == 137 else ""))
                continue
            r = json.loads(result_file.read_text())
            memory = f"peak {peak} MB (cgroup)" if a.cap else f"peak RSS {r['maxrss_kb'] / 1024:.1f} MB"
            text = (f"{name}: n={r['n']} blocks, mean {r['mean_us']} us (sd {r['sd_us']}), p99 {r['p99_us']}, "
                    f"worst {r['worst_us']}, over deadline {r['over_deadline']}")
            if paced:
                text += f", xruns {r['xruns']}"
            parts.append(f"{text}, {memory}")
            # Under qemu a late block says nothing about the device.
            if not a.qemu and (r["over_deadline"] or (paced and r["xruns"])):
                failures.append(f"{name}: blocks over the 5.333 ms deadline")

    if a.qemu:
        parts.append("qemu times are not device times")
    record(out, a.id, "fail" if failures else "pass", "; ".join(failures + parts))
    return 0


if __name__ == "__main__":
    sys.exit(main())
