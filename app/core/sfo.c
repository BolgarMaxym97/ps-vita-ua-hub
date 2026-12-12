#include "sfo.h"

#include <stdint.h>
#include <string.h>

static uint32_t u32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t u16(const uint8_t *p) { return p[0] | p[1] << 8; }

int sfo_string(const void *sfo, size_t len, const char *key, char *out, size_t cap) {
  const uint8_t *b = sfo;
  if (len < 20 || memcmp(b, "\0PSF", 4) != 0) return -1;
  uint32_t keys = u32(b + 8), data = u32(b + 12), n = u32(b + 16);
  if (keys > len || data > len || n > (len - 20) / 16) return -1;
  for (uint32_t i = 0; i < n; i++) {
    const uint8_t *e = b + 20 + 16 * i;
    uint32_t koff = keys + u16(e), fmt = u16(e + 2), dlen = u32(e + 4), doff = data + u32(e + 12);
    if (koff >= len || memchr(b + koff, 0, len - koff) == NULL) return -1;
    if (strcmp((const char *)b + koff, key) != 0) continue;
    if (fmt != 0x0204 && fmt != 0x0004) return -1; /* utf-8 string */
    if (doff > len || dlen > len - doff || dlen == 0 || cap == 0) return -1;
    size_t n_ = strnlen((const char *)b + doff, dlen);
    if (n_ >= cap) n_ = cap - 1;
    memcpy(out, b + doff, n_);
    out[n_] = 0;
    return 0;
  }
  return -1;
}
