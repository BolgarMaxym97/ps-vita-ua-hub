/* Apply a VCDIFF (xdelta3, secondary DJW or none) delta to a source file.
 * I/O goes through callbacks, so the same code runs on the host and on the Vita. */
#ifndef UAHUB_VCD_H
#define UAHUB_VCD_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
  /* Read up to len bytes of the source at off. Returns bytes read, <0 on error. */
  long (*read_src)(void *ctx, uint64_t off, void *buf, size_t len);
  /* Write len bytes of output. Returns 0 on success. */
  int (*write_out)(void *ctx, const void *buf, size_t len);
  /* Optional: called after each output chunk with the total written so far. */
  void (*progress)(void *ctx, uint64_t written);
  void *ctx;
} vcd_io;

/* Returns 0 on success; otherwise writes a message into err. */
int vcd_apply(const uint8_t *delta, size_t delta_len, const vcd_io *io,
              char *err, size_t errlen);

#endif
