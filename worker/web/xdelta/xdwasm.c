/* xdelta3 for the upload page: the author's original game file and translated file become a
 * VCDIFF delta in the browser, exactly as tools/make-vita-variant.py makes it (DJW secondary
 * compression, no app header, Adler-32 per window, the source window over the whole original),
 * so the app's decoder (app/core/vcd.c, the same vendored xdelta3) applies it.
 *
 * The files never sit in memory whole: JS hands out pieces on request (js_read, FileReaderSync in
 * a Web Worker) and takes the delta as it is made (js_write). Built by build.sh into
 * ../src/builder/xdwasm.mjs. Errors: a negative return, the text from xd_error(). */

#include <emscripten.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xdelta3.h"
#include "sha256.h"

/* which: 0 the original, 1 the translated file. Returns the bytes read, -1 on failure. */
EM_JS(int, js_read, (int which, double offset, uint8_t *buf, int len), { return Module.xdRead(which, offset, buf, len); });
EM_JS(int, js_write, (const uint8_t *buf, int len), { return Module.xdWrite(buf, len); });
EM_JS(void, js_progress, (double done), { Module.xdProgress(done); });

#define BLK_SIZE (4u << 20) /* source blocks: 4 MiB */
#define BLK_COUNT 16        /* LRU cache: 64 MiB */
#define IN_SIZE (8u << 20)  /* the translated file goes in 8 MiB at a time (XD3_DEFAULT_WINSIZE) */

static char error_text[200];

EMSCRIPTEN_KEEPALIVE const char *xd_error(void) { return error_text; }

typedef struct {
  uint8_t *data;
  xoff_t blkno;
  usize_t len;
  unsigned long used;
} blk_t;

static blk_t cache[BLK_COUNT];
static unsigned long tick;

static void cache_reset(void) {
  for (int i = 0; i < BLK_COUNT; i++) {
    free(cache[i].data);
    cache[i].data = NULL;
  }
  tick = 0;
}

static blk_t *cache_get(xoff_t blkno) {
  blk_t *victim = &cache[0];
  for (int i = 0; i < BLK_COUNT; i++) {
    if (cache[i].data && cache[i].blkno == blkno) {
      cache[i].used = ++tick;
      return &cache[i];
    }
    if (!cache[i].data) {
      victim = &cache[i];
      break;
    }
    if (cache[i].used < victim->used) victim = &cache[i];
  }
  if (!victim->data && !(victim->data = malloc(BLK_SIZE))) return NULL;
  int n = js_read(0, (double)blkno * BLK_SIZE, victim->data, BLK_SIZE);
  if (n < 0) return NULL;
  victim->blkno = blkno;
  victim->len = (usize_t)n;
  victim->used = ++tick;
  return victim;
}

static int give_block(xd3_source *source, xoff_t blkno) {
  blk_t *b = cache_get(blkno);
  if (!b) return -1;
  source->curblkno = b->blkno;
  source->curblk = b->data;
  source->onblk = b->len;
  return 0;
}

/* The source window: the whole original, in whole blocks, so data the translation moved far
 * away is still found (make-vita-variant.py passes -B for the same reason). */
static xoff_t window_for(double src_size) {
  xoff_t w = BLK_SIZE;
  while ((double)w < src_size) w += BLK_SIZE;
  return w;
}

EMSCRIPTEN_KEEPALIVE int xd_encode(double src_size, double tgt_size) {
  xd3_stream stream;
  xd3_config config;
  xd3_source source;
  uint8_t *in = NULL;
  int ret, rc = -1;
  double offset = 0;

  memset(&stream, 0, sizeof(stream));
  memset(&source, 0, sizeof(source));
  cache_reset();
  error_text[0] = 0;

  /* -6 rather than -9: the slow matcher's hash table for a 400 MB original takes 1 GB here,
   * the default one 512 MB; the deltas differ by a few percent. */
  xd3_init_config(&config, XD3_ADLER32 | XD3_SEC_DJW | (6 << XD3_COMPLEVEL_SHIFT));
  config.winsize = IN_SIZE;
  if ((ret = xd3_config_stream(&stream, &config)) != 0) {
    snprintf(error_text, sizeof(error_text), "config: %s", xd3_strerror(ret));
    return -1;
  }
  source.blksize = BLK_SIZE;
  source.max_winsize = window_for(src_size);
  if (give_block(&source, 0) != 0) {
    snprintf(error_text, sizeof(error_text), "не вдалося прочитати оригінал");
    goto out;
  }
  if ((ret = xd3_set_source_and_size(&stream, &source, (xoff_t)src_size)) != 0) {
    snprintf(error_text, sizeof(error_text), "source: %s", xd3_strerror(ret));
    goto out;
  }
  if (!(in = malloc(IN_SIZE))) {
    snprintf(error_text, sizeof(error_text), "бракує пам'яті");
    goto out;
  }

  for (;;) {
    int n = 0;
    if (offset < tgt_size) {
      n = js_read(1, offset, in, IN_SIZE);
      if (n < 0) {
        snprintf(error_text, sizeof(error_text), "не вдалося прочитати перекладений файл");
        goto out;
      }
      offset += n;
    }
    if (offset >= tgt_size) xd3_set_flags(&stream, XD3_FLUSH | stream.flags);
    xd3_avail_input(&stream, in, (usize_t)n);
    js_progress(offset);

    for (;;) {
      ret = xd3_encode_input(&stream);
      if (ret == XD3_INPUT) break;
      if (ret == XD3_OUTPUT) {
        if (js_write(stream.next_out, (int)stream.avail_out) != 0) {
          snprintf(error_text, sizeof(error_text), "не вдалося записати дельту");
          goto out;
        }
        xd3_consume_output(&stream);
        continue;
      }
      if (ret == XD3_GETSRCBLK) {
        if (give_block(&source, source.getblkno) != 0) {
          snprintf(error_text, sizeof(error_text), "не вдалося прочитати оригінал");
          goto out;
        }
        continue;
      }
      if (ret == XD3_GOTHEADER || ret == XD3_WINSTART || ret == XD3_WINFINISH) continue;
      snprintf(error_text, sizeof(error_text), "encode: %s (%s)", xd3_strerror(ret), stream.msg ? stream.msg : "");
      goto out;
    }
    if (offset >= tgt_size) break;
  }
  if ((ret = xd3_close_stream(&stream)) != 0) {
    snprintf(error_text, sizeof(error_text), "close: %s", xd3_strerror(ret));
    goto out;
  }
  rc = 0;

out:
  xd3_free_stream(&stream);
  free(in);
  cache_reset();
  return rc;
}

/* Applies the delta at `delta` to the original, as the console will, and gives the result's
 * size and sha256: the page compares them with the translated file before it trusts the delta. */
EMSCRIPTEN_KEEPALIVE int xd_decode(double src_size, const uint8_t *delta, int delta_len, uint8_t sha_out[32], double *size_out) {
  xd3_stream stream;
  xd3_config config;
  xd3_source source;
  sha256_ctx sha;
  int ret, rc = -1;
  double written = 0;

  memset(&stream, 0, sizeof(stream));
  memset(&source, 0, sizeof(source));
  cache_reset();
  sha256_init(&sha);
  error_text[0] = 0;

  xd3_init_config(&config, XD3_ADLER32);
  config.winsize = XD3_DEFAULT_WINSIZE;
  if ((ret = xd3_config_stream(&stream, &config)) != 0) {
    snprintf(error_text, sizeof(error_text), "config: %s", xd3_strerror(ret));
    return -1;
  }
  source.blksize = BLK_SIZE;
  source.max_winsize = (xoff_t)BLK_SIZE * BLK_COUNT;
  if (give_block(&source, 0) != 0 || (ret = xd3_set_source(&stream, &source)) != 0) {
    snprintf(error_text, sizeof(error_text), "не вдалося прочитати оригінал");
    goto out;
  }
  xd3_avail_input(&stream, delta, (usize_t)delta_len);
  xd3_set_flags(&stream, XD3_FLUSH | stream.flags);

  for (;;) {
    ret = xd3_decode_input(&stream);
    if (ret == XD3_INPUT) {
      rc = 0;
      break;
    }
    if (ret == XD3_OUTPUT) {
      sha256_update(&sha, stream.next_out, stream.avail_out);
      written += stream.avail_out;
      js_progress(written);
      xd3_consume_output(&stream);
      continue;
    }
    if (ret == XD3_GETSRCBLK) {
      if (give_block(&source, source.getblkno) != 0) {
        snprintf(error_text, sizeof(error_text), "не вдалося прочитати оригінал");
        break;
      }
      continue;
    }
    if (ret == XD3_GOTHEADER || ret == XD3_WINSTART || ret == XD3_WINFINISH) continue;
    snprintf(error_text, sizeof(error_text), "decode: %s (%s)", xd3_strerror(ret), stream.msg ? stream.msg : "");
    break;
  }
  (void)src_size;

out:
  xd3_close_stream(&stream);
  xd3_free_stream(&stream);
  cache_reset();
  if (rc == 0) {
    sha256_final(&sha, sha_out);
    *size_out = written;
  }
  return rc;
}

/* sha256 of a whole file (which: 0 the original, 1 the translated file), read in pieces. */
EMSCRIPTEN_KEEPALIVE int xd_sha256(int which, double size, uint8_t sha_out[32]) {
  sha256_ctx sha;
  uint8_t *buf = malloc(IN_SIZE);
  double offset = 0;
  if (!buf) return -1;
  sha256_init(&sha);
  while (offset < size) {
    int n = js_read(which, offset, buf, IN_SIZE);
    if (n <= 0) {
      free(buf);
      return -1;
    }
    sha256_update(&sha, buf, (size_t)n);
    offset += n;
    js_progress(offset);
  }
  sha256_final(&sha, sha_out);
  free(buf);
  return 0;
}
