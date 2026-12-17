/* The app's state shared by the screens, and the jobs that run off the drawing thread. */
#pragma once
#include <stdint.h>

#include "catalog.h"
#include "games.h"
#include "install.h"
#include "state.h"
#include "view.h"
#include "vita.h"

typedef enum {
  SCR_SPLASH,     /* A1: loading */
  SCR_CHECK,      /* A2: something on the console needs fixing */
  SCR_REBOOT,     /* A3 */
  SCR_HUB_UPDATE, /* A4 */
  SCR_NO_NET,     /* A5 */
  SCR_CATALOG,    /* B */
  SCR_GAME,       /* C1-C5 */
  SCR_GALLERY,    /* C6 */
  SCR_PROGRESS,   /* D1, D2 as an overlay */
  SCR_DONE,       /* D3, D5 */
  SCR_REMOVE,     /* D4 */
  SCR_ERROR,      /* E */
  SCR_HELP,       /* F1, F2 */
} ScreenId;

typedef enum { JOB_NONE, JOB_LOAD, JOB_INSTALL, JOB_REMOVE, JOB_RESUME } JobKind;

typedef struct {
  JobKind kind;
  volatile int running;
  volatile int finished;      /* set by the job; the drawing thread reads the results then */
  volatile int cancel;        /* asked by the user */
  volatile int stage;         /* InstallStage */
  volatile int file, nfiles;
  volatile uint64_t done, total;  /* bytes of the current step */
  uint64_t stage_ms;          /* when the current file's apply started, for the estimate */
  /* the subject */
  const CatItem *item;
  const CatVariant *variant;
  const Game *game;
  char tid[10];
  int update;                 /* the game had an older translation */
  /* the result */
  InstallCode code;
  InstallResult res;
  uint32_t ms;
} Job;

typedef struct {
  State st;
  Catalog cat;
  int have_catalog, catalog_too_new, offline;
  char catalog_date[32]; /* "11 грудня" for the offline banner */
  Checks chk;
  Game *games;
  int ngames;
  Entry *entries;
  int nentries;

  ScreenId screen, back; /* back: where ○ leads from help, gallery */
  Tab tab;
  char query[96];    /* the search, "" none */
  int *rows, nrows;  /* what the list shows: indexes in entries, after the tab, filter, search and order */
  int sel, scroll;   /* selected row, first visible row */
  int cur;           /* the entry the game page shows, -1 none */
  char keep_slug[64]; /* across a reload: the entries are rebuilt, so the open or selected game is kept by slug */
  char keep_tid[10];  /* and by title id, when the translation has several games */
  int keep_open;      /* keep_slug was an open game page, not a row of the list */
  int shot;          /* gallery position */
  int help_tab;
  int hub_later;     /* "later" on the Hub update: not asked again this run */
  int repatch_later;
  uint64_t reboot_at;
  int removed;       /* SCR_DONE shows "removed" */
  int64_t freed;     /* bytes the removal freed */
  char error_title[96], error_text[512];
  uint64_t loaded_ms;

  Job job;
} App;

extern App app;

void app_log(const char *fmt, ...);
const char *log_path(void);

/* Jobs: start one (none must be running), then poll job.finished each frame and call app_job_done. */
void app_start_load(void);
void app_start_install(int entry);
void app_start_remove(int entry);
void app_start_resume(void);
void app_job_done(void); /* applies the results on the drawing thread */

void app_rebuild(void);         /* entries from catalog + games + state */
const Entry *app_entry(int i);  /* by index in app.entries, NULL if out of range */
int app_row_entry(int row);     /* app.entries index of a list row, -1 if none */
void app_relist(void);          /* recompute rows after the tab, filter, search or order changed; selects the top */
void app_select(int entry);     /* put the list's selection on this entry's translation, if the list shows it */
