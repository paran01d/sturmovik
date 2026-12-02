/* A page in a headless Chrome/Chromium (a private profile, removed afterwards) driven over the
 * DevTools protocol with node's own WebSocket; used by editor_ui.js and editor_server_ui.js. */
"use strict";
const { spawn } = require("child_process");
const fs = require("fs");
const os = require("os");
const path = require("path");

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

/* open url, run f({send, js, mouse, click, key, errors}), close the browser (by its process) */
async function browse(chrome, url, f) {
  const prof = fs.mkdtempSync(path.join(os.tmpdir(), "su-editor-"));
  const proc = spawn(chrome, ["--headless=new", "--disable-gpu", "--no-first-run", "--no-default-browser-check",
    "--user-data-dir=" + prof, "--remote-debugging-port=0", "--window-size=1500,900", "--hide-scrollbars", url], { stdio: "ignore" });
  const ended = new Promise((r) => proc.once("exit", r));
  let ws = null;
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
      target = list.find((t) => t.type === "page" && t.url.startsWith(url.slice(0, 16)));
      if (!target) await sleep(100);
    }
    if (!target) throw new Error("the page did not open");
    ws = new WebSocket(target.webSocketDebuggerUrl);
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
    const key = async (k, modifiers) => { /* a character (r), or a named key (Escape); modifiers: 2 = Ctrl */
      const named = k.length > 1, vk = named ? { Escape: 27, Delete: 46 }[k] : k.toUpperCase().charCodeAt(0);
      const code = named ? k : "Key" + k.toUpperCase();
      await send("Input.dispatchKeyEvent", named || modifiers ? { type: "rawKeyDown", key: k, code, modifiers, windowsVirtualKeyCode: vk }
        : { type: "keyDown", key: k, text: k, windowsVirtualKeyCode: vk });
      await send("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, modifiers, windowsVirtualKeyCode: vk });
      await sleep(50);
    };
    await send("Runtime.enable");
    await f({ send, js, mouse, click, key, errors });
  } finally {
    if (ws) ws.close();
    try { proc.kill("SIGKILL"); } catch (e) { /* gone */ }
    await Promise.race([ended, sleep(5000)]);
    for (let i = 0; i < 20; i++) { /* (its helpers may still be writing the profile) */
      try { fs.rmSync(prof, { recursive: true, force: true }); break; } catch (e) { await sleep(100); }
    }
  }
}

module.exports = { browse, sleep };
