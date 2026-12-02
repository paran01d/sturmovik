#!/usr/bin/env bash
# The security patches of the vendored CivetWeb (third_party/civetweb/README.vendor):
#   - taking the patches off again gives the files of release v1.16 (sha256), so "v1.16 + patches" is
#     what is in the tree
#   - crafted requests without a key under AddressSanitizer: the patched CivetWeb survives them, and
#     v1.16 without the patches does not (so the tests can see the bugs)
#   - the same kind of requests against the game's own editor server
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
HERE="$ROOT/tests/civetweb"
V="$ROOT/third_party/civetweb"
BIN="${BIN:-$ROOT/build/cmake/sturmovik}"
PYTHON3="$(command -v python3)"
OUT="$(mktemp -d)"
trap 'rm -rf "${OUT:?}"' EXIT
fail=0
ok() { echo "$1 ok${2:+ ($2)}"; }
bad() { echo "$1 FAIL: $2"; fail=1; }

mkdir -p "$OUT/old/src" "$OUT/new/src" "$OUT/www/dir"
n=$(printf ' %.0s' $(seq 250)) # (a folder name of spaces: three times as long in a web address)
d=""
for _ in $(seq 12); do d="$d/$n"; done
mkdir -p "$OUT/www$d"
echo hello > "$OUT/www/dir/a.txt"
cp "$V"/*.c "$V"/*.inl "$V"/*.h "$OUT/new/src/"
cp "$V"/*.c "$V"/*.inl "$V"/*.h "$OUT/old/src/"
r=0
for p in $(ls -r "$V"/patches/*.patch); do patch -s -R -F0 --binary -p1 -d "$OUT/old" < "$p" || r=1; done
if [ $r = 0 ] && (cd "$OUT/old/src" && sha256sum --quiet -c "$V/SHA256SUMS-v1.16"); then ok patches_reproduce "$(ls "$V"/patches/*.patch | wc -l) patches on v1.16"
else bad patches_reproduce "taking the patches off does not give v1.16"; fi

for k in old new; do
    cc -g -O1 -w -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fsanitize=address -fno-omit-frame-pointer -DNO_SSL -DNO_CGI -I"$OUT/$k/src" "$HERE/server.c" "$OUT/$k/src/civetweb.c" \
        -o "$OUT/server-$k" -lpthread -lm -ldl || { bad "build_$k" "does not compile"; exit 1; }
done
# attack KIND NAME: R = the answer, DEAD = 1 when the server crashed or hangs, WHY
attack() {
    local pid port
    mkfifo "$OUT/in"
    ASAN_OPTIONS=detect_leaks=0 "$OUT/server-$1" "$OUT/www" < "$OUT/in" > "$OUT/port" 2> "$OUT/err" &
    pid=$!
    exec 7> "$OUT/in"
    for _ in $(seq 50); do [ -s "$OUT/port" ] && break; sleep 0.1; done
    port=$(head -1 "$OUT/port")
    R=$("$PYTHON3" -I "$HERE/attack.py" "$port" "$2")
    exec 7>&-
    DEAD=1
    for _ in $(seq 60); do kill -0 $pid 2>/dev/null || { DEAD=0; break; }; sleep 0.1; done
    WHY="hangs"
    if [ $DEAD = 1 ]; then kill -KILL $pid; wait $pid 2>/dev/null
    else wait $pid || { DEAD=1; WHY=$(grep -m1 -oE "AddressSanitizer: [a-z-]+|[a-z ]*overflow[a-z ]*|Assertion.*" "$OUT/err"); }; fi
    [ -n "${KEEP_ERR:-}" ] && cp "$OUT/err" "$KEEP_ERR.$1.$2"
    rm -f "$OUT/in"
}
attack new plain
if [ $DEAD = 0 ] && [[ "$R" == answered* ]]; then ok plain_request; else bad plain_request "$R $WHY"; fi
for a in redirect form-nul form-part; do
    attack new $a
    if [ $DEAD = 0 ]; then ok "patched_$a" "$R"; else bad "patched_$a" "$WHY"; fi
    attack old $a
    if [ $DEAD = 1 ]; then ok "unpatched_$a" "v1.16: $WHY"; else bad "unpatched_$a" "v1.16 survives: the test sees nothing"; fi
done
for a in chunk-size chunk-and-length many-headers crlf; do
    attack new $a
    if [ $DEAD = 0 ]; then ok "patched_$a" "$R"; else bad "patched_$a" "$WHY"; fi
done

# the game's server (a native build; GAME_ASAN=1: built with AddressSanitizer)
if [[ "$BIN" != *wine* ]] && [ -f "$ROOT/su25/SU25.EXE" ]; then
    export XDG_CONFIG_HOME="$OUT/xdg" RECOMPLAUNCHER_DATA="$OUT/xdg/sturmovik" ASAN_OPTIONS=detect_leaks=0
    "$BIN" --data "$ROOT/su25" --headless --mission-editor --no-open > "$OUT/game.log" 2>&1 &
    pid=$!
    for _ in $(seq 100); do grep -q 'key=' "$OUT/game.log" && break; sleep 0.1; done
    port=$(grep -oE '127\.0\.0\.1:[0-9]+' "$OUT/game.log" | head -1 | cut -d: -f2)
    for a in redirect game game-docs form-nul form-part chunk-size chunk-and-length many-headers crlf; do
        r=$("$PYTHON3" -I "$HERE/attack.py" "$port" $a)
        if kill -0 $pid 2>/dev/null && [[ "$r" != *" 200 "* ]]; then ok "game_$a" "$r"; else bad "game_$a" "$r $(tail -3 "$OUT/game.log")"; fi
    done
    c=$(curl -s -m 10 -o /dev/null -w '%{http_code}' "http://127.0.0.1:$port/")
    [ "$c" = 200 ] && ok game_still_serves || bad game_still_serves "$c"
    kill -INT $pid
    for _ in $(seq 120); do kill -0 $pid 2>/dev/null || break; sleep 0.1; done
    if kill -0 $pid 2>/dev/null; then kill -KILL $pid; wait $pid 2>/dev/null; bad game_stops "had to be killed"
    else wait $pid && ok game_stops || bad game_stops "exit $?: $(grep -m1 Sanitizer "$OUT/game.log")"; fi
fi
exit $fail
