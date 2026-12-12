/* vcd_test <source> <delta> <expected-sha256-hex>
 * Applies the delta through vcd_apply and checks the output hash. */
#include <openssl/sha.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vcd.h"

typedef struct {
  FILE *src;
  SHA256_CTX sha;
  unsigned long long out;
} ctx_t;

static long rd(void *c, uint64_t off, void *buf, size_t len) {
  ctx_t *x = c;
  if (fseeko(x->src, (off_t)off, SEEK_SET) != 0) return -1;
  return (long)fread(buf, 1, len, x->src);
}

static int wr(void *c, const void *buf, size_t len) {
  ctx_t *x = c;
  SHA256_Update(&x->sha, buf, len);
  x->out += len;
  return 0;
}

static int check(const char *src_path, const char *delta_path, const char *want) {
  ctx_t x = {0};
  x.src = fopen(src_path, "rb");
  FILE *d = fopen(delta_path, "rb");
  if (!x.src || !d) { perror("open"); return 2; }
  fseek(d, 0, SEEK_END);
  long dl = ftell(d);
  rewind(d);
  uint8_t *delta = malloc((size_t)dl);
  if (fread(delta, 1, (size_t)dl, d) != (size_t)dl) return 2;
  SHA256_Init(&x.sha);
  vcd_io io = {rd, wr, NULL, &x};
  char err[256] = "";
  int rc = vcd_apply(delta, (size_t)dl, &io, err, sizeof err);
  unsigned char md[32];
  char hex[65];
  SHA256_Final(md, &x.sha);
  for (int i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", md[i]);
  printf("%s: rc=%d out=%llu sha=%s %s\n", delta_path, rc, x.out, hex, err);
  free(delta);
  fclose(d);
  fclose(x.src);
  return (rc == 0 && strcmp(hex, want) == 0) ? 0 : 1;
}

int main(int argc, char **argv) {
  if (argc != 4) { fprintf(stderr, "usage: vcd_test <src> <delta> <sha256>\n"); return 2; }
  int r = check(argv[1], argv[2], argv[3]);
  puts(r == 0 ? "vcd_test: ok" : "vcd_test: FAIL");
  return r;
}
