#!/usr/bin/env bash
# Build the instrument fit test: tests/cockpit/build_fit.sh OUT_BINARY
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${1:-$ROOT/build/cockpit-fit}"
SRC="$(ls "$ROOT"/src/*.c "$ROOT"/src/mods/*.c | grep -vE '/(main|cm_server|proc)\.c$') $(ls "$ROOT"/third_party/nuked-opl3/*.c 2>/dev/null || true)"
cc -O2 -std=gnu17 -DCOCKPIT_TEST -w -I"$ROOT/src" $(pkg-config --cflags sdl3) -o "$OUT" "$ROOT/tests/cockpit/fit.c" $SRC \
    $(pkg-config --libs sdl3) -lm
