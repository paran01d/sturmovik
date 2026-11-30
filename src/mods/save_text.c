/* Mod "save_text": a readable copy of the pilot roster. Whenever the game saves su25.cfg it also
 * writes su25.cfg.txt next to it, the text form of savetext.h (the --export-save format). The
 * binary file stays the real one, byte-compatible with the original. Was [save] text_copy = true
 * in the settings before it was a mod; that still switches it on. Never changes the game. */
#include <stdio.h>

#include "career.h"
#include "mod.h"
#include "savetext.h"

/* g_career_saved: after every successful config_save */
static void text_copy(const uint8_t *bin, const char *path)
{
    char p[1040];
    snprintf(p, sizeof p, "%s.txt", path);
    FILE *t = fopen(p, "wb");
    if (!t) return;
    save_text_write(bin, t);
    fclose(t);
}

static void enable(void) { g_career_saved = text_copy; }

const mod mod_save_text = {
    .id = "save_text",
    .name = "Readable save copy",
    .about = "every save also writes su25.cfg.txt, the pilot roster as text, next to su25.cfg",
    .kind = MOD_INTERFACE,
    .default_on = false,
    .old_section = "save",
    .old_key = "text_copy",
    .enable = enable,
};
