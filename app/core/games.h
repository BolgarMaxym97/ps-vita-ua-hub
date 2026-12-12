/* Games on the console: <root>/<TID>/sce_sys/param.sfo under ux0:app, gro0:app (cartridge), and
 * the update in ux0:patch/<TID>. Plain POSIX file calls: the same code runs on the Vita and the host. */
#ifndef UAHUB_GAMES_H
#define UAHUB_GAMES_H

typedef struct {
  char tid[10];
  char title[128];
  char app_ver[6];      /* what a catalog variant matches: the update's if one is installed, else the game's */
  char game_ver[6];     /* the game's own APP_VER */
  char app_dir[64];     /* ux0:app/PCSB00360 */
  int has_patch;        /* ux0:patch/<tid> with a matching param.sfo */
} Game;

/* Every game found under app_roots (a missing root is skipped). *out is malloc'd; 0 on success. */
int games_scan(const char *const *app_roots, int nroots, const char *patch_root, Game **out, int *n);

/* Read a whole small file (param.sfo, state.json); malloc'd and NUL-terminated. NULL on failure. */
char *read_file(const char *path, long *len);

#endif
