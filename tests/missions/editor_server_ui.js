#!/usr/bin/env node
/* The mission editor served by the game, in a real browser (cdp.js):
 *   node tests/missions/editor_server_ui.js CHROME URL MISSIONS-DIR MARKERS-FILE [SHOT-PREFIX]
 * URL is the address sturmovik --mission-editor printed. Opens a mission from the sidebar, edits it,
 * saves with Ctrl+S (checked on disk), the conflict question, new / duplicate / delete, the game's
 * validation, markers, fly, close. The folder must hold truck-hunt.json and the server be headless. */
"use strict";
const fs = require("fs");
const path = require("path");
const { browse, sleep } = require("./cdp.js");
const [chrome, url, dir, markers, shot] = process.argv.slice(2);
let fail = 0;
const ok = (n, d) => console.log(n + " ok" + (d ? " (" + d + ")" : ""));
const bad = (n, d) => { console.log(n + " FAIL: " + d); fail = 1; };
const disk = (n) => { try { return JSON.parse(fs.readFileSync(path.join(dir, n), "utf8")); } catch (e) { return null; } };

browse(chrome, url, async ({ send, js, key, errors }) => {
  const until = async (expr, ms) => {
    for (let t = 0; t < (ms || 8000); t += 100) { if (await js(expr)) return true; await sleep(100); }
    return false;
  };
  const click = (id) => js("document.getElementById('" + id + "').click(); true");
  const snap = async (n) => { if (shot) fs.writeFileSync(shot + n + ".png", Buffer.from((await send("Page.captureScreenshot", { format: "png" })).result.data, "base64")); };
  const status = () => js("(document.getElementById('status') || {}).textContent");
  const test = (name, cond, d) => (cond ? ok(name, typeof cond === "string" ? cond : "") : bad(name, d));
  const open = async (n) => {
    await js("document.querySelector('#sv-list li[data-name=\"" + n + "\"]').click(); true");
    return until("document.getElementById('sv-file').textContent === '" + n + "'");
  };
  test("served_start", await until("!!(window.SU_EDITOR && SU_EDITOR.ready && SU_EDITOR.server)"), await status());
  test("served_key_hidden", await js("!location.search.includes('key')"), await js("location.href"));
  test("served_map_data", await js("Object.keys(SU_EDITOR.state.data.worlds).sort().join() === '1991,1992,1993' && SU_EDITOR.state.data.originals.length === 31"),
    await js("Object.keys(SU_EDITOR.state.data.worlds).join() + ' ' + SU_EDITOR.state.data.originals.length"));
  await js("window.answers = []; window.asked = []; window.confirm = (q) => { asked.push(q); return answers.length ? answers.shift() : true; };" +
    "window.prompt = (q, d) => { asked.push(q); return answers.length ? answers.shift() : d; }; true");
  test("served_open", await open("truck-hunt.json"), await status());
  test("served_game_ok", await until("SU_EDITOR.state.m.title && document.getElementById('nprob').textContent === '0'"), "problems");
  const clean = await js("document.getElementById('sv-dot').hidden");
  for (const t of ["objectives", "texts", "waypoints", "test"]) await js("document.querySelector('#tabs button[data-tab=\"" + t + "\"]').click(); true");
  test("served_open_is_clean", clean && await js("document.getElementById('sv-dot').hidden && !SU_EDITOR.server.dirty()"), "unsaved dot on an unchanged mission");
  /* edit the title in its field; Ctrl+S with the field still focused saves it */
  await js("document.querySelector('#tabs button[data-tab=\"mission\"]').click(); const i = document.querySelector('#panel input'); i.focus(); i.value = 'SERVED HUNT'; i.dispatchEvent(new Event('change')); true");
  test("served_dot", await js("!document.getElementById('sv-dot').hidden && document.title.startsWith('*')"), "no unsaved dot");
  await snap("unsaved");
  await key("s", 2);
  test("served_ctrl_s", await until("document.getElementById('sv-dot').hidden") && disk("truck-hunt.json").title === "SERVED HUNT", await status());
  await snap("saved");
  /* changed behind its back: the question; no: the file stays, yes: ours */
  fs.writeFileSync(path.join(dir, "truck-hunt.json"), JSON.stringify({ ...disk("truck-hunt.json"), title: "ON DISK" }));
  await js("SU_EDITOR.state.m.title = 'MINE'; SU_EDITOR.setMission(SU_EDITOR.state.m); asked = []; answers = [false]; true");
  await click("b-save");
  await until("/not saved/.test(document.getElementById('status').textContent)");
  test("served_conflict_cancel", /changed on disk/.test(await js("asked.join()")) && disk("truck-hunt.json").title === "ON DISK", await js("asked.join()"));
  await js("answers = [true]; true");
  await click("b-save");
  test("served_conflict_overwrite", await until("document.getElementById('sv-dot').hidden") && disk("truck-hunt.json").title === "MINE", await status());
  /* duplicate, new, delete */
  await js("answers = ['ui copy']; true");
  await click("sv-dup");
  test("served_duplicate", await until("document.getElementById('sv-file').textContent === 'ui copy.json'") && disk("ui copy.json") && disk("ui copy.json").title === "MINE", await status());
  await js("answers = [true]; asked = []; true");
  await click("sv-del");
  await until("!document.querySelector('#sv-list li[data-name=\"ui copy.json\"]')");
  test("served_delete", disk("ui copy.json") === null && /Delete ui copy/.test(await js("asked.join()")), await status());
  await js("answers = [true, 'ui new']; true");
  await click("sv-new");
  await until("document.getElementById('sv-file').textContent === 'ui new.json'");
  await js("answers = []; true");
  /* the game's validation, live: an object type only the game knows to be wrong */
  await js("SU_EDITOR.state.m.objects = [{type: 'TRUK', x: 131072, z: 95000}]; SU_EDITOR.setMission(SU_EDITOR.state.m, 'ui new.json'); document.querySelector('#tabs button[data-tab=\"problems\"]').click(); true");
  test("served_validation", await until("(() => { const p = document.querySelector('#panel .prob.game'); return p && /line \\d+/.test(p.textContent) && p.querySelector('pre'); })()"),
    await js("document.getElementById('panel').textContent"));
  await snap("validation");
  await click("b-save");
  await until("document.getElementById('sv-dot').hidden");
  test("served_new_saved", disk("ui new.json") !== null && disk("ui new.json").objects[0].type === "TRUK", await status());
  /* markers dropped meanwhile by the game */
  fs.writeFileSync(markers, JSON.stringify({ format: 1, markers: [{ name: "MARK 1", year: 1991, x: 131072, z: 95000, alt: 100, heading: 0, course: 0 }] }));
  const offered = await until("!document.getElementById('sv-markers').hidden");
  if (offered) await click("sv-import");
  test("served_markers", offered && await js("SU_EDITOR.state.markers.length === 1 && SU_EDITOR.state.tab === 'waypoints'"), "not offered");
  await snap("markers");
  await click("sv-clear");
  test("served_markers_clear", await until("document.getElementById('sv-markers').hidden") && !fs.existsSync(markers), "still there");
  /* fly: an unsaved change is saved first */
  test("served_open_again", await open("truck-hunt.json"), await status());
  await js("SU_EDITOR.state.m.title = 'FLY THIS'; SU_EDITOR.setMission(SU_EDITOR.state.m); true");
  await click("sv-fly");
  test("served_fly", await until("/^flying truck-hunt.json \\(game \\d+\\)/.test(document.getElementById('status').textContent)") && disk("truck-hunt.json").title === "FLY THIS", await status());
  test("served_no_script_errors", !errors.length, errors.join("; "));
  await sleep(1500); /* (the headless game ends by itself) */
  await click("sv-close");
  test("served_close", await until("!!document.getElementById('sv-closed')"), await status());
}).then(() => process.exit(fail), (e) => { console.log("editor_server_ui FAIL: " + e.message); process.exit(1); });
