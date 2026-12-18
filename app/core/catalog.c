#include "catalog.h"

#include <stdlib.h>
#include <string.h>

#include "cJSON.h"

static char *dup_str(const cJSON *o, const char *key) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
  return cJSON_IsString(v) && v->valuestring ? strdup(v->valuestring) : NULL;
}

static int64_t num(const cJSON *o, const char *key, int64_t fallback) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
  if (!cJSON_IsNumber(v) || v->valuedouble < 0 || v->valuedouble > 9007199254740991.0) return fallback;
  return (int64_t)v->valuedouble;
}

static int is_sha(const char *s) {
  if (!s || strlen(s) != 64) return 0;
  for (const char *p = s; *p; p++)
    if (!((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f'))) return 0;
  return 1;
}

static int get_sha(const cJSON *o, const char *key, char out[65]) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
  if (!cJSON_IsString(v) || !is_sha(v->valuestring)) return 0;
  memcpy(out, v->valuestring, 65);
  return 1;
}

/* Copy a short string that must match a fixed shape. */
static int get_fixed(const cJSON *o, const char *key, char *out, size_t cap) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
  if (!cJSON_IsString(v) || !v->valuestring || strlen(v->valuestring) >= cap) return 0;
  strcpy(out, v->valuestring);
  return 1;
}

int safe_path(const char *p) {
  if (!p || !*p || *p == '/' || strchr(p, '\\') || strstr(p, "..") || strstr(p, "//")) return 0;
  if (p[strlen(p) - 1] == '/') return 0;
  return 1;
}

static int is_tid(const char *s) {
  if (strlen(s) != 9) return 0;
  for (int i = 0; i < 4; i++)
    if (s[i] < 'A' || s[i] > 'Z') return 0;
  for (int i = 4; i < 9; i++)
    if (s[i] < '0' || s[i] > '9') return 0;
  return 1;
}

static int is_app_ver(const char *s) {
  return strlen(s) == 5 && s[0] >= '0' && s[0] <= '9' && s[1] >= '0' && s[1] <= '9' && s[2] == '.' && s[3] >= '0' &&
         s[3] <= '9' && s[4] >= '0' && s[4] <= '9';
}

static void free_file(CatFile *f) {
  free(f->path);
  free(f->key);
}

static int parse_file(const cJSON *o, CatFile *f) {
  memset(f, 0, sizeof *f);
  f->path = dup_str(o, "path");
  f->key = dup_str(o, "key");
  const cJSON *kind = cJSON_GetObjectItemCaseSensitive(o, "kind");
  const cJSON *dst = cJSON_GetObjectItemCaseSensitive(o, "dst");
  f->size = num(o, "size", -1);
  f->dst_size = num(dst, "size", -1);
  int ok = safe_path(f->path) && f->key && *f->key && f->size > 0 && f->dst_size >= 0 && get_sha(o, "sha256", f->sha) &&
           get_sha(dst, "sha256", f->dst_sha) && cJSON_IsString(kind);
  if (ok && strcmp(kind->valuestring, "delta") == 0) {
    f->kind = FILE_DELTA;
    const cJSON *source = cJSON_GetObjectItemCaseSensitive(o, "source");
    const cJSON *src = cJSON_GetObjectItemCaseSensitive(o, "src");
    f->source = !cJSON_IsString(source)                    ? SOURCE_NONE
                : strcmp(source->valuestring, "app") == 0   ? SOURCE_APP
                : strcmp(source->valuestring, "patch") == 0 ? SOURCE_PATCH
                                                            : SOURCE_NONE;
    f->src_size = num(src, "size", -1);
    ok = f->source != SOURCE_NONE && f->src_size >= 0 && get_sha(src, "sha256", f->src_sha);
  } else if (ok && strcmp(kind->valuestring, "new") == 0) {
    f->kind = FILE_NEW;
    f->source = SOURCE_NONE;
    f->src_size = -1;
  } else {
    ok = 0;
  }
  if (!ok) free_file(f);
  return ok;
}

static void free_variant(CatVariant *v) {
  for (int i = 0; i < v->nfiles; i++) free_file(&v->files[i]);
  free(v->files);
}

static int parse_variant(const cJSON *o, CatVariant *v) {
  memset(v, 0, sizeof *v);
  if (!get_fixed(o, "tid", v->tid, sizeof v->tid) || !is_tid(v->tid)) return 0;
  if (!get_fixed(o, "app_ver", v->app_ver, sizeof v->app_ver) || !is_app_ver(v->app_ver)) return 0;
  get_fixed(o, "region", v->region, sizeof v->region);
  v->space = num(o, "space", 0);
  const cJSON *files = cJSON_GetObjectItemCaseSensitive(o, "files");
  int n = cJSON_GetArraySize(files);
  if (!cJSON_IsArray(files) || n == 0) return 0;
  v->files = calloc(n, sizeof *v->files);
  const cJSON *f;
  cJSON_ArrayForEach(f, files) {
    /* one bad file makes the variant unusable: a half translation is worse than none */
    if (!parse_file(f, &v->files[v->nfiles])) {
      free_variant(v);
      return 0;
    }
    v->nfiles++;
  }
  return 1;
}

static void free_asset(CatAsset *a) {
  free(a->path);
  free(a->key);
}

static int parse_asset(const cJSON *o, CatAsset *a, const char *path_key) {
  memset(a, 0, sizeof *a);
  if (!cJSON_IsObject(o)) return 0;
  a->key = dup_str(o, "key");
  a->path = path_key ? dup_str(o, path_key) : NULL;
  a->size = num(o, "size", -1);
  if (!a->key || !get_sha(o, "sha256", a->sha)) {
    free_asset(a);
    memset(a, 0, sizeof *a);
    return 0;
  }
  return 1;
}

static void free_item(CatItem *it) {
  char **s[] = {&it->slug, &it->title, &it->version, &it->released, &it->updated, &it->description,
                &it->changelog, &it->authors, &it->authors_url, &it->hint, &it->min_app};
  for (size_t i = 0; i < sizeof s / sizeof *s; i++) free(*s[i]);
  free_asset(&it->icon);
  free_asset(&it->banner);
  for (int i = 0; i < it->nshots; i++) free_asset(&it->shots[i]);
  free(it->shots);
  for (int i = 0; i < it->nvariants; i++) free_variant(&it->variants[i]);
  free(it->variants);
}

static int parse_item(const cJSON *o, CatItem *it) {
  memset(it, 0, sizeof *it);
  it->slug = dup_str(o, "slug");
  it->title = dup_str(o, "title");
  it->version = dup_str(o, "version");
  it->released = dup_str(o, "released");
  it->updated = dup_str(o, "updated");
  it->description = dup_str(o, "description");
  it->changelog = dup_str(o, "changelog");
  it->authors = dup_str(o, "authors");
  it->authors_url = dup_str(o, "authors_url");
  it->hint = dup_str(o, "hint");
  it->min_app = dup_str(o, "min_app");
  const cJSON *t = cJSON_GetObjectItemCaseSensitive(o, "text"), *x = cJSON_GetObjectItemCaseSensitive(o, "textures");
  it->text_pct = cJSON_IsNumber(t) ? t->valueint : -1;
  it->textures_pct = cJSON_IsNumber(x) ? x->valueint : -1;
  it->voice = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "voice"));
  it->installs = (int)num(o, "installs", 0);
  parse_asset(cJSON_GetObjectItemCaseSensitive(o, "icon"), &it->icon, NULL);
  parse_asset(cJSON_GetObjectItemCaseSensitive(o, "banner"), &it->banner, NULL);

  const cJSON *shots = cJSON_GetObjectItemCaseSensitive(o, "screenshots"), *s;
  if (cJSON_IsArray(shots) && cJSON_GetArraySize(shots) > 0) {
    it->shots = calloc(cJSON_GetArraySize(shots), sizeof *it->shots);
    cJSON_ArrayForEach(s, shots) if (parse_asset(s, &it->shots[it->nshots], "caption")) it->nshots++;
  }

  const cJSON *variants = cJSON_GetObjectItemCaseSensitive(o, "variants"), *v;
  if (cJSON_IsArray(variants) && cJSON_GetArraySize(variants) > 0) {
    it->variants = calloc(cJSON_GetArraySize(variants), sizeof *it->variants);
    cJSON_ArrayForEach(v, variants) if (parse_variant(v, &it->variants[it->nvariants])) it->nvariants++;
  }

  /* a program: what to download and the title id it installs as; the translation's own variants do not apply */
  const cJSON *kind = cJSON_GetObjectItemCaseSensitive(o, "kind"), *vpk = cJSON_GetObjectItemCaseSensitive(o, "vpk");
  if (cJSON_IsString(kind) && strcmp(kind->valuestring, "vpk") == 0) {
    it->vpk_size = num(vpk, "size", -1);
    it->vpk = cJSON_IsObject(vpk) && it->vpk_size > 0 && get_sha(vpk, "sha256", it->vpk_sha) && get_fixed(vpk, "tid", it->vpk_tid, sizeof it->vpk_tid) &&
              is_tid(it->vpk_tid);
    for (int i = 0; i < it->nvariants; i++) free_variant(&it->variants[i]);
    it->nvariants = 0;
  }
  if (!it->slug || !*it->slug || !it->title || !it->version || (it->nvariants == 0 && !it->vpk)) {
    free_item(it);
    return 0;
  }
  return 1;
}

static void parse_hub(const cJSON *o, CatHub *h) {
  memset(h, 0, sizeof *h);
  if (!cJSON_IsObject(o)) return;
  h->version = dup_str(o, "version");
  h->min_version = dup_str(o, "min_version");
  h->notes = dup_str(o, "notes");
  h->released = dup_str(o, "released");
  const cJSON *files = cJSON_GetObjectItemCaseSensitive(o, "files"), *f;
  int n = cJSON_GetArraySize(files), ok = h->version && cJSON_IsArray(files) && n > 0;
  if (ok) {
    h->files = calloc(n, sizeof *h->files);
    cJSON_ArrayForEach(f, files) {
      CatAsset *a = &h->files[h->nfiles];
      if (!parse_asset(f, a, "path") || !safe_path(a->path) || a->size < 0) {
        ok = 0;
        break;
      }
      h->nfiles++;
    }
  }
  h->present = ok;
}

static void free_hub(CatHub *h) {
  free(h->version);
  free(h->min_version);
  free(h->notes);
  free(h->released);
  for (int i = 0; i < h->nfiles; i++) free_asset(&h->files[i]);
  free(h->files);
  memset(h, 0, sizeof *h);
}

int catalog_parse(const char *json, Catalog *c) {
  memset(c, 0, sizeof *c);
  cJSON *root = cJSON_Parse(json);
  if (!cJSON_IsObject(root)) {
    cJSON_Delete(root);
    return -1;
  }
  c->v = (int)num(root, "v", 0);
  c->app = dup_str(root, "app");
  if (c->v != CATALOG_FORMAT) {
    cJSON_Delete(root);
    return c->v > CATALOG_FORMAT ? -2 : -1;
  }
  parse_hub(cJSON_GetObjectItemCaseSensitive(root, "hub"), &c->hub);
  if (!c->hub.present) free_hub(&c->hub);
  const cJSON *items = cJSON_GetObjectItemCaseSensitive(root, "items"), *it;
  if (!cJSON_IsArray(items)) {
    cJSON_Delete(root);
    catalog_free(c);
    return -1;
  }
  int n = cJSON_GetArraySize(items);
  c->items = calloc(n ? n : 1, sizeof *c->items);
  cJSON_ArrayForEach(it, items) if (parse_item(it, &c->items[c->nitems])) c->nitems++;
  cJSON_Delete(root);
  return 0;
}

void catalog_free(Catalog *c) {
  free(c->app);
  free_hub(&c->hub);
  for (int i = 0; i < c->nitems; i++) free_item(&c->items[i]);
  free(c->items);
  memset(c, 0, sizeof *c);
}

const CatVariant *catalog_variant(const CatItem *item, const char *tid, const char *app_ver) {
  for (int i = 0; i < item->nvariants; i++)
    if (strcmp(item->variants[i].tid, tid) == 0 && strcmp(item->variants[i].app_ver, app_ver) == 0) return &item->variants[i];
  return NULL;
}

const CatItem *catalog_item(const Catalog *c, const char *slug) {
  for (int i = 0; i < c->nitems; i++)
    if (strcmp(c->items[i].slug, slug) == 0) return &c->items[i];
  return NULL;
}

int version_cmp(const char *a, const char *b) {
  while (*a || *b) {
    long x = strtol(a, (char **)&a, 10), y = strtol(b, (char **)&b, 10);
    if (x != y) return x < y ? -1 : 1;
    if (*a == '.') a++;
    if (*b == '.') b++;
    if ((*a && (*a < '0' || *a > '9')) || (*b && (*b < '0' || *b > '9'))) break;
  }
  return 0;
}
