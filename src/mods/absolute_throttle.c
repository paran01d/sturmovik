/* Mod "absolute_throttle": throttle = absolute in [gamepad] / [joystick]. The throttle axis (a
 * trigger, a stick axis, a flight stick's lever) sets the throttle directly: when it moves to
 * another 5 % mark the game sends the 6 / ` presses that take the throttle there (game.c
 * throttle_absolute), so the flight model sees exactly what the keys would do. The original has
 * keys only; stepping the throttle from a controller (throttle = step, the default) is input
 * plumbing and stays in the core. Off, throttle = absolute reads as step, with a note. */
#include "controls.h"
#include "mod.h"

static void enable(void) { controls_allow_absolute_throttle(true); }

const mod mod_absolute_throttle = {
    .id = "absolute_throttle",
    .name = "Absolute throttle",
    .about = "throttle = absolute in [gamepad] / [joystick]: the throttle axis sets the throttle at once instead of stepping it",
    .kind = MOD_GAMEPLAY,
    .default_on = false,
    .enable = enable,
};
