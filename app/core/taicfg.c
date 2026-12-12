#include "taicfg.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  const char *start; /* first char of the line */
  size_t len;        /* without the line ending */
  size_t full;       /* with the line ending */
} line_t;

static int next_line(const char *p, line_t *out) {
  if (*p == '\0') return 0;
  const char *e = p;
  while (*e && *e != '\n') e++;
  out->start = p;
  out->len = (size_t)(e - p);
  if (out->len > 0 && p[out->len - 1] == '\r') out->len--;
  out->full = (size_t)(e - p) + (*e == '\n' ? 1 : 0);
  return 1;
}

static void trim(const char **s, size_t *n) {
  while (*n && isspace((unsigned char)**s)) { (*s)++; (*n)--; }
  while (*n && isspace((unsigned char)(*s)[*n - 1])) (*n)--;
}

static int is_section(const char *s, size_t n) { return n > 0 && s[0] == '*'; }

static int is_kernel_section(const char *s, size_t n) {
  return n == 7 && strncmp(s, "*KERNEL", 7) == 0;
}

static int ieq_prefix(const char *s, size_t n, const char *prefix) {
  size_t k = strlen(prefix);
  if (n < k) return 0;
  for (size_t i = 0; i < k; i++)
    if (tolower((unsigned char)s[i]) != prefix[i]) return 0;
  return 1;
}

static int is_repatch_entry(const char *s, size_t n) {
  if (n == 0 || s[0] == '#') return 0;
  const char *name = s;
  for (size_t i = 0; i < n; i++)
    if (s[i] == '/' || s[i] == ':') name = s + i + 1;
  size_t nn = (size_t)(s + n - name);
  return ieq_prefix(name, nn, "repatch") && nn >= 6 &&
         ieq_prefix(name + nn - 6, 6, ".skprx");
}

int taicfg_has_repatch(const char *text) {
  int in_kernel = 0;
  line_t ln;
  for (const char *p = text; next_line(p, &ln); p += ln.full) {
    const char *s = ln.start;
    size_t n = ln.len;
    trim(&s, &n);
    if (is_section(s, n)) { in_kernel = is_kernel_section(s, n); continue; }
    if (in_kernel && is_repatch_entry(s, n)) return 1;
  }
  return 0;
}

char *taicfg_add_repatch(const char *text, const char *plugin_line) {
  const char *eol = strstr(text, "\r\n") ? "\r\n" : "\n";
  size_t tlen = strlen(text), plen = strlen(plugin_line), elen = strlen(eol);

  /* Insertion point: after the last non-empty line of the first *KERNEL section. */
  const char *insert_at = NULL;
  int in_kernel = 0, seen_kernel = 0;
  line_t ln;
  for (const char *p = text; next_line(p, &ln); p += ln.full) {
    const char *s = ln.start;
    size_t n = ln.len;
    trim(&s, &n);
    if (is_section(s, n)) {
      if (in_kernel) break;
      in_kernel = !seen_kernel && is_kernel_section(s, n);
      if (in_kernel) { seen_kernel = 1; insert_at = p + ln.full; }
      continue;
    }
    if (in_kernel && n > 0 && s[0] != '#') insert_at = p + ln.full;
  }

  char *out = malloc(tlen + plen + 3 * elen + 16);
  if (!out) return NULL;
  char *w = out;
  if (insert_at) {
    size_t head = (size_t)(insert_at - text);
    memcpy(w, text, head); w += head;
    if (head > 0 && text[head - 1] != '\n') { memcpy(w, eol, elen); w += elen; }
    memcpy(w, plugin_line, plen); w += plen;
    memcpy(w, eol, elen); w += elen;
    memcpy(w, insert_at, tlen - head); w += tlen - head;
  } else {
    memcpy(w, text, tlen); w += tlen;
    if (tlen > 0 && text[tlen - 1] != '\n') { memcpy(w, eol, elen); w += elen; }
    memcpy(w, "*KERNEL", 7); w += 7;
    memcpy(w, eol, elen); w += elen;
    memcpy(w, plugin_line, plen); w += plen;
    memcpy(w, eol, elen); w += elen;
  }
  *w = '\0';
  return out;
}
