#include "games.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sfo.h"

char *read_file(const char *path, long *len) {
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  char *buf = NULL;
  long n = -1;
  if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) >= 0 && fseek(f, 0, SEEK_SET) == 0 && (buf = malloc(n + 1))) {
    if (fread(buf, 1, n, f) != (size_t)n) {
      free(buf);
      buf = NULL;
    } else {
      buf[n] = 0;
    }
  }
  fclose(f);
  if (buf && len) *len = n;
  return buf;
}

static int is_tid(const char *s) {
  if (strlen(s) != 9) return 0;
  for (int i = 0; i < 9; i++)
    if (i < 4 ? (s[i] < 'A' || s[i] > 'Z') : (s[i] < '0' || s[i] > '9')) return 0;
  return 1;
}

/* TITLE_ID must match the folder; APP_VER must look like "01.00". */
static int read_sfo(const char *dir, const char *tid, char *app_ver, char *title, size_t title_cap) {
  char path[160], id[16] = "";
  snprintf(path, sizeof path, "%s/sce_sys/param.sfo", dir);
  long len = 0;
  char *sfo = read_file(path, &len);
  if (!sfo) return -1;
  int ok = sfo_string(sfo, len, "TITLE_ID", id, sizeof id) == 0 && strcmp(id, tid) == 0 &&
           sfo_string(sfo, len, "APP_VER", app_ver, 6) == 0 && strlen(app_ver) == 5;
  if (ok && title && sfo_string(sfo, len, "TITLE", title, title_cap) != 0) snprintf(title, title_cap, "%s", tid);
  free(sfo);
  return ok ? 0 : -1;
}

int games_scan(const char *const *app_roots, int nroots, const char *patch_root, Game **out, int *n) {
  int cap = 16;
  *n = 0;
  *out = malloc(cap * sizeof **out);
  if (!*out) return -1;
  for (int r = 0; r < nroots; r++) {
    DIR *d = opendir(app_roots[r]);
    if (!d) continue;
    struct dirent *e;
    while ((e = readdir(d))) {
      if (!is_tid(e->d_name)) continue;
      int dup = 0; /* the same game on the card and the cartridge: the first root wins */
      for (int i = 0; i < *n; i++) dup |= strcmp((*out)[i].tid, e->d_name) == 0;
      if (dup) continue;
      Game g = {0};
      snprintf(g.tid, sizeof g.tid, "%s", e->d_name);
      snprintf(g.app_dir, sizeof g.app_dir, "%s/%s", app_roots[r], e->d_name);
      if (read_sfo(g.app_dir, g.tid, g.game_ver, g.title, sizeof g.title) != 0) continue;
      char patch_dir[64];
      snprintf(patch_dir, sizeof patch_dir, "%s/%s", patch_root, g.tid);
      g.has_patch = read_sfo(patch_dir, g.tid, g.app_ver, NULL, 0) == 0;
      if (!g.has_patch) memcpy(g.app_ver, g.game_ver, sizeof g.app_ver);
      if (*n == cap) {
        Game *more = realloc(*out, (cap *= 2) * sizeof **out);
        if (!more) break;
        *out = more;
      }
      (*out)[(*n)++] = g;
    }
    closedir(d);
  }
  return 0;
}
