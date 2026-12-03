/* The setup screen (port addition, not in the original): the mods on and off, before the game
 * starts. Shown with --setup, or at every start with [setup] show_at_startup = on. */
#ifndef SU_SETUP_H
#define SU_SETUP_H
#include <stdbool.h>

#include "platform.h"

/* Runs before mods_init, with the window open and input_init done. True: play (the choices are in
 * settings() and saved); false: closed without saving. */
bool setup_run(framebuffer *fb);

#endif
