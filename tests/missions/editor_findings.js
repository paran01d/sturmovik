#!/usr/bin/env node
/* Ways a player could lose work in the served mission editor (cdp.js), one check each:
 *   node tests/missions/editor_findings.js CHROME URL MISSIONS-DIR MARKERS-FILE
 * The folder must hold truck-hunt.json and radar-photo.json; the server must be headless. */
"use strict";
const fs = require("fs");
const path = require("path");
const { browse, sleep } = require("./cdp.js");
const [chrome, url, dir, markers] = process.argv.slice(2);
let fail = 0;
const test = (n, c, d) => { if (c) console.log(n + " ok"); else { console.log(n + " FAIL: " + d); fail = 1; } };
const at = (n) => path.join(dir, n);
const read = (n) => { try { return fs.readFileSync(at(n)); } catch (e) { return null; } };
const json = (n) => { try { return JSON.parse(read(n)); } catch (e) { return {}; } };
const good = fs.readFileSync(at("truck-hunt.json"), "utf8");

browse(chrome, url, async ({ send, js, mouse, click, errors }) => {
  const until = async (e, ms) => { for (let t = 0; t < (ms || 5000); t += 100) { try { if (await js(e)) return true; } catch (x) { /* loading */ } await sleep(100); } return false; };
  const status = () => js("document.getElementById('status').textContent");
  const name = () => js("document.getElementById('sv-file').textContent");
  const press = (id) => js("document.getElementById('" + id + "').click(); true");
  const row = (n) => "document.querySelector('#sv-list li[data-name=\"" + n + "\"]')";
  const listed = (n) => until("!!" + row(n), 8000);
  const open = async (n) => { await listed(n); await js(row(n) + ".click(); true"); const r = await until("document.getElementById('sv-file').textContent === '" + n + "'", 3000); await sleep(400); return r; };
  const go = async () => { /* the tab is gone and back (its "leave?" question answered) */
    const nav = send("Page.navigate", { url });
    await sleep(700);
    await send("Page.handleJavaScriptDialog", { accept: true });
    await nav;
    await sleep(700);
    return until("!!(window.SU_EDITOR && SU_EDITOR.ready)", 8000);
  };
  const edit = (t) => js("SU_EDITOR.state.m.title = '" + t + "'; SU_EDITOR.setMission(SU_EDITOR.state.m); true");
  const slow = (method, ms) => js("window.realFetch = window.realFetch || window.fetch; window.fetch = async (u, o) => { if (o.method === '" + method + "') await new Promise((r) => setTimeout(r, " + ms + ")); return realFetch(u, o); }; true");
  const fast = () => js("window.fetch = window.realFetch || window.fetch; true");
  const dialogs = "window.answers = []; window.asked = []; window.confirm = (q) => { asked.push(q); return answers.length ? answers.shift() : true; }; window.prompt = (q, d) => { asked.push(q); return answers.length ? answers.shift() : d; };";
  const unload = () => js("(() => { const e = new Event('beforeunload', { cancelable: true }); window.dispatchEvent(e); return e.defaultPrevented; })()");
  await send("Page.enable");
  await send("Page.addScriptToEvaluateOnNewDocument", { source: dialogs });
  await js(dialogs + "true");
  await until("!!(window.SU_EDITOR && SU_EDITOR.ready)", 10000);

  /* 1: a file the page cannot show replaces nothing */
  for (const [n, t] of [["f1a", '{"objects": [null]}'], ["f1b", '{"objects": 5}'], ["f1c", '{"objectives": {}}'], ["f1d", '{"briefing": 7, "waypoints": [3]}']]) {
    fs.writeFileSync(at(n + ".json"), t);
    await open("truck-hunt.json");
    await open(n + ".json");
    const now = await name();
    await press("b-save");
    await sleep(400);
    test("finding1_" + n, now === "truck-hunt.json" && String(read(n + ".json")) === t && json("truck-hunt.json").title === "TRUCK HUNT", now + " / " + read(n + ".json"));
    fs.unlinkSync(at(n + ".json"));
  }
  /* 2: text being typed counts as unsaved, and Save takes it */
  await open("truck-hunt.json");
  await js("document.querySelector('#tabs button[data-tab=\"texts\"]').click(); document.querySelector('#panel textarea').focus(); true");
  await send("Input.insertText", { text: "TYPED " });
  test("finding2_warns", await unload(), "no warning while typing");
  test("finding2_dot", await js("!document.getElementById('sv-dot').hidden"), "no dot while typing");
  await press("b-save");
  await until("document.getElementById('sv-dot').hidden");
  test("finding2_saved", /TYPED/.test(String(json("truck-hunt.json").briefing)), "not saved");
  fs.writeFileSync(at("truck-hunt.json"), good);
  await js("answers = [true]; true");
  await open("radar-photo.json");
  await sleep(300);
  await open("truck-hunt.json");
  /* 3: an edit while Duplicate is under way */
  await slow("PUT", 700);
  await js("answers = ['f3']; true");
  await press("sv-dup");
  await sleep(250);
  await edit("LATER");
  await until("document.getElementById('sv-file').textContent === 'f3.json'");
  test("finding3", await js("SU_EDITOR.state.m.title === 'LATER' && SU_EDITOR.server.dirty()") && json("f3.json").title === "TRUCK HUNT", "the edit is lost or marked saved");
  await fast();
  await press("b-save");
  await until("document.getElementById('sv-dot').hidden");
  /* 4: switching missions while something is under way */
  await open("truck-hunt.json");
  await edit("SAVED ONE");
  await slow("PUT", 800);
  await press("b-save");
  await sleep(150);
  await js("answers = [true]; true");
  await open("radar-photo.json");
  await sleep(1000);
  await fast();
  await js("asked = []; true");
  const clean4 = await js("!SU_EDITOR.server.dirty()");
  await edit("PICTURE FOUR");
  await press("b-save");
  await until("document.getElementById('sv-dot').hidden");
  test("finding4_save", clean4 && !(await js("asked.length")) && json("radar-photo.json").title === "PICTURE FOUR" && json("truck-hunt.json").title === "SAVED ONE", clean4 + " " + await js("asked.join()"));
  await slow("GET", 800);
  await js("answers = [false]; asked = []; true");
  await js(row("truck-hunt.json") + ".click(); true");
  await sleep(150);
  await edit("WHILE LOADING");
  await sleep(1200);
  test("finding4_open", await name() === "radar-photo.json" && await js("SU_EDITOR.state.m.title") === "WHILE LOADING", await name());
  await fast();
  await js("answers = []; true");
  await open("f3.json");
  await slow("DELETE", 800);
  await press("sv-del");
  await sleep(150);
  await open("truck-hunt.json");
  await sleep(1200);
  test("finding4_delete", await name() === "truck-hunt.json" && read("f3.json") === null, await name());
  await fast();
  fs.writeFileSync(at("truck-hunt.json"), good);
  await open("radar-photo.json");
  await open("truck-hunt.json");
  /* 5: bytes that are not UTF-8 are never damaged */
  const latin = Buffer.from(good.replace('"author": "', '"author": "\xe9'), "latin1");
  fs.writeFileSync(at("f5.json"), latin);
  await open("f5.json");
  if (await name() === "f5.json") { await edit("X"); await press("b-save"); await sleep(400); }
  test("finding5", read("f5.json").equals(latin), "the bytes changed");
  test("finding5_says", /UTF-8/.test(await status()), await status());
  /* 7: a BOM */
  fs.writeFileSync(at("f7.json"), "﻿" + good);
  test("finding7", await open("f7.json"), await status());
  /* 8: a broken markers file doesn't stop the list */
  fs.writeFileSync(markers, "{");
  fs.writeFileSync(at("f8.json"), good);
  test("finding8", await listed("f8.json"), "not listed");
  fs.unlinkSync(markers);
  /* 13: one click opens a mission, also with an edit still in its field */
  await open("truck-hunt.json");
  await js("document.querySelector('#tabs button[data-tab=\"mission\"]').click(); const i = document.querySelector('#panel input'); i.focus(); i.select(); answers = []; true");
  await send("Input.insertText", { text: "EDITED" });
  const p = await js("(() => { const e = " + row("radar-photo.json") + "; e.scrollIntoView(); const r = e.getBoundingClientRect(); return { x: r.left + 60, y: r.top + 8 }; })()");
  await mouse("mousePressed", p.x, p.y);
  await sleep(150);
  await mouse("mouseReleased", p.x, p.y);
  test("finding13", await until("document.getElementById('sv-file').textContent === 'radar-photo.json'", 2000), await name());
  /* 6: unsaved work is offered again after the tab is gone */
  await open("truck-hunt.json");
  await edit("CRASHED");
  await sleep(300);
  await go();
  test("finding6", await js("SU_EDITOR.state.m.title") === "CRASHED" && await name() === "truck-hunt.json" && await js("SU_EDITOR.server.dirty()"), await name() + " " + await js("SU_EDITOR.state.m.title"));
  await press("b-save");
  await until("document.getElementById('sv-dot').hidden");
  test("finding6_saved", json("truck-hunt.json").title === "CRASHED" && !(await js("localStorage.getItem('su_served_draft')")), "draft kept");
  /* 10: Fly on a new mission saves it first */
  await js("answers = ['f10']; true");
  await press("sv-new");
  await until("document.getElementById('sv-file').textContent === 'f10.json'");
  await press("sv-fly");
  await sleep(600);
  test("finding10_new", read("f10.json") !== null, await status());
  for (const f of fs.readdirSync(dir)) if (f.endsWith(".json")) fs.renameSync(at(f), at(f + ".old"));
  await go();
  await press("sv-fly");
  await sleep(800);
  test("finding10_empty_folder", read("my mission.json") !== null, await status());
  test("findings_no_script_errors", !errors.length, errors.join("; "));
  await sleep(1500);
  await js("answers = [true]; document.getElementById('sv-close').click(); true");
  await sleep(500);
}).then(() => process.exit(fail), (e) => { console.log("editor_findings FAIL: " + e.message); process.exit(1); });
