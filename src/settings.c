#define _POSIX_C_SOURCE 200809L /* strdup */
#include "settings.h"

#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "controls.h"
#include "platform.h"

/* ---- generic ini ---------------------------------------------------------------------- */

typedef struct {
    char *section, *key, *value;
} ini_entry;

struct ini {
    ini_entry *e;
    int n, cap;
};

static char *dup_range(const char *s, const char *e)
{
    while (s < e && isspace((unsigned char)*s)) s++;
    while (e > s && isspace((unsigned char)e[-1])) e--;
    char *r = malloc((size_t)(e - s) + 1);
    memcpy(r, s, (size_t)(e - s));
    r[e - s] = 0;
    return r;
}

ini *ini_new(void) { return calloc(1, sizeof(ini)); }

void ini_free(ini *f)
{
    if (!f) return;
    for (int i = 0; i < f->n; i++) free(f->e[i].section), free(f->e[i].key), free(f->e[i].value);
    free(f->e);
    free(f);
}

static ini_entry *find(const ini *f, const char *section, const char *key)
{
    for (int i = f ? f->n - 1 : -1; i >= 0; i--) /* the last definition wins */
        if (!strcasecmp(f->e[i].section, section) && !strcasecmp(f->e[i].key, key)) return &f->e[i];
    return NULL;
}

static void add(ini *f, char *section, char *key, char *value)
{
    if (f->n == f->cap) {
        f->cap = f->cap ? f->cap * 2 : 32;
        f->e = realloc(f->e, sizeof *f->e * (size_t)f->cap);
    }
    f->e[f->n++] = (ini_entry){section, key, value};
}

void ini_set(ini *f, const char *section, const char *key, const char *value)
{
    ini_entry *e = find(f, section, key);
    if (e) {
        free(e->value);
        e->value = strdup(value);
        return;
    }
    add(f, strdup(section), strdup(key), strdup(value));
}

ini *ini_parse(const char *text)
{
    ini *f = ini_new();
    char *section = strdup("");
    for (const char *p = text; p && *p;) {
        const char *eol = strchr(p, '\n');
        if (!eol) eol = p + strlen(p);
        const char *s = p;
        while (s < eol && isspace((unsigned char)*s)) s++;
        if (s < eol && *s == '[') {
            const char *c = memchr(s, ']', (size_t)(eol - s));
            if (c) {
                free(section);
                section = dup_range(s + 1, c);
            }
        } else if (s < eol && *s != ';' && *s != '#') {
            const char *eq = memchr(s, '=', (size_t)(eol - s));
            if (eq) {
                /* a ';' or '#' after white space (outside "quotes") starts a trailing comment */
                const char *v = eq + 1, *end = eol;
                bool q = false;
                for (const char *c = v; c < eol; c++) {
                    if (*c == '"' && (c == v || c[-1] != '\\')) q = !q;
                    else if (!q && (*c == ';' || *c == '#') && c > v && isspace((unsigned char)c[-1])) {
                        end = c;
                        break;
                    }
                }
                add(f, strdup(section), dup_range(s, eq), dup_range(v, end));
            }
        }
        p = *eol ? eol + 1 : eol;
    }
    free(section);
    return f;
}

ini *ini_load(const char *path)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    size_t cap = 4096, n = 0;
    char *buf = malloc(cap);
    for (size_t r; (r = fread(buf + n, 1, cap - n - 1, fp)) > 0;) {
        n += r;
        if (cap - n < 2) buf = realloc(buf, cap *= 2);
    }
    fclose(fp);
    buf[n] = 0;
    ini *f = ini_parse(buf);
    free(buf);
    return f;
}

bool ini_save(const ini *f, const char *path)
{
    FILE *fp = fopen(path, "wb");
    if (!fp) return false;
    const char *cur = NULL;
    for (int i = 0; i < f->n; i++) {
        if (!cur || strcasecmp(cur, f->e[i].section)) {
            cur = f->e[i].section;
            if (*cur) fprintf(fp, "%s[%s]\n", i ? "\n" : "", cur);
        }
        fprintf(fp, "%s = %s\n", f->e[i].key, f->e[i].value);
    }
    return fclose(fp) == 0;
}

const char *ini_get(const ini *f, const char *section, const char *key)
{
    const ini_entry *e = find(f, section, key);
    return e ? e->value : NULL;
}

const char *ini_get_str(const ini *f, const char *section, const char *key, const char *def)
{
    const char *v = ini_get(f, section, key);
    return v ? v : def;
}

int ini_get_int(const ini *f, const char *section, const char *key, int def)
{
    const char *v = ini_get(f, section, key);
    if (!v || !*v) return def;
    char *end;
    bool hex = v[0] == '0' && (v[1] == 'x' || v[1] == 'X');
    long r = strtol(v, &end, hex ? 16 : 10); /* "08" is eight, not octal */
    return *end ? def : (int)r;
}

double ini_get_float(const ini *f, const char *section, const char *key, double def)
{
    const char *v = ini_get(f, section, key);
    if (!v || !*v) return def;
    char *end;
    double r = strtod(v, &end);
    return *end ? def : r;
}

bool ini_get_bool(const ini *f, const char *section, const char *key, bool def)
{
    const char *v = ini_get(f, section, key);
    if (!v) return def;
    if (!strcasecmp(v, "true") || !strcasecmp(v, "yes") || !strcasecmp(v, "on") || !strcmp(v, "1")) return true;
    if (!strcasecmp(v, "false") || !strcasecmp(v, "no") || !strcasecmp(v, "off") || !strcmp(v, "0")) return false;
    return def;
}

const char *ini_key_at(const ini *f, const char *section, int i)
{
    for (int j = 0; f && j < f->n; j++)
        if (!strcasecmp(f->e[j].section, section) && i-- == 0) return f->e[j].key;
    return NULL;
}

/* ---- the game's settings ---------------------------------------------------------------- */

static ini *g_settings;
static char g_path[1024];

void settings_config_path(char *buf, size_t n, const char *name) { plat_config_path(buf, n, name); }

void settings_mkdirs(const char *path) { plat_mkdirs(path); }

/* [video] is reserved for the renderer: its options go here with their defaults, commented */
static const char k_video_defaults[] =
    "[video]\n"
    "; display options (renderer). Nothing here yet.\n";

static const char k_sound_defaults[] =
    "[sound]\n"
    "; classic Windows build (Windows 98 / XP) only: real sound hardware for the AdLib and PC speaker\n"
    "; choices of the game. auto = Windows 98 / ME: a real OPL2 / OPL3 at port 0x388 when one answers,\n"
    "; the PC speaker emulated; on = also the real PC speaker, and on Windows 2000 / XP both through\n"
    "; inpout32.dll next to the program; off = always the emulation\n"
    "hardware = auto\n";

static const char k_mouse_defaults[] =
    "[mouse]\n"
    "; flying with the mouse (Esc menu, CONTROL: Mouse or Hi Res Mouse, as in the original).\n"
    "; sensitivity: below 1 for a fast modern mouse\n"
    "sensitivity = 1.0\n";

void (*settings_extra_defaults)(FILE *f);

void settings_write_defaults(FILE *f)
{
    fprintf(f, "; Sturmovik settings (port addition; the original game has none of these).\n"
               "; Lines starting with ';' or '#' are comments. A missing key means its default, so you\n"
               "; can delete anything you do not change. Delete the file to get these defaults back.\n\n");
    fputs(k_video_defaults, f);
    fputc('\n', f);
    controls_write_defaults(f);
    fputc('\n', f);
    fputs(k_mouse_defaults, f);
    fputc('\n', f);
    fputs(k_sound_defaults, f);
    fputs("\n[setup]\n; on: the setup screen (choose the mods) at every start; off: only with --setup\nshow_at_startup = off\n", f);
    if (settings_extra_defaults) {
        fputc('\n', f);
        settings_extra_defaults(f);
    }
}

static void set_settings(ini *f)
{
    ini_free(g_settings);
    g_settings = f ? f : ini_new();
}

void settings_init(const char *path, bool use_default)
{
    g_path[0] = 0;
    if (path) snprintf(g_path, sizeof g_path, "%s", path);
    else if (use_default) settings_config_path(g_path, sizeof g_path, "settings.ini");
    if (!g_path[0]) {
        set_settings(NULL);
        return;
    }
    ini *f = ini_load(g_path);
    if (!f) {
        settings_mkdirs(g_path);
        FILE *fp = fopen(g_path, "wb");
        if (fp) {
            settings_write_defaults(fp);
            fclose(fp);
            fprintf(stderr, "settings: wrote the defaults to %s\n", g_path);
            f = ini_load(g_path);
        } else {
            fprintf(stderr, "settings: cannot write %s: %s\n", g_path, strerror(errno));
        }
    }
    set_settings(f);
}

/* the file's text with one value changed (malloc'd) */
static char *ini_text_set(const char *t, const char *section, const char *key, const char *value)
{
    size_t len = strlen(t), cap = len + strlen(section) + strlen(key) + strlen(value) * 8 + 64, n = 0;
    const char *nl = strstr(t, "\r\n") ? "\r\n" : "\n";
    char *cur = strdup("");
    const char *at = NULL, *in = NULL; /* the last line naming the key; the place for a new one */
    bool here = false;
    for (const char *p = t; *p;) {
        const char *eol = strchr(p, '\n'), *next = eol ? eol + 1 : p + strlen(p), *s = p;
        if (!eol) eol = next;
        while (s < eol && isspace((unsigned char)*s)) s++;
        const char *c;
        if (s < eol && *s == '[' && (c = memchr(s, ']', (size_t)(eol - s)))) {
            free(cur);
            cur = dup_range(s + 1, c);
            here = !strcasecmp(cur, section);
            if (here) in = next;
        } else if (here && s < eol && *s != ';' && *s != '#' && (c = memchr(s, '=', (size_t)(eol - s)))) {
            char *k = dup_range(s, c);
            if (!strcasecmp(k, key)) at = p; /* (the last definition is the one that counts) */
            free(k);
            in = next;
        }
        p = next;
    }
    free(cur);
    char *out = malloc(cap);
    if (!out) return NULL;
    const char *from, *to; /* t[from..to) becomes the new text */
    char *mid = malloc(cap);
    if (!mid) {
        free(out);
        return NULL;
    }
    if (at) {
        const char *eol = strchr(at, '\n'), *end = eol ? eol : at + strlen(at);
        from = (const char *)memchr(at, '=', (size_t)(end - at)) + 1;
        bool q = false;
        for (to = from; to < end; to++) { /* up to a trailing comment, as ini_parse reads it */
            if (*to == '"') q = !q;
            else if (!q && (*to == ';' || *to == '#') && to > from && isspace((unsigned char)to[-1])) break;
        }
        while (to > from && isspace((unsigned char)to[-1])) to--;
        snprintf(mid, cap, " %s", value);
    } else {
        from = to = in ? in : t + len;
        bool open = from > t && from[-1] != '\n';
        if (in) snprintf(mid, cap, "%s%s = %s%s", open ? nl : "", key, value, nl);
        else snprintf(mid, cap, "%s%s[%s]%s%s = %s%s", open ? nl : "", len ? nl : "", section, nl, key, value, nl);
    }
    n = (size_t)(from - t);
    memcpy(out, t, n);
    memcpy(out + n, mid, strlen(mid));
    n += strlen(mid);
    strcpy(out + n, to);
    free(mid);
    return out;
}

bool settings_store(const char *section, const char *key, const char *value)
{
    if (!g_settings) g_settings = ini_new();
    ini_set(g_settings, section, key, value);
    if (!g_path[0]) return false;
    FILE *fp = fopen(g_path, "rb");
    char *t = NULL;
    size_t n = 0;
    if (fp) {
        fseek(fp, 0, SEEK_END);
        long size = ftell(fp);
        rewind(fp);
        t = size >= 0 ? malloc((size_t)size + 1) : NULL;
        n = t ? fread(t, 1, (size_t)size, fp) : 0;
        bool bad = !t || ferror(fp) || n != (size_t)size;
        fclose(fp);
        if (bad) {
            free(t);
            return false;
        }
        t[n] = 0;
        if (strlen(t) != n) { /* not a text file: leave it alone */
            free(t);
            return false;
        }
    } else if (errno != ENOENT) {
        return false;
    }
    char *out = ini_text_set(t ? t : "", section, key, value);
    free(t);
    if (!out) return false;
    /* a new file first, so that a full disk cannot lose the old one */
    char tmp[sizeof g_path + 8];
    snprintf(tmp, sizeof tmp, "%s.new", g_path);
    bool ok = (fp = fopen(tmp, "wb")) != NULL;
    if (ok) {
        ok = fwrite(out, 1, strlen(out), fp) == strlen(out);
        ok = fclose(fp) == 0 && ok;
#ifdef _WIN32
        if (ok) remove(g_path); /* (rename does not replace a file there) */
#endif
        ok = ok && rename(tmp, g_path) == 0;
        if (!ok && errno != ENOENT) fprintf(stderr, "settings: cannot write %s: %s\n", g_path, strerror(errno));
    }
    free(out);
    return ok;
}

void settings_init_text(const char *text)
{
    g_path[0] = 0;
    set_settings(ini_parse(text));
}

const char *settings_path(void) { return g_path; }

const ini *settings(void)
{
    if (!g_settings) g_settings = ini_new();
    return g_settings;
}

int settings_int(const char *s, const char *k, int def) { return ini_get_int(settings(), s, k, def); }
double settings_float(const char *s, const char *k, double def) { return ini_get_float(settings(), s, k, def); }
bool settings_bool(const char *s, const char *k, bool def) { return ini_get_bool(settings(), s, k, def); }
const char *settings_str(const char *s, const char *k, const char *def) { return ini_get_str(settings(), s, k, def); }
