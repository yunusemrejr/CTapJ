"""Settings from @@{cfg.file}, overridable with environment variables.

`port` in the file becomes APP_PORT in the environment. The reader understands flat
JSON, YAML, TOML, INI and .env files, so the format can change without new packages.
"""
import os
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("APP_DATA_DIR", ROOT / "data"))


def parse(text: str) -> dict[str, str]:
    values = {}
    for line in text.splitlines():
        line = line.strip().rstrip(",")
        if not line or line[0] in "{}[#;" or line.startswith("//"):
            continue
        cut = min((line.find(c) for c in "=:" if c in line), default=-1)
        if cut > 0:
            key, value = line[:cut].strip().strip("\"'"), line[cut + 1:].strip()
            values[key.lower()] = value.strip("\"'")
    return values


_file = ROOT / "@@{cfg.file}"
_values = parse(_file.read_text(encoding="utf-8")) if _file.exists() else {}


def get(key: str, default: str = "") -> str:
    return os.environ.get("APP_" + key.upper(), _values.get(key, default))
