/* Sturmovik mission editor: the page (index.html). The model (positions, checks, the file's text)
 * is model.js; the map data comes from the player's own game files (sturmovik --mission-editor /
 * --export-world). Served by the game, server.js adds its missions folder, its own checks and the
 * game itself; opened as a file it works alone and saves by download. No build step. */
(function () {
  "use strict";
  const M = window.MissionModel;
  const $ = (id) => document.getElementById(id);
  const el = (tag, attrs, ...kids) => {
    const e = document.createElement(tag);
    for (const [k, v] of Object.entries(attrs || {})) {
      if (k === "class") e.className = v;
      else if (k.startsWith("on")) e.addEventListener(k.slice(2), v);
      else if (v !== undefined && v !== null && v !== false) e.setAttribute(k, v === true ? "" : v);
    }
    for (const k of kids.flat()) if (k !== null && k !== undefined) e.append(k.nodeType ? k : document.createTextNode(String(k)));
    return e;
  };

  const KIND_COL = { aircraft: "#7fc4ff", helicopter: "#a4e0ff", vehicle: "#e8c46a", building: "#d9d2c3", scenery: "#7fbf7f" };
  const S = {
    data: window.SU_EDITOR_DATA || null,
    m: M.newMission(1991),
    goal: -1, /* the objective whose objects are ringed on the map */
    pick: null, /* picking on the map: {g, obj, key} (obj[key] = the clicked object's id) */
    sel: null, /* {kind: "object" | "waypoint" | "marker", i} */
    mode: "select",
    placeType: null,
    variant: -1,
    view: { cx: 131072, cz: 131072, s: 0.003 },
    markers: [],
    layers: { grid: true, forests: true, lakes: true, rivers: true, roads: true, towns: true, places: true, airfields: true,
      objects: true, waypoints: true, markers: true },
    tab: "mission",
    filename: "my-mission.json",
  };
  const LS = (() => { try { return window.localStorage; } catch (e) { return null; } })();
  const store = (k, v) => { try { if (LS) LS.setItem("su_editor_" + k, v); } catch (e) { /* private mode */ } };
  const load = (k) => { try { return LS ? LS.getItem("su_editor_" + k) : null; } catch (e) { return null; } };

  /* ---------------------------------------------------------------- status, changes */
  function status(msg, cls) {
    const s = $("status");
    s.textContent = msg;
    s.className = cls || "";
  }
  let problems = [];
  let game = null; /* served: the game's own check: [] = flyable, [{line, text, source}], null = not known */
  const onChange = []; /* server.js: called after every change */
  function badge() {
    const b = $("nprob"), n = problems.length + (game ? game.length : 0);
    b.textContent = n;
    b.className = "badge" + (n ? " bad" : "");
  }
  function setGame(list) {
    game = list;
    badge();
    if (S.tab === "problems") panel();
  }
  function changed(redrawPanel) {
    problems = M.checkMission(S.m, S.data, window.MISSION_SCHEMA);
    badge();
    store("draft", JSON.stringify(S.m));
    for (const f of onChange) f();
    draw();
    if (redrawPanel !== false) panel();
  }
  const world = () => M.worldOf(S.data, S.m.year);

  /* ---------------------------------------------------------------- map */
  const cv = $("map"), cx = cv.getContext("2d");
  let W = 0, H = 0, dpr = 1;
  function resize() {
    const r = cv.getBoundingClientRect();
    dpr = window.devicePixelRatio || 1;
    W = Math.max(1, r.width), H = Math.max(1, r.height);
    cv.width = Math.round(W * dpr), cv.height = Math.round(H * dpr);
    draw();
  }
  const sx = (x) => (x - S.view.cx) * S.view.s + W / 2;
  const sy = (z) => H / 2 - (z - S.view.cz) * S.view.s;
  const wx = (px) => (px - W / 2) / S.view.s + S.view.cx;
  const wz = (py) => (H / 2 - py) / S.view.s + S.view.cz;

  function fitWorld() {
    const w = world();
    const b = (w && w.bounds) || [0, 0, 262144, 262144];
    S.view.cx = (b[0] + b[2]) / 2, S.view.cz = (b[1] + b[3]) / 2;
    S.view.s = Math.min(W / (b[2] - b[0]), H / (b[3] - b[1])) * 0.95 || 0.003;
  }

  /* the view on the mission's objects and waypoints (or the world when they have none) */
  function fitMission() {
    const pts = [];
    for (const o of S.m.objects || []) { const p = objPos(o); if (p) pts.push(p); }
    for (const w of S.m.waypoints || []) { const p = M.resolvePos(S.m, world(), w); if (p) pts.push(p); }
    if (!pts.length) { fitWorld(); return; }
    const xs = pts.map((p) => p.x), zs = pts.map((p) => p.z);
    const x0 = Math.min(...xs), x1 = Math.max(...xs), z0 = Math.min(...zs), z1 = Math.max(...zs);
    S.view.cx = (x0 + x1) / 2, S.view.cz = (z0 + z1) / 2;
    S.view.s = Math.min(0.3, Math.min(W / Math.max(1500, (x1 - x0) * 1.6), H / Math.max(1500, (z1 - z0) * 1.6)));
  }

  function poly(flat, fill, stroke) {
    if (!flat || flat.length < 4) return;
    cx.beginPath();
    cx.moveTo(sx(flat[0]), sy(flat[1]));
    for (let i = 2; i < flat.length; i += 2) cx.lineTo(sx(flat[i]), sy(flat[i + 1]));
    cx.closePath();
    if (fill) { cx.fillStyle = fill; cx.fill(); }
    if (stroke) { cx.strokeStyle = stroke; cx.stroke(); }
  }
  function segs(list, col, width) {
    cx.strokeStyle = col;
    cx.lineWidth = width;
    cx.beginPath();
    for (const s of list || []) {
      cx.moveTo(sx(s[0]), sy(s[1]));
      for (let i = 2; i < s.length; i += 2) cx.lineTo(sx(s[i]), sy(s[i + 1]));
    }
    cx.stroke();
    cx.lineWidth = 1;
  }
  function label(text, x, y, col, bold) {
    cx.font = (bold ? "600 " : "") + "11px system-ui, sans-serif";
    cx.lineWidth = 3;
    cx.strokeStyle = "rgba(0,0,0,.65)";
    cx.strokeText(text, x, y);
    cx.fillStyle = col;
    cx.fillText(text, x, y);
    cx.lineWidth = 1;
  }

  function typeInfo(name) {
    return S.data ? S.data.types.find((t) => t.name.toLowerCase() === String(name || "").toLowerCase()) : null;
  }

  function objPos(o) { return M.resolvePos(S.m, world(), o); }

  function drawObject(o, i) {
    const p = objPos(o);
    if (!p) return;
    const x = sx(p.x), y = sy(p.z);
    const t = typeInfo(o.type) || { kind: "vehicle", enemy: true };
    const sel = S.sel && S.sel.kind === "object" && S.sel.i === i;
    const g = S.tab === "objectives" ? (S.m.objectives || [])[S.goal] : null;
    const inGoal = !!g && M.goalHas(g, o);
    const r = 6;
    cx.save();
    cx.translate(x, y);
    cx.rotate((-(o.heading || 0) * Math.PI) / 180); /* a heading turns the model's nose (+z, north) towards the west */
    cx.fillStyle = o.friendly || !t.enemy ? "#6fb3ff" : "#ff6b5a";
    cx.strokeStyle = "#111";
    cx.beginPath();
    if (t.kind === "aircraft") { cx.moveTo(0, -r - 2); cx.lineTo(r, r); cx.lineTo(-r, r); cx.closePath(); }
    else if (t.kind === "helicopter") cx.arc(0, 0, r - 1, 0, Math.PI * 2);
    else if (t.kind === "building") { cx.rect(-r, -r + 2, 2 * r, 2 * r - 2); }
    else if (t.kind === "scenery") { cx.moveTo(0, -r); cx.lineTo(r, 0); cx.lineTo(0, r); cx.lineTo(-r, 0); cx.closePath(); cx.fillStyle = "#86c986"; }
    else { cx.rect(-r + 1, -r + 1, 2 * r - 2, 2 * r - 2); cx.moveTo(0, 0); }
    cx.fill();
    if (o.min_tier) cx.setLineDash([2, 2]);
    cx.stroke();
    cx.setLineDash([]);
    if (t.kind !== "helicopter" && t.kind !== "scenery") { /* heading tick */
      cx.beginPath(); cx.moveTo(0, 0); cx.lineTo(0, -r - 5); cx.strokeStyle = "#fff"; cx.stroke();
    }
    cx.restore();
    if (o.target) { cx.strokeStyle = "#ffd84a"; cx.lineWidth = 2; cx.beginPath(); cx.arc(x, y, r + 4, 0, Math.PI * 2); cx.stroke(); cx.lineWidth = 1; }
    if (inGoal) { cx.strokeStyle = "#3fe0ff"; cx.lineWidth = 3; cx.beginPath(); cx.arc(x, y, r + 8, 0, Math.PI * 2); cx.stroke(); cx.lineWidth = 1; }
    if (sel) { cx.strokeStyle = "#fff"; cx.setLineDash([3, 3]); cx.strokeRect(x - r - 7, y - r - 7, 2 * r + 14, 2 * r + 14); cx.setLineDash([]); }
    if (S.view.s > 0.03 || sel || inGoal) label(o.id || o.type, x + r + 4, y + 4, "#fff");
  }

  function drawWaypoint(w, i, n) {
    const p = M.resolvePos(S.m, world(), w);
    if (!p) return;
    const x = sx(p.x), y = sy(p.z);
    const sel = S.sel && S.sel.kind === "waypoint" && S.sel.i === i;
    cx.fillStyle = "#f4f4f4";
    cx.strokeStyle = sel ? "#ffd84a" : "#000";
    cx.lineWidth = sel ? 3 : 1.5;
    cx.beginPath(); cx.moveTo(x, y - 9); cx.lineTo(x + 7, y); cx.lineTo(x, y + 9); cx.lineTo(x - 7, y); cx.closePath();
    cx.fill(); cx.stroke();
    cx.lineWidth = 1;
    cx.fillStyle = "#000";
    cx.font = "700 10px system-ui, sans-serif";
    cx.fillText(String(n), x - 3, y + 4);
    label(w.name, x + 10, y + 4, "#fff", true);
  }

  function draw() {
    cx.setTransform(dpr, 0, 0, dpr, 0, 0);
    cx.fillStyle = "#24442b";
    cx.fillRect(0, 0, W, H);
    const w = world();
    $("nodata").style.display = S.data ? "none" : "block";
    if (w) {
      const L = S.layers;
      const b = w.bounds || [0, 0, 262144, 262144];
      cx.strokeStyle = "rgba(0,0,0,.4)";
      cx.strokeRect(sx(b[0]), sy(b[3]), (b[2] - b[0]) * S.view.s, (b[3] - b[1]) * S.view.s);
      if (L.grid) { /* 10 000 units */
        cx.strokeStyle = "rgba(255,255,255,.06)";
        cx.beginPath();
        for (let g = Math.ceil(b[0] / 10000) * 10000; g <= b[2]; g += 10000) { cx.moveTo(sx(g), sy(b[1])); cx.lineTo(sx(g), sy(b[3])); }
        for (let g = Math.ceil(b[1] / 10000) * 10000; g <= b[3]; g += 10000) { cx.moveTo(sx(b[0]), sy(g)); cx.lineTo(sx(b[2]), sy(g)); }
        cx.stroke();
      }
      if (L.forests) { for (const p of w.forests || []) poly(p, "#1f5a2a"); for (const p of w.hills || []) poly(p, "#5a5434"); }
      if (L.lakes) for (const p of w.lakes || []) poly(p, "#3b6fd0");
      if (L.rivers) segs(w.rivers, "#4f86ec", Math.min(8, Math.max(2, 400 * S.view.s)));
      if (L.roads) segs(w.roads, "#1b1b1b", Math.min(5, Math.max(1.5, 200 * S.view.s)));
      if (L.towns) for (const p of w.towns || []) poly(p, "rgba(196,160,128,.45)", "rgba(90,60,40,.6)");
      if (L.airfields) {
        for (const p of w.runways || []) poly(p, "#bfbfbf", "#666");
        for (const a of w.airbases || []) {
          const x = sx(a.x), y = sy(a.z);
          cx.fillStyle = "#4aa3ff"; cx.strokeStyle = "#fff"; cx.fillRect(x - 5, y - 5, 10, 10); cx.strokeRect(x - 5, y - 5, 10, 10);
          label(a.name, x + 8, y - 6, "#bfe0ff", true);
        }
        for (const a of w.airfields || []) {
          const x = sx(a.x), y = sy(a.z);
          cx.strokeStyle = "#ffb0a0"; cx.strokeRect(x - 4, y - 4, 8, 8);
          if (S.view.s > 0.006) label(a.name, x + 7, y - 5, "#ffd0c4");
        }
      }
      if (L.places) {
        const seen = new Set();
        for (const p of w.places || []) {
          if (p.type !== 1 || !p.name || seen.has(p.name)) continue;
          seen.add(p.name);
          const x = sx(p.x), y = sy(p.z);
          cx.fillStyle = "#ffe066"; cx.beginPath(); cx.arc(x, y, 2.5, 0, Math.PI * 2); cx.fill();
          label(p.name, x + 5, y - 4, "#fff3b0");
        }
      }
      const st = M.startPos(S.m, w);
      if (st) { cx.strokeStyle = "#7dff8a"; cx.lineWidth = 2; cx.beginPath(); cx.arc(sx(st.x), sy(st.z), 11, 0, Math.PI * 2); cx.stroke(); cx.lineWidth = 1; label("START", sx(st.x) + 13, sy(st.z) + 14, "#7dff8a", true); }
      const lab = S.m.landing && S.m.landing.airbase && S.m.landing.airbase !== "random" ? M.findAirbase(w, S.m.landing.airbase) : null;
      if (lab) { cx.strokeStyle = "#ffb347"; cx.lineWidth = 2; cx.beginPath(); cx.arc(sx(lab.x), sy(lab.z), 11, 0, Math.PI * 2); cx.stroke(); cx.lineWidth = 1; label("LANDING", sx(lab.x) + 13, sy(lab.z) + 14, "#ffb347", true); }
      if (L.markers) S.markers.forEach((k, i) => {
        const x = sx(k.x), y = sy(k.z);
        const sel = S.sel && S.sel.kind === "marker" && S.sel.i === i;
        cx.fillStyle = "#ff5ad1"; cx.beginPath(); cx.arc(x, y - 8, 5, 0, Math.PI * 2); cx.fill();
        cx.strokeStyle = sel ? "#fff" : "#000"; cx.beginPath(); cx.moveTo(x, y); cx.lineTo(x, y - 3); cx.stroke(); cx.stroke();
        label(k.name, x + 7, y - 6, "#ffc2ef");
      });
    }
    if (S.layers.objects) (S.m.objects || []).forEach((o, i) => { if (M.inVariant(o, S.variant)) drawObject(o, i); });
    if (S.layers.waypoints) {
      let n = 1;
      (S.m.waypoints || []).forEach((wp, i) => { if (M.inVariant(wp, S.variant)) drawWaypoint(wp, i, n++); });
    }
  }

  /* hit test: the object / waypoint / marker under a screen point */
  function hit(px, py) {
    const near = (p) => p && Math.abs(sx(p.x) - px) <= 9 && Math.abs(sy(p.z) - py) <= 9;
    const wps = S.m.waypoints || [];
    for (let i = wps.length - 1; i >= 0; i--)
      if (S.layers.waypoints && M.inVariant(wps[i], S.variant) && near(M.resolvePos(S.m, world(), wps[i]))) return { kind: "waypoint", i };
    const objs = S.m.objects || [];
    for (let i = objs.length - 1; i >= 0; i--)
      if (S.layers.objects && M.inVariant(objs[i], S.variant) && near(objPos(objs[i]))) return { kind: "object", i };
    for (let i = S.markers.length - 1; i >= 0; i--) if (S.layers.markers && near(S.markers[i])) return { kind: "marker", i };
    return null;
  }

  /* move an item to world point (x, z): its own kind of position kept (dx/dz updated) */
  function moveTo(item, x, z) {
    x = Math.round(x), z = Math.round(z);
    const base = M.resolvePos(S.m, world(), { ...item, dx: 0, dz: 0, x: undefined, z: undefined });
    if ((item.location || item.near) && base) {
      item.dx = x - base.x, item.dz = z - base.z;
      if (!item.dx) delete item.dx;
      if (!item.dz) delete item.dz;
    } else {
      delete item.location; delete item.near; delete item.dx; delete item.dz;
      item.x = x, item.z = z;
    }
  }

  let drag = null;
  cv.addEventListener("mousedown", (e) => {
    cv.focus();
    const r = cv.getBoundingClientRect(), px = e.clientX - r.left, py = e.clientY - r.top;
    const x = Math.round(wx(px)), z = Math.round(wz(py));
    if (e.button === 0 && S.mode === "place" && S.placeType) {
      const o = { id: M.freeId(S.m, S.placeType), type: S.placeType, x, z };
      if (S.variant >= 0) o.variants = [S.variant];
      S.m.objects = S.m.objects || [];
      S.m.objects.push(o);
      S.sel = { kind: "object", i: S.m.objects.length - 1 };
      S.tab = "objects";
      changed();
      return;
    }
    if (e.button === 0 && S.mode === "waypoint") {
      S.m.waypoints = S.m.waypoints || [];
      let n = S.m.waypoints.length + 1;
      while (S.m.waypoints.some((w) => w.name === "WP" + n)) n++;
      const w = { name: "WP" + n, x, z };
      if (S.variant >= 0) w.variants = [S.variant];
      S.m.waypoints.push(w);
      S.sel = { kind: "waypoint", i: S.m.waypoints.length - 1 };
      S.tab = "waypoints";
      setMode("select");
      changed();
      return;
    }
    const h = e.button === 0 ? hit(px, py) : null;
    if (S.mode === "pick" && e.button === 0 && h) {
      if (h.kind === "object") picked(S.m.objects[h.i]);
      else status("That is not an object: click an object, or press Esc to cancel", "bad");
      return;
    }
    if (h) {
      S.sel = h;
      S.tab = h.kind === "object" ? "objects" : "waypoints";
      drag = h.kind === "marker" ? null : { item: h.kind === "object" ? S.m.objects[h.i] : S.m.waypoints[h.i], moved: false };
      panel();
      draw();
    } else {
      drag = { pan: true, px, py, cx: S.view.cx, cz: S.view.cz };
    }
  });
  window.addEventListener("mousemove", (e) => {
    const r = cv.getBoundingClientRect(), px = e.clientX - r.left, py = e.clientY - r.top;
    if (px >= 0 && py >= 0 && px <= W && py <= H) $("coords").textContent = "x " + Math.round(wx(px)) + "   z " + Math.round(wz(py));
    if (!drag) return;
    if (drag.pan) {
      S.view.cx = drag.cx - (px - drag.px) / S.view.s;
      S.view.cz = drag.cz + (py - drag.py) / S.view.s;
      draw();
    } else {
      moveTo(drag.item, wx(px), wz(py));
      drag.moved = true;
      draw();
    }
  });
  window.addEventListener("mouseup", () => {
    if (drag && !drag.pan && drag.moved) changed();
    drag = null;
  });
  cv.addEventListener("wheel", (e) => {
    e.preventDefault();
    const r = cv.getBoundingClientRect(), px = e.clientX - r.left, py = e.clientY - r.top;
    const x = wx(px), z = wz(py);
    S.view.s = Math.min(2, Math.max(0.0005, S.view.s * (e.deltaY < 0 ? 1.25 : 0.8)));
    S.view.cx = x - (px - W / 2) / S.view.s;
    S.view.cz = z + (py - H / 2) / S.view.s;
    draw();
  }, { passive: false });
  cv.addEventListener("keydown", (e) => {
    const o = S.sel && S.sel.kind === "object" ? S.m.objects[S.sel.i] : null;
    if (e.key === "Escape") { if (S.mode === "pick") status("Pick cancelled"); setMode("select"); S.sel = null; panel(); draw(); }
    else if ((e.key === "Delete" || e.key === "Backspace") && S.sel && S.sel.kind !== "marker") {
      removeSelected();
    } else if (o && (e.key === "r" || e.key === "e")) {
      o.heading = (((o.heading || 0) + (e.key === "r" ? 15 : -15)) % 360 + 360) % 360;
      if (!o.heading) delete o.heading;
      changed();
    } else if (e.key === "+" || e.key === "=") { S.view.s *= 1.25; draw(); }
    else if (e.key === "-") { S.view.s *= 0.8; draw(); }
    else return;
    e.preventDefault();
  });

  function removeSelected() {
    if (!S.sel) return;
    if (S.sel.kind === "object") S.m.objects.splice(S.sel.i, 1);
    else if (S.sel.kind === "waypoint") S.m.waypoints.splice(S.sel.i, 1);
    S.sel = null;
    changed();
  }

  /* "Pick on map": the next object clicked becomes obj[key] of objective g */
  function startPick(g, obj, key) {
    if (document.activeElement && document.activeElement !== document.body) document.activeElement.blur(); /* a field being typed in commits first */
    S.goal = (S.m.objectives || []).indexOf(g);
    setMode("pick");
    S.pick = { g, obj, key };
    status("Click an object on the map (Esc cancels)", "good");
    panel();
    draw();
    cv.focus();
  }
  function picked(o) {
    const p = S.pick;
    setMode("select");
    if (!p || !(S.m.objectives || []).includes(p.g)) { panel(); return; } /* another mission was opened meanwhile */
    if (!o.id) o.id = M.freeId(S.m, o.type);
    p.obj[p.key] = o.id;
    S.sel = { kind: "object", i: S.m.objects.indexOf(o) };
    status("Linked to " + o.id, "good");
    changed();
  }

  function setMode(mode, type) {
    if (mode !== "pick") S.pick = null;
    S.mode = mode;
    S.placeType = type || null;
    for (const b of document.querySelectorAll(".modes button")) b.classList.toggle("on", b.dataset.mode === mode);
    for (const b of document.querySelectorAll("#palette button")) b.classList.toggle("on", mode === "place" && b.dataset.type === type);
    cv.style.cursor = mode === "select" ? "default" : "crosshair";
  }

  /* ---------------------------------------------------------------- left side */
  function palette() {
    const box = $("palette");
    box.textContent = "";
    if (!S.data) { box.append(el("p", { class: "hint" }, "Load your map data to get the object types.")); return; }
    const f = $("pal-filter").value.trim().toLowerCase();
    const kinds = ["aircraft", "helicopter", "vehicle", "building", "scenery"];
    for (const k of kinds) {
      const ts = S.data.types.filter((t) => t.kind === k && (!f || t.name.toLowerCase().includes(f)));
      if (!ts.length) continue;
      box.append(el("div", { class: "kind" }, k));
      for (const t of ts)
        box.append(el("button", { "data-type": t.name, title: (t.enemy ? "enemy " : "friendly ") + k + " (type " + t.type + ")",
          onclick: () => setMode("place", t.name) },
        el("span", { class: "dot", style: "background:" + (k === "scenery" ? KIND_COL.scenery : t.enemy ? "#ff6b5a" : "#6fb3ff") }), t.name));
    }
    setMode(S.mode, S.placeType);
  }

  function layers() {
    const box = $("layers");
    box.textContent = "";
    for (const k of Object.keys(S.layers))
      box.append(el("label", {}, el("input", { type: "checkbox", checked: S.layers[k], onchange: (e) => { S.layers[k] = e.target.checked; draw(); } }), " " + k));
    const sv = $("s-variant");
    sv.textContent = "";
    sv.append(el("option", { value: -1 }, "all"));
    for (let v = 0; v < M.nVariants(S.m); v++) sv.append(el("option", { value: v, selected: S.variant === v }, "variant " + v));
  }

  function originals() {
    const s = $("s-original");
    s.textContent = "";
    s.append(el("option", { value: "" }, "Import original..."));
    for (const [i, o] of ((S.data && S.data.originals) || []).entries())
      s.append(el("option", { value: i }, o.year + " " + o.file + ": " + o.menu));
    s.disabled = !(S.data && S.data.originals && S.data.originals.length);
  }

  /* ---------------------------------------------------------------- right side */
  function field(labelText, input, help) {
    return el("label", { class: "row", title: help || "" }, el("span", {}, labelText), input);
  }
  function text(obj, key, opts) {
    opts = opts || {};
    return el("input", { type: "text", value: obj[key] === undefined ? "" : obj[key], maxlength: opts.max, placeholder: opts.ph || "",
      onchange: (e) => { const v = e.target.value; if (v === "" && !opts.keepEmpty) delete obj[key]; else obj[key] = opts.upper ? v.toUpperCase() : v; changed(); } });
  }
  function num(obj, key, opts) {
    opts = opts || {};
    return el("input", { type: "number", value: obj[key] === undefined ? "" : obj[key], step: opts.step || 1, min: opts.min, max: opts.max,
      onchange: (e) => { const v = e.target.value; if (v === "") delete obj[key]; else obj[key] = Number(v); changed(); } });
  }
  function check(obj, key) {
    return el("input", { type: "checkbox", checked: !!obj[key], onchange: (e) => { if (e.target.checked) obj[key] = true; else delete obj[key]; changed(); } });
  }
  function select(obj, key, options, onset) {
    const cur = obj[key] === undefined ? "" : String(obj[key]);
    return el("select", { onchange: (e) => { onset ? onset(e.target.value) : (e.target.value === "" ? delete obj[key] : (obj[key] = e.target.value)); changed(); } },
      options.map(([v, t]) => el("option", { value: v, selected: String(v) === cur }, t)));
  }
  function variantsBox(item) {
    const n = M.nVariants(S.m);
    if (n < 2) return null;
    const box = el("span", {});
    for (let v = 0; v < n; v++)
      box.append(el("label", {}, el("input", { type: "checkbox", checked: !item.variants || item.variants.includes(v), onchange: (e) => {
        let vs = item.variants ? item.variants.slice() : [...Array(n).keys()];
        vs = e.target.checked ? [...new Set([...vs, v])].sort() : vs.filter((x) => x !== v);
        if (vs.length === n || !vs.length) delete item.variants; else item.variants = vs;
        changed();
      } }), " " + v + " "));
    return field("Variants", box, "The random variants it is in");
  }
  function airbaseOptions(withRandom, extra) {
    const w = world();
    const o = withRandom ? [["random", "random (as the originals)"]] : [];
    for (const a of (w && w.airbases) || []) o.push([a.name, a.name]);
    return o.concat(extra || []);
  }
  function placeNames() {
    const w = world();
    return [...new Set(((w && w.places) || []).filter((p) => p.name).map((p) => p.name))].sort();
  }

  function positionFields(item) {
    const how = item.location !== undefined ? "location" : item.near !== undefined ? "near" : "xz";
    const box = [];
    box.push(field("Position", select({ how }, "how", [["xz", "x / z (world units)"], ["location", "a place + offset"], ["near", "near start / an object + offset"]], (v) => {
      const p = M.resolvePos(S.m, world(), item) || { x: Math.round(S.view.cx), z: Math.round(S.view.cz) };
      delete item.x; delete item.z; delete item.location; delete item.near; delete item.dx; delete item.dz;
      if (v === "xz") item.x = p.x, item.z = p.z;
      else if (v === "location") { item.location = placeNames()[0] || ""; moveTo(item, p.x, p.z); }
      else { item.near = "start"; moveTo(item, p.x, p.z); }
    })));
    if (how === "xz") { box.push(field("x (east)", num(item, "x"))); box.push(field("z (north)", num(item, "z"))); }
    else {
      if (how === "location") box.push(field("Place", select(item, "location", placeNames().map((n) => [n, n]))));
      else box.push(field("Near", select(item, "near", [["start", "the start's air base"]].concat((S.m.objects || []).filter((o) => o.id && o !== item).map((o) => [o.id, o.id])))));
      box.push(field("dx (east)", num(item, "dx")));
      box.push(field("dz (north)", num(item, "dz")));
    }
    box.push(field("Altitude", num(item, "alt", { min: 0, max: 60000 }), "Above the ground (aircraft in the air)"));
    return box;
  }

  function list(items, kind, labelOf) {
    const ul = el("ul", { class: "list" });
    items.forEach((it, i) => {
      if (!M.inVariant(it, S.variant)) return;
      const sel = S.sel && S.sel.kind === kind && S.sel.i === i;
      ul.append(el("li", { class: sel ? "sel" : "", onclick: () => { S.sel = { kind, i }; const p = M.resolvePos(S.m, world(), it); if (p) { S.view.cx = p.x; S.view.cz = p.z; } panel(); draw(); } }, ...labelOf(it, i)));
    });
    return ul;
  }

  /* the numbers of the objectives that include an object */
  function usedBy(o) { return (S.m.objectives || []).map((g, i) => (M.goalHas(g, o) ? i + 1 : 0)).filter(Boolean); }
  function usage(o) {
    const used = usedBy(o);
    if (!used.length) return el("p", { class: "hint linked" }, "No objective uses this object");
    return el("p", { class: "hint linked" }, "Used by ", ...used.map((n) => el("button", { onclick: () => { S.goal = n - 1; S.tab = "objectives"; panel(); draw(); } },
      "objective " + n + ": " + S.m.objectives[n - 1].type)));
  }

  const TABS = {
    mission() {
      const m = S.m;
      return [
        field("Title", text(m, "title", { max: 47, upper: true, keepEmpty: true }), "The in-game title"),
        field("Menu name", text(m, "menu_name", { max: 44 }), "The Custom missions list's text"),
        field("Year", select(m, "year", [[1991, "1991"], [1992, "1992"], [1993, "1993"]], (v) => { m.year = Number(v); fitWorld(); })),
        field("Variants", num(m, "variants", { min: 0, max: 8 }), "Random variants (2..8); empty: none"),
        field("Start", select(m, "start", airbaseOptions(true), (v) => { m.start = { airbase: v }; })),
        field("Landing", select({ v: m.landing ? m.landing.airbase || "wp:" + m.landing.waypoint : "random" }, "v",
          airbaseOptions(true, (m.waypoints || []).map((w) => ["wp:" + w.name, "waypoint " + w.name])), (v) => {
            if (v === "random") delete m.landing; else m.landing = v.startsWith("wp:") ? { waypoint: v.slice(3) } : { airbase: v };
          })),
        field("Random objects", el("span", {}, el("input", { type: "checkbox", checked: m.populate !== false, onchange: (e) => { if (e.target.checked) delete m.populate; else m.populate = false; changed(); } }), " the world's own (populate)")),
        field("Author", text(m, "author")),
        field("Notes", text(m, "notes")),
        el("p", { class: "hint" }, "The landing can't be the start's air base: the flight ends 4 s after the aircraft stands still at the landing point."),
      ];
    },
    objects() {
      const objs = S.m.objects || [];
      const out = [el("p", { class: "hint" }, "Pick a type on the left and click the map to place it. Drag to move; R / E turn 15 degrees; Delete removes.")];
      out.push(list(objs, "object", (o) => [el("span", {}, o.id || "(" + o.type + ")"), el("span", { class: "k" }, o.id ? o.type : ""), usedBy(o).length ? el("span", { class: "k" }, "objective " + usedBy(o).join(", ")) : o.target ? el("span", { class: "k" }, "target") : null]));
      const o = S.sel && S.sel.kind === "object" ? objs[S.sel.i] : null;
      if (!o) return out;
      const types = S.data ? S.data.types.map((t) => [t.name, t.name + " (" + t.kind + ")"]) : [[o.type, o.type]];
      if (!types.some(([n]) => n === o.type)) types.unshift([o.type, o.type + " (unknown)"]);
      out.push(el("div", { class: "card" }, el("h3", {}, "objects[" + S.sel.i + "]"),
        field("Id", el("input", { type: "text", value: o.id || "", maxlength: 39, placeholder: "a name for objectives to use",
          onchange: (e) => { M.renameId(S.m, o, e.target.value); changed(); } }), "The name objectives use for this object; renaming it updates them"),
        usage(o),
        field("Type", select(o, "type", types)),
        ...positionFields(o),
        field("Heading", num(o, "heading", { min: -360, max: 360 }), "Degrees"),
        field("Counts as a target", check(o, "target"), "Counted by a Destroy objective set to \"every target\" (attr 0x85). Objects an objective names directly don't need it."),
        field("Friendly", check(o, "friendly"), "On the player's side (attr 0x87)"),
        field("Group", text(o, "group", { max: 39, ph: "same name = one group" }), "Give several objects the same group to link them all to one objective"),
        field("Difficulty", select(o, "min_tier", [["", "always"], ["1", "tier 1 and up (0x82)"], ["3", "tier 3 and up (0x83)"]], (v) => { if (v) o.min_tier = Number(v); else delete o.min_tier; })),
        field("Slot", select(o, "slot", [["", "none"], ...[0, 1, 2, 3, 4].map((s) => [s, "slot " + s + "  {place:" + s + "}"])], (v) => { if (v === "") delete o.slot; else o.slot = Number(v); })),
        variantsBox(o),
        el("div", { class: "row" },
          el("button", { onclick: () => { const c = JSON.parse(JSON.stringify(o)); c.id = M.freeId(S.m, o.type); if (typeof c.x === "number") { c.x += 150; } else c.dx = (c.dx || 0) + 150; S.m.objects.splice(S.sel.i + 1, 0, c); S.sel.i++; changed(); } }, "Duplicate"),
          el("button", { class: "danger", onclick: removeSelected }, "Delete"))));
      return out;
    },
    waypoints() {
      const wps = S.m.waypoints || [];
      const out = [el("p", { class: "hint" }, "TAKEOFF and LANDING are added by the game; up to two between them in each variant. Use the Waypoint tool and click the map.")];
      out.push(list(wps, "waypoint", (w, i) => [el("span", {}, (i + 1) + ". " + w.name)]));
      const w = S.sel && S.sel.kind === "waypoint" ? wps[S.sel.i] : null;
      if (w) out.push(el("div", { class: "card" }, el("h3", {}, "waypoints[" + S.sel.i + "]"),
        field("Name", text(w, "name", { max: 15, upper: true, keepEmpty: true })),
        ...positionFields(w),
        variantsBox(w),
        el("div", { class: "row" },
          el("button", { onclick: () => { if (S.sel.i > 0) { wps.splice(S.sel.i - 1, 0, wps.splice(S.sel.i, 1)[0]); S.sel.i--; changed(); } } }, "Up"),
          el("button", { onclick: () => { if (S.sel.i < wps.length - 1) { wps.splice(S.sel.i + 1, 0, wps.splice(S.sel.i, 1)[0]); S.sel.i++; changed(); } } }, "Down"),
          el("button", { class: "danger", onclick: removeSelected }, "Delete"))));
      if (S.markers.length) {
        out.push(el("h2", {}, "Explore markers"));
        const ul = el("ul", { class: "list" });
        S.markers.forEach((k, i) => ul.append(el("li", { class: S.sel && S.sel.kind === "marker" && S.sel.i === i ? "sel" : "" },
          el("span", { onclick: () => { S.sel = { kind: "marker", i }; S.view.cx = k.x; S.view.cz = k.z; panel(); draw(); } }, k.name + (k.year ? " (" + k.year + ")" : "")),
          el("button", { title: "A waypoint here", onclick: () => { S.m.waypoints = S.m.waypoints || []; S.m.waypoints.push({ name: k.name.toUpperCase().slice(0, 15), x: k.x, z: k.z }); changed(); } }, "+ waypoint"),
          el("button", { title: "The selected palette type here (or a TRUCK)", onclick: () => { S.m.objects = S.m.objects || []; const type = S.placeType || "TRUCK", o = { id: M.freeId(S.m, type), type, x: k.x, z: k.z }; if (k.heading) o.heading = k.heading; S.m.objects.push(o); changed(); } }, "+ object"))));
        out.push(ul);
      }
      return out;
    },
    objectives() {
      const gs = S.m.objectives || (S.m.objectives = []);
      const objs = S.m.objects || [];
      const groups = [...new Set(objs.map((o) => o.group).filter(Boolean))];
      const names = [...new Map(objs.filter((o) => o.id && !groups.includes(o.id)).map((o) => [o.id, o.id + " (" + o.type + ")"]))]
        .concat(groups.map((k) => [k, "group " + k + " (" + objs.filter((o) => o.group === k || o.id === k).length + " objects)"]));
      const ids = names.map(([v]) => v);
      const wpn = (S.m.waypoints || []).map((w) => [w.name, w.name]);
      const idOpts = (cur, extra) => { const o = (extra || []).concat(names); if (cur && !o.some(([v]) => v === cur)) o.unshift([cur, cur + " (missing)"]); return o; };
      const out = [el("p", { class: "hint" }, "Success: every objective done. Partial: some done or partly done. Failure: a required one failed, or nothing done.")];
      out.push(el("p", { class: "hint" }, "Link an objective to an object: choose its Id in the list, or press Pick on map and click it. Click an objective to ring its objects on the map."));
      const link = (g, obj, key, sel) => el("span", { class: "link" }, sel, el("button", { class: S.pick && S.pick.obj === obj && S.pick.key === key ? "on" : "",
        title: "Then click the object on the map", onmousedown: (e) => e.preventDefault() /* keeps the focus: a blur would rebuild the panel under the click */, onclick: () => startPick(g, obj, key) }, "Pick on map"));
      gs.forEach((g, i) => {
        const rows = [];
        if (g.type === "destroy") {
          rows.push(field("Destroy", link(g, g, "targets", select(g, "targets", idOpts(g.targets === "all" ? "" : g.targets, [["", "every object that counts as a target"]])))));
          rows.push(field("Count", num(g, "count", { min: 0 }), "Kills for success (empty: all)"));
          rows.push(field("Partial at", num(g, "partial", { min: 0 }), "Kills for a partial success (default 1)"));
        } else if (g.type === "photograph") {
          rows.push(field("Photograph", link(g, g, "target", select(g, "target", idOpts(g.target, [["", "- choose an object -"]])))));
          rows.push(field("Photos", num(g, "photos", { min: 1, max: 100 }), "Camera shots of it locked (default 8)"));
          rows.push(field("Intact", select({ v: g.intact === false ? "0" : "1" }, "v", [["1", "must survive"], ["0", "may be destroyed"]], (v) => { if (v === "0") g.intact = false; else delete g.intact; })));
        } else if (g.type === "protect") {
          rows.push(field("Protect", link(g, g, "objects", select(g, "objects", idOpts(g.objects, [["", "- choose an object -"]])))));
          rows.push(field("Pickup", el("input", { type: "checkbox", checked: !!g.pickup, onchange: (e) => { if (e.target.checked) g.pickup = { by: "", at: (wpn[0] || [""])[0] }; else delete g.pickup; changed(); } }), "A helicopter flies to a waypoint, lands, waits and flies home"));
          if (g.pickup) {
            rows.push(field("Helicopter", link(g, g.pickup, "by", select(g.pickup, "by", idOpts(g.pickup.by, [["", "-"]])))));
            rows.push(field("At waypoint", select(g.pickup, "at", wpn)));
            rows.push(field("Wait (s)", num(g.pickup, "wait", { min: 0, max: 600 })));
          }
        } else if (g.type === "land") {
          rows.push(field("At waypoint", select(g, "waypoint", [["", "the landing point"]].concat(wpn))));
        }
        rows.push(field("Required", select({ v: g.required === undefined ? "" : String(g.required) }, "v", [["", "default (" + (g.type === "protect" ? "yes" : "no") + ")"], ["true", "yes: failing it fails the mission"], ["false", "no"]], (v) => { if (v === "") delete g.required; else g.required = v === "true"; })));
        const n = objs.filter((o) => M.goalHas(g, o)).length;
        if (M.goalKey(g)) rows.push(el("p", { class: "hint linked" }, n ? "Linked to " + n + (n === 1 ? " object" : " objects") : "Not linked to any object yet"));
        out.push(el("div", { class: "card goal" + (S.goal === i ? " on" : ""), onmousedown: (e) => {
          S.goal = i;
          for (const c of document.querySelectorAll("#panel .goal")) c.classList.toggle("on", c === e.currentTarget);
          draw();
        } }, el("h3", {}, (i + 1) + ". " + g.type, " ", el("button", { class: "danger", onclick: () => { gs.splice(i, 1); S.goal = -1; changed(); } }, "Remove")), ...rows));
      });
      out.push(el("div", { class: "row" }, ...["destroy", "photograph", "protect", "land"].map((t) => el("button", { onclick: () => {
        const g = { type: t };
        const own = S.sel && S.sel.kind === "object" && objs[S.sel.i] && objs[S.sel.i].id; /* the selected object, if any */
        if (t === "photograph") g.target = own || ids[0] || "";
        if (t === "protect") g.objects = own || ids[0] || "";
        gs.push(g);
        S.goal = gs.length - 1;
        changed();
      } }, "+ " + t))));
      return out;
    },
    texts() {
      const m = S.m, nv = M.nVariants(m);
      const out = [el("p", { class: "hint" }, "Plain ASCII. A blank line starts a paragraph. {place:N} is mission slot N's place, {start} and {landing} the air bases; {{ is a brace. Up to 1200 characters.")];
      const area = (obj, key, title) => {
        const t = el("textarea", { onchange: (e) => { obj[key] = e.target.value; changed(); }, oninput: (e) => { cnt.textContent = e.target.value.length + " / 1200"; cnt.className = "count" + (e.target.value.length > 1200 || /[^\x20-\x7e\n]/.test(e.target.value) ? " bad" : ""); } });
        t.value = obj[key] || "";
        const cnt = el("div", { class: "count" }, t.value.length + " / 1200");
        return el("div", {}, el("h2", {}, title), t, cnt);
      };
      const per = Array.isArray(m.briefing);
      if (nv > 1) out.push(field("Per variant", el("input", { type: "checkbox", checked: per, onchange: (e) => {
        if (e.target.checked) { m.briefing = Array.from({ length: nv }, () => (typeof m.briefing === "string" ? m.briefing : "")); m.debriefing = Array.from({ length: nv }, () => JSON.parse(JSON.stringify(Array.isArray(m.debriefing) ? m.debriefing[0] : m.debriefing))); }
        else { m.briefing = Array.isArray(m.briefing) ? m.briefing[0] : m.briefing; m.debriefing = Array.isArray(m.debriefing) ? m.debriefing[0] : m.debriefing; }
        changed();
      } }), "One briefing and one debriefing set per variant"));
      if (Array.isArray(m.briefing)) m.briefing.forEach((_, v) => out.push(area(m.briefing, v, "Briefing, variant " + v)));
      else out.push(area(m, "briefing", "Briefing"));
      const sets = Array.isArray(m.debriefing) ? m.debriefing : [m.debriefing || (m.debriefing = {})];
      sets.forEach((s, v) => ["success", "partial", "failure"].forEach((k) => out.push(area(s, k, "Debriefing: " + k + (sets.length > 1 ? ", variant " + v : "") + (k === "partial" ? " (empty: the failure text)" : "")))));
      return out;
    },
    test() {
      const d = S.data || {};
      const dir = d.missions_dir || "<your config folder>/missions";
      const sep = dir.includes("\\") ? "\\" : "/";
      const file = dir + sep + S.filename;
      const exe = d.program || "sturmovik";
      const q = (s) => (/[\s"]/.test(s) ? "\"" + s.replace(/"/g, "\\\"") + "\"" : s);
      const cmd = (title, line) => el("div", {}, el("h2", {}, title), el("div", { class: "cmd" }, el("code", {}, line), el("button", { onclick: () => copy(line, "copied") }, "Copy")));
      const served = window.SU_EDITOR && window.SU_EDITOR.server;
      if (served) return [
        el("p", { class: "hint" }, "Saves into ", el("code", {}, dir), " and starts the game in its own window:"),
        el("div", { class: "row" }, el("button", { class: "primary", onclick: () => served.run("fly") }, "Fly it"), el("button", { onclick: () => served.run("explore") }, "Explore")),
        el("p", { class: "hint" }, "Exploring, M drops a marker; the editor offers it for import within a few seconds. The same from a terminal:"),
        cmd("Fly it from its briefing", exe + " --custom-mission " + q(file)),
        cmd("Explore its map", exe + " --explore " + q(file)),
        cmd("Check it against your game files", exe + " --validate-mission " + q(file)),
      ];
      return [
        field("File name", el("input", { type: "text", value: S.filename, onchange: (e) => { S.filename = e.target.value.replace(/[\\/]/g, "") || "my-mission.json"; if (!/\.json$/i.test(S.filename)) S.filename += ".json"; store("filename", S.filename); panel(); } })),
        el("p", { class: "hint" }, "Save downloads the file; put it in ", el("code", {}, dir), " (the Custom missions page lists that folder). Then:"),
        cmd("Fly it from its briefing", exe + " --custom-mission " + q(file)),
        cmd("Explore its map (free flight, markers)", exe + " --explore " + q(file)),
        cmd("Check it against your game files", exe + " --validate-mission " + q(file)),
        cmd("Explore the " + S.m.year + " world", exe + " --explore " + S.m.year),
        el("p", { class: "hint" }, "In explore mode, M drops a marker (written to ", el("code", {}, d.markers_file || "explore-markers.json"), "); Import markers loads them here."),
      ];
    },
    problems() {
      const out = game === null ? [] : game.length
        ? game.map((g) => el("div", { class: "prob game" }, el("span", { class: "p" }, "The game: "), g.text, g.source ? el("pre", {}, g.line + ": " + g.source) : null))
        : [el("p", { class: "game-ok" }, "The game accepts this mission.")];
      if (game !== null) return out.concat(problems.map((p) => el("div", { class: "prob" }, el("span", { class: "p" }, p.path), ": " + p.message)));
      if (!problems.length) return [el("p", {}, "No problems found. ", el("span", { class: "hint" }, "(sturmovik --validate-mission has the last word: it checks against your game files.)"))];
      return problems.map((p) => el("div", { class: "prob" }, el("span", { class: "p" }, p.path), ": " + p.message));
    },
  };

  function panel() {
    for (const b of document.querySelectorAll("#tabs button")) b.classList.toggle("on", b.dataset.tab === S.tab);
    const box = $("panel");
    const scroll = box.scrollTop;
    box.textContent = "";
    for (const n of TABS[S.tab]()) if (n) box.append(n);
    box.scrollTop = scroll;
    layers();
  }

  /* ---------------------------------------------------------------- files */
  function readFile(input, then) {
    const f = input.files && input.files[0];
    if (!f) return;
    const r = new FileReader();
    r.onload = () => { try { then(String(r.result), f.name); } catch (e) { status(f.name + ": " + e.message, "bad"); } input.value = ""; };
    r.readAsText(f);
  }
  function setData(d) {
    S.data = d;
    palette();
    originals();
    fitWorld();
    changed();
  }
  function setMission(m, name) {
    if (!m || typeof m !== "object") throw new Error("not a mission");
    S.m = m;
    S.goal = -1;
    if (S.mode === "pick") setMode("select");
    S.sel = null;
    S.variant = -1;
    if (name) S.filename = name, store("filename", name);
    fitMission();
    changed();
  }
  function copy(textToCopy, msg) {
    const done = () => status(msg || "copied to the clipboard", "good");
    const fallback = () => {
      const t = $("clip");
      t.value = textToCopy;
      t.select();
      try { document.execCommand("copy"); done(); } catch (e) { status("copy failed: select the text yourself", "bad"); }
    };
    if (navigator.clipboard && window.isSecureContext) navigator.clipboard.writeText(textToCopy).then(done, fallback);
    else fallback();
  }

  /* a mission that takes the open one's place: served, it gets a free name in the folder */
  function adopt(m, name) {
    const sv = window.SU_EDITOR.server;
    if (!m || typeof m !== "object" || Array.isArray(m)) throw new Error("not a mission");
    if (sv && !sv.leave()) throw new Error("not opened");
    if (sv) sv.adopt(m, name); else setMission(m, name);
  }
  $("b-new").onclick = () => { if (window.SU_EDITOR.server) window.SU_EDITOR.server.newMission(); else if (confirm("Start a new mission? Unsaved changes are lost.")) setMission(M.newMission(S.m.year), "my-mission.json"); };
  $("f-mission").onchange = (e) => readFile(e.target, (t, n) => { adopt(JSON.parse(t), n); status("opened " + n, "good"); });
  $("f-data").onchange = (e) => readFile(e.target, (t, n) => { setData(M.parseDataFile(t)); status("map data from " + n, "good"); });
  $("f-markers").onchange = (e) => readFile(e.target, (t, n) => {
    S.markers = M.importMarkers(t);
    S.tab = "waypoints";
    changed();
    status(S.markers.length + " markers from " + n, "good");
  });
  $("s-original").onchange = (e) => {
    const o = S.data && S.data.originals && S.data.originals[e.target.value];
    e.target.value = "";
    if (o && (window.SU_EDITOR.server || confirm("Start from " + o.file + "? The current mission is replaced."))) {
      try { adopt(M.fromOriginal(o), o.file.toLowerCase().replace(/\.s$/, "") + "-custom.json"); } catch (err) { status(err.message, "bad"); return; }
      S.tab = "objectives";
      panel();
      status("imported " + o.file + ": now set the objectives", "good");
    }
  };
  $("b-save").onclick = () => {
    if (window.SU_EDITOR.server) { window.SU_EDITOR.server.save(); return; }
    const blob = new Blob([M.formatMission(S.m)], { type: "application/json" });
    const a = el("a", { href: URL.createObjectURL(blob), download: S.filename });
    document.body.append(a);
    a.click();
    setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 1000);
    status("saved " + S.filename + (problems.length ? " (" + problems.length + " problems)" : ""), problems.length ? "bad" : "good");
  };
  $("b-copy").onclick = () => copy(M.formatMission(S.m), "mission JSON copied");
  for (const b of document.querySelectorAll("#tabs button")) b.onclick = () => { S.tab = b.dataset.tab; panel(); };
  for (const b of document.querySelectorAll(".modes button")) b.onclick = () => setMode(b.dataset.mode);
  $("pal-filter").oninput = palette;
  $("s-variant").onchange = (e) => { S.variant = Number(e.target.value); S.sel = null; panel(); draw(); };
  window.addEventListener("resize", resize);

  /* start: a mission in the address (#m=<the JSON, URL-encoded>, #tab=NAME), else the draft of the
   * last session, if any */
  try {
    const d = load("draft");
    if (d) S.m = JSON.parse(d);
    S.filename = load("filename") || S.filename;
  } catch (e) { /* a broken draft: start new */ }
  try {
    for (const part of location.hash.slice(1).split("&")) {
      const [k, v] = part.split("=");
      if (k === "m" && v) S.m = JSON.parse(decodeURIComponent(v));
      if (k === "tab" && TABS[v]) S.tab = v;
      if (k === "sel" && v) S.sel = { kind: "object", i: Number(v) };
    }
  } catch (e) { status("the mission in the address is not JSON", "bad"); }
  palette();
  originals();
  resize();
  if (location.hash.includes("fit=world")) fitWorld();
  else fitMission();
  changed();
  if (S.data) status("map data: " + (S.data.source || "editor-data.js"), "good");
  else status("no map data loaded");
  window.SU_EDITOR = { state: S, setMission, setData, draw, panel, status, el, onChange, setGame, server: null }; /* (server.js, the tests) */
})();
