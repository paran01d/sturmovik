/* A small JSON Schema (2020-12) checker for the custom mission schema
 * (docs/formats/custom-mission.schema.json): the keywords that schema uses, nothing more.
 * Works in the editor page (window.validateSchema) and in node (module.exports). No network:
 * only local "#/$defs/..." references.
 *
 *   validateSchema(schema, value) -> [{path: "objects[3].type", message: "..."}]  (empty: valid) */
(function (root) {
  "use strict";

  function typeOf(v) {
    if (v === null) return "null";
    if (Array.isArray(v)) return "array";
    if (typeof v === "number") return Number.isInteger(v) ? "integer" : "number";
    return typeof v;
  }

  function typeMatches(want, v) {
    const t = typeOf(v);
    if (want === "number") return t === "number" || t === "integer";
    return t === want;
  }

  function resolve(rootSchema, ref) {
    if (!ref.startsWith("#/")) throw new Error("only local references: " + ref);
    let s = rootSchema;
    for (const part of ref.slice(2).split("/")) s = s[part.replace(/~1/g, "/").replace(/~0/g, "~")];
    if (s === undefined) throw new Error("unresolved reference " + ref);
    return s;
  }

  function join(path, key) {
    if (typeof key === "number") return path + "[" + key + "]";
    return path ? path + "." + key : key;
  }

  function show(v) {
    const s = JSON.stringify(v);
    return s && s.length > 40 ? s.slice(0, 37) + "..." : s;
  }

  function check(rootSchema, s, v, path, errs) {
    if (s === true || s === undefined) return;
    if (s === false) { errs.push({ path, message: "not allowed here" }); return; }
    if (s.$ref) check(rootSchema, resolve(rootSchema, s.$ref), v, path, errs);
    if (s.type !== undefined) {
      const types = Array.isArray(s.type) ? s.type : [s.type];
      if (!types.some((t) => typeMatches(t, v))) {
        errs.push({ path, message: "should be " + types.join(" or ") + ", not " + typeOf(v) });
        return;
      }
    }
    if ("const" in s && JSON.stringify(s.const) !== JSON.stringify(v))
      errs.push({ path, message: "should be " + show(s.const) });
    if (s.enum && !s.enum.some((e) => JSON.stringify(e) === JSON.stringify(v)))
      errs.push({ path, message: show(v) + " is not one of " + s.enum.map(show).join(", ") });
    if (typeof v === "number") {
      if (s.minimum !== undefined && v < s.minimum) errs.push({ path, message: v + " is below " + s.minimum });
      if (s.maximum !== undefined && v > s.maximum) errs.push({ path, message: v + " is above " + s.maximum });
    }
    if (typeof v === "string") {
      if (s.minLength !== undefined && v.length < s.minLength)
        errs.push({ path, message: s.minLength === 1 ? "empty" : "shorter than " + s.minLength + " characters" });
      if (s.maxLength !== undefined && v.length > s.maxLength)
        errs.push({ path, message: "longer than " + s.maxLength + " characters" });
      if (s.pattern !== undefined && !new RegExp(s.pattern, "u").test(v))
        errs.push({ path, message: "has characters the game cannot show (plain ASCII only)" });
    }
    if (Array.isArray(v)) {
      if (s.minItems !== undefined && v.length < s.minItems)
        errs.push({ path, message: s.minItems === 1 ? "empty" : "fewer than " + s.minItems + " items" });
      if (s.maxItems !== undefined && v.length > s.maxItems) errs.push({ path, message: "more than " + s.maxItems + " items" });
      if (s.items !== undefined) v.forEach((e, i) => check(rootSchema, s.items, e, join(path, i), errs));
    }
    if (typeOf(v) === "object") {
      for (const r of s.required || [])
        if (!(r in v)) errs.push({ path: join(path, r), message: "missing" });
      for (const [k, deps] of Object.entries(s.dependentRequired || {}))
        if (k in v) for (const d of deps) if (!(d in v)) errs.push({ path: join(path, d), message: "goes with " + k + ": missing" });
      const props = s.properties || {}, pats = s.patternProperties || {};
      for (const k of Object.keys(v)) {
        let known = false;
        if (k in props) { known = true; check(rootSchema, props[k], v[k], join(path, k), errs); }
        for (const [p, ps] of Object.entries(pats))
          if (new RegExp(p, "u").test(k)) { known = true; check(rootSchema, ps, v[k], join(path, k), errs); }
        if (!known && s.additionalProperties !== undefined) {
          if (s.additionalProperties === false) errs.push({ path: join(path, k), message: "unknown key" });
          else check(rootSchema, s.additionalProperties, v[k], join(path, k), errs);
        }
      }
    }
    for (const sub of s.allOf || []) check(rootSchema, sub, v, path, errs);
    if (s.anyOf) {
      const all = s.anyOf.map((sub) => { const e = []; check(rootSchema, sub, v, path, e); return e; });
      if (!all.some((e) => e.length === 0)) errs.push(...best(all));
    }
    if (s.oneOf) {
      const all = s.oneOf.map((sub) => { const e = []; check(rootSchema, sub, v, path, e); return e; });
      const ok = all.filter((e) => e.length === 0).length;
      if (ok === 0) errs.push(...best(all));
      else if (ok > 1) errs.push({ path, message: "matches more than one form" + (s.oneOf.every((o) => o.required) ? " (give one of " + s.oneOf.map((o) => o.required.join("+")).join(", ") + ")" : "") });
    }
    if (s.not !== undefined) {
      const e = [];
      check(rootSchema, s.not, v, path, e);
      if (e.length === 0) errs.push({ path, message: show(v) + " is not allowed here" });
    }
  }

  /* of several failed alternatives, the errors of the one that came closest (fewest, and not a
   * plain type or const mismatch at the top) */
  function best(all) {
    const score = (e) => e.length + (e.some((x) => /^should be /.test(x.message)) ? 100 : 0);
    let b = all[0];
    for (const e of all) if (score(e) < score(b)) b = e;
    return b;
  }

  function validateSchema(schema, value) {
    const errs = [];
    check(schema, schema, value, "", errs);
    return errs.map((e) => ({ path: e.path || "(the mission)", message: e.message }));
  }

  if (typeof module !== "undefined" && module.exports) module.exports = { validateSchema };
  else root.validateSchema = validateSchema;
})(typeof window !== "undefined" ? window : globalThis);
