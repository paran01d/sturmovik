#!/usr/bin/env bash
# In-flight regression: headless runs from the roster through a scripted flight to the debrief,
# checking how each flight ended (the "game: mission over" line) and the last front-end frame.
#   tests/game/run.sh            prints "name result" per case; exit 1 on a failure
# Cases: takeoff + Ctrl-Q in the air, dive into the ground (killed -> funeral -> roster), a hop
# that lands on the runway again (the runway hooks of src/collide.c), shift-C on the runway
# (seat + chute, ditched), the in-flight menu's END MISSION, F3 (map) from the cockpit (used to
# re-queue itself forever: the run is killed after 60 s), the cinematic mod's view (shift-F7) on
# the take-off: off by default (shift-F7 does nothing, as in the original); with --mod cinematic
# the flight ends as without it and the first landmark is the tower. The key_help mod (F12, on
# by default): the help shows over the frame, any key closes it, and the flight (its trace,
# line for line) is the same with --no-mod key_help, where F12 does nothing (the original).
# Every view / interface mod: the take-off's trace is the same with it on and off.
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BIN="${BIN:-$ROOT/build/cmake/sturmovik}"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
Z="0,0,0,0,0,0,0,0,0,0,0,0"
P="5,0,1,20,0,2,6,1,$Z,0,0,0,15"   # tools/frontend_regress.sh p-series: RECON 1991 at night
K9="Enter,Enter,Enter,Enter,Enter,Enter,Enter,Enter,Enter"
fail=0

run() { # name expect-regex flight-lines [extra keys]
    local name="$1" want="$2" flight="$3" keys="$K9${4:+,$4}"
    printf '%b' "$flight" > "$OUT/$name.txt"
    rm -f "$OUT/t.cfg"
    local log
    log=$(timeout -s KILL 60 "$BIN" --data "$ROOT/su25" --screen frontend --headless --cfg "$OUT/t.cfg" --picks "$P" \
        --keys "$keys" --flight "$OUT/$name.txt" --shot "$OUT/$name.ppm" ${MODS:-} 2>&1 | grep "mission over")
    if [[ "$log" =~ $want ]]; then echo "$name ok"; else echo "$name FAIL: $log"; fail=1; fi
}

run takeoff_ctrlq "status 6, dead 0, ejected 0" \
    "0 key 5\n430 stick 0 70\n470 stick 0 0\n650 key g\n800 key CtrlQ\n"
run crash "status 2, dead 2, ejected 0" \
    "0 key 5\n430 stick 0 70\n470 stick 0 0\n700 stick 0 -110\n2000 end\n" "Enter"
run hop_landing "status 1, dead 0, ejected 0" \
    "0 key 5\n430 stick 0 50\n460 stick 0 0\n470 key 1\n470 stick 0 -60\n500 stick 0 0\n700 stick 0 -30\n710 stick 0 0\n1000 key b\n1600 key CtrlQ\n"
run eject_runway "clock 1[0-9]s: status 1, dead 0, ejected 1" "400 key C\n5000 end\n"
run menu_end "frame [0-9]{2}, clock 1s: status 1, dead 0, ejected 0" "10 key Esc\n11 key Enter\n1000 end\n"
run f3_map_cockpit "frame 300, .*status 1, dead 0, ejected 0" "0 key 5\n100 key F3\n300 key CtrlQ\n"
MODS="--mod cinematic" run cinematic_takeoff "status 6, dead 0, ejected 0" \
    "0 key 5\n100 key sF7\n430 stick 0 70\n470 stick 0 0\n650 key g\n800 key CtrlQ\n"
cine() { SU_CINE_TRACE=1 timeout -s KILL 60 "$BIN" --data "$ROOT/su25" --screen frontend --headless --cfg "$OUT/t.cfg" \
    --picks "$P" --keys "$K9" --flight "$OUT/cinematic_takeoff.txt" "$@" 2>&1 | grep -m1 "^cine:"; }
c=$(cine --mod cinematic)
if [[ "$c" == "cine: tower at "* ]]; then echo "cinematic_tower ok"; else echo "cinematic_tower FAIL: $c"; fail=1; fi
c=$(cine)
if [[ -z "$c" ]]; then echo "cinematic_off ok"; else echo "cinematic_off FAIL (the mod is off by default): $c"; fail=1; fi

# key_help: F12 at frame 100, a shot of the frame while it waits, x closes it (x is a key the
# original ignores, so with the mod off neither key does anything)
printf '0 key 5\n100 key F12\n100 shot %s\n100 key x\n430 stick 0 70\n470 stick 0 0\n650 key g\n800 key CtrlQ\n' \
    "$OUT/help.ppm" > "$OUT/help.txt"
helpfly() { rm -f "$OUT/t.cfg"; SU_GAME_TRACE=1 timeout -s KILL 60 "$BIN" --data "$ROOT/su25" --screen frontend --headless \
    --cfg "$OUT/t.cfg" --picks "$P" --keys "$K9" --flight "$OUT/help.txt" --shot "$OUT/help_end.ppm" "$@" 2>&1 |
    grep -E "^trace:|mission over"; }
helpfly > "$OUT/help_on.log"; cp "$OUT/help.ppm" "$OUT/help_on.ppm"
helpfly --mod key_help > "$OUT/help_mod.log"; cp "$OUT/help.ppm" "$OUT/help_mod.ppm"
helpfly --no-mod key_help > "$OUT/help_off.log"; cp "$OUT/help.ppm" "$OUT/help_off.ppm"
n=$(grep -c "^trace:" "$OUT/help_on.log")
if [ "$n" -gt 10 ] && cmp -s "$OUT/help_on.log" "$OUT/help_off.log" && grep -q "status 6" "$OUT/help_on.log"; then
    echo "key_help_same_flight ok ($n trace lines)"
else echo "key_help_same_flight FAIL: the flight differs with the help on"; diff "$OUT/help_on.log" "$OUT/help_off.log" | head -4; fail=1; fi
if ! cmp -s "$OUT/help_on.ppm" "$OUT/help_off.ppm" && cmp -s "$OUT/help_on.ppm" "$OUT/help_mod.ppm"; then
    echo "key_help_shown ok (on by default and with --mod key_help; nothing with --no-mod key_help)"
else echo "key_help_shown FAIL: the F12 frame should differ with the mod off"; fail=1; fi
helpfly --mod cinematic > /dev/null; cp "$OUT/help.ppm" "$OUT/help_cine.ppm"
if ! cmp -s "$OUT/help_on.ppm" "$OUT/help_cine.ppm"; then echo "key_help_lists_mods ok (shift-F7 with --mod cinematic)"
else echo "key_help_lists_mods FAIL: the help does not change with --mod cinematic"; fail=1; fi
# view and interface mods never change the simulation: the take-off flight's trace is the same
# with the mod on and off (cinematic and key_help are checked above with their keys)
printf '0 key 5\n430 stick 0 70\n470 stick 0 0\n650 key g\n800 key CtrlQ\n' > "$OUT/same.txt"
same_flight() { # mod [extra args]
    local m="$1"; shift
    for s in on off; do
        rm -f "$OUT/t.cfg"
        local a="--mod"; [ $s = off ] && a="--no-mod"
        SU_GAME_TRACE=1 timeout -s KILL 60 "$BIN" --data "$ROOT/su25" --screen frontend --headless --cfg "$OUT/t.cfg" \
            --picks "$P" --keys "$K9" --flight "$OUT/same.txt" --shot "$OUT/same.ppm" $a "$m" "$@" 2>&1 |
            grep -E "^trace:|mission over" > "$OUT/same_$s.log"
    done
    if [ "$(grep -c '^trace:' "$OUT/same_on.log")" -gt 10 ] && grep -q "status 6" "$OUT/same_on.log" &&
       cmp -s "$OUT/same_on.log" "$OUT/same_off.log"; then echo "${m}_same_flight ok"
    else echo "${m}_same_flight FAIL: the flight differs with the mod on"; fail=1; fi
}
same_flight save_text
same_flight roster_first
RECOMPLAUNCHER_MODE=bigpicture same_flight couch_fullscreen
same_flight modern_display
[ -n "${KEEP_SHOTS:-}" ] && cp "$OUT"/help_cine.ppm "$KEEP_SHOTS"/
[ -n "${KEEP_SHOTS:-}" ] && cp "$OUT"/help_on.ppm "$OUT"/help_off.ppm "$KEEP_SHOTS"/
exit $fail
