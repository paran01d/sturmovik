#!/usr/bin/env bash
# Custom missions (the custom_missions mod; docs/formats/custom-missions.md):
#   - validation: the examples and tests/missions/*.json pass --validate-mission (and the JSON
#     Schema, with node); each tests/missions/bad/*.json fails with its reason
#   - the mod off: the mission list frame and a scripted flight's trace are the original's
#   - flights of the examples (headless, the flight script's "place" aid parks the aircraft at a
#     target): the trucks destroyed (success, partial, failure), the radar photographed with the
#     camera; outcomes and landing through the debrief's test hooks (--screen debrief --hooks)
#   - a helicopter pickup flown by the AI (protect: success; the pilot shot: failure)
#   - no career change: the roster file is the same byte for byte after a custom mission (and the
#     same flight in an original mission does change it)
#   - the front end: Custom missions from the mission list, back to its page after the debrief
# Frames go to $MTEST_DIR (default build/mtest).
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BIN="${BIN:-$ROOT/build/cmake/sturmovik}"
OUT="${MTEST_DIR:-$ROOT/build/mtest}"
HERE="$ROOT/tests/missions"
mkdir -p "$OUT"
export XDG_CONFIG_HOME="$OUT/xdg" RECOMPLAUNCHER_DATA= # (no player's missions folder)
rm -rf "$OUT/xdg"
fail=0
ok() { echo "$1 ok${2:+ ($2)}"; }
bad() { echo "$1 FAIL: $2"; fail=1; }
run() { timeout -s KILL 120 "$BIN" --data "$ROOT/su25" --headless "$@" 2>&1; }

# ---- validation ----------------------------------------------------------------------------
for f in "$ROOT"/docs/examples/*.json "$HERE"/*.json; do
    r=$("$BIN" --data "$ROOT/su25" --validate-mission "$f" 2>&1)
    if [[ $? == 0 && "$r" == *": ok: "* ]]; then ok "valid_$(basename "$f" .json)"; else bad "valid_$(basename "$f" .json)" "$r"; fi
done
# file -> the reason it must give (and whether the JSON Schema catches it too)
declare -A WHY=(
    [not-json]="not JSON: line 2" [no-format]='"format": 1 missing' [unknown-type]='unknown type "TRUK" (did you mean "TRUCK"?)'
    [unknown-place]='no place "Atlantis" in 1991' [landing-start]="not the start's" [bad-ref]='no object with the id or group "convoy"'
    [too-many-waypoints]="3 in variant 0" [not-ascii]="plain ASCII only" [bad-placeholder]="unknown placeholder"
    [pickup-not-helicopter]="not a helicopter" [typo-key]='unknown key "heading_"' [half-position]="x and z go together"
    [variant-texts]="3 texts for 2 variants")
SCHEMA_CATCHES="not-json no-format not-ascii typo-key half-position"
have_node=0
command -v node >/dev/null && have_node=1
for f in "$HERE"/bad/*.json; do
    n=$(basename "$f" .json)
    want="${WHY[$n]:-?}"
    r=$("$BIN" --data "$ROOT/su25" --validate-mission "$f" 2>&1)
    if [[ $? != 0 && "$r" == *"$want"* ]]; then ok "invalid_$n"; else bad "invalid_$n" "want '$want', got: $r"; fi
    if [ $have_node = 1 ] && [[ " $SCHEMA_CATCHES " == *" $n "* ]]; then
        if node "$ROOT/tools/mission-editor/validate.js" "$f" >/dev/null 2>&1; then bad "schema_$n" "the schema accepts it"; else ok "schema_$n"; fi
    fi
done
if [ $have_node = 1 ]; then
    r=$(node "$ROOT/tools/mission-editor/validate.js" "$ROOT"/docs/examples/*.json "$HERE"/*.json 2>&1)
    if [ $? = 0 ]; then ok schema_valid; else bad schema_valid "$r"; fi
else
    echo "schema_* skipped (no node)"
fi
# a folder of good and bad files: listed, the bad ones on stderr with their reasons, no crash
r=$(run --screen missions --mod custom_missions --missions-dir "$HERE/bad" --keys "End,Enter" --shot "$OUT/list_bad.ppm")
n=$(grep -cE '^custom missions: .*bad[/\\]' <<<"$r") # (Windows: bad\file.json)
if [ "$n" = "$(ls "$HERE"/bad/*.json | wc -l)" ]; then ok bad_files_listed "$n reasons on stderr"; else bad bad_files_listed "$n of them: $r"; fi

# ---- the mod off -----------------------------------------------------------------------------
run --screen missions --keys "End" --shot "$OUT/list_default.ppm" >/dev/null
run --screen missions --keys "End" --shot "$OUT/list_original.ppm" --original >/dev/null
run --screen missions --keys "End" --shot "$OUT/list_off.ppm" --no-mod custom_missions --missions-dir "$HERE" >/dev/null
run --screen missions --keys "End" --shot "$OUT/list_on.ppm" --mod custom_missions >/dev/null
if cmp -s "$OUT/list_default.ppm" "$OUT/list_original.ppm" && cmp -s "$OUT/list_default.ppm" "$OUT/list_off.ppm"; then
    ok mod_off_list "the same frame as --original"
else bad mod_off_list "the mission list differs with the mod off"; fi
if ! cmp -s "$OUT/list_default.ppm" "$OUT/list_on.ppm"; then ok mod_on_list; else bad mod_on_list "no Custom missions entry"; fi
r=$("$BIN" --list-mods)
if grep -qE "^  custom_missions +off +interface" <<<"$r"; then ok list_mods "off by default"; else bad list_mods "$r"; fi
# an original mission flies the same with the mod on (an interface mod never changes the simulation)
Z="0,0,0,0,0,0,0,0,0,0,0,0"
P="5,0,1,20,0,2,6,1,$Z,0,0,0,15"
K9="Enter,Enter,Enter,Enter,Enter,Enter,Enter,Enter,Enter"
printf '0 key 5\n430 stick 0 70\n470 stick 0 0\n650 key g\n800 key CtrlQ\n' > "$OUT/same.txt"
for s in on off; do
    a="--mod"; [ $s = off ] && a="--no-mod"
    rm -f "$OUT/same.cfg"
    SU_GAME_TRACE=1 run --screen frontend --cfg "$OUT/same.cfg" --picks "$P" --keys "$K9" --flight "$OUT/same.txt" \
        --shot "$OUT/same.ppm" $a custom_missions | grep -E "^trace:|mission over" > "$OUT/same_$s.log"
done
if [ "$(grep -c '^trace:' "$OUT/same_on.log")" -gt 10 ] && cmp -s "$OUT/same_on.log" "$OUT/same_off.log"; then
    ok custom_missions_same_flight
else bad custom_missions_same_flight "the RECON flight differs with the mod on"; fi

# ---- flights of the examples -----------------------------------------------------------------
TRUCKS="$ROOT/docs/examples/truck-hunt.json" RADAR="$ROOT/docs/examples/radar-photo.json"
# Brody Air Base (the examples' start) 235354,182340: the start is 1500 units south of it
SX=235354 SZ=180840
strike() { # out n: park 100 units south of each of the first n trucks and fire 25 cannon bursts
    awk -v n="$2" -v sx=$SX -v sz=$SZ 'BEGIN { split("131180,95868 131320,95868 131460,95868", s, " "); f = 2
        for (i = 1; i <= n; i++) { split(s[i], p, ","); printf "%d place %d %d 0\n", f, p[1] - sx, p[2] - 100 - sz; f += 3
            for (k = 0; k < 25; k++) { printf "%d key Space\n", f; f += 3 } }
        printf "%d key CtrlQ\n", f + 5 }' > "$1"
}
for n in 3 1 0; do
    strike "$OUT/trucks$n.txt" $n
    rm -f "$OUT/t.cfg"
    r=$(SU_MISSION_TRACE=1 SU_DEBRIEF_TRACE=1 run --cfg "$OUT/t.cfg" --custom-mission "$TRUCKS" --keys "Enter,Enter,Enter,Enter" \
        --flight "$OUT/trucks$n.txt" --shot "$OUT/trucks$n.ppm")
    k=$(grep -c "custom: .* destroyed objects" <<<"$r")
    want=(failure partial partial success); want=${want[$n]}; pic=solitud; [ $want = success ] && pic=brag
    if [[ $k == "$n" ]] && grep -q "outcome $want raw" <<<"$r" && grep -q "picture $pic" <<<"$r"; then
        ok "trucks_flight_$n" "$k destroyed: $want"
    else bad "trucks_flight_$n" "$(grep -E 'custom: [0-9]|outcome|^debrief' <<<"$r" | tr '\n' ' ')"; fi
done
cp "$OUT/trucks3.ppm" "$OUT/debrief_success.ppm"
# the radar: the camera on hardpoint 1 (loadout: Down Down), station 1 (w), the radar locked (a a), 5 photos
RX=34358 RZ=80046
printf '2 place %d %d 0\n10 key w\n20 key a\n25 key a\n30 key Space\n40 key Space\n50 key Space\n60 key Space\n70 key Space\n75 shot %s\n80 key CtrlQ\n' \
    $((RX - SX)) $((RZ - 400 - SZ)) "$OUT/photo_hud.ppm" > "$OUT/photo.txt"
rm -f "$OUT/t.cfg"
r=$(SU_MISSION_TRACE=1 run --cfg "$OUT/t.cfg" --custom-mission "$RADAR" --keys "Enter,Enter,Down,Down,Enter" --flight "$OUT/photo.txt" --shot "$OUT/photo.ppm")
if grep -q "photo 5 of objectives\[0\]" <<<"$r" && grep -q "objectives\[0\] result 2" <<<"$r" && grep -q "outcome partial" <<<"$r"; then
    ok radar_photo_flight "5 photos of the locked radar; not landed: partial"
else bad radar_photo_flight "$(grep -E 'custom: [0-9]|result|outcome' <<<"$r" | tr '\n' ' ')"; fi
# outcomes by the test hooks (t<n>: target n destroyed, l<n>: target n locked, e69: a camera shot)
deb() { # file hooks end -> outcome
    rm -f "$OUT/t.cfg"
    SU_MISSION_TRACE=1 run --cfg "$OUT/t.cfg" --screen debrief --custom-mission "$1" ${2:+--hooks "$2"} --end "$3" \
        --keys "Enter,Enter" --shot "$OUT/deb.ppm" | grep -oE "landing [0-9] outcome [a-z]+"
}
check_deb() { # name want file hooks end
    local r; r=$(deb "$3" "$4" "$5")
    if [ "$r" = "$2" ]; then ok "$1" "$r"; else bad "$1" "want '$2', got '$r'"; fi
}
check_deb hooks_trucks_all "landing 3 outcome success" "$TRUCKS" "t0,t1,t2" home
check_deb hooks_trucks_one "landing 3 outcome partial" "$TRUCKS" "t1" home
check_deb hooks_trucks_none "landing 2 outcome failure" "$TRUCKS" "" ctrlq
check_deb hooks_radar_landed "landing 3 outcome success" "$RADAR" "l0,e69*4" home
check_deb hooks_radar_other_base "landing 2 outcome partial" "$RADAR" "l0,e69*4" ctrlq
check_deb hooks_radar_few_photos "landing 3 outcome partial" "$RADAR" "l0,e69*2" home
check_deb hooks_radar_destroyed "landing 3 outcome partial" "$RADAR" "l0,e69*4,t0" home
check_deb hooks_radar_nothing "landing 0 outcome failure" "$RADAR" "" chute

# ---- the pickup: a helicopter flies to the pilot, lands, waits and flies home -------------------
printf '5000 end\n' > "$OUT/wait.txt"
rm -f "$OUT/t.cfg"
r=$(SU_MISSION_TRACE=1 run --cfg "$OUT/t.cfg" --custom-mission "$HERE/pickup.json" --keys "Enter,Enter,Enter" --flight "$OUT/wait.txt" \
    --ticks 12 --shot "$OUT/pickup.ppm")
if grep -q "objectives\[0\] picked up" <<<"$r" && grep -q "objectives\[0\] home" <<<"$r" && grep -q "outcome success" <<<"$r"; then
    ok pickup_flight "$(grep -oE '[0-9]+s objectives\[0\] (picked up|home)' <<<"$r" | tr '\n' ' ')"
else bad pickup_flight "$(grep -E 'custom: [0-9]|outcome' <<<"$r" | tr '\n' ' ')"; fi
# the pilot (3000 east, 4000 north of the start's air base; "place" counts from the start, 1500
# south of it) shot before the helicopter is there
{ echo "2 place 3000 5400 0"; f=5; for k in $(seq 25); do echo "$f key Space"; f=$((f + 3)); done; echo "200 end"; } > "$OUT/shoot.txt"
rm -f "$OUT/t.cfg"
r=$(SU_MISSION_TRACE=1 run --cfg "$OUT/t.cfg" --custom-mission "$HERE/pickup.json" --keys "Enter,Enter,Enter" --flight "$OUT/shoot.txt" \
    --shot "$OUT/pickup_lost.ppm")
if grep -q "destroyed objects\[1\] agent" <<<"$r" && grep -q "outcome failure" <<<"$r"; then ok pickup_pilot_lost
else bad pickup_pilot_lost "$(grep -E 'custom: [0-9]|outcome' <<<"$r" | tr '\n' ' ')"; fi

# ---- no career change -------------------------------------------------------------------------
cp "$ROOT/tests/frontend/ranked.cfg" "$OUT/career.cfg"
before=$(cksum < "$OUT/career.cfg")
r=$(SU_DEBRIEF_TRACE=1 run --cfg "$OUT/career.cfg" --custom-mission "$TRUCKS" --keys "Enter,Enter,Enter,Enter,Enter,s,Enter" \
    --flight "$OUT/trucks3.txt" --shot "$OUT/career.ppm")
after=$(cksum < "$OUT/career.cfg")
if [ "$before" = "$after" ] && grep -q "debrief: success 1" <<<"$r"; then ok no_career_change "a success, S pressed on the debrief, the file unchanged"
else bad no_career_change "the roster file changed ($(grep '^debrief' <<<"$r"))"; fi
# (control: an original mission from the same roster changes it)
cp "$ROOT/tests/frontend/ranked.cfg" "$OUT/career2.cfg"
run --screen frontend --cfg "$OUT/career2.cfg" --picks "$P" --keys "$K9" --flight "$OUT/same.txt" --shot "$OUT/career2.ppm" >/dev/null
if [ "$before" != "$(cksum < "$OUT/career2.cfg")" ]; then ok career_control "an original mission does change it"
else bad career_control "an original mission left the roster alone: the check above proves nothing"; fi

# ---- the front end: the list, the page, the mission, the page again ---------------------------
cp "$ROOT/tests/frontend/ranked.cfg" "$OUT/fe.cfg"
before=$(cksum < "$OUT/fe.cfg")
run --screen missions --mod custom_missions --missions-dir "$ROOT/docs/examples" --cfg "$OUT/fe.cfg" --keys "End,Enter,Down" \
    --shot "$OUT/page.ppm" >/dev/null
printf '0 key 5\n100 end\n' > "$OUT/short.txt"
r=$(SU_MISSION_TRACE=1 run --screen frontend --cfg "$OUT/fe.cfg" --mod custom_missions --missions-dir "$ROOT/docs/examples" \
    --keys "Enter,End,Enter,Down,Enter,Enter,Enter,Enter,Enter,Enter,Enter" --flight "$OUT/short.txt" --shot "$OUT/fe_after.ppm")
if grep -q "mission 'Destroy Supply Trucks near Spremberg' (\*CM1" <<<"$r" && grep -q "outcome failure" <<<"$r" &&
   cmp -s "$OUT/page.ppm" "$OUT/fe_after.ppm" && [ "$before" = "$(cksum < "$OUT/fe.cfg")" ]; then
    ok frontend_chain "list -> Custom missions -> briefing -> flight -> debrief -> the page again; roster unchanged"
else bad frontend_chain "$(grep -E 'frontend:|outcome' <<<"$r" | tr '\n' ' ')"; fi

[ -n "${KEEP_SHOTS:-}" ] && cp "$OUT"/list_on.ppm "$OUT"/page.ppm "$OUT"/photo_hud.ppm "$OUT"/debrief_success.ppm "$KEEP_SHOTS"/
exit $fail
