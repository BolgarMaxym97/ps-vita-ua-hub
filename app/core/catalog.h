/* The catalog from GET /v1/catalog (worker/docs/CATALOG.md). Pure parsing: no I/O, tested on the host.
 * An item, variant or file that does not pass the checks is dropped; the rest of the catalog stays. */
#ifndef UAHUB_CATALOG_H
#define UAHUB_CATALOG_H

#include <stdint.h>

#define CATALOG_FORMAT 1 /* the `v` this app reads */

typedef enum { FILE_DELTA, FILE_NEW } FileKind;
typedef enum { SOURCE_NONE, SOURCE_APP, SOURCE_PATCH } FileSource;

typedef struct {
  char *path;  /* under ux0:rePatch/<tid>/ */
  FileKind kind;
  FileSource source;  /* SOURCE_NONE for FILE_NEW */
  int64_t src_size;   /* -1 for FILE_NEW */
  char src_sha[65];
  int64_t dst_size;
  char dst_sha[65];
  char *key;  /* R2 key: GET /v1/f/<key> */
  int64_t size;
  char sha[65];
} CatFile;

typedef struct {
  char tid[10];     /* PCSB00360 */
  char app_ver[6];  /* 01.01 */
  char region[8];
  int64_t space;    /* bytes free on ux0: the install needs */
  CatFile *files;
  int nfiles;
} CatVariant;

typedef struct {
  char *path, *key;
  int64_t size;
  char sha[65];
} CatAsset; /* a picture or a Hub file */

typedef struct {
  char *slug, *title, *version, *released, *updated, *description, *changelog, *authors, *authors_url, *hint, *min_app;
  int text_pct, textures_pct; /* -1: unknown */
  int voice;
  int installs;
  CatAsset icon, banner; /* key NULL: none */
  CatAsset *shots;       /* path holds the caption (may be NULL) */
  int nshots;
  CatVariant *variants;
  int nvariants;
  /* a homebrew program ("kind":"vpk"): no variants; the app downloads GET /v1/vpk/<slug> and installs it */
  int vpk;
  int64_t vpk_size;
  char vpk_sha[65];
  char vpk_tid[10];
} CatItem;

typedef struct {
  int present;
  char *version, *min_version, *notes, *released;
  CatAsset *files;
  int nfiles;
} CatHub;

typedef struct {
  int v;
  char *app;  /* the first Hub version that reads this format */
  CatHub hub;
  CatItem *items;
  int nitems;
} Catalog;

/* 0 on success. -1: not JSON or not a catalog; -2: a format this app does not know (c->v and
 * c->app are still filled, to tell the user which version to update to). */
int catalog_parse(const char *json, Catalog *c);
void catalog_free(Catalog *c);

/* The variant for the console's game build: exact title id and APP_VER. NULL if none. */
const CatVariant *catalog_variant(const CatItem *item, const char *tid, const char *app_ver);
const CatItem *catalog_item(const Catalog *c, const char *slug);

/* "1.10.0" vs "1.9.0": <0, 0, >0. Missing parts count as 0. */
int version_cmp(const char *a, const char *b);

/* A relative path inside a game or the Hub: no leading '/', no "..", no backslash, no empty segment. */
int safe_path(const char *path);

#endif
