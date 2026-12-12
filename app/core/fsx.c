#include "fsx.h"

#include <dirent.h>
#include <openssl/sha.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int64_t fsx_size(const char *path) {
  struct stat st;
  if (stat(path, &st) != 0 || S_ISDIR(st.st_mode)) return -1;
  return (int64_t)st.st_size;
}

int fsx_exists(const char *path) {
  struct stat st;
  return stat(path, &st) == 0;
}

int fsx_mkdirs(const char *dir) {
  char p[512];
  if (snprintf(p, sizeof p, "%s", dir) >= (int)sizeof p) return -1;
  /* skip a device prefix like "ux0:" */
  char *s = strchr(p, ':');
  s = s ? s + 1 : p;
  if (*s == '/') s++;
  for (; *s; s++) {
    if (*s != '/') continue;
    *s = 0;
    mkdir(p, 0777);
    *s = '/';
  }
  mkdir(p, 0777);
  struct stat st;
  return stat(p, &st) == 0 && S_ISDIR(st.st_mode) ? 0 : -1;
}

int fsx_parent_dirs(const char *path) {
  char p[512];
  if (snprintf(p, sizeof p, "%s", path) >= (int)sizeof p) return -1;
  char *slash = strrchr(p, '/');
  if (!slash) return 0;
  *slash = 0;
  return fsx_mkdirs(p);
}

int fsx_replace(const char *src, const char *dst) {
  if (fsx_exists(dst) && remove(dst) != 0) return -1;
  if (fsx_parent_dirs(dst) != 0) return -1;
  return rename(src, dst) == 0 ? 0 : -1;
}

static int is_empty_dir(const char *dir) {
  DIR *d = opendir(dir);
  if (!d) return 0;
  struct dirent *e;
  int empty = 1;
  while ((e = readdir(d)))
    if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) {
      empty = 0;
      break;
    }
  closedir(d);
  return empty;
}

void fsx_prune(const char *dir, const char *stop) {
  char p[512];
  snprintf(p, sizeof p, "%s", dir);
  size_t stop_len = strlen(stop);
  while (strlen(p) > stop_len && strncmp(p, stop, stop_len) == 0 && is_empty_dir(p)) {
    if (rmdir(p) != 0) break;
    char *slash = strrchr(p, '/');
    if (!slash) break;
    *slash = 0;
  }
}

int fsx_remove_tree(const char *dir) {
  DIR *d = opendir(dir);
  if (!d) return fsx_exists(dir) ? remove(dir) : 0;
  struct dirent *e;
  char p[512];
  while ((e = readdir(d))) {
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
    snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
    struct stat st;
    if (stat(p, &st) == 0 && S_ISDIR(st.st_mode)) fsx_remove_tree(p);
    else remove(p);
  }
  closedir(d);
  return rmdir(dir);
}

int fsx_sha256(const char *path, char hex[65], int64_t *size) {
  FILE *f = fopen(path, "rb");
  if (!f) return -1;
  SHA256_CTX s;
  SHA256_Init(&s);
  size_t cap = 1 << 18, n;
  unsigned char *buf = malloc(cap);
  int64_t total = 0;
  while (buf && (n = fread(buf, 1, cap, f)) > 0) {
    SHA256_Update(&s, buf, n);
    total += n;
  }
  int err = !buf || ferror(f);
  free(buf);
  fclose(f);
  if (err) return -1;
  unsigned char md[32];
  SHA256_Final(md, &s);
  for (int i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", md[i]);
  if (size) *size = total;
  return 0;
}

int fsx_write_atomic(const char *path, const void *data, size_t len) {
  char tmp[512];
  if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) return -1;
  if (fsx_parent_dirs(path) != 0) return -1;
  FILE *f = fopen(tmp, "wb");
  if (!f) return -1;
  int ok = fwrite(data, 1, len, f) == len;
  ok &= fflush(f) == 0;
  ok &= fclose(f) == 0;
  if (!ok || fsx_size(tmp) != (int64_t)len) {
    remove(tmp);
    return -1;
  }
  return fsx_replace(tmp, path);
}
