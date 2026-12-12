#include "widgets.h"

#include <string.h>

#include "images.h"
#include "input.h"
#include "view.h"

void w_footer(const Hint *h, int n, const char *right) {
  gfx_rect(0, FOOTER_Y, SCR_W, 48, C_PANEL);
  gfx_rect(0, FOOTER_Y, SCR_W, 1, C_LINE);
  float x = 18;
  for (int i = 0; i < n; i++) {
    float x0 = x;
    x += 10;
    if (h[i].key) x += gfx_key_pill(x, FOOTER_Y + 13, h[i].key, C_MUTED, C_TEXT);
    else {
      gfx_button_icon(h[i].glyph, x, FOOTER_Y + 13, C_MUTED, C_TEXT);
      x += 22;
    }
    x += 8;
    x += gfx_text(x, FOOTER_Y + 14, W_SEMI, 14, C_TEXT, h[i].label);
    x += 10;
    input_box((int)x0, FOOTER_Y + 2, (int)(x - x0), 44, h[i].btn, -1);
    x += 6;
  }
  if (right) gfx_text_r(SCR_W - 18, FOOTER_Y + 15, W_REG, 13, C_MUTED, right);
}

int w_button_w(Glyph g, const char *label) {
  (void)g;
  return 22 + 22 + 10 + gfx_text_w(W_BOLD, 15, label) + 22;
}

int w_button(float x, float y, ButtonStyle s, Glyph g, const char *label, uint32_t btn, float fill) {
  int w = w_button_w(g, label);
  uint32_t bg = s == BTN_PRIMARY ? C_ACCENT : s == BTN_SECONDARY ? C_RAISED : C_DANGER_DARK;
  gfx_rrect(x, y, w, 48, 12, bg);
  if (s == BTN_DANGER_HOLD && fill > 0) {
    gfx_clip((int)x, (int)y, (int)(w * (fill > 1 ? 1 : fill)), 48);
    gfx_rrect(x, y, w, 48, 12, C_DANGER);
    gfx_noclip();
  }
  uint32_t ink = s == BTN_SECONDARY ? C_TEXT : C_WHITE, ring = s == BTN_SECONDARY ? C_MUTED : C_WHITE;
  gfx_button_icon(g, x + 22, y + 13, ring, ink);
  gfx_text(x + 54, y + 14, W_BOLD, 15, ink, label);
  input_box((int)x, (int)y, w, 48, btn, -1);
  return w;
}

void w_card(float x, float y, float w, float h) { gfx_rrect(x, y, w, h, 14, C_PANEL); }

int w_chip(float x, float y, const char *label, uint32_t ink, int size, Weight wt, int px, int py) {
  int w = gfx_text_w(wt, size, label) + 2 * px, h = gfx_line_h(size) + 2 * py;
  gfx_rrect(x, y, w, h, h / 2.0f, C_RAISED);
  gfx_text(x + px, y + py, wt, size, ink, label);
  return w;
}

int w_status_row(float x, float y, float w, Mark m, const char *title, const char *sub) {
  static const uint32_t fill[] = {C_OK, C_WARN, C_ERR, C_ACCENT, C_RAISED};
  static const Glyph glyph[] = {G_CHECK, G_BANG, G_BANG, G_DOT, G_DOT};
  gfx_mark(glyph[m], x, y + 0, 22, fill[m], m == MARK_NEXT ? C_WHITE : m == MARK_TODO ? C_MUTED : C_BG);
  uint32_t ink = m == MARK_NEXT ? C_ACCENT_TEXT : C_TEXT;
  gfx_text_fit(x + 34, y + 1, w - 34, m == MARK_NEXT ? W_BOLD : W_SEMI, 15, ink, title);
  int h = gfx_line_h(15);
  if (sub && *sub) {
    h += 2;
    gfx_text_fit(x + 34, y + 1 + h, w - 34, W_REG, 13, C_MUTED, sub);
    h += gfx_line_h(13);
  }
  return h < 22 ? 22 : h;
}

int w_status_row_h(const char *sub) { return sub && *sub ? gfx_line_h(15) + 2 + gfx_line_h(13) : 22; }

void w_logo(float x, float y, float size) {
  static Tex *logo;
  static int tried;
  if (!tried) {
    tried = 1;
    if ((logo = gfx_load_image("app0:res/logo.png"))) gfx_round_corners(logo, 44); /* 0.26 of 168, as the icon */
  }
  if (logo) {
    gfx_image_fit(logo, x, y, size, size);
    return;
  }
  gfx_rrect(x, y, size, size, size / 4, C_ACCENT);
  int fs = (int)(size * 0.34f);
  gfx_text_c(x + size / 2, y + (size - gfx_line_h(fs)) / 2, W_XBOLD, fs, C_UA_YELLOW, "UA");
}

void w_game_header(const CatItem *it) {
  Tex *banner = it ? img_get(&it->banner, 0) : NULL;
  if (banner) gfx_image_cover(banner, 0, 0, SCR_W, 150);
  else gfx_rect(0, 0, SCR_W, 150, C_RAISED);
  /* the icon sits over the banner's edge, framed in the page colour */
  gfx_rrect(26, 84, 96, 96, 18, C_BG);
  Tex *icon = it ? img_get(&it->icon, 14) : NULL;
  if (icon) gfx_image_cover(icon, 30, 88, 88, 88);
  else {
    gfx_rrect(30, 88, 88, 88, 14, C_PANEL);
    w_logo(50, 108, 48);
  }
  if (it) {
    /* a soft shade under the title for any banner */
    gfx_text_fit(139, 104, SCR_W - 165, W_XBOLD, 30, 0x000000, it->title);
    gfx_text_fit(138, 102, SCR_W - 165, W_XBOLD, 30, C_WHITE, it->title);
  }
}

void w_dialog_backdrop(const CatItem *it) {
  gfx_rect(0, 0, SCR_W, 150, C_RAISED);
  if (it) gfx_text_fit(26, 192, SCR_W - 52, W_XBOLD, 30, C_MUTED, it->title);
  gfx_rect_a(0, 0, SCR_W, SCR_H, 0x08090C, 199);
}

static float dlg_x = (SCR_W - 560) / 2.0f;

float w_dialog_x(void) { return dlg_x; }

float w_dialog_begin(Glyph icon, uint32_t fill, const char *title, const char *text, float extra_h) {
  /* measure first to centre the box */
  static char lines[8][256];
  FontSpec f = {W_REG, 15};
  int n = wrap_text(text, 560 - 56, gfx_measure, &f, lines, 8);
  float text_h = n * 22.0f;
  float h = 26 + 40 + 14 + text_h + (extra_h > 0 ? 14 + extra_h : 0) + 20 + 48 + 26;
  float x = dlg_x, y = (SCR_H - h) / 2;
  gfx_rrect(x - 1, y - 1, 562, h + 2, 21, C_LINE);
  gfx_rrect(x, y, 560, h, 20, C_PANEL);
  gfx_circle(x + 28 + 20, y + 26 + 20, 20, fill);
  gfx_glyph(icon, x + 48, y + 46, icon == G_CHECK ? 16 : 18, C_BG);
  gfx_text_fit(x + 28 + 54, y + 26 + 4, 560 - 28 * 2 - 54, W_XBOLD, 24, C_TEXT, title);
  float ty = y + 26 + 40 + 14;
  gfx_text_wrap(x + 28, ty, 560 - 56, 8, 22, W_REG, 15, C_MUTED, text);
  return ty + text_h + (extra_h > 0 ? 14 : 0);
}

void w_bar(float x, float y, float w, float frac) {
  if (frac < 0) frac = 0;
  if (frac > 1) frac = 1;
  gfx_rrect(x, y, w, 10, 5, C_RAISED);
  if (frac > 0) gfx_rrect(x, y, w * frac < 10 ? 10 : w * frac, 10, 5, C_ACCENT);
}
