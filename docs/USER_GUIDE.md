# User guide

CTapJ has eight steps in the left column. They are places, not stages: go to any of them at any time. Changes show up immediately in the live preview.

## 1. Start

Click an example to load it. The thumbnails are drawn from the real projects, so what you see is what you get. The search field also finds features and languages, for example `forum` or `rust`. **Start empty** at the bottom gives you a blank project of each kind.

Loading an example replaces the current project. `Ctrl+Z` brings the previous one back.

## 2. Stack

| Setting | Notes |
|---|---|
| Kind of app | Switching keeps your brand and abilities and lays out the design again for the new kind |
| Language | The design and texts stay. Only the generated code changes |
| Version | Sets the version in package files, containers and the build pipeline |
| Database | For web and multi-platform apps. Takes effect when the app has accounts or records |
| Settings file | The format of the file the finished app reads its options from |
| Runs on | Decides which start scripts and build targets are written |

Desktop apps use the toolkit that is at home in each language: Tkinter, Electron, Fyne, egui, Swing, GTK 4, Qt 6. PHP has no desktop toolkit, so a PHP desktop app opens a local window in the browser.

## 3. Abilities

**Site features** (web and multi-platform apps) add pages, database tables, forms and access rules together. Removing a feature removes what it added.

**Abilities** are finished functions. In a website they appear on a Tools page, in a desktop app as screens, in a terminal app as menu entries, and in a command-line tool as subcommands. Greyed-out ones read local files or the local network and are not offered for public websites.

**What it stores** lists the kinds of records your app keeps. Change fields, choose who may read and add, or make a new kind and press *Make a page for it*.

**Your own commands** (terminal and command-line apps) start as a text template: `Hello {name}` inserts what the user enters for *name*.

## 4. Brand

Name, slogan, logo, colours and fonts.

* **Logo**: PNG, JPEG, SVG or BMP. Upload it or drop the file anywhere on the window. Without one, CTapJ draws a logo from your initials.
* **Colours**: pick a set, then adjust any of the four colours with the picker, a hex value, or the searchable list of names. CTapJ warns when text would be hard to read and can fix it.
* **Fonts**: the searchable list holds a catalogue of open fonts and everything installed on your computer.

## 5. Details

Author, version, licence, port, database connection and extras such as container files. Everything has a working default. Passwords are never stored in the project; the finished app reads them from its settings file or from the environment.

## 6. Design

Click a block to select it, drag it to move it, double-click a text to rewrite it. `Tab` jumps to the next text, so you can rewrite a whole page without the mouse.

| Action | How |
|---|---|
| Add a block | click it in the left column, or drag it into place |
| Edit a text | double-click, or select and press `F2` |
| Move | drag. Desktop widgets snap to each other and show red guides |
| Resize (desktop) | drag one of the eight handles, or type exact numbers on the right |
| Nudge (desktop) | arrow keys, 8 px with `Shift` |
| Resize the window (desktop) | drag the lower right corner. Widgets marked as stretching follow, as they will in the real app |
| Replace a picture | double-click it, or drop a file on the window while it is selected |
| Duplicate, delete | `Ctrl+D`, `Del`, or the right-click menu |
| Pages and screens | click to open, double-click to rename, `...` for more |
| Zoom | `Ctrl` + mouse wheel, or the buttons at the top right |

For web pages, **Desktop / Tablet / Phone** shows the same page at each width.

A page gets its address from its title. Rename it and the address follows, together with every button that leads there. When a page is deleted, buttons that led to it are marked here and counted in *Ship*.

A desktop button does what *When pressed* says: run an ability, open or save a file, go to a screen, and so on. An ability reads the fields whose *Field name* matches its parameters and writes to the field named `output`.

## 7. Code

Every file of the app, before anything is written to disk. Edit freely: changed files get a yellow dot and stay exactly as you left them, even when you change the design afterwards. *Back to generated* undoes your changes to a file. `+` adds a new file.

**Checks run while you type.** Mistakes are underlined, explained at the end of the line, and often come with a button that fixes them. When the language is installed on your computer, *Check with ...* asks the real compiler or interpreter.

| Shortcut | |
|---|---|
| `Ctrl+Space` | suggestions (they also appear while typing); `Tab` or `Enter` accepts |
| `Ctrl+.` | apply the suggested fix on this line |
| `F8` | next problem |
| `Ctrl+F`, `Ctrl+H` | find, find and replace |
| `F3`, `Shift+F3` | next and previous match |
| `Ctrl+G` | go to a line |
| `Ctrl+/` | comment or uncomment |
| `Ctrl+D`, `Ctrl+Shift+K` | duplicate or delete the line |
| `Alt+Up`, `Alt+Down` | move lines |
| `Tab`, `Shift+Tab` | indent or outdent the selection |
| `Ctrl+Z`, `Ctrl+Shift+Z` | undo and redo in this file |

Type `for`, `if`, `func` and similar words and accept the snippet to get the whole construct.

## 8. Ship

*Generate the app* asks for a place and writes one ZIP. Unpack it anywhere and start the app:

```sh
unzip my-app.zip && cd my-app && ./run.sh
```

On Windows, run `run.bat`. The start script explains what is missing if a language or library is not installed.

## Everywhere

| Shortcut | |
|---|---|
| `Ctrl+1` to `Ctrl+8` | go to a step |
| `Ctrl+S`, `Ctrl+Shift+S` | save the project, save under a new name |
| `Ctrl+O` | open a project |
| `Ctrl+E` | generate |
| `Ctrl+Z`, `Ctrl+Shift+Z` | undo and redo |

CTapJ remembers your session on its own, including the file it belongs to, and restores it the next time. Opening a project, picking an example or starting empty is a step you can undo: `Ctrl+Z` brings the previous project back with its pictures and edited code. A saved `.ctapj` file holds everything, including pictures and edited code, and can be shared.

## Publishing a generated website

1. Start it and sign up. **The first account becomes the administrator**, so do this before others can reach the site.
2. Put it behind a web server that provides HTTPS, for example Caddy or nginx.
3. Set the database password through `APP_DB_PASSWORD` rather than in a file.

The generated `README.md` has the details for the language and database you chose.

## Files on your computer

| Path | |
|---|---|
| `~/.local/share/ctapj/session.ctapj` | the automatic session |
| `~/.local/share/ctapj/settings.json` | light or dark theme |
| `~/.local/share/ctapj/templates/` | your own templates, see [Templates](TEMPLATES.md) |

## If something does not work

* **"cannot open a window"**: CTapJ needs an X11 display. On a Wayland desktop, install the `xwayland` package. On a server without a screen, use the command line: `./run.sh --example 0 site.zip lang=go`.
* **Everything is too small or too large**: set the scale yourself, for example `CTAPJ_SCALE=1.5 ./run.sh`.
* **A build error after updating**: `./run.sh --clean`.
