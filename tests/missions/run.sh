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
#   - the editor's server: --mission-editor --no-open --headless (never a browser; the games it starts
#     are headless) driven with curl (the API, the security checks, conflicts, the opener with a fake
#     xdg-open) and in headless Chrome (editor_server_ui.js); the classic Windows build: the static page
#   - the editor: --export-world, the editor's model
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
ED="$OUT/xdg/sturmovik/mission-editor"
MD="$OUT/xdg/api-missions" # the server tests' folder (--missions-dir): the player's list stays as it is
wine=0 classic=0
[[ "$BIN" == *wine* ]] && wine=1
[ $wine = 1 ] && grep -aq SturmovikClassic "${WIN_EXE:-$ROOT/build/win64/sturmovik.exe}" && classic=1
SRV="" # the server's process
# start the server (arguments: more options): URL, KEY, SRV
serve() {
    : > "$OUT/server.log"
    SU_MISSION_TRACE=1 "$BIN" --data "$ROOT/su25" --headless --mission-editor --editor-port 0 "$@" > "$OUT/server.log" 2>&1 &
    SRV=$!
    URL="" KEY=""
    for _ in $(seq 150); do
        URL=$(grep -aoE 'http://127\.0\.0\.1:[0-9]+' "$OUT/server.log" | head -1)
        KEY=$(grep -aoE 'key=[0-9a-f]{32}' "$OUT/server.log" | head -1 | cut -c5-)
        [ -n "$KEY" ] && return 0
        kill -0 $SRV 2>/dev/null || return 1
        sleep 0.1
    done
    return 1
}
# the server has ended by itself within 10 s: its exit code in SRC (99: it had to be killed)
stopped() {
    for _ in $(seq 100); do kill -0 $SRV 2>/dev/null || break; sleep 0.1; done
    SRC=0
    if kill -0 $SRV 2>/dev/null; then kill -KILL $SRV; wait $SRV 2>/dev/null; SRC=99; else wait $SRV; SRC=$?; fi
}
# raw request: status code in CODE, body in BODY
req() { CODE=$(curl -s --path-as-is -m 20 -o "$OUT/body" -w '%{http_code}' "$@"); BODY=$(tr -d '\0' < "$OUT/body" 2>/dev/null); : > "$OUT/body"; }
call() { local m=$1 p=$2; shift 2; req -X "$m" -H "X-Editor-Key: $KEY" "$@" "$URL/api/$p"; } # method path [curl options]
want() { # name code [text in the body]
    if [ "$CODE" = "$2" ] && [[ "$BODY" == *"${3:-}"* ]]; then ok "$1" "$2"; else bad "$1" "want $2 '${3:-}', got $CODE: ${BODY:0:200}"; fi
}
etag() { sed -n 's/.*"etag": "\([0-9a-f]*\)".*/\1/p' <<<"$BODY" | head -1; }

if [ $classic = 1 ]; then # no server: the page as a file
    r=$("$BIN" --data "$ROOT/su25" --mission-editor --no-open 2>&1)
    if [ $? = 0 ] && [ -f "$ED/index.html" ] && [ -f "$ED/editor-data.js" ] && grep -q "by download" <<<"$r" && ! grep -q "http:" <<<"$r"; then
        ok mission_editor_static "no server in the classic build"
    else bad mission_editor_static "$r"; fi
elif serve --no-open --missions-dir "$MD"; then
    if [ -f "$ED/index.html" ] && [ -f "$ED/editor-data.js" ] && [ -d "$MD" ] && cmp -s "$ED/editor.js" "$ROOT/tools/mission-editor/editor.js" &&
       grep -q "^window.SU_EDITOR_DATA = {" "$ED/editor-data.js" && ! grep -q "open-url" "$OUT/server.log"; then
        ok server_start "the address printed, no browser"
    else bad server_start "$(cat "$OUT/server.log")"; fi
    cp "$ROOT/docs/examples/truck-hunt.json" "$HERE/bad/typo-key.json" "$MD/"
    PORT=${URL##*:}
    if [ $wine = 0 ] && command -v ss >/dev/null; then
        r=$(ss -ltnH "sport = :$PORT" | awk '{print $4}')
        if [ "$r" = "127.0.0.1:$PORT" ]; then ok server_loopback_only "$r"; else bad server_loopback_only "$r"; fi
    fi
    # the page: a fixed list of files
    req "$URL/"; want server_page 200 "Sturmovik Mission Editor"
    for p in editor-data.js server.js schema.js editor.css; do req "$URL/$p"; want "server_page_$p" 200; done
    for p in world-1991.json ../settings.ini %2e%2e/settings.ini /etc/passwd ..%2fsettings.ini .; do
        req "$URL/$p"; want "server_page_no_$(tr -c 'a-z0-9\n' _ <<<"$p")" 404
    done
    # the API: the key, Host, Origin
    req "$URL/api/info"; want server_no_key 401
    req -H "X-Editor-Key: ${KEY%?}x" "$URL/api/info"; want server_wrong_key 401
    req -H "X-Editor-Key: 0" "$URL/api/missions?key=$KEY"; want server_wrong_key_header 401
    req -X POST -d '' "$URL/api/shutdown"; want server_shutdown_no_key 401
    call GET info; want server_info 200 '"years": [1991, 1992, 1993]'
    req "$URL/api/info?key=$KEY"; want server_key_in_query 200 '"server": true'
    call GET info -H "Host: evil.example:$PORT"; want server_wrong_host 403
    call GET info -H "Host: 127.0.0.1"; want server_host_no_port 403
    call GET info -H "Host:"; want server_no_host 403
    req -H "Host: evil.example" "$URL/"; want server_page_wrong_host 403
    call GET info -H "Host: localhost:$PORT"; want server_localhost 200
    call GET info -H "Origin: http://evil.example"; want server_foreign_origin 403
    call GET info -H "Origin: null"; want server_null_origin 403
    call GET info -H "Origin: https://127.0.0.1:$PORT"; want server_https_origin 403
    call GET info -H "Origin: http://127.0.0.1:1"; want server_other_port_origin 403
    call GET info -H "Origin: $URL"; want server_own_origin 200
    r=$(curl -s -m 10 -D - -o /dev/null -X OPTIONS -H "Origin: $URL" -H "X-Editor-Key: $KEY" "$URL/api/missions")
    r+=$(curl -s -m 10 -D - -o /dev/null -H "X-Editor-Key: $KEY" "$URL/api/info")
    if ! grep -qi "access-control" <<<"$r" && grep -qi "nosniff" <<<"$r" && grep -qi "frame-ancestors 'none'" <<<"$r"; then ok server_headers "no CORS"
    else bad server_headers "$r"; fi
    call GET nothing; want server_unknown 404
    call POST info -d ''; want server_wrong_method 405
    call GET shutdown; want server_shutdown_get 405
    # reading, the list
    call GET world/1992; want server_world 200 '"1992": {'
    if [ $have_node = 1 ]; then
        "$BIN" --data "$ROOT/su25" --export-world 1992 "$OUT/w1992.json" 2>/dev/null
        curl -s -m 20 -H "X-Editor-Key: $KEY" "$URL/api/world/1992" > "$OUT/w1992s.json"
        if cmp -s <(sed '/"missions_dir"\|"markers_file"/d' "$OUT/w1992.json") <(sed '/"missions_dir"\|"markers_file"/d' "$OUT/w1992s.json"); then ok server_world_same "as --export-world"
        else bad server_world_same "differs from --export-world"; fi
    fi
    call GET world/1990; want server_world_bad 404
    call GET missions; want server_list 200 '"name": "truck-hunt.json", "title": "TRUCK HUNT"'
    if grep -q '"name": "typo-key.json".*"valid": false.*"reason": "line [0-9]*: ' <<<"$BODY"; then ok server_list_reason; else bad server_list_reason "$BODY"; fi
    call GET missions/truck-hunt.json; want server_get 200 '"etag": "'
    call GET missions/none; want server_get_none 404
    # writing: new, conflicts, deleting
    T="$ROOT/docs/examples/truck-hunt.json"
    call PUT "missions/api%20test.json" --data-binary "@$T" -H 'If-None-Match: *'; want server_put_new 200 '"valid": true'
    E1=$(etag)
    if cmp -s "$T" "$MD/api test.json" && [ -z "$(ls -A "$MD" | grep '\.tmp$')" ]; then ok server_put_bytes "the same bytes, no temporary file left"; else bad server_put_bytes "$(ls -A "$MD")"; fi
    call PUT "missions/api%20test" --data-binary "@$T" -H 'If-None-Match: *'; want server_put_exists 409 "exists"
    call PUT "missions/api%20test" --data-binary '{"a": 1}' -H "If-Match: $E1"; want server_put_match 200 '"valid": false, "messages": [{"line": 1'
    E2=$(etag)
    echo '{"changed": "outside"}' > "$MD/api test.json"
    call PUT "missions/api%20test" --data-binary "@$T" -H "If-Match: \"$E2\""; want server_put_conflict 409 "changed on disk"
    E3=$(etag)
    if grep -q outside "$MD/api test.json"; then ok server_conflict_kept "the file on disk stays"; else bad server_conflict_kept "overwritten"; fi
    call DELETE "missions/api%20test" -H "If-Match: $E2"; want server_delete_conflict 409
    call PUT "missions/api%20test" --data-binary "@$T" -H "If-Match: \"$E3\""; want server_put_after_conflict 200
    call DELETE "missions/api%20test"; want server_delete 200
    [ ! -e "$MD/api test.json" ] && ok server_deleted || bad server_deleted "still there"
    call PUT "missions/api%20test" --data-binary "@$T" -H "If-Match: $E3"; want server_put_gone 409 '"exists": false'
    call DELETE "missions/api%20test"; want server_delete_none 404
    # names
    echo '{"secret": 1}' > "$OUT/xdg/secret.json"
    for p in ../secret.json ..%2fsecret.json %2e%2e/secret.json %2e%2e%2fsecret.json ..%5csecret.json "$OUT/xdg/secret.json" %2fetc%2fpasswd \
             . .. .hidden a.b.json a%00.json a%0a 'a%' %zz "$(printf 'x%.0s' $(seq 65))" %20a a%20 con.json LPT1 caf%c3%a9 C:%5cx ''; do
        for m in GET PUT DELETE; do
            call $m "missions/$p" --data-binary '{}'
            [ "$CODE" = 400 ] || { bad "server_name" "$m '$p': $CODE $BODY"; }
        done
    done
    if grep -q secret "$OUT/xdg/secret.json" && [ ! -e "$MD/a" ]; then ok server_names "22 bad names, each read, written and deleted: refused"; else bad server_names "a file was touched"; fi
    if [ $wine = 0 ]; then # symbolic links out of the folder
        ln -sf "$OUT/xdg/secret.json" "$MD/link.json"
        call GET missions/link.json; want server_link_get 403
        call PUT missions/link.json --data-binary '{}'; want server_link_put 403
        call DELETE missions/link.json; want server_link_delete 403
        call POST run -d '{"mode": "fly", "mission": "link"}'; want server_link_run 404
        call GET missions
        if ! grep -q secret\": <<<"$BODY" && grep -q secret "$OUT/xdg/secret.json" && [ -L "$MD/link.json" ]; then ok server_link "not followed"; else bad server_link "$BODY"; fi
        rm -f "$MD/link.json"
    fi
    # sizes, odd requests
    head -c 1048577 /dev/zero | tr '\0' ' ' > "$OUT/big.txt"
    call PUT missions/big --data-binary "@$OUT/big.txt"; want server_too_big 413
    [ ! -e "$MD/big.json" ] && ok server_too_big_nothing || bad server_too_big_nothing "written"
    head -c 1048576 "$OUT/big.txt" > "$OUT/max.txt"
    call POST validate --data-binary "@$OUT/max.txt"; want server_max_body 200
    call POST validate -H "Content-Length: 99999999999" -d x; want server_huge_length 413
    call POST validate -H "Transfer-Encoding: chunked" -d '{}'; want server_chunked 411
    call GET info -H "X-Pad: $(printf 'x%.0s' $(seq 20000))"; want server_long_head 400
    raw() { exec 8<>"/dev/tcp/127.0.0.1/$PORT"; printf "$1" >&8; timeout 5 head -1 <&8 | tr -d '\r'; exec 8>&-; }
    if [[ "$(raw 'hello\r\n\r\n')" == *" 400 "* && "$(raw "GET http://evil/ HTTP/1.1\r\nHost: 127.0.0.1:$PORT\r\n\r\n")" != *" 200 "* &&
          "$(raw "GET / HTTP/1.1\r\nHost: 127.0.0.1:$PORT\r\nHost: evil\r\n\r\n")" == *" 400 "* ]]; then ok server_bad_requests
    else bad server_bad_requests "not 400"; fi
    # idle connections (browsers open spare ones) don't hold up the others
    idle=()
    for _ in $(seq 20); do exec {fd}<>"/dev/tcp/127.0.0.1/$PORT" && idle+=("$fd"); done
    t0=$(date +%s%N); call GET info; t1=$(date +%s%N)
    for fd in "${idle[@]}"; do exec {fd}>&-; done
    if [ "$CODE" = 200 ] && [ ${#idle[@]} = 20 ] && [ $(((t1 - t0) / 1000000)) -lt 3000 ]; then ok server_idle_connections "20 of them"
    else bad server_idle_connections "$CODE after $(((t1 - t0) / 1000000)) ms"; fi
    # clients that ask for much and never read don't hold up the others
    slow=()
    for _ in $(seq 8); do
        exec {fd}<>"/dev/tcp/127.0.0.1/$PORT" && slow+=("$fd")
        printf 'GET /api/world/1991 HTTP/1.1\r\nHost: 127.0.0.1:%s\r\nX-Editor-Key: %s\r\n\r\n' "$PORT" "$KEY" >&$fd
    done
    t0=$(date +%s%N); call GET missions; t1=$(date +%s%N)
    for fd in "${slow[@]}"; do exec {fd}>&-; done
    if [ "$CODE" = 200 ] && [ $(((t1 - t0) / 1000000)) -lt 3000 ]; then ok server_slow_readers; else bad server_slow_readers "$CODE after $(((t1 - t0) / 1000000)) ms"; fi
    # a body that stops half way is never saved
    exec 9<>"/dev/tcp/127.0.0.1/$PORT"
    printf 'PUT /api/missions/half HTTP/1.1\r\nHost: 127.0.0.1:%s\r\nX-Editor-Key: %s\r\nContent-Length: 100\r\n\r\n{"a"' "$PORT" "$KEY" >&9
    exec 9>&-
    sleep 1
    # ... and a whole one gets through although 60 idle connections come while it is being sent
    exec 9<>"/dev/tcp/127.0.0.1/$PORT"
    printf 'PUT /api/missions/slow HTTP/1.1\r\nHost: 127.0.0.1:%s\r\nX-Editor-Key: %s\r\nContent-Length: 8\r\n\r\n{"a"' "$PORT" "$KEY" >&9
    idle=()
    for _ in $(seq 60); do exec {fd}<>"/dev/tcp/127.0.0.1/$PORT" && idle+=("$fd"); done
    printf ': 1}' >&9
    r=$(timeout 8 head -1 <&9 | tr -d '\r')
    exec 9>&-
    for fd in "${idle[@]}"; do exec {fd}>&-; done
    if [[ "$r" == *" 200 "* ]] && [ "$(cat "$MD/slow.json")" = '{"a": 1}' ]; then ok server_not_evicted "60 idle connections"; else bad server_not_evicted "$r"; fi
    call DELETE missions/slow
    if [ $wine = 0 ]; then
        echo '{}' > "$MD/private.json"; chmod 600 "$MD/private.json"
        call PUT missions/private --data-binary '{"a": 1}'
        if [ "$(stat -c %a "$MD/private.json")" = 600 ]; then ok server_put_mode "0600 stays"; else bad server_put_mode "$(stat -c %a "$MD/private.json")"; fi
        call DELETE missions/private
    fi
    [ ! -e "$MD/half.json" ] && ok server_half_body || bad server_half_body "saved"
    # many at once (the requests come on several threads)
    pids=()
    for i in $(seq 12); do curl -s -m 20 -o /dev/null -w '%{http_code}\n' -H "X-Editor-Key: $KEY" "$URL/api/missions" > "$OUT/par$i" & pids+=($!); done
    for q in "${pids[@]}"; do wait "$q"; done
    n=$(for i in $(seq 12); do cat "$OUT/par$i"; done | grep -c 200)
    if [ "$n" = 12 ]; then ok server_parallel "12 at once"; else bad server_parallel "$n of 12"; fi
    # validation
    call POST validate --data-binary "@$T"; want server_validate_ok 200 '"valid": true, "messages": []'
    call POST validate --data-binary "@$HERE/bad/unknown-type.json"; want server_validate_bad 200 'did you mean'
    if grep -qE '"line": [1-9][0-9]*, "text": "line [1-9]' <<<"$BODY"; then ok server_validate_line; else bad server_validate_line "$BODY"; fi
    call POST validate --data-binary "@$HERE/bad/not-json.json"; want server_validate_json 200 '"line": 2, "text": "not JSON'
    # markers (from the explore test above)
    mf="$OUT/xdg/sturmovik/explore-markers.json"
    cp "$mf" "$OUT/markers.json"
    call GET markers; want server_markers 200 '"MARK 2"'
    if [ $wine = 0 ]; then
        mv "$mf" "$OUT/real-markers.json"; ln -s "$OUT/real-markers.json" "$mf"
        call DELETE markers; want server_markers_link 403
        mv -f "$OUT/real-markers.json" "$mf"
    fi
    cp "$OUT/big.txt" "$mf" # (over 1 MB)
    call DELETE markers
    if [ "$CODE" = 200 ] && [ ! -e "$mf" ]; then ok server_markers_big; else bad server_markers_big "$CODE"; fi
    cp "$OUT/markers.json" "$mf"
    call DELETE markers; want server_markers_clear 200
    [ ! -e "$mf" ] && ok server_markers_cleared || bad server_markers_cleared "still there"
    call GET markers; want server_markers_none 200 '"markers": []'
    if [ $have_node = 1 ] && node -e 'JSON.parse(require("fs").readFileSync(0))' <<<"$BODY"; then ok server_markers_json; fi
    cp "$OUT/markers.json" "$mf"
    # running the game on a saved mission: a process of its own (headless, as the server), reaped
    for mode in fly explore; do
        call POST run -d "{\"mode\": \"$mode\", \"mission\": \"truck-hunt\"}"; want "server_run_$mode" 200 '"started": true'
        g=$(sed -n 's/.*"pid": \([0-9]*\).*/\1/p' <<<"$BODY")
        for _ in $(seq 300); do grep -aq "game $g ended" "$OUT/server.log" && break; sleep 0.1; done
        if grep -aq "game $g ended (0)" "$OUT/server.log" && { [ $wine = 1 ] || ! kill -0 "$g" 2>/dev/null; }; then ok "server_run_${mode}_reaped"; else bad "server_run_${mode}_reaped" "$(tail -5 "$OUT/server.log")"; fi
    done
    if [ $wine = 0 ]; then # (its messages come with the server's)
        if [ "$(grep -ac 'truck1 = object' "$OUT/server.log")" = 2 ] && grep -aq "flying only" "$OUT/server.log"; then ok server_run_mission "loaded by both"; else bad server_run_mission "$(tail -5 "$OUT/server.log")"; fi
    fi
    call POST run -d '{"mode": "fly", "mission": "../x"}'; want server_run_bad_name 400
    call POST run -d '{"mode": "fly", "mission": "none"}'; want server_run_none 404
    call POST run -d '{"mode": "rm", "mission": "truck-hunt"}'; want server_run_bad_mode 400
    call POST run -d 'x'; want server_run_not_json 400
    # stopping
    call POST shutdown -d ''; want server_shutdown 200
    stopped
    if [ $SRC = 0 ] && grep -aq "mission editor: stopped" "$OUT/server.log"; then ok server_stopped; else bad server_stopped "exit $SRC"; fi
    if ! curl -s -m 2 -o /dev/null "$URL/"; then ok server_gone; else bad server_gone "still answers"; fi
    # the browser: the opener gets the printed address; a failing one is reported
    if SU_OPEN_TRACE=1 serve; then
        for _ in $(seq 50); do grep -aq open-url "$OUT/server.log" && break; sleep 0.1; done
        if grep -aqF "open-url: $URL/?key=$KEY" "$OUT/server.log" && [ -d "$OUT/xdg/sturmovik/missions" ]; then ok server_open_url; else bad server_open_url "$(cat "$OUT/server.log")"; fi
        call POST shutdown -d ''; stopped
    else bad server_open_url "not started"; stopped; fi
    if [ $wine = 0 ]; then
        mkdir -p "$OUT/fakebin"
        # (a fake xdg-open, first in the PATH: the real one is never reached)
        printf '#!/bin/sh\necho "xdg: $1" >> "%s"\nexit 3\n' "$OUT/xdg.log" > "$OUT/fakebin/xdg-open"
        chmod +x "$OUT/fakebin/xdg-open"
        rm -f "$OUT/xdg.log"
        if PATH="$OUT/fakebin:$PATH" serve; then
            for _ in $(seq 50); do grep -aq "no browser could" "$OUT/server.log" && break; sleep 0.1; done
            if grep -qF "xdg: $URL/?key=$KEY" "$OUT/xdg.log" && grep -aq "xdg-open failed (status 3)" "$OUT/server.log" && grep -aq "no browser could be opened" "$OUT/server.log"; then
                ok server_opener_fails "reported, and the server goes on"
            else bad server_opener_fails "$(cat "$OUT/xdg.log" "$OUT/server.log")"; fi
            call GET info; want server_after_opener 200
            kill -INT $SRV # a Ctrl+C: a clean stop
            stopped
            if [ $SRC = 0 ] && grep -aq "mission editor: stopped" "$OUT/server.log"; then ok server_ctrl_c "a clean stop"; else bad server_ctrl_c "exit $SRC"; fi
        else bad server_opener_fails "not started"; stopped; fi
    fi
    r=$("$BIN" --data "$ROOT/su25" --mission-editor --no-open --editor-port 70000 2>&1)
    if [ $? = 2 ]; then ok server_bad_port; else bad server_bad_port "$r"; fi
else
    bad server_start "$(cat "$OUT/server.log")"
    stopped
fi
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
    if [ $classic = 0 ]; then # and served by the game
        UIM="$OUT/xdg/ui-missions" # a folder of its own (--missions-dir), new with each run
        mkdir -p "$UIM"
        cp "$ROOT"/docs/examples/*.json "$UIM/"
        if serve --no-open --missions-dir "$UIM"; then
            call DELETE markers
            timeout 180 node "$HERE/editor_server_ui.js" "$CHROME" "$URL/?key=$KEY" "$UIM" "$OUT/xdg/sturmovik/explore-markers.json" "$OUT/served_" || fail=1
            stopped
            if [ $SRC = 0 ] && [ $(grep -ac "game [0-9]* started" "$OUT/server.log") = $(grep -ac "game [0-9]* ended (0)" "$OUT/server.log") ]; then ok served_stopped "the Close button ends the server; no game left"
            else bad served_stopped "exit $SRC: $(tail -5 "$OUT/server.log")"; fi
        else bad served_start "$(cat "$OUT/server.log")"; stopped; fi
        FIM="$OUT/xdg/findings-missions" # the ways unsaved work could be lost
        mkdir -p "$FIM"
        cp "$ROOT"/docs/examples/*.json "$FIM/"
        if serve --no-open --missions-dir "$FIM"; then
            timeout 180 node "$HERE/editor_findings.js" "$CHROME" "$URL/?key=$KEY" "$FIM" "$OUT/xdg/sturmovik/explore-markers.json" || fail=1
            stopped
            if [ $SRC = 0 ]; then ok findings_stopped; else bad findings_stopped "exit $SRC"; fi
        else bad findings_start "$(cat "$OUT/server.log")"; stopped; fi
    fi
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
[ -n "${KEEP_SHOTS:-}" ] && [ -f "$OUT/served_saved.png" ] && cp "$OUT"/served_*.png "$KEEP_SHOTS"/
exit $fail
