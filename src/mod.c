#include "mod.h"

#include <string.h>

#include "compat.h"
#include "settings.h"

/* ---- the mods: one line each (the mod itself is src/mods/NAME.c) ------------------------ */
extern const mod mod_key_help;
extern const mod mod_cinematic;
extern const mod mod_save_text;
extern const mod mod_roster_first;
extern const mod mod_absolute_throttle;
extern const mod mod_couch_fullscreen;
extern const mod mod_modern_display;

static const mod *const k_mods[] = {
    &mod_key_help,
    &mod_cinematic,
    &mod_save_text,
    &mod_roster_first,
    &mod_absolute_throttle,
    &mod_couch_fullscreen,
    &mod_modern_display,
};
#define NMODS ((int)(sizeof k_mods / sizeof k_mods[0]))

static bool g_on[NMODS];
static signed char g_cli[NMODS]; /* command line --mod / --no-mod: 1 on, 0 off, -1 not given */
static signed char g_imp[NMODS]; /* implied by another option (mods_cli_imply): the same */
static bool g_cli_seen, g_original;

int mods_count(void) { return NMODS; }
const mod *mods_at(int i) { return i >= 0 && i < NMODS ? k_mods[i] : NULL; }

static int find(const char *id)
{
    for (int i = 0; i < NMODS; i++)
        if (!strcasecmp(k_mods[i]->id, id)) return i;
    return -1;
}

bool mods_arg(int argc, char **argv, int *i)
{
    const char *a = argv[*i];
    if (!g_cli_seen) memset(g_cli, -1, sizeof g_cli), memset(g_imp, -1, sizeof g_imp), g_cli_seen = true;
    if (!strcmp(a, "--original")) {
        g_original = true;
        return true;
    }
    bool on = !strcmp(a, "--mod");
    if (!on && strcmp(a, "--no-mod")) return false;
    if (*i + 1 >= argc) {
        fprintf(stderr, "%s: which mod? (--list-mods)\n", a);
        return true;
    }
    const char *id = argv[++*i];
    int m = find(id);
    if (m < 0) fprintf(stderr, "%s %s: no such mod (--list-mods lists them)\n", a, id);
    else g_cli[m] = on;
    return true;
}

void mods_cli_imply(const char *id, bool on)
{
    if (!g_cli_seen) memset(g_cli, -1, sizeof g_cli), memset(g_imp, -1, sizeof g_imp), g_cli_seen = true;
    int m = find(id);
    if (m >= 0) g_imp[m] = on;
}

void mods_init(void)
{
    if (!g_cli_seen) memset(g_cli, -1, sizeof g_cli), memset(g_imp, -1, sizeof g_imp), g_cli_seen = true;
    for (int i = 0; i < NMODS; i++) {
        const mod *m = k_mods[i];
        bool on = m->default_on, old = false;
        if (settings_str("mods", m->id, NULL)) on = settings_bool("mods", m->id, m->default_on);
        else if (m->old_key && settings_str(m->old_section, m->old_key, NULL)) /* before it was a mod */
            on = old = settings_bool(m->old_section, m->old_key, false);
        g_on[i] = g_cli[i] >= 0 ? g_cli[i] == 1 : g_imp[i] >= 0 ? g_imp[i] == 1 : !g_original && on;
        if (old && g_on[i])
            fprintf(stderr, "settings: [%s] %s = true is now the %s mod: switched on (use [mods] %s = on)\n",
                    m->old_section, m->old_key, m->id, m->id);
    }
    const char *k; /* typos in [mods] */
    for (int i = 0; (k = ini_key_at(settings(), "mods", i)); i++)
        if (find(k) < 0) fprintf(stderr, "settings: [mods] unknown mod '%s' (--list-mods lists them)\n", k);
    for (int i = 0; i < NMODS; i++)
        if (g_on[i] && k_mods[i]->nactions) controls_add_actions(k_mods[i]->actions, k_mods[i]->nactions);
    for (int i = 0; i < NMODS; i++)
        if (g_on[i] && k_mods[i]->enable) k_mods[i]->enable();
}

bool mod_on(const mod *m)
{
    for (int i = 0; i < NMODS; i++)
        if (k_mods[i] == m) return g_on[i];
    return false;
}

static const char *kind_name(mod_kind k)
{
    return k == MOD_VIEW ? "view" : k == MOD_INTERFACE ? "interface" : "gameplay";
}

void mods_list(FILE *f)
{
    fprintf(f, "Mods (changes the original game doesn't have; [mods] in settings.ini, --mod / --no-mod NAME,\n"
               "--original for none):\n");
    for (int i = 0; i < NMODS; i++) {
        const mod *m = k_mods[i];
        fprintf(f, "  %-18s %-3s %-9s %s: %s\n", m->id, g_on[i] ? "on" : "off", kind_name(m->kind), m->name, m->about);
        for (int a = 0; a < m->nactions; a++)
            fprintf(f, "  %-18s     key: %s = %s (%s)\n", "", m->actions[a].name, m->actions[a].keys, m->actions[a].what);
    }
}

void mods_write_defaults(FILE *f)
{
    fprintf(f, "[mods]\n"
               "; changes the original game doesn't have, each one on or off. With all\n"
               "; of them off the game is the 1990 original. A mod's keys go in [keyboard] / [gamepad] /\n"
               "; [joystick] like any other action while it is on.\n");
    for (int i = 0; i < NMODS; i++) {
        const mod *m = k_mods[i];
        fprintf(f, "; %s (%s): %s\n", m->name, kind_name(m->kind), m->about);
        for (int a = 0; a < m->nactions; a++)
            fprintf(f, ";   action %s = %s (%s)\n", m->actions[a].name, m->actions[a].keys, m->actions[a].what);
        fprintf(f, "%s = %s\n", m->id, m->default_on ? "on" : "off");
    }
}

bool mods_key(game_t *g, int code)
{
    for (int i = 0; i < NMODS; i++)
        if (g_on[i] && k_mods[i]->key && k_mods[i]->key(g, code)) return true;
    return false;
}
