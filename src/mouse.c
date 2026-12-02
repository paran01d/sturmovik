#include "mouse.h"

#include <stdlib.h>
#include <string.h>

enum { MAXP = 0xdd, MID = 0x6e };

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void mouse_stick_init(mouse_stick *m, int hires)
{
    memset(m, 0, sizeof *m);
    m->px = m->py = MID;
    m->hires = hires;
}

void mouse_stick_set(mouse_stick *m, int x, int y)
{
    m->px = clampi(MID + x, 0, MAXP), m->py = clampi(MID + y, 0, MAXP);
    m->rx = m->ry = 0;
}

void mouse_stick_move(mouse_stick *m, int dx, int dy, int ms)
{
    /* fn 0fh: mickeys per 8 pixels, 8 / 12 (hi-res 16 / 24); fn 13h: above the second one * 8
     * mickeys a second (96 / 192) the driver doubles the movement */
    int kx = m->hires ? 16 : 8, ky = m->hires ? 24 : 12, limit = ky * 8;
    dx = clampi(dx, -10000, 10000), dy = clampi(dy, -10000, 10000);
    int d = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
    if (ms > 0 && d * 1000 > limit * ms) dx *= 2, dy *= 2;
    m->rx += dx * 8, m->ry += dy * 8;
    int x = m->px + m->rx / kx, y = m->py + m->ry / ky;
    m->rx %= kx, m->ry %= ky;
    m->px = clampi(x, 0, MAXP), m->py = clampi(y, 0, MAXP);
}

void mouse_stick_press(mouse_stick *m, int left, int right)
{
    /* (the original's bytes wrap at 256 presses; no one gets there) */
    m->press[0] = (uint8_t)(m->press[0] + left), m->press[1] = (uint8_t)(m->press[1] + right);
}

int mouse_stick_key(mouse_stick *m)
{
    if (m->press[0]) return m->press[0]--, 0x20;
    if (m->press[1]) return m->press[1]--, 0x0d;
    return 0;
}

int mouse_stick_x(const mouse_stick *m) { return m->px - MID; }
int mouse_stick_y(const mouse_stick *m) { return m->py - MID; }
