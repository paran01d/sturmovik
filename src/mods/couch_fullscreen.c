/* Mod "couch_fullscreen": start full screen when launched for couch play, with a controller and no
 * window to manage: RecompLauncher's Big Picture mode (RECOMPLAUNCHER_MODE=bigpicture), Steam's
 * Gaming Mode / Big Picture (SteamGamepadUI=1, the Steam Deck under gamescope) or any gamescope
 * session (GAMESCOPE_WAYLAND_DISPLAY). modern.cfg's fullscreen key, when it names one, still wins
 * (fullscreen = 0 keeps a window). Off, those variables do nothing; --fullscreen, modern.cfg and
 * Alt+Enter are the core's window handling and work either way. Never changes the game. */
#include <stdlib.h>
#include <string.h>

#include "mod.h"
#include "modern.h"

static bool couch_mode(void)
{
    const char *m = getenv("RECOMPLAUNCHER_MODE"), *s = getenv("SteamGamepadUI");
    return (m && !strcmp(m, "bigpicture")) || (s && !strcmp(s, "1")) || getenv("GAMESCOPE_WAYLAND_DISPLAY");
}

static void enable(void)
{
    if (couch_mode()) modern_start_fullscreen();
}

const mod mod_couch_fullscreen = {
    .id = "couch_fullscreen",
    .name = "Full screen for couch play",
    .about = "start full screen in Steam's Gaming Mode / Big Picture, gamescope or RecompLauncher's Big Picture mode",
    .kind = MOD_VIEW,
    .default_on = false,
    .enable = enable,
};
