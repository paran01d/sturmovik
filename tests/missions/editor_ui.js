#!/usr/bin/env node
/* The mission editor page in a real browser (headless Chrome/Chromium, a private profile, driven
 * over the DevTools protocol with node's own WebSocket; nothing to install):
 *   node tests/missions/editor_ui.js CHROME EDITOR-DIR OUT-MISSION.json [SHOT.png]
 * EDITOR-DIR is where sturmovik --mission-editor --no-open put the page and its map data. With
 * the mouse and the keyboard as a player would: place a TRUCK from the palette, drag it, turn it,
 * add a waypoint, a destroy objective, texts, mark it a target; the mission the page then saves is
 * written to OUT-MISSION.json (for sturmovik --validate-mission). Prints "name ok" / "FAIL" lines. */
"use strict";
const { spawn } = require("child_process");
const fs = require("fs");
const os = require("os");
const path = require("path");

const [chrome, dir, outMission, shot] = process.argv.slice(2);
let fail = 0;
const ok = (n, d) => console.log(n + " ok" + (d ? " (" + d + ")" : ""));
const bad = (n, d) => { console.log(n + " FAIL: " + d); fail = 1; };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function main() {
  const prof = fs.mkdtempSync(path.join(os.tmpdir(), "su-editor-"));
  const proc = spawn(chrome, ["--headless=new", "--disable-gpu", "--no-first-run", "--no-default-browser-check",
    "--user-data-dir=" + prof, "--remote-debugging-port=0", "--window-size=1500,900", "--hide-scrollbars",
    "file://" + path.resolve(dir, "index.html") + "#fit=world"], { stdio: "ignore" });
  const cleanup = async () => {
    try { proc.kill("SIGKILL"); } catch (e) { /* gone */ }
    for (let i = 0; i < 20; i++) { /* (the browser may still be writing its profile) */
      try { fs.rmSync(prof, { recursive: true, force: true }); return; } catch (e) { await sleep(100); }
    }
  };
  try {
    let port = null;
    for (let i = 0; i < 100 && !port; i++) {
      await sleep(100);
      try { port = fs.readFileSync(path.join(prof, "DevToolsActivePort"), "utf8").split("\n")[0]; } catch (e) { /* not yet */ }
    }
    if (!port) throw new Error("the browser did not start");
    let target = null;
    for (let i = 0; i < 50 && !target; i++) {
      const list = await (await fetch("http://127.0.0.1:" + port + "/json")).json();
      target = list.find((t) => t.type === "page" && t.url.startsWith("file:"));
      if (!target) await sleep(100);
    }
    const ws = new WebSocket(target.webSocketDebuggerUrl);
    await new Promise((r, j) => { ws.onopen = r; ws.onerror = j; });
    let id = 0;
    const pending = new Map();
    const errors = [];
    ws.onmessage = (m) => {
      const msg = JSON.parse(m.data);
      if (msg.id && pending.has(msg.id)) { pending.get(msg.id)(msg); pending.delete(msg.id); }
      if (msg.method === "Runtime.exceptionThrown") errors.push(msg.params.exceptionDetails.exception?.description || msg.params.exceptionDetails.text);
    };
    const send = (method, params) => new Promise((r) => { const i = ++id; pending.set(i, r); ws.send(JSON.stringify({ id: i, method, params: params || {} })); });
    const js = async (expr) => {
      const r = await send("Runtime.evaluate", { expression: expr, returnByValue: true, awaitPromise: true });
      if (r.result.exceptionDetails) throw new Error(expr + ": " + (r.result.exceptionDetails.exception?.description || "error"));
      return r.result.result.value;
    };
    const mouse = async (type, x, y) => send("Input.dispatchMouseEvent", { type, x, y, button: "left", clickCount: 1 });
    const click = async (x, y) => { await mouse("mousePressed", x, y); await mouse("mouseReleased", x, y); await sleep(50); };
    const key = async (k) => { /* a character (r), or a named key (Escape) */
      const named = k.length > 1, vk = named ? { Escape: 27, Delete: 46 }[k] : k.toUpperCase().charCodeAt(0);
      await send("Input.dispatchKeyEvent", named ? { type: "rawKeyDown", key: k, code: k, windowsVirtualKeyCode: vk }
        : { type: "keyDown", key: k, text: k, windowsVirtualKeyCode: vk });
      await send("Input.dispatchKeyEvent", { type: "keyUp", key: k, code: named ? k : "Key" + k.toUpperCase(), windowsVirtualKeyCode: vk });
      await sleep(50);
    };
    await send("Runtime.enable");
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
    ws.close();
  } finally {
    await cleanup();
  }
}

main().then(() => process.exit(fail), (e) => { console.log("editor_ui FAIL: " + e.message); process.exit(1); });
