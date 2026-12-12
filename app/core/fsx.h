/* File helpers on plain POSIX calls (newlib maps them to sceIo* on the Vita). */
#ifndef UAHUB_FSX_H
#define UAHUB_FSX_H

#include <stddef.h>
#include <stdint.h>

int64_t fsx_size(const char *path); /* -1: no such file */
int fsx_exists(const char *path);
int fsx_mkdirs(const char *dir);        /* mkdir -p */
int fsx_parent_dirs(const char *path);  /* mkdir -p of the file's folder */
/* Put src at dst, replacing what is there. The Vita's rename does not replace, so dst goes first. */
int fsx_replace(const char *src, const char *dst);
/* Remove empty folders from dir up to (not including) stop. */
void fsx_prune(const char *dir, const char *stop);
int fsx_remove_tree(const char *dir);
/* sha256 of a file as lowercase hex; also its size. 0 on success. */
int fsx_sha256(const char *path, char hex[65], int64_t *size);
/* Write data to path through path.tmp + replace, so a power cut leaves the old file or the new one. */
int fsx_write_atomic(const char *path, const void *data, size_t len);

#endif
