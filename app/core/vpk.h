/* A homebrew program (VPK) the catalog offers: unpacking it for the system installer, and the
 * sce_sys/package/head.bin the installer asks for. Pure file and buffer work, tested on the host;
 * the system call that installs the unpacked folder is in src/vita.c. */
#ifndef UAHUB_VPK_H
#define UAHUB_VPK_H

#include <stddef.h>
#include <stdint.h>

#include "catalog.h"
#include "state.h"

/* done/total bytes written; non-zero stops the unpacking. */
typedef int (*VpkProgress)(void *ctx, uint64_t done, uint64_t total);

/* Unpack the zip at zip_path into dir (created; what is there is left). Only stored and deflated
 * entries with safe relative names; every entry's CRC is checked. 0 on success, -2 stopped by
 * progress, -1 on any other failure with the reason in err. *total (if given) gets the unpacked size
 * the central directory declares, before anything is written. */
int vpk_extract(const char *zip_path, const char *dir, VpkProgress progress, void *ctx, uint64_t *total, char *err, size_t cap);

/* The unpacked program in dir is one the Hub may install: eboot.bin and sce_sys/param.sfo are there,
 * its TITLE_ID is tid, and it is neither a retail game (PCS*) nor the Hub itself.
 * 0 when it is; else -1 with the reason in err. content_id (37 bytes) gets the CONTENT_ID of its
 * param.sfo, or the one the installer accepts for homebrew. */
int vpk_check_dir(const char *dir, const char *tid, char content_id[37], char *err, size_t cap);

/* The 16-byte digest the package header keeps of a range of itself. */
void headbin_digest(const uint8_t *data, size_t len, uint8_t out[16]);

/* The three digests of a head.bin are where its own fields say and match its bytes: 0 if so. */
int headbin_verify(const uint8_t *head, size_t len);

/* A head.bin for content_id, made from tmpl (an installed program's own head.bin): tmpl's digests
 * must check out first, so a template this code does not understand is refused, not rewritten.
 * *out is malloc'd, len bytes. 0 on success, -1 with the reason in err. */
int headbin_make(const uint8_t *tmpl, size_t len, const char *content_id, uint8_t **out, char *err, size_t cap);

/* Note the program as installed by the Hub (slug, version, title id; no files of ours), so a newer
 * catalog version shows as an update. 0 on success. */
int vpk_record(State *s, const CatItem *it);

#endif
