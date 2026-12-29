#!/usr/bin/env python3
"""A saved project gives exactly the same app when it is opened again.

Every ZIP contains the project it was made from. This test generates the app a second
and a third time from that file and compares all files. Undo and the automatic session
use the same reader, so they are covered as well.

    tests/test_round_trip.py
    CTAPJ=./build/ctapj           which binary to test (default)
"""
import os
import re
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CTAPJ = os.environ.get("CTAPJ", str(ROOT / "build" / "ctapj"))


def run(*args: str) -> str:
    return subprocess.run([CTAPJ, *args], check=True, capture_output=True, text=True).stdout


def contents(path: str) -> dict[str, bytes]:
    with zipfile.ZipFile(path) as z:
        return {name: z.read(name) for name in z.namelist()}


def main() -> int:
    bad = 0
    examples = len(re.findall(r"^ *\d+  ", run("--list"), re.M))
    jobs = [(str(i),) for i in range(examples)] + [("0", f"kind={kind}", "abilities=all") for kind in ("gui", "multi", "tui", "cli")] + [("0", "features=all", "abilities=all", "lang=go", "db=postgres")]
    with tempfile.TemporaryDirectory(prefix="ctapj-trip-") as tmp:
        for job in jobs:
            run("--example", job[0], f"{tmp}/0.zip", *job[1:])
            first = contents(f"{tmp}/0.zip")
            for turn in (1, 2):
                project = next(n for n in first if n.endswith(".ctapj"))
                Path(tmp, "p.ctapj").write_bytes(contents(f"{tmp}/{turn - 1}.zip")[project])
                run("--generate", f"{tmp}/p.ctapj", f"{tmp}/{turn}.zip")
                again = contents(f"{tmp}/{turn}.zip")
                changed = sorted(n for n in first.keys() | again.keys() if n != project and first.get(n) != again.get(n))
                if changed:
                    bad += 1
                    print(f"    FAIL example {' '.join(job)}, opened {turn} time(s): {', '.join(changed)[:300]}")
    print("round trip:", f"ok, {len(jobs)} projects" if not bad else f"{bad} failed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
