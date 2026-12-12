/* param.sfo: the game's title id, version and name. Pure parsing of a buffer. */
#ifndef UAHUB_SFO_H
#define UAHUB_SFO_H

#include <stddef.h>

/* Copy the string value of key (TITLE_ID, APP_VER, TITLE, ...) into out. 0 on success. */
int sfo_string(const void *sfo, size_t len, const char *key, char *out, size_t cap);

#endif
