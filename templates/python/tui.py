"""Full-screen terminal interface. Uses only ANSI escape codes and the standard library."""
import os
import shutil
import sys

from . import NAME, TAGLINE
from .core import COMMANDS, run

BAR = "\033[48;2;@@{brand.primary_rgb}m\033[38;2;@@{brand.on_primary_rgb}m"
PICK = "\033[1;38;2;@@{brand.accent_rgb}m"
DIM, BOLD, OFF = "\033[2m", "\033[1m", "\033[0m"
MENU = 28

if os.name == "nt":
    import msvcrt

    os.system("")  # turns on ANSI support in the Windows console

    def read_key() -> str:
        ch = msvcrt.getwch()
        if ch in "\0\xe0":
            return {"H": "up", "P": "down", "I": "pgup", "Q": "pgdn"}.get(msvcrt.getwch(), "")
        return {"\r": "enter", "\x1b": "esc", "\t": "tab", "\x08": "back", "\x03": "quit"}.get(ch, ch)
else:
    import select
    import termios
    import tty

    def read_key() -> str:
        data = os.read(0, 1)
        if data == b"\x1b":
            if not select.select([0], [], [], 0.05)[0]:
                return "esc"
            seq = os.read(0, 8)
            return {b"[A": "up", b"[B": "down", b"OA": "up", b"OB": "down", b"[5~": "pgup", b"[6~": "pgdn"}.get(seq, "")
        while data and data[0] >= 0xC0 and len(data) < (4 if data[0] >= 0xF0 else 3 if data[0] >= 0xE0 else 2):
            data += os.read(0, 1)
        return {b"\r": "enter", b"\n": "enter", b"\t": "tab", b"\x7f": "back", b"\x03": "quit", b"\x04": "quit"}.get(data, data.decode("utf-8", "ignore"))


class App:
    def __init__(self) -> None:
        self.pick, self.top, self.out, self.on_output, self.prompt = 0, 0, [], False, ""

    def draw(self) -> None:
        cols, rows = shutil.get_terminal_size()
        body, right = rows - 3, max(10, cols - MENU - 3)
        c = COMMANDS[self.pick]
        detail = [BOLD + c["title"] + OFF, DIM + c["help"][:right] + OFF, ""]
        detail += [line[:right] for line in (self.out[self.top:] if self.out else ["Press Enter to start."])]
        first = max(0, self.pick - body + 1)
        screen = ["\033[H" + BAR + f" {NAME}  {TAGLINE}"[:cols].ljust(cols) + OFF]
        for y in range(body):
            i = first + y
            left = f"{'>' if i == self.pick else ' '} {COMMANDS[i]['title']}"[:MENU].ljust(MENU) if i < len(COMMANDS) else " " * MENU
            screen.append((PICK if i == self.pick else "") + left + OFF + DIM + " | " + OFF + (detail[y] if y < len(detail) else "") + "\033[K")
        keys = "Up/Down scroll   Esc back to the menu   q quit" if self.on_output else "Up/Down choose   Enter run   Tab result   q quit"
        screen += [DIM + "-" * cols + OFF, (self.prompt or DIM + keys + OFF) + "\033[K"]
        sys.stdout.write("\r\n".join(screen))
        sys.stdout.flush()

    def ask(self, label: str, default: str) -> str | None:
        text = default
        while True:
            self.prompt = f"{PICK}{label}:{OFF} {text[-(shutil.get_terminal_size()[0] - len(label) - 4):]}\033[7m \033[0m"
            self.draw()
            key = read_key()
            if key == "enter":
                return text
            if key in ("esc", "quit"):
                return None
            if key == "back":
                text = text[:-1]
            elif len(key) == 1:
                text += key

    def start(self) -> None:
        c, args = COMMANDS[self.pick], {}
        for name, label, kind, default, choices in c["params"]:
            hint = f" ({'/'.join(choices)})" if kind == "choice" else " (yes/no)" if kind == "yesno" else " (or @file)" if kind == "long" else ""
            value = self.ask(label + hint, default)
            if value is None:
                self.prompt = ""
                return
            if kind == "long" and value.startswith("@"):
                try:
                    with open(value[1:], encoding="utf-8") as f:
                        value = f.read()
                except OSError as err:
                    self.out, self.prompt = [f"Cannot read {value[1:]}: {err.strerror}"], ""
                    return
            elif kind == "long":
                value = value.replace("\\n", "\n")
            args[name] = value
        self.prompt = "Working..."
        self.draw()
        try:
            self.out = run(c["id"], args).expandtabs(4).splitlines() or ["Done."]
        except (ValueError, OSError) as err:
            self.out = [f"Error: {err}"]
        self.prompt, self.top, self.on_output = "", 0, True

    def loop(self) -> None:
        while True:
            self.draw()
            key, page = read_key(), shutil.get_terminal_size()[1] - 6
            if key in ("quit", "q"):
                return
            if key == "esc":
                self.on_output = False
            elif key == "tab":
                self.on_output = not self.on_output and bool(self.out)
            elif key == "enter":
                self.start()
            step = {"up": -1, "k": -1, "down": 1, "j": 1, "pgup": -page, "pgdn": page}.get(key, 0)
            if self.on_output:
                self.top = max(0, min(self.top + step, max(0, len(self.out) - page)))
            elif step:
                self.pick = max(0, min(self.pick + step, len(COMMANDS) - 1))
                self.out, self.top = [], 0


def main() -> int:
    if not sys.stdin.isatty() or not sys.stdout.isatty():
        print("This program needs an interactive terminal.", file=sys.stderr)
        return 1
    saved = termios.tcgetattr(0) if os.name != "nt" else None
    sys.stdout.write("\033[?1049h\033[?25l\033[2J")
    try:
        if saved:
            tty.setraw(0)
        App().loop()
    finally:
        if saved:
            termios.tcsetattr(0, termios.TCSADRAIN, saved)
        sys.stdout.write("\033[?25h\033[?1049l")
        sys.stdout.flush()
    return 0
