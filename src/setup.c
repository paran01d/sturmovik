#include "setup.h"

#include <stdio.h>
#include <string.h>

#include "gfx.h"
#include "input.h"
#include "mod.h"
#include "settings.h"

enum { BG = 0, TITLE = 0x0c, TEXT = 0x0f, DIM = 0x07, SEL = 0x01, HOT = 0x0e, ON = 0x0a, INFO = 0x0b,
       TOP = 24, ROW_H = 10, SHOWN = 13, LEFT = 16, WIDE = 288, MAXMODS = 64 };

static int g_n;               /* mods */
static bool g_val[MAXMODS + 1]; /* the mods, then "show this at startup" */
static bool g_was[MAXMODS + 1];
static int g_sel, g_first;
static char g_note[96];

/* rows: play, the mods, show at startup, original, defaults */
static int rows(void) { return g_n + 4; }
static bool is_toggle(int r) { return r >= 1 && r <= g_n + 1; }

static void about(int r, char *a, size_t n)
{
    if (r == 0) snprintf(a, n, "Save these choices and start the game.");
    else if (r <= g_n) snprintf(a, n, "%s%s", mods_locked(r - 1) ? "Locked: set on the command line. " : "", mods_at(r - 1)->about);
    else if (r == g_n + 1) snprintf(a, n, "Off: open this screen with --setup.");
    else if (r == g_n + 2) snprintf(a, n, "Turn every mod off: the 1990 game.");
    else snprintf(a, n, "Put every mod back to its default.");
}

/* text cut into lines of at most w pixels */
static void wrapped(int x, int y, int w, int lines, const char *s)
{
    char line[96];
    while (*s && lines-- > 0) {
        size_t n = 0, fit = 0;
        while (s[n] && n < sizeof line - 1) {
            line[n] = s[n], line[n + 1] = 0;
            if (gfx_text_w(line) > w) break;
            n++;
            if (!s[n] || s[n] == ' ') fit = n;
        }
        if (!fit) fit = n ? n : 1;
        snprintf(line, sizeof line, "%.*s", (int)fit, s);
        gfx_text(x, y, line);
        y += 9;
        s += fit;
        while (*s == ' ') s++;
    }
}

static void pointer(framebuffer *fb, int x, int y)
{
    static const char *const k[] = {"#", "##", "#.#", "#..#", "#...#", "#....#", "#..###", "#.#", "##"};
    for (int j = 0; j < 9; j++)
        for (int i = 0; k[j][i]; i++)
            if (x + i >= 0 && x + i < SCREEN_W && y + j >= 0 && y + j < SCREEN_H)
                fb->pixels[(y + j) * SCREEN_W + x + i] = k[j][i] == '#' ? 0 : TEXT;
}

static void draw(framebuffer *fb)
{
    gfx_reset_clip();
    gfx_fill_rect(0, 0, SCREEN_W, SCREEN_H, BG, PATTERN_SOLID);
    g_text_fg = TITLE;
    gfx_text_centered("STURMOVIK SETUP", 0, SCREEN_W, 8);
    if (g_sel < g_first) g_first = g_sel;
    if (g_sel >= g_first + SHOWN) g_first = g_sel - SHOWN + 1;
    for (int i = 0; i < SHOWN && g_first + i < rows(); i++) {
        int r = g_first + i, y = TOP + i * ROW_H;
        bool lock = r >= 1 && r <= g_n && mods_locked(r - 1);
        if (r == g_sel) gfx_fill_rect(LEFT, y, WIDE, ROW_H, SEL, PATTERN_SOLID);
        g_text_fg = r == g_sel ? HOT : lock ? DIM : TEXT;
        gfx_text(LEFT + 4, y + 1, r == 0 ? "Play" : r <= g_n ? mods_at(r - 1)->name : r == g_n + 1 ? "Show this at startup"
                                : r == g_n + 2 ? "Original game" : "Default mods");
        if (is_toggle(r)) {
            g_text_fg = g_val[r - 1] ? ON : DIM;
            gfx_text(LEFT + WIDE - 24, y + 1, g_val[r - 1] ? "ON" : "OFF");
            if (lock) gfx_text(LEFT + WIDE - 70, y + 1, "locked");
        }
    }
    g_text_fg = DIM;
    if (g_first > 0) gfx_text(LEFT + WIDE + 2, TOP, "^");
    if (g_first + SHOWN < rows()) gfx_text(LEFT + WIDE + 2, TOP + (SHOWN - 1) * ROW_H, "v");
    char a[256];
    about(g_sel, a, sizeof a);
    g_text_fg = g_note[0] ? TITLE : INFO;
    wrapped(LEFT, 159, WIDE, 3, g_note[0] ? g_note : a);
    g_text_fg = DIM;
    gfx_text_centered("Up/Down  move     Enter  choose     Esc  quit", 0, SCREEN_W, 189);
    (void)fb;
}

static void act(int r)
{
    g_note[0] = 0;
    if (r >= 1 && r <= g_n && mods_locked(r - 1)) return;
    if (is_toggle(r)) g_val[r - 1] = !g_val[r - 1];
    if (r >= g_n + 2)
        for (int i = 0; i < g_n; i++)
            if (!mods_locked(i)) g_val[i] = r == g_n + 3 && mods_at(i)->default_on;
}

/* only what was changed is written */
static bool save(void)
{
    bool ok = true;
    for (int i = 0; i <= g_n; i++) {
        if (g_val[i] == g_was[i] || (i < g_n && mods_locked(i))) continue;
        const char *v = g_val[i] ? "on" : "off";
        ok &= i < g_n ? settings_store("mods", mods_at(i)->id, v) : settings_store("setup", "show_at_startup", v);
    }
    return ok;
}

/* waits for a key (0 = only the mouse moved); *click: the row clicked, else -1 */
static int wait(framebuffer *fb, int *click)
{
    *click = -1;
    if (!input_interactive()) return input_wait_key();
    static framebuffer view;
    int lx = -1, ly = -1;
    plat_mouse_state(&lx, &ly, NULL);
    for (;;) {
        int k, x, y, clicks = 0;
        bool own = plat_mouse_state(&x, &y, &clicks);
        int r = x >= LEFT && x < LEFT + WIDE && y >= TOP && y < TOP + SHOWN * ROW_H ? g_first + (y - TOP) / ROW_H : -1;
        if (r >= rows()) r = -1;
        if (clicks && r >= 0) {
            g_sel = r, *click = r;
            return 0;
        }
        /* (not where the pointer first shows up: only when it is moved) */
        if (lx >= 0 && (x != lx || y != ly) && r >= 0 && r != g_sel) {
            g_sel = r;
            return 0;
        }
        lx = x, ly = y;
        view = *fb;
        if (own) pointer(&view, x, y);
        plat_present(&view);
        if (!plat_poll_dos(&k)) return KEY_ESC;
        if (k) return k;
        plat_delay(10);
    }
}

bool setup_run(framebuffer *fb)
{
    gfx_bind(fb);
    if (!gfx_fonts_load()) return true;
    g_n = mods_count() < MAXMODS ? mods_count() : MAXMODS;
    for (int i = 0; i < g_n; i++) g_val[i] = mods_resolve(i);
    g_val[g_n] = settings_bool("setup", "show_at_startup", false);
    memcpy(g_was, g_val, sizeof g_was);
    g_sel = g_first = 0;
    g_note[0] = 0;
    bool tried = false;
    for (;;) {
        int click, go = -1;
        draw(fb);
        int k = wait(fb, &click);
        if (k == KEY_ESC || k == KEY_CTRL_C) return false;
        if (k) g_note[0] = 0;
        if (k == KEY_UP) g_sel = (g_sel + rows() - 1) % rows();
        else if (k == KEY_DOWN) g_sel = (g_sel + 1) % rows();
        else if (k == KEY_HOME) g_sel = 0;
        else if (k == KEY_END) g_sel = rows() - 1;
        else if (k == KEY_ENTER || k == ' ') go = g_sel;
        else if ((k == KEY_LEFT || k == KEY_RIGHT) && is_toggle(g_sel)) go = g_sel;
        if (click >= 0) go = click;
        if (go == 0) {
            if (save() || tried) return true;
            tried = true; /* the choices still hold for this run */
            snprintf(g_note, sizeof g_note, "Could not save the settings file. Choose Play again to play anyway.");
        } else if (go > 0) {
            act(go);
        }
    }
}
