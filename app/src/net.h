/* HTTPS to the Worker: libcurl + OpenSSL, certificate always checked against app0:cacert.pem (looked up one by one). */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* Progress: bytes so far (including a resumed part) and total, 0 if unknown. Return nonzero to cancel. */
typedef int (*NetProgress)(void *ctx, uint64_t have, uint64_t total);

typedef struct {
  int curl;         /* CURLcode, 0 = OK */
  long http;        /* HTTP status, 0 if none */
  long ssl_verify;  /* CURLINFO_SSL_VERIFYRESULT, 0 = certificate good */
  char error[256];  /* curl's error text */
} NetResult;

int net_init(void);

/* How many root certificates were usable, how many not, and why the first one was not. */
void net_ca_stats(int *ok, int *bad, const char **first_error);

/* GET url into a malloc'd buffer (NUL-terminated), at most max bytes. 0 on HTTP 2xx. */
int net_get_mem(const char *url, char **body, size_t *len, size_t max, NetResult *res);

/* GET url into path, resuming from what path already holds (Range). 0 on HTTP 2xx. */
int net_get_file(const char *url, const char *path, NetProgress progress, void *ctx, NetResult *res);

/* POST a JSON body; the answer is not read. 0 on HTTP 2xx. */
int net_post_json(const char *url, const char *json, NetResult *res);
