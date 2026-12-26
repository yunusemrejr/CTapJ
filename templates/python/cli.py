"""Command line interface: <command> [values in order] [--name value]."""
import sys

from . import AUTHOR, NAME, TAGLINE, VERSION, config
from .core import COMMANDS, run

COLOR = sys.stdout.isatty() and config.get("color", "auto") != "off"
PROG = "@@{app.slug}"


def paint(text: str, code: str) -> str:
    return f"\033[{code}m{text}\033[0m" if COLOR else text


def usage() -> str:
    width = max((len(c["name"]) for c in COMMANDS), default=0) + 2
    lines = [paint(NAME, "1;38;2;@@{brand.primary_rgb}") + " " + VERSION, TAGLINE, "", f"Usage: {PROG} <command> [values] [--option value]", "", "Commands:"]
    lines += [f"  {paint(c['name'].ljust(width), '1')}{c['help']}" for c in COMMANDS]
    return "\n".join([*lines, "", f"Run '{PROG} <command> --help' for the options of a command.", f"Long text can come from a file (@name.txt) or from standard input (-)."])


def command_help(c: dict) -> str:
    lines = [f"{paint(c['name'], '1')}: {c['help']}", "", "Options:"]
    for name, label, kind, default, choices in c["params"]:
        extra = f" one of {', '.join(choices)}" if kind == "choice" else " (yes or no)" if kind == "yesno" else ""
        lines.append(f"  --{name:<12} {label}{extra}" + (f" [default: {default}]" if default else ""))
    return "\n".join(lines if c["params"] else lines[:1])


def read_value(value: str, long: bool) -> str:
    if long and value == "-":
        return sys.stdin.read()
    if long and value.startswith("@"):
        with open(value[1:], encoding="utf-8") as f:
            return f.read()
    return value


def main(argv: list[str] | None = None) -> int:
    argv = sys.argv[1:] if argv is None else argv
    if not argv or argv[0] in ("-h", "--help", "help"):
        print(usage())
        return 0
    if argv[0] in ("-v", "--version"):
        print(f"{NAME} {VERSION}\n{AUTHOR}")
        return 0
    command = next((c for c in COMMANDS if argv[0] in (c["name"], c["id"])), None)
    if not command:
        print(f"Unknown command: {argv[0]}. Run '{PROG} --help' to see all commands.", file=sys.stderr)
        return 2
    params, args, rest = command["params"], {}, list(argv[1:])
    free = [p[0] for p in params]
    kinds = {p[0]: p[2] for p in params}
    while rest:
        word = rest.pop(0)
        if word in ("-h", "--help"):
            print(command_help(command))
            return 0
        if word.startswith("--") and len(word) > 2:
            name, sep, value = word[2:].partition("=")
            name = name.replace("-", "_")
            if name not in kinds:
                print(f"Unknown option: --{name}", file=sys.stderr)
                return 2
            if not sep:
                value = "yes" if kinds[name] == "yesno" and (not rest or rest[0] not in ("yes", "no")) else rest.pop(0) if rest else ""
        else:
            name = next((n for n in free if n not in args), None)
            if name is None:
                print(f"Too many values: {word}", file=sys.stderr)
                return 2
            value = word
        try:
            args[name] = read_value(value, kinds[name] == "long")
        except OSError as err:
            print(f"Cannot read {value}: {err.strerror}", file=sys.stderr)
            return 1
    # Piped input feeds the first long parameter that was not given.
    missing = next((p[0] for p in params if p[2] == "long" and p[0] not in args), None)
    if missing and params[0][2] == "long" and not sys.stdin.isatty():
        args[missing] = sys.stdin.read()
    try:
        out = run(command["id"], args)
    except (ValueError, OSError) as err:
        print(paint("Error: ", "1;31") + str(err), file=sys.stderr)
        return 1
    print(out, end="" if out.endswith("\n") else "\n")
    return 0
