/* JSON reader (see json.h). Recursive descent; depth limited so a hostile file cannot overflow
 * the stack. */
#include "json.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_DEPTH 64

typedef struct {
    const char *p, *end;
    int line;
    const char *line_start;
    char *err;
    size_t errn;
    bool failed;
} jp;

static int col(const jp *j, const char *at) { return (int)(at - j->line_start) + 1; }

static void fail(jp *j, const char *fmt, ...)
{
    if (j->failed) return;
    j->failed = true;
    int n = snprintf(j->err, j->errn, "line %d, column %d: ", j->line, col(j, j->p));
    if (n < 0 || (size_t)n >= j->errn) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(j->err + n, j->errn - (size_t)n, fmt, ap);
    va_end(ap);
}

static void skip_ws(jp *j)
{
    while (j->p < j->end) {
        char c = *j->p;
        if (c == '\n') {
            j->line++;
            j->line_start = ++j->p;
        } else if (c == ' ' || c == '\t' || c == '\r') {
            j->p++;
        } else {
            break;
        }
    }
}

static bool parse_value(jp *j, jval *v, int depth);

static void put_utf8(char *o, size_t *k, unsigned c)
{
    if (c < 0x80) o[(*k)++] = (char)c;
    else if (c < 0x800) o[(*k)++] = (char)(0xc0 | c >> 6), o[(*k)++] = (char)(0x80 | (c & 0x3f));
    else if (c < 0x10000)
        o[(*k)++] = (char)(0xe0 | c >> 12), o[(*k)++] = (char)(0x80 | (c >> 6 & 0x3f)), o[(*k)++] = (char)(0x80 | (c & 0x3f));
    else
        o[(*k)++] = (char)(0xf0 | c >> 18), o[(*k)++] = (char)(0x80 | (c >> 12 & 0x3f)),
        o[(*k)++] = (char)(0x80 | (c >> 6 & 0x3f)), o[(*k)++] = (char)(0x80 | (c & 0x3f));
}

static int hex4(const char *p)
{
    int v = 0;
    for (int i = 0; i < 4; i++) {
        char c = p[i];
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return -1;
        v = v * 16 + d;
    }
    return v;
}

/* at the opening quote; the result is malloc'd */
static char *parse_string(jp *j)
{
    j->p++;
    const char *s = j->p;
    while (j->p < j->end && *j->p != '"') {
        if (*j->p == '\\' && j->p + 1 < j->end) j->p++;
        else if ((unsigned char)*j->p < 0x20) {
            fail(j, "control character in a string (write \\n for a new line)");
            return NULL;
        }
        j->p++;
    }
    if (j->p >= j->end) {
        fail(j, "string not closed");
        return NULL;
    }
    const char *e = j->p++;
    char *o = malloc((size_t)(e - s) + 1);
    size_t k = 0;
    for (const char *q = s; q < e; q++) {
        if (*q != '\\') {
            o[k++] = *q;
            continue;
        }
        q++;
        switch (*q) {
        case '"': o[k++] = '"'; break;
        case '\\': o[k++] = '\\'; break;
        case '/': o[k++] = '/'; break;
        case 'b': o[k++] = '\b'; break;
        case 'f': o[k++] = '\f'; break;
        case 'n': o[k++] = '\n'; break;
        case 'r': o[k++] = '\r'; break;
        case 't': o[k++] = '\t'; break;
        case 'u': {
            int c = e - q >= 5 ? hex4(q + 1) : -1;
            if (c < 0) {
                free(o);
                fail(j, "bad \\u escape");
                return NULL;
            }
            q += 4;
            if (c >= 0xd800 && c < 0xdc00 && e - q >= 7 && q[1] == '\\' && q[2] == 'u') {
                int lo = hex4(q + 3);
                if (lo >= 0xdc00 && lo < 0xe000) c = 0x10000 + ((c - 0xd800) << 10) + (lo - 0xdc00), q += 6;
            }
            if (c == 0) {
                free(o);
                fail(j, "\\u0000 in a string");
                return NULL;
            }
            put_utf8(o, &k, (unsigned)c); /* at most 4 bytes for the 6 or 12 read */
            break;
        }
        default:
            free(o);
            fail(j, "bad escape \\%c", *q);
            return NULL;
        }
    }
    o[k] = 0;
    return o;
}

static bool parse_number(jp *j, jval *v)
{
    const char *p = j->p;
    bool neg = false;
    if (p < j->end && *p == '-') neg = true, p++;
    if (p >= j->end || *p < '0' || *p > '9') {
        fail(j, "bad number");
        return false;
    }
    double x = 0;
    if (*p == '0') p++;
    else
        while (p < j->end && *p >= '0' && *p <= '9') x = x * 10 + (*p++ - '0');
    if (p < j->end && *p == '.') {
        p++;
        if (p >= j->end || *p < '0' || *p > '9') {
            fail(j, "bad number (digits after the point)");
            return false;
        }
        double f = 0.1;
        while (p < j->end && *p >= '0' && *p <= '9') x += (*p++ - '0') * f, f /= 10;
    }
    if (p < j->end && (*p == 'e' || *p == 'E')) {
        p++;
        bool eneg = false;
        if (p < j->end && (*p == '+' || *p == '-')) eneg = *p++ == '-';
        if (p >= j->end || *p < '0' || *p > '9') {
            fail(j, "bad number (exponent)");
            return false;
        }
        int e = 0;
        while (p < j->end && *p >= '0' && *p <= '9') {
            if (e < 400) e = e * 10 + (*p - '0');
            p++;
        }
        for (; e > 0; e--) x = eneg ? x / 10 : x * 10;
    }
    v->type = JSON_NUMBER;
    v->n = neg ? -x : x;
    j->p = p;
    return true;
}

static bool lit(jp *j, const char *w)
{
    size_t n = strlen(w);
    if ((size_t)(j->end - j->p) >= n && !memcmp(j->p, w, n)) {
        j->p += n;
        return true;
    }
    return false;
}

static bool push(jval *v, int *cap)
{
    if (v->count == *cap) {
        *cap = *cap ? *cap * 2 : 8;
        jval *ni = realloc(v->items, (size_t)*cap * sizeof *ni);
        if (!ni) return false;
        v->items = ni;
        if (v->type == JSON_OBJECT) {
            char **nk = realloc(v->keys, (size_t)*cap * sizeof *nk);
            if (!nk) return false;
            v->keys = nk;
        }
    }
    memset(&v->items[v->count], 0, sizeof v->items[0]);
    return true;
}

static bool parse_value(jp *j, jval *v, int depth)
{
    skip_ws(j);
    memset(v, 0, sizeof *v);
    v->line = j->line;
    v->col = col(j, j->p);
    if (j->p >= j->end) {
        fail(j, "a value is missing (the file ends here)");
        return false;
    }
    if (depth > MAX_DEPTH) {
        fail(j, "nested too deeply");
        return false;
    }
    char c = *j->p;
    if (c == '{' || c == '[') {
        bool obj = c == '{';
        char close = obj ? '}' : ']';
        v->type = obj ? JSON_OBJECT : JSON_ARRAY;
        j->p++;
        int cap = 0;
        skip_ws(j);
        if (j->p < j->end && *j->p == close) {
            j->p++;
            return true;
        }
        for (;;) {
            char *key = NULL;
            if (obj) {
                skip_ws(j);
                if (j->p >= j->end || *j->p != '"') {
                    fail(j, "expected a key in quotes");
                    return false;
                }
                if (!(key = parse_string(j))) return false;
                skip_ws(j);
                if (j->p >= j->end || *j->p != ':') {
                    free(key);
                    fail(j, "expected ':' after the key");
                    return false;
                }
                j->p++;
            }
            if (!push(v, &cap)) {
                free(key);
                fail(j, "out of memory");
                return false;
            }
            if (obj) v->keys[v->count] = key;
            v->count++;
            if (!parse_value(j, &v->items[v->count - 1], depth + 1)) return false;
            skip_ws(j);
            if (j->p < j->end && *j->p == ',') {
                j->p++;
                continue;
            }
            if (j->p < j->end && *j->p == close) {
                j->p++;
                return true;
            }
            fail(j, obj ? "expected ',' or '}'" : "expected ',' or ']'");
            return false;
        }
    }
    if (c == '"') {
        v->type = JSON_STRING;
        return (v->s = parse_string(j)) != NULL;
    }
    if (c == '-' || (c >= '0' && c <= '9')) return parse_number(j, v);
    if (lit(j, "true")) return v->type = JSON_BOOL, v->b = true, true;
    if (lit(j, "false")) return v->type = JSON_BOOL, true;
    if (lit(j, "null")) return v->type = JSON_NULL, true;
    fail(j, "unexpected '%c'", c);
    return false;
}

static void free_inner(jval *v)
{
    free(v->s);
    for (int i = 0; i < v->count; i++) {
        free_inner(&v->items[i]);
        if (v->keys) free(v->keys[i]);
    }
    free(v->items);
    free(v->keys);
}

void json_free(jval *v)
{
    if (!v) return;
    free_inner(v);
    free(v);
}

jval *json_parse(const char *text, size_t len, char *err, size_t errn)
{
    jp j = {text, text + len, 1, text, err, errn, false};
    if (errn) err[0] = 0;
    if (len >= 3 && !memcmp(text, "\xef\xbb\xbf", 3)) j.p += 3, j.line_start = j.p; /* UTF-8 byte order mark */
    jval *v = calloc(1, sizeof *v);
    if (!v) return NULL;
    if (parse_value(&j, v, 0)) {
        skip_ws(&j);
        if (j.p < j.end) fail(&j, "text after the end of the JSON value");
    }
    if (j.failed) {
        json_free(v);
        return NULL;
    }
    return v;
}

const jval *json_get(const jval *v, const char *key)
{
    if (!v || v->type != JSON_OBJECT) return NULL;
    const jval *r = NULL;
    for (int i = 0; i < v->count; i++)
        if (!strcmp(v->keys[i], key)) r = &v->items[i];
    return r;
}

const char *json_type_name(json_type t)
{
    static const char *const n[] = {"null", "true or false", "a number", "a string", "a list", "an object"};
    return t <= JSON_OBJECT ? n[t] : "?";
}
