#include "install.h"

#include <openssl/sha.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fsx.h"
#include "vcd.h"

#define PART_SUFFIX ".uahub-part"

static InstallCode fail(InstallResult *r, InstallCode code, InstallStage stage, const char *fmt, ...) {
  r->code = code;
  r->stage = stage;
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(r->detail, sizeof r->detail, fmt, ap);
  va_end(ap);
  return code;
}

static int cancelled(const InstallEnv *env) { return env->cancelled && env->cancelled(env->ctx); }

static void progress(const InstallEnv *env, InstallStage st, int i, int n, uint64_t done, uint64_t total) {
  if (env->progress) env->progress(env->ctx, st, i, n, done, total);
}

static void target(const InstallEnv *env, const char *tid, const char *path, char *out, size_t cap) {
  snprintf(out, cap, "%s/%s/%s", env->repatch, tid, path);
}

static void backup_path(const InstallEnv *env, const char *tid, const char *path, char *out, size_t cap) {
  snprintf(out, cap, "%s/backup/%s/%s", env->data, tid, path);
}

static int has_file(const StInstall *in, const char *path) {
  for (int i = 0; in && i < in->nfiles; i++)
    if (strcmp(in->files[i].path, path) == 0) return 1;
  return 0;
}

/* Our file at this path is already exactly what the variant wants (same result, still in place). */
static int already_there(const InstallEnv *env, const StInstall *in, const char *tid, const CatFile *f) {
  for (int i = 0; in && i < in->nfiles; i++)
    if (strcmp(in->files[i].path, f->path) == 0) {
      if (in->files[i].size != f->dst_size || strcmp(in->files[i].sha, f->dst_sha) != 0) return 0;
      char dst[512];
      target(env, tid, f->path, dst, sizeof dst);
      return fsx_size(dst) == f->dst_size;
    }
  return 0;
}

static int has_backup(const StInstall *in, const char *path) {
  for (int i = 0; in && i < in->nbackups; i++)
    if (strcmp(in->backups[i], path) == 0) return 1;
  return 0;
}

static void add_backup(StInstall *in, const char *path) {
  char **more = realloc(in->backups, (in->nbackups + 1) * sizeof *more);
  if (!more) return;
  in->backups = more;
  in->backups[in->nbackups++] = strdup(path);
}

/* Record a file as ours, replacing an older entry for the same path. */
static void set_file(StInstall *in, const char *path, int64_t size, const char *sha) {
  for (int i = 0; i < in->nfiles; i++)
    if (strcmp(in->files[i].path, path) == 0) {
      in->files[i].size = size;
      memcpy(in->files[i].sha, sha, 65);
      return;
    }
  StFile *more = realloc(in->files, (in->nfiles + 1) * sizeof *more);
  if (!more) return;
  in->files = more;
  in->files[in->nfiles].path = strdup(path);
  in->files[in->nfiles].size = size;
  memcpy(in->files[in->nfiles].sha, sha, 65);
  in->nfiles++;
}

static StInstall *ensure_record(State *s, const char *tid) {
  StInstall *in = state_find(s, tid);
  if (in) return in;
  StInstall *more = realloc(s->installed, (s->ninstalled + 1) * sizeof *more);
  if (!more) return NULL;
  s->installed = more;
  in = &s->installed[s->ninstalled++];
  memset(in, 0, sizeof *in);
  snprintf(in->tid, sizeof in->tid, "%s", tid);
  return in;
}

static InstallCode save(const InstallEnv *env, State *s, InstallResult *r, InstallStage st) {
  if (state_save(env->state_path, s) != 0) return fail(r, INST_STATE, st, "cannot write %s", env->state_path);
  return INST_OK;
}

/* ---- download ---- */

static InstallCode download(const InstallEnv *env, const CatFile *f, const char *dest, InstallResult *r) {
  int64_t have = fsx_size(dest);
  if (have > f->size) remove(dest), have = -1;
  if (have != f->size) {
    if (fsx_parent_dirs(dest) != 0) return fail(r, INST_WRITE, STAGE_DOWNLOAD, "mkdir for %s", dest);
    if (env->fetch(env->ctx, f->key, dest, f->size) != 0) {
      if (cancelled(env)) return fail(r, INST_CANCELLED, STAGE_DOWNLOAD, "%s", f->path);
      return fail(r, INST_NET, STAGE_DOWNLOAD, "%s", f->key);
    }
  }
  char sha[65];
  int64_t size = -1;
  if (fsx_sha256(dest, sha, &size) != 0 || size != f->size || strcmp(sha, f->sha) != 0) {
    remove(dest); /* a retry starts clean */
    return fail(r, INST_DOWNLOAD_BAD, STAGE_DOWNLOAD, "%s: %lld bytes", f->key, (long long)size);
  }
  return INST_OK;
}

/* ---- apply ---- */

typedef struct {
  FILE *src, *out;
  SHA256_CTX sha;
  uint64_t written;
  const InstallEnv *env;
  int file, nfiles;
  uint64_t total, last;
  int cancelled;
} Apply;

static long rd(void *c, uint64_t off, void *buf, size_t len) {
  Apply *a = c;
  if (fseeko(a->src, (off_t)off, SEEK_SET) != 0) return -1;
  size_t n = fread(buf, 1, len, a->src);
  return ferror(a->src) ? -1 : (long)n;
}

static int wr(void *c, const void *buf, size_t len) {
  Apply *a = c;
  if (cancelled(a->env)) {
    a->cancelled = 1;
    return -1;
  }
  SHA256_Update(&a->sha, buf, len);
  a->written += len;
  if (a->written - a->last >= (4u << 20)) {
    a->last = a->written;
    progress(a->env, STAGE_APPLY, a->file, a->nfiles, a->written, a->total);
  }
  return fwrite(buf, 1, len, a->out) == len ? 0 : -1;
}

static InstallCode apply(const InstallEnv *env, const char *tid, const CatFile *f, const char *delta_path, const char *out_path,
                         int file, int nfiles, InstallResult *r) {
  const char *root = env->source_root(env->ctx, f->source, tid);
  if (!root) return fail(r, INST_NO_SOURCE, STAGE_APPLY, "%s %s", tid, f->source == SOURCE_APP ? "app" : "patch");
  char src_path[512];
  size_t rl = strlen(root);
  /* a Vita mount point ends in ':' ("gp0:"): the path follows it directly */
  snprintf(src_path, sizeof src_path, "%s%s%s", root, rl && root[rl - 1] == ':' ? "" : "/", f->path);
  int64_t src_size = fsx_size(src_path);
  if (src_size < 0) return fail(r, INST_NO_SOURCE, STAGE_APPLY, "%s", f->path);
  /* The size is a cheap first check; the sha256 of the result is the real one. */
  if (src_size != f->src_size)
    return fail(r, INST_GAME_DIFFERS, STAGE_APPLY, "%s: %lld bytes, expected %lld", f->path, (long long)src_size, (long long)f->src_size);

  long dlen = 0;
  char *delta = read_file(delta_path, &dlen);
  if (!delta) return fail(r, INST_WRITE, STAGE_APPLY, "read %s", delta_path);
  Apply a = {0};
  a.env = env, a.file = file, a.nfiles = nfiles, a.total = (uint64_t)f->dst_size;
  a.src = fopen(src_path, "rb");
  if (fsx_parent_dirs(out_path) == 0) a.out = fopen(out_path, "wb");
  InstallCode code = INST_OK;
  if (!a.src) code = fail(r, INST_NO_SOURCE, STAGE_APPLY, "open %s", f->path);
  else if (!a.out) code = fail(r, INST_WRITE, STAGE_APPLY, "create %s", out_path);
  else {
    SHA256_Init(&a.sha);
    vcd_io io = {rd, wr, NULL, &a};
    char err[160] = "";
    int rc = vcd_apply((const uint8_t *)delta, (size_t)dlen, &io, err, sizeof err);
    if (fclose(a.out) != 0 && rc == 0) rc = -1;
    a.out = NULL;
    unsigned char md[32];
    char hex[65];
    SHA256_Final(md, &a.sha);
    for (int i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", md[i]);
    if (a.cancelled) code = fail(r, INST_CANCELLED, STAGE_APPLY, "%s", f->path);
    else if (rc != 0) code = fail(r, INST_GAME_DIFFERS, STAGE_APPLY, "%s: %s", f->path, err);
    else if ((int64_t)a.written != f->dst_size || strcmp(hex, f->dst_sha) != 0)
      code = fail(r, INST_GAME_DIFFERS, STAGE_APPLY, "%s: result does not match", f->path);
    else progress(env, STAGE_APPLY, file, nfiles, a.written, a.total);
  }
  if (a.src) fclose(a.src);
  if (a.out) fclose(a.out);
  free(delta);
  if (code != INST_OK) {
    remove(out_path);
    char dir[512];
    snprintf(dir, sizeof dir, "%s", out_path);
    char *slash = strrchr(dir, '/');
    if (slash) *slash = 0, fsx_prune(dir, env->repatch); /* no empty rePatch/<tid>/... left behind */
  }
  return code;
}

/* ---- probe: does a build fit the game as it is ---- */

#define ASIDE_SUFFIX ".uahub-aside"

/* sha256 of the original as the game sees it, with progress and cancel. 0, -1 unreadable, -2 cancelled. */
static int source_sha(const InstallEnv *env, const char *path, int file, int nfiles, int64_t size, char hex[65]) {
  FILE *f = fopen(path, "rb");
  if (!f) return -1;
  static unsigned char buf[1 << 16];
  SHA256_CTX c;
  SHA256_Init(&c);
  uint64_t done = 0, last = 0;
  size_t n;
  int rc = 0;
  while ((n = fread(buf, 1, sizeof buf, f)) > 0) {
    if (cancelled(env)) {
      rc = -2;
      break;
    }
    SHA256_Update(&c, buf, n);
    done += n;
    if (done - last >= (4u << 20)) last = done, progress(env, STAGE_PREPARE, file, nfiles, done, (uint64_t)size);
  }
  if (ferror(f)) rc = -1;
  fclose(f);
  unsigned char md[32];
  SHA256_Final(md, &c);
  for (int i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", md[i]);
  return rc;
}

/* Every original the build reads is the one it was made from. 1 fits, 0 not, -1 cancelled. */
static int fits(const InstallEnv *env, const CatVariant *v, const char *root) {
  size_t rl = strlen(root);
  for (int i = 0; i < v->nfiles; i++) {
    const CatFile *f = &v->files[i];
    if (f->kind != FILE_DELTA) continue;
    char src[512], dst[512], aside[560], hex[65];
    snprintf(src, sizeof src, "%s%s%s", root, rl && root[rl - 1] == ':' ? "" : "/", f->path);
    if (fsx_size(src) != f->src_size) return 0; /* cheap first: most other versions differ in size */
    /* rePatch may hand over what is in ux0:rePatch instead of the original: out of the way meanwhile */
    target(env, v->tid, f->path, dst, sizeof dst);
    snprintf(aside, sizeof aside, "%s" ASIDE_SUFFIX, dst);
    if (fsx_exists(aside) && !fsx_exists(dst)) fsx_replace(aside, dst); /* left by a power cut */
    int moved = fsx_exists(dst) && !fsx_exists(aside) && fsx_replace(dst, aside) == 0;
    int rc = source_sha(env, src, i, v->nfiles, f->src_size, hex);
    if (moved) fsx_replace(aside, dst);
    if (rc == -2) return -1;
    if (rc != 0 || strcmp(hex, f->src_sha) != 0) return 0;
  }
  return 1;
}

InstallCode install_probe(const InstallEnv *env, const CatItem *item, const char *tid, const CatVariant **out, InstallResult *r) {
  memset(r, 0, sizeof *r);
  *out = NULL;
  progress(env, STAGE_PREPARE, 0, 0, 0, 0);
  /* the game with its update, as it runs: a file the update replaced is not the game's own any more */
  const char *root = env->source_root(env->ctx, SOURCE_PATCH, tid);
  if (!root) return fail(r, INST_NO_SOURCE, STAGE_PREPARE, "%s", tid);
  int tried[64] = {0};
  for (;;) { /* newest first: APP_VER is "NN.NN", string order is version order */
    int best = -1;
    for (int i = 0; i < item->nvariants && i < 64; i++)
      if (!tried[i] && strcmp(item->variants[i].tid, tid) == 0 && (best < 0 || strcmp(item->variants[i].app_ver, item->variants[best].app_ver) > 0))
        best = i;
    if (best < 0) return fail(r, INST_NO_FIT, STAGE_PREPARE, "%s %s", tid, item->version);
    tried[best] = 1;
    int ok = fits(env, &item->variants[best], root);
    if (ok < 0) return fail(r, INST_CANCELLED, STAGE_PREPARE, "%s", tid);
    if (ok) {
      *out = &item->variants[best];
      return INST_OK;
    }
  }
}

/* ---- install ---- */

static int64_t remaining_space(const StPending *p, const CatVariant *v) {
  int64_t need = 0;
  for (int i = 0; i < v->nfiles; i++)
    if (!st_pending_done(p, v->files[i].path)) need += v->files[i].dst_size + v->files[i].size;
  return need;
}

/* Move files that are not ours out of the way, once per operation. */
static InstallCode back_up(const InstallEnv *env, State *s, StInstall *rec, const CatVariant *v, InstallResult *r) {
  if (s->pending.backed_up) return INST_OK;
  for (int i = 0; i < v->nfiles; i++) {
    const char *path = v->files[i].path;
    char dst[512], bak[512];
    target(env, v->tid, path, dst, sizeof dst);
    if (!fsx_exists(dst) || has_file(rec, path) || has_backup(rec, path)) continue;
    backup_path(env, v->tid, path, bak, sizeof bak);
    if (fsx_replace(dst, bak) != 0) return fail(r, INST_WRITE, STAGE_PREPARE, "backup %s", path);
    add_backup(rec, path);
    InstallCode c = save(env, s, r, STAGE_PREPARE);
    if (c != INST_OK) return c;
  }
  s->pending.backed_up = 1;
  return save(env, s, r, STAGE_PREPARE);
}

static void restore_backup(const InstallEnv *env, StInstall *rec, const char *path) {
  char dst[512], bak[512];
  target(env, rec->tid, path, dst, sizeof dst);
  backup_path(env, rec->tid, path, bak, sizeof bak);
  if (fsx_exists(bak)) fsx_replace(bak, dst);
  char dir[512];
  snprintf(dir, sizeof dir, "%s/backup/%s", env->data, rec->tid);
  char *slash = strrchr(bak, '/');
  if (slash) *slash = 0, fsx_prune(bak, dir);
  fsx_prune(dir, env->data);
  for (int i = 0; i < rec->nbackups; i++)
    if (strcmp(rec->backups[i], path) == 0) {
      free(rec->backups[i]);
      rec->backups[i] = rec->backups[--rec->nbackups];
      break;
    }
}

static void remove_target(const InstallEnv *env, const char *tid, const char *path) {
  char dst[512];
  target(env, tid, path, dst, sizeof dst);
  remove(dst);
  char *slash = strrchr(dst, '/');
  if (slash) *slash = 0, fsx_prune(dst, env->repatch);
}

static int in_variant(const CatVariant *v, const char *path) {
  for (int i = 0; i < v->nfiles; i++)
    if (strcmp(v->files[i].path, path) == 0) return 1;
  return 0;
}

InstallCode install_run(const InstallEnv *env, State *s, const CatItem *item, const CatVariant *v, InstallResult *r) {
  memset(r, 0, sizeof *r);
  StPending *p = &s->pending;
  /* a different pending operation is replaced: its files are ours in the record, nothing is lost */
  if (p->op != OP_INSTALL || strcmp(p->tid, v->tid) != 0 || !p->version || strcmp(p->version, item->version) != 0 ||
      strcmp(p->slug, item->slug) != 0 || strcmp(p->app_ver, v->app_ver) != 0) {
    st_pending_clear(p);
    p->op = OP_INSTALL;
    p->slug = strdup(item->slug);
    p->version = strdup(item->version);
    snprintf(p->tid, sizeof p->tid, "%s", v->tid);
    snprintf(p->app_ver, sizeof p->app_ver, "%s", v->app_ver);
  }
  StInstall *rec = ensure_record(s, v->tid);
  if (!rec) return fail(r, INST_WRITE, STAGE_PREPARE, "out of memory");
  if (!rec->slug) rec->slug = strdup(item->slug);

  int64_t free_bytes = env->free_space ? env->free_space(env->ctx) : -1;
  int64_t need = remaining_space(p, v);
  if (free_bytes >= 0 && free_bytes < need)
    return fail(r, INST_SPACE, STAGE_PREPARE, "%lld", (long long)need);

  InstallCode c = save(env, s, r, STAGE_PREPARE);
  if (c == INST_OK) c = back_up(env, s, rec, v, r);
  if (c != INST_OK) return c;

  for (int i = 0; i < v->nfiles; i++) {
    const CatFile *f = &v->files[i];
    if (st_pending_done(p, f->path)) continue;
    if (cancelled(env)) return fail(r, INST_CANCELLED, STAGE_DOWNLOAD, "%s", f->path);
    if (already_there(env, rec, v->tid, f)) { /* an update that did not change this file */
      st_pending_mark(p, f->path);
      if ((c = save(env, s, r, STAGE_APPLY)) != INST_OK) return c;
      continue;
    }
    progress(env, STAGE_DOWNLOAD, i, v->nfiles, 0, (uint64_t)f->size);

    char dl[512], dst[512], part[512];
    snprintf(dl, sizeof dl, "%s/dl/%s/%s%s", env->data, v->tid, f->path, f->kind == FILE_DELTA ? ".vcdiff" : "");
    target(env, v->tid, f->path, dst, sizeof dst);
    if ((c = download(env, f, dl, r)) != INST_OK) return c;

    if (f->kind == FILE_DELTA) {
      snprintf(part, sizeof part, "%s" PART_SUFFIX, dst);
      /* Whatever is still at the target is ours (foreign files were backed up): drop it first,
       * or rePatch could hand it to us instead of the game's original while we read the source. */
      remove(dst);
      if ((c = apply(env, v->tid, f, dl, part, i, v->nfiles, r)) != INST_OK) return c;
      if (fsx_replace(part, dst) != 0) return fail(r, INST_WRITE, STAGE_APPLY, "place %s", f->path);
      remove(dl);
    } else if (fsx_replace(dl, dst) != 0) {
      return fail(r, INST_WRITE, STAGE_APPLY, "place %s", f->path);
    }
    set_file(rec, f->path, f->dst_size, f->dst_sha);
    st_pending_mark(p, f->path);
    if ((c = save(env, s, r, STAGE_APPLY)) != INST_OK) return c;
  }

  /* files of the old version the new one does not have */
  progress(env, STAGE_FINISH, v->nfiles, v->nfiles, 0, 0);
  for (int i = rec->nfiles - 1; i >= 0; i--) {
    if (in_variant(v, rec->files[i].path)) continue;
    remove_target(env, v->tid, rec->files[i].path);
    if (has_backup(rec, rec->files[i].path)) restore_backup(env, rec, rec->files[i].path);
    free(rec->files[i].path);
    rec->files[i] = rec->files[--rec->nfiles];
  }
  free(rec->slug), free(rec->version);
  rec->slug = strdup(item->slug);
  rec->version = strdup(item->version);
  /* the game's version, which may be other than the build's when the user chose to install anyway */
  snprintf(rec->app_ver, sizeof rec->app_ver, "%s", env->game_ver ? env->game_ver : v->app_ver);
  st_pending_clear(p);
  char dl_dir[512];
  snprintf(dl_dir, sizeof dl_dir, "%s/dl/%s", env->data, v->tid);
  fsx_remove_tree(dl_dir);
  return save(env, s, r, STAGE_FINISH);
}

InstallCode install_remove(const InstallEnv *env, State *s, const char *tid, InstallResult *r) {
  memset(r, 0, sizeof *r);
  StPending *p = &s->pending;
  StInstall *rec = state_find(s, tid);
  if (!rec && !(p->op != OP_NONE && strcmp(p->tid, tid) == 0)) return INST_OK;
  if (p->op != OP_REMOVE || strcmp(p->tid, tid) != 0) {
    char *slug = st_strdup(rec ? rec->slug : p->slug);
    st_pending_clear(p);
    p->op = OP_REMOVE;
    p->slug = slug ? slug : strdup("");
    snprintf(p->tid, sizeof p->tid, "%s", tid);
  }
  InstallCode c = save(env, s, r, STAGE_PREPARE);
  if (c != INST_OK) return c;
  if (rec) {
    for (int i = 0; i < rec->nfiles; i++) remove_target(env, tid, rec->files[i].path);
    while (rec->nbackups > 0) restore_backup(env, rec, rec->backups[rec->nbackups - 1]);
  }
  /* leftovers of an interrupted apply */
  char dir[512];
  snprintf(dir, sizeof dir, "%s/dl/%s", env->data, tid);
  fsx_remove_tree(dir);
  state_drop(s, tid);
  st_pending_clear(p);
  return save(env, s, r, STAGE_FINISH);
}

InstallCode install_resume(const InstallEnv *env, State *s, const Catalog *c, InstallResult *r) {
  memset(r, 0, sizeof *r);
  StPending *p = &s->pending;
  if (p->op == OP_NONE) return INST_OK;
  char tid[10];
  snprintf(tid, sizeof tid, "%s", p->tid);
  if (p->op == OP_REMOVE) return install_remove(env, s, tid, r);
  const CatItem *item = c ? catalog_item(c, p->slug) : NULL;
  const CatVariant *v = item && p->version && strcmp(item->version, p->version) == 0 ? catalog_variant(item, p->tid, p->app_ver) : NULL;
  if (!v) return fail(r, INST_NOT_AVAILABLE, STAGE_PREPARE, "%s %s", p->slug, p->version ? p->version : "");
  return install_run(env, s, item, v, r);
}

InstallStatus install_status(const InstallEnv *env, const StInstall *in, const Game *g) {
  if (!g || strcmp(g->app_ver, in->app_ver) != 0) return STATUS_GAME_CHANGED;
  for (int i = 0; i < in->nfiles; i++) {
    char dst[512];
    target(env, in->tid, in->files[i].path, dst, sizeof dst);
    if (fsx_size(dst) != in->files[i].size) return STATUS_FILES_GONE;
  }
  return STATUS_OK;
}
