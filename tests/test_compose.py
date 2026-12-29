#!/usr/bin/env python3
"""The generated compose.yaml: data survives, and the app can log in to its database.

    tests/test_compose.py
    CTAPJ=./build/ctapj           which binary to test (default)
"""
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CTAPJ = os.environ.get("CTAPJ", str(ROOT / "build" / "ctapj"))
POSTGRES, MYSQL, MARIADB = 2, 3, 4
bad = 0


def check(name: str, passed: bool, detail: str = "") -> None:
    global bad
    if not passed:
        bad += 1
        print(f"    FAIL {name}: {detail[-600:]}")


def generate(**project) -> dict[str, str]:
    data = {"ctapj": 1, "name": "Box", "kind": 0, "lang": 0, "opts": 1, "pages": [{"title": "Home", "slug": "index"}], "blocks": [], "assets": [],
            "collections": [{"name": "things", "label": "Things", "read": 0, "create": 0, "feature": -1, "fields": [{"name": "title", "type": 0}]}]} | project
    with tempfile.TemporaryDirectory(prefix="ctapj-compose-") as tmp:
        Path(tmp, "p.ctapj").write_text(json.dumps(data))
        subprocess.run([CTAPJ, "--generate", f"{tmp}/p.ctapj", f"{tmp}/app"], check=True, stdout=subprocess.DEVNULL, env={**os.environ, "CTAPJ_LINT": "1"})
        return {n: Path(tmp, "app", n).read_text() for n in ("compose.yaml", ".gitignore", ".dockerignore")}


def main() -> int:
    seen = set()
    for index in range(5):
        text = generate(db=POSTGRES, db_ver=index)["compose.yaml"]
        version = int(re.search(r"postgres:(\d+)", text)[1])
        seen.add(version)
        check(f"postgres {version} keeps its data", f"- db-data:/var/lib/postgresql{'/data' if version < 18 else ''}\n" in text, text)
    check("old and new versions were seen", min(seen) < 18 <= max(seen), str(seen))
    for db, prefix in ((MYSQL, "MYSQL"), (MARIADB, "MARIADB")):
        text = generate(db=db, db_user="shop", db_name="shop_db")["compose.yaml"]
        check(f"{prefix}: the user of the app exists", f'{prefix}_USER: "shop"' in text and f"{prefix}_PASSWORD: ${{APP_DB_PASSWORD}}" in text and f'{prefix}_DATABASE: "shop_db"' in text, text)
        text = generate(db=db, db_user="root")["compose.yaml"]
        check(f"{prefix}: root is not created twice", f"{prefix}_USER" not in text, text)       # the image refuses that and stops
    files = generate(db=POSTGRES)
    check("passwords stay out of git and of the image", ".env\n" in files[".gitignore"] and ".env\n" in files[".dockerignore"])
    check("settings in .env reach the image", ".env\n" not in generate(db=POSTGRES, cfg=4)[".dockerignore"])
    print("compose:", "ok" if not bad else f"{bad} failed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
