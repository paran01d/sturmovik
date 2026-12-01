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
/* --validate-mission FILE: check it and print "FILE: ok ..." or "FILE: reason"; with_game: the
 * game's files are open (type and place names are checked too). Returns the exit code. */
int custom_missions_validate(const char *path, bool with_game);

#endif
