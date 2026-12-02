/* The custom_missions mod's editor support: --export-world YEAR [OUT] and --mission-editor
 * (custom_missions.h). The map data comes from the player's own files: the campaign worlds
 * (places, air bases, the scenery's footprints from the models), the type table of SU25.EXE and,
 * for "start from an original", the 31 missions as the loader builds them. Nothing of EA's is in
 * the repository or the editor; the editor reads this export. */
#include "custom_missions.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cm_server.h"
#include "cmission.h"
#include "compat.h"
#include "ealib.h"
#include "exe.h"
#include "fixmath.h"
#include "mission.h"
#include "model.h"
#include "platform.h"
#include "rng.h"
#include "world.h"

/* ---- output with JSON strings ---- */

/* (fprintf, not fputs: the classic build's msvcrt imports stay as they are) */
static void put(const char *s, FILE *f) { fprintf(f, "%s", s); }

static void jstr(FILE *f, const char *s)
{
    fputc('"', f);
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (*p == '"' || *p == '\\') fprintf(f, "\\%c", *p);
        else if (*p == '\n') put("\\n", f);
        else if (*p < 0x20 || *p >= 0x7f) fprintf(f, "\\u%04x", *p);
        else fputc(*p, f);
    }
    fputc('"', f);
}

/* ---- the scenery's footprints: the model's vertices, x/z, world = PNT << shift: the convex hull
 * of the fuller sub-model (areas), or the two points farthest apart of the simpler one (roads and
 * rivers: their low model is the centre line). (The PNT link bytes only say how the compiled
 * transform derives a vertex; the coordinates are all absolute.) ---- */

typedef struct {
    int n;
    double p[64][2];
} shape;

static double cross(const double *o, const double *a, const double *b)
{
    return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0]);
}

static bool before(const double *p, const double *q) { return p[0] < q[0] || (p[0] == q[0] && p[1] < q[1]); }

static bool footprint(uint16_t desc, bool line, shape *out)
{
    out->n = 0;
    model *m = model_get(desc);
    if (!m) return false;
    bool full = m->sub[1].present && m->sub[1].nv > m->sub[0].nv;
    msub *s = full != line ? &m->sub[1] : &m->sub[0];
    if (!s->present || !s->nv) s = &m->sub[0];
    if (!s->present || !s->nv) return false;
    double k = 1;
    for (int i = 0; i < m->shift; i++) k *= 2;
    for (int i = 0; i > m->shift; i--) k /= 2;
    if (line) {
        double best = -1;
        for (int i = 0; i < s->nv; i++)
            for (int j = i + 1; j < s->nv; j++) {
                double dx = s->v[i][0] - s->v[j][0], dz = s->v[i][2] - s->v[j][2], d = dx * dx + dz * dz;
                if (d <= best) continue;
                best = d;
                out->p[0][0] = s->v[i][0] * k, out->p[0][1] = s->v[i][2] * k;
                out->p[1][0] = s->v[j][0] * k, out->p[1][1] = s->v[j][2] * k;
            }
        out->n = best > 0 ? 2 : 0;
        return out->n == 2;
    }
    static double pts[MODEL_MAX_VERTS][2];
    int n = 0;
    for (int i = 0; i < s->nv && n < MODEL_MAX_VERTS; i++) pts[n][0] = s->v[i][0] * k, pts[n][1] = s->v[i][2] * k, n++;
    if (n < 3) return false;
    for (int i = 1; i < n; i++) /* (no qsort: the classic build's msvcrt imports stay as they are) */
        for (int j = i; j > 0 && before(pts[j], pts[j - 1]); j--) {
            double t0 = pts[j][0], t1 = pts[j][1];
            pts[j][0] = pts[j - 1][0], pts[j][1] = pts[j - 1][1], pts[j - 1][0] = t0, pts[j - 1][1] = t1;
        }
    double h[2 * MODEL_MAX_VERTS][2];
    int t = 0;
    for (int i = 0; i < n; i++) { /* Andrew's monotone chain */
        while (t >= 2 && cross(h[t - 2], h[t - 1], pts[i]) <= 0) t--;
        h[t][0] = pts[i][0], h[t][1] = pts[i][1], t++;
    }
    for (int i = n - 2, lo = t + 1; i >= 0; i--) {
        while (t >= lo && cross(h[t - 2], h[t - 1], pts[i]) <= 0) t--;
        h[t][0] = pts[i][0], h[t][1] = pts[i][1], t++;
    }
    t--;
    for (int i = 0; i < t && out->n < 64; i++) out->p[out->n][0] = h[i][0], out->p[out->n][1] = h[i][1], out->n++;
    return out->n >= 3;
}

/* heading: 2880 a turn; world.md: a positive heading turns the model's +z towards the west */
static void put_shape(FILE *f, const shape *s, int32_t x, int32_t z, uint16_t heading, bool *first)
{
    int a = fx_angle_norm(-(int)heading); /* the game's own Q14 sine table */
    double c = fx_cos(a) / 16384.0, sn = fx_sin(a) / 16384.0;
    put(*first ? "\n     [" : ",\n     [", f);
    *first = false;
    for (int i = 0; i < s->n; i++) {
        double px = s->p[i][0], pz = s->p[i][1];
        double gx = x + px * c + pz * sn, gz = z - px * sn + pz * c;
        fprintf(f, "%s%ld,%ld", i ? "," : "", (long)(gx < 0 ? gx - 0.5 : gx + 0.5), (long)(gz < 0 ? gz - 0.5 : gz + 0.5));
    }
    fputc(']', f);
}

/* the layer of a scenery model, by its name */
static const char *layer_of(const char *model)
{
    static const struct { const char *m, *layer; } k[] = {
        {"ROAD", "roads"}, {"RIVER", "rivers"}, {"POOL", "lakes"}, {"FOREST", "forests"}, {"TOWN", "towns"}, {"CITY", "towns"},
        {"SQUARE1", "towns"}, {"HILL1", "hills"}, {"HILL2", "hills"}, {"HILL3", "hills"}, {"HILL4", "hills"}, {"RUNWAY", "runways"},
    };
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++)
        if (!strcasecmp(model, k[i].m)) return k[i].layer;
    return NULL;
}

static bool export_world(FILE *f, int year)
{
    char name[16];
    snprintf(name, sizeof name, "199%d.w", year + 1);
    wfile w;
    if (wfile_load(name, &w) != 0) {
        fprintf(stderr, "export: cannot read %s\n", name);
        return false;
    }
    fprintf(f, "  \"%d\": {\n    \"bounds\": [0, 0, 262144, 262144],\n    \"airbases\": [", 1991 + year);
    bool first = true;
    for (int i = 0; i < w.nloc; i++) {
        if (w.loc[i].type != 6) continue;
        put(first ? "\n     {\"name\": " : ",\n     {\"name\": ", f);
        jstr(f, w.loc[i].name < w.nnames ? w.names[w.loc[i].name] : "");
        fprintf(f, ", \"x\": %ld, \"z\": %ld}", (long)w.loc[i].x, (long)w.loc[i].z);
        first = false;
    }
    put("],\n    \"places\": [", f);
    first = true;
    for (int i = 0; i < w.nloc; i++) {
        const wloc *l = &w.loc[i];
        if (l->type < 1 || l->type > 7 || l->name >= w.nnames || !w.names[l->name] || !w.names[l->name][0]) continue;
        put(first ? "\n     {\"name\": " : ",\n     {\"name\": ", f);
        jstr(f, w.names[l->name]);
        fprintf(f, ", \"type\": %d, \"x\": %ld, \"z\": %ld}", l->type, (long)l->x, (long)l->z);
        first = false;
    }
    put("],\n    \"airfields\": [", f);
    first = true;
    for (int i = 0; i < w.nrec; i++) {
        const wrec *o = &w.rec[i];
        if (o->type != 0x0f || o->mode != 1) continue;
        put(first ? "\n     {\"name\": " : ",\n     {\"name\": ", f);
        jstr(f, o->name >= 0 && o->name < w.nnames && w.names[o->name] ? w.names[o->name] : "");
        fprintf(f, ", \"x\": %ld, \"z\": %ld}", (long)o->pos[0], (long)o->pos[2]);
        first = false;
    }
    put("]", f);
    static const char *const layers[] = {"roads", "rivers", "lakes", "forests", "towns", "hills", "runways"};
    for (int L = 0; L < 7; L++) {
        fprintf(f, ",\n    \"%s\": [", layers[L]);
        first = true;
        for (int i = 0; i < w.nrec; i++) {
            const wrec *o = &w.rec[i];
            if (o->mode != 1 || o->pos[0] < -20000 || o->pos[0] > 300000) continue; /* (the off-map houses) */
            int kind;
            uint16_t desc = o->type == 0x0f ? 0x941c : wtype_descriptor(o->type, &kind);
            if (!desc || (o->type != 0x0f && kind != 1)) continue;
            model *m = model_get(desc);
            const char *ly = m ? layer_of(m->name) : NULL;
            if (!ly || strcmp(ly, layers[L])) continue;
            shape s;
            if (footprint(desc, L < 2, &s)) put_shape(f, &s, o->pos[0], o->pos[2], o->heading, &first);
        }
        put("]", f);
    }
    put("\n  }", f);
    wfile_free(&w);
    return true;
}

/* ---- the originals, as the loader builds them (one pick of the random places) ---- */

/* the overlays' text codes -> the file's: 01 a paragraph, 0a a new line, 05 nn {place:nn};
 * other codes (the debrief's 07, 02 ...) dropped */
static void put_text(FILE *f, const char *t, int len)
{
    char out[3 * OVL_TEXT_SIZE];
    int k = 0;
    for (int i = 0; i < len && k < (int)sizeof out - 16; i++) {
        unsigned char c = (unsigned char)t[i];
        if (c == 0) break;
        if (c == 1) out[k++] = '\n', out[k++] = '\n';
        else if (c == 0x0a) out[k++] = '\n';
        else if (c == 5 && i + 1 < len) k += snprintf(out + k, sizeof out - (size_t)k, "{place:%d}", (unsigned char)t[++i] % 5);
        else if (c == '{') out[k++] = '{', out[k++] = '{';
        else if (c >= 0x20 && c < 0x7f) out[k++] = (char)c;
    }
    while (k && (out[k - 1] == '\n' || out[k - 1] == ' ')) k--;
    out[k] = 0;
    jstr(f, out);
}

typedef struct {
    int type;
    int32_t x, z;
    int heading;
    bool target, friendly;
    int slot;
    unsigned variants, tiers; /* bit v / bit t: present in variant v at tier t (0, 1, 3) */
} oobj;

static int collect(oobj *o, int n, int max, int base, int variant, int tierbit)
{
    for (int i = base; i < g_mis.nobj; i++) {
        const mis_obj *m = &g_mis.obj[i];
        if (m->type == 0xff || m->type == 0xfe) continue; /* populated, the shadow */
        int32_t x = m->x >> 8, z = m->z >> 8;
        int k = 0;
        while (k < n && !(o[k].type == m->type && o[k].x == x && o[k].z == z && o[k].heading == m->heading)) k++;
        if (k == n) {
            if (n == max) continue;
            memset(&o[n], 0, sizeof o[n]);
            o[n].type = m->type, o[n].x = x, o[n].z = z, o[n].heading = m->heading;
            o[n].target = m->objective, o[n].friendly = m->friend_, o[n].slot = m->slot;
            n++;
        }
        o[k].variants |= 1u << variant;
        o[k].tiers |= (unsigned)tierbit;
    }
    return n;
}

static void export_original(FILE *f, const uint8_t *rec)
{
    char file[14], menu[46];
    memcpy(file, rec + 0x2d, 13), file[13] = 0;
    for (char *p = file; *p; p++) *p = (char)toupper((unsigned char)*p); /* (scenario.bin: "recon.s") */
    memcpy(menu, rec, 45), menu[45] = 0;
    int mask = (int8_t)rec[0x3b], year = mask & 1 ? 0 : mask & 2 ? 1 : mask & 4 ? 2 : 0;
    static oobj objs[600];
    int n = 0, nv = 1;
    char brief[8][OVL_TEXT_SIZE];
    struct { char name[16]; int32_t x, z; unsigned variants; } wps[16];
    int nwp = 0;
    char title[48] = "";
    for (int v = 0; v < nv && v < 8; v++) {
        static const int tiers[3] = {0, 1, 3};
        for (int t = 2; t >= 0; t--) {
            rng_seed(1);
            mission_load(NULL, year, tiers[t]);
            int base = g_mis.nobj;
            rng_seed(1);
            g_mission_force_variant = v;
            bool ok = mission_load(file, year, tiers[t]);
            g_mission_force_variant = -1;
            if (!ok) continue;
            nv = g_mis.variants > 1 ? g_mis.variants : 1;
            snprintf(title, sizeof title, "%s", g_mis.title);
            n = collect(objs, n, 600, base, v, 1 << t);
            if (t == 2) {
                mission_make_briefing();
                memcpy(brief[v], g_mis.briefing, OVL_TEXT_SIZE);
                for (int i = 1; i + 1 < g_mis.nwaypoints; i++) { /* between TAKEOFF and LANDING */
                    int k = 0;
                    while (k < nwp && !(!strcmp(wps[k].name, g_mis.wp_name[i]) && wps[k].x == g_mis.wp[i][0] >> 8 && wps[k].z == g_mis.wp[i][2] >> 8)) k++;
                    if (k == nwp && nwp < 16) {
                        snprintf(wps[k].name, sizeof wps[k].name, "%s", g_mis.wp_name[i]);
                        wps[k].x = g_mis.wp[i][0] >> 8, wps[k].z = g_mis.wp[i][2] >> 8, wps[k].variants = 0;
                        nwp++;
                    }
                    if (k < nwp) wps[k].variants |= 1u << v;
                }
            }
        }
    }
    /* the debriefing texts: the messages of the overlay's pool, each starting with code 07 */
    char deb[8][700];
    int nd = 0;
    if (g_mis.blob)
        for (int i = 0; i + 1 < g_mis.blob_len && nd < 8; i++) {
            if (g_mis.blob[i] != 7 || g_mis.blob[i + 1] < 0x20 || g_mis.blob[i + 1] >= 0x7f) continue;
            int k = 0, j = i + 1;
            while (j < g_mis.blob_len && k < (int)sizeof deb[0] - 1) {
                uint8_t c = g_mis.blob[j];
                if (c == 0 || c == 2 || c == 7) break;
                deb[nd][k++] = (char)c;
                j++;
            }
            deb[nd][k] = 0;
            if (k > 20) nd++;
            i = j - 1;
        }
    put("\n   {\"file\": ", f);
    jstr(f, file);
    put(", \"menu\": ", f);
    jstr(f, menu);
    put(", \"title\": ", f);
    jstr(f, title);
    fprintf(f, ", \"year\": %d, \"variants\": %d,\n    \"objects\": [", 1991 + year, nv > 1 ? nv : 0);
    unsigned allv = (1u << nv) - 1;
    for (int i = 0; i < n; i++) {
        const oobj *o = &objs[i];
        const char *tn = NULL;
        for (int k = 0; k < cm_types(); k++) {
            int t;
            const char *nm = cm_type_name(k, &t, NULL, NULL);
            if (t == o->type) tn = nm;
        }
        if (!tn) continue;
        put(i ? ",\n     {\"type\": " : "\n     {\"type\": ", f);
        jstr(f, tn);
        fprintf(f, ", \"x\": %ld, \"z\": %ld", (long)o->x, (long)o->z);
        if (o->heading) fprintf(f, ", \"heading\": %g", o->heading / 8.0);
        if (o->target) put(", \"target\": true", f);
        if (o->friendly) put(", \"friendly\": true", f);
        if (o->slot >= 0) fprintf(f, ", \"slot\": %d", o->slot);
        int mt = o->tiers & 1 ? 0 : o->tiers & 2 ? 1 : 3;
        if (mt) fprintf(f, ", \"min_tier\": %d", mt);
        if ((o->variants & allv) != allv) {
            put(", \"variants\": [", f);
            for (int v = 0, c = 0; v < nv; v++)
                if (o->variants >> v & 1) fprintf(f, "%s%d", c++ ? ", " : "", v);
            fputc(']', f);
        }
        fputc('}', f);
    }
    put("],\n    \"waypoints\": [", f);
    for (int i = 0; i < nwp; i++) {
        put(i ? ", {\"name\": " : "{\"name\": ", f);
        jstr(f, wps[i].name);
        fprintf(f, ", \"x\": %ld, \"z\": %ld", (long)wps[i].x, (long)wps[i].z);
        if ((wps[i].variants & allv) != allv) {
            put(", \"variants\": [", f);
            for (int v = 0, c = 0; v < nv; v++)
                if (wps[i].variants >> v & 1) fprintf(f, "%s%d", c++ ? ", " : "", v);
            fputc(']', f);
        }
        fputc('}', f);
    }
    put("],\n    \"briefing\": [", f);
    for (int v = 0; v < nv && v < 8; v++) {
        if (v) put(", ", f);
        put_text(f, brief[v], OVL_TEXT_SIZE);
    }
    put("],\n    \"debriefing\": [", f);
    for (int i = 0; i < nd; i++) {
        if (i) put(", ", f);
        put_text(f, deb[i], (int)strlen(deb[i]));
    }
    put("]}", f);
}

/* ---- the whole export ---- */

static bool export_data(const char *out, int only_year, bool js, const char *missions_dir, const char *markers, const char *program)
{
    FILE *f = !strcmp(out, "-") ? stdout : fopen(out, "wb");
    if (!f) {
        fprintf(stderr, "export: cannot write %s\n", out);
        return false;
    }
    if (js) put("window.SU_EDITOR_DATA = ", f);
    put("{\n \"format\": 1,\n \"generator\": \"sturmovik --export-world\",\n \"source\": \"the player's own game files\"", f);
    if (missions_dir) put(",\n \"missions_dir\": ", f), jstr(f, missions_dir);
    if (markers) put(",\n \"markers_file\": ", f), jstr(f, markers);
    if (program) put(",\n \"program\": ", f), jstr(f, program);
    put(",\n \"types\": [", f);
    for (int i = 0; i < cm_types(); i++) {
        int t;
        const char *kind;
        bool enemy;
        const char *nm = cm_type_name(i, &t, &kind, &enemy);
        put(i ? ",\n  {\"name\": " : "\n  {\"name\": ", f);
        jstr(f, nm);
        fprintf(f, ", \"type\": %d, \"kind\": \"%s\", \"enemy\": %s}", t, kind, enemy ? "true" : "false");
    }
    put("],\n \"worlds\": {\n", f);
    bool ok = true;
    for (int y = 0, c = 0; y < 3; y++) {
        if (only_year >= 0 && y != only_year) continue;
        if (c++) put(",\n", f);
        ok &= export_world(f, y);
    }
    put("\n },\n \"originals\": [", f);
    size_t n;
    uint8_t *scen = ea_load("scenario.bin", &n);
    for (size_t i = 0, c = 0; scen && i < n / 0x3c; i++) {
        int mask = (int8_t)scen[i * 0x3c + 0x3b];
        int y = mask & 1 ? 0 : mask & 2 ? 1 : mask & 4 ? 2 : 0;
        if (only_year >= 0 && y != only_year) continue;
        if (c++) fputc(',', f);
        export_original(f, scen + i * 0x3c);
    }
    free(scen);
    mission_free();
    put("\n ]\n}", f);
    if (js) fputc(';', f);
    fputc('\n', f);
    if (f != stdout) ok &= fclose(f) == 0;
    return ok;
}

/* ---- the command line ---- */

static void config_paths(char *missions, char *markers, size_t n)
{
    plat_config_path(missions, n, "missions");
    plat_config_path(markers, n, "explore-markers.json");
}

int custom_missions_export_world(const char *year, const char *out)
{
    int y = atoi(year) - 1991;
    if (y < 0 || y > 2 || strlen(year) != 4) {
        fprintf(stderr, "--export-world %s: a year, 1991, 1992 or 1993\n", year);
        return 2;
    }
    fx_init();
    if (!out) out = "-";
    size_t l = strlen(out);
    char missions[1024], markers[1024];
    config_paths(missions, markers, sizeof missions);
    bool ok = export_data(out, y, l > 3 && !strcasecmp(out + l - 3, ".js"), missions, markers, NULL);
    if (ok && strcmp(out, "-")) fprintf(stderr, "export: %d's map data in %s\n", 1991 + y, out);
    return ok ? 0 : 1;
}

static bool copy_file(const char *from, const char *to)
{
    FILE *a = fopen(from, "rb");
    if (!a) return false;
    FILE *b = fopen(to, "wb");
    bool ok = b != NULL;
    char buf[8192];
    size_t n;
    while (ok && (n = fread(buf, 1, sizeof buf, a)) > 0) ok = fwrite(buf, 1, n, b) == n;
    fclose(a);
    if (b) ok = fclose(b) == 0 && ok;
    return ok;
}

static bool file_exists(const char *p)
{
    FILE *f = fopen(p, "rb");
    if (f) fclose(f);
    return f != NULL;
}

/* the editor's files: next to the program (the release packages), or in the source tree (a
 * development build: build/NAME/sturmovik, or run from the repository) */
static bool find_editor(char *dir, size_t n)
{
    const char *base = plat_base_path();
    const char *cand[] = {"%smission-editor", "%s..%sshare%ssturmovik%smission-editor", "%s..%s..%stools%smission-editor",
                          "tools%smission-editor"};
    for (int i = 0; i < 4; i++) {
        if (i < 3 && !base) continue;
        if (i == 0) snprintf(dir, n, cand[0], base);
        else if (i == 1) snprintf(dir, n, cand[1], base, PLAT_SEP, PLAT_SEP, PLAT_SEP);
        else if (i == 2) snprintf(dir, n, cand[2], base, PLAT_SEP, PLAT_SEP, PLAT_SEP);
        else snprintf(dir, n, cand[3], PLAT_SEP);
        char probe[1200];
        snprintf(probe, sizeof probe, "%s" PLAT_SEP "index.html", dir);
        if (file_exists(probe)) return true;
    }
    return false;
}

bool cm_export_year(const char *out, int year, const char *missions_dir, const char *markers)
{
    return export_data(out, year, false, missions_dir, markers, NULL);
}

int custom_missions_editor(const custom_missions_editor_opts *o)
{
    fx_init();
    char out[1024], missions[1024], markers[1024], src[1024], probe[1100];
    plat_config_path(out, sizeof out, "mission-editor");
    config_paths(missions, markers, sizeof missions);
    if (custom_missions_dir(0)) snprintf(missions, sizeof missions, "%s", custom_missions_dir(0)); /* --missions-dir */
    snprintf(probe, sizeof probe, "%s" PLAT_SEP "x", missions);
    plat_mkdirs(probe); /* the missions folder, for the files the editor saves */
    snprintf(probe, sizeof probe, "%s" PLAT_SEP "x", out);
    plat_mkdirs(probe);
    static const char *const files[] = {"index.html", "editor.css", "editor.js", "server.js", "model.js", "jsonschema.js", "schema.js"};
    bool have = find_editor(src, sizeof src);
    for (size_t i = 0; have && i < sizeof files / sizeof files[0]; i++) {
        char a[1200], b[1200];
        snprintf(a, sizeof a, "%s" PLAT_SEP "%s", src, files[i]);
        snprintf(b, sizeof b, "%s" PLAT_SEP "%s", out, files[i]);
        if (!copy_file(a, b)) {
            fprintf(stderr, "mission editor: cannot copy %s to %s\n", a, b);
            return 1;
        }
    }
    char data[1200], program[1100];
    snprintf(data, sizeof data, "%s" PLAT_SEP "editor-data.js", out);
    const char *base = plat_base_path();
#ifdef _WIN32
    snprintf(program, sizeof program, "%ssturmovik.exe", base ? base : "");
#else
    snprintf(program, sizeof program, "%ssturmovik", base ? base : "");
#endif
    if (!export_data(data, -1, true, missions, markers, base ? program : NULL)) return 1;
    char page[1200];
    snprintf(page, sizeof page, "%s" PLAT_SEP "index.html", out);
    if (!have) {
        fprintf(stderr, "mission editor: its files (index.html ...) are not next to the program; the map data is in %s\n", data);
        return 1;
    }
#ifdef STURMOVIK_EDITOR_SERVER
    const cm_server_opts so = {out, missions, markers, o->data, o->settings, o->headless, o->open, o->port};
    return cm_server_run(&so);
#else
    /* the classic build has no server: the page as a file */
    printf("mission editor: %s\n  map data from your game files: %s\n  saving goes by download: put the missions in %s\n", page, data, missions);
    if (!o->open) return 0;
    char url[1400];
    size_t k = (size_t)snprintf(url, sizeof url, "file://%s", page[0] == '/' ? "" : "/");
    for (const char *p = page; *p && k + 4 < sizeof url; p++) {
        if (*p == '\\') url[k++] = '/';
        else if (*p == ' ') k += (size_t)snprintf(url + k, sizeof url - k, "%%20");
        else url[k++] = *p;
    }
    url[k] = 0;
    if (getenv("SU_OPEN_TRACE")) fprintf(stderr, "open-url: %s\n", url); /* test aid: no browser */
    else if (!plat_open_url(url)) {
        fprintf(stderr, "mission editor: cannot open a browser; open %s yourself\n", page);
        return 1;
    }
    return 0;
#endif
}
