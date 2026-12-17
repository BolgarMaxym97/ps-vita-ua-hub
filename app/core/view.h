/* What the screens show, computed without drawing: one entry per catalog translation with its state
 * on this console, the tabs, the words for sizes, versions, regions and errors, and line wrapping.
 * Pure logic, tested on the host. */
#ifndef UAHUB_VIEW_H
#define UAHUB_VIEW_H
#include <stddef.h>
#include <stdint.h>

#include "catalog.h"
#include "games.h"
#include "install.h"
#include "state.h"

typedef enum {
  GS_UNFINISHED,        /* an operation on this game was interrupted */
  GS_REINSTALL,         /* installed, but the game was updated or our files are gone */
  GS_OUTDATED,          /* the same, and no build of the translation fits the game as it is now */
  GS_UPDATE,            /* a newer translation is out */
  GS_INSTALLED,
  GS_CAN_INSTALL,
  GS_NEEDS_GAME_UPDATE, /* the game is here, the translation wants a newer APP_VER of it */
  GS_OTHER_BUILD,       /* the game is here, newer than any build of the translation */
  GS_OTHER_REGION,      /* a game of the same name is here, with a title id the translation is not for */
  GS_NOT_ON_CONSOLE,
} GameState;

typedef struct {
  const CatItem *item;
  const Game *game;            /* NULL: not on the console */
  const Game *other;           /* game is NULL: the same game of another region, if it is here */
  const CatVariant *variant;   /* the build for the game as it is; NULL if none fits */
  const CatVariant *want;      /* the build to aim for when it does not fit (newest for the title) */
  const StInstall *inst;       /* our record, if any */
  GameState state;
} Entry;

typedef enum { TAB_ALL, TAB_INSTALLED, TAB_UPDATES, TAB_COUNT } Tab;

/* status(inst, game, ctx): install_status for an installed record (the caller binds the env). */
typedef InstallStatus (*StatusFn)(const StInstall *in, const Game *g, void *ctx);

/* One entry per catalog item and game on the console it is for (one, without a game, if there is
 * none), sorted: actionable first (state order above), then by title, then by title id.
 * *out is malloc'd. Returns the count. */
int view_build(const Catalog *c, const Game *games, int ngames, const State *s, StatusFn status, void *ctx, Entry **out);
int view_in_tab(const Entry *e, Tab t);
int view_count(const Entry *e, int n, Tab t); /* rows of the tab: a translation counts once */
/* The entries of one translation, one per game, in entry order. Returns how many, at most max. */
int view_siblings(const Entry *e, int n, const CatItem *it, const Entry **out, int max);

/* What the list shows: the tab, the filter and the search together. */
typedef struct {
  Tab tab;
  Sort sort;
  int on_console;    /* only games that are on the console */
  const char *query; /* "" or NULL: no search */
} ListView;

/* Every word of the query is in the title or in a title id. Letter case does not matter, and since the
 * Vita's keyboard has no Ukrainian layout, і/ї match и, є matches е, ґ matches г. */
int view_match(const CatItem *it, const char *query);
/* The entries to show, in order: rows[] (room for n) gets their indexes. Returns how many.
 * A translation with several games is one row: its first entry that passes. */
int view_list(const Entry *e, int n, const ListView *v, int *rows);

/* The games a translation is made for: one per title id, with every game version it fits. */
typedef struct {
  const char *tid, *region;
  char versions[64]; /* "01.01", "01.00 або 01.01" */
  int needs_update;  /* none of them is the 01.00 a game starts with */
} NeededGame;
int view_needed_games(const CatItem *it, NeededGame *out, int max); /* returns how many, at most max */

/* Words */
const char *state_label(GameState s);            /* "Можна встановити" ... */
void fmt_size(int64_t bytes, char *out, size_t cap);   /* "1.7 MB", "424 MB", "3.2 GB" */
void fmt_version(const char *v, char *out, size_t cap); /* "1.0.0" -> "1.0", "1.2.3" stays */
void fmt_duration(uint32_t seconds, char *out, size_t cap); /* "≈ 1 хв", "≈ 20 с" */
const char *region_name(const char *region);     /* "EU" -> "Європа" */
const char *tid_region(const char *tid);         /* "PCSB00360" -> "EU", "" if unknown */
int64_t variant_download(const CatVariant *v);   /* sum of the files' download sizes */

typedef enum { ERRK_NET, ERRK_SPACE, ERRK_FILES, ERRK_VERSION, ERRK_OTHER } ErrKind;
ErrKind error_kind(InstallCode c);

/* Wrap UTF-8 text into lines no wider than max_w by measure(): breaks at spaces, honours '\n',
 * splits a word longer than a line. Each line is written to lines[i] (NUL-terminated, cap bytes).
 * At most max_lines; if the text does not fit, the last line ends with "…".
 * Returns the number of lines. */
typedef int (*MeasureFn)(const char *text, void *ctx);
int wrap_text(const char *text, int max_w, MeasureFn measure, void *ctx, char lines[][256], int max_lines);
/* Cut one line to max_w, ending in "…" if it had to be cut. */
void ellipsize(const char *text, int max_w, MeasureFn measure, void *ctx, char *out, size_t cap);

#endif
