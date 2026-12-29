#!/usr/bin/env python3
"""Scale a pt-bench JSON from the CI VM to each device, and check the gate.

  evaluate.py check VM.json [--report REPORT.json] [--out bench.json]
                                                   exit 1 if the gate device is over budget
                                                   REPORT.json (heavy load, parts) cannot fail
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


def scaled(config, device, us, deadline):
    return 100.0 * us * device["time_factor"] / deadline


def factor_text(config, device):
    text = f"{device['basis']}: VM time x {device['time_factor']}"
    if device["basis"] == "assumed":
        text += (f" (Geekbench 6 single core: VM {config['vm']['geekbench6_single']}, "
                 f"device {device['geekbench6_single']})")
    return text


def load_row(config, device, r, deadline):
    pct = lambda us: scaled(config, device, us, deadline)
    mean, p99, worst = pct(r["mean_us"]), pct(r["p99_us"]), pct(r["worst_us"])
    basis = (f"{factor_text(config, device)}; n={r['n']} blocks, {r['runs']} runs; "
             f"mean sd {pct(r['sd_us']):.2f}; run means {pct(r['run_mean_min_us']):.2f}-"
             f"{pct(r['run_mean_max_us']):.2f}; p99 {p99:.2f}; worst {worst:.2f}")
    if not r["sane"]:
        basis = "INVALID RUN; " + basis
    row = {"device": device["name"], "load": r["load"], "cpu_pct": round(mean, 2), "basis": basis}
    line = (f"| {device['name']} | {r['load']} | {mean:.2f} | {p99:.2f} | {worst:.2f} | "
            f"{r['n']} | {device['basis']}{'' if r['sane'] else ', INVALID'} |")
    return row, line, mean, p99


def part_rows(config, parts, deadline):
    """A part's cost is its row minus its baseline row. The range is from the extreme run means."""
    rows, lines = [], []
    by_name = {r["load"]: r for r in parts}
    for r in parts:
        base = by_name.get(r["baseline"])
        sane = r["sane"] and (base is None or base["sane"])
        cells = []
        for device in config["devices"]:
            pct = lambda us: scaled(config, device, us, deadline)
            total = pct(r["mean_us"])
            text = (f"{factor_text(config, device)}; n={r['n']} blocks, {r['runs']} runs; "
                    f"whole block mean {total:.3f}, sd {pct(r['sd_us']):.3f}, run means "
                    f"{pct(r['run_mean_min_us']):.3f}-{pct(r['run_mean_max_us']):.3f}, "
                    f"p99 {pct(r['p99_us']):.3f}")
            if base:
                cost = pct(r["mean_us"] - base["mean_us"])
                low = pct(r["run_mean_min_us"] - base["run_mean_max_us"])
                high = pct(r["run_mean_max_us"] - base["run_mean_min_us"])
                text = f"part = block mean minus {r['baseline']}, range {low:.3f} to {high:.3f}; " + text
            else:
                cost, low, high = total, pct(r["run_mean_min_us"]), pct(r["run_mean_max_us"])
                text = "baseline, not a part; " + text
            if not sane:
                text = "INVALID RUN; " + text
            rows.append({"device": device["name"], "load": f"part: {r['load']}",
                         "cpu_pct": round(cost, 3), "basis": text})
            cells.append(f"{cost:.3f} ({low:.3f} to {high:.3f})")
        us = r["mean_us"] - base["mean_us"] if base else r["mean_us"]
        lines.append(f"| {r['load'].replace('|', '/')} | {us:.2f} | {' | '.join(cells)} | {r['n']} | "
                     f"{'yes' if sane else 'NO'} |")
    return rows, lines


def check(args):
    config = load(DEVICES)
    vm = load(args.vm)
    deadline = vm["deadline_us"]
    budget = config["budget"]
    rows, failures, lines = [], [], []

    # The extra report never fails the check.
    extra = []
    if args.report:
        try:
            extra = load(args.report)["loads"]
        except (OSError, ValueError, KeyError) as error:
            print(f"::warning::no heavy load and no parts: {error}")
    loads = [r for r in extra if not r["baseline"] and not r["load"].startswith("base-")]
    parts = [r for r in extra if r not in loads]

    for device in config["devices"]:
        for name, r in by_load(vm).items():
            row, line, mean, p99 = load_row(config, device, r, deadline)
            rows.append(row)
            lines.append(line)
            if name != budget["load"]:
                continue
            if not r["sane"]:
                failures.append(f"{name}: the run is invalid (silent, non-finite or too few voices)")
            if device["gate"]:
                if mean > budget["mean_pct"]:
                    failures.append(f"{device['name']}: mean {mean:.2f}% > {budget['mean_pct']}%")
                if p99 > budget["p99_pct"]:
                    failures.append(f"{device['name']}: p99 {p99:.2f}% > {budget['p99_pct']}%")
        for r in loads:
            row, line, _, _ = load_row(config, device, r, deadline)
            rows.append(row)
            lines.append(line)
    if budget["load"] not in by_load(vm):
        failures.append(f"the report has no '{budget['load']}' load")

    print("| device | load | mean % | p99 % | worst % | n | basis |")
    print("|---|---|---|---|---|---|---|")
    print("\n".join(lines))
    print(f"\nBudget for the gate device: mean <= {budget['mean_pct']}%, p99 <= {budget['p99_pct']}% "
          f"of {deadline / 1000:.3f} ms.")

    if parts:
        added, table = part_rows(config, parts, deadline)
        rows += added
        print("\nParts. Cost = block mean minus the baseline block mean, as % of the deadline. The range "
              "is from the extreme run means. The base- rows show the whole block.\n")
        names = " | ".join(f"{d['name']} % ({d['basis']})" for d in config["devices"])
        print(f"| part | VM us (measured) | {names} | n | valid |")
        print("|---" * (len(config["devices"]) + 4) + "|")
        print("\n".join(table))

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
    c.add_argument("--report")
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
