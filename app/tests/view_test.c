#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "view.h"

/* one "pixel" per character */
static int measure(const char *s, void *ctx) {
  (void)ctx;
  int n = 0;
  for (; *s; s++) n += ((unsigned char)*s & 0xC0) != 0x80;
  return n;
}

static InstallStatus status_ok(const StInstall *in, const Game *g, void *ctx) {
  (void)in, (void)g;
  return *(InstallStatus *)ctx;
}

static void test_states(void) {
  CatVariant va[] = {{"AAAA00001", "01.01", "EU", 100, NULL, 0}, {"AAAA00001", "01.02", "EU", 100, NULL, 0}};
  CatVariant vb[] = {{"BBBB00001", "01.05", "US", 100, NULL, 0}};
  CatVariant vc[] = {{"CCCC00001", "01.00", "EU", 100, NULL, 0}};
  CatVariant vd[] = {{"DDDD00001", "01.00", "JP", 100, NULL, 0}};
  CatVariant ve[] = {{"EEEE00001", "01.00", "EU", 100, NULL, 0}};
  CatItem items[] = {
      {.slug = "a", .title = "Alpha", .version = "1.1.0", .variants = va, .nvariants = 2},
      {.slug = "b", .title = "Beta", .version = "1.0.0", .variants = vb, .nvariants = 1},
      {.slug = "c", .title = "Gamma", .version = "1.0.0", .variants = vc, .nvariants = 1},
      {.slug = "d", .title = "Delta", .version = "1.0.0", .variants = vd, .nvariants = 1},
      {.slug = "e", .title = "Epsilon", .version = "2.0.0", .variants = ve, .nvariants = 1},
  };
  Catalog c = {.v = 1, .items = items, .nitems = 5};
  Game games[] = {
      {.tid = "AAAA00001", .app_ver = "01.02"}, /* installed 1.0.0, 1.1.0 out -> update */
      {.tid = "BBBB00001", .app_ver = "01.00"}, /* wants 01.05 -> update the game */
      {.tid = "CCCC00001", .app_ver = "01.03"}, /* newer than any build -> other build */
      {.tid = "EEEE00001", .app_ver = "01.00"}, /* installed 2.0.0 -> installed */
      {.tid = "ZZZZ00001", .app_ver = "01.00"}, /* no translation: not listed */
  };
  StInstall inst[] = {{.slug = "a", .version = "1.0.0", .tid = "AAAA00001"}, {.slug = "e", .version = "2.0.0", .tid = "EEEE00001"}};
  State s = {.installed = inst, .ninstalled = 2};
  InstallStatus ok = STATUS_OK;
  Entry *e;
  int n = view_build(&c, games, 5, &s, status_ok, &ok, &e);
  assert(n == 5);
  /* sorted by state, then title */
  assert(strcmp(e[0].item->slug, "a") == 0 && e[0].state == GS_UPDATE && e[0].variant == &va[1]);
  assert(strcmp(e[1].item->slug, "e") == 0 && e[1].state == GS_INSTALLED);
  assert(strcmp(e[2].item->slug, "b") == 0 && e[2].state == GS_NEEDS_GAME_UPDATE && !e[2].variant && e[2].want == &vb[0]);
  assert(strcmp(e[3].item->slug, "c") == 0 && e[3].state == GS_OTHER_BUILD);
  assert(strcmp(e[4].item->slug, "d") == 0 && e[4].state == GS_NOT_ON_CONSOLE && !e[4].game);
  assert(view_count(e, n, TAB_ALL) == 5 && view_count(e, n, TAB_INSTALLED) == 2 && view_count(e, n, TAB_UPDATES) == 1);
  free(e);

  /* the game changed under an install; an unfinished operation wins over everything */
  InstallStatus changed = STATUS_GAME_CHANGED;
  n = view_build(&c, games, 5, &s, status_ok, &changed, &e);
  assert(e[0].state == GS_REINSTALL && e[1].state == GS_REINSTALL);
  free(e);
  s.pending.op = OP_INSTALL;
  strcpy(s.pending.tid, "EEEE00001");
  n = view_build(&c, games, 5, &s, status_ok, &ok, &e);
  assert(strcmp(e[0].item->slug, "e") == 0 && e[0].state == GS_UNFINISHED);
  free(e);

  Catalog empty = {0};
  assert(view_build(&empty, games, 5, &s, NULL, NULL, &e) == 0 && e == NULL);
}

static void test_list(void) {
  static CatVariant vr[] = {{"PCSB00360", "01.01", "EU", 1, NULL, 0}}, vx[] = {{"PCSE00001", "01.00", "US", 1, NULL, 0}};
  CatItem it[] = {
      {.slug = "r", .title = "Rayman Legends", .released = "2026-12-01", .variants = vr, .nvariants = 1},
      {.slug = "a", .title = "assassin’s Creed: Liberation", .released = "2026-12-11", .variants = vx, .nvariants = 1},
      {.slug = "k", .title = "Їжак і Єва", .released = NULL, .variants = vx, .nvariants = 1},
      {.slug = "z", .title = "Zero Escape", .released = "2026-12-11", .variants = vx, .nvariants = 1},
  };
  Game g = {.tid = "PCSB00360", .app_ver = "01.01"};
  StInstall in = {.version = "1.0.0"};
  Entry e[] = {{.item = &it[0], .game = &g, .inst = &in, .state = GS_INSTALLED},
               {.item = &it[1], .state = GS_NOT_ON_CONSOLE},
               {.item = &it[2], .game = &g, .state = GS_CAN_INSTALL},
               {.item = &it[3], .state = GS_NOT_ON_CONSOLE}};
  int r[4];
  ListView v = {TAB_ALL, SORT_TITLE, 0, ""};
  /* by title, whatever the case; Latin before Cyrillic */
  assert(view_list(e, 4, &v, r) == 4 && r[0] == 1 && r[1] == 0 && r[2] == 3 && r[3] == 2);
  v.sort = SORT_NEW; /* the same day: by title; no date: last */
  assert(view_list(e, 4, &v, r) == 4 && r[0] == 1 && r[1] == 3 && r[2] == 0 && r[3] == 2);
  v.on_console = 1;
  assert(view_list(e, 4, &v, r) == 2 && r[0] == 0 && r[1] == 2);
  v.query = "zero";
  assert(view_list(e, 4, &v, r) == 0);
  v.on_console = 0;
  assert(view_list(e, 4, &v, r) == 1 && r[0] == 3);
  v.tab = TAB_INSTALLED; /* the tab, the filter and the search work together */
  assert(view_list(e, 4, &v, r) == 0);
  v.query = NULL;
  assert(view_list(e, 4, &v, r) == 1 && r[0] == 0);

  assert(view_match(&it[0], "LEGENDS ray") && view_match(&it[0], "pcsb003") && view_match(&it[0], "  "));
  assert(!view_match(&it[0], "ray origins"));
  assert(view_match(&it[1], "assassin's liberation"));
  assert(view_match(&it[2], "ижак") && view_match(&it[2], "ЇЖАК") && view_match(&it[2], "ева"));
  view_match(&it[2], "\xD0"); /* a cut character: must not read past the end (ASan) */
}

static void test_needed_games(void) {
  CatVariant v[] = {{"PCSB00360", "01.01", "EU", 1, NULL, 0}, {"PCSE00001", "01.00", "US", 1, NULL, 0}, {"PCSE00001", "01.02", "US", 1, NULL, 0}};
  CatItem it = {.variants = v, .nvariants = 3};
  NeededGame g[3];
  assert(view_needed_games(&it, g, 3) == 2);
  assert(strcmp(g[0].tid, "PCSB00360") == 0 && strcmp(g[0].versions, "01.01") == 0 && g[0].needs_update);
  assert(strcmp(g[1].region, "US") == 0 && strcmp(g[1].versions, "01.00 або 01.02") == 0 && !g[1].needs_update);
  assert(view_needed_games(&it, g, 1) == 1 && strcmp(g[0].versions, "01.01") == 0);
}

static void test_wrong_game(void) {
  CatVariant v[] = {{"PCSB00360", "01.01", "EU", 1, NULL, 0}};
  CatItem it = {.slug = "r", .title = "Rayman Legends", .version = "1.0.0", .variants = v, .nvariants = 1};
  Catalog c = {.v = 1, .items = &it, .nitems = 1};
  State s = {0};
  Entry *e;
  /* the same game of another region, its own title written differently */
  Game us[] = {{.tid = "PCSE00001", .title = "Rayman Origins", .app_ver = "01.00"}, {.tid = "PCSE00133", .title = "RAYMAN® Legends™", .app_ver = "01.00"}};
  assert(view_build(&c, us, 2, &s, NULL, NULL, &e) == 1);
  assert(e->state == GS_OTHER_REGION && !e->game && e->other == &us[1]);
  ListView lv = {TAB_ALL, SORT_TITLE, 1, ""};
  int row;
  assert(view_list(e, 1, &lv, &row) == 1); /* it is on the console, if not the right one */
  free(e);
  assert(view_build(&c, us, 1, &s, NULL, NULL, &e) == 1 && e->state == GS_NOT_ON_CONSOLE && !e->other);
  free(e);
  /* both regions: the right one counts */
  Game both[] = {us[1], {.tid = "PCSB00360", .title = "Rayman Legends", .app_ver = "01.01"}};
  assert(view_build(&c, both, 2, &s, NULL, NULL, &e) == 1 && e->state == GS_CAN_INSTALL && e->game == &both[1] && !e->other);
  free(e);
  /* installed for 01.01, then the game went to 01.03 and no build fits */
  Game newer = {.tid = "PCSB00360", .title = "Rayman Legends", .app_ver = "01.03"};
  StInstall in = {.slug = "r", .version = "1.0.0", .tid = "PCSB00360", .app_ver = "01.01"};
  s.installed = &in, s.ninstalled = 1;
  InstallStatus st = STATUS_GAME_CHANGED;
  assert(view_build(&c, &newer, 1, &s, status_ok, &st, &e) == 1 && e->state == GS_OUTDATED && !e->variant && e->want == &v[0]);
  assert(view_in_tab(e, TAB_UPDATES));
  free(e);
  assert(strcmp(tid_region("PCSB00360"), "EU") == 0 && strcmp(tid_region("PCSE00133"), "US") == 0 && strcmp(tid_region("NPXS10000"), "") == 0);
}

static void test_words(void) {
  char b[32];
  fmt_size(1782579, b, sizeof b), assert(strcmp(b, "1.7 MB") == 0);
  fmt_size(425340082, b, sizeof b), assert(strcmp(b, "406 MB") == 0);
  fmt_size(3435973837LL, b, sizeof b), assert(strcmp(b, "3.2 GB") == 0);
  fmt_size(2048, b, sizeof b), assert(strcmp(b, "2 KB") == 0);
  fmt_version("1.0.0", b, sizeof b), assert(strcmp(b, "1.0") == 0);
  fmt_version("1.2.3", b, sizeof b), assert(strcmp(b, "1.2.3") == 0);
  fmt_version("1.10", b, sizeof b), assert(strcmp(b, "1.10") == 0);
  fmt_duration(3, b, sizeof b), assert(strcmp(b, "≈ 5 с") == 0);
  fmt_duration(42, b, sizeof b), assert(strcmp(b, "≈ 45 с") == 0);
  fmt_duration(100, b, sizeof b), assert(strcmp(b, "≈ 2 хв") == 0);
  assert(strcmp(region_name("EU"), "Європа") == 0 && strcmp(region_name("XX"), "XX") == 0);
  assert(error_kind(INST_NET) == ERRK_NET && error_kind(INST_GAME_DIFFERS) == ERRK_FILES && error_kind(INST_WRITE) == ERRK_OTHER);
  assert(error_kind(INST_NO_FIT) == ERRK_VERSION);
}

static void test_wrap(void) {
  char l[4][256];
  int n = wrap_text("Усі тексти гри українською: меню, підказки", 12, measure, NULL, l, 4);
  assert(n == 4);
  assert(strcmp(l[0], "Усі тексти") == 0 && strcmp(l[1], "гри") == 0 && strcmp(l[2], "українською:") == 0 && strcmp(l[3], "меню, підка…") == 0);
  n = wrap_text("один\nдва три", 20, measure, NULL, l, 4);
  assert(n == 2 && strcmp(l[0], "один") == 0 && strcmp(l[1], "два три") == 0);
  n = wrap_text("abcdefghij", 4, measure, NULL, l, 4); /* a word longer than a line is split */
  assert(n == 3 && strcmp(l[0], "abcd") == 0 && strcmp(l[2], "ij") == 0);
  assert(wrap_text("", 10, measure, NULL, l, 4) == 0);
  char out[64];
  ellipsize("Rayman Legends", 8, measure, NULL, out, sizeof out), assert(strcmp(out, "Rayman…") == 0);
  ellipsize("Rayman", 8, measure, NULL, out, sizeof out), assert(strcmp(out, "Rayman") == 0);
}

/* one translation, two of its games on the console: an entry for each, one row in the list */
static void test_two_games(void) {
  CatVariant v[] = {{"PCSB00360", "01.01", "EU", 1, NULL, 0}, {"PCSE00133", "01.00", "US", 1, NULL, 0}};
  CatItem it = {.slug = "r", .title = "Rayman Legends", .version = "1.0.0", .variants = v, .nvariants = 2};
  Catalog c = {.v = 1, .items = &it, .nitems = 1};
  Game games[] = {{.tid = "PCSE00133", .app_ver = "01.00"}, {.tid = "PCSB00360", .app_ver = "01.01"}};
  State s = {0};
  Entry *e;
  assert(view_build(&c, games, 2, &s, NULL, NULL, &e) == 2);
  /* the same state: by title id */
  assert(e[0].game == &games[1] && e[0].variant == &v[0] && e[0].state == GS_CAN_INSTALL);
  assert(e[1].game == &games[0] && e[1].variant == &v[1] && e[1].state == GS_CAN_INSTALL);
  int rows[2];
  ListView lv = {TAB_ALL, SORT_TITLE, 0, ""};
  assert(view_list(e, 2, &lv, rows) == 1 && rows[0] == 0);
  assert(view_count(e, 2, TAB_ALL) == 1 && view_count(e, 2, TAB_INSTALLED) == 0);
  const Entry *sib[4];
  assert(view_siblings(e, 2, &it, sib, 4) == 2 && sib[0] == &e[0] && sib[1] == &e[1]);
  assert(view_siblings(e, 2, &it, sib, 1) == 1);
  free(e);

  /* the US game has the translation: the row shows it, the tabs find it */
  StInstall in = {.slug = "r", .version = "1.0.0", .tid = "PCSE00133", .app_ver = "01.00"};
  s.installed = &in, s.ninstalled = 1;
  InstallStatus ok = STATUS_OK;
  assert(view_build(&c, games, 2, &s, status_ok, &ok, &e) == 2);
  assert(e[0].state == GS_INSTALLED && e[0].game == &games[0] && e[0].inst == &in);
  assert(e[1].state == GS_CAN_INSTALL && !e[1].inst);
  assert(view_list(e, 2, &lv, rows) == 1 && rows[0] == 0);
  lv.tab = TAB_INSTALLED;
  assert(view_list(e, 2, &lv, rows) == 1 && rows[0] == 0);
  assert(view_count(e, 2, TAB_INSTALLED) == 1);
  free(e);
}

/* installed on a game version no build is for (the user chose to) */
static void test_other_version_installed(void) {
  CatVariant v[] = {{"PCSB00360", "01.01", "EU", 1, NULL, 0}};
  CatItem it = {.slug = "r", .title = "Rayman Legends", .version = "1.1.0", .variants = v, .nvariants = 1};
  Catalog c = {.v = 1, .items = &it, .nitems = 1};
  Game g = {.tid = "PCSB00360", .app_ver = "01.02"};
  StInstall in = {.slug = "r", .version = "1.0.0", .tid = "PCSB00360", .app_ver = "01.02"};
  State s = {.installed = &in, .ninstalled = 1};
  Entry *e;
  InstallStatus st = STATUS_OK;
  assert(view_build(&c, &g, 1, &s, status_ok, &st, &e) == 1 && e->state == GS_UPDATE && !e->variant && e->want == &v[0]);
  free(e);
  in.version = "1.1.0";
  assert(view_build(&c, &g, 1, &s, status_ok, &st, &e) == 1 && e->state == GS_INSTALLED);
  free(e);
  st = STATUS_FILES_GONE; /* our files were deleted: the game is as it was, install again */
  assert(view_build(&c, &g, 1, &s, status_ok, &st, &e) == 1 && e->state == GS_REINSTALL);
  free(e);
  st = STATUS_GAME_CHANGED;
  assert(view_build(&c, &g, 1, &s, status_ok, &st, &e) == 1 && e->state == GS_OUTDATED);
  free(e);
}

/* A homebrew program: installed when its title id is on the console, an update for an older record. */
static void test_program(void) {
  CatItem items[] = {
      {.slug = "hb", .title = "Homebrew", .version = "1.1.0", .vpk = 1, .vpk_size = 100, .vpk_tid = "VITA00042"},
      {.slug = "hb2", .title = "Other", .version = "1.0.0", .vpk = 1, .vpk_size = 100, .vpk_tid = "VITA00043"},
      {.slug = "hb3", .title = "Third", .version = "1.0.0", .vpk = 1, .vpk_size = 100, .vpk_tid = "VITA00044"},
  };
  Catalog c = {.v = 1, .items = items, .nitems = 3};
  Game games[] = {{.tid = "VITA00042", .app_ver = "01.00"}, {.tid = "VITA00043", .app_ver = "01.00"}};
  StInstall inst[] = {{.slug = "hb", .version = "1.0.0", .tid = "VITA00042"}, {.slug = "hb3", .version = "1.0.0", .tid = "VITA00044"}};
  State s = {.installed = inst, .ninstalled = 2};
  InstallStatus never = STATUS_FILES_GONE; /* the files check does not apply to a program */
  Entry *e;
  int n = view_build(&c, games, 2, &s, status_ok, &never, &e);
  assert(n == 3);
  for (int i = 0; i < n; i++) {
    if (strcmp(e[i].item->slug, "hb") == 0) assert(e[i].state == GS_UPDATE && e[i].game == &games[0] && e[i].inst == &inst[0]);
    if (strcmp(e[i].item->slug, "hb2") == 0) assert(e[i].state == GS_INSTALLED && e[i].game == &games[1] && !e[i].inst); /* put there by hand */
    if (strcmp(e[i].item->slug, "hb3") == 0) assert(e[i].state == GS_CAN_INSTALL && !e[i].game && !e[i].inst); /* deleted since */
    assert(!e[i].variant && !e[i].want);
  }
  assert(view_match(&items[0], "vita00042") && !view_match(&items[0], "vita00043"));
  NeededGame need[3];
  assert(view_needed_games(&items[0], need, 3) == 0);
  free(e);
}

int main(void) {
  test_states();
  test_two_games();
  test_other_version_installed();
  test_list();
  test_needed_games();
  test_wrong_game();
  test_words();
  test_wrap();
  test_program();
  puts("view_test: ok");
  return 0;
}
