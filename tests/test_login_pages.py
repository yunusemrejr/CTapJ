#!/usr/bin/env python3
"""Web apps that need accounts always have the pages to log in, sign up and administer.

Follows every link of small generated sites through the real server (Python).

    tests/test_login_pages.py
    CTAPJ=./build/ctapj           which binary to test (default)
"""
import http.client
import json
import os
import re
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CTAPJ = os.environ.get("CTAPJ", str(ROOT / "build" / "ctapj"))
EVERYONE, USER, OWNER, ADMIN = range(4)
LIST, FORM, AUTH, TEXT = 9, 10, 11, 2
bad = 0


def check(name: str, passed: bool, detail: str = "") -> None:
    global bad
    if not passed:
        bad += 1
        print(f"    FAIL {name}: {detail[-500:]}")


def records(read: int, create: int) -> list[dict]:
    return [{"name": "things", "label": "Things", "read": read, "create": create, "feature": -1, "fields": [{"name": "title", "type": 0, "required": True}]}]


def site(tmp: str, name: str, **project) -> Path:
    data = {"ctapj": 1, "name": name, "kind": 0, "lang": 0, "pages": [{"title": "Home", "slug": "index", "nav": True, "feature": -1}], "assets": [],
            "blocks": [{"type": FORM, "page": 0, "id": 1, "title": "Add", "button": "Add", "bind": "things"}, {"type": LIST, "page": 0, "id": 2, "title": "All", "bind": "things"}]} | project
    Path(tmp, f"{name}.ctapj").write_text(json.dumps(data))
    r = subprocess.run([CTAPJ, "--generate", f"{tmp}/{name}.ctapj", f"{tmp}/{name}"], capture_output=True, text=True, env={**os.environ, "CTAPJ_LINT": "1"})
    check(f"{name}: generates", r.returncode == 0, r.stderr)
    return Path(tmp, name)


def visit(app: Path) -> dict[str, tuple[int, str]]:
    """Starts the app and requests every internal link, including those the scripts create."""
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    server = subprocess.Popen([sys.executable, "main.py"], cwd=app, env={**os.environ, "APP_PORT": str(port)}, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        for _ in range(100):
            try:
                socket.create_connection(("127.0.0.1", port), .2).close()
                break
            except OSError:
                time.sleep(.1)
        text = "".join(p.read_text() for p in app.glob("public/**/*") if p.suffix in (".html", ".js"))
        seen = {}
        for link in sorted(set(re.findall(r'href(?:=|: )"(/[a-z0-9-]*)"', text))):
            c = http.client.HTTPConnection("127.0.0.1", port, timeout=10)
            c.request("GET", link)
            r = c.getresponse()
            seen[link] = (r.status, r.read().decode())
        return seen
    finally:
        server.terminate()
        server.wait()


def main() -> int:
    with tempfile.TemporaryDirectory(prefix="ctapj-login-") as tmp:
        for name, read, create in (("forum", EVERYONE, USER), ("contact", ADMIN, EVERYONE), ("tickets", OWNER, USER), ("news", EVERYONE, ADMIN)):
            links = visit(site(tmp, name, collections=records(read, create)))
            check(f"{name}: no dead links", all(status == 200 for status, _ in links.values()), str({k: v[0] for k, v in links.items()}))
            check(f"{name}: login form", 'data-auth="login"' in links.get("/login", (0, ""))[1], str(list(links)))
            check(f"{name}: signup form", 'data-auth="signup"' in links.get("/signup", (0, ""))[1], str(list(links)))
            check(f"{name}: admin panel", "/admin" in links, str(list(links)))
        own = site(tmp, "own", collections=records(EVERYONE, USER), pages=[{"title": "Home", "slug": "index"}, {"title": "Enter", "slug": "login"}],
                   blocks=[{"type": AUTH, "page": 1, "id": 1, "title": "My own words", "button": "Go", "bind": "login"}])
        check("a login page of the design is kept", "My own words" in (own / "public" / "login.html").read_text())
        check("and the missing one is added", (own / "public" / "signup.html").exists())
        plain = site(tmp, "plain", collections=records(EVERYONE, EVERYONE))
        check("no accounts, no login page", not any((plain / "public" / f"{p}.html").exists() for p in ("login", "signup", "admin")))
    print("login pages:", "ok" if not bad else f"{bad} failed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
