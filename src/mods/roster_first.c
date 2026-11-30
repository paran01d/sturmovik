/* Mod "roster_first": the pilot roster always comes first. The original skips it at start when
 * the saved roster has an active pilot (DS:00da, "force roster", starts at 0) and goes straight on
 * to Pravda / the mission list; with this mod the roster is shown first anyway, so you see who is
 * flying and can pick another pilot. --roster / --no-roster switch it for one run. Never changes
 * the game itself. */
#include "frontend.h"
#include "mod.h"

static void enable(void) { g_fe_roster_first = true; }

const mod mod_roster_first = {
    .id = "roster_first",
    .name = "Roster first",
    .about = "the pilot roster at start even with a saved active pilot (the original skips it)",
    .kind = MOD_INTERFACE,
    .default_on = false,
    .enable = enable,
};
