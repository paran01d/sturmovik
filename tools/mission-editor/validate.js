#!/usr/bin/env node
/* Check custom mission files against the JSON Schema (the form only; sturmovik
 * --validate-mission FILE also checks type and place names against the game's files).
 *
 *   node tools/mission-editor/validate.js FILE.json...     exit 0 when all are valid */
"use strict";
const fs = require("fs");
const path = require("path");
const { validateSchema } = require("./jsonschema.js");

const schema = JSON.parse(fs.readFileSync(path.join(__dirname, "..", "..", "docs", "formats", "custom-mission.schema.json"), "utf8"));
const files = process.argv.slice(2);
if (!files.length) {
  console.error("usage: node tools/mission-editor/validate.js FILE.json...");
  process.exit(2);
}
let bad = 0;
for (const f of files) {
  let v;
  try {
    v = JSON.parse(fs.readFileSync(f, "utf8"));
  } catch (e) {
    console.log(f + ": not JSON: " + e.message);
    bad++;
    continue;
  }
  const errs = validateSchema(schema, v);
  if (errs.length) {
    bad++;
    for (const e of errs) console.log(f + ": " + e.path + ": " + e.message);
  } else {
    console.log(f + ": ok");
  }
}
process.exit(bad ? 1 : 0);
