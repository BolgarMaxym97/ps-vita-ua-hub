/* ux0:data/uahub/state.json: what the Hub put on the console, and the operation in progress.
 * It lives outside app0:, so a Hub update keeps it. `schema` lets a newer Hub migrate it forward. */
#ifndef UAHUB_STATE_H
#define UAHUB_STATE_H

#include <stdint.h>

#define STATE_SCHEMA 1

typedef struct {
  char *path;
  int64_t size;
  char sha[65];
} StFile;

/* One translation installed for one game. */
typedef struct {
  char *slug, *version;
  char tid[10], app_ver[6];
  StFile *files;    /* ours, under ux0:rePatch/<tid>/ */
  int nfiles;
  char **backups;   /* paths of other files we moved to <data>/backup/<tid>/ and put back on removal */
  int nbackups;
} StInstall;

typedef enum { OP_NONE, OP_INSTALL, OP_REMOVE } StOp;

/* An install, update or removal that has not finished: resumed at the next start. */
typedef struct {
  StOp op;
  char *slug, *version;
  char tid[10], app_ver[6];
  int backed_up;  /* the files in the way are already in backup/ */
  char **done;    /* paths already in place */
  int ndone;
} StPending;

/* How the list is ordered: a saved preference. */
typedef enum { SORT_TITLE, SORT_NEW, SORT_COUNT } Sort;

typedef struct {
  int schema;
  char install_id[9];
  int stats_off;  /* the user turned anonymous stats off */
  Sort sort;
  int on_console; /* the list shows only games that are on the console */
  StInstall *installed;
  int ninstalled;
  StPending pending;
} State;

/* Missing file: an empty state (0). Unreadable or a newer schema: -1, and *s is empty. */
int state_load(const char *path, State *s);
int state_save(const char *path, const State *s);
void state_free(State *s);

StInstall *state_find(State *s, const char *tid);  /* one translation per game */
void state_drop(State *s, const char *tid);
void st_install_free(StInstall *in);
void st_pending_clear(StPending *p);
int st_pending_done(const StPending *p, const char *path);
void st_pending_mark(StPending *p, const char *path);
char *st_strdup(const char *s);

#endif
