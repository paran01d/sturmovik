/* The mission editor's web server (docs/mission-editor.md): the custom_missions mod's own, on
 * 127.0.0.1 only. Not in the classic Win98/XP build (no STURMOVIK_EDITOR_SERVER). */
#ifndef SU_CM_SERVER_H
#define SU_CM_SERVER_H
#include <stdbool.h>

typedef struct {
    const char *page_dir;     /* the copy of the editor in the config folder */
    const char *missions_dir; /* the folder the editor reads and saves */
    const char *markers;      /* explore-markers.json */
    const char *data;         /* --data, --settings (NULL: none): passed to the games it starts */
    const char *settings;
    bool headless;            /* the games it starts are headless too (tests) */
    bool open;                /* open the browser */
    int port;                 /* 0 = any free one */
} cm_server_opts;

/* serve until Ctrl+C or the page's Close button; exit code */
int cm_server_run(const cm_server_opts *o);
/* cm_export.c: year (0..2)'s map data as JSON into the file out */
bool cm_export_year(const char *out, int year, const char *missions_dir, const char *markers);

#endif
