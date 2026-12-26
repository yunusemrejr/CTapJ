# @@{app.name}

@@{app.tagline}

@@if app.about
@@{app.about}

@@end
| | |
|---|---|
| Type | @@{kind.name} |
| Language | @@{lang.name} @@{lang.ver} |
@@if data
@@if db.server
| Storage | @@{db.name} @@{db.ver} |
@@else
| Storage | @@{db.name} |
@@end
@@end
@@if web || kind.cli
| Settings | `@@{cfg.file}` |
@@end
| Version | @@{app.version} |

## Start

You need @@{lang.needs}@@{?web && db.server: and a running database}.

```sh
./run.sh            # Linux and macOS
@@if target.win
run.bat             # Windows
@@end
```

@@if web && !local
Then open <http://127.0.0.1:@@{port}>.
@@if auth
**The first account you create becomes the administrator**, so sign up before you publish the site.
@@end
@@elif local
The app starts a small server that only this computer can reach and opens it in your browser.
Use "Install app" in the browser menu to give it its own window and icon.
@@elif term
@@if kind.cli
```sh
./run.sh --help
@@for c in cmds
@@if c.first
./run.sh @@{c.name} --help
@@end
@@end
```
@@else
Move with the arrow keys, run with Enter, go back with Esc, quit with `q`.
@@end
@@end

@@if cmds
## Abilities

| Name | What it does |
|---|---|
@@for c in cmds
| `@@{c.name}` | @@{c.help|line} |
@@end

They live in the core module as plain functions: text in, text out. Add your own there.

@@end
@@if data
## Data

@@if db.file
Records are stored as files in `data/`. Back up that folder and you have everything.
@@elif db.sqlite
Everything is in one file, `data/app.db`. The tables are defined in `database/schema.sql`.
@@else
Create the database, then load the tables:

@@if db.postgres
```sh
createdb @@{db.database}
psql @@{db.database} < database/schema.sql
```
@@elif db.my
```sh
mysql -u @@{db.user} -p -e "CREATE DATABASE @@{db.database} CHARACTER SET utf8mb4"
mysql -u @@{db.user} -p @@{db.database} < database/schema.sql
```
@@else
```sh
sqlcmd -Q "CREATE DATABASE @@{db.database}"
sqlcmd -d @@{db.database} -i database/schema.sql
```
@@end

Put the connection details in `@@{cfg.file}`. Give the password as `APP_DB_PASSWORD` in the environment, not in the file.
@@if db.odbc
The program talks to the database through ODBC. Install unixODBC and the @@{db.name} ODBC driver, and set `db_driver` to its name.
@@end
@@end

| Collection | Who can read | Who can add |
|---|---|---|
@@for c in collections
| @@{c.label} | @@{c.read} | @@{c.create} |
@@end

@@end
@@if web || kind.cli
## Settings

Every setting in `@@{cfg.file}` can be overridden from the environment: `port` becomes `APP_PORT`.

@@end
@@if opt.docker
## Docker

```sh
APP_DB_PASSWORD=change-me docker compose up --build
```

@@end
@@if native || lang.java
## Release builds

```sh
./build.sh          # results go to dist/
```

@@end
@@if opt.ci
`.github/workflows/build.yml` builds the project on GitHub for:
@@for t in targets
@@{t.name}@@{?!t.last:,}@@{?t.last:.}
@@end

@@end
## Licence

@@{app.license}, © @@{app.year} @@{app.author}

---
Made with CTapJ. Open `@@{app.slug}.ctapj` in CTapJ to change the design and generate again.
