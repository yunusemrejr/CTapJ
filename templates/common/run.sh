#!/bin/sh
# Starts @@{app.name|comment}. Installs or builds what is missing on the first run.
set -e
here=$(cd "$(dirname "$0")" && pwd)
@@if !term
cd "$here"
@@end

need() { command -v "$1" >/dev/null 2>&1 || { echo "Please install $2 first." >&2; exit 1; }; }
@@if lang.python
need python3 "Python @@{lang.ver} (or 3.11 and newer)"
@@if db.server
# Packages go into a private folder, never into the system
if [ ! -d "$here/.venv" ]; then
    python3 -m venv "$here/.venv"
    "$here/.venv/bin/pip" install --quiet -r "$here/requirements.txt"
fi
exec "$here/.venv/bin/python" "$here/main.py" "$@"
@@else
@@if gui
python3 -c "import tkinter" 2>/dev/null || { echo "Please install Tkinter first. On Ubuntu: sudo apt install python3-tk" >&2; exit 1; }
@@end
exec python3 "$here/main.py" "$@"
@@end
@@elif node
@@if lang.js
need node "Node.js @@{lang.ver}"
@@else
need node "Node.js 24"
@@end
@@if gui
if [ ! -d node_modules ]; then npm install; fi
exec npm start --silent
@@else
@@if db.server
if [ ! -d "$here/node_modules" ]; then (cd "$here" && npm install --silent); fi
@@end
@@if lang.ts
node -e 'const [a, b] = process.versions.node.split(".").map(Number); process.exit(a > 22 || (a === 22 && b >= 18) ? 0 : 1)' || { echo "Please update Node.js to version 24 or newer (it runs TypeScript directly)." >&2; exit 1; }
@@end
exec node "$here/src/main.@@{src}" "$@"
@@end
@@elif lang.go
need go "Go @@{lang.ver}"
bin="$here/build/@@{app.slug}"
if [ ! -x "$bin" ] || [ -n "$(find "$here" -name '*.go' -newer "$bin" -print -quit)" ]; then
    mkdir -p "$here/build"
@@if gui || db.sql
    if [ ! -f "$here/go.sum" ]; then (cd "$here" && go mod tidy); fi
@@end
    (cd "$here" && go build -trimpath -ldflags "-s -w" -o "$bin" .)
fi
exec "$bin" "$@"
@@elif lang.rust
need cargo "Rust (https://rustup.rs)"
(cd "$here" && cargo build --release --quiet)
exec "$here/target/release/@@{app.slug}" "$@"
@@elif lang.java
need javac "a JDK (version 17 or newer)"
@@if db.sql
# The JDBC driver is downloaded once from Maven Central
get() { [ -f "$here/lib/${1##*/}" ] || { need curl curl; mkdir -p "$here/lib"; curl -fsSL -o "$here/lib/${1##*/}" "https://repo1.maven.org/maven2/$1"; }; }
@@if db.sqlite
get org/xerial/sqlite-jdbc/3.50.3.0/sqlite-jdbc-3.50.3.0.jar
get org/slf4j/slf4j-api/2.0.17/slf4j-api-2.0.17.jar
@@elif db.postgres
get org/postgresql/postgresql/42.7.8/postgresql-42.7.8.jar
@@elif db.mysql
get com/mysql/mysql-connector-j/9.4.0/mysql-connector-j-9.4.0.jar
@@elif db.mariadb
get org/mariadb/jdbc/mariadb-java-client/3.5.6/mariadb-java-client-3.5.6.jar
@@elif db.mssql
get com/microsoft/sqlserver/mssql-jdbc/13.2.1.jre11/mssql-jdbc-13.2.1.jre11.jar
@@end
@@end
if [ ! -f "$here/out/app/Main.class" ] || [ -n "$(find "$here/src" -name '*.java' -newer "$here/out/app/Main.class" -print -quit)" ]; then
    rm -rf "$here/out"
    javac -encoding UTF-8 -d "$here/out" "$here"/src/app/*.java
fi
exec java -Dapp.root="$here" -cp "$here/out:$here/lib/*" app.Main "$@"
@@elif lang.php
need php "PHP @@{lang.ver}"
@@if web
exec php -d display_errors=0 "$here/src/serve.php" "$@"
@@else
exec php "$here/app.php" "$@"
@@end
@@else
need cmake CMake
if [ ! -f "$here/build/CMakeCache.txt" ]; then cmake -S "$here" -B "$here/build" -DCMAKE_BUILD_TYPE=Release >/dev/null; fi
cmake --build "$here/build" --config Release >"$here/build/build.log" 2>&1 || { cat "$here/build/build.log" >&2; exit 1; }
APP_ROOT="$here" exec "$here/build/@@{app.slug}" "$@"
@@end
