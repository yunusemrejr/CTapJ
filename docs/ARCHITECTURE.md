# Architecture

For people who read or change the C code. Start with the headers: each one explains one module in a few lines, and the `.c` files only add detail.

## The big picture

```
              main.c  event loop
                 |
  app.c   header, steps, undo, open / save / generate
     |-- steps.c     Start, Stack, Abilities, Brand, Details, Ship
     |-- design.c    Design    ---> preview.c   draws the app, handles editing
     |-- codeview.c  Code      ---> editor.c    ---> syntax.c, check.c
     '-- dialog.c    file dialog
                 |
   ui.c   immediate-mode widgets            model.c    the Project
                 |                          catalog.c  everything one can choose
   gfx.c, font.c  shapes, text, images      gen.c      Project -> files -> ZIP
                 |                          tmpl.c     template engine
   platform_x11.c  window, input, clipboard
                 |
   base.c  strings, buffers, files    codecs: deflate.c, image.c, json.c
```

Dependencies point downwards only. `model`, `gen` and `tmpl` know nothing about windows, which is why CTapJ also works from the command line.

## Ideas worth knowing first

**One plain struct is the whole project.** `Project` in `model.h` has no pointers into the interface and no callbacks. The screens change its fields directly, the preview draws it, the generator reads it.

**Undo is a list of snapshots.** After input, `history_tick()` serialises the project to JSON (a few kilobytes) and compares a hash. If it differs, it is a new undo step. No screen has to know that undo exists. Pictures and code edits stay outside the snapshots; the code editor has its own log. When another project takes over the window, `app_take()` parks them next to the undo step, together with the file name, and `app_undo()` swaps them back. Code that changes them calls `app_changed()`.

**Immediate-mode interface.** There is no widget tree. Each frame calls `ui_button()`, `ui_text()` and so on in drawing order, and each call draws itself and returns what happened. State that must survive a frame (focus, animation, caret) is kept in `ui.c`, addressed by hashed ids.

**The frame arena.** `tf()` and `frame_alloc()` return memory that is valid until the next frame and is never freed by hand. Anything that lives longer is copied into a fixed array or a `Buf`.

**Regions make the preview editable.** While `preview.c` draws, every text registers its rectangle together with a `TextRef` ("item 2, part 1 of block 17"), and every block registers its area. Selecting, dragging, inline editing and `Tab` work on these lists. A new block type therefore needs a drawing function and nothing else.

**Layout twice, draw once.** `web_block()` runs a first time with `measuring` set to learn a block's height, then again to draw. Both passes share the code, so they cannot disagree.

**Edited files are overrides.** The project stores the full text of files the user changed. `gen_build()` generates everything, then replaces those files. The rest keeps following the design.

## Drawing

`gfx.c` writes pixels into memory; the X server only receives finished images (through shared memory when available). Shapes are filled from signed distances, paths and glyphs from exact area coverage, and finished glyphs and icons are cached. The canvas carries an offset and a scale, so interface code uses logical pixels on any display and the designer zooms by pushing one transform.

`font.c` reads TrueType outlines, kerning and composite glyphs. It draws the embedded fonts as well as every `.ttf` found on the system.

## The window

`platform_x11.c` is the only file that touches the operating system's display. It opens `libX11.so.6` with `dlopen()`, using the structure layouts in `xlib_abi.h`. `tests/abi_check.c` compares those layouts with the real headers. Porting CTapJ to another system means writing one file with the functions in `platform.h`.

The event loop sleeps in `poll()` until there is input, an animation, or a widget that asked to be woken (`ui_wake_in()`), such as a blinking caret.

## The code editor

One flat buffer, an index of line starts, and one byte of lexer state per line. A change re-indexes from the edited line onwards; drawing colours only visible lines. `change()` is the single place where text changes and the undo log is written.

`syntax.c` is table-driven: adding a language means one row in `SYN` and its file endings in `syn_for_path()`.

`check.c` prefers silence to false alarms. Its built-in rules report only what is almost certainly wrong, and they are tested against every file CTapJ generates. The *Check with* button writes the project to a private temporary folder and reads the messages of the installed compiler.

## Generating

`gen.c` turns the project into a tree of named values, walks `templates/manifest`, renders one template per line, and packs the result with the ZIP writer in `deflate.c`. See [Templates](TEMPLATES.md).

## The build

`run.sh` compiles `tools/pack.c`, which compresses `assets/` and `templates/` into one blob. `assets.c` embeds the blob with the assembler's `.incbin`. Then every source file is compiled on its own and linked. Object files are reused until a source or header changes.

## Testing

| Command | Checks |
|---|---|
| `./run.sh --test` | generates tools and servers in every installed language, starts them, and compares their behaviour |
| `./run.sh --test python go` | only these languages |
| `tests/test_*.py` | smaller tests with one subject each. `--test` without languages runs them too; a new file is picked up by its name |
| `./run.sh --debug` | runs CTapJ with address, leak and undefined-behaviour checks |
| `cc -fsyntax-only -Isrc tests/abi_check.c` | X11 structure layouts (needs `libx11-dev`) |
| `CTAPJ_LINT=1 build/ctapj --example 0 out` | reports unknown names in templates |

`.github/workflows/ci.yml` runs all of this for every pull request: both compilers with warnings as errors, every example and the window itself with sanitizers, and the generated apps.

## Style

C17, no external libraries, no global state outside `A` (application) and `ui` (interface) except file-local caches. Fixed-size text fields are always filled with `STR_SET`, which never cuts a UTF-8 character in half. A comment explains why, not what.
