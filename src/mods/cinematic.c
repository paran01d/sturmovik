/* Mod "cinematic": the cinematic fly-by view (Shift+F7). A camera on a landmark ahead of the
 * plane (the control tower, a hangar, a house, a SAM site...) turns to follow it as it flies past,
 * then cuts to the next landmark ahead. It grows out of the original's tracking view (F6), which
 * puts one fixed camera 2500 units ahead; with no landmark in reach it falls back to that spot,
 * and higher up it hangs a camera in the air on the flight path. Never changes the simulation. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "geom.h"
#include "mod.h"
#include "model.h"

/* Landmarks worth a camera, by model name (model.h: lower case), and how much we like them.
 * Destroyed variants ("towerd") count as the same landmark. Everything else (runways, roads,
 * hills, aircraft, effects) is never picked. */
static const struct {
    const char *name;
    int weight;
} k_marks[] = {
    {"tower", 10}, {"radar", 9}, {"sickle", 9}, {"hammer", 9}, {"s60", 8}, {"s23", 8},
    {"hangar", 8}, {"factory", 7}, {"oilgas", 7}, {"oilbase", 7}, {"oil", 7}, {"bridge", 7},
    {"ship", 7}, {"barge", 6}, {"bunker", 6}, {"camp", 5}, {"hooch", 5}, {"dump", 5},
    {"t80", 4}, {"m1", 4}, {"m2", 4}, {"m113", 4}, {"bmp2", 4}, {"brdm", 4}, {"btr70", 4},
    {"truck", 4}, {"tree1", 2}, {"tree2", 2}, {"forest", 2},
};

/* distances in world units (raw >> 8; the Su-25 is about 70 long, so a unit is roughly 0.2 m);
 * the original's tracking view uses 2500 ahead */
enum {
    AHEAD_MIN = 2000, AHEAD_MAX = 12000, AHEAD_BEST = 5000, /* where a new landmark may be */
    PASSED = 1500,     /* cut once the plane is past the camera and this far from it */
    TOO_FAR = 16000,   /* ...or this far away at all (it turned away) */
    LIFT = 4,          /* camera height above the landmark's top */
    LOW = 2500,        /* landmarks only while the plane is below this (about 500 m): higher up a
                        * camera on the ground sees a speck in an empty sky */
    AIR_AHEAD = 4000, AIR_SIDE = 300, AIR_BELOW = 40, /* the airborne fly-by camera */
};

static int weight_of_name(const char *n)
{
    char base[16];
    size_t len = strlen(n);
    if (len >= sizeof base) return 0;
    for (int pass = 0; pass < 2; pass++) {
        memcpy(base, n, len + 1);
        if (pass == 1) { /* the destroyed variant: name + "d" */
            if (len < 2 || base[len - 1] != 'd') break;
            base[len - 1] = 0;
        }
        if (!strncmp(base, "house", 5) && base[5] >= '1' && base[5] <= '9' && !base[6]) return 5;
        for (size_t i = 0; i < sizeof k_marks / sizeof *k_marks; i++)
            if (!strcmp(base, k_marks[i].name)) return k_marks[i].weight;
    }
    return 0;
}

/* per descriptor: weight (0 = never) and the model's top in world units */
static struct {
    uint16_t desc;
    int8_t weight;
    int16_t top;
} g_cache[256];

static void classify(uint16_t desc, int *weight, int *top)
{
    unsigned h = (desc * 40503u) >> 8 & 255;
    for (unsigned k = 0; k < 256; k++, h = (h + 1) & 255) {
        if (g_cache[h].desc == desc) {
            *weight = g_cache[h].weight, *top = g_cache[h].top;
            return;
        }
        if (g_cache[h].desc) continue;
        model *m = model_get(desc);
        int w = m ? weight_of_name(m->name) : 0, t = 10;
        if (m) {
            const msub *s = m->sub[1].present ? &m->sub[1] : &m->sub[0];
            int hi = 0;
            for (int i = 0; i < s->nv; i++) {
                int y = s->v[i][1] < 0 ? -s->v[i][1] : s->v[i][1];
                if (y > hi) hi = y;
            }
            t = m->shift >= 0 ? hi << m->shift : hi >> -m->shift;
        }
        g_cache[h].desc = desc, g_cache[h].weight = (int8_t)w, g_cache[h].top = (int16_t)t;
        *weight = w, *top = t;
        return;
    }
    *weight = 0, *top = 10; /* table full: never happens with the game's few hundred models */
}

static struct {
    const robj *anchor;      /* NULL: the fixed fallback spot */
    int top;                 /* anchor model's top, units */
    int32_t spot[3];         /* fallback camera, raw */
    bool side;               /* the airborne camera alternates sides */
    int32_t last[3], move[3]; /* the subject's last position and its last frame's movement, raw */
    bool moving;
    const robj *recent[4];   /* last landmarks, not picked again straight away */
    int bias;                /* zoom step 1..5, -1 = choose from the distance */
} C;

static void forward(int yaw, int64_t *fx, int64_t *fz) /* per 1000 */
{
    int16_t x = 0, z = 1000;
    geom_rotate2d(yaw, &x, &z);
    *fx = x, *fz = z;
}

static void pick(const rworld *w, const robj *S)
{
    int64_t fx, fz;
    forward(S->yaw, &fx, &fz);
    const robj *best = NULL;
    int64_t best_score = 0;
    int best_top = 10;
    for (int i = 0; S->y >> 8 < LOW && i < w->npool; i++) {
        const robj *o = &w->pool[i];
        if (!o->desc || o == S || o == C.anchor) continue;
        bool recent = false;
        for (int k = 0; k < 4; k++) recent |= C.recent[k] == o;
        if (recent) continue;
        int weight, top;
        classify(o->desc, &weight, &top);
        if (weight <= 0) continue;
        int64_t dx = ((int64_t)o->x - S->x) >> 8, dz = ((int64_t)o->z - S->z) >> 8;
        int64_t along = (dx * fx + dz * fz) / 1000, lat = llabs(dx * fz - dz * fx) / 1000;
        if (along < AHEAD_MIN || along > AHEAD_MAX || lat > 300 + along / 4) continue;
        int64_t score = weight * 2000 - llabs(along - AHEAD_BEST) / 2 - lat * 2;
        if (!best || score > best_score) best = o, best_score = score, best_top = top;
    }
    if (C.anchor) {
        memmove(C.recent + 1, C.recent, 3 * sizeof C.recent[0]);
        C.recent[0] = C.anchor;
    }
    C.anchor = best;
    C.top = best_top;
    if (!best) {
        /* low: the original's tracking spot, subject + rotate2d(yaw)(100, 2500), 15 units up;
         * higher: a camera in the air ahead, off to one side and a little below the plane, so it
         * flies past with the horizon behind it */
        bool low = S->y >> 8 < LOW;
        int32_t at[3] = {S->x, S->y, S->z};
        int16_t x = 100, z = 2500;
        int64_t hm = C.moving ? (int64_t)C.move[0] * C.move[0] + (int64_t)C.move[2] * C.move[2] : 0;
        if (!low && hm > 0) { /* where the flight path leads (climbing or diving: the path, not
                               * the nose, which points higher in a climb), then to one side */
            int64_t r = 0;
            for (uint64_t bit = 1ull << 62, n = (uint64_t)hm; bit; bit >>= 2)
                if (n >= (uint64_t)r + bit) n -= (uint64_t)r + bit, r = (r >> 1) + (int64_t)bit;
                else r >>= 1;
            for (int k = 0; k < 3; k++) at[k] += (int32_t)((int64_t)C.move[k] * AIR_AHEAD * 256 / (r ? r : 1));
            x = C.side ? AIR_SIDE : -AIR_SIDE, z = 0;
            C.side = !C.side;
        } else if (!low) { /* no movement seen yet: along the nose */
            geom_add_heading(at, (int32_t)AIR_AHEAD << 8, S->pitch, S->yaw);
            x = C.side ? AIR_SIDE : -AIR_SIDE, z = 0;
            C.side = !C.side;
        }
        geom_rotate2d(S->yaw, &x, &z);
        C.spot[0] = at[0] + (int32_t)((uint32_t)(int32_t)x << 8);
        C.spot[1] = low ? 0xf00 : at[1] - (AIR_BELOW << 8);
        C.spot[2] = at[2] + (int32_t)((uint32_t)(int32_t)z << 8);
        if (C.spot[1] < 0xf00) C.spot[1] = 0xf00; /* never under the ground (a dive) */
    }
    C.bias = -1;
    if (getenv("SU_CINE_TRACE")) {
        if (best) {
            model *m = model_get(best->desc);
            fprintf(stderr, "cine: %s at %d,%d (top %d)\n", m ? m->name : "?", best->x >> 8, best->z >> 8, best_top);
        } else {
            fprintf(stderr, "cine: no landmark, a spot at %d,%d,%d\n", C.spot[0] >> 8, C.spot[1] >> 8, C.spot[2] >> 8);
        }
    }
}

static void cine_start(const rworld *w, const robj *subject)
{
    memset(&C, 0, sizeof C);
    pick(w, subject);
}

static void place(rcamera *cam)
{
    if (C.anchor) {
        cam->x = C.anchor->x;
        cam->y = C.anchor->y + (int32_t)((uint32_t)(C.top + LIFT) << 8);
        cam->z = C.anchor->z;
    } else {
        cam->x = C.spot[0], cam->y = C.spot[1], cam->z = C.spot[2];
    }
}

static int64_t dist_to(const robj *S, const rcamera *cam, int64_t *ahead)
{
    int64_t dx = ((int64_t)cam->x - S->x) >> 8, dy = ((int64_t)cam->y - S->y) >> 8,
            dz = ((int64_t)cam->z - S->z) >> 8, fx, fz;
    forward(S->yaw, &fx, &fz);
    *ahead = (dx * fx + dz * fz) / 1000;
    uint64_t d2 = (uint64_t)(dx * dx + dy * dy + dz * dz), r = 0;
    for (uint64_t bit = 1ull << 62; bit; bit >>= 2) /* integer square root */
        if (d2 >= r + bit) d2 -= r + bit, r = (r >> 1) + bit;
        else r >>= 1;
    return (int64_t)r;
}

static bool cine_update(const rworld *w, const robj *subject, rcamera *cam, int *zoom_bias)
{
    bool cut = false;
    if (C.moving || C.last[0] | C.last[1] | C.last[2]) {
        C.move[0] = subject->x - C.last[0], C.move[1] = subject->y - C.last[1], C.move[2] = subject->z - C.last[2];
        C.moving = true;
    }
    C.last[0] = subject->x, C.last[1] = subject->y, C.last[2] = subject->z;
    place(cam);
    int64_t ahead, d = dist_to(subject, cam, &ahead);
    if ((ahead < 0 && d > PASSED) || d > TOO_FAR) {
        if (getenv("SU_CINE_TRACE")) fprintf(stderr, "cine: cut, ahead %lld dist %lld\n", (long long)ahead, (long long)d);
        pick(w, subject);
        place(cam);
        d = dist_to(subject, cam, &ahead);
        cut = true;
    }
    /* zoom like a TV camera: one step (twice the focal length) per doubling of the distance,
     * with some slack so it doesn't flicker at a boundary */
    static const int64_t edge[5] = {0, 2000, 4000, 8000, 16000}; /* between step b and b + 1 */
    int want = d < edge[1] ? 1 : d < edge[2] ? 2 : d < edge[3] ? 3 : d < edge[4] ? 4 : 5;
    if (C.bias < 0) C.bias = want;
    else if (want > C.bias && d > edge[C.bias] * 115 / 100) C.bias++, cut = true;
    else if (want < C.bias && d < edge[C.bias - 1] * 87 / 100) C.bias--, cut = true;
    *zoom_bias = C.bias;
    return cut;
}

/* ---- the mod --------------------------------------------------------------------------- */
enum { KEY_CINEMATIC = 0x4102 }; /* Shift+F7 as the keyboard sends it: unused by the original */

static const controls_action k_actions[] = {
    {"view_cinematic", KEY_CINEMATIC, {0}, "Shift+F7", "", "", "cinematic fly-by"},
};

extern const mod mod_cinematic;

static bool key(game_t *g, int code)
{
    if (code != KEY_CINEMATIC) return false;
    game_mod_view(g, &mod_cinematic);
    return true;
}

static void view_start(game_t *g) { cine_start(&g->world, g->subject); }

static bool view_camera(game_t *g, rcamera *c, int *yaw, int *pitch, int *roll, int *zoom_bias)
{
    const robj *S = g->subject;
    bool cut = cine_update(&g->world, S, c, zoom_bias);
    int32_t to[3] = {S->x, S->y, S->z}, from[3] = {c->x, c->y, c->z}; /* aimed like F6's camera */
    int16_t h, p;
    geom_heading_pitch(to, from, &h, &p);
    *yaw = h, *pitch = p, *roll = 0;
    return cut;
}

const mod mod_cinematic = {
    .id = "cinematic",
    .name = "Cinematic fly-by view",
    .about = "Shift+F7: a camera on landmarks ahead follows the plane as it flies past",
    .kind = MOD_VIEW,
    .default_on = false,
    .actions = k_actions,
    .nactions = 1,
    .key = key,
    .view_start = view_start,
    .view_camera = view_camera,
};
