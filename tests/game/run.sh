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
# Every view / interface mod: the take-off's trace is the same with it on and off. The warp mod: J
# flies to 1 km short of the waypoint with the clock running; off, J does nothing.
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
# warp (a gameplay mod): J after the take-off flies to the current waypoint (FACTORY), the game
# clock running for the leg, and stops 1 km (3281 ft) short; on the runway it does nothing; off
# (the default), J does nothing and the flight is the original's
warpfly() { # flight-lines [args]
    printf '%b' "$1" > "$OUT/warp.txt"; shift; rm -f "$OUT/t.cfg"
    SU_GAME_TRACE=1 timeout -s KILL 60 "$BIN" --data "$ROOT/su25" --screen frontend --headless --cfg "$OUT/t.cfg" \
        --picks "$P" --keys "$K9" --flight "$OUT/warp.txt" "$@" 2>&1 | grep -E "^warp:|^trace:|mission over"
}
TAKEOFF='0 key 5\n430 stick 0 70\n470 stick 0 0\n650 key g\n'
warpfly "${TAKEOFF}700 key j\n800 key CtrlQ\n" --mod warp > "$OUT/warp_on.log"
w=$(grep -m1 "^warp:" "$OUT/warp_on.log")
if [[ "$w" =~ "'FACTORY': WARP: 1 KM TO WAYPOINT after "([0-9]+)\.[0-9]+"s of game time, "([0-9]+)" ft to go" ]] &&
   [ "${BASH_REMATCH[1]}" -gt 60 ] && [ "${BASH_REMATCH[2]}" -ge 3200 ] && [ "${BASH_REMATCH[2]}" -le 3300 ] &&
   grep -q "^trace: f 725 t [0-9]\{3\}\..* st 6 dead 0" "$OUT/warp_on.log"; then echo "warp_factory ok ($w)"
else echo "warp_factory FAIL: $w"; fail=1; fi
w=$(warpfly "0 key 5\n100 key j\n200 key CtrlQ\n" --mod warp | grep -m1 "^warp:")
if [[ "$w" == *"AIRBORNE ONLY after 0.00s"* ]]; then echo "warp_ground ok"; else echo "warp_ground FAIL: $w"; fail=1; fi
warpfly "${TAKEOFF}700 key j\n800 key CtrlQ\n" > "$OUT/warp_off.log"
warpfly "${TAKEOFF}800 key CtrlQ\n" > "$OUT/warp_none.log"
if [ "$(grep -c '^trace:' "$OUT/warp_off.log")" -gt 10 ] && ! grep -q "^warp:" "$OUT/warp_off.log" &&
   cmp -s "$OUT/warp_off.log" "$OUT/warp_none.log"; then echo "warp_off ok"
else echo "warp_off FAIL: J changed the flight with the mod off"; fail=1; fi
# the mouse (src/mouse.c): saved as control 3 / 4 it moves the stick and its buttons send Space /
# Enter; with the keyboard (2) it does nothing. stick = pointer - 110, clamped to -110..111
cat > "$OUT/mouse_unit.c" <<'EOC'
#include <assert.h>
#include "mouse.h"
int main(void)
{
    mouse_stick m;
    mouse_stick_init(&m, 0);
    mouse_stick_move(&m, 1, 0, 100); assert(mouse_stick_x(&m) == 1);                /* slow: 1 count a pixel */
    mouse_stick_move(&m, 0, 3, 100); assert(mouse_stick_y(&m) == 2);                /* 12 counts = 8 pixels */
    mouse_stick_init(&m, 0); mouse_stick_move(&m, 10, 0, 10); assert(mouse_stick_x(&m) == 20); /* fast: doubled */
    mouse_stick_init(&m, 1); mouse_stick_move(&m, 10, 0, 10); assert(mouse_stick_x(&m) == 10); /* hi-res: half */
    mouse_stick_move(&m, 5000, -5000, 10); assert(mouse_stick_x(&m) == 111 && mouse_stick_y(&m) == -110);
    mouse_stick_set(&m, 0, -40); assert(mouse_stick_x(&m) == 0 && mouse_stick_y(&m) == -40);
    mouse_stick_press(&m, 1, 1);
    assert(mouse_stick_key(&m) == 0x20 && mouse_stick_key(&m) == 0x0d && !mouse_stick_key(&m));
    return 0;
}
EOC
if "${CC:-cc}" -std=c17 -I"$ROOT/src" "$OUT/mouse_unit.c" "$ROOT/src/mouse.c" -o "$OUT/mouse_unit" && "$OUT/mouse_unit"; then echo "mouse_rules ok"
else echo "mouse_rules FAIL"; fail=1; fi
printf '0 key 5\n5 end\n' > "$OUT/mb.txt"; rm -f "$OUT/mouse_base.cfg"
timeout -s KILL 60 "$BIN" --data "$ROOT/su25" --screen frontend --headless --cfg "$OUT/mouse_base.cfg" --picks "$P" \
    --keys "$K9" --flight "$OUT/mb.txt" >/dev/null 2>&1
mousefly() { # control flight-lines: the trace (the saved file stays in mouse.cfg)
    cp "$OUT/mouse_base.cfg" "$OUT/mouse.cfg"
    printf "\\x0$1" | dd of="$OUT/mouse.cfg" bs=1 seek=2 conv=notrunc status=none
    printf '%b' "$2" > "$OUT/mouse.txt"
    SU_GAME_TRACE=1 timeout -s KILL 60 "$BIN" --data "$ROOT/su25" --screen frontend --headless --cfg "$OUT/mouse.cfg" \
        --mod roster_first --picks "$P" --keys "$K9" --flight "$OUT/mouse.txt" 2>&1 | grep -E "^trace:|mission over"
}
check() { if [ "$2" = 0 ]; then echo "$1 ok"; else echo "$1 FAIL"; fail=1; fi; }
# 52 fast counts = 104, at 12 counts for 8 pixels = stick 69; hi-res needs twice as many
mousefly 3 '0 key 5\n430 mouse 0 52\n470 mouse 0 -52\n650 key g\n800 key CtrlQ\n' > "$OUT/m3.log"
mousefly 2 '0 key 5\n430 stick 0 69\n470 stick 0 0\n650 key g\n800 key CtrlQ\n' > "$OUT/k2.log"
mousefly 2 '0 key 5\n430 mouse 0 52\n470 mouse 0 -52\n650 key g\n800 key CtrlQ\n' > "$OUT/k2m.log"
mousefly 4 '0 key 5\n430 mouse 0 104\n470 mouse 0 -104\n650 key g\n800 key CtrlQ\n' > "$OUT/m4.log"
[ -s "$OUT/m3.log" ] && cmp -s "$OUT/m3.log" "$OUT/k2.log"; check mouse_flies $?
[ -s "$OUT/m4.log" ] && cmp -s "$OUT/m4.log" "$OUT/k2.log"; check mouse_hires $?
mousefly 2 '0 key 5\n650 key g\n800 key CtrlQ\n' > "$OUT/k2n.log"
[ -s "$OUT/k2n.log" ] && cmp -s "$OUT/k2m.log" "$OUT/k2n.log"; check mouse_off_with_keyboard $?
# choosing a mouse in the in-flight menu (CONTROL, third title) takes effect: the flight is that of
# a pilot who had it from the start
for n in 3 4; do
    down='24 key Down\n'; [ $n = 4 ] && down="$down"'25 key Down\n'
    menu='20 key Esc\n21 key Right\n22 key Right\n23 key Down\n'"$down"'30 key Enter\n'
    cnt=52; [ $n = 4 ] && cnt=104
    rest="0 key 5\n$menu"'430 mouse 0 '$cnt'\n470 mouse 0 -'$cnt'\n650 key g\n800 key CtrlQ\n'
    mousefly 2 "$rest" > "$OUT/menu.log"
    mousefly $n "$rest" > "$OUT/menu_ref.log"
    [ -s "$OUT/menu.log" ] && grep -q "status 6" "$OUT/menu.log" && cmp -s "$OUT/menu.log" "$OUT/menu_ref.log" &&
        ! cmp -s "$OUT/menu.log" "$OUT/k2n.log"; check mouse_menu_$n $?
done
# left = Space = fire, right = Enter = next target: the same flight as with the keys
mousefly 3 '0 key 5\n430 mouse 0 52\n470 mouse 0 -52\n600 click 1 0\n620 click 0 1\n800 key CtrlQ\n' > "$OUT/mb.log"
mousefly 2 '0 key 5\n430 stick 0 69\n470 stick 0 0\n600 key Space\n620 key Enter\n800 key CtrlQ\n' > "$OUT/kb.log"
[ -s "$OUT/mb.log" ] && cmp -s "$OUT/mb.log" "$OUT/kb.log"; check mouse_buttons $?
[ -n "${KEEP_SHOTS:-}" ] && cp "$OUT"/help_cine.ppm "$KEEP_SHOTS"/
[ -n "${KEEP_SHOTS:-}" ] && cp "$OUT"/help_on.ppm "$OUT"/help_off.ppm "$KEEP_SHOTS"/
exit $fail
