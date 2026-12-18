/* Every screen of the design canvas: draw it and act on its buttons, once a frame. */
#include "screens.h"

#include <psp2/kernel/processmgr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "config.h"
#include "images.h"
#include "ui/gfx.h"
#include "ui/ime.h"
#include "ui/input.h"
#include "ui/widgets.h"

static uint64_t now_ms(void) { return sceKernelGetProcessTimeWide() / 1000; }

static int rollback;          /* a cancelled first install is being removed */
static int cancel_asked;      /* the cancel dialog is open over the progress */
static int log_scroll;
static int filter_open, filter_focus; /* the filter dialog over the catalog, its focused option */

static void go(ScreenId s) { app.screen = s; }

static const Entry *cur_entry(void) { return app_entry(app.cur); }

static void sz(int64_t b, char *out) { fmt_size(b, out, 24); }

/* "Автор перекладу: Art-Kandy\n..." -> "Art-Kandy" */
static void first_author(const char *authors, char *out, size_t cap) {
  snprintf(out, cap, "%s", authors ? authors : "—");
  char *nl = strchr(out, '\n');
  if (nl) *nl = 0;
  char *colon = strstr(out, ": ");
  if (colon) memmove(out, colon + 2, strlen(colon + 2) + 1);
}

static void game_meta(const Entry *e, char *out, size_t cap) {
  if (e->item->vpk) {
    char dl[24], ver[16];
    sz(e->item->vpk_size, dl);
    fmt_version(e->item->version, ver, sizeof ver);
    snprintf(out, cap, "%s · програма %s · завантаження %s", e->item->vpk_tid, ver, dl);
    return;
  }
  const CatVariant *v = e->variant ? e->variant : e->want;
  char dl[24], disk[24];
  sz(variant_download(v), dl);
  sz(v ? v->space : 0, disk);
  snprintf(out, cap, "%s · %s · гра %s · завантаження %s · на картці %s %s", v ? v->tid : "?", v ? region_name(v->region) : "",
           v ? v->app_ver : "?", dl, e->inst && e->inst->version ? "займає" : "займе", disk);
}

static const char *where(const Game *g) { return strncmp(g->app_dir, "gro0:", 5) == 0 ? "Картка з грою · gro0:" : "Картка пам’яті · ux0:app"; }

static uint32_t state_ink(GameState s) {
  switch (s) {
  case GS_INSTALLED: return C_OK;
  case GS_UPDATE:
  case GS_REINSTALL:
  case GS_UNFINISHED: return C_ACCENT_TEXT;
  case GS_CAN_INSTALL: return C_MUTED;
  case GS_NEEDS_GAME_UPDATE:
  case GS_OTHER_BUILD:
  case GS_OTHER_REGION:
  case GS_OUTDATED: return C_WARN;
  default: return C_DIM;
  }
}

static void row_label(const Entry *e, char *out, size_t cap) {
  char v[16];
  if (e->state == GS_INSTALLED && e->inst) {
    fmt_version(e->inst->version, v, sizeof v);
    snprintf(out, cap, "Встановлено · %s %s", e->item->vpk ? "програма" : "переклад", v);
  } else {
    snprintf(out, cap, "%s", state_label(e->state));
  }
}

static void translated_summary(const CatItem *it, char *out, size_t cap) {
  out[0] = 0;
  if (it->text_pct >= 100) snprintf(out, cap, it->textures_pct > 0 || it->voice ? "Текст" : "Увесь текст");
  else if (it->text_pct > 0) snprintf(out, cap, "Текст %d%%", it->text_pct);
  if (it->textures_pct > 0) snprintf(out + strlen(out), cap - strlen(out), "%sтекстури", out[0] ? ", " : "");
  if (it->voice) snprintf(out + strlen(out), cap - strlen(out), "%sозвучення", out[0] ? ", " : "");
  if (!out[0]) snprintf(out, cap, "Текст");
}

/* ======================= A1 splash ======================= */

static void scr_splash(void) {
  float cx = SCR_W / 2.0f;
  w_logo(cx - 42, 150, 84);
  gfx_text_c(cx, 252, W_XBOLD, 40, C_TEXT, "UA Hub");
  /* an indeterminate bar: a block sliding along */
  float t = (now_ms() % 1400) / 1400.0f;
  gfx_rrect(cx - 160, 324, 320, 10, 5, C_RAISED);
  float bx = cx - 160 + (320 - 110) * (t < 0.5f ? t * 2 : 2 - t * 2);
  gfx_rrect(bx, 324, 110, 10, 5, C_ACCENT);
  gfx_text_c(cx, 344, W_REG, 15, C_MUTED, app.job.kind == JOB_RESUME ? "Завершую перервану операцію…" : "Оновлюю каталог перекладів…");
  gfx_text_c(cx, SCR_H - 36, W_REG, 13, C_DIM, "v" HUB_VERSION " · українізатори ігор для PS Vita");
}

/* ======================= A2 console check ======================= */

static void scr_check(void) {
  const Checks *c = &app.chk;
  int need_unsafe = !c->unsafe, need_install = c->unsafe && !c->repatch_in_config, need_reboot = !need_unsafe && !need_install && !c->repatch_loaded;
  w_logo(36, 30, 52);
  const char *title = need_unsafe ? "Потрібен unsafe homebrew" : need_reboot ? "Потрібне перезавантаження" : "Майже готово";
  const char *text = need_unsafe
                         ? "UA Hub не може прочитати налаштування taiHEN. Відкрийте застосунок HENkaku Settings, увімкніть «Enable Unsafe Homebrew» і запустіть UA Hub знову."
                     : need_reboot ? "rePatch уже додано, але він запрацює лише після перезавантаження консолі."
                                   : "Щоб переклади працювали, потрібен плагін rePatch. Він підставляє українські файли, не змінюючи саму гру. Встановлю його сам.";
  gfx_text_wrap(36, 94, 300, 2, 34, W_XBOLD, 30, C_TEXT, title);
  gfx_text_wrap(36, 94 + (gfx_text_w(W_XBOLD, 30, title) > 300 ? 74 : 40), 300, 9, 22, W_REG, 15, C_MUTED, text);

  float x = 364, w = SCR_W - 36 - x, y = 30;
  w_card(x, y, w, 290);
  gfx_text(x + 16, y + 14, W_BOLD, 13, C_MUTED, "Перевірка консолі");
  float ry = y + 46;
  char sub[96];
  snprintf(sub, sizeof sub, "Прошивка %s · %s", vita_fw(), c->enso ? "Ensō" : "без Ensō");
  ry += w_status_row(x + 16, ry, w - 32, c->unsafe ? MARK_OK : MARK_ERR, c->unsafe ? "HENkaku і taiHEN працюють" : "Unsafe homebrew вимкнено", sub) + 12;
  if (c->repatch_loaded) ry += w_status_row(x + 16, ry, w - 32, MARK_OK, "rePatch працює", NULL) + 12;
  else if (c->repatch_in_config) ry += w_status_row(x + 16, ry, w - 32, MARK_WARN, "rePatch встановлено", "Запрацює після перезавантаження") + 12;
  else ry += w_status_row(x + 16, ry, w - 32, MARK_WARN, "rePatch не встановлено", "Встановлю в ur0:tai і додам у config.txt") + 12;
  ry += w_status_row(x + 16, ry, w - 32, c->network ? MARK_OK : MARK_WARN, c->network ? "Інтернет є" : "Немає інтернету", c->network ? "Wi-Fi" : "Каталог візьму з копії, якщо вона є") + 12;
  char fs[24], line[64];
  sz(c->free_bytes, fs);
  snprintf(line, sizeof line, "Вільно %s на ux0:", fs);
  w_status_row(x + 16, ry, w - 32, MARK_OK, "Місце на картці пам’яті", line);

  float by = y + 290 + 16;
  Hint h[2];
  int nh = 0;
  if (need_install) {
    int bw = w_button(x, by, BTN_PRIMARY, G_CROSS, "Встановити rePatch", BTN_CROSS, 0);
    gfx_text(x + bw + 12, by + 15, W_REG, 13, C_MUTED, "Потім консоль перезавантажиться");
    h[nh++] = HINT(BTN_CROSS, G_CROSS, "Встановити");
  } else if (need_reboot) {
    w_button(x, by, BTN_PRIMARY, G_CROSS, "Перезавантажити зараз", BTN_CROSS, 0);
    h[nh++] = HINT(BTN_CROSS, G_CROSS, "Перезавантажити");
  } else {
    w_button(x, by, BTN_PRIMARY, G_CROSS, "Перевірити знову", BTN_CROSS, 0);
    h[nh++] = HINT(BTN_CROSS, G_CROSS, "Перевірити знову");
  }
  h[nh++] = HINT(BTN_CIRCLE, G_CIRCLE, "Пізніше");
  w_footer(h, nh, NULL);

  if (input_pressed(BTN_CROSS)) {
    if (need_install) {
      char msg[200];
      int r = repatch_install(msg, sizeof msg);
      app_log("rePatch: %s", msg);
      checks_run(&app.chk);
      if (r == 0) {
        app.reboot_at = now_ms() + 10000;
        go(SCR_REBOOT);
      } else {
        snprintf(app.error_title, sizeof app.error_title, "Не вдалося встановити rePatch");
        snprintf(app.error_text, sizeof app.error_text, "%s", msg);
        app.back = SCR_CHECK;
        go(SCR_ERROR);
      }
    } else if (need_reboot) {
      app_log("reboot from the check screen");
      reboot_now();
    } else {
      app_start_load();
      go(SCR_SPLASH);
    }
  }
  if (input_pressed(BTN_CIRCLE)) {
    app.repatch_later = 1;
    go(app.have_catalog ? SCR_CATALOG : SCR_NO_NET);
  }
}

/* ======================= A3 reboot countdown ======================= */

static void scr_reboot(void) {
  int64_t left = (int64_t)app.reboot_at - (int64_t)now_ms();
  int s = left > 0 ? (int)((left + 999) / 1000) : 0;
  float cx = SCR_W / 2.0f;
  gfx_ring(cx, 150, 52, 6, C_RAISED);
  char n[8];
  snprintf(n, sizeof n, "%d", s);
  gfx_text_c(cx, 150 - gfx_line_h(40) / 2.0f, W_XBOLD, 40, C_TEXT, n);
  char title[64];
  snprintf(title, sizeof title, "Перезавантаження через %d с", s);
  gfx_text_c(cx, 226, W_XBOLD, 30, C_TEXT, title);
  gfx_text_wrap_c(cx, 280, 560, 4, 22, W_REG, 15, C_MUTED,
                "rePatch встановлено. Щоб він запрацював, консоль перезавантажиться. Потім відкрийте UA Hub знову: продовжимо з того самого місця.");
  float bw = w_button_w(G_CROSS, "Перезавантажити зараз") + 10 + w_button_w(G_CIRCLE, "Скасувати");
  float bx = cx - bw / 2;
  bx += w_button(bx, 370, BTN_PRIMARY, G_CROSS, "Перезавантажити зараз", BTN_CROSS, 0) + 10;
  w_button(bx, 370, BTN_SECONDARY, G_CIRCLE, "Скасувати", BTN_CIRCLE, 0);
  if (input_pressed(BTN_CROSS) || s == 0) {
    app_log("reboot to load rePatch");
    reboot_now();
  }
  if (input_pressed(BTN_CIRCLE)) {
    app.repatch_later = 1;
    go(app.have_catalog ? SCR_CATALOG : SCR_NO_NET);
  }
}

/* ======================= A4 Hub update ======================= */

static int updating_hub;

static void scr_hub_update(void) {
  const CatHub *h = &app.cat.hub;
  w_logo(SCR_W / 2.0f - 30, 70, 60);
  gfx_text_c(SCR_W / 2.0f, 146, W_XBOLD, 30, C_TEXT, updating_hub ? "Оновлюю UA Hub…" : "Є нова версія UA Hub");
  char text[420];
  int required = h->min_version && version_cmp(h->min_version, HUB_VERSION) > 0;
  snprintf(text, sizeof text, "Версія %s замість " HUB_VERSION ". %sОновлення займе кілька секунд, після нього застосунок перезапуститься сам. Встановлені переклади не зачіпаються.",
           h->version, required || app.catalog_too_new ? "Без неї каталог не відкриється. " : "");
  gfx_text_wrap_c(SCR_W / 2.0f, 196, 600, 4, 22, W_REG, 15, C_MUTED, text);
  if (h->notes && *h->notes) {
    w_card(SCR_W / 2.0f - 300, 290, 600, 110);
    gfx_text(SCR_W / 2.0f - 284, 302, W_BOLD, 13, C_MUTED, "Що нового");
    gfx_text_wrap(SCR_W / 2.0f - 284, 326, 568, 3, 22, W_REG, 15, C_TEXT, h->notes);
  }
  if (updating_hub) {
    /* drawn once, then the blocking update runs (it restarts the app on success) */
    if (updating_hub++ == 2) {
      char msg[200];
      app_log("hub update %s -> %s", HUB_VERSION, h->version);
      stats_send(base_url(), &app.st, "hub_update", NULL, h->version, NULL, NULL, 0, NULL);
      self_update(h, base_url(), msg, sizeof msg);
      app_log("hub update failed: %s", msg);
      updating_hub = 0;
      snprintf(app.error_title, sizeof app.error_title, "Не вдалося оновити UA Hub");
      snprintf(app.error_text, sizeof app.error_text, "%s", msg);
      app.back = app.have_catalog && !app.catalog_too_new ? SCR_CATALOG : SCR_HUB_UPDATE;
      go(SCR_ERROR);
    }
    return;
  }
  Hint hs[] = {HINT(BTN_CROSS, G_CROSS, "Оновити"), HINT(BTN_CIRCLE, G_CIRCLE, "Пізніше")};
  int can_skip = !required && !app.catalog_too_new;
  w_footer(hs, can_skip ? 2 : 1, NULL);
  if (input_pressed(BTN_CROSS)) updating_hub = 1;
  if (can_skip && input_pressed(BTN_CIRCLE)) {
    app.hub_later = 1;
    go(app.have_catalog ? SCR_CATALOG : SCR_NO_NET);
  }
}

/* ======================= A5 no internet ======================= */

static void scr_no_net(void) {
  float cx = SCR_W / 2.0f;
  gfx_circle(cx, 150, 30, C_WARN);
  gfx_glyph(G_BANG, cx, 150, 26, C_BG);
  gfx_text_c(cx, 200, W_XBOLD, 30, C_TEXT, "Немає підключення до інтернету");
  gfx_text_wrap_c(cx, 256, 600, 4, 22, W_REG, 15, C_MUTED,
                "Каталог перекладів ще не завантажено. Увімкніть Wi-Fi: Налаштування → Мережа → Налаштування Wi-Fi, і спробуйте знову.");
  w_button(cx - w_button_w(G_CROSS, "Спробувати знову") / 2.0f, 340, BTN_PRIMARY, G_CROSS, "Спробувати знову", BTN_CROSS, 0);
  Hint h[] = {HINT(BTN_CROSS, G_CROSS, "Спробувати знову"), HINT_KEY(BTN_SELECT, "SELECT", "Допомога")};
  w_footer(h, 2, NULL);
  if (input_pressed(BTN_CROSS)) {
    app_start_load();
    go(SCR_SPLASH);
  }
  if (input_pressed(BTN_SELECT)) app.back = SCR_NO_NET, go(SCR_HELP);
}

/* ======================= B catalog ======================= */

#define ROW_H 70
#define ROW_GAP 4
#define LIST_Y 112
#define TAP_TAB 1000
#define TAP_FILTER_OFF 1010
#define TAP_OPTION 1020

static void draw_row(const Entry *e, float x, float y, int selected, int id) {
  if (selected) gfx_rrect(x, y, 330, ROW_H, 12, C_ACCENT);
  Tex *icon = img_get(&e->item->icon, 12);
  if (icon) gfx_image_cover(icon, x + 10, y + 9, 52, 52);
  else w_logo(x + 10, y + 9, 52);
  gfx_text_fit(x + 76, y + 13, 330 - 86, W_BOLD, 16, selected ? C_WHITE : C_TEXT, e->item->title);
  char label[64];
  row_label(e, label, sizeof label);
  gfx_text_fit(x + 76, y + 37, 330 - 86, W_REG, 13, selected ? C_ACCENT_PALE : state_ink(e->state), label);
  input_box((int)x, (int)y, 330, ROW_H, 0, id);
}

/* A removable chip above the list: what narrows it now. Returns its width. */
static float active_chip(float x, float y, float max_w, const char *label, uint32_t btn, int id) {
  float tw = gfx_text_w(W_BOLD, 13, label);
  if (tw > max_w - 42) tw = max_w - 42;
  float w = tw + 42;
  gfx_rrect(x, y, w, 30, 15, C_RAISED);
  gfx_text_fit(x + 12, y + 6, tw + 1, W_BOLD, 13, C_ACCENT_TEXT, label);
  gfx_glyph(G_CROSS, x + w - 18, y + 15, 9, C_MUTED);
  input_box((int)x, (int)y - 5, (int)w, 40, btn, id);
  return w;
}

/* The filter dialog: two columns of options that apply at once. */
static void filter_dialog(void) {
  static const char *const names[] = {"За назвою", "Спершу нові", "Усі ігри", "Є на консолі"};
  const float w = 560, h = 272, x = (SCR_W - w) / 2, y = (FOOTER_Y - h) / 2, cw = (w - 56 - 16) / 2;
  input_clear_boxes();
  gfx_rect_a(0, 0, SCR_W, SCR_H, 0x08090C, 199);
  gfx_rrect(x - 1, y - 1, w + 2, h + 2, 21, C_LINE);
  gfx_rrect(x, y, w, h, 20, C_PANEL);
  gfx_text(x + 28, y + 22, W_XBOLD, 24, C_TEXT, "Фільтр і сортування");
  for (int i = 0; i < 4; i++) {
    int col = i / 2, row = i % 2;
    float ox = x + 28 + col * (cw + 16), oy = y + 96 + row * 46;
    if (row == 0) gfx_text(ox, oy - 24, W_BOLD, 13, C_MUTED, col ? "Показувати" : "Сортування");
    int on = col ? app.st.on_console == row : (int)app.st.sort == row;
    if (i == filter_focus) gfx_rrect(ox - 2, oy - 2, cw + 4, 46, 12, C_ACCENT_TEXT);
    gfx_rrect(ox, oy, cw, 42, 10, C_RAISED);
    if (on) gfx_circle(ox + 22, oy + 21, 9, C_ACCENT), gfx_circle(ox + 22, oy + 21, 4, C_WHITE);
    else gfx_ring(ox + 22, oy + 21, 9, 2, C_DIM);
    gfx_text(ox + 42, oy + 11, W_SEMI, 15, C_TEXT, names[i]);
    input_box((int)ox, (int)oy - 2, (int)cw, 46, 0, TAP_OPTION + i);
  }
  float bx = x + 28, by = y + h - 24 - 48;
  bx += w_button(bx, by, BTN_PRIMARY, G_CIRCLE, "Готово", BTN_CIRCLE, 0) + 10;
  w_button(bx, by, BTN_SECONDARY, G_TRIANGLE, "Оновити каталог", BTN_TRIANGLE, 0);
  Hint hints[] = {HINT(BTN_CROSS, G_CROSS, "Вибрати"), HINT(BTN_TRIANGLE, G_TRIANGLE, "Оновити каталог"), HINT(BTN_CIRCLE, G_CIRCLE, "Готово")};
  w_footer(hints, 3, NULL);

  if (input_repeat(BTN_UP) || input_repeat(BTN_DOWN)) filter_focus ^= 1;
  if (input_repeat(BTN_LEFT) || input_repeat(BTN_RIGHT)) filter_focus ^= 2;
  int pick = input_pressed(BTN_CROSS) ? filter_focus : -1, tap = input_tapped_id();
  if (tap >= TAP_OPTION && tap < TAP_OPTION + 4) pick = filter_focus = tap - TAP_OPTION;
  if (pick >= 0) {
    if (pick < 2) app.st.sort = (Sort)pick;
    else app.st.on_console = pick - 2;
    state_save(STATE_PATH, &app.st);
    app_relist();
  }
  if (input_pressed(BTN_CIRCLE)) filter_open = 0;
  if (input_pressed(BTN_TRIANGLE)) {
    filter_open = 0;
    app_start_load();
    go(SCR_SPLASH);
  }
}

static void set_tab(Tab t) {
  app.tab = t;
  app_relist();
}

static void scr_catalog(void) {
  if (app.cur >= 0) { /* back from a game page: it is closed now, its row stays selected */
    app_select(app.cur);
    app.cur = -1;
  }
  /* sidebar */
  gfx_rect(0, 0, 350, FOOTER_Y, C_PANEL);
  gfx_rect(349, 0, 1, FOOTER_Y, C_LINE);
  w_logo(20, 18, 36);
  gfx_text(68, 21, W_XBOLD, 22, C_TEXT, "UA Hub");
  gfx_text_r(330, 28, W_REG, 13, C_MUTED, "v" HUB_VERSION);

  static const char *tab_names[TAB_COUNT] = {"Усі", "Встановлені", "Оновлення"};
  float tx = 20;
  for (int t = 0; t < TAB_COUNT; t++) {
    char name[40];
    int cnt = view_count(app.entries, app.nentries, (Tab)t);
    if (t == TAB_UPDATES && cnt) snprintf(name, sizeof name, "%s · %d", tab_names[t], cnt);
    else snprintf(name, sizeof name, "%s", tab_names[t]);
    int w = gfx_text_w(W_BOLD, 13, name) + 24;
    gfx_rrect(tx, 66, w, 34, 8, (int)app.tab == t ? C_TEXT : C_RAISED);
    gfx_text(tx + 12, 74, W_BOLD, 13, (int)app.tab == t ? C_BG : C_MUTED, name);
    input_box((int)tx, 66, w, 34, 0, TAP_TAB + t);
    tx += w + 6;
  }

  /* what narrows the list, when something does */
  int n = app.nrows, narrowed = app.query[0] || app.st.on_console, list_y = LIST_Y + (narrowed ? 38 : 0);
  if (narrowed) {
    float cx = 20;
    if (app.st.on_console) cx += active_chip(cx, LIST_Y - 4, 310, "Є на консолі", 0, TAP_FILTER_OFF) + 6;
    if (app.query[0]) {
      char label[120];
      snprintf(label, sizeof label, "«%s»", app.query);
      active_chip(cx, LIST_Y - 4, 330 - cx, label, BTN_CIRCLE, -1);
    }
  }
  int list_h = FOOTER_Y - list_y - 8, visible = list_h / (ROW_H + ROW_GAP);
  if (app.sel < app.scroll) app.scroll = app.sel;
  if (app.sel >= app.scroll + visible) app.scroll = app.sel - visible + 1;
  gfx_clip(0, list_y, 350, list_h);
  for (int r = app.scroll; r < n && r < app.scroll + visible + 1; r++) {
    int i = app_row_entry(r);
    draw_row(&app.entries[i], 10, list_y + (r - app.scroll) * (ROW_H + ROW_GAP), r == app.sel, r);
  }
  gfx_noclip();
  if (n == 0)
    gfx_text_wrap(30, list_y + 10, 290, 4, 22, W_REG, 15, C_MUTED,
                  app.query[0] ? "Нічого не знайдено." : app.st.on_console && app.tab == TAB_ALL ? "Для ігор на цій консолі перекладів ще немає." : app.tab == TAB_INSTALLED ? "Ще нічого не встановлено." : app.tab == TAB_UPDATES ? "Усе оновлено." : "Каталог порожній.");

  /* the selected game */
  const Entry *e = app_entry(app_row_entry(app.sel));
  float mx = 376, mw = SCR_W - 26 - mx, my = 22;
  if (app.offline) {
    char text[160];
    snprintf(text, sizeof text, "Немає інтернету. Каталог з копії від %s, встановлювати поки не можна.", app.catalog_date[0] ? app.catalog_date : "раніше");
    gfx_rrect(mx, my, mw, 48, 12, 0x3A2F12);
    gfx_circle(mx + 25, my + 24, 11, C_WARN);
    gfx_glyph(G_BANG, mx + 25, my + 24, 12, C_BG);
    gfx_text_wrap(mx + 46, my + 4, mw - 56, 2, 20, W_SEMI, 13, C_TEXT, text);
    my += 60;
  }
  if (e) {
    Tex *icon = img_get(&e->item->icon, 18);
    if (icon) gfx_image_cover(icon, mx, my, 150, 150);
    else {
      gfx_rrect(mx, my, 150, 150, 18, C_RAISED);
      w_logo(mx + 45, my + 45, 60);
    }
    float ix = mx + 170, iw = mw - 170;
    char label[64], meta[96];
    row_label(e, label, sizeof label);
    float cy = my + 150 - 8 - gfx_line_h(14) - 8 - 33 * (gfx_text_w(W_XBOLD, 30, e->item->title) > iw ? 2 : 1) - 26;
    w_chip(ix, cy, state_label(e->state), state_ink(e->state), 13, W_BOLD, 10, 4);
    gfx_text_wrap(ix, cy + 34, iw, 2, 33, W_XBOLD, 30, C_TEXT, e->item->title);
    const CatVariant *v = e->variant ? e->variant : e->want;
    if (e->item->vpk) snprintf(meta, sizeof meta, "%s · програма для PS Vita", e->item->vpk_tid);
    else snprintf(meta, sizeof meta, "%s · %s · гра %s", v ? v->tid : "", v ? region_name(v->region) : "", e->game ? e->game->app_ver : v ? v->app_ver : "");
    gfx_text_fit(ix, my + 150 - gfx_line_h(14), iw, W_REG, 14, C_MUTED, meta);

    float gy = my + 166, cw = (mw - 20) / 3;
    char a[96], b[24], c[96];
    translated_summary(e->item, a, sizeof a);
    sz(e->item->vpk ? e->item->vpk_size : variant_download(v), b);
    first_author(e->item->authors, c, sizeof c);
    const char *heads[3] = {"Перекладено", "Завантаження", "Автори"}, *vals[3] = {a, b, c};
    for (int k = 0; k < 3; k++) {
      float cx = mx + k * (cw + 10);
      gfx_rrect(cx, gy, cw, 62, 12, C_PANEL);
      gfx_text(cx + 14, gy + 10, W_REG, 12, C_MUTED, heads[k]);
      int fs = gfx_text_w(W_BOLD, 15, vals[k]) > cw - 28 ? 13 : 15;
      gfx_text_fit(cx + 14, gy + 30 + (15 - fs) / 2, cw - 28, W_BOLD, fs, C_TEXT, vals[k]);
    }
    if (e->item->description && my + 166 + 62 + 16 + 22 < FOOTER_Y - 70)
      gfx_text_wrap(mx, gy + 78, mw, (int)((FOOTER_Y - 16 - 48 - 12 - gy - 78) / 21), 21, W_REG, 14, C_MUTED, e->item->description);
    w_button(mx, FOOTER_Y - 16 - 48, BTN_PRIMARY, G_CROSS, "Відкрити", BTN_CROSS, 0);
  }

  char right[64];
  uint64_t mins = (now_ms() - app.loaded_ms) / 60000;
  if (app.offline) snprintf(right, sizeof right, "Без інтернету");
  else if (mins < 2) snprintf(right, sizeof right, "Каталог оновлено щойно");
  else snprintf(right, sizeof right, "Каталог оновлено %llu хв тому", (unsigned long long)mins);
  Hint h[6];
  int nh = 0;
  if (e) h[nh++] = HINT(BTN_CROSS, G_CROSS, "Відкрити");
  h[nh++] = HINT(BTN_SQUARE, G_SQUARE, "Пошук");
  if (app.query[0]) h[nh++] = HINT(BTN_CIRCLE, G_CIRCLE, "Скинути пошук");
  h[nh++] = HINT(BTN_TRIANGLE, G_TRIANGLE, "Фільтр");
  h[nh++] = HINT_KEY(BTN_R, "L/R", "Вкладки");
  h[nh++] = HINT_KEY(BTN_SELECT, "SELECT", "Допомога");
  w_footer(h, nh, app.query[0] ? NULL : right);

  if (ime_active()) {
    char text[sizeof app.query];
    if (ime_poll(text, sizeof text) == IME_DONE) {
      snprintf(app.query, sizeof app.query, "%s", text + strspn(text, " "));
      app_relist();
    }
    input_swallow();
    return;
  }
  if (filter_open) {
    filter_dialog();
    return;
  }

  /* input */
  int tap = input_tapped_id();
  if (tap == TAP_FILTER_OFF) {
    app.st.on_console = 0;
    state_save(STATE_PATH, &app.st);
    app_relist();
    return;
  }
  if (tap >= TAP_TAB && tap < TAP_TAB + TAB_COUNT) {
    set_tab((Tab)(tap - TAP_TAB));
    return;
  }
  int open = input_pressed(BTN_CROSS);
  if (tap >= 0 && tap < n) {
    if (tap == app.sel) open = 1;
    app.sel = tap;
  }
  /* a finger drags the list by whole rows; the selection stays on the screen */
  static int drag;
  drag += input_drag_dy();
  for (; drag <= -(ROW_H + ROW_GAP); drag += ROW_H + ROW_GAP)
    if (app.scroll + visible < n) app.scroll++;
  for (; drag >= ROW_H + ROW_GAP; drag -= ROW_H + ROW_GAP)
    if (app.scroll > 0) app.scroll--;
  if (input_drag_dy()) {
    if (app.sel < app.scroll) app.sel = app.scroll;
    if (app.sel >= app.scroll + visible) app.sel = app.scroll + visible - 1;
  }
  if (input_repeat(BTN_DOWN) && app.sel + 1 < n) app.sel++;
  if (input_repeat(BTN_UP) && app.sel > 0) app.sel--;
  if (input_pressed(BTN_R) || (input_pressed(BTN_RIGHT))) set_tab((Tab)((app.tab + 1) % TAB_COUNT));
  else if (input_pressed(BTN_L) || (input_pressed(BTN_LEFT))) set_tab((Tab)((app.tab + TAB_COUNT - 1) % TAB_COUNT));
  e = app_entry(app_row_entry(app.sel));
  if (open && e) {
    app.cur = (int)(e - app.entries);
    go(SCR_GAME);
    return;
  }
  if (input_pressed(BTN_SQUARE)) {
    int r = ime_open("Пошук: назва або ID гри", app.query);
    if (r < 0) app_log("keyboard: 0x%08X", r);
  }
  if (input_pressed(BTN_CIRCLE) && app.query[0]) app.query[0] = 0, app_relist();
  if (input_pressed(BTN_TRIANGLE)) filter_open = 1, filter_focus = (int)app.st.sort;
  if (input_pressed(BTN_SELECT)) app.back = SCR_CATALOG, app.help_tab = 0, go(SCR_HELP);
}

/* ======================= C game page ======================= */

static void steps_card(float x, float y, float w, const char *title, const char *const *steps, int n) {
  float h = 14 + 20 + 10 + n * 32;
  w_card(x, y, w, h);
  gfx_text(x + 16, y + 14, W_BOLD, 13, C_MUTED, title);
  for (int i = 0; i < n; i++) {
    float ry = y + 44 + i * 32;
    gfx_circle(x + 27, ry + 11, 11, C_RAISED);
    char num[4];
    snprintf(num, sizeof num, "%d", i + 1);
    gfx_text_c(x + 27, ry + 2, W_BOLD, 13, C_TEXT, num);
    gfx_text_fit(x + 50, ry + 1, w - 66, W_SEMI, 15, C_TEXT, steps[i]);
  }
}

/* ---- what ✕ does on a game page, for one game; shared by the page and the game picker ---- */

#define MAX_SIB 8

static int version_warn;                        /* the "other version" warning is open over the page */
typedef enum { PICK_NONE, PICK_MAIN, PICK_REMOVE, PICK_LAUNCH } Pick;
static Pick pick;                               /* the game picker is open over the page, for this */
static int pick_sel;

/* The game is here, and no build of the translation is for its APP_VER. */
static int other_version(const Entry *e) { return e->game && !e->variant && e->want; }

static const char *action_label(const Entry *e) {
  if (e->item->vpk && e->state == GS_CAN_INSTALL) return "Встановити";
  switch (e->state) {
  case GS_INSTALLED: return "Запустити";
  case GS_UNFINISHED: return "Завершити";
  case GS_REINSTALL: return "Відновити";
  case GS_UPDATE: return "Оновити";
  case GS_CAN_INSTALL: return "Встановити переклад";
  case GS_NEEDS_GAME_UPDATE:
  case GS_OTHER_BUILD:
  case GS_OUTDATED: return "Встановити все одно";
  default: return "Шукати знову";
  }
}

/* The action writes the translation: it needs the internet. */
static int action_installs(const Entry *e) {
  return e->state != GS_INSTALLED && e->state != GS_OTHER_REGION && e->state != GS_NOT_ON_CONSOLE &&
         !(e->state == GS_UNFINISHED && app.st.pending.op != OP_NONE);
}

static int action_ok(const Entry *e) { return !(app.offline && action_installs(e)); }

static void start_install(int i) {
  app_start_install(i);
  cancel_asked = 0;
  go(SCR_PROGRESS);
}

static void main_action(int i) {
  const Entry *e = app_entry(i);
  if (!e || !action_ok(e)) return;
  app.cur = i;
  if (e->state == GS_INSTALLED) app_log("launch %s: 0x%08X", e->game->tid, launch_game(e->game->tid));
  else if (e->state == GS_UNFINISHED && app.st.pending.op != OP_NONE) {
    app_start_resume();
    go(SCR_PROGRESS);
  } else if (e->state == GS_OTHER_REGION || e->state == GS_NOT_ON_CONSOLE) { /* look again */
    app_start_load();
    go(SCR_SPLASH);
  } else if (!app.chk.repatch_in_config && !e->item->vpk) go(SCR_CHECK);
  else if (other_version(e)) version_warn = 1;
  else start_install(i);
}

/* The games of this translation an action applies to. */
static int pick_candidates(const Entry *e, Pick k, const Entry **out) {
  const Entry *sib[MAX_SIB];
  int n = view_siblings(app.entries, app.nentries, e->item, sib, MAX_SIB), m = 0;
  for (int i = 0; i < n; i++)
    if (k != PICK_REMOVE || sib[i]->inst) out[m++] = sib[i];
  return m;
}

static int entry_index(const Entry *e) { return (int)(e - app.entries); }

static void do_pick(Pick k, const Entry *e) {
  int i = entry_index(e);
  if (k == PICK_MAIN) main_action(i);
  else if (k == PICK_REMOVE) app.cur = i, go(SCR_REMOVE);
  else app_log("launch %s: 0x%08X", e->game->tid, launch_game(e->game->tid));
}

/* With one game, act on it; with more, ask which. */
static void pick_or_do(const Entry *e, Pick k) {
  const Entry *c[MAX_SIB];
  int n = pick_candidates(e, k, c);
  if (n == 1) do_pick(k, c[0]);
  else if (n > 1) pick = k, pick_sel = 0;
}

#define TAP_PICK 1100

static void pick_dialog(void) {
  const Entry *e = cur_entry(), *c[MAX_SIB];
  int n = e ? pick_candidates(e, pick, c) : 0;
  if (n == 0) {
    pick = PICK_NONE;
    return;
  }
  if (pick_sel >= n) pick_sel = n - 1;
  const char *title = pick == PICK_REMOVE ? "З якої гри видалити переклад?" : pick == PICK_LAUNCH ? "Яку гру запустити?" : "Яку гру перекласти?";
  const float w = 560, row = 52, h = 22 + 34 + 12 + n * (row + 6) + 14 + 48 + 24, x = (SCR_W - w) / 2, y = (FOOTER_Y - h) / 2;
  input_clear_boxes();
  gfx_rect_a(0, 0, SCR_W, SCR_H, 0x08090C, 199);
  gfx_rrect(x - 1, y - 1, w + 2, h + 2, 21, C_LINE);
  gfx_rrect(x, y, w, h, 20, C_PANEL);
  gfx_text(x + 28, y + 22, W_XBOLD, 24, C_TEXT, title);
  for (int i = 0; i < n; i++) {
    float ry = y + 22 + 34 + 12 + i * (row + 6);
    char line[64];
    const char *region = region_name(tid_region(c[i]->game->tid));
    snprintf(line, sizeof line, "%s%s%s · гра %s", c[i]->game->tid, *region ? " · " : "", region, c[i]->game->app_ver);
    gfx_rrect(x + 28, ry, w - 56, row, 12, i == pick_sel ? C_ACCENT : C_RAISED);
    gfx_text_fit(x + 44, ry + 15, 250, W_BOLD, 15, i == pick_sel ? C_WHITE : C_TEXT, line);
    gfx_text_r(x + w - 44, ry + 17, W_SEMI, 13, i == pick_sel ? C_ACCENT_PALE : state_ink(c[i]->state), state_label(c[i]->state));
    input_box((int)(x + 28), (int)ry, (int)(w - 56), (int)row, 0, TAP_PICK + i);
  }
  const Entry *sel = c[pick_sel];
  int ok = pick != PICK_MAIN || action_ok(sel);
  const char *label = pick == PICK_REMOVE ? "Видалити" : pick == PICK_LAUNCH ? "Запустити гру" : action_label(sel);
  float bx = x + 28, by = y + h - 24 - 48;
  if (ok) bx += w_button(bx, by, BTN_PRIMARY, G_CROSS, label, BTN_CROSS, 0) + 10;
  w_button(bx, by, ok ? BTN_SECONDARY : BTN_PRIMARY, G_CIRCLE, "Скасувати", BTN_CIRCLE, 0);
  if (!ok) gfx_text_fit(bx + w_button_w(G_CIRCLE, "Скасувати") + 14, by + 15, x + w - 28 - bx - w_button_w(G_CIRCLE, "Скасувати") - 14, W_SEMI, 13, C_WARN, "Без інтернету встановлювати не можна.");
  Hint hints[] = {HINT(BTN_CROSS, G_CROSS, label), HINT(BTN_CIRCLE, G_CIRCLE, "Скасувати")};
  w_footer(ok ? hints : hints + 1, ok ? 2 : 1, NULL);

  if (input_repeat(BTN_DOWN) && pick_sel + 1 < n) pick_sel++;
  if (input_repeat(BTN_UP) && pick_sel > 0) pick_sel--;
  int tap = input_tapped_id(), go_on = ok && input_pressed(BTN_CROSS);
  if (tap >= TAP_PICK && tap < TAP_PICK + n) {
    if (tap - TAP_PICK == pick_sel) go_on = ok; /* a second tap on the chosen game acts */
    pick_sel = tap - TAP_PICK;
  }
  if (input_pressed(BTN_CIRCLE)) pick = PICK_NONE;
  else if (go_on) {
    Pick k = pick;
    pick = PICK_NONE;
    do_pick(k, sel);
  }
}

static void version_dialog(void) {
  const Entry *e = cur_entry();
  if (!e || !other_version(e)) {
    version_warn = 0;
    return;
  }
  char text[512];
  snprintf(text, sizeof text,
           "Переклад зроблено для версії гри %s, а на консолі %s. Спершу перевірю файли гри: якщо вони не підходять, нічого не зміню. "
           "Якщо підходять, переклад встановиться, але в грі можливі помилки. Його можна будь-коли видалити.",
           e->want->app_ver, e->game->app_ver);
  input_clear_boxes();
  gfx_rect_a(0, 0, SCR_W, SCR_H, 0x08090C, 199);
  float by = w_dialog_begin(G_BANG, C_WARN, "Інша версія гри", text, 0) + 20;
  float bx = w_dialog_x() + 28;
  bx += w_button(bx, by, BTN_PRIMARY, G_CROSS, "Перевірити й встановити", BTN_CROSS, 0) + 10;
  w_button(bx, by, BTN_SECONDARY, G_CIRCLE, "Скасувати", BTN_CIRCLE, 0);
  Hint h[] = {HINT(BTN_CROSS, G_CROSS, "Перевірити й встановити"), HINT(BTN_CIRCLE, G_CIRCLE, "Скасувати")};
  w_footer(h, 2, NULL);
  if (input_pressed(BTN_CIRCLE)) version_warn = 0;
  else if (input_pressed(BTN_CROSS)) {
    version_warn = 0;
    start_install(app.cur);
  }
}

static void scr_game(void) {
  const Entry *e = cur_entry();
  if (!e) {
    go(SCR_CATALOG);
    return;
  }
  const CatItem *it = e->item;
  w_game_header(it);
  float lx = 26, lw = SCR_W - 26 - 330 - 22 - 26, rx = SCR_W - 26 - 330, rw = 330, y = 192;
  /* the description scrolls by whole lines; back to its top for another game */
  static int desc_top, desc_of = -1, desc_drag;
  if (desc_of != app.cur) desc_top = desc_drag = 0, desc_of = app.cur; /* a dialog stays: picking another game opens its page */
  int desc_max = 0;
  const Entry *sib[MAX_SIB];
  int nsib = view_siblings(app.entries, app.nentries, it, sib, MAX_SIB), ninst = 0;
  for (int i = 0; i < nsib; i++) ninst += sib[i]->inst != NULL;

  /* left: status chip, meta, what is translated */
  char chip[80], v1[16], v2[16];
  if (e->state == GS_UPDATE) {
    fmt_version(e->inst->version, v1, sizeof v1), fmt_version(it->version, v2, sizeof v2);
    snprintf(chip, sizeof chip, "Є оновлення %s → %s", v1, v2);
  } else row_label(e, chip, sizeof chip);
  w_chip(lx, y, chip, state_ink(e->state), 13, W_BOLD, 10, 4);
  char meta[160];
  if (nsib > 1) { /* which one ✕ acts on is asked then */
    int n = snprintf(meta, sizeof meta, "На консолі %d %s:", nsib, nsib < 5 ? "гри" : "ігор");
    for (int i = 0; i < nsib && n < (int)sizeof meta; i++) n += snprintf(meta + n, sizeof meta - n, "%s %s", i ? "," : "", sib[i]->game->tid);
  } else game_meta(e, meta, sizeof meta);
  gfx_text_fit(lx, y + 36, lw, W_REG, 14, C_MUTED, meta);
  float cy = y + 66;

  /* no build for the game as it is: the game is too old (it can be updated) or too new */
  int blocked = e->state == GS_NEEDS_GAME_UPDATE || e->state == GS_OTHER_BUILD || e->state == GS_OUTDATED;
  int game_older = blocked && e->want && strcmp(e->want->app_ver, e->game->app_ver) > 0;
  if (game_older) {
    static const char *steps[] = {"Вийдіть на головний екран і торкніться гри.", "Натисніть … у куті LiveArea → «Перевірити оновлення».",
                                  "Поверніться сюди й натисніть «Перевірити знову».", "Або скачайте останню версію гри з PKGj"};
    steps_card(lx, cy, lw, "Як оновити гру", steps, 4);
  } else if (blocked) {
    char text[512];
    if (e->state == GS_OUTDATED)
      snprintf(text, sizeof text, "Переклад встановлено для версії гри %s, а зараз на консолі %s. Для неї перекладу ще немає.\n"
               "Можна спробувати встановити його ще раз або видалити, щоб файли не заважали грі. Збереження залишаться.", e->inst->app_ver, e->game->app_ver);
    else
      snprintf(text, sizeof text, "Переклад зроблено для версії гри %s, а на консолі новіша: %s. Для неї перекладу ще немає.\n"
               "Можна спробувати встановити: спершу перевірю, чи підходять файли гри.", e->want ? e->want->app_ver : "?", e->game->app_ver);
    w_card(lx, cy, lw, FOOTER_Y - 16 - cy);
    gfx_text(lx + 16, cy + 14, W_BOLD, 13, C_MUTED, e->state == GS_OUTDATED ? "Що сталося" : "Чому не можна встановити");
    float ty = cy + 42 + gfx_text_wrap(lx + 16, cy + 42, lw - 32, 5, 22, W_REG, 15, C_TEXT, text);
    gfx_text_wrap(lx + 16, ty + 10, lw - 32, 2, 21, W_SEMI, 14, C_ACCENT_TEXT, "Напишіть нам у t.me/side_quest_ua, яка у вас версія гри.");
  } else if (!e->game && !it->vpk) {
    /* exactly which game to look for: title id, region, version */
    NeededGame need[3];
    int nn = view_needed_games(it, need, 3);
    w_card(lx, cy, lw, FOOTER_Y - 16 - cy);
    gfx_text(lx + 16, cy + 14, W_BOLD, 13, C_MUTED, nn > 1 ? "Підійде будь-яка з цих ігор" : "Яка гра потрібна");
    float gy = cy + 42;
    for (int i = 0; i < nn; i++, gy += 52) {
      char line[128];
      float tx = lx + 16 + gfx_text(lx + 16, gy, W_XBOLD, 20, C_TEXT, need[i].tid) + 12;
      w_chip(tx, gy + 1, region_name(need[i].region), C_ACCENT_TEXT, 13, W_BOLD, 10, 3);
      snprintf(line, sizeof line, need[i].needs_update ? "Версія гри %s: після встановлення оновіть гру" : "Версія гри %s", need[i].versions);
      gfx_text_fit(lx + 16, gy + 28, lw - 32, W_REG, 14, C_MUTED, line);
    }
    if (nn < 3)
      gfx_text_wrap(lx + 16, gy + 6, lw - 32, 2, 21, W_SEMI, 14, C_WARN,
                    "Title ID має збігатися повністю. Та сама гра з іншого регіону має інший ID, і переклад до неї не підійде.");
  } else {
    int update = e->state == GS_UPDATE && it->changelog && *it->changelog;
    w_card(lx, cy, lw, FOOTER_Y - 16 - cy);
    char head[64];
    if (update) snprintf(head, sizeof head, "Що змінилось у %s", (fmt_version(it->version, v2, sizeof v2), v2));
    gfx_text(lx + 16, cy + 14, W_BOLD, 13, C_MUTED, update ? head : "Що перекладено");
    float ty = cy + 40;
    if (!update) {
      char chips[3][32];
      int nc = 0;
      if (it->text_pct >= 100) snprintf(chips[nc++], 32, "Увесь текст");
      else if (it->text_pct > 0) snprintf(chips[nc++], 32, "Текст %d%%", it->text_pct);
      if (it->textures_pct > 0) snprintf(chips[nc++], 32, "Текстури %d%%", it->textures_pct);
      if (it->voice) snprintf(chips[nc++], 32, "Озвучення");
      float cx = lx + 16;
      for (int k = 0; k < nc; k++) cx += w_chip(cx, ty, chips[k], C_TEXT, 14, W_SEMI, 12, 6) + 8;
      if (nc) ty += 44;
    }
    /* authors, one per line, at the bottom of the card */
    char auth[4][256];
    int na = 0;
    for (const char *p = it->authors; p && *p && na < 4;) {
      size_t len = strcspn(p, "\n");
      snprintf(auth[na++], sizeof auth[0], "%.*s", (int)len, p);
      p += len;
      if (*p) p++;
    }
    float bottom = FOOTER_Y - 16 - 14 - na * 19 - (na ? 10 : 0);
    int lines = (int)((bottom - ty) / 21);
    if (lines > 0) {
      int total = gfx_text_wrap_from(lx + 16, ty, lw - 32, desc_top, lines, 21, W_REG, 14, update ? C_TEXT : C_MUTED, update ? it->changelog : it->description);
      desc_max = total > lines ? total - lines : 0;
      if (desc_top > desc_max) desc_top = desc_max;
      if (desc_max) { /* a thin bar at the card's right edge */
        float th = lines * 21.0f, bh = th * lines / total;
        gfx_rrect(lx + lw - 9, ty, 3, th, 1.5f, C_RAISED);
        gfx_rrect(lx + lw - 9, ty + (th - bh) * desc_top / desc_max, 3, bh, 1.5f, C_MUTED);
      }
    }
    for (int k = 0; k < na; k++) gfx_text_fit(lx + 16, FOOTER_Y - 16 - 14 - (na - k) * 19, lw - 32, W_REG, 13, C_DIM, auth[k]);
  }

  /* right: checks and the main action */
  Hint h[6];
  int nh = 0;
  float ry = y;
  char a[96], b[96];
  const char *action = NULL;
  Glyph action_glyph = G_CROSS;
  int can_act = 1;
  if (it->vpk && (e->state == GS_CAN_INSTALL || e->state == GS_UPDATE)) {
    int64_t need = 3 * it->vpk_size; /* the download, its unpacked copy, the program (vita.c) */
    int space_ok = app.chk.free_bytes < 0 || app.chk.free_bytes >= need;
    char n1[24], n2[24], d[24];
    sz(need, n1), sz(app.chk.free_bytes, n2), sz(it->vpk_size, d);
    snprintf(a, sizeof a, "Завантаження %s", d);
    snprintf(b, sizeof b, "Потрібно %s, вільно %s", n1, n2);
    w_card(rx, ry, rw, 44 + w_status_row_h("x") + 8 + w_status_row_h(NULL) + 8 + w_status_row_h(b) + 14);
    gfx_text(rx + 16, ry + 14, W_BOLD, 13, C_MUTED, e->state == GS_UPDATE ? "Оновлення" : "Перед встановленням");
    float sy = ry + 44;
    sy += w_status_row(rx + 16, sy, rw - 32, MARK_OK, "Окрема програма", "З’явиться на головному екрані") + 8;
    sy += w_status_row(rx + 16, sy, rw - 32, MARK_OK, a, NULL) + 8;
    w_status_row(rx + 16, sy, rw - 32, space_ok ? MARK_OK : MARK_ERR, space_ok ? "Місця досить" : "Не вистачає місця", b);
    action = e->state == GS_UPDATE ? "Оновити" : "Встановити";
    can_act = action_ok(e);
  } else if (it->vpk) { /* installed */
    w_card(rx, ry, rw, 44 + w_status_row_h(NULL) + 8 + w_status_row_h("x") + 14);
    gfx_text(rx + 16, ry + 14, W_BOLD, 13, C_MUTED, "Стан");
    float sy = ry + 44 + w_status_row(rx + 16, ry + 44, rw - 32, MARK_OK, "Програму встановлено", NULL) + 8;
    w_status_row(rx + 16, sy, rw - 32, MARK_OK, "Видалити", "Утримуйте її значок на головному екрані");
    action = "Запустити";
  } else if (e->state == GS_CAN_INSTALL || e->state == GS_REINSTALL || e->state == GS_UNFINISHED) {
    int64_t need = e->variant ? e->variant->space : 0;
    int space_ok = app.chk.free_bytes < 0 || app.chk.free_bytes >= need;
    char n1[24], n2[24];
    sz(need, n1), sz(app.chk.free_bytes, n2);
    snprintf(b, sizeof b, "Потрібно %s, вільно %s", n1, n2);
    const int gap = 8;
    float ch = 44 + w_status_row_h(e->state == GS_CAN_INSTALL ? where(e->game) : "x") + gap + w_status_row_h(app.chk.repatch_loaded ? NULL : "x") + gap +
               w_status_row_h(b) + 14;
    if (e->state == GS_CAN_INSTALL) ch += w_status_row_h(e->game->has_patch ? "x" : NULL) + gap;
    w_card(rx, ry, rw, ch);
    gfx_text(rx + 16, ry + 14, W_BOLD, 13, C_MUTED, e->state == GS_CAN_INSTALL ? "Перед встановленням" : "Стан");
    float sy = ry + 44;
    if (e->state == GS_REINSTALL) sy += w_status_row(rx + 16, sy, rw - 32, MARK_WARN, "Гру оновлено або файли зникли", "Встановіть переклад ще раз") + gap;
    else if (e->state == GS_UNFINISHED) sy += w_status_row(rx + 16, sy, rw - 32, MARK_WARN, "Попередню операцію перервано", "Завершіть її або видаліть переклад") + gap;
    else sy += w_status_row(rx + 16, sy, rw - 32, MARK_OK, "Гру знайдено", where(e->game)) + gap;
    snprintf(a, sizeof a, "Гра %s", e->game->app_ver);
    if (e->state == GS_CAN_INSTALL) sy += w_status_row(rx + 16, sy, rw - 32, MARK_OK, a, e->game->has_patch ? "З оновленням" : NULL) + gap;
    sy += w_status_row(rx + 16, sy, rw - 32, app.chk.repatch_loaded ? MARK_OK : MARK_WARN, app.chk.repatch_loaded ? "rePatch працює" : "rePatch не працює",
                       app.chk.repatch_loaded ? NULL : "Встановіть його на екрані перевірки") + gap;
    w_status_row(rx + 16, sy, rw - 32, space_ok ? MARK_OK : MARK_ERR, space_ok ? "Місця досить" : "Не вистачає місця", b);
    action = e->state == GS_CAN_INSTALL ? "Встановити переклад" : e->state == GS_UNFINISHED ? "Завершити" : "Відновити";
    can_act = action_ok(e);
  } else if (e->state == GS_INSTALLED || e->state == GS_UPDATE) {
    w_card(rx, ry, rw, 112);
    gfx_text(rx + 16, ry + 14, W_BOLD, 13, C_MUTED, e->state == GS_UPDATE ? "Оновлення" : "Стан");
    if (e->state == GS_UPDATE) {
      char d[24];
      sz(variant_download(e->variant), d);
      snprintf(a, sizeof a, "Завантаження %s", d);
      w_status_row(rx + 16, ry + 44, rw - 32, MARK_OK, a, NULL);
      w_status_row(rx + 16, ry + 78, rw - 32, MARK_OK, "Збереження не зачіпаються", NULL);
      action = "Оновити";
      can_act = action_ok(e);
    } else {
      w_status_row(rx + 16, ry + 44, rw - 32, MARK_OK, "Переклад на місці", NULL);
      snprintf(a, sizeof a, "Гра %s", e->game->app_ver);
      w_status_row(rx + 16, ry + 78, rw - 32, MARK_OK, a, NULL);
      action = "Запустити";
    }
  } else if (blocked) {
    w_card(rx, ry, rw, 150);
    gfx_text(rx + 16, ry + 14, W_BOLD, 13, C_MUTED, e->inst ? "Стан" : "Перед встановленням");
    w_status_row(rx + 16, ry + 44, rw - 32, MARK_OK, "Гру знайдено", where(e->game));
    snprintf(a, sizeof a, "Потрібна гра %s", e->want ? e->want->app_ver : "?");
    snprintf(b, sizeof b, "На консолі %s", e->game->app_ver);
    w_status_row(rx + 16, ry + 92, rw - 32, MARK_WARN, a, b);
    action = action_label(e);
    can_act = action_ok(e);
  } else if (e->state == GS_OTHER_REGION) {
    const char *region = region_name(tid_region(e->other->tid));
    snprintf(b, sizeof b, "%s%s%s · гра %s", e->other->tid, *region ? " · " : "", region, e->other->app_ver);
    w_card(rx, ry, rw, 176);
    gfx_text(rx + 16, ry + 14, W_BOLD, 13, C_MUTED, "На консолі");
    w_status_row(rx + 16, ry + 44, rw - 32, MARK_WARN, "Гра іншого регіону", b);
    gfx_text_wrap(rx + 16, ry + 96, rw - 32, 3, 21, W_REG, 14, C_MUTED, "Переклад до неї не підійде. Потрібна гра з Title ID, вказаним ліворуч.");
    action = "Шукати знову";
  } else { /* not on the console */
    static const char *steps[] = {"Встановіть гру з таким Title ID", "Можна знайти в PKGj", "Вставте картку або встановіть її", "Натисніть «Шукати знову»"};
    steps_card(rx, ry, rw, "Що зробити", steps, 4);
    action = "Шукати знову";
  }
  if (nsib > 1) { /* the same action for every game keeps its name; ✕ asks which game */
    int same = 1;
    for (int i = 1; i < nsib; i++) same &= strcmp(action_label(sib[i]), action_label(sib[0])) == 0;
    action = same ? action_label(sib[0]) : "Вибрати гру";
    can_act = 1;
  }
  int any_inst = ninst > 0 && !it->vpk; /* a program is removed in the system's menu */
  float by = FOOTER_Y - 16 - 48;
  if (action) {
    float bx = rx;
    if (can_act) bx += w_button(rx, by, BTN_PRIMARY, action_glyph, action, BTN_CROSS, 0) + 10;
    else gfx_text_wrap(rx, by, rw, 2, 20, W_SEMI, 13, C_WARN, "Без інтернету встановлювати не можна.");
    if (can_act) h[nh++] = HINT(BTN_CROSS, G_CROSS, action);
    /* beside the action; above it when there is no room or the explanation takes the row */
    if (any_inst) {
      int beside = can_act && bx + w_button_w(G_SQUARE, "Видалити") <= rx + rw;
      w_button(beside ? bx : rx, beside ? by : by - 58, BTN_SECONDARY, G_SQUARE, "Видалити", BTN_SQUARE, 0);
    }
  } else if (any_inst) w_button(rx, by, BTN_SECONDARY, G_SQUARE, "Видалити переклад", BTN_SQUARE, 0);
  if (any_inst) h[nh++] = HINT(BTN_SQUARE, G_SQUARE, "Видалити");
  if (e->state == GS_UPDATE) h[nh++] = HINT(BTN_TRIANGLE, G_TRIANGLE, "Запустити гру");
  else if (game_older) h[nh++] = HINT(BTN_TRIANGLE, G_TRIANGLE, "Перевірити знову");
  if (it->nshots) h[nh++] = HINT_KEY(BTN_R, "R", "Скріншоти");
  if (desc_max) h[nh++] = HINT_KEY(BTN_DOWN, "↑↓", "Опис");
  h[nh++] = HINT(BTN_CIRCLE, G_CIRCLE, "Назад");
  w_footer(h, nh, NULL);

  if (pick) { /* over the page: only the dialog reacts */
    pick_dialog();
    return;
  }
  if (version_warn) {
    version_dialog();
    return;
  }

  /* D-pad or a finger scrolls the description */
  if (input_repeat(BTN_DOWN) && desc_top < desc_max) desc_top++;
  if (input_repeat(BTN_UP) && desc_top > 0) desc_top--;
  desc_drag += input_drag_dy();
  for (; desc_drag <= -21; desc_drag += 21)
    if (desc_top < desc_max) desc_top++;
  for (; desc_drag >= 21; desc_drag -= 21)
    if (desc_top > 0) desc_top--;

  if (input_pressed(BTN_CROSS) && can_act && action) {
    if (nsib > 1) pick = PICK_MAIN, pick_sel = 0;
    else main_action(app.cur);
  }
  if (input_pressed(BTN_TRIANGLE) && e->state == GS_UPDATE) pick_or_do(e, PICK_LAUNCH);
  else if (input_pressed(BTN_TRIANGLE) && game_older) {
    app_start_load();
    go(SCR_SPLASH);
  }
  if (input_pressed(BTN_SQUARE) && any_inst) pick_or_do(e, PICK_REMOVE);
  if (input_pressed(BTN_R) && it->nshots) app.shot = 0, go(SCR_GALLERY);
  if (input_pressed(BTN_CIRCLE)) go(SCR_CATALOG);
}

/* ======================= C6 gallery ======================= */

static void scr_gallery(void) {
  const Entry *e = cur_entry();
  if (!e || !e->item->nshots) {
    go(SCR_GAME);
    return;
  }
  const CatItem *it = e->item;
  if (app.shot >= it->nshots) app.shot = it->nshots - 1;
  Tex *t = img_get(&it->shots[app.shot], 0);
  if (t) gfx_image_fit(t, 0, 0, SCR_W, FOOTER_Y);
  else gfx_text_c(SCR_W / 2.0f, 220, W_REG, 15, C_MUTED, "Завантажую…");
  char pos[16];
  snprintf(pos, sizeof pos, "%d / %d", app.shot + 1, it->nshots);
  int pw = gfx_text_w(W_BOLD, 13, pos) + 24;
  gfx_rrect(SCR_W - 18 - pw, 16, pw, 30, 15, C_PANEL);
  gfx_text(SCR_W - 18 - pw + 12, 22, W_BOLD, 13, C_TEXT, pos);
  const char *caption = it->shots[app.shot].path;
  Hint h[] = {HINT_KEY(BTN_R, "L/R", "Гортати"), HINT(BTN_CIRCLE, G_CIRCLE, "Назад")};
  w_footer(h, 2, caption && *caption ? caption : it->title); /* in the footer, so it covers none of the picture */
  if ((input_pressed(BTN_R) || input_repeat(BTN_RIGHT)) && app.shot + 1 < it->nshots) app.shot++;
  if ((input_pressed(BTN_L) || input_repeat(BTN_LEFT)) && app.shot > 0) app.shot--;
  if (input_pressed(BTN_CIRCLE)) go(SCR_GAME);
}

/* ======================= D1/D2 progress ======================= */

static void scr_progress(void) {
  const Job *j = &app.job;
  const CatItem *it = j->item;
  w_game_header(it);
  float lx = 26, lw = SCR_W - 26 - 330 - 22 - 26, rx = SCR_W - 26 - 330, y = 192;
  int program = it && it->vpk;
  const char *chip = rollback ? "Скасовую" : j->kind == JOB_REMOVE ? "Видаляю переклад" : j->kind == JOB_RESUME ? "Завершую" : program ? (j->update ? "Оновлюю програму" : "Встановлюю програму")
                     : j->update ? "Оновлюю переклад" : "Встановлюю переклад";
  w_chip(lx, y, chip, C_ACCENT_TEXT, 13, W_BOLD, 10, 4);
  const Entry *e = cur_entry();
  if (e && e->item == it) {
    char meta[160];
    game_meta(e, meta, sizeof meta);
    gfx_text_fit(lx, y + 36, lw, W_REG, 14, C_MUTED, meta);
  }

  /* the current step of the current file, as the design shows it ("Файл 1 з 2") */
  float frac = j->total ? (float)j->done / (float)j->total : 0;
  if (j->stage == STAGE_FINISH) frac = 1;
  const CatVariant *v = j->variant;
  float cy = y + 66;
  w_card(lx, cy, lw, 106);
  const char *what = j->stage == STAGE_DOWNLOAD ? "Завантаження…" : j->stage == STAGE_APPLY ? "Застосування перекладу…" : j->stage == STAGE_FINISH ? "Перевірка файлів…" : !v && j->kind == JOB_INSTALL ? "Перевірка файлів гри…" : "Підготовка…";
  if (j->kind == JOB_REMOVE) what = "Повертаю гру як була…";
  if (program) what = j->stage == STAGE_DOWNLOAD ? "Завантаження…" : j->stage == STAGE_APPLY ? "Розпаковування…" : j->stage == STAGE_FINISH ? "Встановлення в систему…" : "Підготовка…";
  gfx_text(lx + 18, cy + 18, W_BOLD, 16, C_TEXT, what);
  char pct[8];
  snprintf(pct, sizeof pct, "%d%%", (int)(frac * 100));
  gfx_text_r(lx + lw - 18, cy + 10, W_XBOLD, 24, C_ACCENT_TEXT, pct);
  w_bar(lx + 18, cy + 52, lw - 36, frac);
  char left[96] = "", eta[48] = "";
  if (v && j->nfiles) {
    const char *path = v->files[j->file < v->nfiles ? j->file : v->nfiles - 1].path;
    const char *base = strrchr(path, '/');
    snprintf(left, sizeof left, "Файл %d з %d · %s", j->file + 1, j->nfiles, base ? base + 1 : path);
  }
  if ((j->stage == STAGE_DOWNLOAD || (j->stage == STAGE_PREPARE && !v) || (program && j->stage == STAGE_APPLY)) && j->total) {
    char a[24], b[24];
    sz((int64_t)j->done, a), sz((int64_t)j->total, b);
    snprintf(eta, sizeof eta, "%s з %s", a, b);
  }
  if (!program && j->stage == STAGE_APPLY && j->done > (1 << 20) && j->total) {
    double el = (now_ms() - j->stage_ms) / 1000.0, rate = j->done / (el > 0.1 ? el : 0.1);
    double rest = (double)(j->total - j->done) / rate;
    for (int i = j->file + 1; v && i < v->nfiles; i++) rest += v->files[i].dst_size / rate;
    fmt_duration((uint32_t)rest, eta, sizeof eta);
  }
  gfx_text_fit(lx + 18, cy + 74, lw - 140, W_REG, 13, C_MUTED, left);
  gfx_text_r(lx + lw - 18, cy + 74, W_REG, 13, C_MUTED, eta);
  gfx_text_wrap(lx, cy + 122, lw, 3, 21, W_REG, 14, C_MUTED,
                program ? "Не вимикайте консоль і не закривайте UA Hub, поки програма встановлюється."
                        : "Не вимикайте консоль і не закривайте UA Hub. Якщо вимкнеться живлення, при наступному запуску продовжу з того самого місця.");

  /* steps */
  w_card(rx, y, 330, 186);
  gfx_text(rx + 16, y + 14, W_BOLD, 13, C_MUTED, "Кроки");
  static const char *names[] = {"Перевірка консолі", "Завантаження", "Застосування", "Перевірка файлів"};
  static const char *program_names[] = {"Перевірка консолі", "Завантаження", "Розпаковування", "Встановлення в систему"};
  for (int s = 0; s < 4; s++) {
    Mark m = s < j->stage ? MARK_OK : s == j->stage ? MARK_NEXT : MARK_TODO;
    char t[64];
    if (s == 1 && (v || program)) {
      char d[24];
      sz(program ? it->vpk_size : variant_download(v), d);
      snprintf(t, sizeof t, "%s · %s", program_names[s], d);
    } else if (program) {
      snprintf(t, sizeof t, "%s", program_names[s]);
    } else if (s == 1 && v) {
      char d[24];
      sz(variant_download(v), d);
      snprintf(t, sizeof t, "%s · %s", names[s], d);
    } else snprintf(t, sizeof t, "%s", names[s]);
    w_status_row(rx + 16, y + 44 + s * 34, 298, m, t, NULL);
  }

  int cancellable = (j->kind == JOB_INSTALL || j->kind == JOB_RESUME) && !rollback && !j->cancel && !(program && j->stage == STAGE_FINISH);
  if (cancel_asked && cancellable) {
    gfx_rect_a(0, 0, SCR_W, SCR_H, 0x08090C, 199);
    const char *text = program  ? "Завантажене буде прибрано, програму не буде змінено."
                       : j->update ? "Переклад лишиться незавершеним: потім його можна завершити або видалити."
                                   : "Усе завантажене й записане буде прибрано. Гра залишиться такою, як була.";
    float by = w_dialog_begin(G_BANG, C_WARN, j->update ? "Зупинити оновлення?" : "Скасувати встановлення?", text, 0) + 20;
    float bx = w_dialog_x() + 28;
    bx += w_button(bx, by, BTN_PRIMARY, G_CROSS, "Так, скасувати", BTN_CROSS, 0) + 10;
    w_button(bx, by, BTN_SECONDARY, G_CIRCLE, "Продовжити", BTN_CIRCLE, 0);
    if (input_pressed(BTN_CROSS)) app.job.cancel = 1, cancel_asked = 0;
    if (input_pressed(BTN_CIRCLE)) cancel_asked = 0;
    return;
  }
  if (cancellable) {
    Hint h[] = {HINT(BTN_CIRCLE, G_CIRCLE, "Скасувати")};
    w_footer(h, 1, NULL);
    if (input_pressed(BTN_CIRCLE)) cancel_asked = 1;
  } else {
    w_footer(NULL, 0, j->cancel || rollback ? "Скасовую…" : NULL);
  }
}

/* ======================= D3/D5 done ======================= */

static void scr_done(void) {
  const Entry *e = cur_entry();
  const CatItem *it = app.job.item ? app.job.item : e ? e->item : NULL;
  float cx = SCR_W / 2.0f;
  gfx_circle(cx, 140, 36, C_OK);
  gfx_glyph(G_CHECK, cx, 140, 30, C_BG);
  char title[160], text[400], freed[24], hint[300] = "";
  if (app.removed) {
    sz(app.freed, freed);
    snprintf(title, sizeof title, "Переклад видалено");
    snprintf(text, sizeof text, "%s знову в оригіналі. Звільнено %s.", it ? it->title : "Гра", freed);
  } else if (it && it->vpk) {
    snprintf(title, sizeof title, "%s", it->title);
    snprintf(text, sizeof text, "Програму встановлено. Її значок тепер на головному екрані.");
  } else {
    snprintf(title, sizeof title, "%s українською", it ? it->title : "Гра");
    snprintf(text, sizeof text, "Переклад встановлено.");
    if (it && it->hint && *it->hint) {
      size_t n = strlen(it->hint);
      int ends = strchr(".!?…", it->hint[n - 1]) != NULL;
      snprintf(hint, sizeof hint, "Підказка: %s%s", it->hint, ends ? "" : ".");
    }
  }
  gfx_text_c(cx, 196, W_XBOLD, 30, C_TEXT, title);
  float ty = 250;
  ty += gfx_text_wrap_c(cx, ty, 600, 3, 22, W_REG, 15, C_MUTED, text);
  if (hint[0]) ty += 6 + gfx_text_wrap_c(cx, ty + 6, 600, 3, 22, W_SEMI, 15, C_TEXT, hint);
  if (!app.removed && !app.chk.repatch_loaded && !(it && it->vpk)) ty += 6 + gfx_text_wrap_c(cx, ty + 6, 600, 2, 22, W_SEMI, 15, C_WARN, "rePatch ще не працює: перезавантажте консоль перед грою.");
  int can_launch = !app.removed && e && e->game;
  const char *launch = it && it->vpk ? "Запустити" : "Запустити гру";
  float bw = (can_launch ? w_button_w(G_CROSS, launch) + 10 : 0) + w_button_w(G_CIRCLE, "До каталогу");
  float bx = cx - bw / 2, by = ty + 32;
  if (can_launch) bx += w_button(bx, by, BTN_PRIMARY, G_CROSS, launch, BTN_CROSS, 0) + 10;
  w_button(bx, by, can_launch ? BTN_SECONDARY : BTN_PRIMARY, can_launch ? G_CIRCLE : G_CROSS, "До каталогу", can_launch ? BTN_CIRCLE : BTN_CROSS, 0);
  Hint h[] = {HINT(BTN_CROSS, G_CROSS, launch), HINT(BTN_CIRCLE, G_CIRCLE, "До каталогу")};
  Hint h2[] = {HINT(BTN_CROSS, G_CROSS, "До каталогу")};
  if (can_launch) w_footer(h, 2, NULL);
  else w_footer(h2, 1, NULL);
  if (can_launch && input_pressed(BTN_CROSS)) app_log("launch %s: 0x%08X", e->game->tid, launch_game(e->game->tid));
  else if ((!can_launch && input_pressed(BTN_CROSS)) || (can_launch && input_pressed(BTN_CIRCLE))) go(SCR_CATALOG);
}

/* ======================= D4 remove ======================= */

static void scr_remove(void) {
  const Entry *e = cur_entry();
  if (!e || !e->inst) {
    go(SCR_GAME);
    return;
  }
  w_dialog_backdrop(e->item);
  char text[400], freed[24];
  int64_t bytes = 0;
  for (int i = 0; i < e->inst->nfiles; i++) bytes += e->inst->files[i].size;
  sz(bytes, freed);
  const Entry *sib[2];
  char game[96];
  const char *region = region_name(tid_region(e->game ? e->game->tid : e->inst->tid));
  if (view_siblings(app.entries, app.nentries, e->item, sib, 2) > 1) /* which of its games */
    snprintf(game, sizeof game, "%s (%s%s%s)", e->item->title, e->inst->tid, *region ? ", " : "", region);
  else snprintf(game, sizeof game, "%s", e->item->title);
  snprintf(text, sizeof text, "%s знову буде в оригіналі. Гра й збереження залишаться, звільниться %s. Встановити знову можна будь-коли.", game, freed);
  float by = w_dialog_begin(G_BANG, C_ERR, "Видалити переклад?", text, 0) + 20;
  float bx = w_dialog_x() + 28;
  float fill = input_held(BTN_CROSS) ? input_held_ms(BTN_CROSS) / 2000.0f : 0;
  bx += w_button(bx, by, BTN_DANGER_HOLD, G_CROSS, "Утримуйте 2 с, щоб видалити", BTN_CROSS, fill) + 10;
  w_button(bx, by, BTN_SECONDARY, G_CIRCLE, "Скасувати", BTN_CIRCLE, 0);
  if (fill >= 1) {
    app.freed = bytes;
    app_start_remove(app.cur);
    go(SCR_PROGRESS);
  }
  if (input_pressed(BTN_CIRCLE)) go(SCR_GAME);
}

/* ======================= E errors ======================= */

static void scr_error(void) {
  const Job *j = &app.job;
  const Entry *e = cur_entry();
  w_dialog_backdrop(j->item ? j->item : e ? e->item : NULL);
  char text[512], code[40], extra1[96] = "", extra2[96] = "";
  const char *title = app.error_title[0] ? app.error_title : "Щось пішло не так";
  snprintf(text, sizeof text, "%s", app.error_text);
  snprintf(code, sizeof code, "%s", install_code_name(j->code));
  int is_job = app.error_title[0] == 0;
  ErrKind k = is_job ? error_kind(j->code) : ERRK_OTHER;
  if (is_job) {
    char a[24], b[24];
    switch (k) {
    case ERRK_NET:
      title = "Обірвався інтернет";
      snprintf(text, sizeof text, "Нічого не втрачено: продовжу з того самого місця, щойно з’явиться Wi-Fi.");
      break;
    case ERRK_SPACE:
      title = "Не вистачає місця";
      sz(j->item && j->item->vpk ? 3 * j->item->vpk_size : j->variant ? j->variant->space : 0, a), sz(app.chk.free_bytes, b);
      snprintf(text, sizeof text, "%s потрібно %s на картці пам’яті, вільно %s. Видаліть непотрібні ігри чи відео в Керуванні вмістом і спробуйте знову.",
               j->item && j->item->vpk ? "Програмі" : "Перекладу", a, b);
      snprintf(extra1, sizeof extra1, "Потрібно\t%s", a);
      snprintf(extra2, sizeof extra2, "Вільно на ux0:\t%s", b);
      break;
    case ERRK_VERSION:
      title = "Переклад не підходить до цієї версії гри";
      snprintf(text, sizeof text, "Файли гри відрізняються від тих, з яких зроблено переклад, тому його не встановлено. Гру не змінено. "
               "Оновіть гру до версії, вказаної в хабі, або напишіть нам у " HUB_TELEGRAM ", яка у вас версія.");
      snprintf(extra1, sizeof extra1, "Гра\t%s %s", j->game ? j->game->tid : "", j->game ? j->game->app_ver : "");
      break;
    case ERRK_FILES:
      title = "Файли гри не збіглися";
      snprintf(text, sizeof text, "Схоже, гру змінив інший мод, або це інша версія. Переклад не встановлено, гру не змінено. Якщо стоїть інший мод для цієї гри, вимкніть його й спробуйте знову.");
      snprintf(extra1, sizeof extra1, "Файл\t%s", j->res.detail);
      break;
    default:
      title = j->kind == JOB_REMOVE ? "Не вдалося видалити переклад" : j->item && j->item->vpk ? "Не вдалося встановити програму" : "Не вдалося встановити переклад";
      snprintf(text, sizeof text, "Спробуйте ще раз. Якщо не допоможе, сфотографуйте цей екран і надішліть у " HUB_TELEGRAM ".");
      snprintf(extra1, sizeof extra1, "Деталі\t%s", j->res.detail);
      break;
    }
    if (!extra2[0]) snprintf(extra2, sizeof extra2, "ID установки\t%s", app.st.install_id);
  }
  int rows = 1 + (extra1[0] != 0) + (extra2[0] != 0);
  float extra_h = is_job ? 24 + rows * 18.0f : 0;
  float y = w_dialog_begin(G_BANG, k == ERRK_NET ? C_WARN : C_ERR, title, text, extra_h);
  float x = w_dialog_x() + 28, w = 560 - 56;
  if (is_job) {
    gfx_rrect(x, y, w, extra_h, 12, C_BG);
    const char *rowsv[3] = {NULL, extra1, extra2};
    char first[64];
    snprintf(first, sizeof first, "Код\t%s", code);
    rowsv[0] = first;
    float ry = y + 12;
    for (int i = 0; i < 3; i++) {
      if (!rowsv[i] || !rowsv[i][0]) continue;
      char l[96];
      snprintf(l, sizeof l, "%s", rowsv[i]);
      char *tab = strchr(l, '\t');
      if (tab) *tab = 0;
      gfx_text(x + 14, ry, W_REG, 12, C_MUTED, l);
      if (tab) gfx_text_r(x + w - 14, ry, W_SEMI, 12, i == 0 ? C_ERR : C_TEXT, tab + 1);
      ry += 18;
    }
  }
  float by = y + extra_h + 20;
  int net = is_job && k == ERRK_NET;
  int retry = is_job && j->kind != JOB_LOAD && k != ERRK_VERSION; /* the game's files will not change by trying again */
  float bx = x;
  if (retry) bx += w_button(bx, by, BTN_PRIMARY, G_CROSS, net ? "Продовжити" : "Спробувати знову", BTN_CROSS, 0) + 10;
  w_button(bx, by, retry ? BTN_SECONDARY : BTN_PRIMARY, G_CIRCLE, net && !j->update ? "Скасувати встановлення" : "Назад", BTN_CIRCLE, 0);
  if (retry && input_pressed(BTN_CROSS)) {
    if (j->kind == JOB_REMOVE) app_start_remove(app.cur);
    else if (app.st.pending.op != OP_NONE && j->kind == JOB_RESUME) app_start_resume();
    else app_start_install(app.cur);
    go(SCR_PROGRESS);
  }
  if (input_pressed(BTN_CIRCLE)) {
    if (net && !j->update && j->kind == JOB_INSTALL && !(j->item && j->item->vpk)) { /* give up a first install: undo it */
      rollback = 1;
      app_start_remove(app.cur);
      go(SCR_PROGRESS);
    } else {
      app.error_title[0] = app.error_text[0] = 0;
      go(is_job ? (cur_entry() ? SCR_GAME : SCR_CATALOG) : app.back);
    }
  }
}

/* ======================= F help ======================= */

static void info_cell(float x, float y, float w, const char *k, const char *v) {
  gfx_rrect(x, y, w, 56, 12, C_PANEL);
  gfx_text(x + 14, y + 8, W_REG, 12, C_MUTED, k);
  gfx_text_fit(x + 14, y + 27, w - 28, W_BOLD, 15, C_TEXT, v);
}

static void scr_help(void) {
  gfx_text(26, 20, W_XBOLD, 30, C_TEXT, "Допомога");
  static const char *tabs[] = {"Про консоль", "Журнал", "Про UA Hub"};
  float tx = 220;
  for (int t = 0; t < 3; t++) {
    int w = gfx_text_w(W_BOLD, 13, tabs[t]) + 24;
    gfx_rrect(tx, 24, w, 34, 8, app.help_tab == t ? C_TEXT : C_RAISED);
    gfx_text(tx + 12, 32, W_BOLD, 13, app.help_tab == t ? C_BG : C_MUTED, tabs[t]);
    input_box((int)tx, 24, w, 34, 0, 2000 + t);
    tx += w + 6;
  }
  float y = 80;
  Hint h[4];
  int nh = 0;
  if (app.help_tab == 0) {
    /* the install ID and where to write */
    w_card(26, y, 360, 170);
    gfx_text(42, y + 14, W_BOLD, 13, C_MUTED, "ID установки");
    gfx_text(42, y + 36, W_XBOLD, 32, C_TEXT, app.st.install_id);
    gfx_text_wrap(42, y + 86, 328, 4, 20, W_REG, 13, C_MUTED,
                  "Щось не працює? Сфотографуйте цей екран і надішліть у " HUB_TELEGRAM ". За ID ми знайдемо ваш звіт.");
    char v[64], fs[24], cat[48], n[16];
    float gx = 404, gw = (SCR_W - 26 - gx - 10) / 2;
    sz(app.chk.free_bytes, fs);
    snprintf(cat, sizeof cat, "%s", !app.have_catalog ? "немає" : app.offline ? (app.catalog_date[0] ? app.catalog_date : "копія") : "сьогодні");
    snprintf(n, sizeof n, "%d", app.have_catalog ? app.cat.nitems : 0);
    const char *keys[8] = {"Модель", "Прошивка", "Завантажувач", "rePatch", "UA Hub", "Каталог", "Вільно на ux0:", "Перекладів"};
    const char *vals[8] = {vita_model(), vita_fw(), app.chk.enso ? "Ensō" : "без Ensō",
                           app.chk.repatch_loaded ? "працює" : app.chk.repatch_in_config ? "після перезавантаження" : "не встановлено", "v" HUB_VERSION, cat, fs, n};
    for (int i = 0; i < 8; i++) info_cell(gx + (i % 2) * (gw + 10), y + (i / 2) * 64, gw, keys[i], vals[i]);
    (void)v;
    /* stats */
    float sy = y + 186;
    w_card(26, sy, 360, FOOTER_Y - 16 - sy);
    gfx_text(42, sy + 14, W_BOLD, 15, C_TEXT, "Анонімна статистика");
    int on = !app.st.stats_off;
    gfx_rrect(386 - 16 - 44, sy + 12, 44, 24, 12, on ? C_ACCENT : C_RAISED);
    gfx_circle(on ? 386 - 16 - 12 : 386 - 16 - 32, sy + 24, 9, C_WHITE);
    input_box(26, (int)sy, 360, 48, BTN_TRIANGLE, -1);
    gfx_text_wrap(42, sy + 46, 328, 4, 20, W_REG, 13, C_MUTED,
                  "Після встановлення чи помилки надсилаю, що встановлено, версії й код помилки. Без IP, імені й облікового запису PSN.");
    h[nh++] = HINT(BTN_TRIANGLE, G_TRIANGLE, on ? "Вимкнути статистику" : "Увімкнути статистику");
    if (input_pressed(BTN_TRIANGLE)) {
      app.st.stats_off = on;
      state_save(STATE_PATH, &app.st);
      app_log("stats %s", on ? "off" : "on");
    }
  } else if (app.help_tab == 1) {
    w_card(26, y, SCR_W - 52, FOOTER_Y - 16 - y);
    gfx_text(42, y + 14, W_BOLD, 13, C_MUTED, "Журнал");
    gfx_text_r(SCR_W - 42, y + 14, W_REG, 13, C_DIM, log_path());
    static char *text;
    static uint64_t read_at;
    if (!text || now_ms() - read_at > 1000) {
      free(text);
      text = read_file(log_path(), NULL);
      read_at = now_ms();
    }
    /* last lines first fit; scroll moves up */
    const char *lines[400];
    int n = 0;
    for (char *p = text; p && *p && n < 400;) {
      lines[n++] = p;
      char *nl = strchr(p, '\n');
      if (!nl) break;
      p = nl + 1;
    }
    int rows = (int)((FOOTER_Y - 16 - y - 44 - 10) / 20);
    int max_scroll = n > rows ? n - rows : 0;
    if (log_scroll > max_scroll) log_scroll = max_scroll;
    int first = n - rows - log_scroll;
    if (first < 0) first = 0;
    for (int i = 0; i < rows && first + i < n; i++) {
      char l[160];
      const char *s = lines[first + i];
      size_t len = strcspn(s, "\n");
      if (len >= sizeof l) len = sizeof l - 1;
      memcpy(l, s, len);
      l[len] = 0;
      if (len > 10 && l[8] == ' ') {
        l[8] = 0;
        gfx_text(42, y + 44 + i * 20, W_REG, 13, C_DIM, l);
        gfx_text_fit(120, y + 44 + i * 20, SCR_W - 42 - 120, W_REG, 13, C_TEXT, l + 10);
      } else gfx_text_fit(42, y + 44 + i * 20, SCR_W - 84, W_REG, 13, C_TEXT, l);
    }
    if (input_repeat(BTN_UP) && log_scroll < max_scroll) log_scroll++;
    if (input_repeat(BTN_DOWN) && log_scroll > 0) log_scroll--;
    log_scroll += input_drag_dy() / 20;
    if (log_scroll < 0) log_scroll = 0;
  } else {
    w_card(26, y, SCR_W - 52, FOOTER_Y - 16 - y);
    w_logo(42, y + 18, 52);
    gfx_text(108, y + 20, W_XBOLD, 22, C_TEXT, "UA Hub v" HUB_VERSION);
    gfx_text(108, y + 50, W_REG, 14, C_MUTED, "Українізатори ігор для PS Vita · ліцензія MIT");
    float ty = y + 96;
    ty += gfx_text_wrap(42, ty, SCR_W - 84, 3, 22, W_REG, 15, C_TEXT,
                        "Переклади встановлюються через rePatch: файли гри не змінюються, а видалення повертає все як було.");
    ty += 12;
    gfx_text(42, ty, W_BOLD, 13, C_MUTED, "Новини й допомога");
    gfx_text(42, ty + 20, W_BOLD, 18, C_ACCENT_TEXT, HUB_TELEGRAM);
    gfx_text(42, ty + 56, W_BOLD, 13, C_MUTED, "Сайт");
    gfx_text(42, ty + 76, W_BOLD, 18, C_ACCENT_TEXT, "psvita-ua-hub.bolgar-maxym.workers.dev");
    gfx_text(42, ty + 112, W_BOLD, 13, C_MUTED, "Шрифт");
    gfx_text(42, ty + 132, W_REG, 14, C_TEXT, "Manrope, SIL Open Font License");
  }
  h[nh++] = HINT_KEY(BTN_R, "L/R", "Вкладки");
  if (app.help_tab == 1) h[nh++] = HINT_KEY(0, "↑↓", "Гортати");
  h[nh++] = HINT(BTN_CIRCLE, G_CIRCLE, "Назад");
  w_footer(h, nh, NULL);
  int tap = input_tapped_id();
  if (tap >= 2000 && tap < 2003) app.help_tab = tap - 2000, log_scroll = 0;
  if (input_pressed(BTN_R)) app.help_tab = (app.help_tab + 1) % 3, log_scroll = 0;
  if (input_pressed(BTN_L)) app.help_tab = (app.help_tab + 2) % 3, log_scroll = 0;
  if (input_pressed(BTN_CIRCLE) || input_pressed(BTN_SELECT)) go(app.back);
}

/* ======================= routing ======================= */

static void after_load(void) {
  app.loaded_ms = now_ms();
  if (app.st.pending.op != OP_NONE) {
    app_start_resume();
    go(SCR_PROGRESS);
    return;
  }
  int hub_newer = app.have_catalog && app.cat.hub.present && version_cmp(app.cat.hub.version, HUB_VERSION) > 0;
  int hub_required = hub_newer && (app.catalog_too_new || (app.cat.hub.min_version && version_cmp(app.cat.hub.min_version, HUB_VERSION) > 0));
  if (hub_newer && (hub_required || !app.hub_later)) go(SCR_HUB_UPDATE);
  else if (!app.repatch_later && (!app.chk.unsafe || !app.chk.repatch_in_config || !app.chk.repatch_loaded)) go(SCR_CHECK);
  else if (!app.have_catalog) go(SCR_NO_NET);
  else {
    /* a reload from a game page returns to it, from the list - to the list */
    go(app_entry(app.cur) ? SCR_GAME : SCR_CATALOG);
  }
}

/* The game the job was for; without it here, any entry of the translation. */
static int find_entry(const CatItem *it, const char *tid) {
  int by_item = -1;
  for (int i = 0; i < app.nentries; i++) {
    const Entry *x = &app.entries[i];
    if (x->game && strcmp(x->game->tid, tid) == 0 && (!it || x->item == it)) return i;
    if (it && x->item == it && by_item < 0) by_item = i;
  }
  return by_item;
}

static void on_job_finished(void) {
  Job *j = &app.job;
  JobKind k = j->kind;
  const CatItem *item = j->item;
  char tid[10];
  memcpy(tid, j->tid, sizeof tid);
  if (k == JOB_LOAD) img_reset();
  app_job_done();
  if (k == JOB_LOAD) {
    after_load();
    return;
  }
  app.cur = find_entry(item, tid);
  app.error_title[0] = app.error_text[0] = 0;
  if (k == JOB_REMOVE) {
    int was_rollback = rollback;
    rollback = 0;
    if (was_rollback) go(app.cur >= 0 ? SCR_GAME : SCR_CATALOG);
    else if (j->code == INST_OK) app.removed = 1, go(SCR_DONE);
    else go(SCR_ERROR);
    return;
  }
  if (j->code == INST_OK) {
    app.removed = k == JOB_RESUME && !state_find(&app.st, tid);
    go(SCR_DONE);
  } else if (j->code == INST_CANCELLED) {
    if (!j->update && k == JOB_INSTALL && !(item && item->vpk)) { /* undo the first install */
      rollback = 1;
      app_start_remove(app.cur);
      go(SCR_PROGRESS);
    } else go(app.cur >= 0 ? SCR_GAME : SCR_CATALOG);
  } else if (k == JOB_RESUME && j->code == INST_NOT_AVAILABLE) {
    go(app.have_catalog ? SCR_CATALOG : SCR_NO_NET); /* nothing to finish from: the user decides */
  } else go(SCR_ERROR);
}

void screens_init(void) {
  app.cur = -1;
  app_start_load();
  go(SCR_SPLASH);
}

void screens_frame(void) {
  if (app.job.finished) on_job_finished();
  switch (app.screen) {
  case SCR_SPLASH: scr_splash(); break;
  case SCR_CHECK: scr_check(); break;
  case SCR_REBOOT: scr_reboot(); break;
  case SCR_HUB_UPDATE: scr_hub_update(); break;
  case SCR_NO_NET: scr_no_net(); break;
  case SCR_CATALOG: scr_catalog(); break;
  case SCR_GAME: scr_game(); break;
  case SCR_GALLERY: scr_gallery(); break;
  case SCR_PROGRESS: scr_progress(); break;
  case SCR_DONE: scr_done(); break;
  case SCR_REMOVE: scr_remove(); break;
  case SCR_ERROR: scr_error(); break;
  case SCR_HELP: scr_help(); break;
  }
}
