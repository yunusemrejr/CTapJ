# Templates

Everything CTapJ generates comes from the text files in `templates/`. They are ordinary source files with a few markers, so you can read them like the finished code.

## Change a template without rebuilding

Copy the file to `~/.local/share/ctapj/templates/`, keeping its folder, and edit the copy. It is used the next time files are generated:

```sh
mkdir -p ~/.local/share/ctapj/templates/web
cp templates/web/style.css ~/.local/share/ctapj/templates/web/
```

This works for `manifest` too, which is how you add files of your own to every project.

## Markers

```
@@{app.name}                 insert a value
@@{app.name|snake|json}      pass it through filters
@@{?f.required: required}    insert the text after the colon when the test is true
@@{?!f.last:, }              ! negates, handy for separators

@@if db.sql && !auth         a block of lines; also @@elif and @@else
@@end
@@for f in c.fields          repeat for each entry of a list
@@end
@@include web/head.html      insert another template
@@# a note                   not copied to the output
```

Lines that hold only a directive disappear from the output. Tests know `!`, `&&`, `||`, parentheses, `==` and `!=` with a quoted word: `@@if b.type == 'hero'`. Inside a loop, `f.first`, `f.last` and `f.n` (counting from 1) are available.

| Filter | Result |
|---|---|
| `snake`, `slug`, `pascal`, `camel` | `my_app`, `my-app`, `MyApp`, `myApp` |
| `upper`, `lower` | letter case |
| `html` | safe inside HTML text and attributes |
| `json` | safe inside a "double-quoted" string |
| `sq` | safe inside a 'single-quoted' string |
| `dollar` | also escapes `$`, for PHP and shell strings |
| `br` | line breaks become `<br>` |
| `line` | a single line of plain text |
| `comment` | a single line that cannot end the comment it stands in, in any language |

Always filter text that a user typed. `html` and `json` are the ones you need most, and `comment` for anything inside a comment or docstring.

## The manifest

`templates/manifest` lists every file of a generated project:

```
output path <- template [for x in list] [when test] [exec]

public/@@{p.slug}.html   <- web/page.html for p in pages when web
run.sh                   <- common/run.sh exec
```

## Values

### The app

| Value | |
|---|---|
| `app.name`, `app.tagline`, `app.about`, `app.author`, `app.email`, `app.website` | as entered |
| `app.version`, `app.license`, `app.id`, `app.year` | |
| `app.semver`, `app.version_numbers` | the version as `1.0.0-beta` for package files, or only its three numbers |
| `app.slug`, `app.pkg`, `app.class` | the name as a file name, package name, class name |
| `brand.primary`, `.accent`, `.bg`, `.fg`, `.surface`, `.line`, `.muted`, `.on_primary`, `.on_accent` | colours as `#rrggbb` |
| `brand.primary_hex` and so on | without the `#` |
| `brand.primary_rgb`, `brand.accent_rgb`, `brand.on_primary_rgb` | `r;g;b`, for terminals |
| `brand.radius`, `brand.dark` | corner radius, dark background |
| `brand.font_head`, `brand.font_body`, `brand.stack_head`, `brand.stack_body`, `brand.font_url` | font names, CSS stacks, web font address |

### Choices

| Value | |
|---|---|
| `kind.web`, `kind.gui`, `kind.multi`, `kind.tui`, `kind.cli` | the kind of app |
| `web` | web or multi-platform |
| `gui`, `term`, `local` | desktop; terminal or command line; multi-platform |
| `lang.python` ... `lang.cpp`, `node` | the language; `node` is JavaScript or TypeScript |
| `lang.name`, `lang.ver`, `lang.needs`, `src` | name, version, requirements, `js` or `ts` |
| `db.file`, `db.sqlite`, `db.postgres`, `db.mysql`, `db.mariadb`, `db.mssql` | the database |
| `db.sql`, `db.server`, `db.my`, `db.odbc` | any SQL; needs a server; MySQL family; used through ODBC |
| `db.name`, `db.ver`, `db.host`, `db.port`, `db.user`, `db.database` | connection |
| `cfg.json` ... `cfg.env`, `cfg.file` | settings format and file name |
| `target.linux`, `target.mac`, `target.win`, `target.linux_arm64` ... | systems |
| `opt.docker`, `opt.ci`, `opt.webfonts`, `opt.launcher` | extras |
| `auth`, `admin`, `data`, `tools` | accounts, admin panel, stores records, has abilities |
| `use.<ability>`, `need.<helper>` | the ability, or a helper it relies on, is part of the app |
| `need.params` | at least one command takes values |

### Lists

| List | Entries |
|---|---|
| `pages` | `title`, `slug`, `url`, `nav`, `home`, `blocks` |
| `auth_pages` | the login and signup pages, when the app has accounts but the design does not contain them |
| `blocks` | `type`, `title`, `text`, `button`, `link`, `items` (`a`, `b`, `c`), `tone`, `center`, `image`, `coll`, `params`; for desktop widgets also `x`, `y`, `w`, `h`, `right`, `bottom`, `gw`, `gh`, `name`, `bind`, `action`, `arg` |
| `collections` | `name`, `label`, `read`, `create`, `parent`, `children`, `fields` |
| `fields` | `name`, `label`, `type`, `sql`, `input`, `required`, `is_text`, `is_number`, `is_bool` |
| `cmds` | `id`, `name`, `title`, `help`, `group`, `params`, `local`, `custom`, `template` |
| `params` | `name`, `label`, `type`, `default`, `choices` |
| `targets` | `id`, `goos`, `goarch`, `triple`, `runner`, `ext` |

Find mistakes with `CTAPJ_LINT=1 build/ctapj --example 0 /tmp/out lang=go`: unknown names are printed with their template.

## Add an ability

1. Add a row to `ABILITIES` in `src/catalog.c`. Parameters are `name|Label|type|default`, with the type `text`, `long`, `file`, `dir`, `yesno` or `choice:a,b,c`.
2. In the core template of each language (`python/core.py`, `js/core`, `go/core.go` and so on), add a function inside `@@if use.your_ability`. It receives the parameters as text and returns text; errors are raised with a message for people.
3. Add a check to `tests/generated.py` and run `./run.sh --test`.

The interface, the forms, the command line and the help texts follow from the table.

## Add a language version

Versions are the lists in `LANGS` and `DBS` in `src/catalog.c`. The first one is the default.
