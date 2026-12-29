#!/usr/bin/env python3
"""Compiles apps that contain only a part of what CTapJ can generate.

tests/generated.py switches everything on, which hides code that compiles only in
company: an import that nothing uses, or a header that another ability brought along.
This test builds a command-line tool with each ability alone, with a command of the
user's own, and web apps with few or no features. Missing toolchains are skipped.

    tests/test_partial_apps.py              every installed language
    tests/test_partial_apps.py go cpp       only these
    CTAPJ=./build/ctapj                     which binary to test (default)
"""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CTAPJ = os.environ.get("CTAPJ", str(ROOT / "build" / "ctapj"))
LANGS = ["python", "js", "ts", "go", "rust", "java", "php", "c", "cpp"]          # the order of enum Lang
CLI, WEB, MULTI = 4, 0, 2                                                         # enum AppKind
COMMAND, FORM, AUTH, TOOL = 24, 10, 11, 12                                        # enum BlockType
# How to find mistakes in each language without running or linking anything.
CHECK = {
    "python": ("python3", "python3 -W error -m compileall -q ."),
    "js": ("node", "for f in src/*.js; do node --check $f || exit 1; done"),
    "ts": ("node", "for f in src/*.ts; do node --check $f || exit 1; done"),
    "go": ("go", "go vet ."),
    "java": ("javac", "javac -encoding UTF-8 -d out src/app/*.java"),
    "php": ("php", "for f in $(find . -name '*.php'); do php -l $f || exit 1; done"),
    "c": ("cc", "for f in src/*.c; do cc -std=gnu17 -fsyntax-only $f || exit 1; done"),
    "cpp": ("c++", "for f in src/*.cpp; do c++ -std=c++20 -fsyntax-only $f || exit 1; done"),
}


def abilities() -> dict[str, list[str]]:
    """Names and parameters from the table in src/catalog.c, so new abilities are covered at once."""
    source = (ROOT / "src" / "catalog.c").read_text()
    table = source[source.index("const AbilityInfo ABILITIES[]"):source.index("const int NABILITIES")]
    rows = re.findall(r'^    \{"(\w+)",.*?\{(.*?)\}, (?:true|false)\},$', table, re.M)
    return {name: re.findall(r'"([^"]*)"', params.replace("TXT", '"text|Text|long|"')) for name, params in rows}


def project(kind: int, lang: str, blocks: list[dict], collections: list[dict] = ()) -> dict:
    return {"ctapj": 1, "name": "Part", "kind": kind, "lang": LANGS.index(lang), "db": 0, "pages": [{"title": "Home", "slug": "index", "nav": True, "feature": -1}],
            "collections": list(collections), "blocks": [{"page": 0, "id": i + 1, "title": "T", "text": "t", **b} for i, b in enumerate(blocks)], "assets": []}


def cases(lang: str):
    all_of_them = abilities()
    assert len(all_of_them) > 20, "the ability table was not understood"
    for name, params in all_of_them.items():
        yield f"cli with {name}", project(CLI, lang, [{"type": COMMAND, "name": name.replace("_", "-"), "bind": name, "items": "\n".join(params)}])
    yield "cli with an own command", project(CLI, lang, [{"type": COMMAND, "name": "hello", "bind": "custom", "link": "Hello {name}", "items": "name|Name|text|world"}])
    yield "cli with an own command without values", project(CLI, lang, [{"type": COMMAND, "name": "hello", "bind": "custom", "link": "Hello"}])
    public = {"name": "notes", "label": "Notes", "read": 0, "create": 0, "feature": -1, "fields": [{"name": "title", "type": 0, "required": True}]}
    for kind, word in ((WEB, "web"), (MULTI, "multi")):
        yield f"{word} without anything", project(kind, lang, [])
        yield f"{word} with public records", project(kind, lang, [{"type": FORM, "bind": "notes"}], [public])
        yield f"{word} with accounts", project(kind, lang, [{"type": AUTH, "bind": "login"}])
        for tool in ("url_encode", "json_format"):
            yield f"{word} with the tool {tool}", project(kind, lang, [{"type": TOOL, "bind": tool}])


def check(job: tuple[str, str, dict]) -> str:
    """Returns an error text, or nothing when the generated project compiles."""
    lang, name, data = job
    with tempfile.TemporaryDirectory(prefix="ctapj-part-") as tmp:
        (Path(tmp) / "p.ctapj").write_text(json.dumps(data))
        made = subprocess.run([CTAPJ, "--generate", f"{tmp}/p.ctapj", f"{tmp}/app"], capture_output=True, text=True, env={**os.environ, "CTAPJ_LINT": "1"})
        if made.returncode:
            return f"{lang}: {name}: {made.stderr[:400]}"
        r = subprocess.run(["sh", "-c", CHECK[lang][1]], cwd=f"{tmp}/app", capture_output=True, text=True)
        return f"{lang}: {name}: {(r.stdout + r.stderr)[-600:]}" if r.returncode else ""


def main() -> int:
    bad = 0
    for lang in sys.argv[1:] or CHECK:
        if not shutil.which(CHECK[lang][0]):
            print(f"{lang:8} skipped, {CHECK[lang][0]} is not installed")
            continue
        jobs = [(lang, name, data) for name, data in cases(lang)]
        with ThreadPoolExecutor(os.cpu_count()) as pool:
            errors = [e for e in pool.map(check, jobs) if e]
        for e in errors:
            print("    FAIL", e)
        print(f"{lang:8} {len(jobs) - len(errors)} of {len(jobs)} partial apps compile")
        bad += len(errors)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
