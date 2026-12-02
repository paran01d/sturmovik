#!/usr/bin/env node
/* The mission editor page in a real browser (headless Chrome/Chromium, a private profile, driven
 * over the DevTools protocol with node's own WebSocket; nothing to install):
 *   node tests/missions/editor_ui.js CHROME EDITOR-DIR OUT-MISSION.json [SHOT.png]
 * EDITOR-DIR is where sturmovik --mission-editor --no-open put the page and its map data. With
 * the mouse and the keyboard as a player would: place a TRUCK from the palette, drag it, turn it,
 * add a waypoint, a destroy objective, texts, mark it a target; the mission the page then saves is
 * written to OUT-MISSION.json (for sturmovik --validate-mission). Prints "name ok" / "FAIL" lines. */
"use strict";
const fs = require("fs");
const path = require("path");
const { browse, sleep } = require("./cdp.js");

const [chrome, dir, outMission, shot] = process.argv.slice(2);
let fail = 0;
const ok = (n, d) => console.log(n + " ok" + (d ? " (" + d + ")" : ""));
const bad = (n, d) => { console.log(n + " FAIL: " + d); fail = 1; };

async function main() {
  await browse(chrome, "file://" + path.resolve(dir, "index.html") + "#fit=world", async ({ send, js, mouse, click, key, errors }) => {
    for (let i = 0; i < 50 && !(await js("!!(window.SU_EDITOR && SU_EDITOR.state.data)")); i++) await sleep(100);

    if (await js("SU_EDITOR.state.data.types.length > 50 && document.querySelectorAll('#palette button').length > 50")) ok("ui_map_data", "palette filled from the export");
    else bad("ui_map_data", "no map data in the page");
    await js("localStorage.clear(); SU_EDITOR.setMission(MissionModel.newMission(1991), 'ui-test.json'); true");
    /* the map: centre on Spremberg, zoomed in */
    const c = await js("(() => { const r = document.getElementById('map').getBoundingClientRect(); const s = SU_EDITOR.state; s.view.cx = 130680; s.view.cz = 95568; s.view.s = 0.2; SU_EDITOR.draw(); return {x: r.left + r.width / 2, y: r.top + r.height / 2}; })()");
    /* place a TRUCK: the palette, then the map */
    await js("document.querySelector('#palette button[data-type=\"TRUCK\"]').click(); true");
    await click(c.x + 100, c.y);
    let o = await js("SU_EDITOR.state.m.objects[0] || null");
    if (o && o.type === "TRUCK" && Math.abs(o.x - (130680 + 500)) <= 5 && Math.abs(o.z - 95568) <= 5) ok("ui_place", "TRUCK at " + o.x + "," + o.z);
    else bad("ui_place", JSON.stringify(o));
    /* back to select (Esc), drag it 40 px east and 20 px north, turn it twice with R */
    await key("Escape");
    await mouse("mousePressed", c.x + 100, c.y);
    for (let i = 1; i <= 4; i++) await mouse("mouseMoved", c.x + 100 + 10 * i, c.y - 5 * i);
    await mouse("mouseReleased", c.x + 140, c.y - 20);
    await sleep(50);
    await js("document.getElementById('map').focus(); true");
    await key("r");
    await key("r");
    o = await js("SU_EDITOR.state.m.objects[0]");
    if (Math.abs(o.x - (130680 + 700)) <= 5 && Math.abs(o.z - (95568 + 100)) <= 5 && o.heading === 30) ok("ui_drag_turn", o.x + "," + o.z + " heading " + o.heading);
    else bad("ui_drag_turn", JSON.stringify(o));
    /* its form: an id and the target box */
    await js("(() => { const i = [...document.querySelectorAll('#panel input[type=text]')][0]; i.value = 'convoy1'; i.dispatchEvent(new Event('change')); return true; })()");
    await js("(() => { const r = [...document.querySelectorAll('#panel label.row')].find((l) => l.textContent.startsWith('Target')); const b = r.querySelector('input'); b.click(); return true; })()");
    o = await js("SU_EDITOR.state.m.objects[0]");
    if (o.id === "convoy1" && o.target === true) ok("ui_form", "id and target set in the panel");
    else bad("ui_form", JSON.stringify(o));
    /* a waypoint with the tool */
    await js("document.querySelector('.modes button[data-mode=\"waypoint\"]').click(); true");
    await click(c.x - 60, c.y + 40);
    const w = await js("SU_EDITOR.state.m.waypoints");
    if (w.length === 1 && w[0].name === "WP1") ok("ui_waypoint", w[0].name + " at " + w[0].x + "," + w[0].z);
    else bad("ui_waypoint", JSON.stringify(w));
    /* an objective, the texts, the start and landing */
    await js("document.querySelector('#tabs button[data-tab=\"objectives\"]').click(); [...document.querySelectorAll('#panel button')].find((b) => b.textContent === '+ destroy').click(); true");
    await js("document.querySelector('#tabs button[data-tab=\"texts\"]').click(); const t = document.querySelectorAll('#panel textarea'); " +
      "['Destroy the truck at WP1.', 'Well done.', '', 'It got away.'].forEach((v, i) => { t[i].value = v; t[i].dispatchEvent(new Event('change')); }); true");
    await js("document.querySelector('#tabs button[data-tab=\"mission\"]').click(); const s = [...document.querySelectorAll('#panel select')]; " +
      "s[1].value = 'Brody Air Base'; s[1].dispatchEvent(new Event('change')); true");
    const probs = await js("document.getElementById('nprob').textContent");
    const m = await js("JSON.parse(MissionModel.formatMission(SU_EDITOR.state.m))");
    if (probs === "0" && m.objectives.length === 1 && m.start.airbase === "Brody Air Base") ok("ui_complete", "no problems in the page");
    else bad("ui_complete", "problems " + probs + ": " + JSON.stringify(await js("MissionModel.checkMission(SU_EDITOR.state.m, SU_EDITOR.state.data, window.MISSION_SCHEMA)")));
    fs.writeFileSync(outMission, await js("MissionModel.formatMission(SU_EDITOR.state.m)"));
    /* the Test tab shows the command lines with the file in the missions folder */
    await js("document.querySelector('#tabs button[data-tab=\"test\"]').click(); true");
    const cmds = await js("[...document.querySelectorAll('#panel code')].map((e) => e.textContent).join('\\n')");
    if (/--custom-mission .*ui-test\.json/.test(cmds) && /--explore .*ui-test\.json/.test(cmds)) ok("ui_test_tab");
    else bad("ui_test_tab", cmds);
    if (shot) {
      await js("document.querySelector('#tabs button[data-tab=\"objects\"]').click(); SU_EDITOR.state.sel = {kind: 'object', i: 0}; SU_EDITOR.panel(); SU_EDITOR.draw(); true");
      const img = await send("Page.captureScreenshot", { format: "png" });
      fs.writeFileSync(shot, Buffer.from(img.result.data, "base64"));
    }
    if (errors.length) bad("ui_no_script_errors", errors.join("; "));
    else ok("ui_no_script_errors");
  });
}

main().then(() => process.exit(fail), (e) => { console.log("editor_ui FAIL: " + e.message); process.exit(1); });
