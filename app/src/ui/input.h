/* Buttons and touch, read once a frame. Screens ask "was X pressed", "is X held, for how long", and
 * register the boxes that react to a tap; a tap on a box counts as pressing its button. */
#pragma once
#include <stdint.h>

/* SceCtrl button bits */
#define BTN_SELECT 0x00000001
#define BTN_START 0x00000008
#define BTN_UP 0x00000010
#define BTN_RIGHT 0x00000020
#define BTN_DOWN 0x00000040
#define BTN_LEFT 0x00000080
#define BTN_L 0x00000100
#define BTN_R 0x00000200
#define BTN_TRIANGLE 0x00001000
#define BTN_CIRCLE 0x00002000
#define BTN_CROSS 0x00004000
#define BTN_SQUARE 0x00008000

void input_init(void);
void input_poll(void); /* once a frame, before drawing */

int input_pressed(uint32_t btn);  /* went down this frame, or a tap on a box bound to it */
int input_repeat(uint32_t btn);   /* pressed, then again every 80 ms after 350 ms held (D-pad) */
int input_held(uint32_t btn);     /* down now (by button or by a finger on its box) */
uint32_t input_held_ms(uint32_t btn); /* how long it has been down, 0 if not */
int input_any_pressed(void);

/* A box that a tap presses `btn` for, valid for this frame (the screen draws and registers it every
 * frame). id distinguishes list rows: input_tapped_id() returns the row's id after a tap. */
void input_box(int x, int y, int w, int h, uint32_t btn, int id);
int input_tapped_id(void); /* -1 if none */
void input_clear_boxes(void); /* a dialog opens over what was drawn so far: only its own boxes react */
void input_swallow(void);     /* the system keyboard is up: ignore this frame's buttons and the finger now down */
/* Touch drag this frame in pixels (for scrolling lists), 0 when not dragging. */
int input_drag_dy(void);
