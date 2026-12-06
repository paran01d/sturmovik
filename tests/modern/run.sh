#!/usr/bin/env bash
# Modern display (src/render_hd.c, src/modern.c): headless runs with the opt-in flags.
#   tests/modern/run.sh        prints "name ok|FAIL ..." per check; exit 1 on a failure
# Checks:
#   default      no flags and --classic give the same 320x200 frames (the original path; the other
#                suites check those frames against the original pixel for pixel)
#   size         --res 3 --aspect 16:9 shots are 1278x600; --res 2 (4:3) 640x400
#   panel        in a modern cockpit frame the instrument panel (2D layer) is the 1x frame scaled
#                up exactly, centred on the wide canvas; the 3D view has new detail (not a plain
#                upscale of the 1x picture)
#   sim          the simulation is untouched: the same flights (take-off with explosions of 30
#                missile hits, the ARTIL cannon strike) log the same positions, hits, damage, kills
#                and score with and without the modern flags (the explosions' random debris is
#                replayed, not redrawn from the game's RNG)
#   far          --view-dist 4 draws more objects than 1x from the same viewpoint
#   glide        aircraft beyond the original's range move only when they think (every 2-4 s, hops
#                of 600+ ft): drawn, they glide (no frame step over 60 ft) at most a think behind
#   interp       --interp-alpha 0 / 0.5 / 1 give three different pictures of a moving scene
#   mod          the modern_display mod: off by default, so without display options the frames are
#                320x200; a display option switches it on for the run (--res 2: 640x400), --no-mod
#                beats that; --mod modern_display alone or [mods] modern_display = on use the
#                --modern preset; --classic switches it off; F11 (its key) goes back to 320x200 in
#                flight with the flight unchanged, and does nothing with the mod off; --window works
#                without it. Interactive (a private Xvfb, no sound): modern.cfg is read only with
#                the mod on
#   couch        the couch_fullscreen mod: RECOMPLAUNCHER_MODE=bigpicture, SteamGamepadUI=1 and
#                GAMESCOPE_WAYLAND_DISPLAY ask for full screen only with --mod couch_fullscreen;
#                --fullscreen works without it (SU_WINDOW_TRACE prints the window request)
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tests/pyenv.sh"
BIN="${BIN:-$ROOT/build/cmake/sturmovik}"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
D="$ROOT/su25"
Z="0,0,0,0,0,0,0,0,0,0,0,0"
P_DAY="0,0,1,20,0,2,6,1,$Z,0,0,0,15"  # RECON 1991, day (tests/render)
P="5,0,1,20,0,2,6,1,$Z,0,0,0,15"      # p-series: RECON 1991 at night
K9="Enter,Enter,Enter,Enter,Enter,Enter,Enter,Enter,Enter"
fail=0
ok() { echo "$1 ok"; }
bad() { echo "$1 FAIL: $2"; fail=1; }

fly() { # dir picks keys flight [flags...]: run, shots into dir, log to dir/log
    local dir="$1" picks="$2" keys="$3" flight="$4"; shift 4
    mkdir -p "$dir"; rm -f "$dir/t.cfg"
    sed "s#@#$dir/#" "$flight" > "$dir/flight.txt"
    SU_WPN_TRACE=1 "$BIN" --data "$D" --screen frontend --headless --cfg "$dir/t.cfg" --picks "$picks" \
        --keys "$keys" --flight "$dir/flight.txt" --shot "$dir/end.ppm" "$@" > "$dir/log" 2>&1
}
size() { head -c 20 "$1" | sed -n 2p; }

# a take-off in the cockpit, then the chase view
cat > "$OUT/takeoff.txt" <<'EOF'
0 key 5
300 shot @roll300.ppm
430 stick 0 70
460 stick 0 0
540 shot @climb540.ppm
650 key g
700 shot @cockpit700.ppm
701 key F5
704 shot @chase704.ppm
705 end
EOF
fly "$OUT/a" "$P_DAY" "$K9" "$OUT/takeoff.txt"
fly "$OUT/b" "$P_DAY" "$K9" "$OUT/takeoff.txt" --classic
d=0
for f in roll300 climb540 cockpit700 chase704; do cmp -s "$OUT/a/$f.ppm" "$OUT/b/$f.ppm" || d=1; done
[ $d = 0 ] && [ "$(size "$OUT/a/climb540.ppm")" = "320 200" ] && ok default || bad default "--classic differs"

fly "$OUT/m" "$P_DAY" "$K9" "$OUT/takeoff.txt" --res 3 --aspect 16:9 --view-dist 2
fly "$OUT/r2" "$P_DAY" "$K9" "$OUT/takeoff.txt" --res 2
if [ "$(size "$OUT/m/cockpit700.ppm")" = "1278 600" ] && [ "$(size "$OUT/r2/cockpit700.ppm")" = "640 400" ]; then ok size
else bad size "$(size "$OUT/m/cockpit700.ppm") / $(size "$OUT/r2/cockpit700.ppm")"; fi

r=$("$PY" - "$OUT/a/cockpit700.ppm" "$OUT/m/cockpit700.ppm" <<'EOF'
import sys
def ppm(p):
    d = open(p, 'rb').read().split(b'\n', 3)
    w, h = map(int, d[1].split()); return w, h, d[3]
w1, h1, a = ppm(sys.argv[1]); W, H, b = ppm(sys.argv[2])
s = H // h1; ox = (W // s - w1) // 2
px = lambda buf, w, x, y: buf[3 * (y * w + x):3 * (y * w + x) + 3]
# rows 131.. are the panel: every hi-res pixel of the block is the 1x pixel
bad = sum(1 for y in range(131 * s, H) for x in range(0, w1 * s, 2)
          if px(b, W, ox * s + x, y) != px(a, w1, x // s, y // s))
# the 3D view: hi-res pixels inside a block that differ from their block's corner
fine = sum(1 for y in range(0, 131 * s) for x in range(W) if y % s and x % s and px(b, W, x, y) != px(b, W, x - x % s, y - y % s))
print(bad, fine)
EOF
)
set -- $r
[ "${1:-1}" = 0 ] && [ "${2:-0}" -gt 200 ] && ok panel || bad panel "panel mismatches ${1:-?}, fine 3D pixels ${2:-?}"

# the simulation with and without the modern display
sim() { grep -E "^(wpn|game|debrief):" "$1/log" | sed "s#$1/##"; }
awk 'BEGIN { for (i = 0; i < 30; i++) printf "%d launch 24 1302\n", 20 + 40 * i; print "600 shot @hit600.ppm"; print "1300 key CtrlQ" }' > "$OUT/hits.txt"
fly "$OUT/h0" "$P" "$K9" "$OUT/hits.txt"
fly "$OUT/h1" "$P" "$K9" "$OUT/hits.txt" --res 4 --aspect 21:9 --view-dist 4
KS="Enter,Enter,Enter,Enter,Down,Down,Down,Enter,Enter,Enter,Enter,Enter,Enter"
awk 'BEGIN {
    n = split("101450,60725 101706,60981 101194,60981 101002,60341 101898,60341", s, " "); f = 2
    for (i = 1; i <= n; i++) {
        split(s[i], p, ","); printf "%d place %d %d 0\n", f, p[1] - 238933, p[2] - 100 - 33048; f += 3
        for (k = 0; k < 25; k++) { printf "%d key Space\n", f; f += 3 }
    }
    printf "%d key CtrlQ\n", f + 5 }' > "$OUT/strike.txt"
fly "$OUT/s0" "$P" "$KS" "$OUT/strike.txt"
fly "$OUT/s1" "$P" "$KS" "$OUT/strike.txt" --modern --interp-alpha 0.5
if [ "$(sim "$OUT/h0" | grep -c 'player hit')" = 30 ] && diff <(sim "$OUT/h0") <(sim "$OUT/h1") >/dev/null &&
   diff <(sim "$OUT/s0") <(sim "$OUT/s1") >/dev/null && grep -q "kills" "$OUT/s1/log"; then ok sim
else bad sim "logs differ: $(diff <(sim "$OUT/h0") <(sim "$OUT/h1") | head -2) $(diff <(sim "$OUT/s0") <(sim "$OUT/s1") | head -2)"; fi

# far: the same viewpoint, 1x and 4x view distance
far() { RHD_DEBUG=1 "$BIN" --view --data "$D" --mission recon.s --cam free --pos 200000,3000,30000 --hpr 0,2800,0 \
    --headless --shot "$OUT/far$1.ppm" --res 2 --aspect 16:9 --view-dist "$1" 2>&1 | sed -n 's/^rhd: .*: \([0-9]*\) objects.*/\1/p'; }
n1=$(far 1); n4=$(far 4)
[ -n "$n1" ] && [ -n "$n4" ] && [ "$n4" -gt $((n1 * 3)) ] && ok "far ($n1 -> $n4 objects)" || bad far "$n1 -> $n4 objects"

# interp: the take-off roll at three alphas between frames 299 and 300
for a in 0 0.5 1; do fly "$OUT/i$a" "$P_DAY" "$K9" "$OUT/takeoff.txt" --res 2 --interp-alpha $a; done
if ! cmp -s "$OUT/i0/roll300.ppm" "$OUT/i0.5/roll300.ppm" && ! cmp -s "$OUT/i0.5/roll300.ppm" "$OUT/i1/roll300.ppm" &&
   ! cmp -s "$OUT/i0/roll300.ppm" "$OUT/i1/roll300.ppm" && cmp -s "$OUT/i1/roll300.ppm" "$OUT/r2/roll300.ppm"; then ok interp
else bad interp "alpha frames not distinct (or alpha 1 != no interpolation)"; fi

# mod: the modern_display mod
printf '0 key 5\n540 shot @a540.ppm\n600 key F11\n700 shot @b700.ppm\n705 end\n' > "$OUT/f11.txt"
printf '[mods]\nmodern_display = on\n' > "$OUT/md.ini"
mshot() { fly "$OUT/$1" "$P_DAY" "$K9" "$OUT/f11.txt" "${@:2}"; echo "$(size "$OUT/$1/a540.ppm")/$(size "$OUT/$1/b700.ppm")"; }
mc() { [ "$2" = "$3" ] && ok "mod $1" || bad "mod $1" "shots $3, want $2"; }
mc off_default   "320 200/320 200" "$(mshot md0)"
mc res2_on       "640 400/320 200" "$(mshot md1 --res 2)"
mc res2_no_mod   "320 200/320 200" "$(mshot md2 --res 2 --no-mod modern_display)"
mc res1_no_ask   "320 200/320 200" "$(mshot md3 --res 1 --aspect 4:3 --view-dist 1 --no-interp)"
w=$(mshot md4 --mod modern_display); [ "${w%%/*}" != "320 200" ] && [ "${w#*/}" = "320 200" ] && ok "mod alone_preset ($w)" || bad "mod alone_preset" "$w"
w=$(mshot md5 --settings "$OUT/md.ini"); [ "${w%%/*}" != "320 200" ] && ok "mod settings_on ($w)" || bad "mod settings_on" "$w"
mc classic_off   "320 200/320 200" "$(mshot md6 --settings "$OUT/md.ini" --classic)"
pos() { grep -E "mission over" "$1/log"; }
[ -n "$(pos "$OUT/md0")" ] && [ "$(pos "$OUT/md0")" = "$(pos "$OUT/md1")" ] && [ "$(pos "$OUT/md0")" = "$(pos "$OUT/md4")" ] &&
    ok "mod same_flight (F11 and the modern display change nothing in the game)" || bad "mod same_flight" "$(pos "$OUT/md0") / $(pos "$OUT/md1")"
cmp -s "$OUT/md0/b700.ppm" "$OUT/md1/b700.ppm" && ok "mod f11_original (after F11 the frame is the original's)" ||
    bad "mod f11_original" "the frame after F11 differs from the original"
w=$(SU_WINDOW_TRACE=1 "$BIN" --data "$D" --screen roster --headless --keys "" --shot "$OUT/w.ppm" --window 800x600 --original 2>&1 |
    sed -n 's/^window: //p')
[ "$w" = "800x600, fullscreen 0" ] && ok "mod window_core" || bad "mod window_core" "$w"
# interactive: modern.cfg read only with the mod on (the window request follows its aspect)
XLOG="$OUT/xvfb.log"; exec 5>"$OUT/xvfb.display"
Xvfb -displayfd 5 -screen 0 1280x800x24 -nolisten tcp >"$XLOG" 2>&1 & XPID=$!
trap 'kill $XPID 2>/dev/null; rm -rf "$OUT"' EXIT
for _ in $(seq 50); do [ -s "$OUT/xvfb.display" ] && break; sleep 0.1; done
XD=":$(head -1 "$OUT/xvfb.display")"
xrun() { # cfgdir [args]: an interactive start (killed after 4 s); prints the window request
    env -u WAYLAND_DISPLAY -u SteamGamepadUI -u GAMESCOPE_WAYLAND_DISPLAY -u RECOMPLAUNCHER_MODE DISPLAY="$XD" \
        SDL_VIDEO_DRIVER=x11 SDL_AUDIODRIVER=dummy SDL_AUDIO_DRIVER=dummy RECOMPLAUNCHER_DATA="$1" SU_WINDOW_TRACE=1 \
        timeout -s KILL 4 "$BIN" --data "$D" "${@:2}" 2>&1 | sed -n 's/^window: //p'
}
if [ "$XD" != ":" ]; then
    mkdir -p "$OUT/x1" "$OUT/x2" "$OUT/x3"
    printf 'aspect = 16:9\n' > "$OUT/x1/modern.cfg"; cp "$OUT/x1/modern.cfg" "$OUT/x2/modern.cfg"
    printf '[mods]\nmodern_display = on\n' > "$OUT/x2/settings.ini"; cp "$OUT/x2/settings.ini" "$OUT/x3/settings.ini"
    w=$(xrun "$OUT/x1"); [ "$w" = "0x0, fullscreen 0" ] && ok "mod cfg_off (modern.cfg not read)" || bad "mod cfg_off" "$w"
    w=$(xrun "$OUT/x2"); [ "$w" = "1280x720, fullscreen 0" ] && ok "mod cfg_on (modern.cfg read)" || bad "mod cfg_on" "$w"
    w=$(xrun "$OUT/x3"); [ "$w" = "1280x720, fullscreen 0" ] && ok "mod settings_preset (no modern.cfg: the preset)" || bad "mod settings_preset" "$w"
    w=$(xrun "$OUT/x2" --classic); [ "$w" = "0x0, fullscreen 0" ] && ok "mod cfg_classic" || bad "mod cfg_classic" "$w"
else bad "mod interactive" "no Xvfb"; fi

# couch: the window request (headless: nothing opens) with the couch variables, mod off and on
cw() { # name want env... -- args...
    local name="$1" want="$2"; shift 2
    local e=() ; while [ "$1" != "--" ]; do e+=("$1"); shift; done; shift
    local got; got=$(env -u RECOMPLAUNCHER_MODE -u SteamGamepadUI -u GAMESCOPE_WAYLAND_DISPLAY "${e[@]}" SU_WINDOW_TRACE=1 \
        "$BIN" --data "$D" --screen roster --headless --keys "" --shot "$OUT/w.ppm" "$@" 2>&1 | sed -n 's/^window: .*fullscreen //p')
    [ "$got" = "$want" ] && ok "couch $name" || bad "couch $name" "fullscreen $got, want $want"
}
cw plain                 0 --
cw bigpicture_off        0 RECOMPLAUNCHER_MODE=bigpicture --
cw steam_off             0 SteamGamepadUI=1 --
cw gamescope_off         0 GAMESCOPE_WAYLAND_DISPLAY=gamescope-0 --
cw bigpicture_on         1 RECOMPLAUNCHER_MODE=bigpicture -- --mod couch_fullscreen
cw steam_on              1 SteamGamepadUI=1 -- --mod couch_fullscreen
cw gamescope_on          1 GAMESCOPE_WAYLAND_DISPLAY=gamescope-0 -- --mod couch_fullscreen
cw desktop_on            0 -- --mod couch_fullscreen
cw fullscreen_core       1 -- --fullscreen --original
# glide: the recon flight, warped to the factory (aircraft about), then 800 frames of flight
Z="0,0,0,0,0,0,0,0,0,0,0,0"
printf '0 key 5\n430 stick 0 70\n470 stick 0 0\n650 key g\n700 key j\n1500 key CtrlQ\n' > "$OUT/glide.txt"
rm -f "$OUT/g.cfg"
RHD_GLIDE_TRACE=1 timeout -s KILL 120 "$BIN" --data "$D" --screen frontend --headless --cfg "$OUT/g.cfg" \
    --picks "5,0,1,20,0,2,6,1,$Z,0,0,0,15" --keys "Enter,Enter,Enter,Enter,Enter,Enter,Enter,Enter,Enter" \
    --flight "$OUT/glide.txt" --mod warp --modern 2>&1 | grep "^glide:" > "$OUT/glide.log"
g=$(python3 -I - "$OUT/glide.log" <<'EOP'
import collections, math, sys
tr = collections.defaultdict(list)
for l in open(sys.argv[1]):
    _, c, i, rx, rz, px, pz = l.split()
    tr[i].append((int(c), float(rx), float(rz), float(px), float(pz)))
n = worst = 0
for v in tr.values():
    st = [(math.hypot(b[1] - a[1], b[2] - a[2]) / 256, math.hypot(b[3] - a[3], b[4] - a[4]) / 256)
          for a, b in zip(v, v[1:]) if 0 < b[0] - a[0] <= 8]
    if st and max(r for r, d in st) > 300:
        n += 1
        worst = max(worst, max(d for r, d in st))
print(n, round(worst))
EOP
)
read -r gn gw <<< "$g"
[ "${gn:-0}" -ge 3 ] && [ "${gw:-999}" -lt 60 ] && ok "glide ($gn hopping aircraft, largest drawn step $gw ft)" ||
    bad glide "$g (want 3+ aircraft, steps under 60 ft)"
exit $fail
