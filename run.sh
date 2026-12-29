#!/bin/sh
# ============================================================================
#  CTapJ - Choose. Tap. Jump in.        a project by Yunus Emre Vurgun
#
#  Builds CTapJ when something changed, then opens it. Just run:
#
#      ./run.sh
#
#  Everything after the options is passed on to CTapJ, for example:
#      ./run.sh my-app.ctapj
#      ./run.sh --example 0 /tmp/site.zip lang=go
#
#  Options for this script (use one, before anything else):
#      --build-only   compile and stop
#      --debug        build with sanitizers and debug information, then open
#      --clean        delete build results, compile everything again, then open
#      --install      add CTapJ to your user account (~/.local) and app menu
#      --uninstall    remove it again
#      --test         generate and exercise real apps (needs python3)
#
#  CC and CFLAGS are respected:  CC=clang CFLAGS=-Werror ./run.sh --build-only
#
#  The only requirement is a C compiler. libX11, present on every desktop, is
#  loaded when CTapJ starts, so no -dev packages are needed.
# ============================================================================
set -eu
CALLER=$(pwd)
CDPATH='' cd -- "$(dirname -- "$0")"
ROOT=$(pwd)

say()  { printf '%s\n' "$*"; }
fail() { printf '%s\n' "$*" >&2; exit 1; }

# ---- options ----------------------------------------------------------------
MODE=open
case "${1:-}" in
    --build-only) MODE=build; shift ;;
    --debug)      MODE=debug; shift ;;
    --clean)      MODE=clean; shift ;;
    --install)    MODE=install; shift ;;
    --uninstall)  MODE=uninstall; shift ;;
    --test)       MODE=test; shift ;;
esac

BIN_DIR="$HOME/.local/bin"
MENU="$HOME/.local/share/applications/ctapj.desktop"
ICON="$HOME/.local/share/icons/hicolor/256x256/apps/ctapj.png"
if [ "$MODE" = uninstall ]; then
    rm -f "$BIN_DIR/ctapj" "$MENU" "$ICON"
    say "CTapJ was removed. Your projects and settings in ~/.local/share/ctapj were kept."
    exit 0
fi

# ---- compiler ---------------------------------------------------------------
CC=${CC:-}
if [ -z "$CC" ]; then
    for c in cc gcc clang; do
        if command -v "$c" >/dev/null 2>&1; then CC=$c; break; fi
    done
fi
if [ -z "$CC" ]; then
    say "CTapJ needs a C compiler and none was found. Install one with:"
    if   command -v apt-get >/dev/null 2>&1; then say "    sudo apt install build-essential"
    elif command -v dnf     >/dev/null 2>&1; then say "    sudo dnf install gcc"
    elif command -v pacman  >/dev/null 2>&1; then say "    sudo pacman -S gcc"
    elif command -v zypper  >/dev/null 2>&1; then say "    sudo zypper install gcc"
    elif command -v apk     >/dev/null 2>&1; then say "    sudo apk add build-base"
    else say "    your package manager (the package is usually called gcc or clang)"; fi
    exit 1
fi

# ---- build folder: next to the source, or in the cache when that is read-only ---
OUT="$ROOT/build"
if ! mkdir -p "$OUT" 2>/dev/null || [ ! -w "$OUT" ]; then OUT="${XDG_CACHE_HOME:-$HOME/.cache}/ctapj-build"; fi
if [ "$MODE" = debug ]; then OUT="$OUT/debug"; fi
if [ "$MODE" = clean ]; then rm -rf "$OUT/obj" "$OUT/ctapj" "$OUT/pack" "$OUT/assets.bin"; fi
mkdir -p "$OUT/obj"

STD=-std=gnu17
echo 'int main(void) { return 0; }' > "$OUT/obj/probe.c"
"$CC" $STD -o "$OUT/obj/probe" "$OUT/obj/probe.c" 2>/dev/null || STD=-std=gnu11
if [ "$MODE" = debug ]; then
    FLAGS="$STD -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra -Wno-format-truncation"; LINK="-fsanitize=address,undefined"
else
    FLAGS="$STD -O2 -ffunction-sections -fdata-sections -Wall -Wextra"; LINK="-Wl,--gc-sections -s"
fi
FLAGS="$FLAGS ${CFLAGS:-}"
# Objects made by another compiler or with other options are not reused
if [ "$(cat "$OUT/obj/made-with" 2>/dev/null)" != "$CC $FLAGS" ]; then
    rm -f "$OUT"/obj/*.o
    printf '%s\n' "$CC $FLAGS" > "$OUT/obj/made-with"
fi

# newer FILE THAN...  succeeds when FILE is missing or older than one of the others
stale() {
    target=$1; shift
    [ -e "$target" ] || return 0
    for dep in "$@"; do [ "$dep" -nt "$target" ] && return 0; done
    return 1
}
HEADERS=$(find src -name '*.h')
JOBS=$( (getconf _NPROCESSORS_ONLN || echo 2) 2>/dev/null )
STARTED=$(date +%s)

# ---- 1. the asset packer, 2. the asset blob ------------------------------------
if stale "$OUT/pack" tools/pack.c src/deflate.c src/base.c $HEADERS; then
    say "Building CTapJ with $CC. This takes a few seconds the first time."
    "$CC" $STD -O2 -o "$OUT/pack" tools/pack.c src/deflate.c src/base.c -lm
fi
if [ ! -e "$OUT/assets.bin" ] || [ "$OUT/pack" -nt "$OUT/assets.bin" ] || [ -n "$(find assets templates -newer "$OUT/assets.bin" -print | head -n 1)" ]; then
    "$OUT/pack" "$OUT/assets.bin" assets templates
    rm -f "$OUT/obj/assets.o"
fi

# ---- 3. the sources, several at a time -------------------------------------------
running=0
for src in src/*.c; do
    obj="$OUT/obj/$(basename "$src" .c).o"
    if stale "$obj" "$src" $HEADERS; then
        rm -f "$obj"
        "$CC" $FLAGS -DCTAPJ_BLOB="\"$OUT/assets.bin\"" -c "$src" -o "$obj" &
        running=$((running + 1))
        if [ "$running" -ge "$JOBS" ]; then wait; running=0; fi
    fi
done
wait
for src in src/*.c; do
    [ -e "$OUT/obj/$(basename "$src" .c).o" ] || fail "Compiling $src failed. The messages above say why."
done

# ---- 4. link -------------------------------------------------------------------------
if [ ! -e "$OUT/ctapj" ] || [ -n "$(find "$OUT/obj" -name '*.o' -newer "$OUT/ctapj" -print | head -n 1)" ]; then     # also when linking failed the last time
    objects=$(for src in src/*.c; do printf '%s/obj/%s.o\n' "$OUT" "$(basename "$src" .c)"; done)
    ( IFS='
'; "$CC" $(printf '%s\n' $LINK ${CFLAGS:-} | tr ' ' '\n') -o "$OUT/ctapj" $objects -lm -ldl )
    say "Ready: $(du -k "$OUT/ctapj" | cut -f1) KB, built in $(( $(date +%s) - STARTED )) s."
fi

# ---- 5. what was asked for -------------------------------------------------------------
case "$MODE" in
    build) exit 0 ;;
    test)
        command -v python3 >/dev/null 2>&1 || fail "The tests need python3."
        CTAPJ="$OUT/ctapj"; export CTAPJ
        failed=0
        python3 tests/generated.py "$@" || failed=1
        if [ $# -eq 0 ]; then                                             # everything: the smaller tests as well
            for t in tests/test_*.py; do
                [ ! -e "$t" ] || python3 "$t" || failed=1
            done
        fi
        exit $failed ;;
    install)
        mkdir -p "$BIN_DIR" "$(dirname "$MENU")" "$(dirname "$ICON")"
        cp "$OUT/ctapj" "$BIN_DIR/ctapj"
        "$OUT/ctapj" --icon "$ICON"
        printf '%s\n' '[Desktop Entry]' 'Type=Application' 'Name=CTapJ' 'Comment=Choose. Tap. Jump in. The app maker.' \
            "Exec=\"$BIN_DIR/ctapj\" %f" 'Icon=ctapj' 'Categories=Development;' 'StartupWMClass=ctapj' > "$MENU"
        say "Installed. Start CTapJ from your application menu, or type: $BIN_DIR/ctapj"
        exit 0 ;;
esac
cd -- "$CALLER"                                                              # file names on the command line are relative to here
exec "$OUT/ctapj" "$@"
