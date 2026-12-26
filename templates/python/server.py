"""HTTP server: static files from public/ and a JSON API under /api/.

GET    /api/health                      is the server up?
@@if auth
GET    /api/me                          the signed-in user
POST   /api/signup, /api/login, /api/logout
@@end
@@if data
GET    /api/c/<collection>              list: ?q= &page= &size= &parent=
POST   /api/c/<collection>              create
GET    /api/c/<collection>/<id>         read
PUT    /api/c/<collection>/<id>         change
DELETE /api/c/<collection>/<id>         delete
@@end
@@if tools
POST   /api/tools/<ability>             run a function from core.py
@@end
"""
@@if auth
import hashlib
import hmac
@@end
import json
import mimetypes
@@if auth || data
import secrets
import time
@@end
import sys
@@if local
import threading
import webbrowser
@@end
@@if auth
from http.cookies import SimpleCookie
@@end
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, unquote, urlsplit

from . import NAME, VERSION, config
@@if tools
from .core import run
@@end
@@if data
from .store import SCHEMA, Store
@@end

PUBLIC = config.ROOT / "public"
MAX_BODY = 2_000_000
@@if data
store = Store()
@@end


class Problem(Exception):
    """An error the visitor should see, with its HTTP status."""

    def __init__(self, status: int, message: str) -> None:
        super().__init__(message)
        self.status = status
@@if auth


# ---- accounts --------------------------------------------------------------------------------
WEEK = 7 * 24 * 3600
_attempts: dict[str, list[float]] = {}


def _secret() -> bytes:
    """Signs session cookies. Created on first start and kept in data/secret.key."""
    path = config.DATA / "secret.key"
    if not path.exists():
        config.DATA.mkdir(parents=True, exist_ok=True)
        path.write_text(secrets.token_hex(32))
        path.chmod(0o600)
    return path.read_text().strip().encode()


SECRET = _secret()


def hash_password(password: str, salt: bytes | None = None) -> str:
    salt = salt or secrets.token_bytes(16)
    key = hashlib.pbkdf2_hmac("sha256", password.encode(), salt, 600_000)
    return f"{salt.hex()}${key.hex()}"


def check_password(password: str, stored: str) -> bool:
    return hmac.compare_digest(hash_password(password, bytes.fromhex(stored.split("$")[0])), stored)


def make_token(user_id: str) -> str:
    body = f"{user_id}.{int(time.time()) + WEEK}"
    return body + "." + hmac.new(SECRET, body.encode(), "sha256").hexdigest()


def read_token(token: str) -> dict | None:
    body, _, mark = token.rpartition(".")
    if not body or not hmac.compare_digest(hmac.new(SECRET, body.encode(), "sha256").hexdigest(), mark):
        return None
    user_id, _, until = body.partition(".")
    if int(until) < time.time():
        return None
    return next(iter(store.find("users", {"id": user_id})[0]), None)


def throttle(address: str) -> None:
    """At most ten failed logins per address in fifteen minutes."""
    recent = [t for t in _attempts.get(address, []) if t > time.time() - 900]
    _attempts[address] = recent
    if len(recent) >= 10:
        raise Problem(429, "Too many attempts. Try again in a few minutes.")


def signup(v: dict) -> dict:
    name, email, password = str(v.get("name", "")).strip()[:80], str(v.get("email", "")).strip().lower()[:200], str(v.get("password", ""))
    if not name or "@" not in email:
        raise Problem(400, "Enter your name and a valid email address.")
    if len(password) < 8:
        raise Problem(400, "Use a password with at least 8 characters.")
    if store.find("users", {"email": email})[1]:
        raise Problem(409, "This email address is already registered.")
    role = "user" if store.find("users", {})[1] else "admin"  # the first account runs the site
    user = {"id": secrets.token_hex(12), "name": name, "email": email, "password": hash_password(password), "role": role, "created_at": int(time.time())}
    store.insert("users", user)
    return user


def login(v: dict, address: str) -> dict:
    throttle(address)
    user = next(iter(store.find("users", {"email": str(v.get("email", "")).strip().lower()})[0]), None)
    if not check_password(str(v.get("password", "")), user["password"] if user else hash_password("x")) or not user:
        _attempts.setdefault(address, []).append(time.time())
        raise Problem(401, "Email or password is not correct.")
    return user


def public_user(user: dict | None) -> dict | None:
    return user and {k: user[k] for k in ("id", "name", "email", "role")}
@@end
@@if data


# ---- records ------------------------------------------------------------------------------------
def allowed(rule: str, user: dict | None, record: dict | None = None) -> bool:
    if rule == "public" or (user and user["role"] == "admin"):
        return True
    if rule == "owner":
        return bool(user) and (record is None or record["user_id"] == user["id"])
    return rule == "user" and bool(user)


def fetch(name: str, id: str, user: dict | None) -> dict:
    """Returns a record the user may read; a child is only as visible as its parent."""
    record = next(iter(store.find(name, {"id": id})[0]), None)
    if not record or not allowed(SCHEMA[name]["read"], user, record):
        raise Problem(404, "This record does not exist or is private.")
    if SCHEMA[name]["parent"] and record["parent_id"]:
        fetch(SCHEMA[name]["parent"], record["parent_id"], user)
    return record


def clean(name: str, v: dict) -> dict:
    """Keeps known fields only, checks required ones and converts types."""
    out = {}
    for field, kind, required in SCHEMA[name]["fields"]:
        value, label = v.get(field), field.replace("_", " ")
        if kind == "bool":
            out[field] = value in (True, 1, "true", "yes", "1")
            continue
        if value is None or str(value).strip() == "":
            if required:
                raise Problem(400, f"Fill in: {label}.")
            out[field] = None if kind == "number" else ""
            continue
        if kind == "number":
            try:
                out[field] = float(value)
            except (TypeError, ValueError):
                raise Problem(400, f"This must be a number: {label}.") from None
            continue
        out[field] = str(value)[:100_000 if kind == "long" else 500]
        if kind == "email" and "@" not in out[field]:
            raise Problem(400, "Enter a valid email address.")
    return out


def records(method: str, name: str, id: str, query: dict, v: dict, user: dict | None) -> dict:
    spec = SCHEMA.get(name)
    if not spec:
        raise Problem(404, "Unknown collection.")
    if not id and method == "GET":
        where, parent = {}, query.get("parent", "")
        if not allowed(spec["read"], user):
            raise Problem(403 if user else 401, "Log in with an account that may see this.")
        if spec["read"] == "owner" and user["role"] != "admin":
            where["user_id"] = user["id"]
        if parent:
            where["parent_id"] = parent
            if spec["parent"]:
                fetch(spec["parent"], parent, user)
        elif spec["parent"] and SCHEMA[spec["parent"]]["read"] != "public" and not (user and user["role"] == "admin"):
            raise Problem(400, "Name the parent record.")
        size = min(100, max(1, int(query.get("size", 20))))
        page = max(1, int(query.get("page", 1)))
        items, total = store.find(name, where, query.get("q", ""), size, (page - 1) * size)
        return {"items": items, "total": total, "page": page, "size": size}
    if not id and method == "POST":
        if not allowed(spec["create"], user):
            raise Problem(403 if user else 401, "Log in with an account that may add this.")
        parent = str(v.get("parent_id") or "")
        if spec["parent"]:
            fetch(spec["parent"], parent, user)
        record = {"id": secrets.token_hex(12), "parent_id": parent if spec["parent"] else "", "user_id": user["id"] if user else "", "author": user["name"] if user else "", "created_at": int(time.time())} | clean(name, v)
        store.insert(name, record)
        return record
    record = fetch(name, id, user)
    if method == "GET":
        return record
@@if auth
    if not (user and (user["role"] == "admin" or (record["user_id"] and record["user_id"] == user["id"]))):
        raise Problem(403 if user else 401, "Only the author or an administrator can change this.")
@@elif !local
    raise Problem(403, "Records cannot be changed here: this site has no accounts.")
@@end
    if method == "PUT":
        values = clean(name, record | v)
        store.update(name, id, values)
        return record | values
    if method == "DELETE":
        store.delete(name, id)
        return {"ok": True}
    raise Problem(405, "Method not allowed.")
@@end


# ---- HTTP -------------------------------------------------------------------------------------------
class Handler(BaseHTTPRequestHandler):
    server_version, sys_version, protocol_version = "@@{app.slug}", "", "HTTP/1.1"

    def reply(self, status: int, body: bytes, kind: str, extra: dict | None = None) -> None:
        self.send_response(status)
        headers = {
            "Content-Type": kind, "Content-Length": str(len(body)), "X-Content-Type-Options": "nosniff", "Referrer-Policy": "same-origin", "X-Frame-Options": "SAMEORIGIN",
            "Content-Security-Policy": "default-src 'self'; img-src 'self' data: https:; style-src 'self' 'unsafe-inline' https://fonts.googleapis.com; font-src 'self' https://fonts.gstatic.com",
        }
        for k, value in (headers | (extra or {})).items():
            self.send_header(k, value)
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)

    def json(self, status: int, data: dict, extra: dict | None = None) -> None:
        self.reply(status, json.dumps(data, ensure_ascii=False).encode(), "application/json; charset=utf-8", {"Cache-Control": "no-store"} | (extra or {}))

    def static(self, path: str) -> None:
        file = (PUBLIC / path.lstrip("/")).resolve()
        if file.is_dir():
            file = file / "index.html"
        elif not file.suffix:
            file = file.with_suffix(".html")
        status = 200
        if not file.is_relative_to(PUBLIC) or not file.is_file():
            status, file = 404, PUBLIC / "404.html"
        kind = "application/manifest+json" if file.suffix == ".webmanifest" else mimetypes.guess_type(file.name)[0] or "application/octet-stream"
        self.reply(status, file.read_bytes(), kind + ("; charset=utf-8" if kind.startswith("text/") else ""), {"Cache-Control": "no-cache"})

    def handle_api(self, path: str, query: dict) -> None:
        parts = [unquote(p) for p in path.split("/")[2:]] + ["", "", ""]
        body: dict = {}
        if self.command not in ("GET", "HEAD"):
            size = int(self.headers.get("Content-Length") or 0)
            if size > MAX_BODY:
                self.close_connection = True
                raise Problem(413, "This is too large.")
            raw = self.rfile.read(size)
            # Browsers cannot send this type across sites without asking first: it stops CSRF.
            if not self.headers.get("Content-Type", "").startswith("application/json"):
                raise Problem(415, "Send JSON.")
            try:
                body = json.loads(raw or b"{}")
            except ValueError:
                raise Problem(400, "The JSON is not valid.") from None
            if not isinstance(body, dict):
                raise Problem(400, "Expected a JSON object.")
@@if auth
        cookie = SimpleCookie(self.headers.get("Cookie", "")).get("sid")
        user = read_token(cookie.value) if cookie else None
        flags = "; Path=/; HttpOnly; SameSite=Lax" + ("; Secure" if config.get("cookie_secure") == "true" else "")
@@elif data
        user = None
@@end
        if parts[0] == "health":
            self.json(200, {"ok": True, "name": NAME, "version": VERSION})
@@if auth
        elif parts[0] == "me":
            self.json(200, {"user": public_user(user)})
        elif parts[0] in ("signup", "login") and self.command == "POST":
            user = signup(body) if parts[0] == "signup" else login(body, self.client_address[0])
            self.json(200, {"user": public_user(user)}, {"Set-Cookie": f"sid={make_token(user['id'])}; Max-Age={WEEK}{flags}"})
        elif parts[0] == "logout" and self.command == "POST":
            self.json(200, {"ok": True}, {"Set-Cookie": f"sid=; Max-Age=0{flags}"})
@@end
@@if data
        elif parts[0] == "c":
            self.json(201 if self.command == "POST" else 200, records("GET" if self.command == "HEAD" else self.command, parts[1], parts[2], query, body, user))
@@end
@@if tools
        elif parts[0] == "tools" and self.command == "POST":
            try:
                self.json(200, {"output": run(parts[1], {k: str(v) for k, v in body.items()})})
            except (ValueError, OSError) as err:
                raise Problem(400, str(err)) from err
@@end
        else:
            raise Problem(404, "Not found.")

    def handle_all(self) -> None:
        url = urlsplit(self.path)
        try:
@@if local
            # Only this computer may talk to the app, whatever name it was reached by.
            if self.headers.get("Host", "").rsplit(":", 1)[0] not in ("127.0.0.1", "localhost"):
                raise Problem(403, "This app only answers on this computer.")
@@end
            if url.path.startswith("/api/"):
                self.handle_api(url.path, {k: v[-1] for k, v in parse_qs(url.query).items()})
            elif self.command in ("GET", "HEAD"):
                self.static(unquote(url.path))
            else:
                raise Problem(405, "Method not allowed.")
        except Problem as err:
            self.json(err.status, {"error": str(err)})
        except (BrokenPipeError, ConnectionResetError):
            pass
        except Exception as err:
            print(f"error: {self.command} {self.path}: {err!r}", file=sys.stderr)
            self.json(500, {"error": "Something went wrong on the server."})

    do_GET = do_HEAD = do_POST = do_PUT = do_DELETE = handle_all

    def log_message(self, format: str, *args) -> None:
        if config.get("log") == "true":
            super().log_message(format, *args)


def main() -> int:
    host, port = config.get("host", "127.0.0.1"), int(config.get("port", "@@{port}"))
    try:
        server = ThreadingHTTPServer((host, port), Handler)
    except OSError as err:
        print(f"Cannot use port {port}: {err.strerror}. Change it in @@{cfg.file}.", file=sys.stderr)
        return 1
    url = f"http://{'127.0.0.1' if host == '0.0.0.0' else host}:{port}"
    print(f"{NAME} is running at {url}  (stop with Ctrl+C)", flush=True)
@@if local
    if config.get("open_window", "true") == "true":
        threading.Timer(0.3, webbrowser.open, [url]).start()
@@end
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print()
    return 0
