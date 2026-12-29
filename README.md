<div align="center">

<img src="docs/assets/hero.svg" alt="CTapJ — Choose. Tap. Jump in. Zero-dependency Linux app maker in pure C17" width="100%"/>

<br/><br/>

<p>
  <img src="https://img.shields.io/badge/Language-Pure%20C17-FFC42E?style=for-the-badge&labelColor=0B1518&logo=c&logoColor=FFC42E" alt="Pure C17"/>
  <img src="https://img.shields.io/badge/Dependencies-Zero-4CC38A?style=for-the-badge&labelColor=0B1518" alt="Zero Dependencies"/>
  <img src="https://img.shields.io/badge/Binary-~1%20MB%20Single%20File-56C2CC?style=for-the-badge&labelColor=0B1518" alt="Single 1 MB Binary"/>
  <img src="https://img.shields.io/badge/Targets-9%20Languages%20%C3%97%205%20Kinds-7FC8F8?style=for-the-badge&labelColor=0B1518" alt="9 Languages x 5 App Kinds"/>
  <img src="https://img.shields.io/badge/Platform-Linux%20X11%20%2F%20Wayland-F0A840?style=for-the-badge&labelColor=0B1518&logo=linux&logoColor=F0A840" alt="Linux X11 and Wayland"/>
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT-F2755F?style=for-the-badge&labelColor=0B1518" alt="MIT License"/></a>
</p>

<p>
  <a href="#quick-start"><strong>Quick Start</strong></a> ·
  <a href="#see-it-in-action"><strong>Screenshots</strong></a> ·
  <a href="#what-ctapj-generates"><strong>What It Makes</strong></a> ·
  <a href="#headless-cli-mode"><strong>CLI Mode</strong></a> ·
  <a href="#architecture--why-it-is-1-mb"><strong>Architecture</strong></a> ·
  <a href="docs/USER_GUIDE.md"><strong>User Guide</strong></a> ·
  <a href="docs/TEMPLATES.md"><strong>Templates</strong></a>
</p>

<br/>

<img src="docs/assets/stats-strip.svg" alt="CTapJ metrics: ~1 MB single binary, 0 external deps, 9 languages x 5 app kinds, 28 abilities + 12 site modules, 18 MB RAM and 0% idle CPU" width="100%"/>

</div>

<br/>

**C**hoose. **Tap**. **J**ump in. The slogan is the name: pick an example, a language, a database, and the abilities you need; customize your brand and layout live with the mouse; fine-tune the generated code in the built-in editor; and export the complete, runnable application as a single **ZIP**.

Written from scratch in **9,021 lines of pure C17** with **zero external libraries**, **CTapJ** compiles in seconds into a single **~1 MB** native Linux binary—complete with its own signed-distance renderer, TrueType font engine, immediate-mode UI toolkit, WYSIWYG designer, syntax-highlighted code editor with live quick-fixes, template engine, and hand-written ZIP/PNG/JPEG/BMP/SVG codecs.

*A project by [Yunus Emre Vurgun](https://github.com/yunusemrejr) — part of the **Penguin Apps** collection.*

<br/>
<img src="docs/assets/divider.svg" alt="" width="100%"/>
<br/>

## Quick Start

All you need is a C compiler (`gcc` or `clang`)—**no `-dev` packages required** (`libX11.so.6` is loaded dynamically via `dlopen` when the window opens).

```sh
git clone https://github.com/yunusemrejr/CTapJ.git
cd CTapJ
./run.sh
```

The first run compiles CTapJ in a few seconds. Every run after that launches immediately and only recompiles when a source file changes.

| Command | What it does |
|---|---|
| `./run.sh` | Build if needed, then launch the native GUI |
| `./run.sh project.ctapj` | Open a saved `.ctapj` project directly |
| `./run.sh --install` | Install CTapJ to `~/.local/bin` and your Linux app menu (no root) |
| `./run.sh --uninstall` | Remove the launcher and binary (keeps your saved projects) |
| `./run.sh --clean` | Wipe build artifacts and perform a fresh compile |
| `./run.sh --debug` | Build with AddressSanitizer + UBSan (`-fsanitize=address,undefined`) |
| `./run.sh --test` | Generate real apps across installed languages and verify them end-to-end |

> **Display note:** CTapJ opens a native X11 window. On Wayland desktops (Ubuntu, Fedora, etc.) it runs seamlessly through XWayland. On HiDPI screens you can override scaling with `CTAPJ_SCALE=1.5 ./run.sh`.

<br/>
<img src="docs/assets/divider.svg" alt="" width="100%"/>
<br/>

## Eight Non-Linear Steps

<div align="center">
  <img src="docs/assets/workflow-8steps.svg" alt="CTapJ 8 non-linear steps: Start, Stack, Abilities, Brand, Details, Design, Code, Ship" width="100%"/>
</div>

<br/>

Steps are **places, not a locked wizard**: jump to any step at any time (`Ctrl+1` through `Ctrl+8`). Switch languages, databases, or app kinds mid-project without losing your brand, copy, or custom code edits.

<br/>
<img src="docs/assets/divider.svg" alt="" width="100%"/>
<br/>

## See It in Action

### 1. Start — 18 Real Examples with Live-Rendered Thumbnails
Pick a finished starting point (web, desktop, multi-platform, terminal, or CLI) or start blank. Search by feature or language (`forum`, `rust`, `rest`).

![CTapJ Start screen with 18 live-rendered project examples](docs/images/start.png)

### 2. Design — Live WYSIWYG Layout & Inline Editing
Drag blocks, snap desktop widgets with alignment guides, resize handles, double-click any text to rewrite in place (`Tab` walks every text on the page), and preview **Desktop / Tablet / Phone** widths live.

![CTapJ visual WYSIWYG designer editing a company website](docs/images/design.png)

### 3. Code — Full Built-In Editor with Live Diagnostics & Quick Fixes
Inspect and edit every generated file before anything touches disk. Modified files keep an `Edited` override badge even when you change the visual design later. Includes autocomplete (`Ctrl+Space`), live checks, one-click quick fixes (`Ctrl+.`), snippets, and real compiler/interpreter verification (`Check with cc / python / go / rustc ...`).

![CTapJ dark-mode built-in code editor with syntax highlighting, autocomplete, and inline quick fix](docs/images/code.png)

<br/>
<img src="docs/assets/divider.svg" alt="" width="100%"/>
<br/>

## What CTapJ Generates

Every generated ZIP is a **complete, self-contained project**: clean source code, cross-platform start scripts (`run.sh` / `run.bat`), a tailored `README.md`, your chosen open-source `LICENSE`, optional `Dockerfile` and GitHub Actions CI workflow, plus the `.ctapj` project file so you can reopen and evolve it later.

| Dimension | Supported Options |
|---|---|
| **App Kinds (5)** | Web apps · Desktop GUI apps · Multi-platform (Web + Local) · Full-screen Terminal (TUI) · Command-line (CLI) tools |
| **Languages (9)** | **Python** · **JavaScript (Node.js)** · **TypeScript** · **Go** · **Rust** · **Java** · **PHP** · **C** · **C++** *(multiple versions each, including latest)* |
| **Desktop Toolkits** | Native to each language: **Tkinter** (Python) · **Electron** (JS/TS) · **Fyne** (Go) · **egui** (Rust) · **Swing** (Java) · **GTK 4** (C) · **Qt 6** (C++) · local browser window (PHP) |
| **Databases (6)** | Built-in file store · **SQLite** · **PostgreSQL** · **MySQL** · **MariaDB** · **SQL Server** |
| **Config Formats (5)** | `JSON` · `YAML` · `TOML` · `INI` · `.env` |
| **Target Systems (6)** | Linux (`x86-64`, `ARM64`) · macOS (`x86-64`, `ARM64`) · Windows (`x86-64`, `ARM64`) |
| **Site Modules (12)** | About · Services · Contact form · Auth (login & signup) · Blog · Comments · Forum · Product catalogue · Support tickets · Events & registrations · Address book · Admin panel |
| **Brand & Themes** | Logo upload/drop (`PNG`, `JPEG`, `BMP`, `SVG`) or auto-monogram · **18 curated palettes** with automatic WCAG contrast warnings & one-click fix · open font catalogue + all installed system `.ttf` fonts |

<details>
<summary><strong>Explore all 28 built-in working abilities</strong></summary>

<br/>

Abilities automatically wire themselves into the app kind you choose: a **Tools** page on the web, dedicated screens in desktop GUIs, menu entries in TUIs, or subcommands in CLIs. Local-file and LAN abilities are automatically restricted from public web builds.

| Category | Built-in Working Abilities |
|---|---|
| **Networking & Web** | HTTP requests & response inspector · TCP port scanner · DNS lookup · URL encoder/decoder |
| **Files & System** | Recursive file search · Bulk rename · Bulk find & replace · File checksums/hashing · System info |
| **Data & Formats** | JSON ↔ YAML conversion · CSV table statistics · Markdown → HTML · Base64 encode/decode · Text/table transforms |
| **Productivity & Custom** | Persistent notes (`note_add`, list, search) · Custom parameterized template commands (`Hello {name}`) · Custom record collections with generated CRUD pages & access rules |

</details>

<details>
<summary><strong>Keyboard Shortcuts Cheatsheet</strong></summary>

<br/>

| Scope | Shortcut | Action |
|---|---|---|
| **Global** | `Ctrl+1` … `Ctrl+8` | Jump directly to any of the 8 steps |
| **Global** | `Ctrl+S` / `Ctrl+Shift+S` | Save / Save As `.ctapj` |
| **Global** | `Ctrl+O` / `Ctrl+E` | Open project / Export ZIP |
| **Global** | `Ctrl+Z` / `Ctrl+Shift+Z` | Snapshot undo / redo |
| **Designer** | `F2` / `Tab` | Inline-edit selected text / jump to next text |
| **Designer** | `Ctrl+D` / `Del` | Duplicate / delete block or widget |
| **Code Editor** | `Ctrl+Space` / `Ctrl+.` | Autocomplete suggestions / apply quick fix |
| **Code Editor** | `F8` / `Ctrl+F` / `Ctrl+H` | Next diagnostic / Find / Replace |
| **Code Editor** | `Ctrl+/` / `Alt+Up/Down` | Toggle comment / move line(s) |

</details>

<br/>
<img src="docs/assets/divider.svg" alt="" width="100%"/>
<br/>

## Headless CLI Mode

Because `model.c`, `gen.c`, and `tmpl.c` have **zero dependency on X11**, CTapJ runs cleanly on headless Linux servers and CI pipelines:

```sh
# Generate example #0 (Company website) in Go straight to a ZIP
./run.sh --example 0 /tmp/site.zip lang=go

# Pick exactly what goes in. ./run.sh --list prints every name
./run.sh --example 0 /tmp/blog.zip kind=web lang=python ver=3.13 db=postgres dbver=17 features=blog,contact
./run.sh --example 17 /tmp/tools name="Text tools" lang=rust abilities=json_format,url_encode

# Unzip and run the generated app
unzip /tmp/site.zip -d /tmp/site && cd /tmp/site && ./run.sh

# Lint templates for unknown variables
CTAPJ_LINT=1 build/ctapj --example 0 /tmp/out lang=go
```

<br/>
<img src="docs/assets/divider.svg" alt="" width="100%"/>
<br/>

## Architecture & Why It Is ~1 MB

<div align="center">
  <img src="docs/assets/architecture.svg" alt="CTapJ downward-only pure C17 layered architecture diagram" width="100%"/>
</div>

<br/>

- **One ~1 MB binary (`1,007 KB`)** — `tools/pack.c` compresses all **10 TrueType fonts** and **116 templates** into a single blob embedded via `.incbin`.
- **~18 MB RAM, 0% idle CPU** — The event loop sleeps in `poll()` until input arrives, an animation is active, or a widget schedules a wakeup (e.g. blinking caret).
- **Zero external libraries** — Links only `-lm -ldl` and `libc`. `platform_x11.c` loads `libX11.so.6` via `dlopen()` (verified against system headers by `tests/abi_check.c`).
- **One plain `Project` struct** — No widget tree, no callbacks, no pointer soup. Undo is a hash-deduplicated list of JSON snapshots; every frame draws immediately from `Project`.
- **Override templates without recompiling** — Copy any file from `templates/` into `~/.local/share/ctapj/templates/` to customize generated output live.

<br/>
<img src="docs/assets/divider.svg" alt="" width="100%"/>
<br/>

## Documentation & Testing

- **[User Guide](docs/USER_GUIDE.md)** — Walkthrough of all 8 steps, designer controls, editor shortcuts, publishing tips, and troubleshooting.
- **[Architecture](docs/ARCHITECTURE.md)** — Deep dive into the C17 modules, immediate-mode UI, SDF renderer, TrueType rasterizer, and build pipeline.
- **[Templates](docs/TEMPLATES.md)** — Complete `@@{...}` template engine reference, manifest syntax, and how to add new languages or abilities.

```sh
# End-to-end test suite (generates & runs real apps in every installed language)
./run.sh --test

# Test specific languages only (e.g. Python + C: 486 checks)
./run.sh --test python c

# Verify X11 ABI struct layouts (optional, requires libx11-dev)
cc -fsyntax-only -Isrc tests/abi_check.c
```

## License

**MIT** — see [LICENSE](LICENSE). Every app you generate belongs 100% to you under whichever license you choose inside CTapJ. Embedded UI/preview fonts are licensed under the [SIL Open Font License 1.1](LICENSES/fonts-OFL-1.1.txt).

<div align="center">
<br/>
<sub>Built with care in pure C17 by <a href="https://github.com/yunusemrejr"><strong>Yunus Emre Vurgun</strong></a> · <a href="https://www.yunusemrevurgun.com">yunusemrevurgun.com</a></sub>
</div>
