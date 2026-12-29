"""What @@{app.name|comment} can do.

Every ability is a plain function that takes text and returns text. COMMANDS describes
them, so the interface can list, document and call them. To add your own: write a
function, then add an entry to COMMANDS.
"""
@@if need.b64
import base64
@@end
@@if need.csv
import csv
import io
@@end
@@if need.sha
import hashlib
@@end
@@if use.markdown_to_html
import html
@@end
@@if need.json
import json
@@end
@@if need.walk || use.system_info
import os
@@end
@@if use.system_info
import platform
@@end
@@if use.markdown_to_html || use.json_to_yaml || use.timestamp
import re
@@end
@@if use.port_scan || use.dns_lookup
import socket
@@end
@@if use.http_request
import urllib.error
import urllib.request
@@end
@@if use.port_scan
from concurrent.futures import ThreadPoolExecutor
@@end
@@if use.timestamp
from datetime import datetime, timezone
@@end
@@if need.walk || need.notes || use.hash_file
from pathlib import Path
@@end
@@if use.url_encode
from urllib.parse import quote
@@end

LIMIT = 2000  # most lines any search returns
@@if need.walk


def _files(folder: str):
    """Yields every regular file below folder, skipping hidden folders and links."""
    root = Path(folder or ".").expanduser()
    if not root.is_dir():
        raise ValueError(f"Folder not found: {root}")
    for base, dirs, names in os.walk(root):
        dirs[:] = sorted(d for d in dirs if not d.startswith("."))
        for name in sorted(names):
            path = Path(base, name)
            if path.is_file() and not path.is_symlink():
                yield path


def _size(n: float) -> str:
    for unit in ("B", "KB", "MB", "GB"):
        if n < 1024:
            return f"{n:.0f} {unit}" if unit == "B" else f"{n:.1f} {unit}"
        n /= 1024
    return f"{n:.1f} TB"
@@end
@@if use.search_text || use.replace_in_files


def _read_text(path: Path) -> str | None:
    """File content, or None for binary files and anything unreadable."""
    try:
        data = path.read_bytes()
    except OSError:
        return None
    return None if b"\0" in data[:4096] else data.decode("utf-8", "surrogateescape")
@@end
@@if need.csv


def _table(text: str) -> tuple[list[str], list[list[str]]]:
    """Header and rows. The separator (comma, semicolon or tab) is detected."""
    first = text.split("\n", 1)[0]
    rows = [r for r in csv.reader(io.StringIO(text), delimiter=max(",;\t", key=first.count)) if r]
    if not rows:
        raise ValueError("Paste a table with a header row first.")
    head = rows[0]
    return head, [r + [""] * (len(head) - len(r)) for r in rows[1:]]


def _write_csv(head: list[str], rows: list[list[str]]) -> str:
    out = io.StringIO()
    csv.writer(out, lineterminator="\n").writerows([head, *rows])
    return out.getvalue()


def _number(text: str) -> float | None:
    try:
        return float(text)
    except ValueError:
        return None
@@end
@@if use.csv_filter || use.csv_sort


def _column(head: list[str], name: str) -> int:
    for i, h in enumerate(head):
        if h.strip().lower() == name.strip().lower():
            return i
    raise ValueError(f"No column named '{name}'. Columns: {', '.join(head)}")
@@end
@@if use.http_request


def http_request(method: str, url: str, headers: str, body: str) -> str:
    if "://" not in url:
        url = "https://" + url
    if not url.lower().startswith(("http://", "https://")):
        raise ValueError("Only http and https addresses are supported.")
    req = urllib.request.Request(url, method=method.upper() or "GET", data=body.encode() if body else None)
    req.add_header("User-Agent", "@@{app.slug}/@@{app.version|json}")
    for line in headers.splitlines():
        name, sep, value = line.partition(":")
        if sep:
            req.add_header(name.strip(), value.strip())
    if body and not req.has_header("Content-type"):
        req.add_header("Content-Type", "application/json" if body[0] in "{[" else "text/plain")
    try:
        res = urllib.request.urlopen(req, timeout=30)
    except urllib.error.HTTPError as err:
        res = err  # 4xx and 5xx replies are still replies
    except urllib.error.URLError as err:
        raise ValueError(f"Request failed: {err.reason}") from err
    with res:
        text = res.read(5_000_000).decode("utf-8", "replace")
        head = "\n".join(f"{k}: {v}" for k, v in res.headers.items())
        return f"HTTP {res.status} {res.reason}\n{head}\n\n{text}"
@@end
@@if use.port_scan


def port_scan(host: str, ports: str) -> str:
    wanted: list[int] = []
    for part in ports.replace(" ", "").split(","):
        if part:
            low, _, high = part.partition("-")
            wanted += range(int(low), int(high or low) + 1)
    wanted = [p for p in wanted if 0 < p < 65536][:LIMIT]
    address = socket.gethostbyname(host)

    def answers(port: int) -> bool:
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
            s.settimeout(0.6)
            return s.connect_ex((address, port)) == 0

    with ThreadPoolExecutor(64) as pool:
        open_ports = [p for p, ok in zip(wanted, pool.map(answers, wanted)) if ok]
    lines = [f"{p}\topen" for p in open_ports]
    return "\n".join([*lines, f"{len(open_ports)} of {len(wanted)} ports open on {host} ({address})"])
@@end
@@if use.dns_lookup


def dns_lookup(host: str) -> str:
    try:
        found = {i[4][0] for i in socket.getaddrinfo(host.strip(), None)}
    except OSError as err:
        raise ValueError(f"No address found for {host}") from err
    return "\n".join(sorted(found))
@@end
@@if use.find_files


def find_files(dir: str, pattern: str) -> str:
    hits = []
    for path in _files(dir):
        if pattern.lower() in path.name.lower():
            hits.append(f"{path}\t{_size(path.stat().st_size)}")
            if len(hits) >= LIMIT:
                break
    return "\n".join([*hits, f"{len(hits)} files"])
@@end
@@if use.search_text


def search_text(dir: str, query: str) -> str:
    if not query:
        raise ValueError("Enter the text to search for.")
    hits = []
    for path in _files(dir):
        text = _read_text(path)
        if text is None or query not in text:
            continue
        for number, line in enumerate(text.splitlines(), 1):
            if query in line and len(hits) < LIMIT:
                hits.append(f"{path}:{number}: {line.strip()[:200]}")
    return "\n".join([*hits, f"{len(hits)} matches"]).encode("utf-8", "replace").decode()
@@end
@@if use.bulk_rename


def bulk_rename(dir: str, find: str, replace: str, apply: str) -> str:
    if not find or "/" in replace:
        raise ValueError("Enter the text to find. The new text cannot contain a slash.")
    lines, count = [], 0
    for path in list(_files(dir)):
        if find not in path.name:
            continue
        target = path.with_name(path.name.replace(find, replace))
        if target.exists():
            lines.append(f"skipped, already exists: {target}")
            continue
        lines.append(f"{path} -> {target.name}")
        count += 1
        if apply == "yes":
            path.rename(target)
    return "\n".join([*lines, f"{count} files " + ("renamed" if apply == "yes" else "would be renamed. Turn on 'Apply changes' to do it.")])
@@end
@@if use.replace_in_files


def replace_in_files(dir: str, find: str, replace: str, apply: str) -> str:
    if not find:
        raise ValueError("Enter the text to find.")
    lines, total = [], 0
    for path in _files(dir):
        text = _read_text(path)
        count = text.count(find) if text else 0
        if not count:
            continue
        lines.append(f"{path}: {count}")
        total += count
        if apply == "yes":
            path.write_bytes(text.replace(find, replace).encode("utf-8", "surrogateescape"))
    return "\n".join([*lines, f"{total} matches " + ("replaced" if apply == "yes" else "would be replaced. Turn on 'Apply changes' to do it.")])
@@end
@@if use.hash_file


def hash_file(path: str) -> str:
    with open(Path(path).expanduser(), "rb") as f:
        return f"{hashlib.file_digest(f, 'sha256').hexdigest()}  {path}"
@@end
@@if use.disk_usage


def disk_usage(dir: str) -> str:
    root, sizes = Path(dir or ".").expanduser(), {}
    for path in _files(dir):
        top = path.relative_to(root).parts
        name = top[0] + ("/" if len(top) > 1 else "")
        sizes[name] = sizes.get(name, 0) + path.stat().st_size
    lines = [f"{_size(n):>10}  {name}" for name, n in sorted(sizes.items(), key=lambda x: -x[1])]
    return "\n".join([*lines, f"{_size(sum(sizes.values())):>10}  total"])
@@end
@@if use.json_format


def json_format(text: str) -> str:
    try:
        return json.dumps(json.loads(text), indent=2, ensure_ascii=False)
    except json.JSONDecodeError as err:
        raise ValueError(f"Line {err.lineno}, column {err.colno}: {err.msg}") from err
@@end
@@if use.markdown_to_html


def markdown_to_html(text: str) -> str:
    def inline(s: str) -> str:
        s = html.escape(s)
        s = re.sub(r"`([^`]+)`", r"<code>\1</code>", s)
        s = re.sub(r"\*\*([^*]+)\*\*", r"<strong>\1</strong>", s)
        s = re.sub(r"\*([^*]+)\*", r"<em>\1</em>", s)
        return re.sub(r"\[([^\]]+)\]\(((?:https?:|/|#|mailto:)[^)\s]*)\)", r'<a href="\2">\1</a>', s)

    out, para, in_list, in_code = [], [], False, False

    def flush() -> None:
        nonlocal in_list
        if para:
            out.append("<p>" + inline(" ".join(para)) + "</p>")
            para.clear()
        if in_list:
            out.append("</ul>")
            in_list = False

    for line in text.splitlines():
        if line.startswith("```"):
            flush()
            out.append("</code></pre>" if in_code else "<pre><code>")
            in_code = not in_code
        elif in_code:
            out.append(html.escape(line))
        elif m := re.match(r"(#{1,6})\s+(.*)", line):
            flush()
            out.append(f"<h{len(m[1])}>{inline(m[2])}</h{len(m[1])}>")
        elif m := re.match(r"\s*[-*]\s+(.*)", line):
            if not in_list:
                flush()
                out.append("<ul>")
                in_list = True
            out.append(f"<li>{inline(m[1])}</li>")
        elif line.strip():
            para.append(line.strip())
        else:
            flush()
    flush()
    return "\n".join(out)
@@end
@@if use.text_stats


def text_stats(text: str) -> str:
    words = len(text.split())
    return "\n".join([
        f"Lines\t{len(text.splitlines())}", f"Words\t{words}", f"Characters\t{len(text)}",
        f"Bytes\t{len(text.encode())}", f"Reading time\t{max(1, round(words / 220))} min",
    ])
@@end
@@if use.sort_lines


def sort_lines(text: str, unique: str) -> str:
    lines = text.splitlines()
    return "\n".join(sorted(set(lines) if unique == "yes" else lines))
@@end
@@if use.json_to_yaml


def json_to_yaml(text: str) -> str:
    def scalar(v) -> str:
        if isinstance(v, str):
            plain = re.fullmatch(r"[A-Za-z_][A-Za-z0-9_ ./@-]*", v) and v.strip() == v and v.lower() not in ("true", "false", "null", "yes", "no", "on", "off")
            return v if plain else json.dumps(v, ensure_ascii=False)
        return json.dumps(v)

    def write(v, pad: str) -> list[str]:
        items = v.items() if isinstance(v, dict) else ((None, x) for x in v)
        out = []
        for key, x in items:
            lead = "-" if key is None else scalar(key) + ":"
            if isinstance(x, (dict, list)) and x:
                inner = write(x, pad + "  ")
                if key is None:  # put the first member next to the dash
                    out += [pad + "- " + inner[0].lstrip(), *inner[1:]]
                else:
                    out += [pad + lead, *inner]
            else:
                out.append(f"{pad}{lead} {json.dumps(x) if isinstance(x, (dict, list)) else scalar(x)}")
        return out

    data = json.loads(text)
    return "\n".join(write(data, "")) if isinstance(data, (dict, list)) and data else scalar(data) if not isinstance(data, (dict, list)) else json.dumps(data)
@@end
@@if use.csv_to_json


def csv_to_json(text: str) -> str:
    head, rows = _table(text)

    def value(s: str):
        n = _number(s)
        return s if n is None or n != n or n in (float("inf"), float("-inf")) or (len(s) > 1 and s[0] == "0" and s[1] != ".") else int(n) if n == int(n) and "." not in s and "e" not in s.lower() else n

    return json.dumps([{h: value(v) for h, v in zip(head, r)} for r in rows], indent=2, ensure_ascii=False)
@@end
@@if use.json_to_csv


def json_to_csv(text: str) -> str:
    data = json.loads(text)
    if not isinstance(data, list) or not all(isinstance(x, dict) for x in data):
        raise ValueError("Expected an array of objects, like [{\"name\": \"Ada\"}].")
    head = list(dict.fromkeys(k for row in data for k in row))
    cell = lambda v: "" if v is None else v if isinstance(v, str) else json.dumps(v, ensure_ascii=False)
    return _write_csv(head, [[cell(row.get(k)) for k in head] for row in data])
@@end
@@if use.base64_encode


def base64_encode(text: str) -> str:
    return base64.b64encode(text.encode()).decode()
@@end
@@if use.base64_decode


def base64_decode(text: str) -> str:
    try:
        return base64.b64decode("".join(text.split()), validate=True).decode("utf-8", "replace")
    except ValueError as err:
        raise ValueError("This is not valid Base64.") from err
@@end
@@if use.url_encode


def url_encode(text: str) -> str:
    return quote(text, safe="-_.~")
@@end
@@if use.hash_text


def hash_text(text: str) -> str:
    return hashlib.sha256(text.encode()).hexdigest()
@@end
@@if use.timestamp


def timestamp(value: str) -> str:
    value = value.strip()
    if re.fullmatch(r"-?\d+", value):
        return datetime.fromtimestamp(int(value), timezone.utc).strftime("%Y-%m-%d %H:%M:%S UTC")
    try:
        return str(int(datetime.fromisoformat(value.replace(" UTC", "")).replace(tzinfo=timezone.utc).timestamp()))
    except ValueError as err:
        raise ValueError("Use Unix seconds or YYYY-MM-DD HH:MM:SS.") from err
@@end
@@if use.csv_stats


def csv_stats(text: str) -> str:
    head, rows = _table(text)
    out = ["column\tfilled\tempty\tmin\tmax\tmean"]
    for i, name in enumerate(head):
        cells = [r[i] for r in rows if r[i] != ""]
        numbers = [n for n in map(_number, cells) if n is not None]
        if cells and len(numbers) == len(cells):
            low, high, mean = f"{min(numbers):g}", f"{max(numbers):g}", f"{sum(numbers) / len(numbers):.4g}"
        else:
            low, high, mean = min(cells, default=""), max(cells, default=""), "-"
        out.append("\t".join([name, str(len(cells)), str(len(rows) - len(cells)), low, high, mean]))
    return "\n".join([*out, f"{len(rows)} rows"])
@@end
@@if use.csv_filter


def csv_filter(text: str, column: str, contains: str) -> str:
    head, rows = _table(text)
    i = _column(head, column)
    return _write_csv(head, [r for r in rows if contains.lower() in r[i].lower()])
@@end
@@if use.csv_sort


def csv_sort(text: str, column: str, order: str) -> str:
    head, rows = _table(text)
    i = _column(head, column)

    def key(row: list[str]):  # numbers first, in numeric order, then text
        n = _number(row[i])
        return (1, 0.0, row[i].lower()) if n is None else (0, n, "")

    return _write_csv(head, sorted(rows, key=key, reverse=order == "desc"))
@@end
@@if use.system_info


def system_info() -> str:
    return "\n".join([
        f"System\t{platform.system()} {platform.release()}", f"Machine\t{platform.machine()}", f"Processors\t{os.cpu_count()}",
        f"Host\t{platform.node()}", f"Runtime\tPython {platform.python_version()}", f"Folder\t{os.getcwd()}",
    ])
@@end
@@if need.notes


NOTES = Path.home() / ".@@{app.slug}-notes.txt"


def _notes() -> list[str]:
    return NOTES.read_text(encoding="utf-8").splitlines() if NOTES.exists() else []
@@end
@@if use.note_add


def note_add(text: str) -> str:
    if not text.strip():
        raise ValueError("The note is empty.")
    with NOTES.open("a", encoding="utf-8") as f:
        f.write(" ".join(text.split()) + "\n")
    return f"Saved as note {len(_notes())}."
@@end
@@if use.note_list


def note_list() -> str:
    return "\n".join(f"{i}\t{n}" for i, n in enumerate(_notes(), 1)) or "No notes yet."
@@end
@@if use.note_remove


def note_remove(number: str) -> str:
    notes, i = _notes(), int(number or 0)
    if not 0 < i <= len(notes):
        raise ValueError(f"There is no note {number}.")
    gone = notes.pop(i - 1)
    NOTES.write_text("".join(n + "\n" for n in notes), encoding="utf-8")
    return f"Removed: {gone}"
@@end
@@for c in cmds
@@if c.custom


def @@{c.id}(@@{?c.params:**args: str}) -> str:
    """@@{c.help|comment}"""
    # Your code goes here. As a start it fills the text below with the values entered.
    out = "@@{c.template|json}"
@@for p in c.params
    out = out.replace("{@@{p.name}}", args["@@{p.name}"])
@@end
    return out
@@end
@@end


# name, function, title, help and parameters: (name, label, type, default, choices)
COMMANDS = [
@@for c in cmds
    {"id": "@@{c.id}", "name": "@@{c.name}", "run": @@{c.id}, "title": "@@{c.title|json}", "help": "@@{c.help|json}", "params": [
@@for p in c.params
        ("@@{p.name}", "@@{p.label|json}", "@@{p.type}", "@@{p.default|json}", "@@{p.choice_list|json}".split(",")),
@@end
    ]},
@@end
]


def run(command: str, args: dict[str, str]) -> str:
    """Runs a command by id or name. Missing values fall back to their defaults."""
    for c in COMMANDS:
        if command in (c["id"], c["name"]):
            return c["run"](**{p[0]: str(args.get(p[0], p[3])) for p in c["params"]})
    raise ValueError(f"Unknown command: {command}")
