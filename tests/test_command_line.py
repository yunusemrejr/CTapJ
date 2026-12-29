#!/usr/bin/env python3
"""The options of --example: exact versions, chosen features, clear errors.

    tests/test_command_line.py
    CTAPJ=./build/ctapj           which binary to test (default)
"""
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CTAPJ = os.environ.get("CTAPJ", str(ROOT / "build" / "ctapj"))
bad = 0


def check(name: str, passed: bool, detail: str = "") -> None:
    global bad
    if not passed:
        bad += 1
        print(f"    FAIL {name}: {detail[:400]}")


def make(*options: str, example: str = "0") -> tuple[int, str, dict]:
    """Exit code, messages and the project that was built."""
    with tempfile.TemporaryDirectory(prefix="ctapj-cli-") as tmp:
        r = subprocess.run([CTAPJ, "--example", example, f"{tmp}/app", *options], capture_output=True, text=True)
        saved = list(Path(tmp).glob("app/*.ctapj"))
        return r.returncode, r.stderr, json.loads(saved[0].read_text()) if saved else {}


def main() -> int:
    code, log, p = make("lang=python", "ver=3.13")
    check("version by its number", code == 0 and p.get("lang_ver") == 2, f"{code} {log} {p.get('lang_ver')}")
    code, log, p = make("lang=js", "ver=2")
    check("version by position, as before", code == 0 and p.get("lang_ver") == 2, f"{code} {log}")
    code, log, p = make("db=postgres", "dbver=16")
    check("database version", code == 0 and p.get("db_ver") == 3, f"{code} {log}")
    code, log, p = make("features=contact,comments", "abilities=url_encode,hash_text")
    check("chosen features", code == 0 and p.get("features") == ["contact", "blog", "comments"], f"{code} {log} {p.get('features')}")
    check("chosen abilities", p.get("abilities") == ["url_encode", "hash_text"], str(p.get("abilities")))
    code, log, p = make("features=none", "abilities=none")
    check("nothing", code == 0 and p.get("features") == [] and p.get("abilities") == [], f"{code} {log}")
    code, log, p = make("abilities=all")
    check("all, without what a website cannot do", code == 0 and "json_format" in p["abilities"] and "port_scan" not in p["abilities"], f"{code} {log}")
    for options, word in ((("lang=go", "ver=9"), "1.27"), (("db=mysql", "dbver=5"), "8.4"), (("features=blgo",), "blog"), (("abilities=x",), "json_format"), (("abilities=port_scan",), "multi"), (("kind=gui", "features=all"), "kind=web"), (("color=red",), "color")):
        code, log, p = make(*options)
        check(f"{' '.join(options)} is explained", code == 2 and word in log and not p, f"{code} {log}")
    for example in ("foo", "3x", "-1", "99", ""):
        code, log, p = make(example=example)
        check(f"example {example!r} is refused", code == 2 and not p, f"{code} {log}")
    listed = subprocess.run([CTAPJ, "--list"], capture_output=True, text=True, check=True).stdout
    check("--list names everything", all(w in listed for w in ("Company website", "python", "3.13", "postgres", "comments", "json_format", "toml")), listed)
    print("command line:", "ok" if not bad else f"{bad} failed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
