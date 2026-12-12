#include "images.h"

#include <psp2/kernel/threadmgr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "fsx.h"
#include "net.h"
#include "vita.h"

#define MAX_IMG 128

typedef enum { IMG_QUEUED, IMG_FILE_READY, IMG_LOADED, IMG_FAILED } ImgState;

typedef struct {
  char key[160], sha[65];
  int64_t size;
  int radius;
  volatile ImgState state;
  Tex *tex;
} Img;

static Img imgs[MAX_IMG];
static volatile int nimgs;
static SceUID worker = -1;
static volatile int worker_busy, generation;

static void cache_path(const char *key, char *out, size_t cap) { snprintf(out, cap, HUB_DATA_DIR "/cache/%s", key); }

static int verified(const char *path, const Img *im) {
  char sha[65];
  int64_t size = -1;
  /* the catalog gives no size for pictures (-1): the sha256 is enough */
  return fsx_sha256(path, sha, &size) == 0 && (im->size < 0 || size == im->size) && strcmp(sha, im->sha) == 0;
}

static int worker_main(SceSize args, void *argp) {
  (void)args, (void)argp;
  int gen = generation;
  for (;;) {
    int did = 0;
    for (int i = 0; i < nimgs && gen == generation; i++) {
      Img *im = &imgs[i];
      if (im->state != IMG_QUEUED) continue;
      did = 1;
      char path[256], url[400];
      cache_path(im->key, path, sizeof path);
      if (!verified(path, im)) {
        remove(path);
        fsx_parent_dirs(path);
        snprintf(url, sizeof url, "%s/v1/f/%s", base_url(), im->key);
        NetResult r;
        if (net_get_file(url, path, NULL, NULL, &r) != 0 || !verified(path, im)) {
          remove(path);
          im->state = IMG_FAILED;
          continue;
        }
      }
      im->state = IMG_FILE_READY;
    }
    if (!did || gen != generation) break;
  }
  worker_busy = 0;
  return sceKernelExitDeleteThread(0);
}

static void kick(void) {
  if (worker_busy) return;
  worker_busy = 1;
  worker = sceKernelCreateThread("uahub_img", worker_main, 0x10000110, 512 * 1024, 0, 0, NULL);
  if (worker < 0 || sceKernelStartThread(worker, 0, NULL) < 0) worker_busy = 0;
}

Tex *img_get(const CatAsset *a, int radius) {
  if (!a || !a->key) return NULL;
  for (int i = 0; i < nimgs; i++) {
    Img *im = &imgs[i];
    if (strcmp(im->key, a->key) != 0) continue;
    if (im->state == IMG_FILE_READY) {
      char path[256];
      cache_path(im->key, path, sizeof path);
      im->tex = gfx_load_image(path);
      if (im->tex && im->radius > 0) gfx_round_corners(im->tex, im->radius);
      im->state = im->tex ? IMG_LOADED : IMG_FAILED;
    }
    if (im->state == IMG_QUEUED) kick(); /* the worker may have finished just before this was queued */
    return im->state == IMG_LOADED ? im->tex : NULL;
  }
  if (nimgs >= MAX_IMG) return NULL;
  Img *im = &imgs[nimgs];
  memset(im, 0, sizeof *im);
  snprintf(im->key, sizeof im->key, "%s", a->key);
  snprintf(im->sha, sizeof im->sha, "%s", a->sha);
  im->size = a->size;
  im->radius = radius;
  im->state = IMG_QUEUED;
  nimgs++;
  kick();
  return NULL;
}

void img_reset(void) {
  generation++;
  while (worker_busy) sceKernelDelayThread(10 * 1000);
  for (int i = 0; i < nimgs; i++) gfx_free_image(imgs[i].tex);
  nimgs = 0;
}
