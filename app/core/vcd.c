#include "vcd.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xdelta3.h"

#define BLK_SIZE (1u << 20) /* 1 MiB source blocks */
#define BLK_COUNT 16        /* LRU cache: 16 MiB */

typedef struct {
  uint8_t *data;
  xoff_t blkno;
  usize_t len;
  unsigned long used;
} blk_t;

static blk_t *cache_get(blk_t *c, xoff_t blkno, const vcd_io *io, unsigned long tick,
                        int *io_err) {
  blk_t *victim = &c[0];
  for (int i = 0; i < BLK_COUNT; i++) {
    if (c[i].data && c[i].blkno == blkno) { c[i].used = tick; return &c[i]; }
    if (!c[i].data) { victim = &c[i]; break; }
    if (c[i].used < victim->used) victim = &c[i];
  }
  if (!victim->data && !(victim->data = malloc(BLK_SIZE))) { *io_err = 1; return NULL; }
  long n = io->read_src(io->ctx, (uint64_t)blkno * BLK_SIZE, victim->data, BLK_SIZE);
  if (n < 0) { *io_err = 1; return NULL; }
  victim->blkno = blkno;
  victim->len = (usize_t)n;
  victim->used = tick;
  return victim;
}

int vcd_apply(const uint8_t *delta, size_t delta_len, const vcd_io *io,
              char *err, size_t errlen) {
  xd3_stream stream;
  xd3_config config;
  xd3_source source;
  blk_t cache[BLK_COUNT];
  int ret, rc = -1, io_err = 0;
  unsigned long tick = 0;
  uint64_t written = 0;

  memset(&stream, 0, sizeof(stream));
  memset(&source, 0, sizeof(source));
  memset(cache, 0, sizeof(cache));
  xd3_init_config(&config, XD3_ADLER32);
  config.winsize = XD3_DEFAULT_WINSIZE;
  if ((ret = xd3_config_stream(&stream, &config)) != 0) {
    snprintf(err, errlen, "xd3_config_stream: %s", xd3_strerror(ret));
    return -1;
  }
  source.blksize = BLK_SIZE;
  source.max_winsize = (xoff_t)BLK_SIZE * BLK_COUNT;
  { /* like xdelta3's main: hand over block 0 up front */
    blk_t *b0 = cache_get(cache, 0, io, ++tick, &io_err);
    if (!b0) { snprintf(err, errlen, "source read failed at block 0"); goto out; }
    source.curblkno = 0;
    source.curblk = b0->data;
    source.onblk = b0->len;
  }
  if ((ret = xd3_set_source(&stream, &source)) != 0) {
    snprintf(err, errlen, "xd3_set_source: %s", xd3_strerror(ret));
    goto out;
  }

  /* The whole delta is in memory: hand it over in one piece and flush. */
  xd3_avail_input(&stream, delta, (usize_t)delta_len);
  xd3_set_flags(&stream, XD3_FLUSH | stream.flags);

  for (;;) {
    ret = xd3_decode_input(&stream);
    switch (ret) {
    case XD3_INPUT:
      rc = 0; /* all input consumed */
      goto out;
    case XD3_OUTPUT:
      if (io->write_out(io->ctx, stream.next_out, stream.avail_out) != 0) {
        snprintf(err, errlen, "write failed at %llu", (unsigned long long)written);
        goto out;
      }
      written += stream.avail_out;
      if (io->progress) io->progress(io->ctx, written);
      xd3_consume_output(&stream);
      break;
    case XD3_GETSRCBLK: {
      blk_t *b = cache_get(cache, source.getblkno, io, ++tick, &io_err);
      if (!b) {
        snprintf(err, errlen, "source read failed at block %llu",
                 (unsigned long long)source.getblkno);
        goto out;
      }
      source.curblkno = b->blkno;
      source.curblk = b->data;
      source.onblk = b->len;
      break;
    }
    case XD3_GOTHEADER:
    case XD3_WINSTART:
    case XD3_WINFINISH:
      break;
    default:
      snprintf(err, errlen, "decode: %s (%s)", xd3_strerror(ret),
               stream.msg ? stream.msg : "");
      goto out;
    }
  }

out:
  xd3_close_stream(&stream);
  xd3_free_stream(&stream);
  for (int i = 0; i < BLK_COUNT; i++) free(cache[i].data);
  return rc;
}
