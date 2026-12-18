#include "app.h"

#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/rtc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "fsx.h"
#include "net.h"
#include "vpk.h"

App app;

#define LOG_FILE HUB_DATA_DIR "/log.txt"
#define LOG_PREV HUB_DATA_DIR "/log_prev.txt"
#define CATALOG_CACHE HUB_DATA_DIR "/catalog.json"

static SceUID log_fd = -1;

const char *log_path(void) { return LOG_FILE; }

static uint64_t now_ms(void) { return sceKernelGetProcessTimeWide() / 1000; }

void app_log(const char *fmt, ...) {
  if (log_fd < 0) {
    fsx_mkdirs(HUB_DATA_DIR);
    fsx_replace(LOG_FILE, LOG_PREV); /* keep the previous run's log */
    log_fd = sceIoOpen(LOG_FILE, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
  }
  char buf[640];
  SceDateTime t;
  sceRtcGetCurrentClockLocalTime(&t);
  int n = snprintf(buf, sizeof buf, "%02d:%02d:%02d  ", t.hour, t.minute, t.second);
  va_list ap;
  va_start(ap, fmt);
  n += vsnprintf(buf + n, sizeof buf - n - 1, fmt, ap);
  va_end(ap);
  if (n > (int)sizeof buf - 2) n = sizeof buf - 2;
  buf[n++] = '\n';
  if (log_fd >= 0) sceIoWrite(log_fd, buf, n);
}

/* ---------------- entries ---------------- */

static InstallStatus status_cb(const StInstall *in, const Game *g, void *ctx) {
  (void)ctx;
  InstallEnv env;
  VitaEnv v = {0};
  vita_env(&env, &v, g);
  InstallStatus s = install_status(&env, in, g);
  vita_env_release(&v);
  return s;
}

void app_rebuild(void) {
  free(app.entries);
  app.entries = NULL;
  app.nentries = app.have_catalog ? view_build(&app.cat, app.games, app.ngames, &app.st, status_cb, NULL, &app.entries) : 0;
  app_relist();
}

const Entry *app_entry(int i) { return i >= 0 && i < app.nentries ? &app.entries[i] : NULL; }

int app_row_entry(int row) { return row >= 0 && row < app.nrows ? app.rows[row] : -1; }

void app_relist(void) {
  free(app.rows);
  app.rows = app.nentries ? malloc((size_t)app.nentries * sizeof *app.rows) : NULL;
  ListView v = {app.tab, app.st.sort, app.st.on_console, app.query};
  app.nrows = app.rows ? view_list(app.entries, app.nentries, &v, app.rows) : 0;
  app.sel = app.scroll = 0;
}

void app_select(int entry) {
  const Entry *e = app_entry(entry);
  for (int r = 0; e && r < app.nrows; r++)
    if (app.entries[app.rows[r]].item == e->item) app.sel = r; /* its row may be another game of it */
}

/* ---------------- jobs ---------------- */

static SceUID job_thread = -1;
static int resumed_remove;

static void on_progress(InstallStage st, int file, int nfiles, uint64_t done, uint64_t total) {
  Job *j = &app.job;
  if (st != j->stage || file != j->file) j->stage_ms = now_ms();
  j->stage = st, j->file = file, j->nfiles = nfiles, j->done = done, j->total = total;
}

static int on_cancel(void) { return app.job.cancel; }

static void load_catalog(void) {
  if (app.have_catalog) catalog_free(&app.cat);
  app.have_catalog = app.catalog_too_new = app.offline = 0;
  char url[200];
  snprintf(url, sizeof url, "%s/v1/catalog", base_url());
  char *body = NULL;
  size_t len = 0;
  NetResult r;
  if (app.chk.network && net_get_mem(url, &body, &len, 8 << 20, &r) == 0) {
    fsx_write_atomic(CATALOG_CACHE, body, len);
  } else {
    app_log("catalog: %s (HTTP %ld), using the saved copy", app.chk.network ? r.error : "no network", app.chk.network ? r.http : 0L);
    body = read_file(CATALOG_CACHE, NULL);
    app.offline = 1;
    SceIoStat st;
    static const char *months[] = {"січня", "лютого", "березня", "квітня", "травня", "червня", "липня", "серпня", "вересня", "жовтня", "листопада", "грудня"};
    if (body && sceIoGetstat(CATALOG_CACHE, &st) >= 0 && st.st_mtime.month >= 1 && st.st_mtime.month <= 12)
      snprintf(app.catalog_date, sizeof app.catalog_date, "%d %s", st.st_mtime.day, months[st.st_mtime.month - 1]);
  }
  if (!body) return;
  int p = catalog_parse(body, &app.cat);
  free(body);
  app.have_catalog = p == 0;
  app.catalog_too_new = p == -2;
  if (p == -2) app.have_catalog = 1; /* items are empty, the hub block tells what to update to */
  app_log("catalog: %d translations%s", app.have_catalog ? app.cat.nitems : 0, app.offline ? " (saved copy)" : "");
}

/* Leftovers of the stage-1 prototype in our data folder. */
static void remove_proto_leftovers(void) {
  static const char *files[] = {HUB_DATA_DIR "/proto.cfg", HUB_DATA_DIR "/installed_files.txt", HUB_DATA_DIR "/net_test.log"};
  static const char *dirs[] = {HUB_DATA_DIR "/state", HUB_DATA_DIR "/tmp"};
  for (unsigned i = 0; i < sizeof files / sizeof *files; i++) sceIoRemove(files[i]);
  for (unsigned i = 0; i < sizeof dirs / sizeof *dirs; i++) fsx_remove_tree(dirs[i]);
}

static void scan_games(void) {
  free(app.games);
  app.games = NULL;
  app.ngames = 0;
  static const char *roots[] = {"ux0:app", "gro0:app"};
  games_scan(roots, 2, "ux0:patch", &app.games, &app.ngames);
}

static void run_load(void) {
  remove_proto_leftovers();
  checks_run(&app.chk);
  app_log("console: unsafe %d, rePatch config %d loaded %d, enso %d, free %lld MB, net %d", app.chk.unsafe, app.chk.repatch_in_config,
          app.chk.repatch_loaded, app.chk.enso, (long long)(app.chk.free_bytes >> 20), app.chk.network);
  scan_games();
  load_catalog();
}

/* A homebrew program: the system installs it; the record only says which version the Hub put. */
static void run_program(void) {
  Job *j = &app.job;
  VitaEnv v = {.on_progress = on_progress, .on_cancel = on_cancel};
  app_log("%s: %s program %s %s", j->item->title, j->update ? "update to" : "install", j->item->version, j->item->vpk_tid);
  j->code = vpk_install(j->item, &v, &j->res);
  if (j->code == INST_OK && (vpk_record(&app.st, j->item) != 0 || state_save(STATE_PATH, &app.st) != 0)) {
    j->code = INST_STATE; /* installed all the same: only "update" will not show for it */
    snprintf(j->res.detail, sizeof j->res.detail, "cannot write %s", STATE_PATH);
  }
}

static void run_install(void) {
  Job *j = &app.job;
  if (j->item->vpk) {
    run_program();
    return;
  }
  InstallEnv env;
  VitaEnv v = {.on_progress = on_progress, .on_cancel = on_cancel};
  vita_env(&env, &v, j->game);
  app_log("%s: %s %s for %s %s", j->item->title, j->update ? "update to" : "install", j->item->version, j->game->tid, j->game->app_ver);
  j->code = INST_OK;
  if (!j->variant) { /* no build for this APP_VER: the user chose to try one made for another */
    const CatVariant *v = NULL;
    j->code = install_probe(&env, j->item, j->game->tid, &v, &j->res);
    app_log("probe: %s %s", install_code_name(j->code), v ? v->app_ver : j->res.detail);
    j->variant = v;
  }
  if (j->code == INST_OK) j->code = install_run(&env, &app.st, j->item, j->variant, &j->res);
  vita_env_release(&v);
}

static void run_remove(void) {
  Job *j = &app.job;
  InstallEnv env;
  VitaEnv v = {.on_progress = on_progress};
  vita_env(&env, &v, j->game);
  app_log("remove: %s", j->tid);
  j->code = install_remove(&env, &app.st, j->tid, &j->res);
  vita_env_release(&v);
}

static void run_resume(void) {
  Job *j = &app.job;
  const Game *g = NULL;
  for (int i = 0; i < app.ngames; i++)
    if (strcmp(app.games[i].tid, app.st.pending.tid) == 0) g = &app.games[i];
  j->game = g;
  snprintf(j->tid, sizeof j->tid, "%s", app.st.pending.tid);
  j->item = app.have_catalog && app.st.pending.slug ? catalog_item(&app.cat, app.st.pending.slug) : NULL;
  resumed_remove = app.st.pending.op == OP_REMOVE;
  StInstall *prev = state_find(&app.st, j->tid);
  j->update = prev && prev->version;
  InstallEnv env;
  VitaEnv v = {.on_progress = on_progress, .on_cancel = on_cancel};
  vita_env(&env, &v, g);
  app_log("resume: %s %s", app.st.pending.op == OP_INSTALL ? "install" : "remove", app.st.pending.slug ? app.st.pending.slug : "?");
  j->code = install_resume(&env, &app.st, app.have_catalog ? &app.cat : NULL, &j->res);
  vita_env_release(&v);
}

static int job_main(SceSize args, void *argp) {
  (void)args, (void)argp;
  Job *j = &app.job;
  uint64_t t0 = now_ms();
  switch (j->kind) {
  case JOB_LOAD: run_load(); break;
  case JOB_INSTALL: run_install(); break;
  case JOB_REMOVE: run_remove(); break;
  case JOB_RESUME: run_resume(); break;
  default: break;
  }
  j->ms = (uint32_t)(now_ms() - t0);
  j->finished = 1;
  return sceKernelExitDeleteThread(0);
}

static void start(JobKind k) {
  Job *j = &app.job;
  const CatItem *item = j->item;
  const CatVariant *variant = j->variant;
  const Game *game = j->game;
  int update = j->update;
  char tid[10];
  memcpy(tid, j->tid, sizeof tid);
  memset(j, 0, sizeof *j);
  j->item = item, j->variant = variant, j->game = game, j->update = update;
  memcpy(j->tid, tid, sizeof tid);
  j->kind = k;
  j->running = 1;
  j->stage_ms = now_ms();
  /* curl, OpenSSL and xdelta3 want a deep stack */
  job_thread = sceKernelCreateThread("uahub_job", job_main, 0x10000100, 1024 * 1024, 0, 0, NULL);
  if (job_thread < 0 || sceKernelStartThread(job_thread, 0, NULL) < 0) {
    app_log("cannot start a thread: 0x%08X", job_thread);
    j->code = INST_WRITE;
    j->finished = 1;
  }
}

void app_start_load(void) {
  app.keep_open = app_entry(app.cur) != NULL;
  const Entry *e = app_entry(app.keep_open ? app.cur : app_row_entry(app.sel));
  snprintf(app.keep_slug, sizeof app.keep_slug, "%s", e ? e->item->slug : "");
  snprintf(app.keep_tid, sizeof app.keep_tid, "%s", e && e->game ? e->game->tid : "");
  memset(&app.job, 0, sizeof app.job);
  start(JOB_LOAD);
}

void app_start_install(int i) {
  const Entry *e = app_entry(i);
  if (!e) return;
  if (e->item->vpk) { /* a program: its game is itself, here only when it is installed */
    app.job.item = e->item, app.job.variant = NULL, app.job.game = NULL;
    snprintf(app.job.tid, sizeof app.job.tid, "%s", e->item->vpk_tid);
    app.job.update = e->inst && e->inst->version;
    start(JOB_INSTALL);
    return;
  }
  if (!e->game || !(e->variant || e->want)) return; /* no exact build: install_probe picks one */
  app.job.item = e->item, app.job.variant = e->variant, app.job.game = e->game;
  snprintf(app.job.tid, sizeof app.job.tid, "%s", e->game->tid);
  app.job.update = e->inst && e->inst->version;
  start(JOB_INSTALL);
}

void app_start_remove(int i) {
  const Entry *e = app_entry(i);
  if (!e || !e->game || e->item->vpk) return; /* a program is removed in the system's own menu */
  app.job.item = e->item, app.job.variant = NULL, app.job.game = e->game;
  snprintf(app.job.tid, sizeof app.job.tid, "%s", e->game->tid);
  app.job.update = 0;
  start(JOB_REMOVE);
}

void app_start_resume(void) {
  app.job.item = NULL, app.job.variant = NULL, app.job.game = NULL;
  start(JOB_RESUME);
}

static void report(const char *event) {
  Job *j = &app.job;
  const CatItem *it = j->item;
  stats_send(base_url(), &app.st, event, it ? it->slug : NULL, it ? it->version : NULL, j->tid[0] ? j->tid : NULL,
             j->game ? j->game->app_ver : NULL, j->ms, j->code == INST_OK ? NULL : &j->res);
}

void app_job_done(void) {
  Job *j = &app.job;
  j->running = 0;
  j->finished = 0;
  switch (j->kind) {
  case JOB_INSTALL:
  case JOB_RESUME:
    app_log("%s: %s %s (%u s)", j->kind == JOB_RESUME ? "resume" : "install", install_code_name(j->code), j->res.detail, j->ms / 1000);
    if (j->code != INST_CANCELLED)
      report(j->code != INST_OK ? "error" : j->kind == JOB_RESUME && resumed_remove ? "remove" : j->update ? "update" : "install");
    break;
  case JOB_REMOVE:
    app_log("remove: %s %s", install_code_name(j->code), j->res.detail);
    if (j->code == INST_OK) report("remove");
    break;
  default: break;
  }
  if (j->kind != JOB_LOAD) checks_run(&app.chk); /* free space changed */
  if (j->kind == JOB_INSTALL && j->item && j->item->vpk) { /* the new program is a "game" of the list now */
    j->game = NULL;
    scan_games();
  }
  app_rebuild();
  if (j->kind == JOB_LOAD) {
    app.cur = -1;
    for (int i = 0; i < app.nentries; i++) {
      const Entry *x = &app.entries[i];
      if (strcmp(x->item->slug, app.keep_slug) != 0) continue;
      int same_game = !x->game || strcmp(x->game->tid, app.keep_tid) == 0;
      if (app.cur < 0 || same_game) app.cur = i; /* the same game of it if it is still here */
    }
    if (app.cur >= 0) app_select(app.cur);
    if (!app.keep_open) app.cur = -1;
  }
}
