#!/usr/bin/env python3
"""Damaged and hostile input: pictures, project files and fonts must never crash or hang CTapJ.

Run it against a build with sanitizers to see more than crashes:
    ./run.sh --debug --version; CTAPJ=./build/debug/ctapj tests/test_damaged_files.py

    tests/test_damaged_files.py
    CTAPJ=./build/ctapj           which binary to test (default)
"""
import base64
import json
import os
import random
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CTAPJ = os.environ.get("CTAPJ", str(ROOT / "build" / "ctapj"))
bad = 0


def check(name: str, passed: bool, detail: str = "") -> None:
    global bad
    if not passed:
        bad += 1
        print(f"    FAIL {name}: {detail[-500:]}")


def run(project: bytes, home: str | None = None) -> tuple[int, str]:
    """Generates an app from the project. A negative code is a crash, 99 a sanitizer report, -99 a hang."""
    with tempfile.TemporaryDirectory(prefix="ctapj-damaged-") as tmp:
        Path(tmp, "p.ctapj").write_bytes(project)
        env = {**os.environ, "HOME": home or tmp, "XDG_DATA_HOME": tmp, "ASAN_OPTIONS": "detect_leaks=0:exitcode=99", "UBSAN_OPTIONS": "halt_on_error=1:exitcode=99"}
        try:
            r = subprocess.run([CTAPJ, "--generate", f"{tmp}/p.ctapj", f"{tmp}/out"], capture_output=True, env=env, timeout=30)
        except subprocess.TimeoutExpired:
            return -99, "still running after 30 seconds"
        return r.returncode, r.stderr.decode(errors="replace")


def survived(code: int) -> bool:
    return code in (0, 1)


def with_picture(name: str, data: bytes) -> bytes:
    return json.dumps({"ctapj": 1, "name": "Pic", "logo": name, "pages": [{"title": "Home", "slug": "index"}], "blocks": [{"type": 3, "id": 1, "items": name}],
                       "assets": [{"name": name, "data": base64.b64encode(data).decode()}]}).encode()


def svg(body: str, box: str = "0 0 10 10") -> bytes:
    return f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{box}">{body}</svg>'.encode()


SVGS = {
    "gradient that names itself": svg('<linearGradient id="a"><stop stop-color="url(#a)"/></linearGradient><rect width="5" height="5" fill="url(#a)"/>'),
    "two gradients in a circle": svg('<linearGradient id="a"><stop stop-color="url(#b)"/></linearGradient><linearGradient id="b"><stop stop-color="url(#a)"/></linearGradient><rect width="5" height="5" fill="url(#a)"/>'),
    "not-a-number points": svg('<path d="M nan nan L 5 5 L nan 9 Z" stroke="red"/><rect x="nan" width="5" height="5"/><circle r="nan"/>'),
    "endless points": svg('<path d="M 1e999 -1e999 L 5 5 L 0 9e30 L -9e37 3 Z" stroke="red" stroke-width="1e30"/>'),
    "not-a-number opacity": svg('<rect width="5" height="5" opacity="nan"/>'),
    "not-a-number size": svg('<rect width="5" height="5"/>', "0 0 nan nan"),
    "endless size": svg('<rect width="5" height="5"/>', "0 0 inf 1"),
    "tiny size": svg('<rect width="5" height="5"/>', "0 0 1e-42 1e-42"),
}


def png(width: int = 24, height: int = 16) -> bytes:
    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    rows = b"".join(b"\x04" + bytes((x * y * 7) % 256 for x in range(width * 3)) for y in range(height))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")


def mutate(data: bytes, seed: int) -> bytes:
    r, d = random.Random(seed), bytearray(data)
    for _ in range(r.randint(1, 8)):
        d[r.randrange(len(d))] = r.choice((0, 255, r.randrange(256)))
    return bytes(d[:r.randrange(len(d))] if r.random() < .15 else d)


def endless_font() -> bytes:
    """A real font whose character table claims to have four billion groups."""
    d = bytearray((ROOT / "assets" / "fonts" / "ui-regular.ttf").read_bytes())
    while len(d) % 4:
        d.append(0)
    table = struct.pack(">HHHHI", 0, 1, 3, 10, 12) + struct.pack(">HHIII", 12, 0, 16, 0, 0xFFFFFFFF)
    for i in range(struct.unpack(">H", d[4:6])[0]):
        at = 12 + 16 * i
        if d[at:at + 4] == b"cmap":
            d[at + 8:at + 16] = struct.pack(">II", len(d), len(table))
    return bytes(d) + table


def main() -> int:
    code, log = run(with_picture("ok.png", png()))
    check("a good picture works", code == 0, f"{code} {log}")
    for name, data in SVGS.items():
        code, log = run(with_picture("x.svg", data))
        check(f"SVG, {name}", survived(code), f"{code} {log}")
    for seed in range(60):
        code, log = run(with_picture("x.png", mutate(png(), seed)))
        check(f"PNG, mutation {seed}", survived(code), f"{code} {log}")

    code, log = run(b'{"ctapj":1,"name":"a\\\0"}')
    check("JSON, escaped zero byte", code == 1 and "not a CTapJ project" in log, f"{code} {log}")
    code, log = run(b'{"ctapj":1,"name":"\\ud83d\\ude80 \\ud83d \\udc00x \\ud83d\\uffff"}')
    check("JSON, halves of surrogate pairs", code == 0, f"{code} {log}")
    good = json.dumps({"ctapj": 1, "name": "M", "pages": [{"title": "Home", "slug": "index"}], "blocks": [{"type": t, "page": 0, "id": t + 1, "items": "a|b\nc"} for t in range(14)]}).encode()
    for seed in range(60):
        code, log = run(mutate(good, seed))
        check(f"JSON, mutation {seed}", survived(code), f"{code} {log}")

    with tempfile.TemporaryDirectory() as home:
        Path(home, ".fonts").mkdir()
        Path(home, ".fonts", "broken.ttf").write_bytes(endless_font())
        code, log = run(json.dumps({"ctapj": 1, "name": "F", "font_head": "CTapJ UI Regular", "pages": [{"title": "Home", "slug": "index"}]}).encode(), home)
        check("font with an impossible group count", code == 0, f"{code} {log}")
    print("damaged files:", "ok" if not bad else f"{bad} failed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
