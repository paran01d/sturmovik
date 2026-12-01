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
#   - explore mode: the AI holds its fire, hits do no harm, M writes markers, the career untouched
#   - the editor: --export-world, --mission-editor --no-open (never a browser), the editor's model
#     under node (tests/missions/editor_test.js); with headless Chrome/Chromium (if there is one) a
#     screenshot and the page driven with the mouse and keys (editor_ui.js): its mission validates
#     and flies
# Frames go to $MTEST_DIR (default build/mtest).
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BIN="${BIN:-$ROOT/build/cmake/sturmovik}"
OUT="${MTEST_DIR:-$ROOT/build/mtest}"
HERE="$ROOT/tests/missions"
mkdir -p "$OUT"
# the config folder: RECOMPLAUNCHER_DATA is honoured on every system (also the Windows build under
# Wine); not the player's missions folder
export XDG_CONFIG_HOME="$OUT/xdg" RECOMPLAUNCHER_DATA="$OUT/xdg/sturmovik"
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

# ---- explore mode (--explore FILE|YEAR) ---------------------------------------------------------
# guns and a SAM ahead of the runway (tests/missions/hostile.json): a take-off over them
printf '0 key 5\n430 stick 0 70\n470 stick 0 0\n650 key g\n2500 end\n' > "$OUT/over.txt"
cp "$ROOT/tests/frontend/ranked.cfg" "$OUT/x.cfg"
before=$(cksum < "$OUT/x.cfg")
r=$(SU_WPN_TRACE=1 run --cfg "$OUT/x.cfg" --custom-mission "$HERE/hostile.json" --keys "Enter,Enter,Enter" --flight "$OUT/over.txt" --shot "$OUT/h1.ppm")
nc=$(grep -c "launch def .* from 14" <<<"$r")
r=$(SU_WPN_TRACE=1 run --cfg "$OUT/x.cfg" --explore "$HERE/hostile.json" --flight "$OUT/over.txt" --shot "$OUT/h2.ppm")
ne=$(grep -c "launch def" <<<"$r")
if [ "$nc" -gt 3 ] && [ "$ne" = 0 ] && grep -q "mission over.*dead 0" <<<"$r"; then ok explore_hold_fire "$nc enemy shots as a mission, none exploring"
else bad explore_hold_fire "$nc shots as a mission, $ne exploring"; fi
# the S-60 (object 1448) fires 20 AA-8s at the parked player (the "launch" aid): hits harm the
# player in the mission, not exploring
awk 'BEGIN { for (i = 0; i < 20; i++) printf "%d launch 1448 1302\n", 20 + 40 * i; print "900 end" }' > "$OUT/hits.txt"
r=$(SU_WPN_TRACE=1 run --cfg "$OUT/x.cfg" --custom-mission "$HERE/hostile.json" --keys "Enter,Enter,Enter" --flight "$OUT/hits.txt" --shot "$OUT/h3.ppm")
hc=$(grep -c "player hit" <<<"$r")
r=$(SU_WPN_TRACE=1 run --cfg "$OUT/x.cfg" --explore "$HERE/hostile.json" --flight "$OUT/hits.txt" --shot "$OUT/h4.ppm")
he=$(grep -c "player hit" <<<"$r"); de=$(grep -c "detonate def 1302" <<<"$r")
if [ "$hc" -gt 5 ] && [ "$he" = 0 ] && [ "$de" -gt 5 ] && grep -q "mission over.*dead 0" <<<"$r"; then
    ok explore_no_damage "$hc hits harm the player in the mission; exploring $de detonations, no harm"
else bad explore_no_damage "$hc hits in the mission; exploring: $he hits, $de detonations"; fi
# markers: M twice (and the overlay), the year's world; the file has both, the career file is the same
rm -f "$OUT/xdg/sturmovik/explore-markers.json"
printf '0 key 5\n200 key m\n300 stick 0 70\n340 stick 0 0\n500 key m\n520 shot %s\n530 key F5\n560 shot %s\n600 end\n' \
    "$OUT/explore_cockpit.ppm" "$OUT/explore_chase.ppm" > "$OUT/marks.txt"
r=$(run --cfg "$OUT/x.cfg" --explore 1992 --flight "$OUT/marks.txt" --shot "$OUT/h5.ppm")
mf="$OUT/xdg/sturmovik/explore-markers.json"
if [ -f "$mf" ] && [ "$(grep -c '"name": "MARK' "$mf")" = 2 ] && grep -q '"year": 1992' "$mf" &&
   { [ $have_node = 0 ] || node -e 'const m=require(process.argv[1]); if (m.format !== 1 || m.markers.length !== 2 || m.markers[1].z <= m.markers[0].z) process.exit(1)' "$mf"; }; then
    ok explore_markers "$(grep -c MARK "$mf") markers in explore-markers.json"
else bad explore_markers "$(cat "$mf" 2>/dev/null) / $(grep explore: <<<"$r")"; fi
if [ "$before" = "$(cksum < "$OUT/x.cfg")" ]; then ok explore_no_career "the roster file is the same after five runs"
else bad explore_no_career "the roster file changed"; fi
r=$(run --explore 1990 2>&1)
if [ $? != 0 ] && grep -q "cannot open the file" <<<"$r"; then ok explore_bad_arg; else bad explore_bad_arg "$r"; fi

printf '0 key 5\n100 end\n' > "$OUT/short.txt"
# ---- the editor's data and the editor (--export-world, --mission-editor --no-open) -------------
r=$("$BIN" --data "$ROOT/su25" --export-world 1991 "$OUT/w1991.json" 2>&1)
if [ $? = 0 ] && head -c 20 "$OUT/w1991.json" | grep -q '^{' && grep -q '"1991": {' "$OUT/w1991.json" && ! grep -q '"1992": {' "$OUT/w1991.json"; then
    ok export_world "$(wc -c < "$OUT/w1991.json") bytes"
else bad export_world "$r"; fi
r=$("$BIN" --data "$ROOT/su25" --export-world 1990 2>&1)
if [ $? = 2 ] && grep -q "a year" <<<"$r"; then ok export_world_bad_year; else bad export_world_bad_year "$r"; fi
rm -rf "$OUT/xdg/sturmovik/mission-editor"
r=$("$BIN" --data "$ROOT/su25" --mission-editor --no-open 2>&1)
ED="$OUT/xdg/sturmovik/mission-editor"
if [ $? = 0 ] && [ -f "$ED/index.html" ] && [ -f "$ED/editor-data.js" ] && [ -d "$OUT/xdg/sturmovik/missions" ] &&
   cmp -s "$ED/editor.js" "$ROOT/tools/mission-editor/editor.js" && grep -q "^window.SU_EDITOR_DATA = {" "$ED/editor-data.js"; then
    ok mission_editor_no_open "the editor and its map data in the config folder; no browser"
else bad mission_editor_no_open "$r"; fi
if [ $have_node = 1 ]; then
    node "$HERE/editor_test.js" "$ED/editor-data.js" "$OUT/xdg/sturmovik/explore-markers.json" || fail=1
    if node -e 'const M = require(process.argv[1]); const d = M.parseDataFile(require("fs").readFileSync(process.argv[2], "utf8"));
        if (!d.worlds["1991"] || !d.worlds["1991"].roads.length || d.originals.length !== 11) process.exit(1)' \
        "$ROOT/tools/mission-editor/model.js" "$OUT/w1991.json"; then ok editor_reads_json_export "1991 alone, 11 originals"
    else bad editor_reads_json_export "the editor's loader rejects the .json export"; fi
else
    echo "editor_* skipped (no node)"
fi
# a screenshot of the editor with the truck hunt (headless Chrome or Chromium, a private profile;
# skipped without one)
CHROME=$(command -v google-chrome || command -v chromium || command -v chromium-browser || true)
if [ -n "$CHROME" ] && [ $have_node = 1 ]; then
    H=$(node -e 'process.stdout.write(encodeURIComponent(JSON.stringify(JSON.parse(require("fs").readFileSync(process.argv[1], "utf8")))))' "$TRUCKS")
    prof=$(mktemp -d)
    log=$(timeout 60 "$CHROME" --headless=new --disable-gpu --no-first-run --no-default-browser-check --user-data-dir="$prof"         --enable-logging=stderr --v=0 --hide-scrollbars --window-size=1500,900 --screenshot="$OUT/editor.png"         "file://$ED/index.html#tab=objects&sel=0&m=$H" 2>&1)
    timeout 60 "$CHROME" --headless=new --disable-gpu --no-first-run --no-default-browser-check --user-data-dir="$prof"         --hide-scrollbars --window-size=1500,900 --screenshot="$OUT/editor_world.png" "file://$ED/index.html#fit=world&tab=problems&m=$H" >/dev/null 2>&1
    rm -rf "$prof"
    if [ -s "$OUT/editor.png" ] && ! grep -q "CONSOLE.*Uncaught" <<<"$log"; then ok editor_page "screenshot, no script errors"
    else bad editor_page "$(grep CONSOLE <<<"$log" | head -3)"; fi
    # the page driven with the mouse and keys (DevTools protocol): a mission made in it, then
    # checked and flown by the game
    rm -f "$OUT/ui-mission.json"
    timeout 120 node "$HERE/editor_ui.js" "$CHROME" "$ED" "$OUT/ui-mission.json" "$OUT/editor_ui.png" || fail=1
    r=$("$BIN" --data "$ROOT/su25" --validate-mission "$OUT/ui-mission.json" 2>&1)
    if [[ $? == 0 && "$r" == *": ok: "* ]]; then ok editor_mission_valid; else bad editor_mission_valid "$r"; fi
    rm -f "$OUT/t.cfg"
    r=$(SU_MISSION_TRACE=1 run --cfg "$OUT/t.cfg" --custom-mission "$OUT/ui-mission.json" --keys "Enter,Enter,Enter" --flight "$OUT/short.txt" \
        --shot "$OUT/ui-flight.ppm")
    if grep -q "objects\[0\] convoy1 = object [0-9]* (target)" <<<"$r" && grep -q "outcome failure" <<<"$r"; then ok editor_mission_flies
    else bad editor_mission_flies "$(grep -E 'custom:|frontend' <<<"$r" | head -3 | tr '\n' ' ')"; fi
else
    echo "editor_page skipped (no headless Chrome/Chromium)"
fi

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

[ -n "${KEEP_SHOTS:-}" ] && cp "$OUT"/list_on.ppm "$OUT"/page.ppm "$OUT"/photo_hud.ppm "$OUT"/debrief_success.ppm \
    "$OUT"/explore_cockpit.ppm "$OUT"/explore_chase.ppm "$KEEP_SHOTS"/
[ -n "${KEEP_SHOTS:-}" ] && [ -f "$OUT/editor.png" ] && cp "$OUT"/editor.png "$OUT"/editor_world.png "$OUT"/editor_ui.png "$KEEP_SHOTS"/
exit $fail
