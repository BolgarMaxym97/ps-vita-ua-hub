#include "net.h"

#include <curl/curl.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/net/http.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/power.h>
#include <psp2/sysmodule.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"

static int ready = 0;

/* The root certificates from app0:cacert.pem (Mozilla's set).
 * - curl cannot be pointed at the file: OpenSSL takes "app0:" for a URI scheme;
 * - nor given all of them at once: every live X509 holds a pthread lock, and the Vita runs out
 *   of those after ~90 ("malloc failure").
 * So at start each one is parsed once, its subject hash kept and the object freed; during a
 * handshake OpenSSL asks for an issuer by subject (by_subject below) and only that one is parsed. */
typedef struct {
  const char *pem;
  int len;
  unsigned long hash;
} Root;

static char *ca_text;
static Root *roots;
static int roots_ok, roots_bad;
static char roots_err[160];
static X509_LOOKUP_METHOD *lookup;

static X509 *parse(const char *pem, int len) {
  BIO *bio = BIO_new_mem_buf(pem, len);
  if (!bio) return NULL;
  X509 *x = PEM_read_bio_X509(bio, NULL, NULL, NULL);
  BIO_free(bio);
  return x;
}

static int by_subject(X509_LOOKUP *ctx, X509_LOOKUP_TYPE type, X509_NAME *name, X509_OBJECT *ret) {
  (void)ctx;
  if (type != X509_LU_X509) return 0;
  unsigned long h = X509_NAME_hash(name);
  for (int i = 0; i < roots_ok; i++) {
    if (roots[i].hash != h) continue;
    X509 *x = parse(roots[i].pem, roots[i].len);
    if (!x) continue;
    int found = X509_NAME_cmp(X509_get_subject_name(x), name) == 0 && X509_OBJECT_set1_X509(ret, x);
    X509_free(x);
    if (found) return 1;
  }
  return 0;
}

static int load_ca(void) {
  SceIoStat st;
  if (sceIoGetstat(HUB_CA_FILE, &st) < 0 || st.st_size <= 0) return -1;
  char *buf = malloc(st.st_size + 1);
  SceUID fd = sceIoOpen(HUB_CA_FILE, SCE_O_RDONLY, 0);
  int n = fd >= 0 ? sceIoRead(fd, buf, st.st_size) : -1;
  if (fd >= 0) sceIoClose(fd);
  if (n != st.st_size) {
    free(buf);
    return -1;
  }
  buf[n] = 0;
  static const char begin[] = "-----BEGIN CERTIFICATE-----", end[] = "-----END CERTIFICATE-----";
  int cap = 0;
  for (const char *q = buf; (q = strstr(q, begin)); q++) cap++;
  roots = calloc(cap ? cap : 1, sizeof *roots);
  for (const char *q = buf; (q = strstr(q, begin));) {
    const char *e = strstr(q, end);
    if (!e) break;
    e += sizeof end - 1;
    ERR_clear_error();
    X509 *x = parse(q, (int)(e - q));
    if (x) {
      roots[roots_ok++] = (Root){q, (int)(e - q), X509_NAME_hash(X509_get_subject_name(x))};
      X509_free(x);
    } else if (roots_bad++ == 0) {
      ERR_error_string_n(ERR_get_error(), roots_err, sizeof roots_err);
    }
    q = e;
  }
  ca_text = buf; /* roots[] point into it */
  lookup = X509_LOOKUP_meth_new("uahub roots");
  X509_LOOKUP_meth_set_get_by_subject(lookup, by_subject);
  return roots_ok > 0 ? 0 : -1;
}

void net_ca_stats(int *ok, int *bad, const char **first_error) {
  *ok = roots_ok;
  *bad = roots_bad;
  *first_error = roots_err;
}

static CURLcode add_roots(CURL *c, void *ssl_ctx, void *ud) {
  (void)c, (void)ud;
  X509_STORE *store = SSL_CTX_get_cert_store((SSL_CTX *)ssl_ctx);
  return X509_STORE_add_lookup(store, lookup) ? CURLE_OK : CURLE_SSL_CACERT_BADFILE;
}

int net_init(void) {
  if (ready) return 0;
  sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
  static SceNetInitParam p;
  p.memory = malloc(1 << 20);
  p.size = 1 << 20;
  p.flags = 0;
  int r = sceNetInit(&p);
  if (r < 0 && r != (int)0x80410110 /* already */) return r;
  sceNetCtlInit();
  sceSysmoduleLoadModule(SCE_SYSMODULE_HTTP);
  sceHttpInit(1 << 20);
  if (curl_global_init(CURL_GLOBAL_ALL) != CURLE_OK) return -1;
  if (load_ca() < 0) return -2;
  ready = 1;
  return 0;
}

static CURL *open_easy(const char *url, NetResult *res, char *errbuf) {
  memset(res, 0, sizeof *res);
  if (net_init() < 0) {
    snprintf(res->error, sizeof res->error, "net init failed (no " HUB_CA_FILE "?)");
    return NULL;
  }
  CURL *c = curl_easy_init();
  if (!c) return NULL;
  curl_easy_setopt(c, CURLOPT_URL, url);
  curl_easy_setopt(c, CURLOPT_USERAGENT, HUB_USER_AGENT);
  curl_easy_setopt(c, CURLOPT_CAINFO, NULL);
  curl_easy_setopt(c, CURLOPT_CAPATH, NULL);
  curl_easy_setopt(c, CURLOPT_SSL_CTX_FUNCTION, add_roots);
  curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
  curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
  curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 0L);
  curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 15L);
  /* a stalled transfer: under 1 KB/s for 30 s */
  curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1024L);
  curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);
  curl_easy_setopt(c, CURLOPT_ERRORBUFFER, errbuf);
  errbuf[0] = 0;
  return c;
}

static int finish(CURL *c, CURLcode r, NetResult *res, const char *errbuf) {
  res->curl = r;
  curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &res->http);
  curl_easy_getinfo(c, CURLINFO_SSL_VERIFYRESULT, &res->ssl_verify);
  snprintf(res->error, sizeof res->error, "%s", errbuf[0] ? errbuf : curl_easy_strerror(r));
  curl_easy_cleanup(c);
  return (r == CURLE_OK && res->http >= 200 && res->http < 300) ? 0 : -1;
}

typedef struct {
  char *buf;
  size_t len, cap, max;
} MemSink;

static size_t to_mem(void *ptr, size_t size, size_t nmemb, void *ud) {
  MemSink *m = ud;
  size_t n = size * nmemb;
  if (m->len + n > m->max) return 0;
  if (m->len + n + 1 > m->cap) {
    size_t cap = m->cap ? m->cap * 2 : 16384;
    while (cap < m->len + n + 1) cap *= 2;
    char *b = realloc(m->buf, cap);
    if (!b) return 0;
    m->buf = b;
    m->cap = cap;
  }
  memcpy(m->buf + m->len, ptr, n);
  m->len += n;
  m->buf[m->len] = 0;
  return n;
}

int net_get_mem(const char *url, char **body, size_t *len, size_t max, NetResult *res) {
  char errbuf[CURL_ERROR_SIZE];
  CURL *c = open_easy(url, res, errbuf);
  if (!c) return -1;
  MemSink m = {0};
  m.max = max;
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, to_mem);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, &m);
  int r = finish(c, curl_easy_perform(c), res, errbuf);
  if (r < 0) {
    free(m.buf);
    return -1;
  }
  if (!m.buf) m.buf = calloc(1, 1);
  *body = m.buf;
  if (len) *len = m.len;
  return 0;
}

typedef struct {
  SceUID fd;
  uint64_t have;
  NetProgress progress;
  void *ctx;
} FileSink;

static size_t to_file(void *ptr, size_t size, size_t nmemb, void *ud) {
  FileSink *f = ud;
  int n = sceIoWrite(f->fd, ptr, size * nmemb);
  return n < 0 ? 0 : (size_t)n;
}

static int on_progress(void *ud, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow) {
  (void)ultotal, (void)ulnow;
  FileSink *f = ud;
  sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
  if (!f->progress) return 0;
  return f->progress(f->ctx, f->have + (uint64_t)dlnow, dltotal > 0 ? f->have + (uint64_t)dltotal : 0);
}

int net_get_file(const char *url, const char *path, NetProgress progress, void *ctx, NetResult *res) {
  char errbuf[CURL_ERROR_SIZE];
  CURL *c = open_easy(url, res, errbuf);
  if (!c) return -1;
  SceIoStat st;
  FileSink f = {0};
  f.have = sceIoGetstat(path, &st) >= 0 ? (uint64_t)st.st_size : 0;
  f.progress = progress;
  f.ctx = ctx;
  f.fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666);
  if (f.fd < 0) {
    curl_easy_cleanup(c);
    snprintf(res->error, sizeof res->error, "open %s: 0x%08X", path, f.fd);
    return -1;
  }
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, to_file);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, &f);
  curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, on_progress);
  curl_easy_setopt(c, CURLOPT_XFERINFODATA, &f);
  if (f.have > 0) curl_easy_setopt(c, CURLOPT_RESUME_FROM_LARGE, (curl_off_t)f.have);
  CURLcode r = curl_easy_perform(c);
  sceIoClose(f.fd);
  /* a part already complete: the Worker answers 416 to a range at the end */
  int ok = finish(c, r, res, errbuf);
  return ok;
}

static size_t discard(void *ptr, size_t size, size_t nmemb, void *ud) {
  (void)ptr, (void)ud;
  return size * nmemb;
}

int net_post_json(const char *url, const char *json, NetResult *res) {
  char errbuf[CURL_ERROR_SIZE];
  CURL *c = open_easy(url, res, errbuf);
  if (!c) return -1;
  struct curl_slist *h = curl_slist_append(NULL, "Content-Type: application/json");
  curl_easy_setopt(c, CURLOPT_HTTPHEADER, h);
  curl_easy_setopt(c, CURLOPT_POSTFIELDS, json);
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, discard);
  int r = finish(c, curl_easy_perform(c), res, errbuf);
  curl_slist_free_all(h);
  return r;
}
