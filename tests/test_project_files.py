#!/usr/bin/env python3
"""Project files from strangers: none of them may write outside the output folder.

    tests/test_project_files.py
    CTAPJ=./build/ctapj           which binary to test (default)
"""
import base64
import json
import os
import subprocess
import sys
import tempfile
import zipfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CTAPJ = os.environ.get("CTAPJ", str(ROOT / "build" / "ctapj"))
bad = 0


def check(name: str, passed: bool, detail: str = "") -> None:
    global bad
    if not passed:
        bad += 1
        print(f"    FAIL {name}: {detail[:400]}")


def png() -> str:
    def chunk(kind: bytes, data: bytes) -> bytes:
        return len(data).to_bytes(4, "big") + kind + data + zlib.crc32(kind + data).to_bytes(4, "big")
    head = (1).to_bytes(4, "big") * 2 + bytes([8, 2, 0, 0, 0])
    return base64.b64encode(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", head) + chunk(b"IDAT", zlib.compress(bytes(4))) + chunk(b"IEND", b"")).decode()


def project(slug: str = "about", picture: str = "a.png", edited: str = "docs/notes.md") -> dict:
    return {"ctapj": 1, "name": "Guest", "kind": 0, "lang": 0,
            "pages": [{"title": "Home", "slug": "index", "nav": True, "feature": -1}, {"title": "Other", "slug": slug, "nav": True, "feature": -1}],
            "blocks": [{"type": 3, "page": 0, "id": 1, "items": picture}],
            "assets": [{"name": picture, "data": png()}], "edited": [{"path": edited, "removed": False, "text": "hello"}]}


def generate(data: dict, to: str) -> tuple[int, str, list[str]]:
    """Returns the exit code, the messages and every file that appeared, relative to the output folder."""
    with tempfile.TemporaryDirectory(prefix="ctapj-files-") as tmp:
        base = Path(tmp, "a", "b", "c", "d")
        base.mkdir(parents=True)
        source = Path(tmp, "p.ctapj")
        source.write_text(json.dumps(data))
        out = base / to
        r = subprocess.run([CTAPJ, "--generate", str(source), str(out)], capture_output=True, text=True)
        if to.endswith(".zip"):
            names = zipfile.ZipFile(out).namelist() if out.exists() else []
        else:
            names = [os.path.relpath(p, out) for p in Path(tmp).rglob("*") if p.is_file() and p != source]
        return r.returncode, r.stderr, names


def main() -> int:
    for to in ("app", "app.zip"):
        code, log, names = generate(project(), to)
        check(f"{to}: a normal project works", code == 0 and any(n.endswith("docs/notes.md") for n in names) and any(n.endswith("public/img/a.png") for n in names) and any(n.endswith("public/about.html") for n in names), f"{code} {log} {names}")
        for harmless in ("./notes.md", "docs//notes.md", "docs/a..b.md", "...md"):
            code, log, names = generate(project(edited=harmless), to)
            check(f"{to}: {harmless} is allowed", code == 0, log)
        for evil in ("../../escaped", "/tmp/ctapj-escaped", "docs/../../../escaped", "..", "..\\..\\escaped", "C:\\escaped", "docs\\..\\..\\escaped"):
            for field in ("slug", "picture", "edited"):
                code, log, names = generate(project(**{field: evil}), to)
                check(f"{to}: {field} {evil!r} is refused", code != 0 and "outside" in log and not names, f"{code} {log} {names}")
    check("nothing reached /tmp", not list(Path("/tmp").glob("ctapj-escaped*")))
    print("project files:", "ok" if not bad else f"{bad} failed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
