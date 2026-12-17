#include "vita.h"

#include <psp2/appmgr.h>
#include <psp2/io/devctl.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/rng.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/net/netctl.h>
#include <psp2/power.h>
#include <psp2/vshbridge.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "fsx.h"
#include "games.h"
#include "net.h"
#include "sfo.h"
#include "taicfg.h"

#define PLUGIN_SRC "app0:res/repatch.skprx"
#define PLUGIN_DST "ur0:tai/repatch.skprx"
#define SELF_DIR "ux0:app/UAHB00001"
#define PKG_DIR HUB_DATA_DIR "/pkg"
#define HUB_FILES HUB_DATA_DIR "/hub_files.txt" /* paths of the Hub's files after the last self-update */

const char *base_url(void) {
  static char url[160];
  if (url[0]) return url;
  char *s = read_file(HUB_SERVER_OVERRIDE, NULL);
  if (s && sscanf(s, "%159s", url) == 1 && strncmp(url, "http", 4) == 0) {
    size_t n = strlen(url);
    while (n && url[n - 1] == '/') url[--n] = 0;
  } else {
    snprintf(url, sizeof url, "%s", HUB_URL);
  }
  free(s);
  return url;
}

/* ---------------- checks ---------------- */

static const char *active_tai_config(void) {
  return fsx_exists("ux0:tai/config.txt") ? "ux0:tai/config.txt" : "ur0:tai/config.txt";
}

int64_t free_space(void) {
  SceIoDevInfo info;
  memset(&info, 0, sizeof info);
  if (sceIoDevctl("ux0:", 0x3001, NULL, 0, &info, sizeof info) < 0) return -1;
  return (int64_t)info.free_size;
}

void checks_run(Checks *c) {
  memset(c, 0, sizeof *c);
  c->tai_config = active_tai_config();
  char *text = read_file(c->tai_config, NULL);
  c->unsafe = text != NULL;
  c->repatch_in_config = text && taicfg_has_repatch(text);
  free(text);
  int unk[2];
  c->repatch_loaded = _vshKernelSearchModuleByName("repatch", unk) >= 0;
  /* Ensō: the boot config that loads HENkaku at power-on */
  char *boot = read_file("ur0:tai/boot_config.txt", NULL);
  c->enso = boot && strstr(boot, "henkaku") != NULL;
  free(boot);
  c->free_bytes = free_space();
  net_init();
  SceNetCtlInfo ip;
  c->network = sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS, &ip) >= 0 && ip.ip_address[0] && strcmp(ip.ip_address, "0.0.0.0");
}

int repatch_install(char *msg, int cap) {
  const char *cfg = active_tai_config();
  long len = 0;
  char *text = read_file(cfg, &len);
  if (!text) return snprintf(msg, cap, "cannot read %s (unsafe homebrew off?)", cfg), -1;
  if (taicfg_has_repatch(text)) {
    free(text);
    return snprintf(msg, cap, "rePatch already in %s", cfg), 0;
  }
  long plen = 0;
  char *plugin = read_file(PLUGIN_SRC, &plen);
  int r = -1;
  char bak[64];
  snprintf(bak, sizeof bak, "%s.uahub.bak", cfg);
  char *out = NULL;
  if (!plugin) snprintf(msg, cap, "missing " PLUGIN_SRC);
  else if (fsx_write_atomic(PLUGIN_DST, plugin, plen) != 0) snprintf(msg, cap, "cannot write " PLUGIN_DST);
  else if (!fsx_exists(bak) && fsx_write_atomic(bak, text, len) != 0) snprintf(msg, cap, "cannot back up %s", cfg);
  else if (!(out = taicfg_add_repatch(text, PLUGIN_DST))) snprintf(msg, cap, "out of memory");
  else if (fsx_write_atomic(cfg, out, strlen(out)) != 0) snprintf(msg, cap, "cannot write %s (backup: %s)", cfg, bak);
  else {
    char *check = read_file(cfg, NULL);
    r = check && taicfg_has_repatch(check) ? 0 : -1;
    free(check);
    snprintf(msg, cap, r == 0 ? "rePatch added to %s, backup %s" : "%s did not verify (backup: %s)", cfg, bak);
  }
  free(out);
  free(plugin);
  free(text);
  return r;
}

int repatch_restore_config(char *msg, int cap) {
  const char *cfg = active_tai_config();
  char bak[64];
  snprintf(bak, sizeof bak, "%s.uahub.bak", cfg);
  long len = 0;
  char *b = read_file(bak, &len);
  if (!b) return snprintf(msg, cap, "no backup %s", bak), -1;
  int r = fsx_write_atomic(cfg, b, len);
  free(b);
  return snprintf(msg, cap, r == 0 ? "%s restored" : "cannot write %s", cfg), r;
}

void reboot_now(void) {
  scePowerRequestColdReset();
  for (;;) sceKernelDelayThread(1000 * 1000);
}

int launch_game(const char *tid) {
  char uri[64];
  snprintf(uri, sizeof uri, "psgm:play?titleid=%s", tid);
  return sceAppMgrLaunchAppByUri(0xFFFFF, uri);
}

/* ---------------- install environment ---------------- */

static int fetch_progress(void *ctx, uint64_t have, uint64_t total) {
  VitaEnv *v = ctx;
  sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
  if (v->on_progress) v->on_progress(STAGE_DOWNLOAD, v->file, v->nfiles, have, total);
  return v->on_cancel && v->on_cancel(); /* non-zero stops the download */
}

static int fetch(void *ctx, const char *key, const char *dest, int64_t size) {
  (void)size;
  VitaEnv *v = ctx;
  char url[700];
  snprintf(url, sizeof url, "%s/v1/f/%s", v->base_url, key);
  NetResult r;
  return net_get_file(url, dest, fetch_progress, v, &r);
}

/* The game's files as the game sees them, decrypted, read-only: the game alone for SOURCE_APP,
 * the game with its update for SOURCE_PATCH. Mounted once per install. */
static const char *source_root(void *ctx, FileSource s, const char *tid) {
  (void)tid;
  VitaEnv *v = ctx;
  int i = s == SOURCE_APP ? 0 : 1;
  if (v->mounts[i][0]) return v->mounts[i];
  const char *patch = s == SOURCE_PATCH && v->has_patch ? v->patch_dir : NULL;
  char mp[16] = {0};
  int r = sceAppMgrGameDataMount(v->app_dir, patch, NULL, mp);
  if (r < 0 && v->mounts[!i][0]) { /* the system may allow one view of a game at a time */
    sceAppMgrUmount(v->mounts[!i]);
    v->mounts[!i][0] = 0;
    memset(mp, 0, sizeof mp);
    r = sceAppMgrGameDataMount(v->app_dir, patch, NULL, mp);
  }
  if (r < 0) return NULL;
  snprintf(v->mounts[i], sizeof v->mounts[i], "%s", mp);
  return v->mounts[i];
}

static void progress(void *ctx, InstallStage st, int file, int nfiles, uint64_t done, uint64_t total) {
  VitaEnv *v = ctx;
  sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
  v->file = file, v->nfiles = nfiles;
  if (v->on_progress) v->on_progress(st, file, nfiles, done, total);
}

static int cancelled(void *ctx) {
  VitaEnv *v = ctx;
  return v->on_cancel && v->on_cancel();
}

static int64_t space(void *ctx) { return (void)ctx, free_space(); }

void vita_env(InstallEnv *env, VitaEnv *v, const Game *g) {
  memset(v->mounts, 0, sizeof v->mounts);
  v->app_dir[0] = v->patch_dir[0] = 0;
  v->has_patch = 0;
  if (g) {
    snprintf(v->app_dir, sizeof v->app_dir, "%s", g->app_dir);
    snprintf(v->patch_dir, sizeof v->patch_dir, "ux0:patch/%s", g->tid);
    v->has_patch = g->has_patch;
  }
  if (!v->base_url) v->base_url = base_url();
  *env = (InstallEnv){REPATCH_ROOT, HUB_DATA_DIR, STATE_PATH, fetch, source_root, progress, cancelled, space, v, g ? g->app_ver : NULL};
}

void vita_env_release(VitaEnv *v) {
  for (int i = 0; i < 2; i++)
    if (v->mounts[i][0]) sceAppMgrUmount(v->mounts[i]), v->mounts[i][0] = 0;
}

/* ---------------- self-update ---------------- */

/* Put src (staged, verified) at dst: dst.new, then swap by rename, so a power cut never leaves a
 * half-written file; if renames are refused, overwrite in place (as VitaDB Downloader does). */
static int place(const char *src, const char *dst) {
  char tmp[300], old[300];
  snprintf(tmp, sizeof tmp, "%s.new", dst);
  snprintf(old, sizeof old, "%s.old", dst);
  sceIoRemove(tmp);
  sceIoRemove(old);
  fsx_parent_dirs(dst);
  if (sceIoRename(src, tmp) >= 0) {
    int had = fsx_exists(dst);
    if (!had || sceIoRename(dst, old) >= 0) {
      if (sceIoRename(tmp, dst) >= 0) {
        sceIoRemove(old);
        return 0;
      }
      if (had) sceIoRename(old, dst);
    }
    sceIoRename(tmp, src);
  }
  long n = 0;
  char *d = read_file(src, &n);
  if (!d) return -1;
  SceUID fd = sceIoOpen(dst, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
  int w = fd >= 0 ? sceIoWrite(fd, d, n) : -1;
  if (fd >= 0) sceIoClose(fd);
  free(d);
  return w == n ? 0 : -1;
}

int self_update(const CatHub *hub, const char *base, char *msg, int cap) {
  fsx_remove_tree(PKG_DIR);
  for (int i = 0; i < hub->nfiles; i++) {
    const CatAsset *f = &hub->files[i];
    char dst[300], url[600], sha[65];
    int64_t size = -1;
    snprintf(dst, sizeof dst, PKG_DIR "/%s", f->path);
    snprintf(url, sizeof url, "%s/v1/f/%s", base, f->key);
    fsx_parent_dirs(dst);
    NetResult r;
    if (net_get_file(url, dst, NULL, NULL, &r) != 0 || fsx_sha256(dst, sha, &size) != 0 || size != f->size || strcmp(sha, f->sha) != 0) {
      fsx_remove_tree(PKG_DIR);
      return snprintf(msg, cap, "%s: download failed or sha256 differs (%s)", f->path, r.error), -1;
    }
  }
  long len = 0;
  char *sfo = read_file(PKG_DIR "/sce_sys/param.sfo", &len), tid[16] = "";
  int ours = sfo && sfo_string(sfo, len, "TITLE_ID", tid, sizeof tid) == 0 && strcmp(tid, "UAHB00001") == 0;
  free(sfo);
  if (!ours || !fsx_exists(PKG_DIR "/eboot.bin")) {
    fsx_remove_tree(PKG_DIR);
    return snprintf(msg, cap, "the new version is not UAHB00001"), -1;
  }

  /* app0: (our own folder) is locked while mounted; after this only ux0:app/UAHB00001 paths work */
  sceAppMgrUmount("app0:");
  int r = 0;
  for (int i = 0; i < hub->nfiles && r == 0; i++) {
    if (strcmp(hub->files[i].path, "eboot.bin") == 0) continue;
    char src[300], dst[300];
    snprintf(src, sizeof src, PKG_DIR "/%s", hub->files[i].path);
    snprintf(dst, sizeof dst, SELF_DIR "/%s", hub->files[i].path);
    r = place(src, dst);
  }
  if (r == 0) r = place(PKG_DIR "/eboot.bin", SELF_DIR "/eboot.bin"); /* last: until here the old one still runs */
  if (r == 0) {
    /* files of the previous version the new one does not have */
    char *old = read_file(HUB_FILES, NULL);
    for (char *line = old ? strtok(old, "\n") : NULL; line; line = strtok(NULL, "\n")) {
      int keep = 0;
      for (int i = 0; i < hub->nfiles && !keep; i++) keep = strcmp(hub->files[i].path, line) == 0;
      if (keep || !safe_path(line)) continue;
      char p[300];
      snprintf(p, sizeof p, SELF_DIR "/%s", line);
      sceIoRemove(p);
      char *slash = strrchr(p, '/');
      if (slash) *slash = 0, fsx_prune(p, SELF_DIR);
    }
    free(old);
    size_t cap_list = 1;
    for (int i = 0; i < hub->nfiles; i++) cap_list += strlen(hub->files[i].path) + 1;
    char *list = calloc(1, cap_list);
    for (int i = 0; i < hub->nfiles; i++) strcat(strcat(list, hub->files[i].path), "\n");
    fsx_write_atomic(HUB_FILES, list, strlen(list));
    free(list);
  }
  fsx_remove_tree(PKG_DIR);
  /* restart either way: app0: is unmounted; eboot.bin is the new one or the untouched old one */
  int e = sceAppMgrLoadExec("app0:eboot.bin", NULL, NULL);
  return snprintf(msg, cap, "%s; restart failed 0x%08X: close and open the Hub", r == 0 ? "updated" : "not updated", e), -1;
}

/* ---------------- stats ---------------- */

void stats_ensure_id(State *s) {
  if (strlen(s->install_id) == 8) return;
  static const char abc[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"; /* Crockford base32 */
  unsigned char b[8];
  sceKernelGetRandomNumber(b, sizeof b);
  for (int i = 0; i < 8; i++) s->install_id[i] = abc[b[i] & 31];
  s->install_id[8] = 0;
}

const char *install_code_name(InstallCode c) {
  static const char *names[] = {"OK", "CANCELLED", "NET", "DOWNLOAD_BAD", "SPACE", "NO_SOURCE", "GAME_DIFFERS", "WRITE", "STATE", "NOT_AVAILABLE", "NO_FIT"};
  return (unsigned)c < sizeof names / sizeof *names ? names[c] : "?";
}

static void json_str(char *out, size_t cap, const char *key, const char *v) {
  if (!v) return;
  size_t n = strlen(out);
  snprintf(out + n, cap - n, ",\"%s\":\"", key);
  n = strlen(out);
  for (; *v && n + 8 < cap; v++) {
    if (*v == '"' || *v == '\\') out[n++] = '\\', out[n++] = *v;
    else if ((unsigned char)*v < 0x20) out[n++] = ' ';
    else out[n++] = *v;
  }
  snprintf(out + n, cap - n, "\"");
}

const char *vita_fw(void) {
  static char fw[16];
  if (!fw[0]) {
    SceKernelFwInfo info = {.size = sizeof info};
    _vshSblGetSystemSwVersion(&info);
    snprintf(fw, sizeof fw, "%s", info.versionString);
  }
  return fw;
}

const char *vita_model(void) { return vshSblAimgrIsDolce() ? "PS TV" : "PS Vita"; }

void stats_send(const char *base, const State *s, const char *event, const char *slug, const char *version, const char *tid,
                const char *app_ver, uint32_t ms, const InstallResult *r) {
  if (s->stats_off) return;
  char body[1024];
  const char *fw = vita_fw();
  snprintf(body, sizeof body, "{\"v\":1,\"id\":\"%s\",\"event\":\"%s\",\"app\":\"%s\",\"ms\":%u", s->install_id, event, HUB_VERSION, (unsigned)ms);
  json_str(body, sizeof body, "model", vshSblAimgrIsDolce() ? "PSTV" : "Vita");
  json_str(body, sizeof body, "fw", fw);
  json_str(body, sizeof body, "slug", slug);
  json_str(body, sizeof body, "tv", version);
  json_str(body, sizeof body, "tid", tid);
  json_str(body, sizeof body, "app_ver", app_ver);
  if (r && r->code != INST_OK) {
    static const char *stages[] = {"prepare", "download", "apply", "finish"};
    json_str(body, sizeof body, "stage", stages[r->stage & 3]);
    json_str(body, sizeof body, "code", install_code_name(r->code));
    json_str(body, sizeof body, "detail", r->detail);
  }
  strncat(body, "}", sizeof body - strlen(body) - 1);
  char url[200];
  snprintf(url, sizeof url, "%s/v1/event", base);
  NetResult nr;
  net_post_json(url, body, &nr); /* best effort: the answer does not matter */
}
