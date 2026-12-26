#!/bin/sh
# Release builds. Results go to dist/.
@@if lang.go && !gui
# Go compiles for every system from any system.
@@end
set -e
cd "$(dirname "$0")"
mkdir -p dist
@@if lang.go
@@if gui || db.sql
[ -f go.sum ] || go mod tidy
@@end
@@if gui
# The window toolkit uses the graphics libraries of the system, so this builds for the
# current machine. The GitHub workflow covers the other targets.
go build -trimpath -ldflags "-s -w" -o dist/@@{app.slug} .
@@else
build() { echo "building $1/$2"; CGO_ENABLED=0 GOOS=$1 GOARCH=$2 go build -trimpath -ldflags "-s -w" -o "dist/@@{app.slug}-$3" .; }
@@for t in targets
build @@{t.goos} @@{t.goarch} @@{t.id}@@{t.ext}
@@end
@@end
@@elif lang.rust
if [ -n "$1" ]; then
    rustup target add "$1"
    cargo build --release --target "$1"
    cp "target/$1/release/@@{app.slug}"* dist/
else
    cargo build --release
    cp target/release/@@{app.slug} dist/
fi
echo "Other targets: ./build.sh <target>, for example:"
@@for t in targets
echo "  @@{t.triple}   (@@{t.name})"
@@end
@@elif lang.java
rm -rf out && javac -encoding UTF-8 --release 17 -d out src/app/*.java
@@if web
cp -r public out/public
@@elif gui
cp icon.png out/ 2>/dev/null || true
@@end
jar --create --file dist/@@{app.slug}.jar --main-class app.Main -C out .
echo "dist/@@{app.slug}.jar runs on every system with Java 17 or newer: java -jar dist/@@{app.slug}.jar"
@@else
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
cp build/@@{app.slug} dist/
@@end
@@if web && !lang.java
cp -r public @@{cfg.file} dist/
@@if db.sql
cp -r database dist/
@@end
@@end
ls -lh dist
