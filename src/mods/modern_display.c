/* Mod "modern_display": the modern display. Hi-res 3D (--res), wider pictures (--aspect), longer
 * view distance (--view-dist), interpolated frames (--interp), the --modern preset, modern.cfg and
 * F11 (modern / original display in flight). The machinery stays where it was (modern.c, the
 * compositor; render_hd.c, the hi-res renderer; the calls in game.c and view.c, which do nothing
 * while modern_on() is false); this mod switches it on. Off, the game is the original 320x200
 * display only: modern.cfg is not read, the display options are ignored and F11 does nothing.
 * A display option on the command line switches the mod on for that run (main.c), --classic off.
 * The window options (--window, --fullscreen, Alt+Enter) are the core's. Never changes the
 * simulation (tests/modern "sim"). */
#include "mod.h"
#include "modern.h"

enum { KEY_F11 = 0x8500 }; /* BIOS extended code for F11: the original's key switch ignores it */

static const controls_action k_actions[] = {
    {"display_toggle", KEY_F11, {0}, "F11", "", "", "modern / original display"},
};

static void enable(void) { modern_enable(); }

static bool key(game_t *g, int code)
{
    if (code != KEY_F11) return false;
    modern_toggle();
    return true;
}

const mod mod_modern_display = {
    .id = "modern_display",
    .name = "Modern display",
    .about = "hi-res 3D, wide pictures, longer view distance and smooth frames (modern.cfg, --modern, --res...)",
    .kind = MOD_VIEW,
    .default_on = false,
    .actions = k_actions,
    .nactions = 1,
    .enable = enable,
    .key = key,
};
