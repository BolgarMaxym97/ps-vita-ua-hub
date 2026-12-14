#include "gfx.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vita2d.h>

#include "games.h"
#include "view.h"

#define ASCENT 1.066f /* Manrope: hhea ascent 2132 / 2000 */
#define LINE 1.366f   /* (ascent + descent) / em */

static const char *font_files[W_COUNT] = {"app0:res/fonts/Manrope-Regular.ttf", "app0:res/fonts/Manrope-SemiBold.ttf",
                                          "app0:res/fonts/Manrope-Bold.ttf", "app0:res/fonts/Manrope-ExtraBold.ttf"};
static char *font_data[W_COUNT];
static long font_len[W_COUNT];

/* vita2d keeps each glyph at the size it was first drawn and scales it after: one font object per
 * (weight, size) keeps every size sharp. */
#define MAX_SIZE 48
static vita2d_font *fonts[W_COUNT][MAX_SIZE + 1];

static unsigned col(uint32_t rgb, uint8_t a) { return RGBA8((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, a); }

static vita2d_font *font(Weight w, int size) {
  if (size < 6) size = 6;
  if (size > MAX_SIZE) size = MAX_SIZE;
  if (!fonts[w][size] && font_data[w]) fonts[w][size] = vita2d_load_font_mem(font_data[w], (unsigned)font_len[w]);
  return fonts[w][size];
}

int gfx_init(void) {
  vita2d_init_advanced_with_msaa(1 * 1024 * 1024, SCE_GXM_MULTISAMPLE_4X);
  vita2d_set_clear_color(col(C_BG, 255));
  vita2d_set_vblank_wait(1);
  for (int w = 0; w < W_COUNT; w++)
    if (!(font_data[w] = read_file(font_files[w], &font_len[w]))) return -1;
  return 0;
}

void gfx_frame_begin(void) {
  vita2d_start_drawing();
  vita2d_clear_screen();
}

void gfx_frame_end(void) {
  vita2d_end_drawing();
  vita2d_common_dialog_update(); /* the system keyboard draws itself here; nothing when it is closed */
  vita2d_swap_buffers();
}

/* ---------- shapes ---------- */

void gfx_rect(float x, float y, float w, float h, uint32_t rgb) { vita2d_draw_rectangle(x, y, w, h, col(rgb, 255)); }
void gfx_rect_a(float x, float y, float w, float h, uint32_t rgb, uint8_t a) { vita2d_draw_rectangle(x, y, w, h, col(rgb, a)); }

static vita2d_color_vertex *verts(int n) { return vita2d_pool_memalign(n * sizeof(vita2d_color_vertex), sizeof(vita2d_color_vertex)); }

#define ARC_STEPS 8

/* Points around a rounded rectangle, clockwise from the top-left arc. */
static int outline(float x, float y, float w, float h, float r, float *px, float *py) {
  const float cx[4] = {x + r, x + w - r, x + w - r, x + r}, cy[4] = {y + r, y + r, y + h - r, y + h - r};
  int n = 0;
  for (int c = 0; c < 4; c++)
    for (int i = 0; i <= ARC_STEPS; i++) {
      float a = (float)M_PI * (1.0f + 0.5f * c) + (float)M_PI * 0.5f * i / ARC_STEPS;
      px[n] = cx[c] + r * cosf(a);
      py[n] = cy[c] + r * sinf(a);
      n++;
    }
  return n;
}

void gfx_rrect(float x, float y, float w, float h, float r, uint32_t rgb) {
  if (r > w / 2) r = w / 2;
  if (r > h / 2) r = h / 2;
  if (r < 1) {
    gfx_rect(x, y, w, h, rgb);
    return;
  }
  float px[4 * (ARC_STEPS + 1)], py[4 * (ARC_STEPS + 1)];
  int n = outline(x, y, w, h, r, px, py);
  vita2d_color_vertex *v = verts(n + 2);
  if (!v) return;
  unsigned c = col(rgb, 255);
  v[0] = (vita2d_color_vertex){x + w / 2, y + h / 2, 0.5f, c};
  for (int i = 0; i < n; i++) v[i + 1] = (vita2d_color_vertex){px[i], py[i], 0.5f, c};
  v[n + 1] = v[1];
  vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLE_FAN, v, n + 2);
}

void gfx_rrect_border(float x, float y, float w, float h, float r, float t, uint32_t rgb) {
  float po[4 * (ARC_STEPS + 1)], qo[4 * (ARC_STEPS + 1)], pi[4 * (ARC_STEPS + 1)], qi[4 * (ARC_STEPS + 1)];
  if (r > w / 2) r = w / 2;
  if (r > h / 2) r = h / 2;
  int n = outline(x, y, w, h, r, po, qo);
  float ri = r - t > 0 ? r - t : 0;
  outline(x + t, y + t, w - 2 * t, h - 2 * t, ri, pi, qi);
  vita2d_color_vertex *v = verts(2 * n + 2);
  if (!v) return;
  unsigned c = col(rgb, 255);
  for (int i = 0; i <= n; i++) {
    int k = i % n;
    v[2 * i] = (vita2d_color_vertex){po[k], qo[k], 0.5f, c};
    v[2 * i + 1] = (vita2d_color_vertex){pi[k], qi[k], 0.5f, c};
  }
  vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, v, 2 * n + 2);
}

void gfx_circle(float cx, float cy, float r, uint32_t rgb) { gfx_rrect(cx - r, cy - r, 2 * r, 2 * r, r, rgb); }

void gfx_ring(float cx, float cy, float r, float t, uint32_t rgb) { gfx_rrect_border(cx - r, cy - r, 2 * r, 2 * r, r, t, rgb); }

void gfx_clip(int x, int y, int w, int h) {
  vita2d_enable_clipping();
  vita2d_set_clip_rectangle(x, y, x + w, y + h);
}

void gfx_noclip(void) { vita2d_disable_clipping(); }

static void line(float x0, float y0, float x1, float y1, float t, uint32_t rgb) {
  float dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy);
  if (len <= 0) return;
  float nx = -dy / len * t / 2, ny = dx / len * t / 2;
  vita2d_color_vertex *v = verts(4);
  if (!v) return;
  unsigned c = col(rgb, 255);
  v[0] = (vita2d_color_vertex){x0 + nx, y0 + ny, 0.5f, c};
  v[1] = (vita2d_color_vertex){x0 - nx, y0 - ny, 0.5f, c};
  v[2] = (vita2d_color_vertex){x1 + nx, y1 + ny, 0.5f, c};
  v[3] = (vita2d_color_vertex){x1 - nx, y1 - ny, 0.5f, c};
  vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, v, 4);
}

/* ---------- text ---------- */

int gfx_line_h(int size) { return (int)(size * LINE + 0.5f); }

int gfx_text(float x, float y, Weight w, int size, uint32_t rgb, const char *s) {
  vita2d_font *f = font(w, size);
  if (!f || !s || !*s) return 0;
  vita2d_font_draw_text(f, (int)x, (int)(y + size * ASCENT + 0.5f), col(rgb, 255), (unsigned)size, s);
  return vita2d_font_text_width(f, (unsigned)size, s);
}

int gfx_text_w(Weight w, int size, const char *s) {
  vita2d_font *f = font(w, size);
  return f && s && *s ? vita2d_font_text_width(f, (unsigned)size, s) : 0;
}

void gfx_text_r(float right, float y, Weight w, int size, uint32_t rgb, const char *s) {
  gfx_text(right - gfx_text_w(w, size, s), y, w, size, rgb, s);
}

void gfx_text_c(float cx, float y, Weight w, int size, uint32_t rgb, const char *s) {
  gfx_text(cx - gfx_text_w(w, size, s) / 2.0f, y, w, size, rgb, s);
}

int gfx_measure(const char *s, void *ctx) {
  FontSpec *f = ctx;
  return gfx_text_w(f->w, f->size, s);
}

void gfx_text_fit(float x, float y, float max_w, Weight w, int size, uint32_t rgb, const char *s) {
  char buf[256];
  FontSpec f = {w, size};
  ellipsize(s ? s : "", (int)max_w, gfx_measure, &f, buf, sizeof buf);
  gfx_text(x, y, w, size, rgb, buf);
}

int gfx_text_wrap(float x, float y, float max_w, int max_lines, int line_h, Weight w, int size, uint32_t rgb, const char *s) {
  static char lines[16][256];
  if (max_lines > 16) max_lines = 16;
  if (line_h <= 0) line_h = (int)(size * 1.5f + 0.5f);
  FontSpec f = {w, size};
  int n = wrap_text(s, (int)max_w, gfx_measure, &f, lines, max_lines);
  /* CSS centres the glyphs in a taller line box */
  float pad = (line_h - size * LINE) / 2;
  for (int i = 0; i < n; i++) gfx_text(x, y + pad + i * line_h, w, size, rgb, lines[i]);
  return n * line_h;
}

int gfx_text_wrap_from(float x, float y, float max_w, int first, int max_lines, int line_h, Weight w, int size, uint32_t rgb, const char *s) {
  static char lines[64][256];
  if (line_h <= 0) line_h = (int)(size * 1.5f + 0.5f);
  FontSpec f = {w, size};
  int n = wrap_text(s, (int)max_w, gfx_measure, &f, lines, 64);
  float pad = (line_h - size * LINE) / 2;
  for (int i = first < 0 ? 0 : first; i < n && i < first + max_lines; i++) gfx_text(x, y + pad + (i - first) * line_h, w, size, rgb, lines[i]);
  return n;
}

int gfx_text_wrap_c(float cx, float y, float max_w, int max_lines, int line_h, Weight w, int size, uint32_t rgb, const char *s) {
  static char lines[16][256];
  if (max_lines > 16) max_lines = 16;
  if (line_h <= 0) line_h = (int)(size * 1.5f + 0.5f);
  FontSpec f = {w, size};
  int n = wrap_text(s, (int)max_w, gfx_measure, &f, lines, max_lines);
  float pad = (line_h - size * LINE) / 2;
  for (int i = 0; i < n; i++) gfx_text_c(cx, y + pad + i * line_h, w, size, rgb, lines[i]);
  return n * line_h;
}

/* ---------- glyphs ---------- */

void gfx_glyph(Glyph g, float cx, float cy, float s, uint32_t rgb) {
  float h = s / 2, t = s > 14 ? 2.5f : 2.0f;
  switch (g) {
  case G_CROSS:
    line(cx - h, cy - h, cx + h, cy + h, t, rgb);
    line(cx - h, cy + h, cx + h, cy - h, t, rgb);
    break;
  case G_CIRCLE: gfx_ring(cx, cy, h, t, rgb); break;
  case G_TRIANGLE:
    line(cx, cy - h, cx + h, cy + h * 0.8f, t, rgb);
    line(cx + h, cy + h * 0.8f, cx - h, cy + h * 0.8f, t, rgb);
    line(cx - h, cy + h * 0.8f, cx, cy - h, t, rgb);
    break;
  case G_SQUARE: gfx_rrect_border(cx - h, cy - h, s, s, 1, t, rgb); break;
  case G_CHECK:
    line(cx - h, cy, cx - h * 0.2f, cy + h * 0.75f, t + 0.5f, rgb);
    line(cx - h * 0.2f, cy + h * 0.75f, cx + h, cy - h * 0.7f, t + 0.5f, rgb);
    break;
  case G_BANG:
    line(cx, cy - h, cx, cy + h * 0.3f, t + 0.5f, rgb);
    gfx_circle(cx, cy + h * 0.8f, t * 0.7f, rgb);
    break;
  case G_DOT: gfx_circle(cx, cy, s / 6, rgb); break;
  }
}

void gfx_button_icon(Glyph g, float x, float y, uint32_t ring, uint32_t ink) {
  gfx_ring(x + 11, y + 11, 11, 2, ring);
  gfx_glyph(g, x + 11, y + 11, g == G_CIRCLE ? 9 : 8, ink);
}

int gfx_key_pill(float x, float y, const char *label, uint32_t ring, uint32_t ink) {
  int w = gfx_text_w(W_XBOLD, 10, label) + 16;
  gfx_rrect_border(x, y, (float)w, 22, 6, 2, ring);
  gfx_text(x + 8, y + 4, W_XBOLD, 10, ink, label);
  return w;
}

void gfx_mark(Glyph g, float x, float y, float d, uint32_t fill, uint32_t ink) {
  gfx_circle(x + d / 2, y + d / 2, d / 2, fill);
  if (g != G_DOT || ink != fill) gfx_glyph(g, x + d / 2, y + d / 2, d * 0.45f, ink);
}

/* ---------- pictures ---------- */

Tex *gfx_load_image(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  unsigned char magic[4] = {0};
  size_t n = fread(magic, 1, 4, f);
  fclose(f);
  if (n < 4) return NULL;
  if (magic[0] == 0x89 && magic[1] == 'P') return vita2d_load_PNG_file(path);
  if (magic[0] == 0xFF && magic[1] == 0xD8) return vita2d_load_JPEG_file(path);
  return NULL;
}

void gfx_round_corners(Tex *t, int r) {
  if (!t || vita2d_texture_get_format(t) != SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR) return;
  int w = (int)vita2d_texture_get_width(t), h = (int)vita2d_texture_get_height(t), stride = (int)vita2d_texture_get_stride(t) / 4;
  uint32_t *px = vita2d_texture_get_datap(t);
  if (r * 2 > w) r = w / 2;
  if (r * 2 > h) r = h / 2;
  for (int y = 0; y < r; y++)
    for (int x = 0; x < r; x++) {
      float dx = r - x - 0.5f, dy = r - y - 0.5f, d = sqrtf(dx * dx + dy * dy) - r; /* >0 outside */
      if (d <= -1) continue;
      uint32_t a = d >= 0 ? 0 : (uint32_t)(-d * 255);
      int xs[2] = {x, w - 1 - x}, ys[2] = {y, h - 1 - y};
      for (int i = 0; i < 2; i++)
        for (int j = 0; j < 2; j++) {
          uint32_t *p = &px[ys[j] * stride + xs[i]];
          uint32_t old = *p >> 24;
          *p = (*p & 0x00FFFFFF) | ((old * a / 255) << 24);
        }
    }
}

void gfx_free_image(Tex *t) {
  if (!t) return;
  vita2d_wait_rendering_done();
  vita2d_free_texture(t);
}

void gfx_image_cover(Tex *t, float x, float y, float w, float h) {
  if (!t) return;
  float tw = vita2d_texture_get_width(t), th = vita2d_texture_get_height(t);
  float s = fmaxf(w / tw, h / th);
  float cw = w / s, ch = h / s; /* the part of the picture that shows */
  vita2d_draw_texture_part_scale(t, x, y, (tw - cw) / 2, (th - ch) / 2, cw, ch, s, s);
}

void gfx_image_fit(Tex *t, float x, float y, float w, float h) {
  if (!t) return;
  float tw = vita2d_texture_get_width(t), th = vita2d_texture_get_height(t);
  float s = fminf(w / tw, h / th);
  vita2d_draw_texture_scale(t, x + (w - tw * s) / 2, y + (h - th * s) / 2, s, s);
}
