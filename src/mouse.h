/* The mouse as the flight stick (mouse_init 3926:0006, mouse_recenter 012c, mouse_event_cb 0162).
 * The original hands the mouse to the DOS driver (INT 33h): a pointer in 0..221 x 0..221, the stick
 * being the pointer - 110. This is the driver's part: movement counts ("mickeys") -> pointer. */
#ifndef SU_MOUSE_H
#define SU_MOUSE_H
#include <stdint.h>

typedef struct {
    int px, py;    /* pointer, 0..221 */
    int rx, ry;    /* counts * 8 not yet worth a whole step */
    int hires;     /* device 4: half the sensitivity */
    uint8_t press[2]; /* DS:0104 / 0105: left / right presses not yet taken */
} mouse_stick;

void mouse_stick_init(mouse_stick *m, int hires);            /* centred, no presses (2ea2:0a51) */
void mouse_stick_set(mouse_stick *m, int x, int y);          /* INT 33h fn 4: pointer = 110 + x, 110 + y */
void mouse_stick_move(mouse_stick *m, int dx, int dy, int ms); /* dx, dy counts over ms milliseconds */
void mouse_stick_press(mouse_stick *m, int left, int right);
int mouse_stick_key(mouse_stick *m);                         /* 0x20, 0x0d or 0 (1068:041a) */
int mouse_stick_x(const mouse_stick *m);
int mouse_stick_y(const mouse_stick *m);

#endif
