#include "vpk.h"

#include <openssl/sha.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "catalog.h"
#include "fsx.h"
#include "games.h"
#include "sfo.h"

#define MAX_ENTRIES 20000
#define CHUNK 65536

static int failf(char *err, size_t cap, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(err, cap, fmt, ap);
  va_end(ap);
  return -1;
}

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

/* ---------------- zip ---------------- */

typedef struct {
  char name[256];
  uint16_t method, flags;
  uint32_t crc, csize, usize, local;
} Entry;

/* The end of central directory record: the last 22..65557 bytes of the file. */
static int find_eocd(FILE *f, long size, uint32_t *cd_off, uint32_t *cd_size, uint16_t *count) {
  long tail = size < 65557 ? size : 65557;
  uint8_t *buf = malloc((size_t)tail);
  if (!buf || fseek(f, size - tail, SEEK_SET) != 0 || fread(buf, 1, (size_t)tail, f) != (size_t)tail) {
    free(buf);
    return -1;
  }
  int found = -1;
  for (long i = tail - 22; i >= 0; i--)
    if (le32(buf + i) == 0x06054b50) {
      *count = le16(buf + i + 10);
      *cd_size = le32(buf + i + 12);
      *cd_off = le32(buf + i + 16);
      found = 0;
      break;
    }
  free(buf);
  return found;
}

/* A name to write under the folder: relative, no "..", no device, no empty part. Folders end in '/'. */
static int safe_name(const char *name) {
  if (!*name || strchr(name, ':')) return 0;
  size_t n = strlen(name);
  if (name[n - 1] == '/') {
    char dir[256];
    memcpy(dir, name, n - 1);
    dir[n - 1] = 0;
    return n > 1 && safe_path(dir);
  }
  return safe_path(name);
}

static int read_entries(FILE *f, long size, Entry **out, int *n, char *err, size_t cap) {
  uint32_t cd_off, cd_size;
  uint16_t count;
  if (find_eocd(f, size, &cd_off, &cd_size, &count) != 0) return failf(err, cap, "not a zip file");
  if (cd_off == 0xFFFFFFFF || count == 0xFFFF) return failf(err, cap, "zip64 is not supported");
  if (count == 0 || count > MAX_ENTRIES || (long)cd_off + (long)cd_size > size) return failf(err, cap, "bad zip directory");
  uint8_t *cd = malloc(cd_size);
  Entry *e = calloc(count, sizeof *e);
  if (!cd || !e || fseek(f, cd_off, SEEK_SET) != 0 || fread(cd, 1, cd_size, f) != cd_size) {
    free(cd), free(e);
    return failf(err, cap, "cannot read the zip directory");
  }
  uint32_t p = 0;
  int k = 0;
  for (; k < count; k++) {
    if (p + 46 > cd_size || le32(cd + p) != 0x02014b50) break;
    uint16_t nlen = le16(cd + p + 28), xlen = le16(cd + p + 30), clen = le16(cd + p + 32);
    if (p + 46 + nlen > cd_size || nlen == 0 || nlen >= sizeof e[k].name) break;
    e[k].flags = le16(cd + p + 8);
    e[k].method = le16(cd + p + 10);
    e[k].crc = le32(cd + p + 16);
    e[k].csize = le32(cd + p + 20);
    e[k].usize = le32(cd + p + 24);
    e[k].local = le32(cd + p + 42);
    memcpy(e[k].name, cd + p + 46, nlen);
    e[k].name[nlen] = 0;
    if (memchr(e[k].name, 0, nlen)) break;
    p += 46 + nlen + xlen + clen;
  }
  free(cd);
  if (k != count) {
    free(e);
    return failf(err, cap, "bad zip directory entry %d", k);
  }
  *out = e;
  *n = count;
  return 0;
}

typedef struct {
  VpkProgress progress;
  void *ctx;
  uint64_t done, total;
} Prog;

/* One entry to path: inflate or copy, CRC checked. 0, -1 (err), -2 stopped. */
static int unpack(FILE *f, long size, const Entry *e, const char *path, Prog *pr, char *err, size_t cap) {
  uint8_t lh[30];
  if (fseek(f, e->local, SEEK_SET) != 0 || fread(lh, 1, 30, f) != 30 || le32(lh) != 0x04034b50) return failf(err, cap, "%s: bad local header", e->name);
  long data = (long)e->local + 30 + le16(lh + 26) + le16(lh + 28);
  if (data + (long)e->csize > size || fseek(f, data, SEEK_SET) != 0) return failf(err, cap, "%s: past the end of the zip", e->name);
  FILE *o = fopen(path, "wb");
  if (!o) return failf(err, cap, "cannot write %s", path);
  uint8_t *in = malloc(CHUNK), *outb = malloc(CHUNK);
  z_stream z = {0};
  int r = 0, zinit = 0;
  uint32_t crc = crc32(0, NULL, 0), left = e->csize;
  uint64_t written = 0;
  if (!in || !outb) r = failf(err, cap, "out of memory");
  else if (e->method == 8) {
    if (inflateInit2(&z, -MAX_WBITS) != Z_OK) r = failf(err, cap, "inflate init failed");
    else zinit = 1;
  }
  int zr = Z_OK;
  while (r == 0 && left > 0) {
    size_t want = left < CHUNK ? left : CHUNK;
    if (fread(in, 1, want, f) != want) {
      r = failf(err, cap, "%s: short read", e->name);
      break;
    }
    left -= (uint32_t)want;
    if (e->method == 0) {
      if (fwrite(in, 1, want, o) != want) r = failf(err, cap, "cannot write %s", path);
      crc = crc32(crc, in, (uInt)want);
      written += want;
    } else {
      z.next_in = in;
      z.avail_in = (uInt)want;
      while (r == 0 && z.avail_in > 0 && zr != Z_STREAM_END) {
        z.next_out = outb;
        z.avail_out = CHUNK;
        zr = inflate(&z, Z_NO_FLUSH);
        if (zr != Z_OK && zr != Z_STREAM_END) {
          r = failf(err, cap, "%s: broken deflate data", e->name);
          break;
        }
        size_t got = CHUNK - z.avail_out;
        written += got;
        if (written > e->usize) r = failf(err, cap, "%s: bigger than declared", e->name);
        else if (fwrite(outb, 1, got, o) != got) r = failf(err, cap, "cannot write %s", path);
        crc = crc32(crc, outb, (uInt)got);
      }
    }
    if (r == 0 && pr->progress && pr->progress(pr->ctx, pr->done + (written < e->usize ? written : e->usize), pr->total)) r = -2;
  }
  if (zinit) inflateEnd(&z);
  free(in), free(outb);
  if (fclose(o) != 0 && r == 0) r = failf(err, cap, "cannot write %s", path);
  if (r == 0 && e->method == 8 && zr != Z_STREAM_END) r = failf(err, cap, "%s: deflate data ends early", e->name);
  if (r == 0 && (written != e->usize || crc != e->crc)) r = failf(err, cap, "%s: CRC or size differs", e->name);
  pr->done += e->usize;
  return r;
}

int vpk_extract(const char *zip_path, const char *dir, VpkProgress progress, void *ctx, uint64_t *total, char *err, size_t cap) {
  FILE *f = fopen(zip_path, "rb");
  if (!f) return failf(err, cap, "cannot open %s", zip_path);
  long size = -1;
  if (fseek(f, 0, SEEK_END) == 0) size = ftell(f);
  Entry *e = NULL;
  int n = 0, r = size < 22 ? failf(err, cap, "not a zip file") : read_entries(f, size, &e, &n, err, cap);
  Prog pr = {progress, ctx, 0, 0};
  for (int i = 0; r == 0 && i < n; i++) {
    if (!safe_name(e[i].name)) r = failf(err, cap, "unsafe name in the zip: %s", e[i].name);
    else if (e[i].flags & 1) r = failf(err, cap, "%s: encrypted", e[i].name);
    else if (e[i].method != 0 && e[i].method != 8) r = failf(err, cap, "%s: compression %u is not supported", e[i].name, e[i].method);
    else if (e[i].csize == 0xFFFFFFFF || e[i].usize == 0xFFFFFFFF) r = failf(err, cap, "zip64 is not supported");
    else if (e[i].method == 0 && e[i].csize != e[i].usize) r = failf(err, cap, "%s: bad sizes", e[i].name);
    else pr.total += e[i].usize;
  }
  if (total) *total = pr.total;
  if (r == 0 && fsx_mkdirs(dir) != 0) r = failf(err, cap, "cannot create %s", dir);
  for (int i = 0; r == 0 && i < n; i++) {
    char path[512];
    size_t len = strlen(e[i].name);
    if (snprintf(path, sizeof path, "%s/%s", dir, e[i].name) >= (int)sizeof path) r = failf(err, cap, "name too long: %s", e[i].name);
    else if (e[i].name[len - 1] == '/') {
      path[strlen(path) - 1] = 0;
      if (fsx_mkdirs(path) != 0) r = failf(err, cap, "cannot create %s", path);
    } else if (fsx_parent_dirs(path) != 0) r = failf(err, cap, "cannot create the folder of %s", path);
    else r = unpack(f, size, &e[i], path, &pr, err, cap);
  }
  free(e);
  fclose(f);
  return r;
}

/* ---------------- the unpacked program ---------------- */

static int is_homebrew_tid(const char *s) {
  if (strlen(s) != 9) return 0;
  for (int i = 0; i < 4; i++)
    if (s[i] < 'A' || s[i] > 'Z') return 0;
  for (int i = 4; i < 9; i++)
    if (s[i] < '0' || s[i] > '9') return 0;
  return strncmp(s, "PCS", 3) != 0 && strcmp(s, "UAHB00001") != 0;
}

/* XXYYYY-TITLEID00_00-0123456789ABCDEF: 36 printable characters with the title id at 7. */
static int content_id_ok(const char *cid, const char *tid) {
  if (strlen(cid) != 36 || cid[6] != '-' || cid[16] != '_' || cid[19] != '-' || strncmp(cid + 7, tid, 9) != 0) return 0;
  for (const char *p = cid; *p; p++)
    if (*p < 0x21 || *p > 0x7E) return 0;
  return 1;
}

int vpk_check_dir(const char *dir, const char *tid, char content_id[37], char *err, size_t cap) {
  char path[512], have[16] = "", cid[64] = "";
  snprintf(path, sizeof path, "%s/eboot.bin", dir);
  if (fsx_size(path) <= 0) return failf(err, cap, "no eboot.bin in the VPK");
  snprintf(path, sizeof path, "%s/sce_sys/param.sfo", dir);
  long len = 0;
  char *sfo = read_file(path, &len);
  if (!sfo) return failf(err, cap, "no sce_sys/param.sfo in the VPK");
  int ok = sfo_string(sfo, (size_t)len, "TITLE_ID", have, sizeof have) == 0;
  if (sfo_string(sfo, (size_t)len, "CONTENT_ID", cid, sizeof cid) != 0) cid[0] = 0;
  free(sfo);
  if (!ok) return failf(err, cap, "param.sfo has no TITLE_ID");
  if (strcmp(have, tid) != 0) return failf(err, cap, "the VPK is %s, the catalog says %s", have, tid);
  if (!is_homebrew_tid(have)) return failf(err, cap, "%s is not a homebrew title id", have);
  if (content_id_ok(cid, have)) snprintf(content_id, 37, "%s", cid);
  else snprintf(content_id, 37, "EP9000-%s_00-0000000000000000", have);
  return 0;
}

/* ---------------- head.bin ---------------- */

void headbin_digest(const uint8_t *data, size_t len, uint8_t out[16]) {
  uint8_t s[SHA_DIGEST_LENGTH], buf[64] = {0}, d[SHA_DIGEST_LENGTH];
  SHA1(data, len, s);
  memcpy(buf, s + 4, 8);
  memcpy(buf + 8, s + 4, 8);
  memcpy(buf + 16, s + 12, 4);
  buf[20] = s[16];
  memcpy(buf + 21, s + 1, 3);
  memcpy(buf + 24, buf + 16, 8);
  SHA1(buf, sizeof buf, d);
  memcpy(out, d, 16);
}

/* Where the three digests are and what each covers, from the header's own fields. */
typedef struct {
  uint32_t from, len, at;
} Span;

static int spans(const uint8_t *h, size_t len, Span s[3]) {
  if (len < 0x100 || be32(h) != 0x7F504B47) return -1; /* "\x7FPKG" */
  uint32_t a = be32(h + 0xD0), off = be32(h + 0x08), n = be32(h + 0x10), b = be32(h + 0xD4), c = be32(h + 0xE8);
  if (n < 64) return -1;
  s[0] = (Span){0, a, a};
  s[1] = (Span){off, n - 64, b};
  s[2] = (Span){0, c, c};
  for (int i = 0; i < 3; i++) /* each in the header, its digest out of the content id (0x30..0x60) */
    if (s[i].len == 0 || s[i].from > len || s[i].len > len - s[i].from || s[i].at > len - 16 || (s[i].at + 16 > 0x30 && s[i].at < 0x60)) return -1;
  return 0;
}

int headbin_verify(const uint8_t *head, size_t len) {
  Span s[3];
  if (spans(head, len, s) != 0) return -1;
  for (int i = 0; i < 3; i++) {
    uint8_t d[16];
    headbin_digest(head + s[i].from, s[i].len, d);
    if (memcmp(d, head + s[i].at, 16) != 0) return -1;
  }
  return 0;
}

int headbin_make(const uint8_t *tmpl, size_t len, const char *content_id, uint8_t **out, char *err, size_t cap) {
  *out = NULL;
  Span s[3];
  if (spans(tmpl, len, s) != 0) return failf(err, cap, "head.bin template: unknown layout");
  if (headbin_verify(tmpl, len) != 0) return failf(err, cap, "head.bin template: digests do not check out");
  if (strlen(content_id) != 36) return failf(err, cap, "bad content id");
  uint8_t *h = malloc(len);
  if (!h) return failf(err, cap, "out of memory");
  memcpy(h, tmpl, len);
  memset(h + 0x30, 0, 0x30);
  memcpy(h + 0x30, content_id, 36);
  for (int i = 0; i < 3; i++) headbin_digest(h + s[i].from, s[i].len, h + s[i].at);
  if (headbin_verify(h, len) != 0) { /* the digests overlap in a way this code does not expect */
    free(h);
    return failf(err, cap, "head.bin: digests do not settle");
  }
  *out = h;
  return 0;
}

/* ---------------- state ---------------- */

int vpk_record(State *s, const CatItem *it) {
  StInstall *in = state_find(s, it->vpk_tid);
  if (!in) {
    StInstall *more = realloc(s->installed, (size_t)(s->ninstalled + 1) * sizeof *more);
    if (!more) return -1;
    s->installed = more;
    in = &s->installed[s->ninstalled++];
    memset(in, 0, sizeof *in);
    snprintf(in->tid, sizeof in->tid, "%s", it->vpk_tid);
  }
  char *slug = st_strdup(it->slug), *version = st_strdup(it->version);
  if (!slug || !version) {
    free(slug), free(version);
    return -1;
  }
  free(in->slug), free(in->version);
  in->slug = slug, in->version = version;
  return 0;
}
