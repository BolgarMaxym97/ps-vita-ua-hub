#include "ime.h"

#include <psp2/apputil.h>
#include <psp2/common_dialog.h>
#include <psp2/ime_dialog.h>
#include <psp2/system_param.h>
#include <string.h>

#define MAX_CHARS 32

static SceWChar16 title16[64], initial16[MAX_CHARS + 1], input16[MAX_CHARS + 1];
static int active;

static void to16(const char *s, SceWChar16 *out, int cap) {
  int n = 0;
  while (*s && n + 1 < cap) {
    unsigned char c = (unsigned char)*s++;
    unsigned cp = c;
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (more) cp = c & (0x3Fu >> more);
    while (more-- && (*s & 0xC0) == 0x80) cp = cp << 6 | ((unsigned char)*s++ & 0x3Fu);
    out[n++] = cp > 0xFFFF ? '?' : (SceWChar16)cp;
  }
  out[n] = 0;
}

static void to8(const SceWChar16 *s, char *out, size_t cap) {
  size_t o = 0;
  for (; *s && o + 4 <= cap; s++) {
    unsigned c = *s;
    if (c < 0x80) out[o++] = (char)c;
    else if (c < 0x800) out[o++] = (char)(0xC0 | c >> 6), out[o++] = (char)(0x80 | (c & 0x3F));
    else if (c < 0xD800 || c > 0xDFFF) /* emoji halves are dropped */
      out[o++] = (char)(0xE0 | c >> 12), out[o++] = (char)(0x80 | (c >> 6 & 0x3F)), out[o++] = (char)(0x80 | (c & 0x3F));
  }
  out[o] = 0;
}

void ime_init(void) {
  SceAppUtilInitParam init;
  SceAppUtilBootParam boot;
  memset(&init, 0, sizeof init), memset(&boot, 0, sizeof boot);
  sceAppUtilInit(&init, &boot);
  /* the console's own language and confirm button in system dialogs */
  SceCommonDialogConfigParam cfg;
  sceCommonDialogConfigParamInit(&cfg);
  int v;
  if (sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, &v) >= 0) cfg.language = v;
  if (sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_ENTER_BUTTON, &v) >= 0) cfg.enterButtonAssign = v;
  sceCommonDialogSetConfigParam(&cfg);
}

int ime_open(const char *title, const char *text) {
  if (active) return -1;
  to16(title, title16, 64);
  to16(text, initial16, MAX_CHARS + 1);
  memset(input16, 0, sizeof input16);
  SceImeDialogParam p;
  sceImeDialogParamInit(&p);
  p.supportedLanguages = SCE_IME_LANGUAGE_ENGLISH | SCE_IME_LANGUAGE_RUSSIAN; /* Latin and the only Cyrillic layout there is */
  p.languagesForced = SCE_TRUE;
  p.type = SCE_IME_TYPE_DEFAULT;
  p.dialogMode = SCE_IME_DIALOG_DIALOG_MODE_WITH_CANCEL;
  p.textBoxMode = SCE_IME_DIALOG_TEXTBOX_MODE_WITH_CLEAR;
  p.title = title16;
  p.maxTextLength = MAX_CHARS;
  p.initialText = initial16;
  p.inputTextBuffer = input16;
  int r = sceImeDialogInit(&p);
  active = r >= 0;
  return r < 0 ? r : 0;
}

int ime_active(void) { return active; }

ImeResult ime_poll(char *out, size_t cap) {
  if (sceImeDialogGetStatus() == SCE_COMMON_DIALOG_STATUS_RUNNING) return IME_RUNNING;
  SceImeDialogResult r;
  memset(&r, 0, sizeof r);
  sceImeDialogGetResult(&r);
  sceImeDialogTerm();
  active = 0;
  if (r.button != SCE_IME_DIALOG_BUTTON_ENTER) return IME_CANCELLED;
  to8(input16, out, cap);
  return IME_DONE;
}
