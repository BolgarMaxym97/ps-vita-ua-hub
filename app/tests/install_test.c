/* install_test <empty temp dir>: the whole install / update / remove / resume flow on the host,
 * with real VCDIFF deltas (xdelta3 on PATH) and a folder standing in for the Worker. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fsx.h"
#include "install.h"

static char root[256], R[512], DATA[512], STATE[512], SERVER[512], SRC_APP[512], SRC_PATCH[512];
#define TID "ABCD12345"

/* ---- fake platform ---- */
static int fetches, fail_fetch_at = -1, cancel_after_writes = -1, writes;
static int64_t free_bytes = -1;

static int fetch(void *ctx, const char *key, const char *dest, int64_t size) {
  (void)ctx, (void)size;
  if (++fetches == fail_fetch_at) return -1; /* power cut / network gone */
  char src[600];
  snprintf(src, sizeof src, "%s/%s", SERVER, key);
  long n = 0;
  char *data = read_file(src, &n);
  if (!data) return -1;
  int64_t have = fsx_size(dest);
  FILE *f = fopen(dest, "ab");
  fwrite(data + (have > 0 ? have : 0), 1, n - (have > 0 ? have : 0), f);
  fclose(f);
  free(data);
  return 0;
}

static const char *source_root(void *ctx, FileSource s, const char *tid) {
  (void)ctx;
  assert(strcmp(tid, TID) == 0);
  return s == SOURCE_APP ? SRC_APP : SRC_PATCH;
}

static int is_cancelled(void *ctx) {
  (void)ctx;
  return cancel_after_writes >= 0 && ++writes > cancel_after_writes;
}

static int64_t space(void *ctx) { return (void)ctx, free_bytes; }

static InstallEnv env = {0};

/* ---- fixtures ---- */
static void put(const char *path, const char *data, size_t n) {
  fsx_parent_dirs(path);
  FILE *f = fopen(path, "wb");
  assert(f && fwrite(data, 1, n, f) == n);
  fclose(f);
}

static char *blob(size_t n, unsigned seed) {
  char *b = malloc(n);
  for (size_t i = 0; i < n; i++) b[i] = (char)((i * 2654435761u + seed) >> 13);
  return b;
}

static void sha(const char *path, char out[65], int64_t *size) { assert(fsx_sha256(path, out, size) == 0); }

/* Make a delta orig -> modified with xdelta3, put it on the "server", describe it. */
static void make_delta(CatFile *f, const char *version, const char *path, FileSource src, const char *orig, const char *modified) {
  char key[300], out[700], cmd[2200];
  snprintf(key, sizeof key, TID "-%s/%s.vcdiff", version, path);
  snprintf(out, sizeof out, "%s/%s", SERVER, key);
  fsx_parent_dirs(out);
  snprintf(cmd, sizeof cmd, "xdelta3 -e -9 -S djw -A -f -s '%s' '%s' '%s'", orig, modified, out);
  assert(system(cmd) == 0);
  memset(f, 0, sizeof *f);
  f->path = strdup(path);
  f->kind = FILE_DELTA;
  f->source = src;
  sha(orig, f->src_sha, &f->src_size);
  sha(modified, f->dst_sha, &f->dst_size);
  f->key = strdup(key);
  sha(out, f->sha, &f->size);
}

static void make_new(CatFile *f, const char *version, const char *path, const char *file) {
  char key[300], out[700], cmd[1500];
  snprintf(key, sizeof key, TID "-%s/%s", version, path);
  snprintf(out, sizeof out, "%s/%s", SERVER, key);
  fsx_parent_dirs(out);
  snprintf(cmd, sizeof cmd, "cp '%s' '%s'", file, out);
  assert(system(cmd) == 0);
  memset(f, 0, sizeof *f);
  f->path = strdup(path);
  f->kind = FILE_NEW;
  f->source = SOURCE_NONE;
  f->src_size = -1;
  f->key = strdup(key);
  sha(out, f->sha, &f->size);
  memcpy(f->dst_sha, f->sha, 65);
  f->dst_size = f->size;
}

static char *M1, *M2, *ORIG_A, *ORIG_B; /* file names */
static CatItem item1, item2;
static CatVariant v1, v2;
static Catalog cat1;

static void at(char *out, const char *rel) { snprintf(out, 600, "%s/%s", root, rel); }

static void setup(void) {
  snprintf(R, sizeof R, "%s/ux0/rePatch", root);
  snprintf(DATA, sizeof DATA, "%s/ux0/data/uahub", root);
  snprintf(STATE, sizeof STATE, "%s/state.json", DATA);
  snprintf(SERVER, sizeof SERVER, "%s/server", root);
  snprintf(SRC_APP, sizeof SRC_APP, "%s/game/app", root);
  snprintf(SRC_PATCH, sizeof SRC_PATCH, "%s/game/patch", root);
  env = (InstallEnv){R, DATA, STATE, fetch, source_root, NULL, is_cancelled, space, NULL};

  /* the game: one file in the base game, one in its update */
  char p[600];
  size_t na = 300000, nb = 500000;
  char *a = blob(na, 1), *b = blob(nb, 2);
  snprintf(p, sizeof p, "%s/data/movie.mp4", SRC_APP), put(p, a, na);
  ORIG_A = strdup(p);
  snprintf(p, sizeof p, "%s/data/text.bin", SRC_PATCH), put(p, b, nb);
  ORIG_B = strdup(p);
  /* the game with its update is one view: the update's files over the game's */
  snprintf(p, sizeof p, "%s/data/movie.mp4", SRC_PATCH), put(p, a, na);

  /* translation 1.0.0: both patched, plus a new file */
  memcpy(a + 1000, "UKRAINIAN VOICE", 15), memcpy(b + 7, "ПРИВІТ", 12);
  char ma[600], mb[600], mn[600];
  at(ma, "mod1/movie.mp4"), put(ma, a, na);
  at(mb, "mod1/text.bin"), put(mb, b, nb + 0);
  at(mn, "mod1/extra.txt"), put(mn, "new file\n", 9);
  v1 = (CatVariant){TID, "01.01", "EU", 0, calloc(3, sizeof(CatFile)), 3};
  make_delta(&v1.files[0], "1.0.0", "data/movie.mp4", SOURCE_APP, ORIG_A, ma);
  make_delta(&v1.files[1], "1.0.0", "data/text.bin", SOURCE_PATCH, ORIG_B, mb);
  make_new(&v1.files[2], "1.0.0", "data/extra.txt", mn);
  item1 = (CatItem){.slug = "test-game", .title = "Test", .version = "1.0.0", .variants = &v1, .nvariants = 1};
  cat1 = (Catalog){.v = 1, .items = &item1, .nitems = 1};

  /* translation 1.1.0: text changed again, no extra.txt, intro unchanged */
  memcpy(b + 9000, "ЩЕ", 4);
  at(mb, "mod2/text.bin"), put(mb, b, nb);
  v2 = (CatVariant){TID, "01.01", "EU", 0, calloc(2, sizeof(CatFile)), 2};
  make_delta(&v2.files[0], "1.1.0", "data/movie.mp4", SOURCE_APP, ORIG_A, ma);
  make_delta(&v2.files[1], "1.1.0", "data/text.bin", SOURCE_PATCH, ORIG_B, mb);
  item2 = (CatItem){.slug = "test-game", .title = "Test", .version = "1.1.0", .variants = &v2, .nvariants = 1};
  M1 = strdup(ma), M2 = strdup(mb);
  free(a), free(b);
}

static void target(char *out, const char *path) { snprintf(out, 600, "%s/" TID "/%s", R, path); }

static void expect_file(const char *path, const char *want_sha) {
  char t[600], got[65];
  target(t, path);
  sha(t, got, NULL);
  assert(strcmp(got, want_sha) == 0);
}

static void reset_faults(void) { fetches = 0, fail_fetch_at = -1, cancel_after_writes = -1, writes = 0, free_bytes = -1; }

/* A foreign mod in the way, installed by hand before the Hub. */
static void put_foreign(void) {
  char t[600];
  target(t, "data/text.bin");
  put(t, "someone else's mod", 18);
  target(t, "other/keep.me");
  put(t, "untouched", 9);
}

static void test_install_update_remove(void) {
  reset_faults();
  put_foreign();
  State s;
  assert(state_load(STATE, &s) == 0 && s.ninstalled == 0);
  InstallResult r;
  assert(install_run(&env, &s, &item1, &v1, &r) == INST_OK);
  for (int i = 0; i < 3; i++) expect_file(v1.files[i].path, v1.files[i].dst_sha);
  StInstall *in = state_find(&s, TID);
  assert(in && in->nfiles == 3 && in->nbackups == 1 && strcmp(in->backups[0], "data/text.bin") == 0);
  assert(strcmp(in->version, "1.0.0") == 0 && s.pending.op == OP_NONE);
  char p[600];
  snprintf(p, sizeof p, "%s/backup/" TID "/data/text.bin", DATA);
  assert(fsx_size(p) == 18);
  snprintf(p, sizeof p, "%s/dl/" TID, DATA);
  assert(!fsx_exists(p));

  /* what was saved is what a restart reads */
  State s2;
  assert(state_load(STATE, &s2) == 0 && s2.ninstalled == 1 && state_find(&s2, TID)->nfiles == 3);
  Game g = {.app_ver = "01.01"};
  assert(install_status(&env, state_find(&s2, TID), &g) == STATUS_OK);
  Game g2 = {.app_ver = "01.02"};
  assert(install_status(&env, state_find(&s2, TID), &g2) == STATUS_GAME_CHANGED);
  state_free(&s2);

  /* update: text.bin replaced, extra.txt gone, the foreign text.bin stays in backup */
  /* the same version again: everything is in place, nothing downloaded */
  fetches = 0;
  assert(install_run(&env, &s, &item1, &v1, &r) == INST_OK && fetches == 0);
  fetches = 0;
  assert(install_run(&env, &s, &item2, &v2, &r) == INST_OK);
  assert(fetches == 1); /* movie.mp4 is the same in 1.1.0 */
  expect_file("data/text.bin", v2.files[1].dst_sha);
  expect_file("data/movie.mp4", v2.files[0].dst_sha);
  target(p, "data/extra.txt");
  assert(!fsx_exists(p));
  in = state_find(&s, TID);
  assert(in->nfiles == 2 && in->nbackups == 1 && strcmp(in->version, "1.1.0") == 0);

  /* removal: ours gone, the foreign mod back, the unrelated file untouched */
  assert(install_remove(&env, &s, TID, &r) == INST_OK);
  target(p, "data/movie.mp4");
  assert(!fsx_exists(p));
  target(p, "data/text.bin");
  assert(fsx_size(p) == 18);
  target(p, "other/keep.me");
  assert(fsx_size(p) == 9);
  assert(s.ninstalled == 0 && s.pending.op == OP_NONE);
  snprintf(p, sizeof p, "%s/backup", DATA);
  assert(!fsx_exists(p));
  state_free(&s);

  /* clean up the foreign files for the next test */
  target(p, "data/text.bin"), remove(p);
  target(p, "other/keep.me"), remove(p);
  snprintf(p, sizeof p, "%s/" TID, R);
  fsx_remove_tree(p);
}

static void test_power_cut_then_resume(void) {
  reset_faults();
  State s;
  assert(state_load(STATE, &s) == 0);
  InstallResult r;
  fail_fetch_at = 2; /* first file done, the second download dies */
  assert(install_run(&env, &s, &item1, &v1, &r) == INST_NET);
  assert(s.pending.op == OP_INSTALL && s.pending.ndone == 1);
  state_free(&s);

  /* the next start: state from disk, resumed from the catalog */
  reset_faults();
  assert(state_load(STATE, &s) == 0 && s.pending.op == OP_INSTALL && s.pending.ndone == 1);
  assert(install_resume(&env, &s, &cat1, &r) == INST_OK);
  assert(fetches == 2); /* only what was left */
  for (int i = 0; i < 3; i++) expect_file(v1.files[i].path, v1.files[i].dst_sha);
  assert(s.pending.op == OP_NONE);
  assert(install_remove(&env, &s, TID, &r) == INST_OK);
  state_free(&s);
}

static void test_cancel_during_apply_then_remove(void) {
  /* cancel after more and more checks until it lands inside an apply */
  int landed = 0;
  for (int t = 1; t < 400 && !landed; t++) {
    reset_faults();
    State s;
    assert(state_load(STATE, &s) == 0);
    InstallResult r;
    cancel_after_writes = t;
    InstallCode c = install_run(&env, &s, &item1, &v1, &r);
    if (c == INST_OK) {
      state_free(&s);
      break;
    }
    assert(c == INST_CANCELLED);
    if (r.stage == STAGE_APPLY) {
      landed = 1;
      char p[600];
      for (int i = 0; i < v1.nfiles; i++) {
        snprintf(p, sizeof p, "%s/" TID "/%s.uahub-part", R, v1.files[i].path);
        assert(!fsx_exists(p)); /* no half-written file left */
      }
    }
    /* the user gives up: everything goes */
    reset_faults();
    assert(install_remove(&env, &s, TID, &r) == INST_OK);
    char p[600];
    snprintf(p, sizeof p, "%s/" TID, R);
    assert(!fsx_exists(p));
    assert(s.ninstalled == 0 && s.pending.op == OP_NONE);
    state_free(&s);
  }
  assert(landed);
}

static void test_refusals(void) {
  reset_faults();
  State s;
  assert(state_load(STATE, &s) == 0);
  InstallResult r;

  free_bytes = 1000;
  assert(install_run(&env, &s, &item1, &v1, &r) == INST_SPACE);
  reset_faults();

  /* a different copy of the game: same size, other bytes -> result sha differs, nothing placed */
  char *other = blob(500000, 99);
  put(ORIG_B, other, 500000);
  assert(install_run(&env, &s, &item1, &v1, &r) == INST_GAME_DIFFERS && r.stage == STAGE_APPLY);
  char p[600];
  target(p, "data/text.bin");
  assert(!fsx_exists(p));
  /* other size: refused before applying */
  put(ORIG_B, other, 1234);
  assert(install_run(&env, &s, &item1, &v1, &r) == INST_GAME_DIFFERS);
  free(other);

  /* a broken download */
  char srv[700];
  snprintf(srv, sizeof srv, "%s/%s", SERVER, v1.files[2].key);
  put(srv, "tampered!", 9);
  assert(install_remove(&env, &s, TID, &r) == INST_OK);
  CatVariant only_new = {TID, "01.01", "EU", 0, &v1.files[2], 1};
  assert(install_run(&env, &s, &item1, &only_new, &r) == INST_DOWNLOAD_BAD);
  assert(install_remove(&env, &s, TID, &r) == INST_OK);
  state_free(&s);
}

/* A build for another version of the game: the same TID, other APP_VER. */
static CatVariant other_build(const char *app_ver, int break_text) {
  CatVariant v = v1;
  snprintf(v.app_ver, sizeof v.app_ver, "%s", app_ver);
  v.files = malloc(v1.nfiles * sizeof *v.files);
  memcpy(v.files, v1.files, v1.nfiles * sizeof *v.files);
  if (break_text) v.files[1].src_sha[0] = v.files[1].src_sha[0] == 'a' ? 'b' : 'a'; /* made from another text.bin */
  return v;
}

static void test_probe_other_version(void) {
  reset_faults();
  State s;
  assert(state_load(STATE, &s) == 0 && s.ninstalled == 0);
  InstallResult r;
  const CatVariant *v = NULL;

  /* the game's files are the ones the build was made from: it fits, nothing downloaded */
  assert(install_probe(&env, &item1, TID, &v, &r) == INST_OK && v == &v1 && fetches == 0);

  /* installed on the game as it is (01.02): the record keeps the game's version, so it is not "changed" */
  InstallEnv on_new = env;
  on_new.game_ver = "01.02";
  assert(install_run(&on_new, &s, &item1, v, &r) == INST_OK);
  StInstall *in = state_find(&s, TID);
  assert(strcmp(in->app_ver, "01.02") == 0);
  Game g = {.app_ver = "01.02"};
  assert(install_status(&env, in, &g) == STATUS_OK);
  assert(install_remove(&env, &s, TID, &r) == INST_OK);

  /* the newest build first; one whose original differs is skipped */
  CatVariant bad = other_build("01.03", 1), two[2] = {v1, bad};
  CatItem item = item1;
  item.variants = two, item.nvariants = 2;
  assert(install_probe(&env, &item, TID, &v, &r) == INST_OK && v == &two[0]);

  /* no build fits: nothing downloaded, nothing pending, nothing installed */
  item.variants = &bad, item.nvariants = 1;
  fetches = 0;
  assert(install_probe(&env, &item, TID, &v, &r) == INST_NO_FIT && !v && fetches == 0);
  assert(s.pending.op == OP_NONE && s.ninstalled == 0);

  /* a file in rePatch is out of the way while the original is read, and back after */
  char t[600], aside[700];
  target(t, "data/text.bin");
  put(t, "someone else's mod", 18);
  snprintf(aside, sizeof aside, "%s.uahub-aside", t);
  assert(install_probe(&env, &item1, TID, &v, &r) == INST_OK && fsx_size(t) == 18 && !fsx_exists(aside));
  /* a power cut left it aside: the next probe puts it back */
  assert(fsx_replace(t, aside) == 0);
  assert(install_probe(&env, &item1, TID, &v, &r) == INST_OK && fsx_size(t) == 18 && !fsx_exists(aside));
  /* cancelled while reading: the file is back too */
  cancel_after_writes = 0;
  assert(install_probe(&env, &item1, TID, &v, &r) == INST_CANCELLED && fsx_size(t) == 18 && !fsx_exists(aside));
  reset_faults();
  remove(t);
  snprintf(t, sizeof t, "%s/" TID, R);
  fsx_remove_tree(t);
  free(bad.files);
  state_free(&s);
}

static void test_state_roundtrip(void) {
  char p[600];
  snprintf(p, sizeof p, "%s/rt/state.json", root);
  State s = {0};
  s.schema = 1;
  strcpy(s.install_id, "7KQ2M9XA");
  State l;
  assert(state_save(p, &s) == 0 && state_load(p, &l) == 0 && strcmp(l.install_id, "7KQ2M9XA") == 0 && !l.stats_off);
  state_free(&l);
  assert(l.sort == SORT_TITLE && !l.on_console);
  s.stats_off = 1, s.sort = SORT_NEW, s.on_console = 1;
  assert(state_save(p, &s) == 0 && state_load(p, &l) == 0 && l.stats_off && l.sort == SORT_NEW && l.on_console);
  state_free(&l);
  /* only the .tmp survived a power cut */
  char tmp[700];
  snprintf(tmp, sizeof tmp, "%s.tmp", p);
  rename(p, tmp);
  assert(state_load(p, &l) == 0 && strcmp(l.install_id, "7KQ2M9XA") == 0);
  state_free(&l);
  /* a newer schema is not read */
  put(p, "{\"schema\":2}", 12);
  assert(state_load(p, &l) == -1);
}

int main(int argc, char **argv) {
  assert(argc == 2);
  snprintf(root, sizeof root, "%s", argv[1]);
  setup();
  test_state_roundtrip();
  test_install_update_remove();
  test_power_cut_then_resume();
  test_cancel_during_apply_then_remove();
  test_probe_other_version();
  test_refusals(); /* last: it breaks the game's text.bin */
  (void)M1, (void)M2;
  puts("install_test: ok");
  return 0;
}
