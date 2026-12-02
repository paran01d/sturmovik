/* The mission editor's model: no DOM, so node can test it (tests/missions/editor_test.js).
 *
 *   parseDataFile(text)          the map data (editor-data.js or the .json) -> object
 *   worldOf(data, year)          that year's world, or null
 *   resolvePos(m, world, p)      {x, z} of a position (x/z, location, near), or null
 *   checkMission(m, data)        [{path, message}]: the schema's form plus the references the
 *                                game checks (sturmovik --validate-mission has the last word)
 *   formatMission(m)             the file's text (keys in the documented order, one object a line)
 *   importMarkers(text)          [{name, x, z, heading, year}] from explore mode's markers file
 *   fromOriginal(orig)           a new mission from an original's placements and texts
 *   newMission(year)             an empty mission */
(function (root) {
  "use strict";

  const KEY_ORDER = ["$schema", "format", "title", "menu_name", "year", "author", "notes", "variants", "start", "landing",
    "populate", "waypoints", "objects", "objectives", "briefing", "debriefing"];
  const OBJ_ORDER = ["id", "type", "x", "z", "location", "near", "dx", "dz", "alt", "heading", "target", "friendly", "group",
    "min_tier", "slot", "variants"];
  const WP_ORDER = ["name", "x", "z", "location", "near", "dx", "dz", "alt", "variants"];

  function parseDataFile(text) {
    let t = String(text).trim();
    const eq = t.indexOf("=");
    if (!t.startsWith("{") && eq > 0) t = t.slice(eq + 1).trim(); /* "window.SU_EDITOR_DATA = {...};" */
    if (t.endsWith(";")) t = t.slice(0, -1);
    const d = JSON.parse(t);
    if (!d || d.format !== 1 || !d.worlds || !Array.isArray(d.types)) throw new Error("not sturmovik map data (format 1)");
    return d;
  }

  function worldOf(data, year) {
    return data && data.worlds ? data.worlds[String(year)] || null : null;
  }

  const lc = (s) => String(s || "").toLowerCase();

  function findPlace(world, name) {
    if (!world) return null;
    return (world.places || []).find((p) => p.type >= 1 && p.type <= 7 && lc(p.name) === lc(name)) || null;
  }

  function findAirbase(world, name) {
    if (!world) return null;
    return (world.airbases || []).find((a) => lc(a.name) === lc(name) || lc(a.name) === lc(name) + " air base") || null;
  }

  function startPos(m, world) {
    const ab = m.start && m.start.airbase;
    if (!ab || ab === "random") return null;
    const a = findAirbase(world, ab);
    return a ? { x: a.x, z: a.z } : null;
  }

  function resolvePos(m, world, p, depth) {
    depth = depth || 0;
    if (!p || depth > 8) return null;
    const dx = +p.dx || 0, dz = +p.dz || 0;
    if (typeof p.x === "number" && typeof p.z === "number") return { x: p.x, z: p.z };
    if (p.location) {
      const pl = findPlace(world, p.location);
      return pl ? { x: pl.x + dx, z: pl.z + dz } : null;
    }
    if (p.near === "start") {
      const s = startPos(m, world);
      return s ? { x: s.x + dx, z: s.z + dz } : null;
    }
    if (p.near) {
      const o = (m.objects || []).find((q) => q.id === p.near);
      const b = o ? resolvePos(m, world, o, depth + 1) : null;
      return b ? { x: b.x + dx, z: b.z + dz } : null;
    }
    return null;
  }

  function inVariant(item, v) {
    return v < 0 || !item.variants || item.variants.includes(v);
  }

  function nVariants(m) {
    return m.variants && m.variants > 1 ? m.variants : 1;
  }

  /* the references and limits sturmovik --validate-mission checks, as far as the map data tells */
  function semanticChecks(m, data) {
    const errs = [], add = (path, message) => errs.push({ path, message });
    const world = worldOf(data, m.year);
    const objs = Array.isArray(m.objects) ? m.objects : [], wps = Array.isArray(m.waypoints) ? m.waypoints : [];
    const goals = Array.isArray(m.objectives) ? m.objectives : [];
    const nv = nVariants(m);
    const ids = new Map();
    objs.forEach((o, i) => {
      if (o.id) {
        if (ids.has(o.id)) add("objects[" + i + "].id", "\"" + o.id + "\" is used twice");
        ids.set(o.id, i);
      }
      if (data && o.type && !data.types.some((t) => lc(t.name) === lc(o.type)))
        add("objects[" + i + "].type", "unknown type \"" + o.type + "\"");
      if (o.near && o.near !== "start" && !(ids.has(o.near) && ids.get(o.near) < i))
        add("objects[" + i + "].near", "\"" + o.near + "\" must be an object earlier in the list");
      if (world && o.location && !findPlace(world, o.location)) add("objects[" + i + "].location", "no place \"" + o.location + "\" in " + m.year);
      for (const v of o.variants || []) if (v >= nv) add("objects[" + i + "].variants", "the mission has " + nv + " variant(s)");
      if (o.slot !== undefined)
        objs.slice(0, i).forEach((p, j) => {
          const share = !o.variants || !p.variants || o.variants.some((v) => p.variants.includes(v));
          if (p.slot === o.slot && share) add("objects[" + i + "].slot", "slot " + o.slot + " is taken by objects[" + j + "]");
        });
    });
    wps.forEach((w, i) => {
      if (world && w.location && !findPlace(world, w.location)) add("waypoints[" + i + "].location", "no place \"" + w.location + "\"");
      if (w.near && w.near !== "start" && !ids.has(w.near)) add("waypoints[" + i + "].near", "no object \"" + w.near + "\"");
      wps.slice(0, i).forEach((p) => {
        const share = !w.variants || !p.variants || w.variants.some((v) => p.variants.includes(v));
        if (lc(p.name) === lc(w.name) && share) add("waypoints[" + i + "].name", "\"" + w.name + "\" is there twice");
      });
    });
    for (const k of ["start", "landing"]) {
      const ab = m[k] && m[k].airbase;
      if (ab === "start" && k === "landing") add("landing.airbase", "not the start's: the flight would end on the runway before take-off");
      else if (world && ab && ab !== "random" && !findAirbase(world, ab))
        add(k + ".airbase", "no air base \"" + ab + "\" in " + m.year + " (" + (world.airbases || []).map((a) => a.name).join(", ") + ")");
    }
    let landWp = m.landing && m.landing.waypoint;
    goals.forEach((g, i) => {
      const p = "objectives[" + i + "]";
      if (g.type === "land" && g.waypoint) {
        if (landWp && lc(landWp) !== lc(g.waypoint)) add(p + ".waypoint", "the landing is already at \"" + landWp + "\"");
        landWp = g.waypoint;
      }
      const what = g.type === "destroy" ? g.targets || "all" : g.type === "photograph" ? g.target : g.type === "protect" ? g.objects : null;
      if (what) {
        const any = what === "all" ? objs.some((o) => o.target) : objs.some((o) => o.id === what || o.group === what);
        if (!any) add(p, what === "all" ? "no objects have \"target\": true" : "no object with the id or group \"" + what + "\"");
      }
      if (g.type === "protect" && g.pickup) {
        const h = objs.find((o) => o.id === g.pickup.by);
        if (!h) add(p + ".pickup.by", "no object \"" + g.pickup.by + "\"");
        else if (data) {
          const t = data.types.find((t) => lc(t.name) === lc(h.type));
          if (t && t.kind !== "helicopter") add(p + ".pickup.by", "\"" + g.pickup.by + "\" is a " + h.type + ", not a helicopter");
        }
        if (!wps.some((w) => lc(w.name) === lc(g.pickup.at))) add(p + ".pickup.at", "no waypoint \"" + g.pickup.at + "\"");
      }
      if (g.type === "destroy" && g.count && g.partial > g.count) add(p + ".partial", "more than count");
    });
    if (landWp && !wps.some((w) => lc(w.name) === lc(landWp))) add("landing", "no waypoint \"" + landWp + "\"");
    let count0 = -1;
    for (let v = 0; v < nv; v++) {
      const n = wps.filter((w) => inVariant(w, v) && !(landWp && lc(w.name) === lc(landWp))).length;
      if (n > 2) add("waypoints", n + " in variant " + v + "; the game shows two between TAKEOFF and LANDING");
      if (count0 >= 0 && n !== count0) add("waypoints", "every variant needs the same number of waypoints");
      count0 = n;
    }
    const texts = [];
    if (typeof m.briefing === "string") texts.push(["briefing", m.briefing]);
    else if (Array.isArray(m.briefing)) {
      m.briefing.forEach((t, i) => texts.push(["briefing[" + i + "]", t]));
      if (m.briefing.length > 1 && m.briefing.length !== nv) add("briefing", m.briefing.length + " texts for " + nv + " variants");
    }
    const sets = Array.isArray(m.debriefing) ? m.debriefing : m.debriefing ? [m.debriefing] : [];
    if (Array.isArray(m.debriefing) && m.debriefing.length > 1 && m.debriefing.length !== nv)
      add("debriefing", m.debriefing.length + " sets for " + nv + " variants");
    sets.forEach((s, i) => ["success", "partial", "failure"].forEach((k) => s && typeof s[k] === "string" &&
      texts.push(["debriefing" + (Array.isArray(m.debriefing) ? "[" + i + "]" : "") + "." + k, s[k]])));
    for (const [p, t] of texts) {
      const re = /\{[^}]*\}?/g;
      let mm;
      while ((mm = re.exec(t))) {
        const s = mm[0];
        if (s.startsWith("{{")) { re.lastIndex = mm.index + 2; continue; }
        if (!/^\{(place:[0-4]|start|landing)\}$/.test(s)) add(p, "unknown placeholder " + s + " ({place:0}..{place:4}, {start}, {landing})");
      }
    }
    let pickups = goals.filter((g) => g.type === "protect" && g.pickup).length * 2;
    const used = new Set(objs.filter((o) => o.slot !== undefined).map((o) => o.slot));
    if (pickups > 5 - used.size) add("objects", "each pickup needs two free mission slots (" + (5 - used.size) + " free)");
    return errs;
  }

  function checkMission(m, data, schema) {
    const errs = schema && root.validateSchema ? root.validateSchema(schema, m) : [];
    if (m && typeof m === "object") for (const e of semanticChecks(m, data)) errs.push(e);
    return errs;
  }

  function ordered(o, order) {
    const r = {};
    for (const k of order) if (o[k] !== undefined) r[k] = o[k];
    for (const k of Object.keys(o)) if (!(k in r)) r[k] = o[k];
    return r;
  }

  function formatMission(m) {
    const top = ordered(m, KEY_ORDER);
    const lines = ["{"];
    const keys = Object.keys(top);
    keys.forEach((k, i) => {
      const v = top[k], comma = i < keys.length - 1 ? "," : "";
      const one = (x) => {
        if (Array.isArray(x)) return "[" + x.map(one).join(", ") + "]";
        if (x && typeof x === "object") {
          const ks = Object.keys(x);
          return ks.length ? "{ " + ks.map((q) => JSON.stringify(q) + ": " + one(x[q])).join(", ") + " }" : "{}";
        }
        return JSON.stringify(x);
      };
      if ((k === "objects" || k === "waypoints" || k === "objectives") && Array.isArray(v)) {
        const ord = k === "objects" ? OBJ_ORDER : k === "waypoints" ? WP_ORDER : null;
        if (!v.length) { lines.push("  \"" + k + "\": []" + comma); return; }
        lines.push("  \"" + k + "\": [");
        v.forEach((o, j) => lines.push("    " + one(ord ? ordered(o, ord) : o) + (j < v.length - 1 ? "," : "")));
        lines.push("  ]" + comma);
      } else if (k === "debriefing" || (k === "briefing" && Array.isArray(v))) {
        lines.push("  \"" + k + "\": " + JSON.stringify(v, null, 2).replace(/\n/g, "\n  ") + comma);
      } else {
        lines.push("  \"" + k + "\": " + (v && typeof v === "object" ? one(v) : JSON.stringify(v)) + comma);
      }
    });
    lines.push("}");
    return lines.join("\n") + "\n";
  }

  function importMarkers(text) {
    const d = JSON.parse(text);
    const list = Array.isArray(d) ? d : d && Array.isArray(d.markers) ? d.markers : null;
    if (!list) throw new Error("not an explore markers file");
    return list.filter((k) => typeof k.x === "number" && typeof k.z === "number").map((k, i) => ({
      name: String(k.name || "MARK " + (i + 1)).slice(0, 15), x: Math.round(k.x), z: Math.round(k.z),
      heading: Math.round(k.heading || 0), year: k.year || null,
    }));
  }

  function newMission(year) {
    return {
      format: 1, title: "NEW MISSION", menu_name: "My New Mission", year: year || 1991,
      start: { airbase: "random" }, waypoints: [], objects: [], objectives: [],
      briefing: "", debriefing: { success: "", partial: "", failure: "" },
    };
  }

  function fromOriginal(o) {
    const m = newMission(o.year);
    m.title = String(o.title || "IMPORTED").slice(0, 47);
    m.menu_name = String(o.menu || o.title || "Imported mission").slice(0, 44);
    m.notes = "Started from " + o.file + " (placements as the game made them once); set the objectives.";
    if (o.variants > 1) m.variants = o.variants;
    m.waypoints = (o.waypoints || []).map((w) => {
      const r = { name: String(w.name).slice(0, 15), x: w.x, z: w.z };
      if (w.variants) r.variants = w.variants;
      return r;
    });
    let n = 0;
    m.objects = (o.objects || []).map((q) => {
      const r = { type: q.type, x: q.x, z: q.z };
      if (q.target) r.id = "target" + ++n; /* the others: ids below, after these */
      if (q.heading) r.heading = q.heading;
      if (q.target) r.target = true;
      if (q.friendly) r.friendly = true;
      if (q.min_tier) r.min_tier = q.min_tier;
      if (q.slot !== undefined && q.slot !== null) r.slot = q.slot;
      if (q.variants) r.variants = q.variants;
      return r;
    });
    for (const r of m.objects) if (!r.id) r.id = freeId(m, r.type);
    const b = o.briefing || [];
    m.briefing = b.length > 1 ? b : b[0] || "";
    /* the overlay's pool: success, partial, failure (as most originals order it), one set per
     * variant when there are that many; a guess to edit */
    const d = o.debriefing || [], nv = o.variants > 1 ? o.variants : 1;
    const set = (a) => { const r = { success: a[0] || "", partial: a.length > 2 ? a[1] : "", failure: a.length > 1 ? a[a.length - 1] : "" }; if (!r.partial) delete r.partial; return r; };
    if (nv > 1 && d.length === 3 * nv && b.length === nv) m.debriefing = Array.from({ length: nv }, (_, v) => set(d.slice(3 * v, 3 * v + 3)));
    else m.debriefing = set(d);
    if (o.landing_random === false) delete m.landing;
    return m;
  }

  /* a free id for an object of this type: "truck-1", "truck-2"... (no object's id or group) */
  function freeId(m, type) {
    const base = String(type || "").toLowerCase().replace(/[^a-z0-9]+/g, "-").replace(/^-+|-+$/g, "").slice(0, 32) || "object";
    const used = new Set((m.objects || []).flatMap((o) => [o.id, o.group]).filter(Boolean).map((s) => String(s).toLowerCase()));
    for (let n = 1; ; n++) if (!used.has(base + "-" + n)) return base + "-" + n;
  }

  /* give object o the id `id` ("" = none); what named its old id follows, unless that name still
   * means something else (another object's id, or a group) */
  function renameId(m, o, id) {
    const old = o.id;
    if (id) o.id = id; else delete o.id;
    if (!old || !id || old === id) return;
    const left = (m.objects || []).some((q) => q.id === old || q.group === old);
    if (left) return;
    for (const q of (m.objects || []).concat(m.waypoints || [])) if (q.near === old) q.near = id;
    for (const g of m.objectives || []) {
      for (const k of ["targets", "target", "objects"]) if (g[k] === old) g[k] = id;
      if (g.pickup && g.pickup.by === old) g.pickup.by = id;
    }
  }

  /* the key an objective names its objects with (null: none) */
  const goalKey = (g) => ({ destroy: "targets", photograph: "target", protect: "objects" })[g.type] || null;
  /* does objective g include object o? (as the game's goal_has; a pickup's helicopter too) */
  function goalHas(g, o) {
    const k = goalKey(g);
    if (!k) return false;
    if (g.pickup && g.pickup.by && o.id === g.pickup.by) return true;
    const what = g[k] || (k === "targets" ? "all" : "");
    if (what === "all") return !!o.target;
    return !!what && (o.id === what || o.group === what);
  }

  const api = { freeId, renameId, goalKey, goalHas, parseDataFile, worldOf, resolvePos, findPlace, findAirbase, startPos, checkMission, semanticChecks,
    formatMission, importMarkers, newMission, fromOriginal, inVariant, nVariants };
  if (typeof module !== "undefined" && module.exports) module.exports = api;
  else root.MissionModel = api;
})(typeof window !== "undefined" ? window : globalThis);
