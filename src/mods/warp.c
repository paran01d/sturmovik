/* Mod "warp": J flies you to the current waypoint (the one z / Z select, the HUD's "<|>" arrow)
 * and hands control back 1 km short of it, level, at the height you had, pointing at it, so you
 * can make your run. It is an autopilot run fast, not a teleport: the game's world goes on for the
 * whole leg (game_warp in game.c) - the clock, the AI's movements and scripts, radars and
 * intercepts, missiles, damage and the fuel the engine burns at your throttle - only nothing is
 * drawn. So a convoy has moved on and an escort's helicopter flies its route while you travel,
 * and the threats on the way still get their shot: a missile fired at you or a hit stops the warp
 * where it happened. Airborne only. Scoring is unchanged (the leg is flown, just not by you).
 * Dropping out of warp shows a flash and star streaks rushing past that shrink to a stop over
 * about a second of frames (drawn only: its own random numbers, never the game's). */
#include <math.h>
#include <stdio.h>

#include "gfx.h"
#include "hud.h"
#include "mod.h"

enum { KEY_WARP = 'j' };
enum { STOP_SHORT = 3281 << 8 }; /* 1 km before the waypoint (a unit is a foot; raw = unit << 8) */

static const controls_action k_actions[] = {
    {"warp", KEY_WARP, {'J'}, "J", "", "", "warp: autopilot to 1 km short of the current waypoint"},
};

/* ---- the drop-out-of-warp effect: frames left, and the streaks (angle, start radius) ---- */
enum { FX_FRAMES = 40, NSTARS = 72 };
static int s_fx;
static struct { double c, s, r0; uint8_t col; } s_star[NSTARS];

static void fx_start(void)
{
    static uint32_t seed = 0x5eed;
    for (int i = 0; i < NSTARS; i++) {
        seed = seed * 1103515245u + 12345u;
        double a = (seed >> 8 & 0xffff) * (2 * M_PI / 65536);
        seed = seed * 1103515245u + 12345u;
        s_star[i].c = cos(a), s_star[i].s = sin(a);
        s_star[i].r0 = 4 + (seed >> 8) % 60;
        s_star[i].col = (seed >> 20) % 3 ? 15 : 11; /* white, some light cyan */
    }
    s_fx = FX_FRAMES;
}

static void plot(game_t *g, int x, int y, int bottom, uint8_t col)
{
    const int16_t *v = g->viewport;
    if (x < v[0] || x >= v[0] + v[2] || y < v[1] || y > bottom) return;
    g->fb->pixels[y * SCREEN_W + x] = col;
}

static void frame_draw(game_t *g)
{
    if (s_fx <= 0) return;
    const int16_t *v = g->viewport;
    int bottom = v[1] + v[3] - 1;
    if (g->draw_cockpit && bottom > 130) bottom = 130; /* the panel below is drawn incrementally */
    int age = FX_FRAMES - s_fx--;
    if (age == 0) { /* the flash */
        gfx_set_clip(v[0], v[1], v[2], bottom - v[1] + 1);
        gfx_fill_rect(v[0], v[1], v[2], bottom - v[1] + 1, 15, PATTERN_SOLID);
        gfx_reset_clip();
    }
    double p = (double)age / FX_FRAMES, slow = (1 - p) * (1 - p);
    double cx = v[0] + v[2] / 2.0, cy = v[1] + v[3] / 2.0;
    int n = (int)(NSTARS * (1 - 0.7 * p)); /* thinning out as they slow to stars */
    for (int i = 0; i < n; i++) { /* streaks rushing outwards, shrinking to dots */
        double r = s_star[i].r0 * (1 + 1.5 * p), len = 1 + 130 * slow;
        for (double t = 0; t <= len; t += 0.7) {
            double d = r + t;
            plot(g, (int)(cx + d * s_star[i].c), (int)(cy + d * s_star[i].s * 0.83), bottom,
                 t >= len * 0.6 ? s_star[i].col : 9);
        }
    }
}

static bool key(game_t *g, int code)
{
    if (code != KEY_WARP && code != 'J') return false;
    int w = g_mis.cur_waypoint;
    if (w < 0 || w >= g_mis.nwaypoints || w >= MIS_WAYPOINTS) return true;
    uint32_t ticks;
    warp_result r = game_warp(g, g_mis.wp[w][0], g_mis.wp[w][2], STOP_SHORT, &ticks);
    static const char *const why[] = {
        [WARP_ARRIVED] = "WARP: 1 KM TO WAYPOINT", [WARP_THERE] = "WARP: ALREADY THERE",
        [WARP_NOT_FLYING] = "WARP: AIRBORNE ONLY", [WARP_MISSILE] = "WARP STOPPED: MISSILE",
        [WARP_HIT] = "WARP STOPPED: HIT", [WARP_DOWN] = "WARP STOPPED",
        [WARP_FUEL] = "WARP STOPPED: FUEL", [WARP_TIMEOUT] = "WARP STOPPED: TOO SLOW",
    };
    hud_message(why[r], 4);
    if (ticks) fx_start();
    double dx = ((double)g_mis.wp[w][0] - g->player->x) / 256, dz = ((double)g_mis.wp[w][2] - g->player->z) / 256;
    fprintf(stderr, "warp: to waypoint %d '%s': %s after %u.%02us of game time, %.0f ft to go\n", w, g_mis.wp_name[w],
            why[r], ticks >> 8, (ticks & 0xff) * 100 / 256, sqrt(dx * dx + dz * dz));
    return true;
}

const mod mod_warp = {
    .id = "warp",
    .name = "Warp to waypoint",
    .about = "J: autopilot to 1 km short of the current waypoint, the world running for the time it takes (threats stop it)",
    .kind = MOD_GAMEPLAY,
    .default_on = false,
    .actions = k_actions,
    .nactions = 1,
    .key = key,
    .frame_draw = frame_draw,
};
