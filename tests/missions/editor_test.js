#!/usr/bin/env node
/* The mission editor's logic (tools/mission-editor/model.js) under node, against the map data the
 * game exported from the player's files:
 *   node tests/missions/editor_test.js EDITOR-DATA(.js|.json) MARKERS.json
 * Checks: the editor's loader accepts the export (types, the three worlds with their layers, the
 * originals); the examples and test missions pass its checks (no problems); its own checks catch
 * the bad files the game rejects for references; a mission survives formatMission and reading
 * back; explore markers import; an original imports into a mission whose only problem is its
 * missing objectives; schema.js is docs/formats/custom-mission.schema.json. Prints "name ok" /
 * "name FAIL: ..." lines; exit 1 on a failure. */
"use strict";
const fs = require("fs");
const path = require("path");
const ROOT = path.join(__dirname, "..", "..");
const ED = path.join(ROOT, "tools", "mission-editor");
globalThis.validateSchema = require(path.join(ED, "jsonschema.js")).validateSchema;
const M = require(path.join(ED, "model.js"));
const schema = JSON.parse(fs.readFileSync(path.join(ROOT, "docs", "formats", "custom-mission.schema.json"), "utf8"));

let fail = 0;
const ok = (n, d) => console.log(n + " ok" + (d ? " (" + d + ")" : ""));
const bad = (n, d) => { console.log(n + " FAIL: " + d); fail = 1; };
const read = (p) => fs.readFileSync(p, "utf8");
/* JSON with the keys sorted: the same mission whatever the key order */
const canon = (x) => Array.isArray(x) ? "[" + x.map(canon).join(",") + "]"
  : x && typeof x === "object" ? "{" + Object.keys(x).sort().map((k) => JSON.stringify(k) + ":" + canon(x[k])).join(",") + "}"
  : JSON.stringify(x);

/* schema.js is the schema */
{
  const js = read(path.join(ED, "schema.js"));
  const body = js.slice(js.indexOf("=") + 1).trim().replace(/;$/, "");
  if (JSON.stringify(JSON.parse(body)) === JSON.stringify(schema)) ok("schema_js_copy");
  else bad("schema_js_copy", "tools/mission-editor/schema.js differs from docs/formats/custom-mission.schema.json");
}

let data = null;
try {
  data = M.parseDataFile(read(process.argv[2]));
  const ys = Object.keys(data.worlds).sort().join(",");
  const w = data.worlds["1991"];
  const kinds = new Set(data.types.map((t) => t.kind));
  if (ys === "1991,1992,1993" && data.types.length > 50 && kinds.size === 5 && w.airbases.length === 3 && w.places.length > 50 &&
      w.roads.length > 20 && w.rivers.length > 20 && w.lakes.length > 0 && w.forests.length > 0 && w.towns.length > 0 &&
      data.types.some((t) => t.name === "TRUCK" && t.kind === "vehicle" && t.enemy) && M.findAirbase(w, "Brody"))
    ok("data_loads", data.types.length + " types; 1991: " + w.airbases.length + " air bases, " + w.places.length + " places, " +
      w.roads.length + " roads, " + w.rivers.length + " rivers, " + w.lakes.length + " lakes, " + w.forests.length + " forests, " +
      w.towns.length + " towns");
  else bad("data_loads", "years " + ys + ", " + data.types.length + " types, kinds " + [...kinds] + ", 1991 keys " + Object.keys(w || {}));
} catch (e) {
  bad("data_loads", e.message);
}

const missions = [path.join(ROOT, "docs", "examples", "truck-hunt.json"), path.join(ROOT, "docs", "examples", "radar-photo.json"),
  path.join(__dirname, "pickup.json"), path.join(__dirname, "hostile.json")];
for (const f of missions) {
  const m = JSON.parse(read(f));
  const errs = M.checkMission(m, data, schema);
  if (errs.length) bad("check_" + path.basename(f, ".json"), errs.map((e) => e.path + ": " + e.message).join("; "));
  else ok("check_" + path.basename(f, ".json"));
  const again = JSON.parse(M.formatMission(m));
  if (canon(again) === canon(m))
    ok("roundtrip_" + path.basename(f, ".json"));
  else bad("roundtrip_" + path.basename(f, ".json"), "formatMission changed the mission");
}
/* positions resolve: Spremberg + offsets, near another object, near the start (named) */
{
  const m = JSON.parse(read(missions[0]));
  const w = M.worldOf(data, 1991);
  const t1 = M.resolvePos(m, w, m.objects[0]), s60 = M.resolvePos(m, w, m.objects[3]);
  if (t1 && t1.x === 131180 && t1.z === 95868 && s60 && s60.x === 131320 - 300 && s60.z === 95868 + 250) ok("resolve_positions");
  else bad("resolve_positions", JSON.stringify([t1, s60]));
  const p = JSON.parse(read(missions[2]));
  const h = M.resolvePos(p, w, p.objects[0]);
  if (h && h.x === 235354 - 150 && h.z === 182340 + 200) ok("resolve_near_start");
  else bad("resolve_near_start", JSON.stringify(h));
}
/* the editor's own checks find the reference errors the game reports */
const want = { "bad-ref": "convoy", "unknown-type": "TRUK", "unknown-place": "Atlantis", "landing-start": "start's",
  "too-many-waypoints": "two between", "bad-placeholder": "placeholder", "pickup-not-helicopter": "not a helicopter",
  "variant-texts": "3 texts for 2 variants", "typo-key": "unknown key", "no-format": "format", "half-position": "goes with x" };
for (const [n, s] of Object.entries(want)) {
  const m = JSON.parse(read(path.join(__dirname, "bad", n + ".json")));
  const errs = M.checkMission(m, data, schema);
  if (errs.some((e) => (e.path + ": " + e.message).includes(s))) ok("catches_" + n);
  else bad("catches_" + n, "no problem mentioning '" + s + "': " + JSON.stringify(errs));
}
/* explore markers */
try {
  const k = M.importMarkers(read(process.argv[3]));
  if (k.length >= 1 && typeof k[0].x === "number" && /^MARK /.test(k[0].name)) ok("markers_import", k.length + " markers");
  else bad("markers_import", JSON.stringify(k));
} catch (e) {
  bad("markers_import", e.message);
}
/* an original as a starting point */
if (data && Array.isArray(data.originals) && data.originals.length === 31) {
  const tanks = data.originals.find((o) => o.file === "TANKS.S");
  const m = M.fromOriginal(tanks);
  const errs = M.checkMission(m, data, schema);
  const left = errs.filter((e) => !/^objectives/.test(e.path));
  const targets = m.objects.filter((o) => o.target).length;
  if (!left.length && errs.length && m.variants === 2 && targets >= 4 && /\{place:0\}/.test(JSON.stringify(m.briefing)))
    ok("original_import", "TANKS.S: " + m.objects.length + " objects, " + targets + " targets, 2 variants; only the objectives to set");
  else bad("original_import", JSON.stringify(left.slice(0, 4)) + " / " + m.objects.length + " objects, " + targets + " targets, variants " + m.variants);
} else bad("original_import", "no originals in the data");
{ /* ids and objectives */
  const m = M.newMission(1991);
  m.objects = [{ id: "truck-1", type: "TRUCK", x: 0, z: 0 }, { id: "a", type: "TRUCK", x: 0, z: 0, group: "g" }, { id: "b", type: "TRUCK", near: "a", group: "g", target: true }];
  m.objectives = [{ type: "destroy" }, { type: "protect", objects: "g", pickup: { by: "a", at: "W" } }, { type: "photograph", target: "a" }];
  const hits = (g) => m.objects.filter((o) => M.goalHas(g, o)).map((o) => o.id).join();
  const links = m.objectives.map(hits).join("|");
  const free = [M.freeId(m, "TRUCK"), M.freeId(m, "MAN WITH AK-47"), M.freeId(m, "?")].join();
  M.renameId(m, m.objects[1], "lead");
  const r = [m.objects[2].near, m.objectives[1].objects, m.objectives[1].pickup.by, m.objectives[2].target].join();
  m.objects[0].id = "x"; m.objects[1].group = "x"; m.objectives[2].target = "x";
  M.renameId(m, m.objects[0], "y"); /* "x" is still a group: its users keep it */
  if (links === "b|a,b|a" && free === "truck-2,man-with-ak-47-1,object-1" && r === "lead,g,lead,lead" && m.objectives[2].target === "x") ok("object_links");
  else bad("object_links", [links, free, r, m.objectives[2].target].join(" / "));
}
process.exit(fail);
