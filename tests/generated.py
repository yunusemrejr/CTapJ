#!/usr/bin/env python3
"""Conformance test for generated apps.

Generates command-line tools and web servers for each language, starts them for real
and checks that all of them behave the same. Languages whose toolchain is missing are
reported as skipped.

    tests/generated.py                     everything
    tests/generated.py python go           only these languages
    tests/generated.py --cli --tui --web --multi    only these kinds
    CTAPJ=./build/ctapj                    which binary to test (default)
"""
import base64
import fcntl
import hashlib
import http.client
import http.server
import json
import os
import pty
import select
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import termios
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CTAPJ = os.environ.get("CTAPJ", str(ROOT / "build" / "ctapj"))
TOOLS = {"python": "python3", "js": "node", "ts": "node", "go": "go", "rust": "cargo", "java": "javac", "php": "php", "c": "cmake", "cpp": "cmake"}
# Which databases can be tested on this machine without a server or downloads.
SQLITE = {"python", "js", "ts", "php", "c", "cpp"}
ok = bad = 0


def check(name: str, passed: bool, detail: str = "") -> None:
    global ok, bad
    if passed:
        ok += 1
    else:
        bad += 1
        print(f"    FAIL {name}: {detail[:600]}")


def generate(out: Path, *args: str) -> None:
    subprocess.run([CTAPJ, "--example", *args[:1], str(out), *args[1:]], check=True, stdout=subprocess.DEVNULL, env={**os.environ, "CTAPJ_LINT": "1"})


# ---- command line ------------------------------------------------------------------------------
JSON_IN = '{"name":"Ada \\u00e7\\u011f","n":3,"list":[1,2],"empty":{},"none":[],"deep":{"ok":true,"x":null},"rows":[{"a":1,"b":"y: z"},{"a":2,"b":"no"}]}'
JSON_OUT = """{
  "name": "Ada çğ",
  "n": 3,
  "list": [
    1,
    2
  ],
  "empty": {},
  "none": [],
  "deep": {
    "ok": true,
    "x": null
  },
  "rows": [
    {
      "a": 1,
      "b": "y: z"
    },
    {
      "a": 2,
      "b": "no"
    }
  ]
}"""
YAML_OUT = """name: "Ada çğ"
n: 3
list:
  - 1
  - 2
empty: {}
none: []
deep:
  ok: true
  x: null
rows:
  - a: 1
    b: "y: z"
  - a: 2
    b: "no\""""
CSV_IN = 'city;people;note\nBursa;30;"say ""hi""; ok"\nAnkara;200;\nİzmir;4.5;x\n'
MD_IN = "# Title\n\nHello **bold** and `a<b`\nsame *line*\n\n- one\n- [two](https://x.y)\n\n```\n<code>\n```\n"
MD_OUT = '<h1>Title</h1>\n<p>Hello <strong>bold</strong> and <code>a&lt;b</code> same <em>line</em></p>\n<ul>\n<li>one</li>\n<li><a href="https://x.y">two</a></li>\n</ul>\n<pre><code>\n&lt;code&gt;\n</code></pre>'


def test_cli(lang: str, base: Path) -> None:
    app, work, home = base / "cli", base / "files", base / "home"
    generate(app, "17", f"lang={lang}", "abilities=all")
    (work / "sub").mkdir(parents=True)
    home.mkdir()
    (work / "alpha.txt").write_text("first needle\nsecond\n")
    (work / "sub" / "beta.txt").write_text("a needle and a needle\n")
    (work / "bin.dat").write_bytes(b"\0needle")
    env = {**os.environ, "HOME": str(home)}                                # the apps keep notes there
    for name, folder in (("RUSTUP_HOME", ".rustup"), ("CARGO_HOME", ".cargo")):
        env.setdefault(name, str(Path.home() / folder))                    # rustup looks for its compilers in the real one
    build = subprocess.run(["./run.sh", "--version"], cwd=app, env=env, capture_output=True, text=True)
    check("builds", build.returncode == 0 and "1.0.0" in build.stdout, build.stdout + build.stderr)
    if build.returncode:
        return

    def run(*args: str, stdin: str | None = None, code: int = 0) -> str:
        r = subprocess.run([str(app / "run.sh"), *args], cwd=base, env=env, capture_output=True, text=True, input=stdin, stdin=subprocess.DEVNULL if stdin is None else None, timeout=60)
        check(f"{args[0]} exit code", r.returncode == code, f"{args} gave {r.returncode}, expected {code}\n{r.stdout}\n{r.stderr}")
        return r.stdout.removesuffix("\n") if code == 0 else r.stderr

    def same(name: str, got: str, want: str) -> None:
        check(name, got == want, f"\n--- got\n{got}\n--- wanted\n{want}")

    check("help lists commands", "csv-to-json" in run("--help") and "bulk-rename" in run("help"))
    check("command help", "--column" in run("csv-filter", "--help"))
    check("unknown command", "nonsense" in run("nonsense", code=2))
    check("unknown option", "--wrong" in run("hash-text", "--wrong", "x", code=2))
    same("json_format", run("json-format", JSON_IN), JSON_OUT)
    same("json_format from stdin", run("json-format", "-", stdin='[1, "a"]'), '[\n  1,\n  "a"\n]')
    check("json error", "Error" in run("json-format", '{"a": }', code=1))
    same("json_to_yaml", run("json-to-yaml", JSON_IN), YAML_OUT)
    same("csv_to_json", run("csv-to-json", CSV_IN), json.dumps([{"city": "Bursa", "people": 30, "note": 'say "hi"; ok'}, {"city": "Ankara", "people": 200, "note": ""}, {"city": "İzmir", "people": 4.5, "note": "x"}], indent=2, ensure_ascii=False))
    same("json_to_csv", run("json-to-csv", '[{"a":1,"b":"x,y"},{"b":"q\\"r","c":true}]'), 'a,b,c\n1,"x,y",\n,"q""r",true')
    same("csv_stats", run("csv-stats", CSV_IN), "column\tfilled\tempty\tmin\tmax\tmean\ncity\t3\t0\tAnkara\tİzmir\t-\npeople\t3\t0\t4.5\t200\t78.17\nnote\t2\t1\tsay \"hi\"; ok\tx\t-\n3 rows")
    same("csv_filter", run("csv-filter", CSV_IN, "City", "ank"), "city,people,note\nAnkara,200,")
    same("csv_sort", run("csv-sort", CSV_IN, "--column", "people", "--order=desc"), 'city,people,note\nAnkara,200,\nBursa,30,"say ""hi""; ok"\nİzmir,4.5,x' if lang != "x" else "")
    same("sort_lines", run("sort-lines", "b\na\nb", "--unique", "yes"), "a\nb")
    same("sort_lines flag", run("sort-lines", "b\na\nb", "--unique"), "a\nb")
    same("text_stats", run("text-stats", "one two\nüç"), "Lines\t2\nWords\t3\nCharacters\t10\nBytes\t12\nReading time\t1 min")
    same("markdown", run("markdown-to-html", MD_IN), MD_OUT)
    same("base64_encode", run("base64-encode", "Merhaba dünya"), base64.b64encode("Merhaba dünya".encode()).decode())
    same("base64_decode", run("base64-decode", base64.b64encode("Merhaba dünya".encode()).decode()), "Merhaba dünya")
    check("base64 error", "Error" in run("base64-decode", "%%%", code=1))
    same("url_encode", run("url-encode", "a b/ç?&~"), "a%20b%2F%C3%A7%3F%26~")
    same("hash_text", run("hash-text", "abc"), hashlib.sha256(b"abc").hexdigest())
    long_text = "x" * 1000
    same("hash_text long", run("hash-text", long_text), hashlib.sha256(long_text.encode()).hexdigest())
    same("timestamp to date", run("timestamp", "86400"), "1970-01-02 00:00:00 UTC")
    same("timestamp to number", run("timestamp", "2026-12-26 10:30:05"), "1798281005")
    same("hash_file", run("hash-file", str(work / "alpha.txt")), hashlib.sha256((work / "alpha.txt").read_bytes()).hexdigest() + f"  {work}/alpha.txt")
    same("find_files", run("find-files", str(work), "TA"), f"{work}/sub/beta.txt\t22 B\n1 files")
    same("search_text", run("search-text", str(work), "needle"), f"{work}/alpha.txt:1: first needle\n{work}/sub/beta.txt:1: a needle and a needle\n2 matches")
    same("disk_usage", run("disk-usage", str(work)), "      22 B  sub/\n      20 B  alpha.txt\n       7 B  bin.dat\n      49 B  total")
    same("replace preview", run("replace-in-files", str(work), "needle", "pin"), f"{work}/alpha.txt: 1\n{work}/sub/beta.txt: 2\n3 matches would be replaced. Turn on 'Apply changes' to do it.")
    check("preview changes nothing", "needle" in (work / "alpha.txt").read_text())
    same("replace", run("replace-in-files", str(work), "needle", "pin", "yes").splitlines()[-1], "3 matches replaced")
    check("replace wrote", (work / "sub" / "beta.txt").read_text() == "a pin and a pin\n" and (work / "bin.dat").read_bytes() == b"\0needle")
    same("rename preview", run("bulk-rename", str(work), "eta", "ETA"), f"{work}/sub/beta.txt -> bETA.txt\n1 files would be renamed. Turn on 'Apply changes' to do it.")
    run("bulk-rename", str(work), "eta", "ETA", "--apply")
    check("rename wrote", (work / "sub" / "bETA.txt").exists() and not (work / "sub" / "beta.txt").exists())
    check("missing folder", "Error" in run("find-files", str(work / "nope"), code=1))
    same("notes empty", run("note-list"), "No notes yet.")
    same("note_add", run("note-add", "buy milk"), "Saved as note 1.")
    run("note-add", "çay iç")
    same("note_list", run("note-list"), "1\tbuy milk\n2\tçay iç")
    same("note_remove", run("note-remove", "1"), "Removed: buy milk")
    check("note_remove error", "Error" in run("note-remove", "9", code=1))
    check("system_info", "Runtime\t" in run("system-info"))
    check("dns_lookup", "127.0.0.1" in run("dns-lookup", "localhost") or "::1" in run("dns-lookup", "localhost"))

    class Echo(http.server.BaseHTTPRequestHandler):
        def do_POST(self) -> None:
            body = self.rfile.read(int(self.headers.get("Content-Length", 0)))
            self.send_response(201, "Created")
            self.send_header("X-Got", self.headers.get("X-Test", ""))
            self.end_headers()
            self.wfile.write(self.command.encode() + b":" + body)

        do_GET = do_PUT = do_POST

        def log_message(self, *a) -> None:
            pass

    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Echo)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    port = srv.server_address[1]
    scan = run("port-scan", "127.0.0.1", f"{port},1-3")
    same("port_scan", scan, f"{port}\topen\n1 of 4 ports open on 127.0.0.1 (127.0.0.1)")
    out = run("http-request", "POST", f"http://127.0.0.1:{port}/x", "X-Test: hello", '{"a":1}')
    check("http_request", out.startswith("HTTP 201") and "hello" in out and out.endswith('\n\nPOST:{"a":1}'), out)
    out = run("http-request", "GET", f"http://127.0.0.1:{port}/x")
    check("http_request get", out.endswith("GET:"), out)
    srv.shutdown()


# ---- web ----------------------------------------------------------------------------------------------
class Client:
    def __init__(self, port: int) -> None:
        self.port, self.cookie = port, ""

    def __call__(self, method: str, path: str, body=None, kind: str = "application/json", host: str | None = None):
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=20)
        headers = {"Content-Type": kind} | ({"Cookie": self.cookie} if self.cookie else {}) | ({"Host": host} if host else {})
        c.request(method, path, body if isinstance(body, (bytes, type(None))) else json.dumps(body).encode(), headers)
        r = c.getresponse()
        data = r.read()
        if (sc := r.getheader("Set-Cookie")):
            self.cookie = sc.split(";")[0]
        c.close()
        try:
            data = json.loads(data)
        except ValueError:
            pass
        return r.status, data, r


def free_port() -> int:
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def start(app: Path, data: Path, extra: dict | None = None):
    port = free_port()
    env = {**os.environ, "APP_PORT": str(port), "APP_DATA_DIR": str(data), "APP_OPEN_WINDOW": "false"} | (extra or {})
    p = subprocess.Popen(["./run.sh"], cwd=app, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, start_new_session=True)
    for _ in range(1200):
        if p.poll() is not None:
            return None, port, p.stdout.read()
        try:
            socket.create_connection(("127.0.0.1", port), 0.2).close()
            return p, port, ""
        except OSError:
            time.sleep(0.1)
    return None, port, "did not start in time"


def stop(p) -> None:
    try:
        os.killpg(p.pid, 15)
        p.wait(5)
    except (ProcessLookupError, subprocess.TimeoutExpired):
        try:
            os.killpg(p.pid, 9)
        except ProcessLookupError:
            pass


def test_web(lang: str, base: Path, db: str, extra: dict | None = None) -> None:
    app, data = base / f"web-{db}", base / f"data-{db}"
    generate(app, "0", f"lang={lang}", f"db={db}", "features=all", "abilities=all", "cfg=" + {"file": "yaml", "sqlite": "ini"}.get(db, "toml"))
    p, port, log = start(app, data, extra)
    check(f"{db}: starts", p is not None, log)
    if not p:
        return
    try:
        anon, admin, user, other = Client(port), Client(port), Client(port), Client(port)
        s, d, r = anon("GET", "/api/health")
        check("health", s == 200 and d.get("ok") is True and d.get("version") == "1.0.0", f"{s} {d}")
        s, d, r = anon("GET", "/")
        check("home page", s == 200 and b"<h1>" in d and r.getheader("Content-Type", "").startswith("text/html") and "default-src" in (r.getheader("Content-Security-Policy") or ""), f"{s} {r.getheaders()}")
        s, d, r = anon("GET", "/about")
        check("clean URL", s == 200 and b"People first" in d, str(s))
        s, d, r = anon("GET", "/css/style.css")
        check("css", s == 200 and "text/css" in r.getheader("Content-Type", ""), f"{s} {r.getheader('Content-Type')}")
        s, d, r = anon("HEAD", "/js/app.js")
        check("head", s == 200 and not d and "javascript" in r.getheader("Content-Type", ""), f"{s} {d!r} {r.getheader('Content-Type')}")
        s, d, r = anon("GET", "/nope")
        check("404 page", s == 404 and b"does not exist" in d, str(s))
        for path in ("/../config.yaml", "/%2e%2e/config.yaml", "/..%2fconfig.ini", "/%2e%2e/config.ini", "/img/../../config.toml", "/../data/secret.key", "/config.yaml"):
            s, d, r = anon("GET", path)
            check(f"no traversal {path}", s in (400, 403, 404) and b"127.0.0.1" not in (d if isinstance(d, bytes) else b""), f"{s} {d!r:.80}")
        s, d, r = anon("GET", "/api/me")
        check("anonymous", s == 200 and d == {"user": None}, f"{s} {d}")
        check("form posts refused", anon("POST", "/api/signup", b"name=x", "application/x-www-form-urlencoded")[0] == 415)
        check("bad JSON", anon("POST", "/api/signup", b"{nope")[0] == 400)
        check("short password", anon("POST", "/api/signup", {"name": "A", "email": "a@b.c", "password": "short"})[0] == 400)
        s, d, r = admin("POST", "/api/signup", {"name": "Yönetici", "email": "Admin@Example.com", "password": "correct horse"})
        check("first account is admin", s == 200 and d["user"]["role"] == "admin" and d["user"]["name"] == "Yönetici" and "password" not in str(d), f"{s} {d}")
        check("cookie flags", "HttpOnly" in (r.getheader("Set-Cookie") or "") and "SameSite=Lax" in (r.getheader("Set-Cookie") or ""), str(r.getheader("Set-Cookie")))
        check("session", admin("GET", "/api/me")[1]["user"]["email"] == "admin@example.com")
        check("duplicate email", anon("POST", "/api/signup", {"name": "B", "email": "admin@example.com", "password": "12345678"})[0] == 409)
        check("wrong password", anon("POST", "/api/login", {"email": "admin@example.com", "password": "wrong"})[0] == 401)
        check("unknown user", anon("POST", "/api/login", {"email": "x@example.com", "password": "wrong"})[0] == 401)
        s, d, r = user("POST", "/api/signup", {"name": "Ayşe", "email": "user@example.com", "password": "12345678"})
        check("second account is a user", s == 200 and d["user"]["role"] == "user", f"{s} {d}")
        other("POST", "/api/signup", {"name": "Can", "email": "other@example.com", "password": "12345678"})
        forged = Client(port)
        forged.cookie = admin.cookie[:-4] + ("0000" if admin.cookie[-4:] != "0000" else "1111")
        check("forged cookie", forged("GET", "/api/me")[1] == {"user": None})
        forged.cookie = "sid=garbage"
        check("garbage cookie", forged("GET", "/api/me")[1] == {"user": None})
        # posts and comments
        nasty = "It's \"quoted\"; DROP TABLE posts; -- <script>alert(1)</script> \\ 100% çğşıöü 🚀\nline two"
        check("anonymous cannot post", anon("POST", "/api/c/posts", {"title": "x", "body": "y"})[0] == 401)
        check("user cannot post", user("POST", "/api/c/posts", {"title": "x", "body": "y"})[0] == 403)
        s, post, r = admin("POST", "/api/c/posts", {"title": "Hello World", "summary": "sum", "body": nasty, "role": "ignored"})
        check("admin posts", s == 201 and post["body"] == nasty and post["author"] == "Yönetici" and "role" not in post and len(post["id"]) >= 16, f"{s} {post}")
        check("required field", admin("POST", "/api/c/posts", {"title": "  "})[0] == 400)
        s, d, r = anon("GET", "/api/c/posts")
        check("public list", s == 200 and d["total"] == 1 and d["items"][0]["body"] == nasty and d["page"] == 1 and d["size"] == 20, f"{s} {d}")
        s, d, r = anon("GET", "/api/c/posts?q=WORLD")
        check("search hit", d["total"] == 1, str(d))
        check("search miss", anon("GET", "/api/c/posts?q=zzz%25")[1]["total"] == 0)
        check("comment needs login", anon("POST", "/api/c/comments", {"body": "hi", "parent_id": post["id"]})[0] == 401)
        s, com, r = user("POST", "/api/c/comments", {"body": "Güzel yazı", "parent_id": post["id"]})
        check("comment", s == 201 and com["parent_id"] == post["id"] and com["author"] == "Ayşe", f"{s} {com}")
        check("comment on nothing", user("POST", "/api/c/comments", {"body": "x", "parent_id": "nope"})[0] == 404)
        check("comments of post", anon("GET", f"/api/c/comments?parent={post['id']}")[1]["total"] == 1)
        check("stranger cannot edit", other("PUT", f"/api/c/comments/{com['id']}", {"body": "hacked"})[0] == 403)
        s, d, r = user("PUT", f"/api/c/comments/{com['id']}", {"body": "Düzeltildi", "user_id": "x", "id": "y"})
        check("author edits", s == 200 and d["body"] == "Düzeltildi" and d["id"] == com["id"] and d["user_id"] == com["user_id"], f"{s} {d}")
        check("edit stored", anon("GET", f"/api/c/comments/{com['id']}")[1]["body"] == "Düzeltildi")
        # private records
        s, t, r = user("POST", "/api/c/tickets", {"subject": "Help", "details": "private", "urgent": True})
        check("ticket", s == 201 and t["urgent"] is True, f"{s} {t}")
        check("owner sees ticket", user("GET", "/api/c/tickets")[1]["total"] == 1)
        check("others do not", other("GET", "/api/c/tickets")[1]["total"] == 0 and other("GET", f"/api/c/tickets/{t['id']}")[0] == 404)
        check("anonymous neither", anon("GET", "/api/c/tickets")[0] == 401)
        check("admin sees it", admin("GET", f"/api/c/tickets/{t['id']}")[1].get("details") == "private")
        check("answer needs access", other("POST", "/api/c/answers", {"body": "x", "parent_id": t["id"]})[0] == 404)
        check("admin answers", admin("POST", "/api/c/answers", {"body": "done", "parent_id": t["id"]})[0] == 201)
        check("owner reads answer", user("GET", f"/api/c/answers?parent={t['id']}")[1]["total"] == 1)
        check("others cannot list answers", other("GET", f"/api/c/answers?parent={t['id']}")[0] == 404 and other("GET", "/api/c/answers")[0] == 400)
        # forms, numbers, paging
        check("contact form", anon("POST", "/api/c/messages", {"name": "N", "email": "n@x.y", "message": "m"})[0] == 201)
        check("bad email", anon("POST", "/api/c/messages", {"name": "N", "email": "nope", "message": "m"})[0] == 400)
        check("messages are private", anon("GET", "/api/c/messages")[0] == 401 and user("GET", "/api/c/messages")[0] == 403 and admin("GET", "/api/c/messages")[1]["total"] == 1)
        s, d, r = admin("POST", "/api/c/products", {"name": "Lamp", "price": 12.5})
        check("number", s == 201 and d["price"] == 12.5 and d["description"] == "", f"{s} {d}")
        check("number text", admin("POST", "/api/c/products", {"name": "Lamp", "price": "abc"})[0] == 400)
        check("empty number", admin("POST", "/api/c/products", {"name": "Free", "price": None})[1].get("price", 1) is None)
        for i in range(5):
            admin("POST", "/api/c/products", {"name": f"Item {i}", "price": i})
        s, d, r = anon("GET", "/api/c/products?size=3&page=3")
        check("paging", d["total"] == 7 and len(d["items"]) == 1 and d["page"] == 3, str(d)[:300])
        check("unknown collection", anon("GET", "/api/c/users")[0] == 404 and anon("GET", "/api/c/nope")[0] == 404)
        # delete with children
        check("user cannot delete post", user("DELETE", f"/api/c/posts/{post['id']}", {})[0] == 403)
        check("delete", admin("DELETE", f"/api/c/posts/{post['id']}", {})[1] == {"ok": True})
        check("children gone", anon("GET", f"/api/c/comments/{com['id']}")[0] == 404 and anon("GET", f"/api/c/posts/{post['id']}")[0] == 404)
        # tools
        s, d, r = anon("POST", "/api/tools/hash_text", {"text": "abc"})
        check("tool", s == 200 and d["output"] == hashlib.sha256(b"abc").hexdigest(), f"{s} {d}")
        check("tool error", anon("POST", "/api/tools/json_format", {"text": "{"})[0] == 400)
        check("local tools are not exposed", anon("POST", "/api/tools/find_files", {"dir": "/"})[0] in (400, 404))
        check("unknown api", anon("GET", "/api/nope")[0] == 404)
        # sessions end, restarts keep data
        old = user.cookie
        user("POST", "/api/logout", {})
        check("logout", user("GET", "/api/me")[1] == {"user": None})
        for _ in range(12):
            s = anon("POST", "/api/login", {"email": "user@example.com", "password": "wrong"})[0]
        check("login throttling", s == 429, str(s))
        stop(p)
        p, port, log = start(app, data, extra)
        check("restarts", p is not None, log)
        if p:
            again = Client(port)
            again.cookie = old
            check("data survives a restart", again("GET", "/api/c/products")[1]["total"] == 7 and again("GET", "/api/me")[1]["user"]["name"] == "Ayşe")
    finally:
        if p:
            stop(p)


def test_local(lang: str, base: Path) -> None:
    """Multi-platform apps: no login, only reachable from this computer."""
    app, data = base / "multi", base / "data-multi"
    generate(app, "10", f"lang={lang}", "db=file", "abilities=all", "cfg=env")
    p, port, log = start(app, data)
    check("multi: starts", p is not None, log)
    if not p:
        return
    try:
        c = Client(port)
        s, d, r = c("POST", "/api/c/contacts", {"name": "Ada", "email": "ada@x.y"})
        check("multi: create without login", s == 201, f"{s} {d}")
        check("multi: edit and delete", c("PUT", f"/api/c/contacts/{d['id']}", {"name": "Ada L."})[1].get("name") == "Ada L." and c("DELETE", f"/api/c/contacts/{d['id']}", {})[0] == 200)
        check("multi: local ability", "files" in str(c("POST", "/api/tools/find_files", {"dir": str(app), "pattern": "README"})[1]))
        check("multi: other host names refused", c("GET", "/", host="evil.example:80")[0] == 403)
        check("multi: manifest", c("GET", "/manifest.webmanifest")[0] == 200)
    finally:
        stop(p)


def test_tui(lang: str, base: Path) -> None:
    """Drives the full-screen interface through a real pseudo-terminal."""
    app = base / "tui"
    generate(app, "17", f"lang={lang}", "kind=tui", "cfg=toml")
    pid, fd = pty.fork()
    if pid == 0:
        os.chdir(app)
        os.environ["TERM"] = "xterm-256color"
        os.execv("/bin/sh", ["sh", "./run.sh"])
    fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", 30, 100, 0, 0))
    seen = b""

    def wait(text: str, seconds: float = 20) -> bool:
        nonlocal seen
        until = time.time() + seconds
        while text.encode() not in seen and time.time() < until:
            if select.select([fd], [], [], 0.1)[0]:
                try:
                    seen += os.read(fd, 65536)
                except OSError:
                    break
        return text.encode() in seen

    def send(keys: bytes) -> None:
        nonlocal seen
        seen = b""
        os.write(fd, keys)

    check("tui: opens", wait("Press Enter to start", 240), seen.decode(errors="replace")[-500:])
    for _ in range(4):
        send(b"\x1b[B")
        wait("\x1b[K", 5)
        time.sleep(0.15)
    check("tui: moves", wait("> SHA-256 of text", 5), seen.decode(errors="replace")[-900:])
    send(b"\r")
    check("tui: asks", wait("Text (or @file):", 5), seen.decode(errors="replace")[-300:])
    send(b"abd")
    time.sleep(0.3)
    send(b"\x7f")
    time.sleep(0.2)
    send(b"c\r")
    check("tui: result", wait("ba7816bf8f01cfea", 10), seen.decode(errors="replace")[-900:])
    send(b"\x1b")
    time.sleep(0.4)
    send(b"q")
    check("tui: restores the terminal", wait("\x1b[?1049l", 5), seen.decode(errors="replace")[-200:])
    code = -1
    for _ in range(50):
        done, status = os.waitpid(pid, os.WNOHANG)
        if done:
            code = os.waitstatus_to_exitcode(status)
            break
        time.sleep(0.1)
    else:
        os.kill(pid, 9)
        os.waitpid(pid, 0)
    check("tui: exit code", code == 0, str(code))
    os.close(fd)


def main() -> int:
    args = sys.argv[1:]
    langs = [a for a in args if not a.startswith("--")] or list(TOOLS)
    kinds = {a[2:] for a in args if a.startswith("--")} or {"cli", "tui", "web", "multi"}
    for lang in langs:
        if not shutil.which(TOOLS[lang]):
            print(f"{lang:8} skipped, {TOOLS[lang]} is not installed")
            continue
        before, t = (ok, bad), time.time()
        base = Path(tempfile.mkdtemp(prefix=f"ctapj-{lang}-"))
        try:
            if "cli" in kinds:
                test_cli(lang, base)
            if "tui" in kinds:
                test_tui(lang, base)
            if "web" in kinds:
                test_web(lang, base, "file")
                if lang in SQLITE:
                    test_web(lang, base, "sqlite")
            if "multi" in kinds:
                test_local(lang, base)
        except Exception as err:
            check("no crash in the test", False, repr(err))
        shutil.rmtree(base, ignore_errors=True)
        print(f"{lang:8} {ok - before[0]} passed, {bad - before[1]} failed  ({time.time() - t:.0f} s)")
    print(f"total    {ok} passed, {bad} failed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
