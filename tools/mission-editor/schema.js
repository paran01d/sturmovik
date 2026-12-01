/* The custom mission JSON Schema for the editor page (a file:// page cannot read a .json): a
 * copy of docs/formats/custom-mission.schema.json, which is the original (tests/missions checks
 * that the two are the same). */
window.MISSION_SCHEMA = {
  "$schema": "https://json-schema.org/draft/2020-12/schema",
  "$id": "https://github.com/sturmovik/custom-mission-1.schema.json",
  "title": "Sturmovik custom mission, format 1",
  "description": "A mission for the custom_missions mod (docs/formats/custom-missions.md). The schema checks the form; sturmovik --validate-mission FILE also checks type and place names against the player's game files and the references between the parts.",
  "type": "object",
  "required": ["format", "title", "year", "objectives", "briefing", "debriefing"],
  "additionalProperties": false,
  "patternProperties": { "^[_$]": {} },
  "properties": {
    "format": { "const": 1, "description": "Always 1." },
    "title": { "$ref": "#/$defs/line", "minLength": 1, "maxLength": 47, "description": "The in-game title (the originals' working names: GET GORBY, DIE HARD)." },
    "menu_name": { "$ref": "#/$defs/line", "minLength": 1, "maxLength": 44, "description": "The text in the Custom missions list (default: the title)." },
    "author": { "type": "string" },
    "notes": { "type": "string" },
    "year": { "enum": [1991, 1992, 1993], "description": "The campaign world the mission is flown in." },
    "variants": { "type": "integer", "minimum": 0, "maximum": 8, "description": "Random variants: the game picks one of 0..n-1 at the start." },
    "start": { "$ref": "#/$defs/airbase", "description": "The player's air base (default: a random one, as in the originals)." },
    "landing": {
      "description": "Where to land (default: a random air base, not the start's).",
      "oneOf": [
        { "$ref": "#/$defs/airbase" },
        { "type": "object", "required": ["waypoint"], "additionalProperties": false, "properties": { "waypoint": { "$ref": "#/$defs/wpname" } } }
      ]
    },
    "populate": { "type": "boolean", "description": "The world's random objects at its locations (default true)." },
    "waypoints": {
      "type": "array", "maxItems": 16,
      "items": {
        "allOf": [{ "$ref": "#/$defs/position" }],
        "type": "object",
        "required": ["name"],
        "additionalProperties": false,
        "properties": {
          "name": { "$ref": "#/$defs/wpname", "not": { "enum": ["TAKEOFF", "LANDING"] } },
          "x": {}, "z": {}, "location": {}, "near": {}, "dx": {}, "dz": {}, "alt": {},
          "variants": { "$ref": "#/$defs/variants" }
        }
      }
    },
    "objects": {
      "type": "array", "maxItems": 256,
      "items": {
        "allOf": [{ "$ref": "#/$defs/position" }],
        "type": "object",
        "required": ["type"],
        "additionalProperties": false,
        "properties": {
          "id": { "$ref": "#/$defs/id", "not": { "enum": ["start", "all"] } },
          "type": { "$ref": "#/$defs/line", "minLength": 1, "maxLength": 39, "description": "A type name from the game's type table (the editor's palette, --export-world)." },
          "x": {}, "z": {}, "location": {}, "near": {}, "dx": {}, "dz": {}, "alt": {},
          "heading": { "type": "number", "minimum": -360, "maximum": 360, "description": "Degrees." },
          "target": { "type": "boolean", "description": "A mission target (attr 0x85): lockable as an objective." },
          "friendly": { "type": "boolean", "description": "On the player's side (attr 0x87)." },
          "group": { "$ref": "#/$defs/id" },
          "min_tier": { "enum": [0, 1, 3], "description": "Only at difficulty tier 1 and up (attr 0x82) or 3 and up (0x83)." },
          "slot": { "type": "integer", "minimum": 0, "maximum": 4, "description": "Mission slot (attr 0x86): {place:N} in texts names its place." },
          "variants": { "$ref": "#/$defs/variants" }
        }
      }
    },
    "objectives": {
      "type": "array", "minItems": 1, "maxItems": 16,
      "items": {
        "type": "object",
        "required": ["type"],
        "properties": { "type": { "enum": ["destroy", "photograph", "protect", "land"] } },
        "oneOf": [
          { "additionalProperties": false, "properties": {
              "type": { "const": "destroy" },
              "targets": { "$ref": "#/$defs/id", "description": "A group, an id, or \"all\" (every object with target: true; the default)." },
              "count": { "type": "integer", "minimum": 0, "maximum": 256, "description": "Kills for success (0 or absent: all there are)." },
              "partial": { "type": "integer", "minimum": 0, "maximum": 256, "description": "Kills for a partial success (default 1; 0: none)." },
              "required": { "type": "boolean" } } },
          { "additionalProperties": false, "required": ["target"], "properties": {
              "type": { "const": "photograph" },
              "target": { "$ref": "#/$defs/id" },
              "photos": { "type": "integer", "minimum": 1, "maximum": 100, "description": "Camera shots of the locked target (default 8)." },
              "intact": { "type": "boolean", "description": "The target must not be destroyed (default true)." },
              "required": { "type": "boolean" } } },
          { "additionalProperties": false, "required": ["objects"], "properties": {
              "type": { "const": "protect" },
              "objects": { "$ref": "#/$defs/id" },
              "pickup": {
                "type": "object", "required": ["by", "at"], "additionalProperties": false,
                "properties": {
                  "by": { "$ref": "#/$defs/id", "description": "The helicopter that flies the pickup." },
                  "at": { "$ref": "#/$defs/wpname", "description": "The waypoint it lands at." },
                  "wait": { "type": "integer", "minimum": 0, "maximum": 600, "description": "Seconds on the ground (default 60)." },
                  "messages": {
                    "type": "object", "additionalProperties": false,
                    "properties": {
                      "approach": { "$ref": "#/$defs/line", "maxLength": 94 },
                      "leave": { "$ref": "#/$defs/line", "maxLength": 94 },
                      "home": { "$ref": "#/$defs/line", "maxLength": 94 }
                    }
                  }
                }
              },
              "required": { "type": "boolean", "description": "Default true: losing them fails the mission." } } },
          { "additionalProperties": false, "properties": {
              "type": { "const": "land" },
              "waypoint": { "$ref": "#/$defs/wpname", "description": "Land at this waypoint (it becomes the landing point)." },
              "required": { "type": "boolean" } } }
        ]
      }
    },
    "briefing": {
      "oneOf": [
        { "$ref": "#/$defs/text" },
        { "type": "array", "minItems": 1, "maxItems": 8, "items": { "$ref": "#/$defs/text" } }
      ]
    },
    "debriefing": {
      "oneOf": [
        { "$ref": "#/$defs/debrief" },
        { "type": "array", "minItems": 1, "maxItems": 8, "items": { "$ref": "#/$defs/debrief" } }
      ]
    }
  },
  "$defs": {
    "line": { "type": "string", "pattern": "^[ -~]*$", "description": "Plain ASCII (the game's fonts)." },
    "text": { "type": "string", "maxLength": 1200, "pattern": "^[ -~\\n]*$", "description": "Plain ASCII; a blank line starts a paragraph; {place:N}, {start}, {landing}." },
    "id": { "$ref": "#/$defs/line", "minLength": 1, "maxLength": 39 },
    "wpname": { "$ref": "#/$defs/line", "minLength": 1, "maxLength": 15 },
    "variants": { "type": "array", "minItems": 1, "items": { "type": "integer", "minimum": 0, "maximum": 7 } },
    "airbase": {
      "type": "object", "required": ["airbase"], "additionalProperties": false,
      "properties": { "airbase": { "$ref": "#/$defs/line", "minLength": 1, "maxLength": 39, "description": "\"random\", or an air base's name (\"Brody\" or \"Brody Air Base\")." } }
    },
    "position": {
      "properties": {
        "x": { "type": "number", "minimum": -4194303, "maximum": 4194303, "description": "World units east (about a foot each)." },
        "z": { "type": "number", "minimum": -4194303, "maximum": 4194303, "description": "World units north." },
        "location": { "$ref": "#/$defs/line", "minLength": 1, "maxLength": 39, "description": "A place of the world (a town ...)." },
        "near": { "$ref": "#/$defs/line", "minLength": 1, "maxLength": 39, "description": "\"start\" (the player's air base) or an earlier object's id." },
        "dx": { "type": "number", "minimum": -4194303, "maximum": 4194303 },
        "dz": { "type": "number", "minimum": -4194303, "maximum": 4194303 },
        "alt": { "type": "number", "minimum": 0, "maximum": 60000, "description": "Height above the ground." }
      },
      "dependentRequired": { "x": ["z"], "z": ["x"] },
      "oneOf": [ { "required": ["x"] }, { "required": ["location"] }, { "required": ["near"] } ]
    },
    "debrief": {
      "type": "object", "required": ["success", "failure"], "additionalProperties": false,
      "properties": {
        "success": { "$ref": "#/$defs/text" },
        "partial": { "$ref": "#/$defs/text", "description": "Default: the failure text." },
        "failure": { "$ref": "#/$defs/text" }
      }
    }
  }
};
