/* The mission editor's web server (cm_server.h; the API and the security model are in
 * docs/mission-editor.md), on CivetWeb (third_party/civetweb): it does the sockets, the threads and
 * HTTP; its request handlers for /api/ and for everything else are both on_request, and it is built
 * without serving files of its own.
 *
 * CivetWeb runs on_request on its worker threads. The request's body is read and the answer is sent
 * without the lock; everything in between (dispatch: the game's code, the files, g_games, the caches)
 * runs under mg_lock_context, one request at a time.
 *
 * Every request: the Host must be ours (DNS rebinding) and an Origin, if there is one, too; API
 * requests need the session's key. Mission names are checked against a fixed alphabet, so a path
 * never leaves the missions folder, and symbolic links in it are never followed. */
#ifndef _WIN32
#define _GNU_SOURCE /* O_NOFOLLOW, fdopen, lstat */
#endif
#include "cm_server.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

#include "cmission.h"
#include "compat.h"
#include "custom_missions.h"
#include "json.h"
#include "civetweb.h"
#include "platform.h"
#include "proc.h"

#ifndef STURMOVIK_VERSION
#define STURMOVIK_VERSION "unknown"
#endif

#define MAX_BODY (1u << 20)
#define MAX_GAMES 4

static const cm_server_opts *g_o;
static char g_key[33];
static atomic_int g_port;
static atomic_bool g_stop;
static long g_games[MAX_GAMES]; /* running games' process ids (0 = free) */

/* ---- a growing buffer ---- */

typedef struct {
    char *p;
    size_t n, cap;
    bool bad; /* out of memory */
} sbuf;

static void sb_add(sbuf *b, const void *p, size_t n)
{
    if (b->bad) return;
    if (b->n + n + 1 > b->cap) {
        size_t c = (b->n + n + 1) * 2;
        char *q = realloc(b->p, c);
        if (!q) {
            b->bad = true;
            return;
        }
        b->p = q, b->cap = c;
    }
    if (n) memcpy(b->p + b->n, p, n);
    b->n += n;
    b->p[b->n] = 0;
}
static void sb_put(sbuf *b, const char *s) { sb_add(b, s, strlen(s)); }
static void sb_fmt(sbuf *b, const char *fmt, ...)
{
    char t[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(t, sizeof t, fmt, ap);
    va_end(ap);
    sb_put(b, t);
}
static bool is_utf8(const char *p, size_t n)
{
    const unsigned char *s = (const unsigned char *)p;
    for (size_t i = 0; i < n;) {
        int k = s[i] < 0x80 ? 0 : s[i] >= 0xc2 && s[i] < 0xe0 ? 1 : (s[i] & 0xf0) == 0xe0 ? 2 : s[i] >= 0xf0 && s[i] < 0xf5 ? 3 : -1;
        if (k < 0 || i + (size_t)k >= n) return false;
        for (int j = 1; j <= k; j++)
            if ((s[i + (size_t)j] & 0xc0) != 0x80) return false;
        if ((s[i] == 0xe0 && s[i + 1] < 0xa0) || (s[i] == 0xed && s[i + 1] > 0x9f) || (s[i] == 0xf0 && s[i + 1] < 0x90) ||
            (s[i] == 0xf4 && s[i + 1] > 0x8f)) return false;
        i += (size_t)k + 1;
    }
    return true;
}
static void sb_jstr(sbuf *b, const char *s, size_t n)
{
    bool utf8 = is_utf8(s, n); /* (a message may quote bytes of a file that is not) */
    sb_put(b, "\"");
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"' || c == '\\') sb_fmt(b, "\\%c", c);
        else if (c < 0x20) sb_fmt(b, "\\u%04x", c);
        else if (c >= 0x80 && !utf8) sb_put(b, "?");
        else sb_add(b, &c, 1);
    }
    sb_put(b, "\"");
}
static void sb_json(sbuf *b, const char *s) { sb_jstr(b, s, strlen(s)); }

/* ---- requests and responses ---- */

typedef struct {
    char method[8];
    char path[512]; /* without the query, not decoded */
    char key[64], if_match[40], if_none[8];
    const char *body;
    size_t nbody;
} request;

typedef struct { /* the answer, sent when the lock is free again */
    int code;
    const char *type;
    sbuf body;
} answer;

static void respond(answer *s, int code, const char *type, const char *body, size_t n)
{
    s->code = code;
    s->type = type;
    s->body.n = 0;
    sb_add(&s->body, body, n);
}

static void send_answer(struct mg_connection *c, const answer *s)
{
    int code = s->body.bad ? 500 : s->code;
    mg_printf(c,
              "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %lu\r\nConnection: close\r\nCache-Control: no-store\r\n"
              "X-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\n"
              "Cross-Origin-Resource-Policy: same-origin\r\n"
              "Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self' 'unsafe-inline'; "
              "img-src 'self' data:; connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n\r\n",
              code, mg_get_response_code_text(c, code), s->type, s->body.bad ? 0ul : (unsigned long)s->body.n);
    if (!s->body.bad && s->body.n) mg_write(c, s->body.p, s->body.n);
}

static void reply(answer *s, int code, sbuf *b)
{
    if (b->bad) respond(s, 500, "text/plain", "out of memory", 13);
    else respond(s, code, "application/json; charset=utf-8", b->p ? b->p : "", b->n);
    free(b->p);
}

static void reply_text(answer *s, const char *json) { respond(s, 200, "application/json; charset=utf-8", json, strlen(json)); }

static void fail(answer *s, int code, const char *why)
{
    sbuf b = {0};
    sb_put(&b, "{\"error\": ");
    sb_json(&b, why);
    sb_put(&b, "}\n");
    reply(s, code, &b);
}

/* ---- mission names and files ---- */

static int hexv(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* "Name" or "Name.json": [A-Za-z0-9 _-]{1,64} (no space at either end; not a DOS device) and the
 * extension, into out (70 bytes) as "Name.json" */
static bool safe_name(const char *s, char *out)
{
    size_t n = strlen(s);
    if (n > 5 && !strcmp(s + n - 5, ".json")) n -= 5;
    if (n < 1 || n > 64 || s[0] == ' ' || s[n - 1] == ' ') return false;
    for (size_t i = 0; i < n; i++)
        if (!strchr("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 _-", s[i]) || !s[i]) return false;
    snprintf(out, 70, "%.*s", (int)n, s);
    static const char *const dev[] = {"con", "prn", "aux", "nul", "conin", "conout"};
    for (size_t i = 0; i < sizeof dev / sizeof dev[0]; i++)
        if (!strcasecmp(out, dev[i])) return false;
    if (n == 4 && isdigit((unsigned char)out[3])) {
        char p[4] = {out[0], out[1], out[2], 0};
        if (!strcasecmp(p, "com") || !strcasecmp(p, "lpt")) return false;
    }
    strcpy(out + n, ".json");
    return true;
}

/* the same from a URL: percent-decoded first (%2e%2e and %2f are then refused like .. and /) */
static bool safe_name_url(const char *s, char *out)
{
    char t[256];
    size_t k = 0;
    for (; *s; s++) {
        char c = *s;
        if (c == '%') {
            int a = hexv(s[1]), b = a < 0 ? -1 : hexv(s[2]);
            if (b < 0) return false;
            c = (char)(a * 16 + b), s += 2;
        }
        if (!c || k + 1 >= sizeof t) return false;
        t[k++] = c;
    }
    t[k] = 0;
    return safe_name(t, out);
}

static void mission_path(char *out, size_t n, const char *name) { snprintf(out, n, "%s" PLAT_SEP "%s", g_o->missions_dir, name); }

/* 0: no such file, 1: a regular file, -1: something else (a symbolic link, a folder ...) */
static int file_kind(const char *path, long long *mtime)
{
    *mtime = 0;
#ifdef _WIN32
    DWORD a = GetFileAttributesA(path); /* (the UTF-8 code page: the manifest) */
    if (a == INVALID_FILE_ATTRIBUTES) return 0;
    if (a & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE)) return -1;
    struct _stat64 st;
    if (_stat64(path, &st) != 0) return 0;
    *mtime = (long long)st.st_mtime;
    return 1;
#else
    struct stat st;
    if (lstat(path, &st) != 0) return 0;
    *mtime = (long long)st.st_mtime;
    return S_ISREG(st.st_mode) ? 1 : -1;
#endif
}

/* a regular file's bytes (up to max), never through a symbolic link. 0 = none, -1 = refused, 1 = read */
static int read_file(const char *path, size_t max, sbuf *b, long long *mtime)
{
    int k = file_kind(path, mtime);
    if (k != 1) return k;
#ifdef _WIN32
    FILE *f = fopen(path, "rb");
#else
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    struct stat st;
    if (fd >= 0 && (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode))) close(fd), fd = -1;
    FILE *f = fd >= 0 ? fdopen(fd, "rb") : NULL;
#endif
    if (!f) return -1;
    char t[8192];
    size_t n;
    while ((n = fread(t, 1, sizeof t, f)) > 0 && b->n <= max) sb_add(b, t, n);
    fclose(f);
    if (!b->p) sb_put(b, "");
    return b->n > max || b->bad ? -1 : 1;
}

static void etag_of(const char *p, size_t n, char out[20])
{
    uint64_t h = 0xcbf29ce484222325u; /* FNV-1a */
    for (size_t i = 0; i < n; i++) h = (h ^ (unsigned char)p[i]) * 0x100000001b3u;
    snprintf(out, 20, "%08lx%08lx", (unsigned long)(h >> 32), (unsigned long)(h & 0xffffffffu));
}

/* a temporary file next to it, then renamed over it */
static bool write_atomic(const char *path, const char *p, size_t n)
{
    char tmp[1500];
    unsigned char r[8];
    if (!proc_random(r, sizeof r)) return false;
    snprintf(tmp, sizeof tmp, "%s.%02x%02x%02x%02x%02x%02x.tmp", path, r[0], r[1], r[2], r[3], r[4], r[5]);
#ifdef _WIN32
    FILE *f = fopen(tmp, "wbx");
#else
    int fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
    struct stat st; /* the file keeps its permissions */
    if (fd >= 0 && lstat(path, &st) == 0 && S_ISREG(st.st_mode) && fchmod(fd, st.st_mode & 0777) != 0) close(fd), remove(tmp), fd = -1;
    FILE *f = fd >= 0 ? fdopen(fd, "wb") : NULL;
#endif
    if (!f) return false;
    bool ok = fwrite(p, 1, n, f) == n && fflush(f) == 0;
#ifndef _WIN32
    ok = ok && fsync(fileno(f)) == 0;
#endif
    ok = fclose(f) == 0 && ok;
#ifdef _WIN32
    ok = ok && MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
#else
    ok = ok && rename(tmp, path) == 0;
#endif
    if (!ok) remove(tmp);
    return ok;
}

/* the game's own check of a mission's text; m is filled in (cm_free it) */
static bool check_text(const char *p, size_t n, cmission *m, char *err, size_t errn)
{
    memset(m, 0, sizeof *m);
    err[0] = 0;
    bool ok = cm_parse(p, n, m, err, errn) && cm_check(m, err, errn);
    if (!ok && !err[0]) snprintf(err, errn, "cannot be read");
    return ok;
}

static void put_check(sbuf *b, bool ok, const char *err)
{
    int line = 0;
    const char *l = strstr(err, "line "); /* "line 12: ..." or "not JSON: line 2, column 3: ..." */
    if (!ok && l && (l == err || !strncmp(err, "not JSON: ", 10))) line = atoi(l + 5);
    sb_fmt(b, "\"valid\": %s, \"messages\": [", ok ? "true" : "false");
    if (!ok) {
        sb_fmt(b, "{\"line\": %d, \"text\": ", line);
        sb_json(b, err);
        sb_put(b, "}");
    }
    sb_put(b, "]");
}

/* ---- the API ---- */

static void api_info(answer *s)
{
    sbuf b = {0};
    sb_put(&b, "{\"server\": true, \"version\": ");
    sb_json(&b, STURMOVIK_VERSION);
    sb_put(&b, ", \"years\": [1991, 1992, 1993], \"data_dir\": ");
    sb_json(&b, g_o->data);
    sb_put(&b, ", \"missions_dir\": ");
    sb_json(&b, g_o->missions_dir);
    sb_put(&b, ", \"markers_file\": ");
    sb_json(&b, g_o->markers);
    char exe[4096];
    if (proc_self_exe(exe, sizeof exe)) sb_put(&b, ", \"program\": "), sb_json(&b, exe);
    sb_put(&b, "}\n");
    reply(s, 200, &b);
}

static void api_world(answer *s, const char *year)
{
    int y = strlen(year) == 4 ? atoi(year) - 1991 : -1;
    if (y < 0 || y > 2) {
        fail(s, 404, "a year, 1991, 1992 or 1993");
        return;
    }
    static sbuf cache[3];
    if (!cache[y].n) {
        char path[1200];
        long long mt;
        snprintf(path, sizeof path, "%s" PLAT_SEP "world-%d.json", g_o->page_dir, 1991 + y);
        remove(path);
        if (!cm_export_year(path, y, g_o->missions_dir, g_o->markers) || read_file(path, 64u << 20, &cache[y], &mt) != 1) {
            free(cache[y].p);
            memset(&cache[y], 0, sizeof cache[y]);
            fail(s, 500, "cannot export the map data");
            return;
        }
        remove(path);
    }
    respond(s, 200, "application/json; charset=utf-8", cache[y].p, cache[y].n);
}

static void api_list(answer *s)
{
    char **names;
    int n = plat_list_dir(g_o->missions_dir, ".json", &names);
    cmission *m = malloc(sizeof *m);
    sbuf b = {0};
    sb_put(&b, "{\"missions\": [");
    for (int i = 0; i < n; i++) {
        char path[1400], ok_name[70], err[256] = "", tag[20] = "";
        bool editable = safe_name(names[i], ok_name) && !strcmp(ok_name, names[i]), valid = false;
        long long mtime;
        sbuf t = {0};
        mission_path(path, sizeof path, names[i]);
        int k = read_file(path, MAX_BODY, &t, &mtime);
        if (k != 1) snprintf(err, sizeof err, "not a plain file of up to 1 MB (links are not followed)"), editable = false;
        else if (m) valid = check_text(t.p, t.n, m, err, sizeof err), etag_of(t.p, t.n, tag);
        sb_put(&b, i ? ",\n {\"name\": " : "\n {\"name\": ");
        sb_json(&b, names[i]);
        sb_put(&b, ", \"title\": ");
        sb_json(&b, k == 1 && m ? m->title : "");
        sb_fmt(&b, ", \"year\": %d, \"editable\": %s, \"valid\": %s, \"mtime\": %lld, \"etag\": \"%s\", \"reason\": ",
               k == 1 && m && valid ? 1991 + m->year : 0, editable ? "true" : "false", valid ? "true" : "false", mtime, tag);
        sb_json(&b, valid ? "" : err);
        sb_put(&b, "}");
        if (k == 1 && m) cm_free(m);
        free(t.p);
        free(names[i]);
    }
    free(names);
    free(m);
    sb_put(&b, "]}\n");
    reply(s, 200, &b);
}

static void put_version(sbuf *b, const char *name, const char *p, size_t n, long long mtime)
{
    char tag[20];
    etag_of(p, n, tag);
    sb_put(b, "{\"name\": ");
    sb_json(b, name);
    sb_fmt(b, ", \"etag\": \"%s\", \"mtime\": %lld", tag, mtime);
}

static void api_get(answer *s, const char *name)
{
    char path[1400];
    long long mtime;
    sbuf t = {0}, b = {0};
    mission_path(path, sizeof path, name);
    int k = read_file(path, MAX_BODY, &t, &mtime);
    if (k == 1 && !is_utf8(t.p, t.n)) { /* the browser would replace those bytes, and saving would keep that */
        fail(s, 403, "not UTF-8 text: convert the file first");
    } else if (k == 1) {
        put_version(&b, name, t.p, t.n, mtime);
        sb_put(&b, ", \"text\": ");
        sb_jstr(&b, t.p, t.n);
        sb_put(&b, "}\n");
        reply(s, 200, &b);
    } else fail(s, k ? 403 : 404, k ? "not a plain file of up to 1 MB (links are not followed)" : "no such mission");
    free(t.p);
}

static bool etag_is(const char *header, const char *tag) /* "tag", or bare */
{
    size_t n = strlen(tag);
    if (*header == '"') header++;
    return !strncmp(header, tag, n) && (header[n] == 0 || !strcmp(header + n, "\""));
}

/* true if the request's If-Match / If-None-Match: * holds for what is on disk; else it is answered */
static bool precondition(answer *s, const request *r, const char *name, const char *path)
{
    long long mtime;
    sbuf t = {0}, b = {0};
    int k = read_file(path, MAX_BODY, &t, &mtime);
    if (k < 0) {
        fail(s, 403, "not a plain file of up to 1 MB (links are not followed)");
        free(t.p);
        return false;
    }
    char tag[20] = "";
    if (k) etag_of(t.p, t.n, tag);
    bool conflict = (r->if_none[0] == '*' && k) || (r->if_match[0] && (!k || !etag_is(r->if_match, tag)));
    free(t.p);
    if (!conflict) return true;
    sb_put(&b, "{\"error\": ");
    sb_json(&b, !k ? "the file is gone" : r->if_none[0] ? "a mission with this name exists" : "the file changed on disk");
    sb_put(&b, ", \"name\": ");
    sb_json(&b, name);
    sb_fmt(&b, ", \"exists\": %s, \"etag\": \"%s\", \"mtime\": %lld}\n", k ? "true" : "false", tag, mtime);
    reply(s, 409, &b);
    return false;
}

static void api_put(answer *s, const request *r, const char *name)
{
    char path[1400];
    mission_path(path, sizeof path, name);
    if (!precondition(s, r, name, path)) return;
    char err[256] = "";
    cmission *m = malloc(sizeof *m);
    bool valid = m && check_text(r->body, r->nbody, m, err, sizeof err);
    if (m) cm_free(m);
    free(m);
    long long mtime;
    if (!write_atomic(path, r->body, r->nbody)) {
        fail(s, 500, "cannot write the file");
        return;
    }
    file_kind(path, &mtime);
    sbuf b = {0};
    put_version(&b, name, r->body, r->nbody, mtime);
    sb_put(&b, ", ");
    put_check(&b, valid, err);
    sb_put(&b, "}\n");
    reply(s, 200, &b);
}

static void api_delete(answer *s, const request *r, const char *name)
{
    char path[1400];
    long long mtime;
    mission_path(path, sizeof path, name);
    int k = file_kind(path, &mtime);
    if (k != 1) {
        fail(s, k ? 403 : 404, k ? "not a plain file (links are not followed)" : "no such mission");
        return;
    }
    if (!precondition(s, r, name, path)) return;
    if (remove(path) != 0) {
        fail(s, 500, "cannot delete the file");
        return;
    }
    sbuf b = {0};
    sb_put(&b, "{\"deleted\": ");
    sb_json(&b, name);
    sb_put(&b, "}\n");
    reply(s, 200, &b);
}

static void api_validate(answer *s, const request *r)
{
    char err[256] = "";
    cmission *m = malloc(sizeof *m);
    bool ok = m && check_text(r->body, r->nbody, m, err, sizeof err);
    if (m) cm_free(m);
    free(m);
    sbuf b = {0};
    sb_put(&b, "{");
    put_check(&b, ok, err);
    sb_put(&b, "}\n");
    reply(s, 200, &b);
}

static void api_markers(answer *s, bool clear)
{
    sbuf t = {0};
    long long mtime;
    int k = read_file(g_o->markers, MAX_BODY, &t, &mtime);
    if (clear) {
        free(t.p);
        int kind = file_kind(g_o->markers, &mtime);
        if (kind < 0 || (kind && remove(g_o->markers) != 0)) fail(s, 403, "the markers file cannot be deleted (links are left alone)");
        else reply_text(s, "{\"cleared\": true}\n");
        return;
    }
    /* the game may be writing it at this moment: only a whole file goes out */
    char err[100];
    jval *v = k == 1 ? json_parse(t.p, t.n, err, sizeof err) : NULL;
    if (v) respond(s, 200, "application/json; charset=utf-8", t.p, t.n);
    else if (k == 0) reply_text(s, "{\"format\": 1, \"markers\": []}\n");
    else fail(s, 500, "the markers file cannot be read");
    json_free(v);
    free(t.p);
}

static void reap(void)
{
    for (int i = 0; i < MAX_GAMES; i++) {
        int code;
        if (!g_games[i] || !proc_done(g_games[i], &code)) continue;
        printf("mission editor: game %ld ended (%d)\n", g_games[i], code);
        fflush(stdout);
        g_games[i] = 0;
    }
}

static void api_run(answer *s, const request *r)
{
    char err[100], name[70], path[1400];
    jval *v = json_parse(r->body, r->nbody, err, sizeof err);
    const jval *mode = json_get(v, "mode"), *mis = json_get(v, "mission");
    bool fly = mode && mode->type == JSON_STRING && !strcmp(mode->s, "fly");
    bool explore = mode && mode->type == JSON_STRING && !strcmp(mode->s, "explore");
    bool named = mis && mis->type == JSON_STRING && safe_name(mis->s, name);
    json_free(v);
    if ((!fly && !explore) || !named) {
        fail(s, 400, "{\"mode\": \"fly\" or \"explore\", \"mission\": a mission's name}");
        return;
    }
    long long mtime;
    mission_path(path, sizeof path, name);
    if (file_kind(path, &mtime) != 1) {
        fail(s, 404, "no such mission (save it first)");
        return;
    }
    reap();
    int slot = -1;
    for (int i = 0; i < MAX_GAMES; i++)
        if (!g_games[i]) slot = i;
    if (slot < 0) {
        fail(s, 429, "four games are running already");
        return;
    }
    const char *av[24]; /* (at most 4 --missions-dir) */
    int n = 0;
    av[n++] = "sturmovik";
    av[n++] = "--data", av[n++] = g_o->data;
    if (g_o->settings) av[n++] = "--settings", av[n++] = g_o->settings;
    for (int i = 0; custom_missions_dir(i); i++) av[n++] = "--missions-dir", av[n++] = custom_missions_dir(i);
    av[n++] = fly ? "--custom-mission" : "--explore", av[n++] = path;
    if (g_o->headless) av[n++] = "--headless"; /* (tests) */
    av[n] = NULL;
    fflush(NULL);
    long pid = proc_spawn_self(av);
    if (pid < 0) {
        fail(s, 500, "the game could not be started");
        return;
    }
    g_games[slot] = pid;
    printf("mission editor: game %ld started: %s %s\n", pid, fly ? "--custom-mission" : "--explore", path);
    fflush(stdout);
    sbuf b = {0};
    sb_fmt(&b, "{\"started\": true, \"mode\": \"%s\", \"pid\": %ld}\n", fly ? "fly" : "explore", pid);
    reply(s, 200, &b);
}

/* ---- the page's own files: a fixed list ---- */

static void serve_page(answer *s, const char *path)
{
    static const struct { const char *name, *type; } files[] = {
        {"index.html", "text/html; charset=utf-8"},     {"editor.css", "text/css; charset=utf-8"},
        {"editor.js", "text/javascript; charset=utf-8"}, {"server.js", "text/javascript; charset=utf-8"},
        {"model.js", "text/javascript; charset=utf-8"},  {"jsonschema.js", "text/javascript; charset=utf-8"},
        {"schema.js", "text/javascript; charset=utf-8"}};
    if (!strcmp(path, "/")) path = "/index.html";
    if (!strcmp(path, "/editor-data.js")) { /* the page opened as a file has its map data there; here: /api/world */
        respond(s, 200, "text/javascript; charset=utf-8", "", 0);
        return;
    }
    for (size_t i = 0; i < sizeof files / sizeof files[0]; i++) {
        if (strcmp(path + 1, files[i].name)) continue;
        char f[1200];
        long long mtime;
        sbuf b = {0};
        snprintf(f, sizeof f, "%s" PLAT_SEP "%s", g_o->page_dir, files[i].name);
        if (read_file(f, 8u << 20, &b, &mtime) == 1) respond(s, 200, files[i].type, b.p, b.n);
        else fail(s, 500, "the editor's file cannot be read");
        free(b.p);
        return;
    }
    fail(s, 404, "no such page");
}

/* ---- dispatch ---- */

static bool same_key(const char *k)
{
    if (strlen(k) != 32) return false;
    unsigned d = 0;
    for (int i = 0; i < 32; i++) d |= (unsigned)(unsigned char)k[i] ^ (unsigned char)g_key[i]; /* (constant time) */
    return d == 0;
}

static bool our_host(const char *h)
{
    char a[64], b[64];
    snprintf(a, sizeof a, "127.0.0.1:%d", g_port);
    snprintf(b, sizeof b, "localhost:%d", g_port);
    return !strcasecmp(h, a) || !strcasecmp(h, b);
}

/* the one header of this name (NULL: none; *twice: more than one) */
static const char *header(const struct mg_request_info *ri, const char *name, bool *twice)
{
    const char *v = NULL;
    for (int i = 0; i < ri->num_headers; i++) {
        if (strcasecmp(ri->http_headers[i].name, name)) continue;
        if (v) *twice = true;
        v = ri->http_headers[i].value;
    }
    return v;
}

static bool copy_text(char *out, size_t n, const char *v)
{
    if (v && strlen(v) >= n) return false;
    snprintf(out, n, "%s", v ? v : "");
    return true;
}

/* the checks that do not need the body: false when the request has been refused */
static bool admit(answer *s, const struct mg_request_info *ri, request *r)
{
    bool twice = false;
    const char *host = header(ri, "Host", &twice), *origin = header(ri, "Origin", &twice);
    const char *key = header(ri, "X-Editor-Key", &twice), *length = header(ri, "Content-Length", &twice);
    if (twice || !copy_text(r->method, sizeof r->method, ri->request_method) || !ri->request_uri || ri->request_uri[0] != '/' ||
        !copy_text(r->path, sizeof r->path, ri->request_uri) || !copy_text(r->if_match, sizeof r->if_match, header(ri, "If-Match", &twice)) ||
        !copy_text(r->if_none, sizeof r->if_none, header(ri, "If-None-Match", &twice)) || !copy_text(r->key, sizeof r->key, key))
        return fail(s, 400, "not a request this server understands"), false;
    if (!host || !our_host(host)) return fail(s, 403, "wrong Host"), false;
    if (origin && (strncmp(origin, "http://", 7) || !our_host(origin + 7))) return fail(s, 403, "wrong Origin"), false;
    if (!strncmp(r->path, "/api/", 5)) {
        const char *q = ri->query_string;
        if (!key && q && mg_get_var(q, strlen(q), "key", r->key, sizeof r->key) < 0) r->key[0] = 0;
        if (!same_key(r->key)) return fail(s, 401, "the session key is missing or wrong"), false;
    }
    if (header(ri, "Transfer-Encoding", &twice)) return fail(s, 411, "a Content-Length is needed"), false;
    if (!length && (!strcmp(r->method, "PUT") || !strcmp(r->method, "POST"))) return fail(s, 411, "a Content-Length is needed"), false;
    if (length && (!*length || strspn(length, "0123456789") != strlen(length))) return fail(s, 400, "not a Content-Length"), false;
    if (length && (strlen(length) > 7 || strtoul(length, NULL, 10) > MAX_BODY)) return fail(s, 413, "over 1 MB"), false;
    r->nbody = length ? strtoul(length, NULL, 10) : 0;
    return true;
}

static void dispatch(answer *s, const request *r)
{
    const char *p = r->path, *m = r->method;
    bool get = !strcmp(m, "GET"), post = !strcmp(m, "POST"), put = !strcmp(m, "PUT"), del = !strcmp(m, "DELETE");
    bool known = true;
    if (strncmp(p, "/api/", 5)) {
        if (get) serve_page(s, p);
        else fail(s, 405, "GET only");
        return;
    }
    p += 5;
    if (!strcmp(p, "info") && get) api_info(s);
    else if (!strncmp(p, "world/", 6) && get) api_world(s, p + 6);
    else if (!strcmp(p, "missions") && get) api_list(s);
    else if (!strncmp(p, "missions/", 9) && (get || put || del)) {
        char name[70];
        if (!safe_name_url(p + 9, name)) fail(s, 400, "a mission's name is 1 to 64 letters, digits, spaces, _ and -");
        else if (get) api_get(s, name);
        else if (put) api_put(s, r, name);
        else api_delete(s, r, name);
    } else if (!strcmp(p, "validate") && post) api_validate(s, r);
    else if (!strcmp(p, "markers") && (get || del)) api_markers(s, del);
    else if (!strcmp(p, "run") && post) api_run(s, r);
    else if (!strcmp(p, "shutdown") && post) {
        g_stop = true;
        reply_text(s, "{\"stopping\": true}\n");
    } else known = false;
    if (known) return;
    static const char *const paths[] = {"info", "missions", "validate", "markers", "run", "shutdown"};
    bool path = !strncmp(p, "world/", 6) || !strncmp(p, "missions/", 9);
    for (size_t i = 0; i < sizeof paths / sizeof paths[0]; i++) path |= !strcmp(p, paths[i]);
    fail(s, path ? 405 : 404, path ? "not this method" : "no such request");
}

/* ---- CivetWeb ---- */

static int on_request(struct mg_connection *c, void *data)
{
    (void)data;
    answer a = {0};
    request r = {0};
    char *body = NULL;
    if (admit(&a, mg_get_request_info(c), &r)) {
        body = malloc(r.nbody + 1);
        size_t n = 0;
        while (body && n < r.nbody) {
            int k = mg_read(c, body + n, r.nbody - n);
            if (k <= 0) break;
            n += (size_t)k;
        }
        if (!body || n < r.nbody) { /* cut short: never act on half a body */
            fail(&a, 400, "the body is incomplete");
        } else {
            body[n] = 0;
            r.body = body;
            struct mg_context *ctx = mg_get_context(c);
            mg_lock_context(ctx);
            if (g_stop) fail(&a, 500, "stopping");
            else dispatch(&a, &r);
            mg_unlock_context(ctx);
        }
    }
    send_answer(c, &a);
    free(a.body.p);
    free(body);
    return a.code;
}

static int on_log(const struct mg_connection *c, const char *msg)
{
    (void)c;
    if (getenv("SU_SERVER_TRACE")) fprintf(stderr, "civetweb: %s\n", msg);
    return 1;
}

int cm_server_run(const cm_server_opts *o)
{
    g_o = o;
    unsigned char raw[16];
    if (!proc_random(raw, sizeof raw)) {
        fprintf(stderr, "mission editor: no random numbers for the session key\n");
        return 1;
    }
    for (int i = 0; i < 16; i++) snprintf(g_key + 2 * i, 3, "%02x", raw[i]);
    char listen[32];
    snprintf(listen, sizeof listen, "127.0.0.1:%d", o->port); /* never another interface */
    /* idle connections (browsers open spare ones) keep a thread until request_timeout_ms */
    const char *opts[] = {"listening_ports", listen, "num_threads", "40", "connection_queue", "64", "request_timeout_ms", "5000",
                          "max_request_size", "16384", "enable_keep_alive", "no", "decode_url", "no",
                          "enable_directory_listing", "no",
                          "access_control_allow_origin", "", "access_control_allow_methods", "", "access_control_allow_headers", "",
                          NULL};
    struct mg_callbacks cb;
    memset(&cb, 0, sizeof cb);
    cb.log_message = on_log;
    mg_init_library(0);
    struct mg_context *ctx = mg_start(&cb, NULL, opts);
    struct mg_server_port port;
    if (!ctx || mg_get_server_ports(ctx, 1, &port) != 1) {
        fprintf(stderr, "mission editor: cannot listen on 127.0.0.1:%d%s\n", o->port, o->port ? " (in use? --editor-port 0 picks a free one)" : "");
        if (ctx) mg_stop(ctx);
        mg_exit_library();
        return 1;
    }
    g_port = port.port; /* (nobody knows the address and the key yet) */
    mg_set_request_handler(ctx, "/api/", on_request, NULL);
    mg_set_request_handler(ctx, "/**", on_request, NULL); /* the page's files (serve_page: a fixed list), or 404 */
    plat_break_handler_install();
    plat_break_soft();
    char url[128];
    snprintf(url, sizeof url, "http://127.0.0.1:%d/?key=%s", g_port, g_key);
    printf("\n  Mission editor: %s\n  (Ctrl+C or the editor's Close button to stop)\n\n  missions: %s\n", url, o->missions_dir);
    fflush(stdout);
    if (o->open) {
        if (getenv("SU_OPEN_TRACE")) fprintf(stderr, "open-url: %s\n", url); /* test aid: no browser */
        else if (!plat_open_url(url)) fprintf(stderr, "mission editor: no browser could be opened; open the address above yourself\n");
    }
    while (!g_stop && !plat_break_requested()) {
        plat_delay(100);
        mg_lock_context(ctx);
        reap();
        mg_unlock_context(ctx);
    }
    mg_stop(ctx); /* (waits for the requests under way) */
    mg_exit_library();
    reap();
    printf("mission editor: stopped\n");
    return 0;
}
