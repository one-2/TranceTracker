#!/usr/bin/env python3
"""Record one secondary check:  check.py <dir> <id> <result> <detail>.  status.py reads <dir>.

result is pass, fail or 'not run'. It never fails the step: the result is the record.
"""
import json
import os
import pathlib
import sys


def record(directory, ident, result, detail):
    out = pathlib.Path(directory)
    out.mkdir(parents=True, exist_ok=True)
    (out / f"{ident}.json").write_text(json.dumps({"id": ident, "result": result, "detail": detail}) + "\n",
                                       encoding="utf-8")
    line = f"{ident}: {result}. {detail}"
    print(line)
    if result != "pass":
        print(f"::warning title={ident}::{line} (this check does not fail the run)")
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a", encoding="utf-8") as f:
            f.write(f"- {line}\n")


if __name__ == "__main__":
    record(*sys.argv[1:5])
