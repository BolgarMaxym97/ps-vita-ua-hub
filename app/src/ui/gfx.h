/* Drawing in the design's terms (canvas "PS Vita UA Hub — дизайн екранів"): colours, Manrope text
 * placed by its top edge like CSS, rounded boxes, button glyphs, pictures. On top of vita2d. */
#pragma once
#include <stdint.h>

#define SCR_W 960
#define SCR_H 544

/* design colours, 0xRRGGBB */
#define C_BG 0x16181D
#define C_PANEL 0x1F2228
#define C_RAISED 0x2A2E36
#define C_LINE 0x33373F
#define C_TEXT 0xECEEF2
#define C_MUTED 0xA3A9B5
#define C_DIM 0x7D838F
#define C_WHITE 0xFFFFFF
#define C_ACCENT 0x2F62E6
#define C_ACCENT_TEXT 0x8FB0FF
#define C_ACCENT_PALE 0xDCE6FF
#define C_ACCENT_ICON 0x5D82E6
#define C_OK 0x4ADE80
#define C_WARN 0xFBBF24
#define C_ERR 0xF87171
#define C_DANGER 0xB4232F
#define C_DANGER_DARK 0x5A1A20
#define C_UA_YELLOW 0xFFD43B

typedef enum { W_REG, W_SEMI, W_BOLD, W_XBOLD, W_COUNT } Weight;

int gfx_init(void);
void gfx_frame_begin(void);
void gfx_frame_end(void);

void gfx_rect(float x, float y, float w, float h, uint32_t rgb);
void gfx_rect_a(float x, float y, float w, float h, uint32_t rgb, uint8_t alpha);
void gfx_rrect(float x, float y, float w, float h, float r, uint32_t rgb);
void gfx_rrect_border(float x, float y, float w, float h, float r, float t, uint32_t rgb); /* outline only */
void gfx_circle(float cx, float cy, float r, uint32_t rgb);
void gfx_ring(float cx, float cy, float r, float t, uint32_t rgb);
void gfx_clip(int x, int y, int w, int h); /* until gfx_noclip */
void gfx_noclip(void);

/* Text: (x, y) is the top of the line box (line-height normal, 1.366 em). Returns the advance. */
int gfx_text(float x, float y, Weight w, int size, uint32_t rgb, const char *s);
int gfx_text_w(Weight w, int size, const char *s);
int gfx_line_h(int size); /* the line box height */
/* Right-aligned and centred variants. */
void gfx_text_r(float right, float y, Weight w, int size, uint32_t rgb, const char *s);
void gfx_text_c(float cx, float y, Weight w, int size, uint32_t rgb, const char *s);
/* One line cut with "…" to max_w. */
void gfx_text_fit(float x, float y, float max_w, Weight w, int size, uint32_t rgb, const char *s);
/* Wrapped into max_w, at most max_lines, line_h apart (0: 1.5 em). Returns the height used. */
int gfx_text_wrap(float x, float y, float max_w, int max_lines, int line_h, Weight w, int size, uint32_t rgb, const char *s);

/* Lines first.. first+max_lines-1 of the wrapped text, for scrolling. Returns how many lines the
 * whole text wraps into (at most 64). */
int gfx_text_wrap_from(float x, float y, float max_w, int first, int max_lines, int line_h, Weight w, int size, uint32_t rgb, const char *s);

/* The same, each line centred on cx. */
int gfx_text_wrap_c(float cx, float y, float max_w, int max_lines, int line_h, Weight w, int size, uint32_t rgb, const char *s);

/* Glyphs that Manrope has not got, drawn: the face buttons and marks. */
typedef enum { G_CROSS, G_CIRCLE, G_TRIANGLE, G_SQUARE, G_CHECK, G_BANG, G_DOT } Glyph;
void gfx_glyph(Glyph g, float cx, float cy, float size, uint32_t rgb);
/* A face button as the design draws it: 22 px ring with the glyph inside. */
void gfx_button_icon(Glyph g, float x, float y, uint32_t ring, uint32_t ink);
/* A shoulder/select key: a rounded outlined pill with a label ("L/R", "SELECT"). Returns its width. */
int gfx_key_pill(float x, float y, const char *label, uint32_t ring, uint32_t ink);
/* A status mark: a filled 22 px circle with ✓, ! or · */
void gfx_mark(Glyph g, float x, float y, float d, uint32_t fill, uint32_t ink);

/* Pictures */
typedef struct vita2d_texture Tex;
Tex *gfx_load_image(const char *path); /* png or jpg by content; NULL on failure */
void gfx_round_corners(Tex *t, int radius);   /* makes the corners transparent, once after loading */
void gfx_free_image(Tex *t);
void gfx_image_cover(Tex *t, float x, float y, float w, float h); /* fill the box, crop the overflow */
void gfx_image_fit(Tex *t, float x, float y, float w, float h);   /* whole picture inside the box */

/* MeasureFn for core/view wrapping: ctx is a pointer to {Weight, size}. */
typedef struct {
  Weight w;
  int size;
} FontSpec;
int gfx_measure(const char *s, void *ctx);
