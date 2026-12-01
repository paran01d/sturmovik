/* Custom missions (the custom_missions mod): the JSON mission file, its checks, the .S stream the
 * mission loader builds the scene from, and the objective engine that stands in for the 8086
 * overlay. The format is docs/formats/custom-missions.md; the JSON Schema the editor uses is
 * tools/mission-editor/mission-schema.js.
 *
 * Everything the game knows about types and places comes from the player's own files: type
 * names from SU25.EXE's object type table (class display names, scenery model names), place
 * names from the campaign worlds 199N.w. */
#ifndef SU_CMISSION_H
#define SU_CMISSION_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mission.h"

#define CM_MAX_OBJECTS 256
#define CM_MAX_WAYPOINTS 16   /* records; at most 2 between TAKEOFF and LANDING per variant */
#define CM_MAX_VARIANTS 8
#define CM_MAX_GOALS 16
#define CM_MAX_TEXT 1200      /* briefing / debriefing characters (the game's buffer is 0x578) */
#define CM_NAME 40

enum { CM_SUCCESS, CM_PARTIAL, CM_FAILURE };

/* a position: x/z in world units (1 unit ~ 1 ft; +x east, +z north), a world location's name, the
 * player's start (its air base), or another object, each plus an offset dx/dz; alt above ground */
typedef enum { CM_POS_XZ, CM_POS_LOCATION, CM_POS_START, CM_POS_OBJECT, CM_POS_RANDOM_AIRBASE, CM_POS_AIRBASE } cm_pos_kind;
typedef struct {
    cm_pos_kind kind;
    int32_t x, z;            /* CM_POS_XZ: the position; others: the offset */
    int32_t alt;
    char ref[CM_NAME];       /* location / object id / air base name */
    int line;
} cm_pos;

typedef struct {
    char id[CM_NAME];
    char type_name[CM_NAME];
    int type;                /* EXE object type (cm_check) */
    cm_pos pos;
    int heading;             /* 1/8 degree */
    bool target, friendly;
    char group[CM_NAME];
    int min_tier;            /* 0, 1 (attr 0x82) or 3 (attr 0x83) */
    int slot;                /* -1 or 0..4 (attr 0x86) */
    unsigned variants;       /* bit v: exists in variant v (0 = in all) */
    int line;
    /* filled by the compiler */
    int script_goal;         /* protect goal whose pickup this helicopter flies (-1) */
} cm_object;

typedef struct {
    char name[16];
    cm_pos pos;
    unsigned variants;
    int line;
} cm_waypoint;

typedef enum { CM_GOAL_DESTROY, CM_GOAL_PHOTOGRAPH, CM_GOAL_PROTECT, CM_GOAL_LAND } cm_goal_type;
typedef struct {
    cm_goal_type type;
    char what[CM_NAME];      /* destroy: group or "all"; photograph / protect: object id or group */
    int count, partial;      /* destroy: kills for success (0 = all there are) / for partial (0 = none) */
    int photos;              /* photograph: camera shots of the locked target needed */
    bool intact;             /* photograph: the target must not be destroyed */
    bool required;           /* failing it fails the mission (default: protect only) */
    /* protect with a pickup: helicopter `by` flies to waypoint `at`, lands, waits, flies home */
    bool pickup;
    char by[CM_NAME], at[16];
    int wait;                /* seconds on the ground */
    char msg[3][96];         /* approaching, leaving, home */
    int line;
} cm_goal;

typedef struct {
    char path[512];
    char title[48];          /* in-game title (0x87) */
    char menu[45];           /* the list's text */
    int year;                /* 0..2 = 1991..1993 */
    int variants;            /* random variants (0x84 n), 0 = none */
    cm_pos start, landing;   /* RANDOM_AIRBASE / AIRBASE; landing also START or a waypoint (ref) */
    bool landing_is_wp;
    bool populate;           /* 0x85: the world's random objects (default true) */
    cm_object obj[CM_MAX_OBJECTS];
    int nobj;
    cm_waypoint wp[CM_MAX_WAYPOINTS];
    int nwp;
    cm_goal goal[CM_MAX_GOALS];
    int ngoal;
    char *briefing[CM_MAX_VARIANTS];         /* one text, or one per variant */
    int nbriefing;
    char *debrief[CM_MAX_VARIANTS][3];       /* [variant][success, partial, failure] */
    int ndebrief;
} cmission;

/* the place tables of a campaign world (from 199N.w) */
typedef struct {
    int n;
    struct { uint8_t type, name; int32_t x, z; } *loc; /* world units */
    char **names;
    int nnames;
    void *file;               /* the wfile it came from */
} cm_world;

/* Read a mission file. false with a one-line reason in err ("line 12: objects[3].type: ...").
 * The checks that need the game's files are cm_check's. */
bool cm_load(const char *path, cmission *m, char *err, size_t errn);
bool cm_parse(const char *text, size_t len, cmission *m, char *err, size_t errn);
void cm_free(cmission *m);
/* against the player's game: type names (SU25.EXE) and place names (the year's world) */
bool cm_check(cmission *m, char *err, size_t errn);

/* type names from SU25.EXE: the number of placeable types, and each one's name, type byte and
 * kind ("aircraft", "helicopter", "vehicle", "building", "scenery") and side (enemy / friendly) */
int cm_types(void);
const char *cm_type_name(int i, int *type, const char **kind, bool *enemy);
int cm_type_by_name(const char *name);

/* the world tables of year 0..2 (cached; NULL if the world cannot be read) */
const cm_world *cm_world_get(int year);

/* Build the mission's .S stream for the loader (load_scenario_file), at the time the loader asks
 * for it: the world is loaded (g_mis), so places resolve against it; named start/landing air
 * bases and named places are marked used as position mode 2 marks its picks. */
uint8_t *cm_compile(cmission *m, bool explore, size_t *len);
/* explore mode: the flag FREE.S has (0x8a: no score, the player takes no hits) in the stream.
 * A mission of nothing but the world of year 0..2 (explore YEAR): */
void cm_blank(cmission *m, int year);
/* the number of objects the loader made before the mission file (when it asks for the file) */
void cm_engine_base(int nobj_before);
/* after the load: the objective engine for this mission (the overlay's four entries) */
const mission_code *cm_engine_start(cmission *m);

#endif
