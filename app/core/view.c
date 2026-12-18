#include "view.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const CatVariant *newest_for(const CatItem *it, const char *tid) {
  const CatVariant *best = NULL;
  for (int i = 0; i < it->nvariants; i++)
    if (strcmp(it->variants[i].tid, tid) == 0 && (!best || strcmp(it->variants[i].app_ver, best->app_ver) > 0))
      best = &it->variants[i];
  return best;
}

/* Folds one character for search and ordering: lower case, Ukrainian letters to the nearest ones of the
 * Vita's Cyrillic keyboard, typographic apostrophes to '. Returns the bytes read. */
static int fold_char(const unsigned char *s, char *out, int *len) {
  unsigned c = s[0];
  if (c < 0x80) {
    out[0] = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c), *len = 1;
    return 1;
  }
  int n = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
  for (int i = 1; i < n; i++)
    if ((s[i] & 0xC0) != 0x80) { /* broken UTF-8: keep the byte */
      out[0] = (char)c, *len = 1;
      return 1;
    }
  unsigned cp = n == 2 ? (c & 0x1Fu) << 6 | (s[1] & 0x3Fu) : n == 3 ? (c & 0x0Fu) << 12 | (s[1] & 0x3Fu) << 6 | (s[2] & 0x3Fu) : 0;
  if (cp == 0x2019 || cp == 0x02BC) {
    out[0] = '\'', *len = 1;
    return n;
  }
  if (cp >= 0x0410 && cp <= 0x042F) cp += 0x20;
  if (cp == 0x0406 || cp == 0x0456 || cp == 0x0407 || cp == 0x0457) cp = 0x0438;      /* і ї -> и */
  else if (cp == 0x0404 || cp == 0x0454 || cp == 0x0401 || cp == 0x0451) cp = 0x0435; /* є ё -> е */
  else if (cp == 0x0490 || cp == 0x0491) cp = 0x0433;                                 /* ґ -> г */
  if (n == 2) out[0] = (char)(0xC0 | cp >> 6), out[1] = (char)(0x80 | (cp & 0x3F));
  else memcpy(out, s, (size_t)n);
  *len = n;
  return n;
}

static void fold(const char *s, char *out, size_t cap) {
  size_t o = 0;
  while (s && *s) {
    char b[4];
    int len;
    s += fold_char((const unsigned char *)s, b, &len);
    if (o + (size_t)len >= cap) break;
    memcpy(out + o, b, (size_t)len);
    o += (size_t)len;
  }
  out[o] = 0;
}

/* A title with only its letters and digits, to compare a game's own title with the catalog's:
 * "Rayman® Legends" and "RAYMAN LEGENDS" are the same. */
static void title_key(const char *s, char *out, size_t cap) {
  size_t o = 0;
  while (s && *s) {
    char b[4];
    int len;
    s += fold_char((const unsigned char *)s, b, &len);
    unsigned char c = (unsigned char)b[0];
    int letter = len == 1 ? (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') : c != 0xC2 && c != 0xE2; /* C2: (R), E2: (TM), dashes, quotes */
    if (!letter) continue;
    if (o + (size_t)len >= cap) break;
    memcpy(out + o, b, (size_t)len);
    o += (size_t)len;
  }
  out[o] = 0;
}

static const Game *same_title(const CatItem *it, const Game *games, int ngames) {
  char want[256], have[256];
  title_key(it->title, want, sizeof want);
  for (int g = 0; want[0] && g < ngames; g++) {
    title_key(games[g].title, have, sizeof have);
    if (strcmp(want, have) == 0) return &games[g];
  }
  return NULL;
}

/* A program: installed when its title id is on the console; an update when the Hub put an older version. */
static GameState program_state(const Entry *e) {
  if (!e->game) return GS_CAN_INSTALL;
  if (e->inst && e->inst->version && version_cmp(e->item->version, e->inst->version) > 0) return GS_UPDATE;
  return GS_INSTALLED;
}

static GameState state_of(const Entry *e, const State *s, StatusFn status, void *ctx) {
  if (e->item->vpk) return program_state(e);
  if (!e->game) return e->other ? GS_OTHER_REGION : GS_NOT_ON_CONSOLE;
  if (s->pending.op != OP_NONE && strcmp(s->pending.tid, e->game->tid) == 0) return GS_UNFINISHED;
  if (e->inst && !e->inst->version) return GS_UNFINISHED;
  if (e->inst) {
    /* gone files: the game is as it was when installed; a changed game wants a build that fits it */
    InstallStatus st = status ? status(e->inst, e->game, ctx) : STATUS_OK;
    if (st != STATUS_OK) return e->variant || st == STATUS_FILES_GONE ? GS_REINSTALL : GS_OUTDATED;
    if (version_cmp(e->item->version, e->inst->version) > 0) return GS_UPDATE;
    return GS_INSTALLED;
  }
  if (e->variant) return GS_CAN_INSTALL;
  /* APP_VER is "NN.NN": plain string order is version order */
  if (e->want && strcmp(e->want->app_ver, e->game->app_ver) > 0) return GS_NEEDS_GAME_UPDATE;
  return GS_OTHER_BUILD;
}

static int cmp_entry(const void *a, const void *b) {
  const Entry *x = a, *y = b;
  if (x->state != y->state) return (int)x->state - (int)y->state;
  int r = strcmp(x->item->title, y->item->title);
  if (r || x->item == y->item) return r ? r : strcmp(x->game ? x->game->tid : "", y->game ? y->game->tid : "");
  return x->item < y->item ? -1 : 1;
}

static int has_tid(const CatItem *it, const char *tid) {
  if (it->vpk) return strcmp(it->vpk_tid, tid) == 0;
  for (int v = 0; v < it->nvariants; v++)
    if (strcmp(it->variants[v].tid, tid) == 0) return 1;
  return 0;
}

static void fill(Entry *x, const CatItem *it, const Game *g, const Game *games, int ngames, const State *s, StatusFn status, void *ctx) {
  x->item = it;
  x->game = g;
  if (g && it->vpk) {
    for (int k = 0; k < s->ninstalled; k++)
      if (strcmp(s->installed[k].tid, g->tid) == 0) x->inst = &s->installed[k];
  } else if (g) {
    x->variant = catalog_variant(it, g->tid, g->app_ver);
    x->want = x->variant ? x->variant : newest_for(it, g->tid);
    for (int k = 0; k < s->ninstalled; k++)
      if (strcmp(s->installed[k].tid, g->tid) == 0) x->inst = &s->installed[k];
  } else if (it->nvariants) {
    x->want = &it->variants[0];
    x->other = same_title(it, games, ngames);
  }
  x->state = state_of(x, s, status, ctx);
}

int view_build(const Catalog *c, const Game *games, int ngames, const State *s, StatusFn status, void *ctx, Entry **out) {
  *out = NULL;
  if (!c || c->nitems == 0) return 0;
  int n = 0;
  for (int i = 0; i < c->nitems; i++) {
    int k = 0;
    for (int g = 0; g < ngames; g++) k += has_tid(&c->items[i], games[g].tid);
    n += k ? k : 1;
  }
  Entry *e = calloc((size_t)n, sizeof *e);
  if (!e) return 0;
  n = 0;
  for (int i = 0; i < c->nitems; i++) {
    const CatItem *it = &c->items[i];
    int found = 0;
    for (int g = 0; g < ngames; g++)
      if (has_tid(it, games[g].tid)) fill(&e[n++], it, &games[g], games, ngames, s, status, ctx), found = 1;
    if (!found) fill(&e[n++], it, NULL, games, ngames, s, status, ctx);
  }
  qsort(e, (size_t)n, sizeof *e, cmp_entry);
  *out = e;
  return n;
}

int view_in_tab(const Entry *e, Tab t) {
  switch (t) {
  case TAB_INSTALLED: return e->inst != NULL;
  case TAB_UPDATES: return e->state == GS_UPDATE || e->state == GS_REINSTALL || e->state == GS_OUTDATED || e->state == GS_UNFINISHED;
  default: return 1;
  }
}

/* An earlier entry of the same translation is already in the tab: this one is not a row of its own. */
static int shown_before(const Entry *e, int i, Tab t, int on_console) {
  for (int j = 0; j < i; j++)
    if (e[j].item == e[i].item && view_in_tab(&e[j], t) && (!on_console || e[j].game || e[j].other)) return 1;
  return 0;
}

int view_count(const Entry *e, int n, Tab t) {
  int k = 0;
  for (int i = 0; i < n; i++) k += view_in_tab(&e[i], t) && !shown_before(e, i, t, 0);
  return k;
}

int view_siblings(const Entry *e, int n, const CatItem *it, const Entry **out, int max) {
  int k = 0;
  for (int i = 0; i < n && k < max; i++)
    if (e[i].item == it) out[k++] = &e[i];
  return k;
}

int view_match(const CatItem *it, const char *query) {
  char title[256], q[256], tid[16];
  fold(it->title, title, sizeof title);
  fold(query, q, sizeof q);
  for (char *w = strtok(q, " "); w; w = strtok(NULL, " ")) {
    int hit = strstr(title, w) != NULL;
    if (!hit && it->vpk) {
      fold(it->vpk_tid, tid, sizeof tid);
      hit = strstr(tid, w) != NULL;
    }
    for (int i = 0; i < it->nvariants && !hit; i++) {
      fold(it->variants[i].tid, tid, sizeof tid);
      hit = strstr(tid, w) != NULL;
    }
    if (!hit) return 0;
  }
  return 1;
}

static int title_cmp(const CatItem *a, const CatItem *b) {
  char x[256], y[256];
  fold(a->title, x, sizeof x), fold(b->title, y, sizeof y);
  int r = strcmp(x, y);
  return r ? r : strcmp(a->slug, b->slug);
}

static int list_cmp(const Entry *a, const Entry *b, Sort s) {
  if (s == SORT_NEW) { /* ISO dates: string order is time order */
    int r = strcmp(b->item->released ? b->item->released : "", a->item->released ? a->item->released : "");
    if (r) return r;
  }
  return title_cmp(a->item, b->item);
}

int view_list(const Entry *e, int n, const ListView *v, int *rows) {
  int k = 0;
  for (int i = 0; i < n; i++) {
    if (!view_in_tab(&e[i], v->tab) || (v->on_console && !e[i].game && !e[i].other) || !view_match(e[i].item, v->query) ||
        shown_before(e, i, v->tab, v->on_console))
      continue;
    int at = k++;
    for (; at > 0 && list_cmp(&e[i], &e[rows[at - 1]], v->sort) < 0; at--) rows[at] = rows[at - 1];
    rows[at] = i;
  }
  return k;
}

int view_needed_games(const CatItem *it, NeededGame *out, int max) {
  int n = 0;
  for (int i = 0; i < it->nvariants; i++) {
    const CatVariant *v = &it->variants[i];
    int k = 0;
    while (k < n && strcmp(out[k].tid, v->tid) != 0) k++;
    if (k == n) {
      if (n == max) continue;
      out[n++] = (NeededGame){.tid = v->tid, .region = v->region, .needs_update = 1};
    }
    size_t len = strlen(out[k].versions);
    snprintf(out[k].versions + len, sizeof out[k].versions - len, "%s%s", len ? " або " : "", v->app_ver);
    if (strcmp(v->app_ver, "01.00") == 0) out[k].needs_update = 0;
  }
  return n;
}

const char *state_label(GameState s) {
  switch (s) {
  case GS_UNFINISHED: return "Не завершено";
  case GS_REINSTALL: return "Треба перевстановити";
  case GS_UPDATE: return "Є оновлення перекладу";
  case GS_INSTALLED: return "Встановлено";
  case GS_CAN_INSTALL: return "Можна встановити";
  case GS_NEEDS_GAME_UPDATE: return "Спершу оновіть гру";
  case GS_OTHER_BUILD: return "Гра новіша за переклад";
  case GS_OTHER_REGION: return "Інший регіон гри";
  case GS_OUTDATED: return "Переклад не підходить до гри";
  default: return "Гри немає на консолі";
  }
}

void fmt_size(int64_t b, char *out, size_t cap) {
  const double mb = (double)b / (1024.0 * 1024.0);
  if (b < 0) snprintf(out, cap, "?");
  else if (mb >= 1024.0) snprintf(out, cap, "%.1f GB", mb / 1024.0);
  else if (mb >= 100.0) snprintf(out, cap, "%.0f MB", mb);
  else if (mb >= 0.1) snprintf(out, cap, "%.1f MB", mb);
  else snprintf(out, cap, "%lld KB", (long long)((b + 1023) / 1024));
}

void fmt_version(const char *v, char *out, size_t cap) {
  snprintf(out, cap, "%s", v ? v : "?");
  size_t n = strlen(out);
  int dots = 0;
  for (size_t i = 0; i < n; i++) dots += out[i] == '.';
  if (dots == 2 && n >= 2 && strcmp(out + n - 2, ".0") == 0) out[n - 2] = 0;
}

void fmt_duration(uint32_t s, char *out, size_t cap) {
  if (s < 60) snprintf(out, cap, "≈ %u с", s < 5 ? 5 : (s + 4) / 5 * 5);
  else snprintf(out, cap, "≈ %u хв", (s + 30) / 60);
}

const char *region_name(const char *r) {
  if (!r) return "";
  if (strcmp(r, "EU") == 0) return "Європа";
  if (strcmp(r, "US") == 0) return "США";
  if (strcmp(r, "JP") == 0) return "Японія";
  if (strcmp(r, "ASIA") == 0) return "Азія";
  return r;
}

const char *tid_region(const char *tid) {
  if (!tid || strncmp(tid, "PCS", 3) != 0) return "";
  switch (tid[3]) {
  case 'A': case 'E': return "US";
  case 'B': case 'F': return "EU";
  case 'C': case 'G': return "JP";
  case 'D': case 'H': return "ASIA";
  default: return "";
  }
}

int64_t variant_download(const CatVariant *v) {
  int64_t n = 0;
  for (int i = 0; v && i < v->nfiles; i++) n += v->files[i].size;
  return n;
}

ErrKind error_kind(InstallCode c) {
  switch (c) {
  case INST_NET: return ERRK_NET;
  case INST_SPACE: return ERRK_SPACE;
  case INST_GAME_DIFFERS:
  case INST_NO_SOURCE: return ERRK_FILES;
  case INST_NO_FIT: return ERRK_VERSION;
  default: return ERRK_OTHER;
  }
}

/* ---- wrapping ---- */

static size_t utf8_len(unsigned char c) { return c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4; }

static int fits(const char *s, size_t n, int max_w, MeasureFn m, void *ctx) {
  char buf[256];
  if (n >= sizeof buf) return 0;
  memcpy(buf, s, n);
  buf[n] = 0;
  return m(buf, ctx) <= max_w;
}

void ellipsize(const char *text, int max_w, MeasureFn m, void *ctx, char *out, size_t cap) {
  snprintf(out, cap, "%s", text);
  if (m(out, ctx) <= max_w) return;
  size_t n = strlen(out);
  while (n > 0) {
    do n--; while (n > 0 && ((unsigned char)out[n] & 0xC0) == 0x80); /* back one character */
    while (n > 0 && out[n - 1] == ' ') n--;
    if (n + 4 > cap) continue;
    memcpy(out + n, "…", 4); /* U+2026 is 3 bytes + NUL */
    if (m(out, ctx) <= max_w) return;
  }
  snprintf(out, cap, "…");
}

int wrap_text(const char *text, int max_w, MeasureFn m, void *ctx, char lines[][256], int max_lines) {
  int nl = 0;
  const char *p = text ? text : "";
  while (*p && nl < max_lines) {
    /* the longest prefix of the current paragraph line that fits, ending at a space if possible */
    size_t end = 0, last_space = 0, i = 0;
    int forced = 0;
    while (p[i] && p[i] != '\n') {
      size_t next = i + utf8_len((unsigned char)p[i]);
      if (!fits(p, next, max_w, m, ctx)) {
        forced = 1;
        break;
      }
      i = next;
      if (p[i] == ' ' || p[i] == 0 || p[i] == '\n') last_space = i;
    }
    if (!forced) end = i;
    else end = last_space ? last_space : (i ? i : utf8_len((unsigned char)p[0]));
    size_t len = end < 255 ? end : 255;
    memcpy(lines[nl], p, len);
    lines[nl][len] = 0;
    nl++;
    p += end;
    while (*p == ' ') p++;
    if (*p == '\n') p++;
  }
  if (*p && nl > 0) { /* more text than lines: mark the cut */
    char tmp[260];
    snprintf(tmp, sizeof tmp, "%s %s", lines[nl - 1], p);
    ellipsize(tmp, max_w, m, ctx, lines[nl - 1], 256);
  }
  return nl;
}
