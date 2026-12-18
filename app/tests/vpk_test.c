/* vpk_test FIXTURES WORK: unpacking VPKs made by make_vpk_fixtures.py, and head.bin. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fsx.h"
#include "games.h"
#include "vpk.h"

static const char *fx, *work;

static int calls;
static int count(void *ctx, uint64_t done, uint64_t total) {
  (void)ctx;
  assert(done <= total);
  calls++;
  return 0;
}
static int stop(void *ctx, uint64_t done, uint64_t total) { return (void)ctx, (void)done, (void)total, 1; }

static int extract(const char *name, const char *dir, VpkProgress p, char *err) {
  char zip[512], out[512];
  snprintf(zip, sizeof zip, "%s/%s", fx, name);
  snprintf(out, sizeof out, "%s/%s", work, dir);
  fsx_remove_tree(out);
  return vpk_extract(zip, out, p, NULL, NULL, err, 256);
}

static void test_extract(void) {
  char err[256] = "", path[512], dir[512], cid[37];
  assert(extract("good.vpk", "good", count, err) == 0);
  assert(calls > 0);
  snprintf(dir, sizeof dir, "%s/good", work);
  /* the unpacked big file is byte for byte the original */
  char a[65], b[65];
  int64_t sa, sb;
  snprintf(path, sizeof path, "%s/data/big.bin", dir);
  assert(fsx_sha256(path, a, &sa) == 0);
  snprintf(path, sizeof path, "%s/big.bin", fx);
  assert(fsx_sha256(path, b, &sb) == 0);
  assert(sa == sb && strcmp(a, b) == 0);
  assert(vpk_check_dir(dir, "VITA00042", cid, err, sizeof err) == 0);
  assert(strcmp(cid, "UP0001-VITA00042_00-0000000000000042") == 0);
  assert(vpk_check_dir(dir, "VITA00043", cid, err, sizeof err) == -1); /* not what the catalog says */

  assert(extract("no_cid.vpk", "no_cid", NULL, err) == 0);
  snprintf(dir, sizeof dir, "%s/no_cid", work);
  assert(vpk_check_dir(dir, "VITA00042", cid, err, sizeof err) == 0);
  assert(strcmp(cid, "EP9000-VITA00042_00-0000000000000000") == 0);

  const char *refused_dir[][2] = {{"retail.vpk", "PCSB00001"}, {"hub.vpk", "UAHB00001"}, {"no_eboot.vpk", "VITA00042"}};
  for (int i = 0; i < 3; i++) {
    assert(extract(refused_dir[i][0], "r", NULL, err) == 0);
    snprintf(dir, sizeof dir, "%s/r", work);
    assert(vpk_check_dir(dir, refused_dir[i][1], cid, err, sizeof err) == -1);
    printf("  refused %s: %s\n", refused_dir[i][0], err);
  }

  const char *broken[] = {"evil.vpk", "abs.vpk", "bad_crc.vpk", "not_zip.vpk"};
  for (int i = 0; i < 4; i++) {
    assert(extract(broken[i], "bad", NULL, err) == -1);
    printf("  refused %s: %s\n", broken[i], err);
  }
  /* nothing escaped the folder */
  snprintf(path, sizeof path, "%s/evil.txt", work);
  assert(!fsx_exists(path));
  assert(extract("good.vpk", "stopped", stop, err) == -2);
}

/* A made-up header with the three digests where its fields say:
 * 0..0x80 at 0x80; 0x100..0x180 at 0x1A0; 0..0x1C0 at 0x1C0. */
static void put32(uint8_t *p, uint32_t v) { p[0] = v >> 24, p[1] = v >> 16, p[2] = v >> 8, p[3] = v; }
static void make_template(uint8_t *h, size_t len) {
  for (size_t i = 0; i < len; i++) h[i] = (uint8_t)(i * 7 + 3);
  put32(h, 0x7F504B47);
  put32(h + 0x08, 0x100);
  put32(h + 0x10, 0x80 + 64);
  put32(h + 0xD0, 0x80);
  put32(h + 0xD4, 0x1A0);
  put32(h + 0xE8, 0x1C0);
  memset(h + 0x30, 0, 0x30);
  memcpy(h + 0x30, "EP9000-UAHB00001_00-0000000000000000", 36);
  headbin_digest(h, 0x80, h + 0x80);
  headbin_digest(h + 0x100, 0x80, h + 0x1A0);
  headbin_digest(h, 0x1C0, h + 0x1C0);
}

static void test_headbin(void) {
  uint8_t t[0x1E0], *h = NULL;
  char err[256];
  make_template(t, sizeof t);
  assert(headbin_verify(t, sizeof t) == 0);
  assert(headbin_make(t, sizeof t, "EP9000-VITA00042_00-0000000000000000", &h, err, sizeof err) == 0);
  assert(memcmp(h + 0x30, "EP9000-VITA00042_00-0000000000000000", 36) == 0);
  assert(headbin_verify(h, sizeof t) == 0);
  assert(memcmp(h + 0x80, t + 0x80, 16) != 0 && memcmp(h + 0x1C0, t + 0x1C0, 16) != 0);
  assert(memcmp(h + 0x1A0, t + 0x1A0, 16) == 0); /* the second range has no content id */
  /* only the content id and the digests changed */
  for (size_t i = 0; i < sizeof t; i++)
    if (!((i >= 0x30 && i < 0x60) || (i >= 0x80 && i < 0x90) || (i >= 0x1A0 && i < 0x1B0) || (i >= 0x1C0 && i < 0x1D0))) assert(h[i] == t[i]);
  free(h);

  /* a template this code does not understand is refused */
  t[0x40] ^= 1;
  assert(headbin_make(t, sizeof t, "EP9000-VITA00042_00-0000000000000000", &h, err, sizeof err) == -1 && !h);
  printf("  refused a changed template: %s\n", err);
  make_template(t, sizeof t);
  t[0] = 0;
  assert(headbin_verify(t, sizeof t) == -1);
  make_template(t, sizeof t);
  put32(t + 0xE8, 0x1D8); /* digest past the end */
  assert(headbin_verify(t, sizeof t) == -1);
  make_template(t, sizeof t);
  assert(headbin_make(t, sizeof t, "short", &h, err, sizeof err) == -1);
}

static void test_record(void) {
  State s = {0};
  CatItem it = {.slug = "hb", .version = "1.0.0", .vpk = 1, .vpk_tid = "VITA00042"};
  assert(vpk_record(&s, &it) == 0);
  it.version = "1.1.0";
  assert(vpk_record(&s, &it) == 0); /* an update replaces the record */
  assert(s.ninstalled == 1 && strcmp(s.installed[0].version, "1.1.0") == 0 && s.installed[0].nfiles == 0);
  char path[512];
  snprintf(path, sizeof path, "%s/state.json", work);
  assert(state_save(path, &s) == 0);
  state_free(&s);
  assert(state_load(path, &s) == 0 && s.ninstalled == 1 && strcmp(s.installed[0].tid, "VITA00042") == 0 && strcmp(s.installed[0].slug, "hb") == 0);
  state_free(&s);
}

int main(int argc, char **argv) {
  assert(argc == 3);
  fx = argv[1], work = argv[2];
  test_extract();
  test_headbin();
  test_record();
  printf("vpk_test: ok\n");
  return 0;
}
