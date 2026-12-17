/* Install, update and remove a translation; resume after a power cut. Knows no game in particular:
 * it does what the catalog variant lists. The platform supplies downloads and the game's originals
 * through InstallEnv, so the whole flow runs on the host in tests. */
#ifndef UAHUB_INSTALL_H
#define UAHUB_INSTALL_H

#include <stdint.h>

#include "catalog.h"
#include "games.h"
#include "state.h"

typedef enum {
  INST_OK = 0,
  INST_CANCELLED,
  INST_NET,           /* download failed */
  INST_DOWNLOAD_BAD,  /* downloaded file has the wrong size or sha256 */
  INST_SPACE,         /* not enough free space on ux0: */
  INST_NO_SOURCE,     /* the game's original file is not readable */
  INST_GAME_DIFFERS,  /* the original is not the one the delta was made for */
  INST_WRITE,         /* could not write to ux0: */
  INST_STATE,         /* could not save state.json */
  INST_NOT_AVAILABLE, /* a pending install whose translation is not in the catalog any more */
  INST_NO_FIT,        /* no build of the translation was made from this game's files */
} InstallCode;

typedef enum { STAGE_PREPARE, STAGE_DOWNLOAD, STAGE_APPLY, STAGE_FINISH } InstallStage;

typedef struct {
  const char *repatch;     /* "ux0:rePatch" */
  const char *data;        /* "ux0:data/uahub": dl/, backup/ */
  const char *state_path;  /* "ux0:data/uahub/state.json" */
  /* Download key into dest, continuing what dest already holds. 0 on success. */
  int (*fetch)(void *ctx, const char *key, const char *dest, int64_t size);
  /* The folder the game's original files are read from: SOURCE_APP the game alone, SOURCE_PATCH
   * the game with its update. NULL if it cannot be opened. */
  const char *(*source_root)(void *ctx, FileSource source, const char *tid);
  /* Optional. */
  void (*progress)(void *ctx, InstallStage stage, int file, int nfiles, uint64_t done, uint64_t total);
  int (*cancelled)(void *ctx);
  int64_t (*free_space)(void *ctx); /* bytes, -1: unknown */
  void *ctx;
  /* Optional: the game's APP_VER as it is, recorded for install_status. NULL: the variant's. */
  const char *game_ver;
} InstallEnv;

typedef struct {
  InstallCode code;
  InstallStage stage;
  char detail[256];
} InstallResult;

/* For a game whose APP_VER no build is for: the newest build of this title id that was made from the
 * game's files as they are (size and sha256 of every original, read with the update). Nothing is
 * downloaded or made pending; a file in rePatch is only moved aside while its original is read. INST_OK and *out, or INST_NO_FIT, INST_CANCELLED. */
InstallCode install_probe(const InstallEnv *env, const CatItem *item, const char *tid, const CatVariant **out, InstallResult *r);

/* Install the variant (or update to it: an installed older version is replaced). Saves state after
 * each step; on failure or cancel the operation stays pending, for install_resume or install_remove. */
InstallCode install_run(const InstallEnv *env, State *s, const CatItem *item, const CatVariant *v, InstallResult *r);

/* Remove what the Hub put for this game (also a half-done install), put back what it moved away. */
InstallCode install_remove(const InstallEnv *env, State *s, const char *tid, InstallResult *r);

/* Finish the operation a power cut interrupted. Nothing pending: INST_OK. */
InstallCode install_resume(const InstallEnv *env, State *s, const Catalog *c, InstallResult *r);

typedef enum {
  STATUS_OK,
  STATUS_GAME_CHANGED, /* the game was updated or replaced since: reinstall */
  STATUS_FILES_GONE,   /* our files were deleted or changed in size */
} InstallStatus;

/* Cheap check at each start: APP_VER and the size of every file. */
InstallStatus install_status(const InstallEnv *env, const StInstall *in, const Game *g);

#endif
