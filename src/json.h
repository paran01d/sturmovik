/* A small JSON reader (RFC 8259) for the files players write: custom missions
 * (docs/formats/custom-missions.md). The whole text becomes a tree of jval; every value keeps
 * the line and column it started at, so messages can point at it. Numbers are doubles (parsed
 * here, without strtod), strings are UTF-8 with the escapes decoded. No writer: the few files
 * the game writes are printed with fprintf. */
#ifndef SU_JSON_H
#define SU_JSON_H
#include <stdbool.h>
#include <stddef.h>

typedef enum { JSON_NULL, JSON_BOOL, JSON_NUMBER, JSON_STRING, JSON_ARRAY, JSON_OBJECT } json_type;

typedef struct jval {
    json_type type;
    int line, col;       /* where the value starts (1-based) */
    bool b;              /* JSON_BOOL */
    double n;            /* JSON_NUMBER */
    char *s;             /* JSON_STRING (NUL-terminated UTF-8; may contain no NUL) */
    int count;           /* JSON_ARRAY / JSON_OBJECT: number of items */
    struct jval *items;  /* the items (arrays and objects) */
    char **keys;         /* JSON_OBJECT: the key of each item */
} jval;

/* Parse text (len bytes). NULL on an error, with "line L, column C: what" in err. */
jval *json_parse(const char *text, size_t len, char *err, size_t errn);
void json_free(jval *v);

/* object member by key (NULL if v is not an object or has no such key; the last one wins) */
const jval *json_get(const jval *v, const char *key);
/* JSON type name for messages: "a string", "an object" ... */
const char *json_type_name(json_type t);

#endif
