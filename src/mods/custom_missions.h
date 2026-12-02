/* The custom_missions mod's command-line side (main.c): --missions-dir, --custom-mission,
 * --validate-mission. The mod itself is src/mods/custom_missions.c, the format cmission.h. */
#ifndef SU_CUSTOM_MISSIONS_H
#define SU_CUSTOM_MISSIONS_H
#include <stdbool.h>

/* another folder of mission files, besides <config>/missions */
void custom_missions_add_dir(const char *dir);
/* --custom-mission FILE: load and check it, then make the front end start at its briefing.
 * false (with the reason on stderr) if the file is not a mission the game can fly. */
bool custom_missions_start(const char *path);
/* --explore FILE|YEAR: free flight over that mission's map, or the year's world (1991..1993) */
bool custom_missions_explore(const char *arg);
/* --export-world YEAR [OUT]: the editor's map data of that year from the player's files (OUT: a
 * .js file for the page's <script>, else JSON; none or "-": standard output). Exit code. */
int custom_missions_export_world(const char *year, const char *out);
/* --mission-editor: the map data of the three years and a copy of the editor into
 * <config>/mission-editor, the missions folder, then the editor's web server (cm_server.h) and the
 * page in the default browser (the classic build: the page as a file). Exit code. */
typedef struct {
    bool open;            /* not --no-open */
    bool headless;        /* the games the editor starts are headless (tests) */
    int port;             /* --editor-port, 0 = any */
    const char *data, *settings; /* --data, --settings (NULL), for those games */
} custom_missions_editor_opts;
int custom_missions_editor(const custom_missions_editor_opts *o);
/* the i'th --missions-dir (NULL: none). The editor saves in the first one, if any. */
const char *custom_missions_dir(int i);
/* --validate-mission FILE: check it and print "FILE: ok ..." or "FILE: reason"; with_game: the
 * game's files are open (type and place names are checked too). Returns the exit code. */
int custom_missions_validate(const char *path, bool with_game);

#endif
