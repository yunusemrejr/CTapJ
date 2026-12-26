"""Desktop window built with Tkinter, the toolkit that ships with Python.

Every control sits at the position chosen in the designer. Controls that stretch keep
their distance to the right or bottom edge when the window is resized.
"""
import sys
import threading
from pathlib import Path
from tkinter import filedialog, messagebox

import tkinter as tk
from tkinter import ttk

from . import AUTHOR, NAME, VERSION
@@if cmds
from .core import run
@@end

WIDTH, HEIGHT, SIDE = @@{win.w}, @@{win.h}, @@{win.side}
PRIMARY, ON_PRIMARY, ACCENT = "@@{brand.primary}", "@@{brand.on_primary}", "@@{brand.accent}"
BG, SURFACE, LINE, TEXT, MUTED = "@@{brand.bg}", "@@{brand.surface}", "@@{brand.line}", "@@{brand.fg}", "@@{brand.muted}"
FONT, HEAD = "@@{brand.font_body|json}", "@@{brand.font_head|json}"

# screen id and title, then its widgets: type, name, text, x, y, w, h, stretch width, stretch height, value or options, action
SCREENS = [
@@for p in pages
    ("@@{p.slug}", "@@{p.title|json}", [
@@for b in p.blocks
        ("@@{b.type}", "@@{b.name}", "@@{b.title|json}", @@{b.x}, @@{b.y}, @@{b.w}, @@{b.h}, @@{?b.gw:True}@@{?!b.gw:False}, @@{?b.gh:True}@@{?!b.gh:False}, @@{b.py_value}, "@@{b.bind|json}"),
@@end
    ]),
@@end
]


class Window(tk.Tk):
    def __init__(self) -> None:
        super().__init__()
        self.title(NAME)
        self.geometry(f"{WIDTH}x{HEIGHT}")
        self.minsize(520, 360)
        self.configure(bg=BG)
        try:
            self.icon = tk.PhotoImage(file=str(Path(__file__).resolve().parent.parent / "icon.png"))
            self.iconphoto(True, self.icon)
        except tk.TclError:
            self.icon = None
        style = ttk.Style(self)
        style.theme_use("clam")
        style.configure("TCombobox", fieldbackground=SURFACE, background=SURFACE, foreground=TEXT, bordercolor=LINE, arrowcolor=TEXT)
        style.map("TCombobox", fieldbackground=[("readonly", SURFACE)], foreground=[("readonly", TEXT)])
        self.option_add("*TCombobox*Listbox.background", SURFACE)
        self.option_add("*TCombobox*Listbox.foreground", TEXT)
        self.pages, self.inputs, self.tabs = [], [], []
        if SIDE:
            side = tk.Frame(self, bg=SURFACE, width=SIDE)
            side.pack(side="left", fill="y")
            side.pack_propagate(False)
            tk.Label(side, text=NAME, bg=SURFACE, fg=TEXT, font=(HEAD, 13, "bold"), anchor="w", padx=16, pady=16, wraplength=SIDE - 32, justify="left").pack(fill="x")
            for i, (_, title, _) in enumerate(SCREENS):
                tab = tk.Button(side, text=title, command=lambda i=i: self.open(i), anchor="w", relief="flat", bd=0, padx=16, pady=7, bg=SURFACE, fg=TEXT, font=(FONT, 10), activebackground=LINE, activeforeground=TEXT, highlightthickness=0)
                tab.pack(fill="x")
                self.tabs.append(tab)
        self.body = tk.Frame(self, bg=BG)
        self.body.pack(side="left", fill="both", expand=True)
        for _, _, widgets in SCREENS:
            frame, inputs = tk.Frame(self.body, bg=BG), {}
            for w in widgets:
                self.build(frame, inputs, len(self.pages), *w)
            self.pages.append(frame)
            self.inputs.append(inputs)
        self.open(0)

    def build(self, frame, inputs, page, kind, name, text, x, y, w, h, grow_w, grow_h, value, action) -> None:
        entry = dict(bg=SURFACE, fg=TEXT, insertbackground=TEXT, relief="flat", highlightthickness=1, highlightbackground=LINE, highlightcolor=PRIMARY, selectbackground=PRIMARY, selectforeground=ON_PRIMARY)
        if kind == "heading":
            node = tk.Label(frame, text=text, bg=BG, fg=TEXT, font=(HEAD, 18, "bold"), anchor="w")
        elif kind == "label":
            node = tk.Label(frame, text=text, bg=BG, fg=MUTED, font=(FONT, 10), anchor="w", justify="left")
        elif kind == "input":
            node = tk.Entry(frame, font=(FONT, 11), **entry)
            node.insert(0, value)
            inputs[name] = (node.get, lambda s, n=node: (n.delete(0, "end"), n.insert(0, s)))
        elif kind == "area":
            node = tk.Frame(frame, bg=LINE)
            area = tk.Text(node, font=("TkFixedFont", 10), wrap="none", undo=True, padx=8, pady=6, **entry)
            bar = ttk.Scrollbar(node, command=area.yview)
            area.configure(yscrollcommand=bar.set)
            bar.pack(side="right", fill="y")
            area.pack(side="left", fill="both", expand=True)
            area.insert("1.0", value)
            inputs[name] = (lambda a=area: a.get("1.0", "end-1c"), lambda s, a=area: (a.delete("1.0", "end"), a.insert("1.0", s)))
        elif kind == "select":
            node = ttk.Combobox(frame, values=value, state="readonly", font=(FONT, 11))
            node.current(0)
            inputs[name] = (node.get, node.set)
        elif kind == "check":
            var = tk.BooleanVar(self)
            node = tk.Checkbutton(frame, text=text, variable=var, bg=BG, fg=TEXT, selectcolor=SURFACE, activebackground=BG, activeforeground=TEXT, font=(FONT, 10), anchor="w", highlightthickness=0)
            inputs[name] = (lambda v=var: "yes" if v.get() else "no", lambda s, v=var: v.set(s == "yes"))
        elif kind == "button":
            main = value == "brand"
            node = tk.Button(frame, text=text, command=lambda: self.act(page, action), bg=PRIMARY if main else SURFACE, fg=ON_PRIMARY if main else TEXT, activebackground=ACCENT, relief="flat", bd=0, font=(FONT, 10, "bold" if main else "normal"), highlightthickness=0 if main else 1, highlightbackground=LINE, cursor="hand2")
        elif kind == "picture" and self.icon:
            picture = self.icon.subsample(max(1, self.icon.width() // max(1, min(w, h))))
            node = tk.Label(frame, image=picture, bg=BG)
            node.picture = picture  # Tk forgets pictures that nobody holds on to
        else:
            node = tk.Frame(frame, bg=LINE if kind == "line" else SURFACE, highlightthickness=0 if kind == "line" else 1, highlightbackground=LINE)
        place = {"x": x, "y": y}
        place |= {"relwidth": 1.0, "width": w - (WIDTH - SIDE)} if grow_w else {"width": w}
        place |= {"relheight": 1.0, "height": h - HEIGHT} if grow_h else {"height": h}
        node.place(**place)
        if kind == "panel":
            node.lower()

    def open(self, index: int) -> None:
        for i, frame in enumerate(self.pages):
            frame.pack_forget()
            if i < len(self.tabs):
                self.tabs[i].configure(bg=PRIMARY if i == index else SURFACE, fg=ON_PRIMARY if i == index else TEXT)
        self.pages[index].pack(fill="both", expand=True)

    def act(self, page: int, action: str) -> None:
        """Runs what a button is bound to: run:ability, open:field, save:field, goto:screen..."""
        verb, _, arg = action.partition(":")
        fields = self.inputs[page]
        if verb == "open" and (path := filedialog.askopenfilename()):
            fields[arg][1](Path(path).read_text(encoding="utf-8", errors="replace"))
        elif verb == "save" and arg in fields and (path := filedialog.asksaveasfilename()):
            Path(path).write_text(fields[arg][0](), encoding="utf-8")
        elif verb == "copy" and arg in fields:
            self.clipboard_clear()
            self.clipboard_append(fields[arg][0]())
        elif verb == "clear":
            for _, put in fields.values():
                put("")
        elif verb == "goto":
            self.open(next((i for i, s in enumerate(SCREENS) if s[0] == arg), page))
        elif verb == "about":
            messagebox.showinfo(NAME, f"{NAME} {VERSION}\n{AUTHOR}")
        elif verb == "quit":
            self.destroy()
@@if cmds
        elif verb == "run":
            args = {name: get() for name, (get, _) in fields.items() if name != "output"}
            show = fields.get("output", (None, lambda s: messagebox.showinfo(NAME, s)))[1]
            show("Working...")

            def work() -> None:  # keeps the window responsive during slow jobs
                try:
                    result = run(arg, args)
                except Exception as err:
                    result = f"Error: {err}"
                self.after(0, show, result)

            threading.Thread(target=work, daemon=True).start()
@@end


def main() -> int:
    try:
        Window().mainloop()
    except tk.TclError as err:
        print(f"The window could not be opened: {err}", file=sys.stderr)
        return 1
    return 0
