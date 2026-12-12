/* The design's repeated parts: footer hints, buttons, cards, status rows, chips, the game header,
 * the centred dialog. Each tappable part registers its box with input. */
#pragma once
#include <stdint.h>

#include "catalog.h"
#include "gfx.h"

#define FOOTER_Y (SCR_H - 48)

typedef struct {
  uint32_t btn;      /* BTN_* this hint presses */
  Glyph glyph;       /* face-button glyph, or -1 with `key` */
  const char *key;   /* "L/R", "SELECT", "R": drawn as a pill */
  const char *label;
} Hint;

#define HINT(b, g, l) ((Hint){(b), (g), NULL, (l)})
#define HINT_KEY(b, k, l) ((Hint){(b), (Glyph)-1, (k), (l)})

/* The bottom bar with hints on the left and optional text on the right. */
void w_footer(const Hint *h, int n, const char *right);

typedef enum { BTN_PRIMARY, BTN_SECONDARY, BTN_DANGER_HOLD } ButtonStyle;
/* A 48 px button; returns its width. fill (0..1) is the hold progress for BTN_DANGER_HOLD. */
int w_button(float x, float y, ButtonStyle s, Glyph g, const char *label, uint32_t btn, float fill);
int w_button_w(Glyph g, const char *label);

/* A panel card */
void w_card(float x, float y, float w, float h);
/* Rounded label chip, returns its width. */
int w_chip(float x, float y, const char *label, uint32_t ink, int size, Weight wt, int pad_x, int pad_y);
/* A status row inside a card: mark, title, optional subtitle. Returns its height. */
typedef enum { MARK_OK, MARK_WARN, MARK_ERR, MARK_NEXT, MARK_TODO } Mark;
int w_status_row(float x, float y, float w, Mark m, const char *title, const char *sub);
int w_status_row_h(const char *sub); /* the height w_status_row will take */

/* The "UA" logo square */
void w_logo(float x, float y, float size);

/* Game page header: banner (or plain), icon over its edge, title. */
void w_game_header(const CatItem *it);
/* The dimmed game page behind a dialog */
void w_dialog_backdrop(const CatItem *it);
/* A 560 px dialog centred: icon (! in colour or ✓), title, wrapped text; returns the y below the text
 * for extra rows and buttons. *box_y/h out for buttons placed at the end via w_dialog_end. */
float w_dialog_begin(Glyph icon, uint32_t icon_fill, const char *title, const char *text, float extra_h);
float w_dialog_x(void);

/* A progress bar 10 px tall, frac 0..1 */
void w_bar(float x, float y, float w, float frac);
