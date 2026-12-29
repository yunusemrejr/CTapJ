#!/usr/bin/env python3
"""Names, versions and texts a user may type, turned into source code of every language.

Two commands with one name, a field called "order", a slogan with */ in it: the generated
app has to build and to behave. Languages without their toolchain are skipped.

    tests/test_names.py              every installed language
    tests/test_names.py python c     only these
    CTAPJ=./build/ctapj              which binary to test (default)
"""
import json
import os
import re
import shutil
import sqlite3
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CTAPJ = os.environ.get("CTAPJ", str(ROOT / "build" / "ctapj"))
LANGS = ["python", "js", "ts", "go", "rust", "java", "php", "c", "cpp"]          # the order of enum Lang
TOOLS = {"python": "python3", "js": "node", "ts": "node", "go": "go", "rust": "cargo", "java": "javac", "php": "php", "c": "cmake", "cpp": "cmake"}
NASTY = 'C:\\users "q" \'s\' */ ?> /* """ #{y} $HOME `b` %s é \\'
FORMAT_JSON = {"type": 24, "name": "json-format", "title": "Format", "bind": "json_format", "items": "text|Text|long|"}
bad = 0


def check(name: str, passed: bool, detail: str = "") -> None:
    global bad
    if not passed:
        bad += 1
        print(f"    FAIL {name}: {detail[-500:]}")


def generate(out: Path, lang: str, **project) -> None:
    data = {"ctapj": 1, "name": "Names", "kind": 4, "lang": LANGS.index(lang), "pages": [{"title": "Home", "slug": "index"}], "assets": []} | project
    data["blocks"] = [{"page": 0, "id": i + 1, **b} for i, b in enumerate(data.get("blocks", []))]
    out.with_suffix(".ctapj").write_text(json.dumps(data))
    subprocess.run([CTAPJ, "--generate", str(out.with_suffix(".ctapj")), str(out)], check=True, stdout=subprocess.DEVNULL, env={**os.environ, "CTAPJ_LINT": "1"})


def own(name: str, output: str, items: str = "", title: str = "T") -> dict:
    return {"type": 24, "name": name, "title": title, "text": title, "bind": "custom", "link": output, "items": items}


def run(app: Path, *args: str) -> str:
    r = subprocess.run(["./run.sh", *args], cwd=app, capture_output=True, text=True, stdin=subprocess.DEVNULL)
    return r.stdout.rstrip("\n") if r.returncode == 0 else f"exit code {r.returncode}: {r.stdout}{r.stderr}"


def test_commands(lang: str, base: Path) -> None:
    app = base / "commands"
    generate(app, lang, name=f"N {NASTY}", tagline=NASTY, about=f"{NASTY}\nline two {NASTY}", author=NASTY, blocks=[
        FORMAT_JSON,
        own("greet", "Hi {name}", "name|Name|text|x"), own("greet", "Again {name}", "name|Name|text|y"),
        own("command-3", "a"), own("command3", "b"),                                       # the same word in camelCase
        own("hint", "Hint: {help}", "help|Help|text|call me"), own("json-format", "mine"), own("help", "helped"),                                 # taken by an ability and by the program
        own("twice", "{word} {word_2}", "word|Word|text|1\nword|Word|text|2"),
        own("type", "{type}{class}", 'type|Type|te"xt|t\nclass|Class|text|c'),
        own("pick", "{c}", 'c|C|choice:a "b",c\'d\\,$x|$x'),
        own("nasty", NASTY, title=NASTY)])
    for args, want in (("greet",), "Hi x"), (("greet-2",), "Again y"), (("greet", "--name", "Z"), "Hi Z"), (("command-3",), "a"), (("command3",), "b"), (("hint",), "Hint: call me"), (("json-format-2",), "mine"), \
            (("json-format", "[1]"), "[\n  1\n]"), (("help-2",), "helped"), (("twice",), "1 2"), (("type",), "tc"), (("pick",), "$x"), (("nasty",), NASTY):
        got = run(app, *args)
        check(f"{lang}: {' '.join(args)}", got == want, f"got {got!r}, wanted {want!r}")


def test_versions(lang: str, base: Path) -> None:
    for version in ("1.0", "v2", "1.2.3-beta.1"):                        # one folder, so compiled languages build only once
        generate(base / "version", lang, version=version, blocks=[FORMAT_JSON])
        got = run(base / "version", "--version")
        check(f"{lang}: version {version}", version in got, got)


def test_tool_words(lang: str, base: Path) -> None:
    for name in {"go": ("Std", "All"), "rust": ("Build", "Deps")}.get(lang, ()):
        generate(base / "word", lang, name=name, blocks=[FORMAT_JSON])
        got = run(base / "word", "json-format", "1")
        check(f"{lang}: an app called {name}", got == "1", got)


def test_empty(lang: str, base: Path) -> None:
    """A terminal app without commands still starts, with one example to change."""
    if lang == "go":
        return                                                           # tests/test_partial_apps.py compiles this one
    generate(base / "empty", lang)
    got = run(base / "empty", "hello", "--name", "Ada")
    check(f"{lang}: starter command", got == "Hello Ada!", got)


def test_columns(base: Path) -> None:
    """Every reserved word is tried against a real SQLite; the other lists are only compared with the schema."""
    source = (ROOT / "src" / "catalog.c").read_text()
    lists = source[source.index("MYSQL_WORDS"):source.index("bool db_reserved")]
    words = sorted(set(re.findall(r"[a-z_]+", " ".join(re.findall(r'"([^"]*)"', lists)))))
    check("the word lists were found", len(words) > 300, str(len(words)))
    fields = [*words, "id", "parent_id", "user_id", "author", "created_at", "field_3", "field_3", "order_value"]
    for db, name in ((1, "sqlite"), (2, "postgres"), (3, "mysql"), (4, "mariadb"), (5, "mssql")):
        own_words = set(re.search(rf"\[DB_{name.upper()}\] = (.*),", lists)[1].replace("MYSQL_WORDS", re.search(r"MYSQL_WORDS (.*)", lists)[1]).replace('"', " ").split())
        for at in range(0, len(fields), 11):                             # a collection has at most 12 fields
            part = fields[at:at + 11]
            generate(base / "sql", "python", kind=0, db=db, collections=[{"name": "things", "label": "Things", "read": 0, "create": 0, "feature": -1, "fields": [{"name": f, "type": 0} for f in part]}])
            schema = (base / "sql" / "database" / "schema.sql").read_text()
            columns = re.findall(r"^    (\w+) ", schema[schema.index("CREATE TABLE"):], re.M)
            check(f"{name}: columns are different", len(set(columns)) == len(columns), str(columns))
            check(f"{name}: no reserved column", not own_words & set(columns), str(own_words & set(columns)))
            if name == "sqlite":
                try:
                    sqlite3.connect(":memory:").executescript(schema)
                except sqlite3.Error as err:
                    check(f"sqlite accepts {part}", False, str(err))


def main() -> int:
    langs = sys.argv[1:] or LANGS
    with tempfile.TemporaryDirectory(prefix="ctapj-names-") as tmp:
        test_columns(Path(tmp))
        for lang in langs:
            if not shutil.which(TOOLS[lang]):
                print(f"{lang:8} skipped, {TOOLS[lang]} is not installed")
                continue
            base, before = Path(tmp, lang), bad
            base.mkdir()
            for test in (test_commands, test_versions, test_tool_words, test_empty):
                test(lang, base)
            print(f"{lang:8} {'ok' if bad == before else 'failed'}")
    print("names:", "ok" if not bad else f"{bad} failed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
