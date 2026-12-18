/* catalog_test <fixtures/catalog.json> */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "catalog.h"

static char *slurp(const char *path) {
  FILE *f = fopen(path, "rb");
  assert(f);
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  rewind(f);
  char *s = malloc(n + 1);
  assert(fread(s, 1, n, f) == (size_t)n);
  s[n] = 0;
  fclose(f);
  return s;
}

#define SHA "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
#define FILE_OK                                                                                                     \
  "{\"path\":\"data/a.bin\",\"kind\":\"delta\",\"source\":\"patch\",\"src\":{\"size\":10,\"sha256\":\"" SHA "\"}," \
  "\"dst\":{\"size\":11,\"sha256\":\"" SHA "\"},\"key\":\"k/a\",\"size\":5,\"sha256\":\"" SHA "\"}"

static void test_real(const char *path) {
  char *json = slurp(path);
  Catalog c;
  assert(catalog_parse(json, &c) == 0);
  assert(c.v == 1 && strcmp(c.app, "1.0.0") == 0);
  const CatItem *it = catalog_item(&c, "rayman-legends");
  assert(it && strcmp(it->title, "Rayman Legends") == 0 && it->text_pct == 100 && it->textures_pct == -1);
  assert(strstr(it->authors, "Art-Kandy") && it->hint);
  const CatVariant *v = catalog_variant(it, "PCSB00360", "01.01");
  assert(v && v->nfiles == 2 && v->space == 425340082);
  assert(!catalog_variant(it, "PCSB00360", "01.00") && !catalog_variant(it, "PCSE00000", "01.01"));
  const CatFile *intro = &v->files[0], *ipk = &v->files[1];
  assert(strcmp(intro->path, "data/Video/Cine_GameIntro.mp4") == 0 && intro->kind == FILE_DELTA && intro->source == SOURCE_APP);
  assert(intro->src_size == 28489392 && intro->dst_size == 28512155 && intro->size == 1266757);
  assert(strncmp(intro->dst_sha, "98a0236f", 8) == 0);
  assert(strcmp(ipk->path, "data/patch_VITA.ipk") == 0 && ipk->source == SOURCE_PATCH);
  assert(strcmp(ipk->key, "rayman-legends/1.0.0/PCSB00360-0101/data/patch_VITA.ipk.vcdiff") == 0);
  catalog_free(&c);
  free(json);
}

static int items_in(const char *json) {
  Catalog c;
  int r = catalog_parse(json, &c);
  int n = r == 0 ? c.nitems : -100 + r;
  catalog_free(&c);
  return n;
}

#define ITEM(variant) "{\"v\":1,\"app\":\"1.0.0\",\"items\":[{\"slug\":\"g\",\"title\":\"G\",\"version\":\"1.0.0\",\"variants\":[" variant "]}]}"
#define VARIANT(files) "{\"tid\":\"ABCD12345\",\"app_ver\":\"01.00\",\"files\":[" files "]}"

static void test_rejects(void) {
  assert(items_in(ITEM(VARIANT(FILE_OK))) == 1);
  /* a file climbing out of rePatch, a bad hash, a delta without its source: the variant goes, so the item */
  assert(items_in(ITEM(VARIANT("{\"path\":\"../x\",\"kind\":\"new\",\"dst\":{\"size\":1,\"sha256\":\"" SHA "\"},\"key\":\"k\",\"size\":1,\"sha256\":\"" SHA "\"}"))) == 0);
  assert(items_in(ITEM(VARIANT("{\"path\":\"x\",\"kind\":\"new\",\"dst\":{\"size\":1,\"sha256\":\"ABC\"},\"key\":\"k\",\"size\":1,\"sha256\":\"" SHA "\"}"))) == 0);
  assert(items_in(ITEM(VARIANT("{\"path\":\"x\",\"kind\":\"delta\",\"dst\":{\"size\":1,\"sha256\":\"" SHA "\"},\"key\":\"k\",\"size\":1,\"sha256\":\"" SHA "\"}"))) == 0);
  /* one good file and one bad: the whole variant goes */
  assert(items_in(ITEM(VARIANT(FILE_OK ",{\"path\":\"/abs\",\"kind\":\"new\",\"dst\":{\"size\":1,\"sha256\":\"" SHA "\"},\"key\":\"k\",\"size\":1,\"sha256\":\"" SHA "\"}"))) == 0);
  /* a new file is fine without source */
  assert(items_in(ITEM(VARIANT("{\"path\":\"x/y.dat\",\"kind\":\"new\",\"dst\":{\"size\":1,\"sha256\":\"" SHA "\"},\"key\":\"k\",\"size\":1,\"sha256\":\"" SHA "\"}"))) == 1);
  /* bad title id / app_ver */
  assert(items_in(ITEM("{\"tid\":\"abcd12345\",\"app_ver\":\"01.00\",\"files\":[" FILE_OK "]}")) == 0);
  assert(items_in(ITEM("{\"tid\":\"ABCD12345\",\"app_ver\":\"1.00\",\"files\":[" FILE_OK "]}")) == 0);
  /* a good item next to a bad one stays */
  assert(items_in("{\"v\":1,\"items\":[{\"slug\":\"bad\"},{\"slug\":\"g\",\"title\":\"G\",\"version\":\"1.0.0\",\"variants\":[" VARIANT(FILE_OK) "]}]}") == 1);
  /* not a catalog, a newer format */
  assert(items_in("nope") == -101);
  assert(items_in("{\"v\":1}") == -101);
  Catalog c;
  assert(catalog_parse("{\"v\":2,\"app\":\"2.0.0\",\"items\":[]}", &c) == -2 && strcmp(c.app, "2.0.0") == 0);
  catalog_free(&c);
}

static void test_vpk(void) {
#define VPK_ITEM(kind, vpk) "{\"v\":1,\"items\":[{\"slug\":\"hb\",\"title\":\"HB\",\"version\":\"1.0.0\",\"kind\":" kind ",\"vpk\":" vpk ",\"variants\":[]}]}"
  Catalog c;
  assert(catalog_parse(VPK_ITEM("\"vpk\"", "{\"url\":\"https://x/y.vpk\",\"size\":4096,\"sha256\":\"" SHA "\",\"tid\":\"VITA00042\"}"), &c) == 0);
  assert(c.nitems == 1 && c.items[0].vpk && c.items[0].nvariants == 0 && c.items[0].vpk_size == 4096 && strcmp(c.items[0].vpk_tid, "VITA00042") == 0 &&
         strcmp(c.items[0].vpk_sha, SHA) == 0);
  catalog_free(&c);
  /* without size, hash or a title id it cannot be installed: dropped */
  assert(items_in(VPK_ITEM("\"vpk\"", "{\"size\":4096,\"sha256\":\"" SHA "\",\"tid\":\"vita00042\"}")) == 0);
  assert(items_in(VPK_ITEM("\"vpk\"", "{\"size\":0,\"sha256\":\"" SHA "\",\"tid\":\"VITA00042\"}")) == 0);
  assert(items_in(VPK_ITEM("\"vpk\"", "null")) == 0);
  /* a translation with an unknown kind still needs its variants */
  assert(items_in(VPK_ITEM("\"patch\"", "null")) == 0);
}

static void test_hub(void) {
  Catalog c;
  assert(catalog_parse("{\"v\":1,\"hub\":{\"version\":\"1.2.0\",\"min_version\":null,\"files\":[{\"path\":\"eboot.bin\",\"key\":\"hub/1.2.0/eboot.bin\",\"size\":3,\"sha256\":\"" SHA "\"},{\"path\":\"sce_sys/icon0.png\",\"key\":\"hub/1.2.0/sce_sys/icon0.png\",\"size\":0,\"sha256\":\"" SHA "\"}]},\"items\":[]}", &c) == 0);
  assert(c.hub.present && strcmp(c.hub.version, "1.2.0") == 0 && !c.hub.min_version && c.hub.nfiles == 2);
  assert(strcmp(c.hub.files[1].path, "sce_sys/icon0.png") == 0 && c.hub.files[1].size == 0);
  catalog_free(&c);
  /* a release with a bad file is ignored as a whole */
  assert(catalog_parse("{\"v\":1,\"hub\":{\"version\":\"1.2.0\",\"files\":[{\"path\":\"../eboot.bin\",\"key\":\"k\",\"size\":3,\"sha256\":\"" SHA "\"}]},\"items\":[]}", &c) == 0);
  assert(!c.hub.present);
  catalog_free(&c);
}

static void test_versions(void) {
  assert(version_cmp("1.10.0", "1.9.0") > 0);
  assert(version_cmp("1.0.0", "1.0.0") == 0);
  assert(version_cmp("1.0", "1.0.0") == 0);
  assert(version_cmp("0.3.0", "1.0.0") < 0);
  assert(version_cmp("2.0.0", "1.99.99") > 0);
  assert(safe_path("data/Video/a.mp4") && !safe_path("") && !safe_path("/a") && !safe_path("a/../b") && !safe_path("a//b") &&
         !safe_path("a\\b") && !safe_path("a/"));
}

int main(int argc, char **argv) {
  assert(argc == 2);
  test_real(argv[1]);
  test_rejects();
  test_vpk();
  test_hub();
  test_versions();
  puts("catalog_test: ok");
  return 0;
}
