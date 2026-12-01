/* Custom missions: the file, the checks, the .S stream and the objective engine (cmission.h). */
#include "cmission.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "compat.h"
#include "exe.h"
#include "game.h"
#include "json.h"
#include "world.h"

/* ------------------------------------------------------------------------------------------ */
/* errors: "line L: path: what"                                                               */

typedef struct {
    char *err;
    size_t n;
    bool bad;
} ck;

static bool bad(ck *c, int line, const char *fmt, ...)
{
    if (c->bad) return false;
    c->bad = true;
    int k = line > 0 ? snprintf(c->err, c->n, "line %d: ", line) : 0;
    if (k < 0 || (size_t)k >= c->n) return false;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(c->err + k, c->n - (size_t)k, fmt, ap);
    va_end(ap);
    return false;
}

static bool is_comment_key(const char *k) { return k[0] == '_' || k[0] == '$'; }

/* every key of object v must be in the NULL-terminated list (comments: keys starting with _ or $) */
static bool known_keys(ck *c, const jval *v, const char *path, const char *const *keys)
{
    for (int i = 0; i < v->count; i++) {
        const char *k = v->keys[i];
        bool ok = is_comment_key(k);
        for (int j = 0; keys[j] && !ok; j++) ok = !strcmp(keys[j], k);
        if (!ok) return bad(c, v->items[i].line, "%s: unknown key \"%s\"", path, k);
    }
    return true;
}

static bool want(ck *c, const jval *v, json_type t, const char *path)
{
    if (v->type == t) return true;
    return bad(c, v->line, "%s: should be %s, not %s", path, json_type_name(t), json_type_name(v->type));
}

static bool get_int(ck *c, const jval *o, const char *key, const char *path, long lo, long hi, long *out)
{
    const jval *v = json_get(o, key);
    if (!v) return true;
    char p[96];
    snprintf(p, sizeof p, "%s.%s", path, key);
    if (!want(c, v, JSON_NUMBER, p)) return false;
    if (v->n != (double)(long)v->n) return bad(c, v->line, "%s: should be a whole number", p);
    if (v->n < lo || v->n > hi) return bad(c, v->line, "%s: %ld is out of range (%ld..%ld)", p, (long)v->n, lo, hi);
    *out = (long)v->n;
    return true;
}

static bool get_num(ck *c, const jval *o, const char *key, const char *path, double lo, double hi, double *out)
{
    const jval *v = json_get(o, key);
    if (!v) return true;
    char p[96];
    snprintf(p, sizeof p, "%s.%s", path, key);
    if (!want(c, v, JSON_NUMBER, p)) return false;
    if (v->n < lo || v->n > hi) return bad(c, v->line, "%s: %g is out of range (%g..%g)", p, v->n, lo, hi);
    *out = v->n;
    return true;
}

static bool get_bool(ck *c, const jval *o, const char *key, const char *path, bool *out)
{
    const jval *v = json_get(o, key);
    if (!v) return true;
    char p[96];
    snprintf(p, sizeof p, "%s.%s", path, key);
    if (!want(c, v, JSON_BOOL, p)) return false;
    *out = v->b;
    return true;
}

/* plain ASCII the game's fonts can show; max characters (not counting placeholders' expansion) */
static bool ascii_ok(ck *c, const jval *v, const char *path, bool newlines)
{
    for (const unsigned char *p = (const unsigned char *)v->s; *p; p++)
        if (!((*p >= 0x20 && *p < 0x7f) || (newlines && *p == '\n')))
            return bad(c, v->line, "%s: %s the game's fonts do not have (plain ASCII only)", path,
                       *p >= 0x80 ? "a character" : "a control character");
    return true;
}

static bool get_str(ck *c, const jval *o, const char *key, const char *path, char *out, size_t max, bool required)
{
    const jval *v = json_get(o, key);
    char p[96];
    snprintf(p, sizeof p, "%s.%s", path, key);
    if (!v) return required ? bad(c, o->line, "%s: missing", p) : true;
    if (!want(c, v, JSON_STRING, p) || !ascii_ok(c, v, p, false)) return false;
    if (strlen(v->s) >= max) return bad(c, v->line, "%s: longer than %d characters", p, (int)max - 1);
    if (required && !v->s[0]) return bad(c, v->line, "%s: empty", p);
    snprintf(out, max, "%s", v->s);
    return true;
}

/* ------------------------------------------------------------------------------------------ */
/* parsing                                                                                    */

static bool parse_variants(ck *c, const jval *o, const char *path, unsigned *mask)
{
    const jval *v = json_get(o, "variants");
    *mask = 0;
    if (!v) return true;
    char p[96];
    snprintf(p, sizeof p, "%s.variants", path);
    if (!want(c, v, JSON_ARRAY, p)) return false;
    if (!v->count) return bad(c, v->line, "%s: empty (leave it out for every variant)", p);
    for (int i = 0; i < v->count; i++) {
        const jval *e = &v->items[i];
        if (e->type != JSON_NUMBER || e->n != (int)e->n || e->n < 0 || e->n >= CM_MAX_VARIANTS)
            return bad(c, e->line, "%s[%d]: a variant number 0..%d", p, i, CM_MAX_VARIANTS - 1);
        *mask |= 1u << (int)e->n;
    }
    return true;
}

/* x/z, location (+dx/dz), or near: "start" | object id (+dx/dz); optional alt */
static bool parse_pos(ck *c, const jval *o, const char *path, cm_pos *pos, bool required)
{
    memset(pos, 0, sizeof *pos);
    pos->line = o->line;
    const jval *x = json_get(o, "x"), *z = json_get(o, "z"), *loc = json_get(o, "location"), *near = json_get(o, "near");
    int forms = (x || z) + (loc != NULL) + (near != NULL);
    if (forms > 1) return bad(c, o->line, "%s: give the position one way: x and z, or location, or near", path);
    if (!forms) return required ? bad(c, o->line, "%s: no position (x and z, location or near)", path) : true;
    double d = 0;
    if (x || z) {
        if (!x || !z) return bad(c, o->line, "%s: x and z go together", path);
        pos->kind = CM_POS_XZ;
        if (!get_num(c, o, "x", path, -0x3fffff, 0x3fffff, &d)) return false;
        pos->x = (int32_t)d;
        if (!get_num(c, o, "z", path, -0x3fffff, 0x3fffff, &d)) return false;
        pos->z = (int32_t)d;
    } else {
        pos->kind = loc ? CM_POS_LOCATION : CM_POS_OBJECT;
        if (!get_str(c, o, loc ? "location" : "near", path, pos->ref, sizeof pos->ref, true)) return false;
        if (near && !strcmp(pos->ref, "start")) pos->kind = CM_POS_START;
        d = 0;
        if (!get_num(c, o, "dx", path, -0x3fffff, 0x3fffff, &d)) return false;
        pos->x = (int32_t)d;
        d = 0;
        if (!get_num(c, o, "dz", path, -0x3fffff, 0x3fffff, &d)) return false;
        pos->z = (int32_t)d;
    }
    if ((json_get(o, "dx") || json_get(o, "dz")) && pos->kind == CM_POS_XZ)
        return bad(c, o->line, "%s: dx/dz go with location or near", path);
    d = 0;
    if (!get_num(c, o, "alt", path, 0, 60000, &d)) return false;
    pos->alt = (int32_t)d;
    return true;
}

static bool parse_airbase(ck *c, const jval *o, const char *path, cm_pos *pos, bool landing, bool *is_wp)
{
    memset(pos, 0, sizeof *pos);
    pos->kind = CM_POS_RANDOM_AIRBASE; /* like every original: a random (other) air base */
    if (!o) return true;
    pos->line = o->line;
    if (!want(c, o, JSON_OBJECT, path)) return false;
    static const char *const ks[] = {"airbase", "waypoint", NULL}, *const ks1[] = {"airbase", NULL};
    if (!known_keys(c, o, path, landing ? ks : ks1)) return false;
    const jval *wp = json_get(o, "waypoint"), *ab = json_get(o, "airbase");
    if (wp && ab) return bad(c, o->line, "%s: an air base or a waypoint, not both", path);
    if (wp) {
        *is_wp = true;
        return get_str(c, o, "waypoint", path, pos->ref, 16, true);
    }
    if (!ab) return bad(c, o->line, "%s: \"airbase\" missing", path);
    if (!get_str(c, o, "airbase", path, pos->ref, sizeof pos->ref, true)) return false;
    if (!strcmp(pos->ref, "random")) pos->kind = CM_POS_RANDOM_AIRBASE;
    else if (!strcmp(pos->ref, "start") && landing)
        return bad(c, o->line, "%s.airbase: not the start's: the flight ends 4 s after the aircraft stands still at its landing "
                               "point, so it would end on the runway before take-off (the originals land elsewhere)", path);
    else pos->kind = CM_POS_AIRBASE;
    return true;
}

/* placeholders: {place:N} (slot N's place, the overlays' code 05 nn), {start}, {landing}, {{ = { */
static bool check_text(ck *c, const jval *v, const char *path)
{
    if (!want(c, v, JSON_STRING, path) || !ascii_ok(c, v, path, true)) return false;
    if (strlen(v->s) > CM_MAX_TEXT) return bad(c, v->line, "%s: longer than %d characters", path, CM_MAX_TEXT);
    for (const char *p = v->s; *p; p++) {
        if (*p != '{') continue;
        if (p[1] == '{') {
            p++;
            continue;
        }
        if (!strncmp(p, "{start}", 7) || !strncmp(p, "{landing}", 9)) continue;
        if (!strncmp(p, "{place:", 7) && p[7] >= '0' && p[7] <= '4' && p[8] == '}') continue;
        return bad(c, v->line, "%s: unknown placeholder near \"%.12s\" ({place:0}..{place:4}, {start}, {landing}; {{ for a brace)",
                   path, p);
    }
    return true;
}

static char *dup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = malloc(n);
    if (d) memcpy(d, s, n);
    return d;
}

static bool parse_debrief_set(ck *c, const jval *o, const char *path, char *out[3])
{
    if (!want(c, o, JSON_OBJECT, path)) return false;
    static const char *const ks[] = {"success", "partial", "failure", NULL};
    if (!known_keys(c, o, path, ks)) return false;
    for (int k = 0; k < 3; k++) {
        const jval *t = json_get(o, ks[k]);
        char p[96];
        snprintf(p, sizeof p, "%s.%s", path, ks[k]);
        if (!t) {
            if (k == CM_PARTIAL) continue; /* falls back to the failure text */
            return bad(c, o->line, "%s: missing", p);
        }
        if (!check_text(c, t, p)) return false;
        out[k] = dup(t->s);
    }
    return true;
}

static int find_object(const cmission *m, const char *id)
{
    for (int i = 0; i < m->nobj; i++)
        if (m->obj[i].id[0] && !strcmp(m->obj[i].id, id)) return i;
    return -1;
}

static int find_waypoint(const cmission *m, const char *name)
{
    for (int i = 0; i < m->nwp; i++)
        if (!strcasecmp(m->wp[i].name, name)) return i;
    return -1;
}

/* object i is one the goal names (an id, a group, or "all" = every target) */
static bool goal_has(const cmission *m, const char *what, int i)
{
    const cm_object *o = &m->obj[i];
    if (!strcmp(what, "all")) return o->target;
    return (o->id[0] && !strcmp(o->id, what)) || (o->group[0] && !strcmp(o->group, what));
}

static bool parse_goal(ck *c, cmission *m, const jval *o, const char *path, cm_goal *g)
{
    memset(g, 0, sizeof *g);
    g->line = o->line;
    if (!want(c, o, JSON_OBJECT, path)) return false;
    char type[16];
    if (!get_str(c, o, "type", path, type, sizeof type, true)) return false;
    long n;
    if (!strcmp(type, "destroy")) {
        static const char *const ks[] = {"type", "targets", "count", "partial", "required", NULL};
        if (!known_keys(c, o, path, ks)) return false;
        g->type = CM_GOAL_DESTROY;
        snprintf(g->what, sizeof g->what, "all");
        if (!get_str(c, o, "targets", path, g->what, sizeof g->what, false)) return false;
        n = 0;
        if (!get_int(c, o, "count", path, 0, CM_MAX_OBJECTS, &n)) return false;
        g->count = (int)n;
        n = 1;
        if (!get_int(c, o, "partial", path, 0, CM_MAX_OBJECTS, &n)) return false;
        g->partial = (int)n;
    } else if (!strcmp(type, "photograph")) {
        static const char *const ks[] = {"type", "target", "photos", "intact", "required", NULL};
        if (!known_keys(c, o, path, ks)) return false;
        g->type = CM_GOAL_PHOTOGRAPH;
        if (!get_str(c, o, "target", path, g->what, sizeof g->what, true)) return false;
        n = 8;
        if (!get_int(c, o, "photos", path, 1, 100, &n)) return false;
        g->photos = (int)n;
        g->intact = true;
        if (!get_bool(c, o, "intact", path, &g->intact)) return false;
    } else if (!strcmp(type, "protect")) {
        static const char *const ks[] = {"type", "objects", "pickup", "required", NULL};
        if (!known_keys(c, o, path, ks)) return false;
        g->type = CM_GOAL_PROTECT;
        g->required = true;
        if (!get_str(c, o, "objects", path, g->what, sizeof g->what, true)) return false;
        const jval *pk = json_get(o, "pickup");
        if (pk) {
            char p[96];
            snprintf(p, sizeof p, "%s.pickup", path);
            static const char *const pks[] = {"by", "at", "wait", "messages", NULL};
            if (!want(c, pk, JSON_OBJECT, p) || !known_keys(c, pk, p, pks)) return false;
            g->pickup = true;
            if (!get_str(c, pk, "by", p, g->by, sizeof g->by, true) || !get_str(c, pk, "at", p, g->at, sizeof g->at, true))
                return false;
            n = 60;
            if (!get_int(c, pk, "wait", p, 0, 600, &n)) return false;
            g->wait = (int)n;
            snprintf(g->msg[0], sizeof g->msg[0], "THE HELICOPTER IS APPROACHING THE PICKUP ZONE");
            snprintf(g->msg[1], sizeof g->msg[1], "THE HELICOPTER IS LEAVING THE PICKUP ZONE");
            snprintf(g->msg[2], sizeof g->msg[2], "THE HELICOPTER IS BACK AT BASE");
            const jval *ms = json_get(pk, "messages");
            if (ms) {
                char q[112];
                snprintf(q, sizeof q, "%s.messages", p);
                static const char *const mks[] = {"approach", "leave", "home", NULL};
                if (!want(c, ms, JSON_OBJECT, q) || !known_keys(c, ms, q, mks)) return false;
                for (int k = 0; k < 3; k++)
                    if (!get_str(c, ms, mks[k], q, g->msg[k], 0x5f, false)) return false;
            }
        }
    } else if (!strcmp(type, "land")) {
        static const char *const ks[] = {"type", "waypoint", "required", NULL};
        if (!known_keys(c, o, path, ks)) return false;
        g->type = CM_GOAL_LAND;
        if (!get_str(c, o, "waypoint", path, g->what, 16, false)) return false;
    } else {
        return bad(c, o->line, "%s.type: \"%s\" is not an objective (destroy, photograph, protect, land)", path, type);
    }
    if (!get_bool(c, o, "required", path, &g->required)) return false;
    (void)m;
    return true;
}

static bool parse_root(ck *c, const jval *r, cmission *m)
{
    if (!want(c, r, JSON_OBJECT, "the file")) return false;
    static const char *const ks[] = {"format", "title", "menu_name", "year", "variants", "start", "landing", "populate",
                                     "waypoints", "objects", "objectives", "briefing", "debriefing", "author", "notes", NULL};
    if (!known_keys(c, r, "mission", ks)) return false;
    const jval *f = json_get(r, "format");
    if (!f) return bad(c, r->line, "\"format\": 1 missing (is this a custom mission file?)");
    if (f->type != JSON_NUMBER || f->n != 1) return bad(c, f->line, "format: %g is not a format this game reads (1)", f->type == JSON_NUMBER ? f->n : -1.0);
    if (!get_str(c, r, "title", "mission", m->title, sizeof m->title, true)) return false;
    snprintf(m->menu, sizeof m->menu, "%.44s", m->title);
    if (!get_str(c, r, "menu_name", "mission", m->menu, sizeof m->menu, false)) return false;
    long y = 0;
    if (!json_get(r, "year")) return bad(c, r->line, "mission.year: missing (1991, 1992 or 1993)");
    if (!get_int(c, r, "year", "mission", 1991, 1993, &y)) return false;
    m->year = (int)y - 1991;
    long nv = 0;
    if (!get_int(c, r, "variants", "mission", 0, CM_MAX_VARIANTS, &nv)) return false;
    if (nv == 1) nv = 0;
    m->variants = (int)nv;
    if (!parse_airbase(c, json_get(r, "start"), "start", &m->start, false, &m->landing_is_wp)) return false;
    if (!parse_airbase(c, json_get(r, "landing"), "landing", &m->landing, true, &m->landing_is_wp)) return false;
    m->populate = true;
    if (!get_bool(c, r, "populate", "mission", &m->populate)) return false;

    const jval *ws = json_get(r, "waypoints");
    if (ws) {
        if (!want(c, ws, JSON_ARRAY, "waypoints")) return false;
        if (ws->count > CM_MAX_WAYPOINTS) return bad(c, ws->line, "waypoints: more than %d", CM_MAX_WAYPOINTS);
        for (int i = 0; i < ws->count; i++) {
            char p[64];
            snprintf(p, sizeof p, "waypoints[%d]", i);
            const jval *o = &ws->items[i];
            cm_waypoint *w = &m->wp[m->nwp++];
            w->line = o->line;
            static const char *const wks[] = {"name", "x", "z", "location", "near", "dx", "dz", "alt", "variants", NULL};
            if (!want(c, o, JSON_OBJECT, p) || !known_keys(c, o, p, wks)) return false;
            if (!get_str(c, o, "name", p, w->name, sizeof w->name, true)) return false;
            if (!strcasecmp(w->name, "TAKEOFF") || !strcasecmp(w->name, "LANDING"))
                return bad(c, o->line, "%s.name: TAKEOFF and LANDING are added by the game", p);
            if (!parse_pos(c, o, p, &w->pos, true) || !parse_variants(c, o, p, &w->variants)) return false;
        }
    }
    const jval *os = json_get(r, "objects");
    if (os) {
        if (!want(c, os, JSON_ARRAY, "objects")) return false;
        if (os->count > CM_MAX_OBJECTS) return bad(c, os->line, "objects: more than %d", CM_MAX_OBJECTS);
        for (int i = 0; i < os->count; i++) {
            char p[64];
            snprintf(p, sizeof p, "objects[%d]", i);
            const jval *o = &os->items[i];
            cm_object *ob = &m->obj[m->nobj++];
            ob->line = o->line;
            ob->slot = -1;
            ob->script_goal = -1;
            static const char *const oks[] = {"id", "type", "x", "z", "location", "near", "dx", "dz", "alt", "heading",
                                              "target", "friendly", "group", "min_tier", "slot", "variants", NULL};
            if (!want(c, o, JSON_OBJECT, p) || !known_keys(c, o, p, oks)) return false;
            if (!get_str(c, o, "id", p, ob->id, sizeof ob->id, false)) return false;
            if (ob->id[0] && (!strcmp(ob->id, "start") || !strcmp(ob->id, "all")))
                return bad(c, o->line, "%s.id: \"%s\" is a reserved word", p, ob->id);
            if (ob->id[0] && find_object(m, ob->id) != m->nobj - 1)
                return bad(c, o->line, "%s.id: \"%s\" is used twice", p, ob->id);
            if (!get_str(c, o, "type", p, ob->type_name, sizeof ob->type_name, true)) return false;
            if (!parse_pos(c, o, p, &ob->pos, true)) return false;
            double h = 0;
            if (!get_num(c, o, "heading", p, -360, 360, &h)) return false;
            if (h < 0) h += 360;
            ob->heading = (int)(h * 8 + 0.5) % 2880;
            if (!get_bool(c, o, "target", p, &ob->target) || !get_bool(c, o, "friendly", p, &ob->friendly)) return false;
            if (!get_str(c, o, "group", p, ob->group, sizeof ob->group, false)) return false;
            long t = 0;
            if (!get_int(c, o, "min_tier", p, 0, 3, &t)) return false;
            if (t == 2) return bad(c, o->line, "%s.min_tier: 0, 1 or 3 (the original's two difficulty gates)", p);
            ob->min_tier = (int)t;
            long s = -1;
            if (!get_int(c, o, "slot", p, 0, MIS_SLOTS - 1, &s)) return false;
            ob->slot = (int)s;
            if (!parse_variants(c, o, p, &ob->variants)) return false;
        }
    }
    const jval *gs = json_get(r, "objectives");
    if (!gs) return bad(c, r->line, "objectives: missing (destroy, photograph, protect or land)");
    if (!want(c, gs, JSON_ARRAY, "objectives")) return false;
    if (!gs->count) return bad(c, gs->line, "objectives: empty");
    if (gs->count > CM_MAX_GOALS) return bad(c, gs->line, "objectives: more than %d", CM_MAX_GOALS);
    for (int i = 0; i < gs->count; i++) {
        char p[64];
        snprintf(p, sizeof p, "objectives[%d]", i);
        if (!parse_goal(c, m, &gs->items[i], p, &m->goal[m->ngoal++])) return false;
    }
    const jval *b = json_get(r, "briefing");
    if (!b) return bad(c, r->line, "briefing: missing");
    if (b->type == JSON_ARRAY) {
        if (b->count < 1 || b->count > CM_MAX_VARIANTS) return bad(c, b->line, "briefing: 1..%d texts", CM_MAX_VARIANTS);
        for (int i = 0; i < b->count; i++) {
            char p[64];
            snprintf(p, sizeof p, "briefing[%d]", i);
            if (!check_text(c, &b->items[i], p)) return false;
            m->briefing[m->nbriefing++] = dup(b->items[i].s);
        }
    } else {
        if (!check_text(c, b, "briefing")) return false;
        m->briefing[m->nbriefing++] = dup(b->s);
    }
    const jval *d = json_get(r, "debriefing");
    if (!d) return bad(c, r->line, "debriefing: missing");
    if (d->type == JSON_ARRAY) {
        if (d->count < 1 || d->count > CM_MAX_VARIANTS) return bad(c, d->line, "debriefing: 1..%d sets", CM_MAX_VARIANTS);
        for (int i = 0; i < d->count; i++) {
            char p[64];
            snprintf(p, sizeof p, "debriefing[%d]", i);
            if (!parse_debrief_set(c, &d->items[i], p, m->debrief[m->ndebrief++])) return false;
        }
    } else if (!parse_debrief_set(c, d, "debriefing", m->debrief[m->ndebrief++])) {
        return false;
    }
    return true;
}

/* the checks across the file (references, limits) */
static bool cross_check(ck *c, cmission *m)
{
    int nv = m->variants ? m->variants : 1;
    if (m->nbriefing > 1 && m->nbriefing != nv)
        return bad(c, 0, "briefing: %d texts for %d variants (one text, or one per variant)", m->nbriefing, nv);
    if (m->ndebrief > 1 && m->ndebrief != nv)
        return bad(c, 0, "debriefing: %d sets for %d variants (one set, or one per variant)", m->ndebrief, nv);
    for (int i = 0; i < m->nobj; i++) {
        cm_object *o = &m->obj[i];
        if (o->variants >> nv) return bad(c, o->line, "objects[%d].variants: the mission has %d variant(s) (0..%d)", i, nv, nv - 1);
        if (o->pos.kind == CM_POS_OBJECT) {
            int k = find_object(m, o->pos.ref);
            if (k < 0) return bad(c, o->line, "objects[%d].near: no object with id \"%s\"", i, o->pos.ref);
            if (k >= i) return bad(c, o->line, "objects[%d].near: \"%s\" must come before this object", i, o->pos.ref);
        }
        for (int j = 0; j < i; j++)
            if (o->slot >= 0 && m->obj[j].slot == o->slot && (o->variants & m->obj[j].variants || !o->variants || !m->obj[j].variants))
                return bad(c, o->line, "objects[%d].slot: slot %d is taken by objects[%d]", i, o->slot, j);
    }
    for (int i = 0; i < m->nwp; i++) {
        cm_waypoint *w = &m->wp[i];
        if (w->variants >> nv) return bad(c, w->line, "waypoints[%d].variants: the mission has %d variant(s)", i, nv);
        if (w->pos.kind == CM_POS_OBJECT && find_object(m, w->pos.ref) < 0)
            return bad(c, w->line, "waypoints[%d].near: no object with id \"%s\"", i, w->pos.ref);
        for (int j = 0; j < i; j++)
            if (!strcasecmp(m->wp[j].name, w->name) && (w->variants & m->wp[j].variants || !w->variants || !m->wp[j].variants))
                return bad(c, w->line, "waypoints[%d].name: \"%s\" is there twice", i, w->name);
    }
    /* the land objective places the landing point */
    for (int i = 0; i < m->ngoal; i++) {
        cm_goal *g = &m->goal[i];
        if (g->type != CM_GOAL_LAND || !g->what[0]) continue;
        if (m->landing_is_wp && strcasecmp(m->landing.ref, g->what))
            return bad(c, g->line, "objectives[%d].waypoint: the landing is already at waypoint \"%s\"", i, m->landing.ref);
        if (!m->landing_is_wp && m->landing.line)
            return bad(c, g->line, "objectives[%d].waypoint: \"landing\" already says where to land", i);
        m->landing_is_wp = true;
        m->landing.kind = CM_POS_XZ;
        snprintf(m->landing.ref, sizeof m->landing.ref, "%s", g->what);
    }
    if (m->landing_is_wp) {
        int w = find_waypoint(m, m->landing.ref);
        if (w < 0) return bad(c, m->landing.line, "landing: no waypoint \"%s\"", m->landing.ref);
        if (m->wp[w].variants) return bad(c, m->wp[w].line, "waypoints: the landing waypoint \"%s\" must be in every variant", m->wp[w].name);
    }
    /* at most two waypoints between TAKEOFF and LANDING in each variant (the game keeps four) */
    int count0 = -1;
    for (int v = 0; v < nv; v++) {
        int n = 0;
        for (int i = 0; i < m->nwp; i++)
            if ((!m->wp[i].variants || m->wp[i].variants >> v & 1) &&
                !(m->landing_is_wp && !strcasecmp(m->wp[i].name, m->landing.ref)))
                n++;
        if (n > MIS_WAYPOINTS - 2) return bad(c, 0, "waypoints: %d in variant %d; the game shows two between TAKEOFF and LANDING", n, v);
        if (count0 >= 0 && n != count0) return bad(c, 0, "waypoints: every variant needs the same number of waypoints (%d in variant 0, %d in variant %d)", count0, n, v);
        count0 = n;
    }
    for (int i = 0; i < m->ngoal; i++) {
        cm_goal *g = &m->goal[i];
        char p[48];
        snprintf(p, sizeof p, "objectives[%d]", i);
        if (g->type == CM_GOAL_LAND) continue;
        bool any = false;
        for (int k = 0; k < m->nobj && !any; k++) any = goal_has(m, g->what, k);
        if (!any) {
            if (!strcmp(g->what, "all")) return bad(c, g->line, "%s: no objects have \"target\": true", p);
            return bad(c, g->line, "%s: no object with the id or group \"%s\"", p, g->what);
        }
        if (g->type == CM_GOAL_DESTROY && g->count && g->partial > g->count)
            return bad(c, g->line, "%s.partial: more than count", p);
        if (g->type == CM_GOAL_PROTECT && g->pickup) {
            int h = find_object(m, g->by);
            if (h < 0) return bad(c, g->line, "%s.pickup.by: no object with id \"%s\"", p, g->by);
            if (m->obj[h].script_goal >= 0) return bad(c, g->line, "%s.pickup.by: \"%s\" already flies another pickup", p, g->by);
            m->obj[h].script_goal = i;
            int w = find_waypoint(m, g->at);
            if (w < 0) return bad(c, g->line, "%s.pickup.at: no waypoint \"%s\"", p, g->at);
            if (m->wp[w].variants || m->obj[h].variants)
                return bad(c, g->line, "%s.pickup: the helicopter and its waypoint must be in every variant", p);
        }
    }
    /* slots: the user's, plus two per pickup (the pickup point and the helicopter's home) */
    int used = 0, need = 0;
    for (int i = 0; i < m->nobj; i++)
        if (m->obj[i].slot >= 0) used |= 1 << m->obj[i].slot;
    for (int i = 0; i < m->ngoal; i++) need += m->goal[i].pickup ? 2 : 0;
    int free_slots = 0;
    for (int s = 0; s < MIS_SLOTS; s++) free_slots += !(used >> s & 1);
    if (need > free_slots) return bad(c, 0, "slots: each pickup needs two free mission slots (%d free, %d needed)", free_slots, need);
    return true;
}

bool cm_parse(const char *text, size_t len, cmission *m, char *err, size_t errn)
{
    char path[512];
    snprintf(path, sizeof path, "%s", m->path);
    memset(m, 0, sizeof *m);
    snprintf(m->path, sizeof m->path, "%s", path);
    ck c = {err, errn, false};
    if (errn) err[0] = 0;
    char jerr[200];
    jval *r = json_parse(text, len, jerr, sizeof jerr);
    if (!r) {
        snprintf(err, errn, "not JSON: %s", jerr);
        return false;
    }
    bool ok = parse_root(&c, r, m) && cross_check(&c, m);
    json_free(r);
    return ok;
}

bool cm_load(const char *path, cmission *m, char *err, size_t errn)
{
    memset(m, 0, sizeof *m);
    snprintf(m->path, sizeof m->path, "%s", path);
    FILE *f = fopen(path, "rb");
    if (!f) {
        snprintf(err, errn, "cannot open the file");
        return false;
    }
    char *buf = NULL;
    size_t n = 0, cap = 0;
    for (;;) {
        if (n + 4096 > cap) {
            cap = cap ? cap * 2 : 16384;
            if (cap > (1u << 22)) {
                free(buf);
                fclose(f);
                snprintf(err, errn, "the file is too big for a mission (over 4 MB)");
                return false;
            }
            buf = realloc(buf, cap);
        }
        size_t k = fread(buf + n, 1, cap - n, f);
        n += k;
        if (!k) break;
    }
    fclose(f);
    bool ok = cm_parse(buf, n, m, err, errn);
    free(buf);
    return ok;
}

void cm_free(cmission *m)
{
    for (int i = 0; i < CM_MAX_VARIANTS; i++) {
        free(m->briefing[i]);
        for (int k = 0; k < 3; k++) free(m->debrief[i][k]);
    }
    memset(m->briefing, 0, sizeof m->briefing);
    memset(m->debrief, 0, sizeof m->debrief);
}

/* ------------------------------------------------------------------------------------------ */
/* the player's game: type names (SU25.EXE) and places (199N.w)                               */

#define TYPE_TABLE 0x3b78 /* {u8 kind, u16 ptr}[type] at 3b78:0002 */
#define NTYPES_MAX 0x52

static struct {
    int type;
    char name[CM_NAME];
    const char *kind;
    bool enemy;
} g_types[NTYPES_MAX];
static int g_ntypes = -1;

static void ds_str(uint32_t a, char *out, size_t n)
{
    size_t i = 0;
    for (; i + 1 < n; i++) {
        uint8_t ch = exe_u8(a + i);
        if (!ch) break;
        out[i] = (char)ch;
    }
    out[i] = 0;
}

static void desc_name(uint16_t desc, char *out, size_t n) /* model.c's: descriptor +0x1e, +0x22 */
{
    uint16_t seg = exe_u16(exe_dsa(desc) + 0x22);
    ds_str((seg ? (uint32_t)seg * 16u : EXE_DS) + exe_u16(exe_dsa(desc) + 0x1e), out, n);
    for (char *p = out; *p; p++) *p = (char)toupper((unsigned char)*p);
}

static void types_init(void)
{
    if (g_ntypes >= 0) return;
    g_ntypes = 0;
    if (!g_exe.img) return;
    for (int t = 3; t < NTYPES_MAX; t++) {
        uint32_t a = exe_lin(TYPE_TABLE, 2) + 3u * (unsigned)t;
        int kind = exe_u8(a);
        uint16_t p = exe_u16(a + 1);
        if (t == 0x0f || t == 0x28 || t == 0x43 || (t >= 0x44 && t <= 0x4a)) continue; /* specials, groups */
        if (!(kind == 0 && p && p < 0xfff0) && !(kind == 1 && p)) continue;
        typeof(g_types[0]) *e = &g_types[g_ntypes];
        e->type = t;
        if (kind == 0) {
            ds_str(exe_dsa(exe_u16(exe_dsa(p) + 4)), e->name, sizeof e->name);
            int k = exe_u8(exe_dsa(p) + 0x12);
            uint8_t fl = exe_u8(exe_dsa(p) + 0x16);
            e->kind = k == 0 ? "aircraft" : k == 1 ? "helicopter" : k == 5 ? "building" : "vehicle";
            if (k == 5 && (fl & 4)) e->kind = "vehicle"; /* RADAR / COMMAND VEHICLE */
            e->enemy = fl & 2;
        } else {
            desc_name(p, e->name, sizeof e->name);
            e->kind = "scenery";
        }
        if (!e->name[0]) continue;
        g_ntypes++;
    }
    /* names several types share (HOUSE x5) get the model's name: "HOUSE (HOUSE1)" */
    for (int i = 0; i < g_ntypes; i++) {
        bool dupl = false;
        for (int j = 0; j < g_ntypes; j++) dupl |= j != i && !strcmp(g_types[i].name, g_types[j].name);
        if (!dupl) continue;
        char base[CM_NAME];
        snprintf(base, sizeof base, "%s", g_types[i].name);
        for (int j = g_ntypes - 1; j >= i; j--) {
            if (strcmp(g_types[j].name, base)) continue;
            uint32_t a = exe_lin(TYPE_TABLE, 2) + 3u * (unsigned)g_types[j].type;
            char model[16];
            desc_name(exe_u16(exe_dsa(exe_u16(a + 1))), model, sizeof model);
            snprintf(g_types[j].name, sizeof g_types[j].name, "%.20s (%.12s)", base, model);
        }
    }
}

int cm_types(void)
{
    types_init();
    return g_ntypes;
}

const char *cm_type_name(int i, int *type, const char **kind, bool *enemy)
{
    types_init();
    if (i < 0 || i >= g_ntypes) return NULL;
    if (type) *type = g_types[i].type;
    if (kind) *kind = g_types[i].kind;
    if (enemy) *enemy = g_types[i].enemy;
    return g_types[i].name;
}

int cm_type_by_name(const char *name)
{
    types_init();
    for (int i = 0; i < g_ntypes; i++)
        if (!strcasecmp(g_types[i].name, name)) return g_types[i].type;
    return -1;
}

/* edit distance (ignoring case), for "did you mean" */
static int distance(const char *a, const char *b)
{
    int la = (int)strlen(a), lb = (int)strlen(b), d[CM_NAME + 1][CM_NAME + 1];
    if (la > CM_NAME || lb > CM_NAME) return 99;
    for (int i = 0; i <= la; i++) d[i][0] = i;
    for (int j = 0; j <= lb; j++) d[0][j] = j;
    for (int i = 1; i <= la; i++)
        for (int j = 1; j <= lb; j++) {
            int c = d[i - 1][j - 1] + (toupper((unsigned char)a[i - 1]) != toupper((unsigned char)b[j - 1]));
            if (d[i - 1][j] + 1 < c) c = d[i - 1][j] + 1;
            if (d[i][j - 1] + 1 < c) c = d[i][j - 1] + 1;
            d[i][j] = c;
        }
    return d[la][lb];
}

static const char *closest_type(const char *name)
{
    int best = 4;
    const char *r = NULL;
    for (int i = 0; i < g_ntypes; i++) {
        int d = distance(name, g_types[i].name);
        if (d < best) best = d, r = g_types[i].name;
    }
    return r;
}

static const char *type_kind(int type)
{
    types_init();
    for (int i = 0; i < g_ntypes; i++)
        if (g_types[i].type == type) return g_types[i].kind;
    return "";
}

static cm_world g_worlds[3];

const cm_world *cm_world_get(int year)
{
    if (year < 0 || year > 2) return NULL;
    cm_world *w = &g_worlds[year];
    if (w->file) return w;
    wfile *f = calloc(1, sizeof *f);
    char name[16];
    snprintf(name, sizeof name, "199%d.w", year + 1);
    if (!f || wfile_load(name, f) != 0) {
        free(f);
        return NULL;
    }
    w->file = f;
    w->n = f->nloc;
    w->loc = calloc((size_t)f->nloc + 1, sizeof *w->loc);
    for (int i = 0; i < f->nloc; i++) {
        w->loc[i].type = f->loc[i].type, w->loc[i].name = f->loc[i].name;
        w->loc[i].x = f->loc[i].x, w->loc[i].z = f->loc[i].z;
    }
    w->names = f->names;
    w->nnames = f->nnames;
    return w;
}

static const char *loc_name(const cm_world *w, int i)
{
    int k = w->loc[i].name;
    return k < w->nnames && w->names[k] ? w->names[k] : "";
}

/* a named place: an air base (type 6; "Brody" finds "Brody Air Base") or any named location
 * (types 1..7), the first in table order */
static int find_location(const cm_world *w, const char *name, bool airbase)
{
    char full[CM_NAME + 12];
    snprintf(full, sizeof full, "%s Air Base", name);
    for (int i = 0; i < w->n; i++)
        if ((airbase ? w->loc[i].type == 6 : w->loc[i].type >= 1 && w->loc[i].type <= 7) && w->loc[i].name != 0xff &&
            (!strcasecmp(loc_name(w, i), name) || (airbase && !strcasecmp(loc_name(w, i), full))))
            return i;
    return -1;
}

static void list_names(const cm_world *w, bool airbase, char *out, size_t n)
{
    size_t k = 0;
    out[0] = 0;
    for (int i = 0; i < w->n && k + 24 < n; i++) {
        if (airbase ? w->loc[i].type != 6 : w->loc[i].type != 1) continue;
        const char *s = loc_name(w, i);
        if (!*s || strstr(out, s)) continue;
        k += (size_t)snprintf(out + k, n - k, "%s%s", k ? ", " : "", s);
    }
    if (!airbase && k + 24 >= n) snprintf(out + k, n - k, ", ...");
}

static bool check_pos(ck *c, const cm_world *w, const cm_pos *p, const char *what, int year)
{
    if (p->kind == CM_POS_LOCATION && find_location(w, p->ref, false) < 0) {
        char names[200];
        list_names(w, false, names, sizeof names);
        return bad(c, p->line, "%s: no place \"%s\" in %d (towns: %s)", what, p->ref, 1991 + year, names);
    }
    if (p->kind == CM_POS_AIRBASE && find_location(w, p->ref, true) < 0) {
        char names[200];
        list_names(w, true, names, sizeof names);
        return bad(c, p->line, "%s: no air base \"%s\" in %d (%s, or random)", what, p->ref, 1991 + year, names);
    }
    return true;
}

bool cm_check(cmission *m, char *err, size_t errn)
{
    ck c = {err, errn, false};
    if (errn) err[0] = 0;
    if (!g_exe.img) return bad(&c, 0, "SU25.EXE not loaded: the type names cannot be checked");
    for (int i = 0; i < m->nobj; i++) {
        cm_object *o = &m->obj[i];
        o->type = cm_type_by_name(o->type_name);
        if (o->type < 0) {
            const char *near = closest_type(o->type_name);
            if (near) return bad(&c, o->line, "objects[%d].type: unknown type \"%s\" (did you mean \"%s\"?)", i, o->type_name, near);
            return bad(&c, o->line, "objects[%d].type: unknown type \"%s\" (the editor's palette lists them)", i, o->type_name);
        }
    }
    for (int i = 0; i < m->ngoal; i++) {
        const cm_goal *g = &m->goal[i];
        if (g->type == CM_GOAL_PROTECT && g->pickup) {
            const cm_object *h = &m->obj[find_object(m, g->by)];
            if (strcmp(type_kind(h->type), "helicopter"))
                return bad(&c, g->line, "objectives[%d].pickup.by: \"%s\" is a %s, not a helicopter", i, g->by, h->type_name);
        }
    }
    const cm_world *w = cm_world_get(m->year);
    if (!w) return bad(&c, 0, "cannot read the world of %d (199%d.w)", 1991 + m->year, m->year + 1);
    if (!check_pos(&c, w, &m->start, "start", m->year) || (!m->landing_is_wp && !check_pos(&c, w, &m->landing, "landing", m->year)))
        return false;
    for (int i = 0; i < m->nobj; i++) {
        char p[48];
        snprintf(p, sizeof p, "objects[%d].location", i);
        if (!check_pos(&c, w, &m->obj[i].pos, p, m->year)) return false;
    }
    for (int i = 0; i < m->nwp; i++) {
        char p[48];
        snprintf(p, sizeof p, "waypoints[%d].location", i);
        if (!check_pos(&c, w, &m->wp[i].pos, p, m->year)) return false;
    }
    return true;
}

/* ------------------------------------------------------------------------------------------ */
/* the .S stream                                                                              */

typedef struct {
    uint8_t *d;
    size_t n, cap;
} buf;

static void put8(buf *b, unsigned v)
{
    if (b->n == b->cap) {
        b->cap = b->cap ? b->cap * 2 : 4096;
        b->d = realloc(b->d, b->cap);
    }
    b->d[b->n++] = (uint8_t)v;
}
static void put16(buf *b, unsigned v) { put8(b, v & 0xff), put8(b, v >> 8 & 0xff); }
static void put24(buf *b, int32_t v) { put8(b, (unsigned)v & 0xff), put8(b, (unsigned)v >> 8 & 0xff), put8(b, (unsigned)v >> 16 & 0xff); }
static void putstr(buf *b, const char *s)
{
    for (; *s; s++) put8(b, (unsigned char)*s);
    put8(b, 0);
}

/* the loader's world (g_mis) as place tables in world units */
static cm_world g_live;
static void live_world(void)
{
    static struct { uint8_t type, name; int32_t x, z; } *loc;
    free(loc);
    loc = calloc((size_t)g_mis.nloc + 1, sizeof *loc);
    for (int i = 0; i < g_mis.nloc; i++)
        loc[i].type = g_mis.loc[i].type, loc[i].name = g_mis.loc[i].name, loc[i].x = g_mis.loc[i].x >> 8, loc[i].z = g_mis.loc[i].z >> 8;
    g_live.n = g_mis.nloc;
    g_live.loc = (void *)loc;
    g_live.names = g_mis.names;
    g_live.nnames = g_mis.nnames;
}

/* where a position resolves at compile time: mode 1 (absolute) or mode 5 (from the start) */
typedef struct {
    int mode;        /* 1, 5 or 2 (random air base) */
    int32_t x, z, alt;
    int loc;         /* the named location (-1) */
} rpos;

static rpos resolve(cmission *m, const cm_pos *p, int depth)
{
    rpos r = {1, p->x, p->z, p->alt, -1};
    switch (p->kind) {
    case CM_POS_XZ: break;
    case CM_POS_LOCATION:
    case CM_POS_AIRBASE:
        r.loc = find_location(&g_live, p->ref, p->kind == CM_POS_AIRBASE);
        if (r.loc >= 0) r.x += g_live.loc[r.loc].x, r.z += g_live.loc[r.loc].z;
        break;
    case CM_POS_START: r.mode = 5; break;
    case CM_POS_RANDOM_AIRBASE: r.mode = 2; break;
    case CM_POS_OBJECT: {
        int k = find_object(m, p->ref);
        if (k >= 0 && depth < 8) {
            rpos b = resolve(m, &m->obj[k].pos, depth + 1);
            r.mode = b.mode == 5 ? 5 : 1;
            r.x += b.x, r.z += b.z;
        }
        break;
    }
    }
    return r;
}

static void put_pos(buf *b, const rpos *r)
{
    if (r->mode == 5) {
        put8(b, 5), put24(b, r->x), put24(b, r->alt), put24(b, r->z + 1500); /* the start is 1500 units back */
    } else if (r->alt) {
        put8(b, 0), put24(b, r->x), put24(b, r->alt), put24(b, r->z);
    } else {
        put8(b, 1), put24(b, r->x), put24(b, r->z);
    }
}

/* the nearest named location (types 1..7) to a resolved position: the place name of a slot */
static int nearest_name(const rpos *r)
{
    if (r->loc >= 0 && g_live.loc[r->loc].name != 0xff) return g_live.loc[r->loc].name;
    if (r->mode != 1) return -1;
    long best = -1;
    int nm = -1;
    for (int i = 0; i < g_live.n; i++) {
        if (g_live.loc[i].type < 1 || g_live.loc[i].type > 7 || g_live.loc[i].name == 0xff) continue;
        long d = labs((long)g_live.loc[i].x - r->x) + labs((long)g_live.loc[i].z - r->z);
        if (best < 0 || d < best) best = d, nm = g_live.loc[i].name;
    }
    return nm;
}

static void mark_used(const rpos *r)
{
    if (r->loc >= 0 && r->loc < g_mis.nloc) g_mis.loc[r->loc].used = 1;
}

/* the records the compiler wrote, in stream order, to find their objects after the load */
#define MAX_RECS (CM_MAX_OBJECTS * CM_MAX_VARIANTS)
static struct {
    int obj;          /* cm_object index */
    int variant;      /* -1: every variant */
    int min_tier;
} g_recs[MAX_RECS];
static int g_nrecs;
static int g_slot_pickup[CM_MAX_GOALS], g_slot_home[CM_MAX_GOALS];

/* the helicopter's pickup flight: ESCORT.S's script structure (docs/re/ai.md; delays in s,
 * 0xfffe = until there): take off, approach the pickup slot, land, wait, take off, fly to its
 * home slot and land there; events pickup (on leaving) and home */
static void pickup_script(buf *b, const cm_goal *g, int sp, int sh, int ev)
{
    put16(b, 0), put8(b, 0xf1);
    put16(b, 5), put8(b, 0);
    put16(b, 0xfffe), put8(b, 0x0a);
    put16(b, 0xfffe), put8(b, 0xf8 + sp), put24(b, 0), put24(b, 0), put24(b, -2048);
    put16(b, 0), put8(b, 0xef), putstr(b, g->msg[0]);
    put16(b, 0), put8(b, 0xf2);
    put16(b, 0xfffe), put8(b, 0xf8 + sp), put24(b, 0), put24(b, 0), put24(b, 0);
    put16(b, 0x1e), put8(b, 0xf8 + sp), put24(b, 0), put24(b, 0), put24(b, 0);
    put16(b, 0xfffe), put8(b, 0xf8 + sp), put24(b, 0), put24(b, 0), put24(b, -2048);
    put16(b, 0xfffe), put8(b, 0xf3 + sp), put24(b, 0), put24(b, -1024);
    put16(b, (unsigned)g->wait), put8(b, 0);
    put16(b, 0), put8(b, 0xf0), put16(b, (unsigned)ev);
    put16(b, 0), put8(b, 0xef), putstr(b, g->msg[1]);
    put16(b, 0xfffe), put8(b, 0x0a);
    put16(b, 0xfffe), put8(b, 0xf8 + sp), put24(b, 0), put24(b, 0), put24(b, -2048);
    put16(b, 0), put8(b, 0xf1);
    put16(b, 0xfffe), put8(b, 0xf8 + sh), put24(b, 0), put24(b, 0), put24(b, 0);
    put16(b, 0xfffe), put8(b, 0xf3 + sh), put24(b, 0), put24(b, 0);
    put16(b, 0), put8(b, 0xf0), put16(b, (unsigned)ev + 1);
    put16(b, 0), put8(b, 0xef), putstr(b, g->msg[2]);
    put16(b, 0xffff), put8(b, 0);
    put16(b, 0), put8(b, 0xff);
}
#define EV_PICKUP(g) (0x20 + 2 * (g))

static bool obj_is_target(const cmission *m, int i)
{
    if (m->obj[i].target) return true;
    for (int g = 0; g < m->ngoal; g++)
        if ((m->goal[g].type == CM_GOAL_DESTROY || m->goal[g].type == CM_GOAL_PHOTOGRAPH) && goal_has(m, m->goal[g].what, i))
            return true;
    return false;
}

static void put_wp(buf *b, int index, const char *name, const rpos *r, int variant)
{
    put8(b, 0x28), putstr(b, name);
    if (variant >= 0) put8(b, 0x84), put8(b, (unsigned)variant);
    put_pos(b, r);
    put8(b, 0x43), put8(b, (unsigned)index), putstr(b, name);
    if (variant >= 0) put8(b, 0x84), put8(b, (unsigned)variant);
    put8(b, 4), put24(b, 0), put24(b, 0), put24(b, 0);
}

void cm_blank(cmission *m, int year)
{
    memset(m, 0, sizeof *m);
    snprintf(m->path, sizeof m->path, "%d", 1991 + year);
    snprintf(m->title, sizeof m->title, "EXPLORE %d", 1991 + year);
    snprintf(m->menu, sizeof m->menu, "The %d world", 1991 + year);
    m->year = year;
    m->start.kind = m->landing.kind = CM_POS_RANDOM_AIRBASE;
    m->populate = true;
    m->briefing[0] = dup("");
    m->nbriefing = 1;
    for (int k = 0; k < 3; k++) m->debrief[0][k] = dup("");
    m->ndebrief = 1;
}

uint8_t *cm_compile(cmission *m, bool explore, size_t *len)
{
    live_world();
    buf b = {0};
    put16(&b, 0x6319), put16(&b, 0x0620), put16(&b, 0); /* header, no locations */
    put8(&b, 0xff);
    put16(&b, 0), put16(&b, 0), put8(&b, 0xff); /* no names */
    put8(&b, 0x87), putstr(&b, m->title);
    if (explore) put8(&b, 0x8a); /* FREE.S's flag: no score, no hits on the player */
    if (m->variants) put8(&b, 0x84), put8(&b, (unsigned)m->variants);
    g_nrecs = 0;
    /* the player's start and TAKEOFF */
    rpos st = resolve(m, &m->start, 0);
    put8(&b, 0x00);
    if (st.mode == 2) put8(&b, 2), put8(&b, 6);
    else put_pos(&b, &st), mark_used(&st);
    put8(&b, 0x28), putstr(&b, "TAKEOFF"), put8(&b, 4), put24(&b, 0), put24(&b, 0), put24(&b, 0);
    put8(&b, 0x43), put8(&b, 0), putstr(&b, "TAKEOFF"), put8(&b, 4), put24(&b, 0), put24(&b, 0), put24(&b, 0);
    /* slots for the pickups: the pickup point and the helicopter's home */
    int used = 0;
    for (int i = 0; i < m->nobj; i++)
        if (m->obj[i].slot >= 0) used |= 1 << m->obj[i].slot;
    for (int g = 0; g < m->ngoal; g++) {
        g_slot_pickup[g] = g_slot_home[g] = -1;
        if (!m->goal[g].pickup) continue;
        for (int k = 0; k < 2; k++) {
            int s = 0;
            while (s < MIS_SLOTS && used >> s & 1) s++;
            used |= 1 << s;
            if (k == 0) g_slot_pickup[g] = s;
            else g_slot_home[g] = s;
        }
        rpos pp = resolve(m, &m->wp[find_waypoint(m, m->goal[g].at)].pos, 0);
        rpos hp = resolve(m, &m->obj[find_object(m, m->goal[g].by)].pos, 0);
        int nm = nearest_name(&pp);
        put8(&b, 0x02), put8(&b, 0x86), put8(&b, (unsigned)g_slot_pickup[g]);
        if (nm >= 0) put8(&b, 0x88), put8(&b, (unsigned)nm);
        put_pos(&b, &pp);
        nm = nearest_name(&hp);
        put8(&b, 0x02), put8(&b, 0x86), put8(&b, (unsigned)g_slot_home[g]);
        if (nm >= 0) put8(&b, 0x88), put8(&b, (unsigned)nm);
        put_pos(&b, &hp);
    }
    /* the landing point and LANDING (the last waypoint) */
    int nv = m->variants ? m->variants : 1, nmid = 0;
    for (int i = 0; i < m->nwp; i++)
        if (!m->wp[i].variants || m->wp[i].variants & 1) nmid++;
    if (m->landing_is_wp) nmid--;
    int wl = m->landing_is_wp ? find_waypoint(m, m->landing.ref) : -1;
    rpos lp = wl >= 0 ? resolve(m, &m->wp[wl].pos, 0) : resolve(m, &m->landing, 0);
    put8(&b, 0x01);
    if (lp.mode == 2) put8(&b, 2), put8(&b, 6);
    else put_pos(&b, &lp), mark_used(&lp);
    {
        const char *nm = wl >= 0 ? m->wp[wl].name : "LANDING";
        put8(&b, 0x28), putstr(&b, nm), put8(&b, 4), put24(&b, 0), put24(&b, 0), put24(&b, 0);
        put8(&b, 0x43), put8(&b, (unsigned)nmid + 1), putstr(&b, nm), put8(&b, 4), put24(&b, 0), put24(&b, 0), put24(&b, 0);
    }
    /* the waypoints between, numbered in file order (with variants: written for each variant) */
    for (int v = 0; v < nv; v++) {
        int idx = 1;
        for (int i = 0; i < m->nwp; i++) {
            const cm_waypoint *w = &m->wp[i];
            if (i == wl || (w->variants && !(w->variants >> v & 1))) continue;
            rpos r = resolve(m, &w->pos, 0);
            put_wp(&b, idx++, w->name, &r, m->variants ? v : -1);
        }
    }
    /* the objects (one record per variant they are in) */
    for (int i = 0; i < m->nobj; i++) {
        cm_object *o = &m->obj[i];
        for (int v = 0; v < nv; v++) {
            if (o->variants ? !(o->variants >> v & 1) : v > 0) continue;
            int var = o->variants ? v : -1;
            rpos r = resolve(m, &o->pos, 0);
            put8(&b, (unsigned)o->type);
            if (o->heading) put8(&b, 0x80), put16(&b, (unsigned)o->heading);
            if (o->min_tier == 1) put8(&b, 0x82);
            if (o->min_tier == 3) put8(&b, 0x83);
            if (var >= 0) put8(&b, 0x84), put8(&b, (unsigned)var);
            if (obj_is_target(m, i)) put8(&b, 0x85);
            if (o->slot >= 0) {
                int nm = nearest_name(&r);
                put8(&b, 0x86), put8(&b, (unsigned)o->slot);
                if (nm >= 0) put8(&b, 0x88), put8(&b, (unsigned)nm);
            }
            if (o->friendly || o->script_goal >= 0) put8(&b, 0x87);
            if (o->script_goal >= 0) {
                int g = o->script_goal;
                buf s = {0};
                pickup_script(&s, &m->goal[g], g_slot_pickup[g], g_slot_home[g], EV_PICKUP(g));
                put8(&b, 0x89), put16(&b, (unsigned)s.n);
                for (size_t k = 0; k < s.n; k++) put8(&b, s.d[k]);
                free(s.d);
            }
            put_pos(&b, &r);
            mark_used(&r);
            if (g_nrecs < MAX_RECS) {
                g_recs[g_nrecs].obj = i, g_recs[g_nrecs].variant = var, g_recs[g_nrecs].min_tier = o->min_tier;
                g_nrecs++;
            }
        }
    }
    if (m->populate) put8(&b, 0x85);
    put8(&b, 0xff); /* end of the stream */
    put8(&b, 0xff); /* no blobs: the code is native */
    *len = b.n;
    return b.d;
}

/* ------------------------------------------------------------------------------------------ */
/* the objective engine                                                                       */

static struct {
    cmission *m;
    uint16_t id[CM_MAX_OBJECTS];    /* the object of each cm_object this time (0: not in the mission) */
    bool dead[CM_MAX_OBJECTS];
    bool dead_before_pickup[CM_MAX_OBJECTS];
    int photos[CM_MAX_GOALS];
    bool picked[CM_MAX_GOALS], home[CM_MAX_GOALS];
    int base;                       /* objects before the mission file */
    char start_name[32], landing_name[32];
} E;

static bool trace(void) { return getenv("SU_MISSION_TRACE") != NULL; }

/* expand a text into the game's bytes: \n\n -> 01, \n -> 0a, {place:N} -> 05 N; {start} /
 * {landing} -> the air base names */
static int put_text(char *dst, int at, int max, const char *s)
{
    for (const char *p = s; *p && at < max - 1; p++) {
        if (*p == '\n') { /* a new line; a blank line: a paragraph (01); each blank line more: 01 */
            int k = 1;
            while (p[1] == '\n') p++, k++;
            if (k == 1) dst[at++] = 0x0a;
            for (; k > 1 && at < max - 1; k--) dst[at++] = 1;
        } else if (*p == '{' && p[1] == '{') {
            dst[at++] = '{';
            p++;
        } else if (!strncmp(p, "{place:", 7) && at < max - 2) {
            dst[at++] = 5;
            dst[at++] = (char)(p[7] - '0');
            p += 8;
        } else if (!strncmp(p, "{start}", 7) || !strncmp(p, "{landing}", 9)) {
            bool st = p[1] == 's';
            for (const char *q = st ? E.start_name : E.landing_name; *q && at < max - 1; q++) dst[at++] = *q;
            p += st ? 6 : 8;
        } else {
            dst[at++] = *p;
        }
    }
    return at;
}

static bool eng_briefing(char dst[OVL_TEXT_SIZE], int variant, int year)
{
    (void)year;
    memset(dst, 0, OVL_TEXT_SIZE);
    const cmission *m = E.m;
    const char *t = m->briefing[m->nbriefing > 1 && variant < m->nbriefing ? variant : 0];
    put_text(dst, 0, OVL_TEXT_SIZE - 8, t ? t : "");
    return true;
}

static void eng_kill(uint16_t id, int slot)
{
    (void)slot;
    for (int i = 0; i < E.m->nobj; i++) {
        if (!id || E.id[i] != id || E.dead[i]) continue;
        E.dead[i] = true;
        bool before = true;
        for (int g = 0; g < E.m->ngoal; g++)
            if (E.m->goal[g].type == CM_GOAL_PROTECT && E.picked[g] && goal_has(E.m, E.m->goal[g].what, i)) before = false;
        E.dead_before_pickup[i] = before;
        if (trace())
            fprintf(stderr, "custom: %us destroyed objects[%d] %s (object %u)\n", g_game.clock_sec, i,
                    E.m->obj[i].id[0] ? E.m->obj[i].id : E.m->obj[i].type_name, id);
    }
}

static void eng_event(int code)
{
    const cmission *m = E.m;
    if (code == 0x45) { /* a camera shot of the locked target (an objective object) */
        uint16_t t = g_game.target;
        for (int g = 0; g < m->ngoal; g++) {
            if (m->goal[g].type != CM_GOAL_PHOTOGRAPH) continue;
            for (int i = 0; i < m->nobj; i++)
                if (E.id[i] && E.id[i] == t && goal_has(m, m->goal[g].what, i)) {
                    E.photos[g]++;
                    if (trace()) fprintf(stderr, "custom: %us photo %d of objectives[%d]\n", g_game.clock_sec, E.photos[g], g);
                    break;
                }
        }
        return;
    }
    for (int g = 0; g < m->ngoal; g++) {
        if (!m->goal[g].pickup) continue;
        if (code == EV_PICKUP(g)) E.picked[g] = true;
        if (code == EV_PICKUP(g) + 1) E.home[g] = true;
        if (trace() && (code == EV_PICKUP(g) || code == EV_PICKUP(g) + 1))
            fprintf(stderr, "custom: %us objectives[%d] %s\n", g_game.clock_sec, g, code == EV_PICKUP(g) ? "picked up" : "home");
    }
}

/* 2 done, 1 partly, 0 failed */
static int goal_result(int g, int landing)
{
    const cmission *m = E.m;
    const cm_goal *o = &m->goal[g];
    int there = 0, killed = 0, lost = 0;
    for (int i = 0; i < m->nobj; i++) {
        if (!E.id[i] || !goal_has(m, o->what, i)) continue;
        there++;
        killed += E.dead[i];
        lost += E.dead[i] && E.dead_before_pickup[i];
    }
    switch (o->type) {
    case CM_GOAL_DESTROY: {
        int need = o->count && o->count < there ? o->count : there;
        if (killed >= need) return 2;
        return o->partial && killed >= o->partial ? 1 : 0;
    }
    case CM_GOAL_PHOTOGRAPH:
        if (o->intact && killed) return 0;
        return E.photos[g] >= o->photos ? 2 : E.photos[g] > 0 ? 1 : 0;
    case CM_GOAL_PROTECT:
        if (o->pickup) {
            int h = find_object(m, o->by);
            if (h >= 0 && E.dead[h]) return 0;
            return lost ? 0 : E.home[g] ? 2 : 0;
        }
        return killed ? 0 : 2;
    case CM_GOAL_LAND: return landing == 3 ? 2 : landing == 2 ? 1 : 0;
    }
    return 0;
}

static int outcome(int landing)
{
    const cmission *m = E.m;
    bool all = true, any = false, required_failed = false;
    for (int g = 0; g < m->ngoal; g++) {
        int r = goal_result(g, landing);
        if (trace()) fprintf(stderr, "custom: objectives[%d] result %d\n", g, r);
        all &= r == 2;
        any |= r > 0;
        required_failed |= r == 0 && m->goal[g].required;
    }
    return required_failed ? CM_FAILURE : all ? CM_SUCCESS : any ? CM_PARTIAL : CM_FAILURE;
}

static bool eng_debrief(char dst[OVL_TEXT_SIZE], int landing, int year, int16_t *raw)
{
    (void)year;
    const cmission *m = E.m;
    memset(dst, 0, OVL_TEXT_SIZE);
    int r = outcome(landing);
    int v = m->ndebrief > 1 && g_mis.variant < m->ndebrief ? g_mis.variant : 0;
    const char *t = m->debrief[v][r];
    if (!t && r == CM_PARTIAL) t = m->debrief[v][CM_FAILURE];
    int at = 0;
    dst[at++] = 7; /* the fate / landing story */
    at = put_text(dst, at, OVL_TEXT_SIZE - 8, t ? t : "");
    static const char tail[] = {2, 6, 2, 8, 2, 9}; /* section, scores, promotion + medals, damage */
    memcpy(dst + at, tail, sizeof tail);
    *raw = r == CM_SUCCESS ? 1000 : r == CM_PARTIAL ? 500 : 0;
    if (trace()) fprintf(stderr, "custom: debrief landing %d outcome %s raw %d\n", landing, r == CM_SUCCESS ? "success" : r == CM_PARTIAL ? "partial" : "failure", *raw);
    return true;
}

static const mission_code k_engine = {eng_briefing, eng_kill, eng_event, eng_debrief, false};

static void airbase_name(const int32_t pos[3], int32_t dz, char *out, size_t n)
{
    out[0] = 0;
    for (int i = 0; i < g_mis.nloc; i++)
        if (g_mis.loc[i].type == 6 && g_mis.loc[i].x == pos[0] && g_mis.loc[i].z == pos[2] + dz) {
            snprintf(out, n, "%s", mission_name(g_mis.loc[i].name));
            return;
        }
    snprintf(out, n, "base");
}

void cm_engine_base(int nobj_before) { E.base = nobj_before; }

const mission_code *cm_engine_start(cmission *m)
{
    int base = E.base;
    memset(&E, 0, sizeof E);
    E.m = m;
    E.base = base;
    /* the objects of the records kept this time, in order (load_scenario_file creates one per
     * kept object record) */
    uint16_t id = (uint16_t)base;
    for (int r = 0; r < g_nrecs; r++) {
        int t = g_recs[r].min_tier;
        bool keep = !(t == 1 && g_mis.tier < 1) && !(t == 3 && g_mis.tier < 3) &&
                    (g_recs[r].variant < 0 || g_recs[r].variant == g_mis.variant);
        if (!keep) continue;
        id++;
        int i = g_recs[r].obj;
        const mis_obj *o = mission_obj(id);
        if (!o || o->type != m->obj[i].type) {
            fprintf(stderr, "custom: %s: objects[%d] not where it should be (object %u); kills of it will not count\n", m->path, i, id);
            continue;
        }
        E.id[i] = id;
    }
    airbase_name(g_mis.start, 0x5dc00, E.start_name, sizeof E.start_name);
    airbase_name(g_mis.landing, 0, E.landing_name, sizeof E.landing_name);
    if (trace())
        for (int i = 0; i < m->nobj; i++)
            if (E.id[i]) fprintf(stderr, "custom: objects[%d] %s = object %u%s\n", i, m->obj[i].id[0] ? m->obj[i].id : m->obj[i].type_name, E.id[i],
                                 mission_obj(E.id[i])->objective ? " (target)" : "");
    (void)type_kind;
    return &k_engine;
}
