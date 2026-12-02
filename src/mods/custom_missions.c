/* Mod "custom_missions": missions players make, in their own list after the original ones.
 *
 * The mission files (docs/formats/custom-missions.md) are the .json files in <config>/missions (and
 * --missions-dir DIR). The mission select screen gets a last entry, "Custom missions", that opens
 * their page, drawn like the original list. A mission is built by the game's own loader from a
 * .S stream made from the file (mission_file hook), so its objects behave exactly as in the
 * original missions; a small objective engine stands in for the mission's 8086 overlay
 * (mission_code hook): the briefing, the kill and event hooks, and the debrief with its raw score
 * (1000 / 500 / 0), so the debrief, score and medals screens work as for any mission. A custom
 * mission is flown outside the career (fe_mission.career = false): rank, medals, campaign
 * progress and the roster are as before afterwards. Files that cannot be flown are listed with a
 * one-line reason (also on stderr) and never stop the game. Never changes the simulation. */
#include "custom_missions.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cmission.h"
#include "compat.h"
#include "fm.h"
#include "gfx.h"
#include "input.h"
#include "json.h"
#include "mod.h"
#include "platform.h"
#include "text.h"

#define MAX_DIRS 4
#define MAX_FILES 200
#define PREFIX "*CM" /* the file name the front end loads: *CM<n> (no original has a '*') */

static const char *g_dirs[MAX_DIRS];
static int g_ndirs;

typedef struct {
    char path[512];
    char name[64];     /* the file name */
    char menu[48];
    char reason[200];  /* empty when it can be flown */
} entry;
static entry *g_list;
static int g_nlist;
static cmission *g_cur;   /* the mission being flown */
static bool g_explore;    /* --explore: free flight over its map */

void custom_missions_add_dir(const char *dir)
{
    if (g_ndirs < MAX_DIRS) g_dirs[g_ndirs++] = dir;
}

const char *custom_missions_dir(int i) { return i < g_ndirs ? g_dirs[i] : NULL; }

static void missions_dir(char *out, size_t n) { plat_config_path(out, n, "missions"); }

static bool load_checked(const char *path, cmission *m, char *err, size_t n)
{
    return cm_load(path, m, err, n) && cm_check(m, err, n);
}

/* every *.json of the folders, checked */
static void scan(void)
{
    free(g_list);
    g_list = calloc(MAX_FILES, sizeof *g_list);
    g_nlist = 0;
    char cfg[1024];
    missions_dir(cfg, sizeof cfg);
    const char *dirs[MAX_DIRS + 1];
    int nd = 0;
    dirs[nd++] = cfg;
    for (int i = 0; i < g_ndirs; i++) dirs[nd++] = g_dirs[i];
    cmission *m = malloc(sizeof *m);
    for (int d = 0; d < nd && m; d++) {
        char **names;
        int n = plat_list_dir(dirs[d], ".json", &names);
        for (int i = 0; i < n; i++) {
            if (g_nlist < MAX_FILES) {
                entry *e = &g_list[g_nlist++];
                snprintf(e->path, sizeof e->path, "%s" PLAT_SEP "%s", dirs[d], names[i]);
                snprintf(e->name, sizeof e->name, "%s", names[i]);
                if (load_checked(e->path, m, e->reason, sizeof e->reason)) {
                    snprintf(e->menu, sizeof e->menu, "%s", m->menu);
                } else {
                    if (!e->reason[0]) snprintf(e->reason, sizeof e->reason, "cannot be read");
                    fprintf(stderr, "custom missions: %s: %s\n", e->path, e->reason);
                }
                cm_free(m);
            }
            free(names[i]);
        }
        free(names);
    }
    free(m);
}

/* ---- the page: the mission select screen's look (clipB, the proportional font, 11 px rows;
 * 11 a page, so the last row stays above the keys line) ---- */

#define PAGE 11
static int g_sel;

static void draw_page(const char *dir)
{
    gfx_load_screen_pic("clipB");
    text_window_set(0x18, 0x1e, 0xd0, 0xa0, 0, 0, NULL);
    const text_window *w = &g_textwin;
    gfx_set_font(&g_font_prop);
    g_text_fg = 0;
    gfx_text_centered("Custom Missions", w->ix, w->ix + w->iw - 1, w->iy + 9);
    if (!g_nlist) {
        gfx_text(w->ix + 8, w->iy + 0x1e, "No mission files yet. Put them in");
        gfx_set_font(&g_font_4x6);
        char d[80];
        snprintf(d, sizeof d, "%.48s", dir);
        gfx_text4x6(w->ix + 8, w->iy + 0x2c, d);
        gfx_set_font(&g_font_prop);
        gfx_text(w->ix + 8, w->iy + 0x38, "(*.json), or make one with");
        gfx_text(w->ix + 8, w->iy + 0x44, "sturmovik --mission-editor");
    }
    int first = g_sel - g_sel % PAGE;
    for (int i = first; i < first + PAGE && i < g_nlist; i++) {
        const entry *e = &g_list[i];
        char t[72];
        if (e->reason[0]) snprintf(t, sizeof t, "x %s", e->name);
        else snprintf(t, sizeof t, "%s", e->menu);
        while (strlen(t) > 4 && gfx_text_w(t) > w->iw - 12) t[strlen(t) - 1] = 0;
        g_text_fg = i == g_sel ? 4 : e->reason[0] ? 8 : 0;
        gfx_text(w->ix + 8, (i % PAGE) * 0xb + w->iy + 0x1e, t);
    }
    g_text_fg = 4;
    gfx_text(0x40, 0xb8, "\x1b\x1c Select     \x1d Accept");
    if (g_nlist && g_list[g_sel].reason[0]) { /* why it cannot be flown, in the small font */
        char r[96];
        snprintf(r, sizeof r, "%.79s", g_list[g_sel].reason);
        for (char *p = r; *p; p++) *p = (char)toupper((unsigned char)*p); /* (the small font's lower case is Cyrillic) */
        gfx_fill_rect(0, 0xc1, 320, 7, 0, PATTERN_SOLID);
        g_text_fg = 15;
        gfx_text4x6(2, 0xc2, r);
    }
    gfx_set_font(&g_font_prop);
    g_text_fg = 0;
}

static bool pick_entry(int i, fe_mission *pick, char *err, size_t errn)
{
    if (!g_cur) g_cur = malloc(sizeof *g_cur);
    else cm_free(g_cur);
    if (!g_cur || !load_checked(g_list[i].path, g_cur, err, errn)) return false;
    memset(pick, 0, sizeof *pick);
    snprintf(pick->file, sizeof pick->file, PREFIX "%d", i);
    snprintf(pick->title, sizeof pick->title, "%s", g_cur->menu);
    pick->year = g_cur->year;
    pick->career = false;
    return true;
}

static bool menu_open(fe_mission *pick)
{
    char dir[1024], probe[1100];
    missions_dir(dir, sizeof dir);
    snprintf(probe, sizeof probe, "%s" PLAT_SEP "x", dir);
    plat_mkdirs(probe); /* the folder, so players find where the files go */
    scan();
    if (g_sel >= g_nlist) g_sel = 0;
    draw_page(dir);
    input_flush();
    for (;;) {
        int k = input_wait_key(), to = g_sel, r = g_sel % PAGE;
        if (k == KEY_ESC) return false;
        if (k == KEY_PGUP) to = g_sel - (r < 1 ? PAGE : r);
        else if (k == KEY_PGDN) to = g_sel + (r < PAGE - 1 ? PAGE - 1 - r : PAGE);
        else if (k == KEY_HOME) to = 0;
        else if (k == KEY_END) to = g_nlist - 1;
        else if (k == KEY_UP || k == KEY_LEFT) to = g_sel - 1;
        else if (k == KEY_DOWN || k == KEY_RIGHT) to = g_sel + 1;
        else if (k == KEY_ENTER && g_nlist && !g_list[g_sel].reason[0]) {
            entry *e = &g_list[g_sel];
            if (pick_entry(g_sel, pick, e->reason, sizeof e->reason)) {
                fprintf(stderr, "custom missions: %s: '%s'\n", e->path, pick->title);
                return true;
            }
            fprintf(stderr, "custom missions: %s: %s\n", e->path, e->reason);
        }
        if (to >= g_nlist) to = g_nlist - 1;
        if (to < 0) to = 0;
        g_sel = to;
        draw_page(dir);
    }
}

static const char *menu_entry(void) { return "Custom missions"; }

/* ---- the loader's hooks ---- */

static bool is_ours(const char *name) { return !strncmp(name, PREFIX, strlen(PREFIX)) && g_cur; }

static bool mission_file(const char *name, uint8_t **data, size_t *len)
{
    if (!is_ours(name)) return false;
    cm_engine_base(g_mis.nobj);
    *data = cm_compile(g_cur, g_explore, len);
    if (getenv("SU_MISSION_STREAM")) { /* test aid: the .S stream made from the file */
        FILE *f = fopen(getenv("SU_MISSION_STREAM"), "wb");
        if (f) fwrite(*data, 1, *len, f), fclose(f);
    }
    return *data != NULL;
}

static const mission_code *mission_code_for(const char *file) { return is_ours(file) ? cm_engine_start(g_cur) : NULL; }

/* ---- the command line ---- */

bool custom_missions_start(const char *path)
{
    if (!g_cur) g_cur = malloc(sizeof *g_cur);
    char err[256];
    if (!g_cur || !load_checked(path, g_cur, err, sizeof err)) {
        fprintf(stderr, "%s: %s\n", path, err);
        return false;
    }
    fe_mission pick = {{0}, {0}, g_cur->year, false, false};
    snprintf(pick.file, sizeof pick.file, PREFIX "x");
    snprintf(pick.title, sizeof pick.title, "%s", g_cur->menu);
    frontend_start_mission(&pick);
    return true;
}

/* ---- explore mode: free flight over a mission's map or a year's world ----
 * The stream carries FREE.S's flag (0x8a: no score, hits do the player no harm), the AI's shots
 * are held (hold_fire), the position shows at the bottom of the 3D view (frame_draw), and M drops
 * a marker into <config>/explore-markers.json for the editor. Never touches the career (flown
 * outside it, with nothing saved). */

enum { KEY_MARKER = 'm' };
static const controls_action k_actions[] = {
    {"explore_marker", KEY_MARKER, {'M'}, "M", "", "", "explore mode: drop a marker"},
};

bool custom_missions_explore(const char *arg)
{
    if (!g_cur) g_cur = malloc(sizeof *g_cur);
    if (!g_cur) return false;
    int year = atoi(arg);
    if (year >= 1991 && year <= 1993 && strlen(arg) == 4) {
        cm_blank(g_cur, year - 1991);
    } else {
        char err[256];
        if (!load_checked(arg, g_cur, err, sizeof err)) {
            fprintf(stderr, "%s: %s\n", arg, err);
            return false;
        }
    }
    g_explore = true;
    fe_mission pick = {{0}, {0}, g_cur->year, false, true};
    snprintf(pick.file, sizeof pick.file, PREFIX "e");
    snprintf(pick.title, sizeof pick.title, "%s", g_cur->menu);
    frontend_start_mission(&pick);
    return true;
}

static int compass(int heading) { return (360 - ((uint16_t)heading >> 3)) % 360; } /* hud.c compass_tape */

static void frame_draw(game_t *g)
{
    if (!g_explore) return;
    char t[96];
    snprintf(t, sizeof t, "EXPLORE  X %ld  Z %ld  ALT %ld  HDG %03d   M: MARKER", (long)(fm_x(&g->fm) >> 8),
             (long)(fm_z(&g->fm) >> 8), (long)(fm_y(&g->fm) >> 8), compass(fm_heading(&g->fm)));
    int w = (int)strlen(t) * 4 + 4, x = (SCREEN_W - w) / 2;
    /* the bottom of the 3D view: above the cockpit's panel (rows 131 on are drawn incrementally
     * and must not be touched), else of the screen */
    int y = g->draw_cockpit || g->cockpit_hud ? 131 - 10 : SCREEN_H - 9;
    gfx_reset_clip();
    gfx_fill_rect(x, y, w, 8, 0, PATTERN_SOLID);
    uint8_t fg = g_text_fg;
    g_text_fg = 15;
    gfx_text4x6(x + 2, y + 1, t);
    g_text_fg = fg;
}

static bool hold_fire(uint16_t launcher)
{
    (void)launcher;
    return g_explore;
}

/* M: {name, year, x, z, alt, heading (an object's, degrees), course (the compass)} appended to
 * the markers file (read, then written again with the new one) */
static bool key(game_t *g, int code)
{
    if (!g_explore || (code != KEY_MARKER && code != 'M')) return false;
    char path[1024];
    plat_config_path(path, sizeof path, "explore-markers.json");
    jval *old = NULL;
    FILE *f = fopen(path, "rb");
    if (f) {
        static char buf[1 << 20];
        size_t n = fread(buf, 1, sizeof buf, f);
        fclose(f);
        char err[100];
        old = json_parse(buf, n, err, sizeof err);
    }
    const jval *list = json_get(old, "markers");
    int n = list && list->type == JSON_ARRAY ? list->count : 0;
    plat_mkdirs(path);
    f = fopen(path, "wb"); /* (the old markers are in memory: written again first) */
    if (!f) {
        json_free(old);
        game_message("CANNOT WRITE THE MARKERS FILE", 4);
        return true;
    }
    fprintf(f, "{\n  \"format\": 1,\n  \"markers\": [\n");
    for (int i = 0; i < n; i++) { /* the earlier ones, as they were */
        const jval *k = &list->items[i];
        const jval *nm = json_get(k, "name");
        fprintf(f, "    {\"name\": \"");
        for (const char *p = nm && nm->type == JSON_STRING ? nm->s : "?"; *p; p++)
            fprintf(f, *p == '"' || *p == '\\' ? "\\%c" : (unsigned char)*p < 0x20 ? "?" : "%c", *p);
        fprintf(f, "\"");
        static const char *const keys[] = {"year", "x", "z", "alt", "heading", "course"};
        for (int j = 0; j < 6; j++) {
            const jval *v = json_get(k, keys[j]);
            if (v && v->type == JSON_NUMBER) fprintf(f, ", \"%s\": %ld", keys[j], (long)v->n);
        }
        fprintf(f, "},\n");
    }
    int h = fm_heading(&g->fm);
    long x = (long)(fm_x(&g->fm) >> 8), z = (long)(fm_z(&g->fm) >> 8), alt = (long)(fm_y(&g->fm) >> 8);
    fprintf(f, "    {\"name\": \"MARK %d\", \"year\": %d, \"x\": %ld, \"z\": %ld, \"alt\": %ld, \"heading\": %d, \"course\": %d}\n  ]\n}\n",
            n + 1, 1991 + g_mis.year, x, z, alt, ((uint16_t)h >> 3) % 360, compass(h));
    bool ok = fclose(f) == 0;
    json_free(old);
    if (!ok) {
        game_message("CANNOT WRITE THE MARKERS FILE", 4);
        return true;
    }
    char msg[48];
    snprintf(msg, sizeof msg, "MARK %d DROPPED", n + 1);
    game_message(msg, 3);
    fprintf(stderr, "explore: %s at %ld,%ld alt %ld course %d -> %s\n", msg, x, z, alt, compass(h), path);
    return true;
}

int custom_missions_validate(const char *path, bool with_game)
{
    cmission *m = malloc(sizeof *m);
    char err[256];
    bool ok = m && cm_load(path, m, err, sizeof err) && (!with_game || cm_check(m, err, sizeof err));
    if (ok) {
        printf("%s: ok: \"%s\" (%d, %d objects, %d waypoints, %d objectives%s)%s\n", path, m->title, 1991 + m->year, m->nobj,
               m->nwp, m->ngoal, m->variants ? ", variants" : "", with_game ? "" : " - not checked against the game's files");
    } else {
        printf("%s: %s\n", path, m ? err : "out of memory");
    }
    if (m) cm_free(m);
    free(m);
    return ok ? 0 : 1;
}

const mod mod_custom_missions = {
    .id = "custom_missions",
    .name = "Custom missions",
    .about = "missions from mission files (<config>/missions/*.json): a Custom missions page after the mission list; "
             "flown outside the career",
    .kind = MOD_INTERFACE,
    .default_on = false,
    .actions = k_actions,
    .nactions = 1,
    .key = key,
    .frame_draw = frame_draw,
    .hold_fire = hold_fire,
    .menu_entry = menu_entry,
    .menu_open = menu_open,
    .mission_file = mission_file,
    .mission_code = mission_code_for,
};
