# Custom missions (`*.json`, format 1)

Missions players make, flown by the `custom_missions` mod (`docs/mods.md`; README "Mods"). A
mission is one JSON file in `missions/` in the config folder (`~/.config/sturmovik/missions`,
`%APPDATA%\sturmovik\missions`, or `$RECOMPLAUNCHER_DATA/missions`), or in a folder given with
`--missions-dir DIR`. The mission select screen gets a last entry, **Custom missions**, that lists
them; files that cannot be flown are listed greyed out, with the reason at the bottom of the
screen (and on stderr).

* Form: `docs/formats/custom-mission.schema.json` (JSON Schema 2020-12). `node
  tools/mission-editor/validate.js FILE` checks a file against it.
* Everything: `sturmovik --validate-mission FILE` also checks the type names against the game's
  `SU25.EXE` and the place names against the year's world, and the references between the parts.
* Fly one at once: `sturmovik --custom-mission FILE` (from its briefing; after the debrief the
  briefing comes again, Esc there ends the game).
* Examples: `docs/examples/truck-hunt.json`, `docs/examples/radar-photo.json`.

A custom mission is scored and debriefed like any mission (the debrief, the score, the medals
display) but has **no effect on the career**: rank, medals, campaign progress and the roster are
as before afterwards, and nothing is saved while it runs. Without an active pilot a temporary
"Test Pilot" flies it. The difficulty tier is the pilot's (rank), as for the originals.

## How it becomes a mission

The game does not have a second mission system. The mod turns the file into the `.S` object stream
of `docs/formats/world.md` (title `0x87`, variants `0x84`, the player start `0x00` and landing
point `0x01`, `0x28`/`0x43` waypoints, object records with attributes, `0x85` populate) and hands
it to the ported loader (`load_scenario_file` in `src/mission.c`) in place of the archive's file.
So the objects are created, scheduled, given their AI and placed exactly as in the originals.
Instead of the 8086 overlay, a small C objective engine answers the overlay's four calls (briefing,
kill, event, debrief, see `missions.md`): the briefing text, the destroyed objects and the events
of the flight, and at the end the debrief text and the raw score (1000 success, 500 partial,
0 failure) that `score_mission` turns into the mission score as for any mission.
`SU_MISSION_STREAM=FILE` writes the stream made from the file (a test aid).

## The file

```json
{
  "format": 1,
  "title": "TRUCK HUNT",
  "menu_name": "Destroy Supply Trucks near Spremberg",
  "year": 1991,
  "start": { "airbase": "Brody" },
  "landing": { "airbase": "Wroclaw" },
  "waypoints": [ { "name": "TRUCKS", "location": "Spremberg", "dx": 600, "dz": 400 } ],
  "objects": [
    { "id": "truck1", "type": "TRUCK", "location": "Spremberg", "dx": 500, "dz": 300,
      "heading": 90, "group": "trucks", "target": true },
    { "type": "S-60", "near": "truck1", "dx": -300, "dz": 250 }
  ],
  "objectives": [ { "type": "destroy", "targets": "trucks", "count": 1 } ],
  "briefing": "Destroy the truck near the TRUCKS waypoint.\n\nLand at {landing}.",
  "debriefing": { "success": "Well done.", "failure": "The truck got away." }
}
```

Keys starting with `_` or `$` are comments (`"$schema"`, `"_note"`); `author` and `notes` are
free text. Any other unknown key is an error, so typos are caught. Texts are plain ASCII (the
game's fonts have nothing else).

| Key | | |
|---|---|---|
| `format` | required | `1` |
| `title` | required | The in-game title (`0x87`), up to 47 characters. |
| `menu_name` | | The list's text, up to 44 characters (default: the title). |
| `year` | required | `1991`, `1992` or `1993`: the campaign world it is flown in. |
| `variants` | | `n` random variants (`0x84 n`, 2..8): the game picks one of `0..n-1`. Objects and waypoints with `"variants": [..]` exist only in those. |
| `start` | | `{"airbase": "random"}` (the default: a random air base, as in every original) or a name: `"Brody"` or `"Brody Air Base"`. |
| `landing` | | Where the landing point is: `{"airbase": "random"}` (the default: another air base), a name, or `{"waypoint": "NAME"}`. Not the start's air base: the flight ends 4 s after the aircraft stands still at its landing point (the original's rule), which would end it on the runway before take-off. |
| `populate` | | `false`: none of the world's random objects at its locations (`0x85`; default `true`). |
| `waypoints` | | Up to two between TAKEOFF and LANDING in each variant (the game keeps four; it adds TAKEOFF at the start and LANDING at the landing point): `{"name", position, "variants"}`, names up to 15 characters. |
| `objects` | | Up to 256 placed objects, below. |
| `objectives` | required | One to 16, below. |
| `briefing` | required | A text, or one per variant. |
| `debriefing` | required | `{"success", "partial", "failure"}` (partial defaults to the failure text), or one such set per variant. |

### Positions

Objects and waypoints give their position one way:

* `"x"`, `"z"`: world units (about a foot each; +x east, +z north; the theatre is about
  0..262000 on each axis). The editor shows them.
* `"location": "Spremberg"` plus `"dx"`, `"dz"`: a place of the world (a town and the like, the
  first of that name in the world's table) plus an offset.
* `"near": "start"` (the player's air base) or `"near": "ID"` (an object earlier in the list),
  plus `"dx"`, `"dz"`.

`"alt"`: height above the ground (aircraft placed in the air). An object at a named place keeps the
world's random objects off that place, as the originals' position mode 2 does.

### Objects

| Key | | |
|---|---|---|
| `type` | required | A type name from the game's object type table: the class's display name (`TRUCK`, `T-80`, `SA-9 STRELLA SAM`, `KA-27 BOORAN`), or for scenery its model's name (`FOREST`, `TREE1`). Names several types share get the model's name: `HOUSE (HOUSE1)`. The editor's palette and `--export-world` list them; they come from the player's own `SU25.EXE`. |
| `id` | | A name to refer to it (`near`, objectives). |
| `heading` | | Degrees (stored in 1/8 degree, attr `0x80`). |
| `target` | | A mission target (attr `0x85`): lockable as an objective, counted by `"targets": "all"`. Objects a destroy or photograph objective names are targets anyway. |
| `friendly` | | On the player's side (attr `0x87`). |
| `group` | | A group name objectives can name. |
| `min_tier` | | `1`: only at difficulty tier 1 and up (attr `0x82`), `3`: tier 3 and up (`0x83`); the originals' extra escorts. The tier is the pilot's rank's (0,0,1,1,2,3,4). |
| `slot` | | Mission slot 0..4 (attr `0x86`); `{place:N}` in texts names the place nearest to it. |
| `variants` | | The variants it exists in. |

### Objectives

| Type | Keys | Result |
|---|---|---|
| `destroy` | `targets`: a group, an id or `"all"` (the default: every object with `target`); `count`: kills for success (default: all of them there are this time, after the variant and difficulty); `partial`: kills for a partial success (default 1, 0: none) | done at `count`, partly at `partial` |
| `photograph` | `target`: an id or group; `photos`: camera shots (default 8); `intact`: it must survive (default true) | Done after `photos` shots of the reconnaissance camera with that object locked (the original's event 0x45, as in RECON); partly with fewer; failed if it was destroyed and `intact` |
| `protect` | `objects`: an id or group that must survive; `pickup` (optional): `{"by": helicopter id, "at": waypoint, "wait": seconds (60), "messages": {"approach", "leave", "home"}}` | Done if none of them was destroyed (with a pickup: before the helicopter took off from the pickup, and the helicopter came home); failed otherwise |
| `land` | `waypoint` (optional): land there (it becomes the landing point) | Done when the flight ends stopped at the landing point (the game's landing result 3), partly at another air base (2) |

With a `pickup`, the helicopter flies the original ESCORT mission's script (its own script
language, `docs/re/ai.md`): it takes off, approaches the pickup waypoint, lands there and waits,
takes off again and flies to where it started, and lands; the HUD shows the three messages. Each
pickup takes two of the five mission slots (the pickup point and the helicopter's home).

Every objective has `required` (default: true for `protect`, false for the others). The mission
is:

* a **failure** if a required objective failed,
* a **success** if every objective is done,
* a **partial success** if any objective is done or partly done,
* else a failure.

### Texts

Briefing and debriefing texts are plain ASCII. A line break is a new line; a blank line starts a
new paragraph (the original's code `01`; each further blank line adds an empty line). Up to 1200
characters each. Placeholders:

* `{place:N}`: the place name of mission slot N (the originals' code `05 nn`): the named place
  the slot's object was put at, else the named place nearest to it.
* `{start}`, `{landing}`: the start and landing air bases' names.
* `{{`: a `{`.

The debrief shows the game's own story of the flight first (how and where you came down, the
originals' code `07`), then the text, then the scores, promotion and medals, and the damage report
(`02 06 02 08 02 09`), as in every original.

## Explore mode

`sturmovik --explore FILE.json` flies over a mission's map, `sturmovik --explore 1991` (1992, 1993)
over a campaign world as it is, to look around and note places for missions:

* the flight starts on the runway at once (no briefing, loadout or debrief) and the game ends
  with it;
* the player cannot be harmed by hits (the stream carries FREE.S's flag `0x8a`, which also turns
  the score off) and the enemies do not fire (the AI goes on as if it had: the mod's `hold_fire`);
  crashing into the ground still ends the flight;
* the position (x, z), the altitude (units above sea level, about feet) and the compass heading
  show at the bottom of the 3D view;
* **M** (the action `explore_marker`) drops a marker: it is appended to `explore-markers.json` in
  the config folder, which the editor imports (Import markers);
* the career is not touched: the flight is outside it, nothing is saved.

```json
{
  "format": 1,
  "markers": [
    {"name": "MARK 1", "year": 1991, "x": 235354, "z": 180919, "alt": 16, "heading": 0, "course": 0}
  ]
}
```

`heading` is an object's heading in degrees (as `objects[].heading`: an object placed with it points
the way the aircraft did), `course` the compass reading.

## Limits

Five mission slots, four waypoints (two of them TAKEOFF and LANDING), 256 objects, 16 objectives,
8 variants, 1200 characters a text. Type names and places must exist in the player's game. The
game's own limits apply as for the originals (for example, aircraft far from the player do not
fly).
