/* Sturmovik mission editor: what the page can do when the game serves it (sturmovik
 * --mission-editor; docs/mission-editor.md): the missions folder in the sidebar, saving into it,
 * the game's own validation as you type, explore markers, and starting the game on the mission.
 * Opened as a file (or when the API does not answer) it does nothing, and the page saves by
 * download. Talks only to the server it came from. */
(function () {
  "use strict";
  if (!location.protocol.startsWith("http")) return;
  const E = window.SU_EDITOR, M = window.MissionModel, S = E.state, el = E.el;
  const $ = (id) => document.getElementById(id);

  /* the session's key: from the address the game printed, kept for a reload of this tab */
  let key = new URLSearchParams(location.search).get("key");
  try {
    if (key) sessionStorage.setItem("su_key", key);
    else key = sessionStorage.getItem("su_key");
  } catch (e) { /* no storage: the address has it */ }
  if (key) try { if (sessionStorage.getItem("su_key") === key) history.replaceState(null, "", location.pathname + location.hash); } catch (e) { /* stays in the address */ }

  class ApiError extends Error {
    constructor(code, data) { super((data && data.error) || "error " + code); this.code = code; this.data = data || {}; }
  }
  async function api(method, path, body, headers) {
    let r;
    try {
      r = await fetch("/api/" + path, { method, body, headers: { "X-Editor-Key": key || "", ...headers }, cache: "no-store" });
    } catch (e) { throw new ApiError(0, { error: "the game's editor server does not answer (stopped?)" }); }
    let d = null;
    try { d = await r.json(); } catch (e) { /* no body */ }
    if (!r.ok) throw new ApiError(r.status, d);
    return d;
  }
  const url = (name) => "missions/" + encodeURIComponent(name);
  const NAME = /^[A-Za-z0-9_-]([A-Za-z0-9 _-]{0,62}[A-Za-z0-9_-])?$/;

  let file = null; /* {name, etag (null: not saved yet)} */
  let saved = "";  /* its text as last saved or opened */
  let missions = [];
  let dirty = false;
  let busy = false;
  let offered = "";  /* the markers last seen, as text */
  let newMarkers = [];
  let stopped = false;

  const say = (e) => E.status(e.message, "bad");
  const text = () => M.formatMission(S.m);
  const guard = (f) => (...a) => Promise.resolve(f(...a)).catch(say); /* errors to the status line */

  /* ---- unsaved changes, live validation ---- */
  let timer = 0, seq = 0;
  function onChange() {
    dirty = text() !== saved || !file || !file.etag;
    title();
    clearTimeout(timer);
    timer = setTimeout(validate, 500);
  }
  function title() {
    $("sv-file").textContent = file ? file.name : "";
    $("sv-dot").hidden = !dirty;
    document.title = (dirty ? "* " : "") + (file ? file.name + " - " : "") + "Sturmovik Mission Editor";
    list();
  }
  async function validate() {
    const n = ++seq, t = text();
    try {
      const r = await api("POST", "validate", t);
      if (n !== seq) return; /* a newer one is under way */
      const lines = t.split("\n");
      E.setGame(r.valid ? [] : r.messages.map((m) => ({ ...m, source: m.line ? (lines[m.line - 1] || "").trim() : "" })));
    } catch (e) { if (n === seq) E.setGame(null); }
  }

  /* ---- the missions sidebar ---- */
  function list() {
    const ul = $("sv-list");
    ul.textContent = "";
    for (const m of missions) {
      const open = file && m.name === file.name;
      const stale = open && file.etag && m.etag && m.etag !== file.etag;
      ul.append(el("li", { class: (open ? "sel" : "") + (m.valid ? "" : " invalid"), "data-name": m.name,
        title: (m.valid ? m.title + " (" + m.year + ")" : m.reason) + "\n" + new Date(m.mtime * 1000).toLocaleString(),
        onclick: guard(() => m.editable ? openMission(m.name) : E.status(m.name + ": " + (m.reason || "the editor only opens names of letters, digits, spaces, _ and -"), "bad")) },
      el("span", { class: "mark" }, m.valid ? "✓" : "✗"),
      el("span", { class: "nm" }, m.name.replace(/\.json$/, ""), open && dirty ? el("span", { class: "dot-unsaved" }, " ●") : null,
        el("span", { class: "sub" }, stale ? "changed on disk" : m.valid ? m.title : m.reason))));
    }
    if (file && !missions.some((m) => m.name === file.name))
      ul.prepend(el("li", { class: "sel" }, el("span", { class: "mark" }, "•"), el("span", { class: "nm" }, file.name.replace(/\.json$/, ""),
        el("span", { class: "dot-unsaved" }, " ●"), el("span", { class: "sub" }, "not saved yet"))));
    if (!ul.childNodes.length) ul.append(el("li", { class: "hint" }, "No missions yet."));
  }
  async function refresh() {
    const now = (await api("GET", "missions")).missions;
    if (JSON.stringify(now) === JSON.stringify(missions)) return; /* (a rebuild would lose a click under way) */
    missions = now;
    list();
  }

  const leave = () => !dirty || confirm((file ? file.name : "The mission") + " has unsaved changes. Discard them?");
  function show(m, f) {
    m.objectives = m.objectives || []; /* (the panels fill these in) */
    m.debriefing = m.debriefing || {};
    file = f;
    saved = M.formatMission(m);
    dirty = !f.etag;
    seq++; /* an answer about the mission before is not for this one */
    E.setGame(null);
    E.setMission(m, f.name);
  }
  async function openMission(name) {
    if (!leave()) return;
    const before = text();
    const r = await api("GET", url(name));
    if (text() !== before && !leave()) return; /* edited while it loaded */
    let m;
    try { m = JSON.parse(r.text); } catch (e) { throw new Error(name + " is not JSON: " + e.message); }
    if (!m || typeof m !== "object" || Array.isArray(m)) throw new Error(name + " is not a mission");
    show(m, { name: r.name, etag: r.etag });
    E.status("opened " + name, "good");
  }
  function askName(what, proposal) {
    const n = prompt(what + " (letters, digits, spaces, _ and -):", proposal);
    if (n === null) return null;
    const t = n.trim().replace(/\.json$/i, "");
    if (!NAME.test(t)) { E.status("not a name: use 1 to 64 letters, digits, spaces, _ and -", "bad"); return null; }
    if (missions.some((m) => m.name.toLowerCase() === (t + ".json").toLowerCase())) { E.status(t + " exists already", "bad"); return null; }
    return t + ".json";
  }
  function newMission() {
    if (!leave()) return;
    const name = askName("Name of the new mission", "my mission");
    if (name) show(M.newMission(S.m.year), { name, etag: null });
  }
  function freeName(base) {
    base = base.replace(/\.json$/i, "").replace(/[^A-Za-z0-9 _-]/g, "-").trim().slice(0, 58) || "mission";
    const has = (n) => missions.some((m) => m.name.toLowerCase() === n.toLowerCase());
    let n = base + ".json";
    for (let i = 2; has(n); i++) n = base + " " + i + ".json";
    return n;
  }
  async function duplicate() {
    if (!file) return;
    const name = askName("Name of the copy", freeName(file.name.replace(/\.json$/, "").slice(0, 50) + " copy").replace(/\.json$/, ""));
    if (!name) return;
    const r = await api("PUT", url(name), text(), { "If-None-Match": "*" });
    show(JSON.parse(text()), { name, etag: r.etag });
    await refresh();
    E.status("copied to " + name, "good");
  }
  async function remove() {
    if (!file || !confirm("Delete " + file.name + "? This cannot be undone.")) return;
    if (file.etag) {
      try { await api("DELETE", url(file.name), undefined, { "If-Match": file.etag }); } catch (e) {
        if (e.code !== 409 || !e.data.exists) { if (e.code !== 404 && e.code !== 409) throw e; }
        else if (!confirm(file.name + " changed on disk since you opened it. Delete it anyway?")) return;
        else await api("DELETE", url(file.name), undefined, { "If-Match": e.data.etag });
      }
    }
    const gone = file.name;
    await refresh();
    show(M.newMission(S.m.year), { name: freeName("my mission"), etag: null });
    E.status("deleted " + gone, "good");
  }

  /* ---- saving ---- */
  async function save() {
    if (busy || stopped) return false;
    if (document.activeElement && document.activeElement !== document.body) document.activeElement.blur(); /* an edit still in its field */
    busy = true;
    try {
      if (!file) file = { name: freeName(S.filename), etag: null };
      const t = text(), f = file; /* (another mission may be opened while it saves) */
      let r, headers = f.etag ? { "If-Match": f.etag } : { "If-None-Match": "*" };
      for (;;) {
        try { r = await api("PUT", url(f.name), t, headers); break; } catch (e) {
          if (e.code !== 409) throw e;
          const q = e.data.exists ? (f.etag ? f.name + " changed on disk since you opened it." : f.name + " exists already.") + " Overwrite it with yours?"
            : f.name + " was deleted on disk. Write it again?";
          if (!confirm(q + "\n\n(Cancel: nothing is saved; open it again from the list to see the file on disk.)")) { E.status("not saved: " + e.message, "bad"); await refresh(); return false; }
          headers = e.data.exists ? { "If-Match": e.data.etag } : { "If-None-Match": "*" };
        }
      }
      f.etag = r.etag;
      if (file === f) {
        saved = t;
        dirty = text() !== saved;
        title();
      }
      E.status("saved " + f.name + (r.valid ? "" : " (not flyable yet: " + r.messages[0].text + ")"), r.valid ? "good" : "bad");
      await refresh();
      return true;
    } finally { busy = false; }
  }

  /* ---- fly, explore ---- */
  async function run(mode) {
    if (dirty && !(await save())) return;
    if (!file) return;
    const r = await api("POST", "run", JSON.stringify({ mode, mission: file.name }));
    E.status((mode === "fly" ? "flying " : "exploring ") + file.name + " (game " + r.pid + ")", "good");
  }

  /* ---- explore markers ---- */
  async function pollMarkers() {
    const d = await api("GET", "markers");
    const t = JSON.stringify(d.markers || []);
    if (t === offered) return;
    offered = t;
    newMarkers = M.importMarkers(JSON.stringify(d));
    $("sv-markers").hidden = !newMarkers.length;
    $("sv-import").textContent = "Import " + newMarkers.length + " explore marker" + (newMarkers.length === 1 ? "" : "s");
  }
  function importMarkers() {
    S.markers = newMarkers.slice();
    S.tab = "waypoints";
    E.panel();
    E.draw();
    E.status(S.markers.length + " markers imported", "good");
  }
  async function clearMarkers() {
    if (!confirm("Delete the explore markers file? This cannot be undone.")) return;
    await api("DELETE", "markers");
    S.markers = [];
    if (S.sel && S.sel.kind === "marker") S.sel = null;
    await pollMarkers();
    E.panel();
    E.draw();
  }

  async function close() {
    if (!leave()) return;
    stopped = true;
    dirty = false;
    try { await api("POST", "shutdown", ""); } catch (e) { if (e.code) { stopped = false; throw e; } /* else: gone already */ }
    document.body.textContent = "";
    document.body.append(el("div", { class: "overlay-msg", id: "sv-closed" }, el("h2", {}, "The mission editor has stopped"), el("p", {}, "You can close this tab.")));
  }

  async function start() {
    let info, parts;
    try {
      info = await api("GET", "info");
      parts = await Promise.all(info.years.map((y) => api("GET", "world/" + y)));
    } catch (e) {
      E.status(e.code === 401 ? "open the address the game printed (it has this session's key); saving goes by download" : e.message, "bad");
      return; /* as a static page */
    }
    const d = parts[0];
    for (const p of parts.slice(1)) { Object.assign(d.worlds, p.worlds); d.originals.push(...p.originals); }
    d.missions_dir = info.missions_dir, d.markers_file = info.markers_file, d.program = info.program || d.program;
    document.body.classList.add("served");
    $("b-save").textContent = "Save";
    $("b-save").title = "Save into the missions folder (Ctrl+S)";
    $("sv-dir").textContent = info.missions_dir;
    $("sv-dir").title = "Game data: " + info.data_dir + "\nsturmovik " + info.version;
    E.server = { save: guard(save), run: guard(run), newMission, dirty: () => dirty, leave,
      /* a mission from elsewhere (a file, an original): under a free name, not saved yet */
      adopt(m, name) { show(m, { name: freeName(name), etag: null }); },
      refresh: guard(refresh), poll: guard(pollMarkers), file: () => file };
    $("sv-new").onclick = newMission;
    $("sv-dup").onclick = guard(duplicate);
    $("sv-del").onclick = guard(remove);
    $("sv-fly").onclick = guard(() => run("fly"));
    $("sv-explore").onclick = guard(() => run("explore"));
    $("sv-import").onclick = importMarkers;
    $("sv-clear").onclick = guard(clearMarkers);
    $("sv-close").onclick = guard(close);
    document.addEventListener("keydown", (e) => {
      if ((e.ctrlKey || e.metaKey) && !e.altKey && e.key.toLowerCase() === "s") { e.preventDefault(); E.server.save(); }
    });
    window.addEventListener("beforeunload", (e) => { if (dirty) { e.preventDefault(); e.returnValue = ""; } });
    E.setData(d);
    await refresh();
    const last = missions.filter((m) => m.editable).sort((a, b) => b.mtime - a.mtime)[0];
    E.onChange.push(onChange);
    if (location.hash.includes("m=")) show(S.m, { name: freeName(S.filename), etag: null });
    else {
      show(M.newMission(1991), { name: freeName("my mission"), etag: null });
      dirty = false;
      if (last) await guard(() => openMission(last.name))();
    }
    let down = false;
    const tick = async () => {
      if (stopped) return;
      if (!document.hidden) {
        try { await pollMarkers(); await refresh(); if (down) { down = false; E.status("connected again", "good"); } } catch (e) {
          if (!e.code && !down) { down = true; E.status("the game's editor server has stopped: Copy JSON keeps your work", "bad"); }
        }
      }
      setTimeout(tick, 3000);
    };
    tick();
    E.ready = true;
  }
  E.started = start().catch(say);
})();
