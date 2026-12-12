/* The system keyboard, for one line of text. Not blocking: poll it once a frame. */
#pragma once
#include <stddef.h>

typedef enum { IME_RUNNING, IME_DONE, IME_CANCELLED } ImeResult;

void ime_init(void);
int ime_open(const char *title, const char *text); /* 0 on success */
int ime_active(void);
ImeResult ime_poll(char *out, size_t cap); /* IME_DONE: the text is in out (UTF-8) */
