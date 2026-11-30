/* Cinematic fly-by view (port addition, Shift+F7): a camera on a landmark ahead of the plane (the
 * control tower, a hangar, a house, a SAM site...) that turns to follow it as it flies past, then
 * cuts to the next landmark ahead. It grows out of the original's tracking view (F6), which puts
 * one fixed camera 2500 units ahead; with no landmark in reach it falls back to that spot. */
#ifndef SU_CINEMATIC_H
#define SU_CINEMATIC_H
#include <stdbool.h>

#include "render.h"

/* start the view: picks the first landmark ahead of `subject` */
void cine_start(const rworld *w, const robj *subject);
/* every frame: moves the camera with its landmark (vehicles move) and cuts to the next one once
 * the plane has passed or is out of reach. Sets cam->x/y/z and *zoom_bias (a TV camera's zoom:
 * steps with the distance). Returns true on a cut (the caller flushes the view caches). */
bool cine_update(const rworld *w, const robj *subject, rcamera *cam, int *zoom_bias);

#endif
