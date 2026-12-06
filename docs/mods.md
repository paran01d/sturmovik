# Mods

Every change to the game that the 1990 original doesn't have is a mod: a separate unit that can be
switched on and off. With every mod off the game is the original. What the port needs to run on a
modern PC is not a mod and lives in the core: the platform layer (window, Alt+Enter, sound output,
input devices), the config folder, launcher support.

Players switch mods in `settings.ini`:

```ini
[mods]
cinematic = on
```

or for one run with `--mod NAME`, `--no-mod NAME` and `--original` (every mod off). `--list-mods`
lists them with their state and keys. Which wins: `--mod` / `--no-mod NAME`, then an option that
asks for one mod (`--roster` / `--no-roster` for `roster_first`; a modern display option such as
`--res 2` or `--modern` for `modern_display`, `--classic` against it; `mods_cli_imply`), then
`--original`, then `[mods]` (or an older settings key, below), then the mod's default. The order
on the command line doesn't matter.

Or on the setup screen (`--setup`, `src/setup.c`), which lists every mod in `k_mods` by itself and writes
the choices with `settings_store`. It runs before `mods_init`.

## The parts

| File | What |
|---|---|
| `src/mod.h` | The `mod` struct and the hooks |
| `src/mod.c` | The list of mods (`k_mods`), on/off from `[mods]` and the command line, `--list-mods`, the `[mods]` section of a new settings file, the hook dispatch |
| `src/mods/NAME.c` | One mod |

A mod is one file defining one `const mod mod_NAME`, plus one line in `k_mods` in `src/mod.c` (and
the file in `CMakeLists.txt`). Removing a mod is deleting those.

```c
const mod mod_cinematic = {
    .id = "cinematic",                 /* [mods] / --mod name */
    .name = "Cinematic fly-by view",
    .about = "Shift+F7: a camera on landmarks ahead follows the plane as it flies past",
    .kind = MOD_VIEW,
    .default_on = false,
    .actions = k_actions, .nactions = 1,
    .key = key,
    .view_start = view_start,
    .view_camera = view_camera,
};
```

## Kinds

- `MOD_VIEW`: what you see or hear. It must never change the simulation: a scripted flight ends
  exactly the same with the mod on (`tests/game/run.sh` checks this for each one).
- `MOD_INTERFACE`: menus, help, saves and the like. It must not change the simulation either.
- `MOD_GAMEPLAY`: changes how the game plays. Say how in `about`.

## Hooks

The core calls a hook only for enabled mods, so a mod that is off changes nothing. A mod reaches the
game only through these:

- `enable()`: once, from `mods_init` (after the settings file and the command line are read, before
  the game starts), for each enabled mod. For a mod that sets a flag or installs a callback in the
  core: `save_text` sets `g_career_saved` (career.h, called after every save), `roster_first` sets
  `g_fe_roster_first` (frontend.h, the original's DS:00da), `absolute_throttle` calls
  `controls_allow_absolute_throttle(true)`, `couch_fullscreen` calls `modern_start_fullscreen()`, `modern_display` calls
  `modern_enable()` (the modern display's machinery stays in modern.c / render_hd.c and does
  nothing until then). `controls.c` and
  `settings.c` never call mod code (the pad test links them alone), so a mod that changes how they
  behave calls a small setter of theirs from here.
- `key(g, code)`: an in-flight key code the original's key switch doesn't use. It is called from the
  switch's `default:` branch, before the flight model sees the code, so a mod can only take codes the
  original ignores. Return true when the mod took it.
- `view_start(g)` and `view_camera(g, c, &yaw, &pitch, &roll, &zoom_bias)`: a view of the mod's own.
  `game_mod_view(g, &mod_NAME)` switches to it (as F1-F10 switch the original's views, with the same
  resets). `view_camera` runs every frame: it sets the camera position (`c->x/y/z`, raw units), the
  view angles and the zoom step added to the player's zoom (the original's outside views add 1 or
  2). Return true on a cut: the core then flushes the renderer's caches and the modern display's
  interpolation.

- `menu_entry()` and `menu_open(&pick)`: an entry of the mod's own after the original mission list
  (`mission_select_screen` in `frontend.c` asks every enabled mod for its text; with one, the
  campaign's 11 rows and it are drawn 10 px apart instead of 11 so the 12th stays above the keys
  line). Choosing it runs `menu_open`, the mod's page (drawn with the front end's pictures and
  fonts); it returns true with an `fe_mission` (`frontend.h`: the file name to load, title, year,
  `career`) or false for the list again. A mission with `career = false` is flown outside the
  career: `career_hold` (`career.h`) from its briefing to the end of its debrief, no saves, no
  promotion offer, then everything put back; a temporary pilot flies it when none is active. After
  its debrief the mod's page opens again. `frontend_start_mission(&pick)` starts at such a
  mission's briefing (`--custom-mission`).
- `mission_file(name, &data, &len)`: the bytes of a mission (or world) file the loader would read
  from the archives (`load_scenario_file` in `mission.c`); return true with a malloc'd buffer. The
  loader parses it as any `.S`, so the mission's objects are made exactly as the originals' are.
  `mission.c` reaches it through `g_mission_file_hook`, which `mods_init` sets only while a mod with
  this hook is on (the AI and collision test harnesses link `mission.c` without the mods).
- `mission_code(file)`: after a mission file is loaded, a `mission_code` (`mission.h`) to run in
  place of its 8086 overlay, or NULL: `briefing(dst, variant, year)`, `kill(object, slot)` (every
  destroyed object; the overlay only hears of slot objects), `event(code)`, `debrief(dst, landing,
  year, &raw)` with the overlay's text codes and raw score, and `career` (false: as above).
  `g_mission_code_hook`, set like the file hook.

- `frame_draw(g)`: every frame in flight, after the HUD and the cockpit (`draw_frame` in
  `game.c`): draw over the 3D view's 2D layer. Only draw; in the cockpit, stay above row 131 (the
  panel below is drawn incrementally).
- `hold_fire(launcher)`: an AI brain is about to fire (`ai_ext_launch`); true holds the shot (the
  AI goes on as if it had fired).

`custom_missions` (src/mods/custom_missions.c, the format in src/mods/cmission.c and
`docs/formats/custom-missions.md`) uses the menu and mission hooks, and in explore mode
(`--explore`) `key`, `frame_draw` and `hold_fire`.

`warp` (src/mods/warp.c) uses `key` and `frame_draw`, and calls `game_warp` (`game.h`), the core's
fast-forward: the game loop's world step without drawing, sound or keys, with an autopilot holding
the player level (`fm_hold_level`, `fm.h`), until the point or a threat.

New hook points are added when a mod needs them: each is one call in the core, made only for enabled
mods.

## Options of their own

A mod that had a command-line option before it was one keeps it: the option calls
`mods_cli_imply("NAME", on)` from `main.c` while the command line is parsed (`--roster` /
`--no-roster` switch `roster_first`; `modern_args_want()` tells `main.c` whether a display
option asked for `modern_display`). The player asked for it explicitly, so it beats `[mods]` and
`--original`; `--mod` / `--no-mod NAME` beat it. A new mod's own options do the same:
`custom_missions`'s `--custom-mission`, `--missions-dir`, `--explore`, `--mission-editor` (its web server:
`docs/mission-editor.md`) and
`--export-world` switch it on (`src/mods/custom_missions.h` has the functions `main.c` calls).

## Older settings

An addition that had its own settings key before it was a mod names it in `old_section` /
`old_key` (`save_text`: `[save]` `text_copy`). When `[mods]` doesn't name the mod, `true` there
switches it on, with one line on stderr pointing at `[mods]`. `[mods]` and the command line win.

## Keys

A mod's keys are controls actions (`controls_action` in `src/controls.h`). The code is the key code
the original's in-flight switch would see: a shifted F-key is `scan << 8 | 2` (Shift+F7 = `0x4102`),
a letter is its character. Pick one the original doesn't use. While the mod is on, the action joins
the bindings: players can rebind it in `[keyboard]` / `[gamepad]` / `[joystick]`, and the F12 help
lists it after the original's keys (the F12 help is itself a mod, `key_help`, the only one on by default). While the mod is off its key does what it did in the original.

## Tests

Add the mod's cases to the suite that covers what it touches (a view: `tests/game/run.sh`). Test it
with `--mod NAME`, and test that it does nothing when it is off (the default for every mod but the
F12 help, `key_help`; test that one with `--no-mod key_help`). A view or interface mod also checks
that a scripted flight ends the same with it on and off (`tests/game/run.sh` compares the
`SU_GAME_TRACE` lines).
