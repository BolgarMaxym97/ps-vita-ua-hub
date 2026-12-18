/* Everything that only exists on the console: system checks, rePatch, reading the game's
 * originals, free space, launching a game, self-update, stats. The portable logic is in core/. */
#pragma once
#include <stdint.h>

#include "catalog.h"
#include "install.h"
#include "state.h"

#define REPATCH_ROOT "ux0:rePatch"
#define STATE_PATH HUB_DATA_DIR "/state.json"

/* ---- system checks ---- */
typedef struct {
  int unsafe;            /* can read the taiHEN config: unsafe homebrew is on */
  const char *tai_config;/* the active one: ux0:tai/config.txt if present, else ur0: */
  int repatch_in_config;
  int repatch_loaded;
  int enso;              /* boots into HENkaku by itself */
  int64_t free_bytes;    /* ux0:, -1 unknown */
  int network;           /* has an IP */
} Checks;

void checks_run(Checks *c);

/* Copy the bundled plugin to ur0:tai, back up and edit the active config. 0 on success
 * (a reboot is needed then); <0 with a message. Does nothing if rePatch is already listed. */
int repatch_install(char *msg, int cap);
/* Undo: put the backed-up config back. */
int repatch_restore_config(char *msg, int cap);
void reboot_now(void);

/* ---- install environment for core/install ---- */
typedef struct {
  /* filled by the caller */
  void (*on_progress)(InstallStage stage, int file, int nfiles, uint64_t done, uint64_t total);
  int (*on_cancel)(void);
  int file, nfiles; /* the last file progress was reported for */
  const char *base_url;
  /* mounts, released by vita_env_release */
  char app_dir[64], patch_dir[64];
  int has_patch;
  char mounts[2][16];
} VitaEnv;

void vita_env(InstallEnv *env, VitaEnv *v, const Game *g);
void vita_env_release(VitaEnv *v);

int64_t free_space(void);

/* Download a homebrew program (GET /v1/vpk/<slug>, checked against the catalog's size and sha256),
 * unpack it and hand it to the system installer. Progress: STAGE_DOWNLOAD, STAGE_APPLY (unpacking),
 * STAGE_FINISH (the system installs). Cancellable before STAGE_FINISH. Nothing in state.json. */
InstallCode vpk_install(const CatItem *it, VitaEnv *v, InstallResult *r);
int launch_game(const char *tid);

/* ---- self-update from the catalog's hub block. Returns only on failure (else the Hub restarts). ---- */
int self_update(const CatHub *hub, const char *base_url, char *msg, int cap);

/* ---- about the console ---- */
const char *vita_model(void); /* "PS Vita" / "PS TV" */
const char *vita_fw(void);    /* "3.65" */

/* ---- stats (nothing is sent when the user turned them off) ---- */
void stats_ensure_id(State *s);
void stats_send(const char *base_url, const State *s, const char *event, const char *slug, const char *version,
                const char *tid, const char *app_ver, uint32_t ms, const InstallResult *r);
const char *install_code_name(InstallCode c);

/* The Worker's base URL: ux0:data/uahub/server.txt when testing against a computer, else HUB_URL. */
const char *base_url(void);
