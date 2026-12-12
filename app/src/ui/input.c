#include "input.h"

#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/touch.h>
#include <stdlib.h>
#include <string.h>

#define MAX_BOXES 64
#define TAP_SLOP 12 /* px a finger may move and still tap */

typedef struct {
  int x, y, w, h, id;
  uint32_t btn;
} Box;

static Box boxes[MAX_BOXES], last_boxes[MAX_BOXES];
static int nboxes, nlast;

static uint32_t now_btn, prev_btn, pressed_btn, tap_btn, touch_held_btn;
static int tapped_id = -1, drag_dy;
static uint64_t down_since[32], repeat_at[32];

/* touch state */
static int touching, start_x, start_y, last_y, moved;

static uint64_t now_ms(void) { return sceKernelGetProcessTimeWide() / 1000; }

void input_init(void) {
  sceCtrlSetSamplingMode(SCE_CTRL_MODE_DIGITAL);
  sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
}

static const Box *box_at(int x, int y) {
  for (int i = nlast - 1; i >= 0; i--) /* the last drawn is on top */
    if (x >= last_boxes[i].x && x < last_boxes[i].x + last_boxes[i].w && y >= last_boxes[i].y && y < last_boxes[i].y + last_boxes[i].h)
      return &last_boxes[i];
  return NULL;
}

static void poll_touch(void) {
  SceTouchData t;
  memset(&t, 0, sizeof t);
  tap_btn = 0, tapped_id = -1, drag_dy = 0, touch_held_btn = 0;
  if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &t, 1) < 0) return;
  if (t.reportNum > 0) {
    /* the panel reports 1920x1088 */
    int x = t.report[0].x / 2, y = t.report[0].y / 2;
    if (!touching) touching = 1, start_x = x, start_y = y, last_y = y, moved = 0;
    if (abs(x - start_x) > TAP_SLOP || abs(y - start_y) > TAP_SLOP) moved = 1;
    if (moved) drag_dy = y - last_y;
    last_y = y;
    const Box *b = moved ? NULL : box_at(start_x, start_y);
    if (b) touch_held_btn = b->btn;
  } else if (touching) {
    touching = 0;
    const Box *b = moved ? NULL : box_at(start_x, start_y);
    if (b) tap_btn = b->btn, tapped_id = b->id;
  }
}

void input_poll(void) {
  SceCtrlData pad;
  memset(&pad, 0, sizeof pad);
  sceCtrlPeekBufferPositive(0, &pad, 1);
  memcpy(last_boxes, boxes, sizeof(Box) * (size_t)nboxes);
  nlast = nboxes, nboxes = 0;
  poll_touch();
  prev_btn = now_btn;
  now_btn = pad.buttons | touch_held_btn;
  pressed_btn = (now_btn & ~prev_btn) | tap_btn;
  /* a finger held on a box presses its button at touch-down too, so hold-to-confirm works by touch;
   * a quick tap is reported on release instead (tap_btn), not twice */
  if (touch_held_btn) pressed_btn &= ~touch_held_btn;
  uint64_t t = now_ms();
  for (int i = 0; i < 32; i++) {
    uint32_t bit = 1u << i;
    if ((now_btn & bit) && !(prev_btn & bit)) down_since[i] = t, repeat_at[i] = t + 350;
    if (!(now_btn & bit)) down_since[i] = 0;
  }
}

int input_pressed(uint32_t btn) { return (pressed_btn & btn) != 0; }

int input_repeat(uint32_t btn) {
  if (input_pressed(btn)) return 1;
  uint64_t t = now_ms();
  for (int i = 0; i < 32; i++)
    if ((btn & (1u << i)) && (now_btn & (1u << i)) && down_since[i] && t >= repeat_at[i]) {
      repeat_at[i] = t + 80;
      return 1;
    }
  return 0;
}

int input_held(uint32_t btn) { return (now_btn & btn) != 0; }

uint32_t input_held_ms(uint32_t btn) {
  uint64_t t = now_ms(), best = 0;
  for (int i = 0; i < 32; i++)
    if ((btn & (1u << i)) && (now_btn & (1u << i)) && down_since[i] && t - down_since[i] > best) best = t - down_since[i];
  return (uint32_t)best;
}

int input_any_pressed(void) { return pressed_btn != 0; }

void input_box(int x, int y, int w, int h, uint32_t btn, int id) {
  if (nboxes < MAX_BOXES) boxes[nboxes++] = (Box){x, y, w, h, id, btn};
}

void input_clear_boxes(void) { nboxes = 0; }

void input_swallow(void) {
  pressed_btn = tap_btn = 0, tapped_id = -1, drag_dy = 0;
  moved = 1; /* its release is not a tap */
}

int input_tapped_id(void) { return tapped_id; }
int input_drag_dy(void) { return drag_dy; }
