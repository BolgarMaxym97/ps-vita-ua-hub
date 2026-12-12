#include "state.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "fsx.h"
#include "games.h"

char *st_strdup(const char *s) { return s ? strdup(s) : NULL; }

static const char *str(const cJSON *o, const char *key) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
  return cJSON_IsString(v) ? v->valuestring : NULL;
}

static void fixed(const cJSON *o, const char *key, char *out, size_t cap) {
  const char *v = str(o, key);
  snprintf(out, cap, "%s", v ? v : "");
}

static char **str_list(const cJSON *arr, int *n) {
  *n = 0;
  int size = cJSON_GetArraySize(arr);
  if (!cJSON_IsArray(arr) || size == 0) return NULL;
  char **out = calloc(size, sizeof *out);
  const cJSON *v;
  cJSON_ArrayForEach(v, arr) if (cJSON_IsString(v)) out[(*n)++] = strdup(v->valuestring);
  return out;
}

static void free_list(char **l, int n) {
  for (int i = 0; i < n; i++) free(l[i]);
  free(l);
}

void st_install_free(StInstall *in) {
  free(in->slug);
  free(in->version);
  for (int i = 0; i < in->nfiles; i++) free(in->files[i].path);
  free(in->files);
  free_list(in->backups, in->nbackups);
  memset(in, 0, sizeof *in);
}

void st_pending_clear(StPending *p) {
  free(p->slug);
  free(p->version);
  free_list(p->done, p->ndone);
  memset(p, 0, sizeof *p);
}

void state_free(State *s) {
  for (int i = 0; i < s->ninstalled; i++) st_install_free(&s->installed[i]);
  free(s->installed);
  st_pending_clear(&s->pending);
  memset(s, 0, sizeof *s);
}

static const char *const sort_names[SORT_COUNT] = {"title", "new"};

static int parse(const char *json, State *s) {
  cJSON *root = cJSON_Parse(json);
  if (!cJSON_IsObject(root)) {
    cJSON_Delete(root);
    return -1;
  }
  const cJSON *schema = cJSON_GetObjectItemCaseSensitive(root, "schema");
  if (!cJSON_IsNumber(schema) || schema->valueint > STATE_SCHEMA) {
    cJSON_Delete(root);
    return -1;
  }
  s->schema = STATE_SCHEMA; /* schema 1 is the first: nothing to migrate yet */
  fixed(root, "install_id", s->install_id, sizeof s->install_id);
  s->stats_off = cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(root, "stats"));
  const char *sort = str(root, "sort");
  for (int i = 0; sort && i < SORT_COUNT; i++)
    if (strcmp(sort, sort_names[i]) == 0) s->sort = (Sort)i;
  s->on_console = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "on_console"));

  const cJSON *list = cJSON_GetObjectItemCaseSensitive(root, "installed"), *it;
  int n = cJSON_GetArraySize(list);
  if (cJSON_IsArray(list) && n > 0) {
    s->installed = calloc(n, sizeof *s->installed);
    cJSON_ArrayForEach(it, list) {
      StInstall *in = &s->installed[s->ninstalled];
      in->slug = st_strdup(str(it, "slug"));
      in->version = st_strdup(str(it, "version"));
      fixed(it, "tid", in->tid, sizeof in->tid);
      fixed(it, "app_ver", in->app_ver, sizeof in->app_ver);
      const cJSON *files = cJSON_GetObjectItemCaseSensitive(it, "files"), *f;
      int nf = cJSON_GetArraySize(files);
      if (cJSON_IsArray(files) && nf > 0) {
        in->files = calloc(nf, sizeof *in->files);
        cJSON_ArrayForEach(f, files) {
          const char *p = str(f, "path"), *sha = str(f, "sha256");
          const cJSON *size = cJSON_GetObjectItemCaseSensitive(f, "size");
          if (!p || !sha || strlen(sha) != 64 || !cJSON_IsNumber(size)) continue;
          StFile *sf = &in->files[in->nfiles++];
          sf->path = strdup(p);
          sf->size = (int64_t)size->valuedouble;
          memcpy(sf->sha, sha, 65);
        }
      }
      in->backups = str_list(cJSON_GetObjectItemCaseSensitive(it, "backups"), &in->nbackups);
      if (in->slug && in->tid[0]) s->ninstalled++;
      else st_install_free(in);
    }
  }

  const cJSON *p = cJSON_GetObjectItemCaseSensitive(root, "pending");
  const char *op = str(p, "op");
  if (op) {
    StPending *pd = &s->pending;
    pd->op = !strcmp(op, "install") ? OP_INSTALL : !strcmp(op, "remove") ? OP_REMOVE : OP_NONE;
    pd->slug = st_strdup(str(p, "slug"));
    pd->version = st_strdup(str(p, "version"));
    fixed(p, "tid", pd->tid, sizeof pd->tid);
    fixed(p, "app_ver", pd->app_ver, sizeof pd->app_ver);
    pd->backed_up = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(p, "backed_up"));
    pd->done = str_list(cJSON_GetObjectItemCaseSensitive(p, "done"), &pd->ndone);
    if (pd->op == OP_NONE || !pd->slug || !pd->tid[0]) st_pending_clear(pd);
  }
  cJSON_Delete(root);
  return 0;
}

int state_load(const char *path, State *s) {
  memset(s, 0, sizeof *s);
  s->schema = STATE_SCHEMA;
  char *json = read_file(path, NULL);
  if (!json) {
    /* a power cut between removing the old file and renaming the new one leaves only .tmp */
    char tmp[512];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    json = read_file(tmp, NULL);
    if (!json) return fsx_exists(path) ? -1 : 0;
  }
  int r = parse(json, s);
  free(json);
  if (r < 0) {
    state_free(s);
    s->schema = STATE_SCHEMA;
  }
  return r;
}

static cJSON *strs(char **l, int n) {
  cJSON *a = cJSON_CreateArray();
  for (int i = 0; i < n; i++) cJSON_AddItemToArray(a, cJSON_CreateString(l[i]));
  return a;
}

int state_save(const char *path, const State *s) {
  cJSON *root = cJSON_CreateObject();
  cJSON_AddNumberToObject(root, "schema", STATE_SCHEMA);
  cJSON_AddStringToObject(root, "install_id", s->install_id);
  cJSON_AddBoolToObject(root, "stats", !s->stats_off);
  cJSON_AddStringToObject(root, "sort", sort_names[s->sort]);
  cJSON_AddBoolToObject(root, "on_console", s->on_console);
  cJSON *list = cJSON_AddArrayToObject(root, "installed");
  for (int i = 0; i < s->ninstalled; i++) {
    const StInstall *in = &s->installed[i];
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "slug", in->slug);
    cJSON_AddStringToObject(o, "version", in->version ? in->version : "");
    cJSON_AddStringToObject(o, "tid", in->tid);
    cJSON_AddStringToObject(o, "app_ver", in->app_ver);
    cJSON *files = cJSON_AddArrayToObject(o, "files");
    for (int j = 0; j < in->nfiles; j++) {
      cJSON *f = cJSON_CreateObject();
      cJSON_AddStringToObject(f, "path", in->files[j].path);
      cJSON_AddNumberToObject(f, "size", (double)in->files[j].size);
      cJSON_AddStringToObject(f, "sha256", in->files[j].sha);
      cJSON_AddItemToArray(files, f);
    }
    cJSON_AddItemToObject(o, "backups", strs(in->backups, in->nbackups));
    cJSON_AddItemToArray(list, o);
  }
  const StPending *p = &s->pending;
  if (p->op != OP_NONE) {
    cJSON *o = cJSON_AddObjectToObject(root, "pending");
    cJSON_AddStringToObject(o, "op", p->op == OP_INSTALL ? "install" : "remove");
    cJSON_AddStringToObject(o, "slug", p->slug);
    if (p->version) cJSON_AddStringToObject(o, "version", p->version);
    cJSON_AddStringToObject(o, "tid", p->tid);
    cJSON_AddStringToObject(o, "app_ver", p->app_ver);
    cJSON_AddBoolToObject(o, "backed_up", p->backed_up);
    cJSON_AddItemToObject(o, "done", strs(p->done, p->ndone));
  }
  char *json = cJSON_Print(root);
  cJSON_Delete(root);
  if (!json) return -1;
  int r = fsx_write_atomic(path, json, strlen(json));
  free(json);
  return r;
}

StInstall *state_find(State *s, const char *tid) {
  for (int i = 0; i < s->ninstalled; i++)
    if (strcmp(s->installed[i].tid, tid) == 0) return &s->installed[i];
  return NULL;
}

void state_drop(State *s, const char *tid) {
  for (int i = 0; i < s->ninstalled; i++) {
    if (strcmp(s->installed[i].tid, tid) != 0) continue;
    st_install_free(&s->installed[i]);
    memmove(&s->installed[i], &s->installed[i + 1], (s->ninstalled - i - 1) * sizeof *s->installed);
    s->ninstalled--;
    return;
  }
}

int st_pending_done(const StPending *p, const char *path) {
  for (int i = 0; i < p->ndone; i++)
    if (strcmp(p->done[i], path) == 0) return 1;
  return 0;
}

void st_pending_mark(StPending *p, const char *path) {
  if (st_pending_done(p, path)) return;
  char **more = realloc(p->done, (p->ndone + 1) * sizeof *more);
  if (!more) return;
  p->done = more;
  p->done[p->ndone++] = strdup(path);
}
