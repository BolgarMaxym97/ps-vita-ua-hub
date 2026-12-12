/* games_test <empty temp dir>: builds fake ux0:app / gro0:app / ux0:patch trees and scans them. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "games.h"
#include "sfo.h"

static const char *root;

/* A minimal param.sfo with string entries. */
static size_t make_sfo(uint8_t *b, const char *const *kv, int n) {
  uint32_t keys = 20 + 16 * n, klen = 0;
  for (int i = 0; i < n; i++) klen += strlen(kv[2 * i]) + 1;
  klen = (klen + 3) & ~3u;
  uint32_t data = keys + klen, koff = 0, doff = 0;
  memset(b, 0, 4096);
  memcpy(b, "\0PSF", 4);
  b[4] = 1, b[5] = 1;
  memcpy(b + 8, &keys, 4);
  memcpy(b + 12, &data, 4);
  memcpy(b + 16, &n, 4);
  for (int i = 0; i < n; i++) {
    uint8_t *e = b + 20 + 16 * i;
    uint16_t ko = koff, fmt = 0x0204;
    uint32_t dl = strlen(kv[2 * i + 1]) + 1, dm = (dl + 3) & ~3u;
    memcpy(e, &ko, 2), memcpy(e + 2, &fmt, 2), memcpy(e + 4, &dl, 4), memcpy(e + 8, &dm, 4), memcpy(e + 12, &doff, 4);
    strcpy((char *)b + keys + koff, kv[2 * i]);
    strcpy((char *)b + data + doff, kv[2 * i + 1]);
    koff += strlen(kv[2 * i]) + 1;
    doff += dm;
  }
  return data + doff;
}

static void put_game(const char *base, const char *tid, const char *id_in_sfo, const char *ver, const char *title) {
  char p[512];
  snprintf(p, sizeof p, "%s/%s", root, base), mkdir(p, 0777);
  snprintf(p, sizeof p, "%s/%s/%s", root, base, tid), mkdir(p, 0777);
  snprintf(p, sizeof p, "%s/%s/%s/sce_sys", root, base, tid), mkdir(p, 0777);
  snprintf(p, sizeof p, "%s/%s/%s/sce_sys/param.sfo", root, base, tid);
  uint8_t b[4096];
  const char *kv[] = {"APP_VER", ver, "TITLE", title, "TITLE_ID", id_in_sfo};
  size_t n = make_sfo(b, kv, 3);
  FILE *f = fopen(p, "wb");
  fwrite(b, 1, n, f);
  fclose(f);
}

static const Game *find(const Game *g, int n, const char *tid) {
  for (int i = 0; i < n; i++)
    if (strcmp(g[i].tid, tid) == 0) return &g[i];
  return NULL;
}

int main(int argc, char **argv) {
  assert(argc == 2);
  root = argv[1];

  uint8_t b[4096];
  const char *kv[] = {"APP_VER", "01.01", "TITLE", "Гра", "TITLE_ID", "PCSB00360"};
  size_t n = make_sfo(b, kv, 3);
  char s[64];
  assert(sfo_string(b, n, "TITLE", s, sizeof s) == 0 && strcmp(s, "Гра") == 0);
  assert(sfo_string(b, n, "APP_VER", s, sizeof s) == 0 && strcmp(s, "01.01") == 0);
  assert(sfo_string(b, n, "NOPE", s, sizeof s) != 0);
  assert(sfo_string(b, 10, "TITLE", s, sizeof s) != 0);
  assert(sfo_string("XPSF0000000000000000", 20, "TITLE", s, sizeof s) != 0);

  put_game("app", "PCSB00360", "PCSB00360", "01.00", "Rayman Legends");
  put_game("patch", "PCSB00360", "PCSB00360", "01.01", "Rayman Legends");
  put_game("app", "PCSE00001", "PCSE00001", "01.00", "No update");
  put_game("app", "PCSE00002", "PCSE99999", "01.00", "Wrong id inside"); /* skipped */
  put_game("patch", "PCSE00003", "PCSE00003", "01.02", "Update only");    /* no game: skipped */
  put_game("cart", "PCSG00004", "PCSG00004", "01.00", "Cartridge");
  put_game("cart", "PCSE00001", "PCSE00001", "01.00", "Also on card");     /* the card's copy wins */
  char p[512];
  snprintf(p, sizeof p, "%s/app/NOTAGAME", root), mkdir(p, 0777);

  char app[512], cart[512], patch[512], none[512];
  snprintf(app, sizeof app, "%s/app", root);
  snprintf(cart, sizeof cart, "%s/cart", root);
  snprintf(none, sizeof none, "%s/missing", root);
  snprintf(patch, sizeof patch, "%s/patch", root);
  const char *roots[] = {app, cart, none};
  Game *g;
  int count;
  assert(games_scan(roots, 3, patch, &g, &count) == 0);
  assert(count == 3);
  const Game *r = find(g, count, "PCSB00360");
  assert(r && r->has_patch && strcmp(r->app_ver, "01.01") == 0 && strcmp(r->game_ver, "01.00") == 0);
  assert(strcmp(r->title, "Rayman Legends") == 0 && strstr(r->app_dir, "/app/PCSB00360"));
  r = find(g, count, "PCSE00001");
  assert(r && !r->has_patch && strcmp(r->app_ver, "01.00") == 0 && strstr(r->app_dir, "/app/"));
  r = find(g, count, "PCSG00004");
  assert(r && strstr(r->app_dir, "/cart/"));
  assert(!find(g, count, "PCSE00002") && !find(g, count, "PCSE00003"));
  free(g);
  puts("games_test: ok");
  return 0;
}
