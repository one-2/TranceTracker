#!/usr/bin/env python3
"""Scale a pt-bench JSON from the CI VM to each device, and check the gate.

  evaluate.py check VM.json [--out bench.json]     exit 1 if the gate device is over budget
  evaluate.py calibrate VM.json PHONE.json         write the measured factor into devices.json
"""
import argparse
import json
import pathlib
import sys

DEVICES = pathlib.Path(__file__).with_name("devices.json")


def load(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def by_load(report):
    return {entry["load"]: entry for entry in report["loads"]}


def check(args):
    config = load(DEVICES)
    vm = load(args.vm)
    deadline = vm["deadline_us"]
    budget = config["budget"]
    rows, failures, lines = [], [], []
    for device in config["devices"]:
        for name, r in by_load(vm).items():
            pct = lambda us: 100.0 * us * device["time_factor"] / deadline
            mean, p99, worst = pct(r["mean_us"]), pct(r["p99_us"]), pct(r["worst_us"])
            basis = (f"{device['basis']}: VM time x {device['time_factor']}; n={r['n']} blocks, "
                     f"{r['runs']} runs; mean sd {pct(r['sd_us']):.2f}; run means "
                     f"{pct(r['run_mean_min_us']):.2f}-{pct(r['run_mean_max_us']):.2f}; "
                     f"p99 {p99:.2f}; worst {worst:.2f}")
            rows.append({"device": device["name"], "load": name, "cpu_pct": round(mean, 2), "basis": basis})
            lines.append(f"| {device['name']} | {name} | {mean:.2f} | {p99:.2f} | {worst:.2f} | "
                         f"{r['n']} | {device['basis']} |")
            if not r["sane"]:
                failures.append(f"{name}: the run is invalid (silent, non-finite or too few voices)")
            if device["gate"] and name == budget["load"]:
                if mean > budget["mean_pct"]:
                    failures.append(f"{device['name']}: mean {mean:.2f}% > {budget['mean_pct']}%")
                if p99 > budget["p99_pct"]:
                    failures.append(f"{device['name']}: p99 {p99:.2f}% > {budget['p99_pct']}%")
    if budget["load"] not in by_load(vm):
        failures.append(f"the report has no '{budget['load']}' load")

    print("| device | load | mean % | p99 % | worst % | n | basis |")
    print("|---|---|---|---|---|---|---|")
    print("\n".join(lines))
    print(f"\nBudget for the gate device: mean <= {budget['mean_pct']}%, p99 <= {budget['p99_pct']}% "
          f"of {deadline / 1000:.3f} ms.")
    if args.out:
        with open(args.out, "w", encoding="utf-8") as f:
            json.dump(rows, f, indent=2)
    for failure in sorted(set(failures)):
        print(f"FAIL: {failure}")
    return 1 if failures else 0


def calibrate(args):
    config = load(DEVICES)
    vm, phone = by_load(load(args.vm)), by_load(load(args.phone))
    name = config["budget"]["load"]
    if not (vm[name]["sane"] and phone[name]["sane"]):
        sys.exit("one of the two runs is invalid")
    device = next(d for d in config["devices"] if d["id"] == args.device)
    device["time_factor"] = round(phone[name]["mean_us"] / vm[name]["mean_us"], 3)
    device["basis"] = "measured"
    device["source"] = (f"pt-bench on the phone, load {name}: mean {phone[name]['mean_us']} us "
                        f"(n={phone[name]['n']}); CI VM mean {vm[name]['mean_us']} us (n={vm[name]['n']})")
    with open(DEVICES, "w", encoding="utf-8", newline="\n") as f:
        json.dump(config, f, indent=2)
        f.write("\n")
    print(f"{device['name']}: time_factor = {device['time_factor']} (measured)")
    return 0


def main():
    parser = argparse.ArgumentParser()
    sub = parser.add_subparsers(dest="command", required=True)
    c = sub.add_parser("check")
    c.add_argument("vm")
    c.add_argument("--out")
    c.set_defaults(run=check)
    k = sub.add_parser("calibrate")
    k.add_argument("vm")
    k.add_argument("phone")
    k.add_argument("--device", default="pixel8pro")
    k.set_defaults(run=calibrate)
    args = parser.parse_args()
    return args.run(args)


if __name__ == "__main__":
    sys.exit(main())
