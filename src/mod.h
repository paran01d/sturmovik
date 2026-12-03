/* Mods: every change to the game that the original doesn't have is a mod, a separate unit in
 * src/mods/ that can be switched on and off. With every mod off the game is the 1990 original;
 * what the port needs to run on a modern PC (the window, sound output, input devices, the config
 * folder, launcher support) is not a mod and lives in the core.
 *
 * A mod is one file, src/mods/NAME.c, defining one `const mod mod_NAME` (and listed once in
 * mod.c's k_mods). It reaches the game only through the hooks below; the core calls them only for
 * enabled mods, so a mod that is off changes nothing. Keys a mod adds are controls actions
 * (controls.h): while it is on they can be rebound in [keyboard] / [gamepad] / [joystick] and show
 * in the F12 help; while it is off their keys do what they did in the original (nothing).
 * docs/mods.md has the details and a walk-through.
 *
 * Switched with [mods] NAME = on|off in settings.ini, or for one run with --mod NAME,
 * --no-mod NAME and --original (all off; --mod NAME still switches that one on); --list-mods
 * lists them. */
#ifndef SU_MOD_H
#define SU_MOD_H
#include <stdbool.h>
#include <stdio.h>

#include "controls.h"
#include "frontend.h"
#include "game.h"
#include "mission.h"

typedef enum {
    MOD_VIEW,      /* what you see or hear: never changes the simulation (tests check this) */
    MOD_INTERFACE, /* menus, help, saves and the like: never changes the simulation either */
    MOD_GAMEPLAY,  /* changes how the game plays */
} mod_kind;

typedef struct mod {
    const char *id;     /* the settings / command-line name: "cinematic" */
    const char *name;   /* "Cinematic fly-by view" */
    const char *about;  /* one line for --list-mods and the settings file */
    mod_kind kind;
    bool default_on;
    const controls_action *actions; /* keys it adds (may be NULL) */
    int nactions;
    /* an older settings key that switched this addition on before it was a mod (section, key;
     * NULL = none): true there turns the mod on when [mods] doesn't name it, with a note on
     * stderr pointing at [mods] */
    const char *old_section, *old_key;

    /* once, from mods_init (after the settings and the command line), for an enabled mod: set a
     * flag or install a callback in the core */
    void (*enable)(void);

    /* in flight: a key code the original's key switch doesn't use (a mod action's code, say);
     * return true when the mod took it */
    bool (*key)(game_t *g, int code);
    /* a view of the mod's own (game_mod_view starts it): view_start once when it is chosen,
     * view_camera every frame. view_camera sets the camera position (c->x/y/z), the view angles
     * and the zoom step added to the player's zoom, and returns true on a cut (the core then
     * flushes the renderer's caches and the modern display's interpolation) */
    void (*view_start)(game_t *g);
    bool (*view_camera)(game_t *g, rcamera *c, int *yaw, int *pitch, int *roll, int *zoom_bias);

    /* the mission select screen: an entry after the original list (menu_entry returns its text,
     * NULL = none this time). Choosing it runs menu_open, the mod's own page (drawn with the
     * front end's pictures and fonts), which returns true with a mission picked (*pick filled
     * in; the front end loads pick->file through mission_file) or false to go back to the list */
    const char *(*menu_entry)(void);
    bool (*menu_open)(fe_mission *pick);
    /* mission load: the bytes of a mission or world file the loader would read from the game's
     * archives (return true with a malloc'd buffer; the loader keeps and frees it), and after a
     * mission file is loaded, native code to run in place of its 8086 overlay (NULL = none) */
    bool (*mission_file)(const char *name, uint8_t **data, size_t *len);
    const mission_code *(*mission_code)(const char *file);

    /* in flight: draw over the frame (the 2D layer, after the HUD and the cockpit), every frame;
     * it must only draw */
    void (*frame_draw)(game_t *g);
    /* in flight: return true to stop object `launcher` (an AI brain) from firing this shot (the AI
     * goes on as if it had fired) */
    bool (*hold_fire)(uint16_t launcher);
} mod;

/* command line: --mod NAME, --no-mod NAME, --original; true when argv[*i] was one (and its
 * argument consumed). --list-mods is answered by mods_list. */
bool mods_arg(int argc, char **argv, int *i);
/* another command-line option that asks for a mod for this run (--roster: roster_first on,
 * --no-roster: off). It beats [mods] and --original; --mod / --no-mod NAME beat it. */
void mods_cli_imply(const char *id, bool on);
/* after settings_init: which mods are on ([mods], then the command line), and their actions
 * registered with the controls */
void mods_init(void);
/* before mods_init: what mods_init would make of mod i, and whether the command line decides it */
bool mods_resolve(int i);
bool mods_locked(int i);
bool mod_on(const mod *m);
int mods_count(void);
const mod *mods_at(int i);
void mods_list(FILE *f);           /* --list-mods */
void mods_write_defaults(FILE *f); /* the [mods] section of the settings file's defaults */

/* hooks the core calls */
bool mods_key(game_t *g, int code);
/* mission select: the enabled mods' extra entries (up to max; their texts and mods), and opening
 * one */
int mods_menu_entries(const char **text, const mod **who, int max);
bool mods_menu_open(const mod *m, fe_mission *pick);
void mods_frame_draw(game_t *g);
bool mods_hold_fire(uint16_t launcher);

#endif
