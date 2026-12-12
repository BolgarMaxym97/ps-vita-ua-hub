#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "taicfg.h"

#define LINE "ur0:tai/repatch.skprx"

/* The user's real config (Dec 2026): two *KERNEL sections, rePatch absent. */
static const char *REAL =
    "# YAMT\n*NPXS10015\nur0:tai/yamt.suprx\n*KERNEL\nur0:tai/yamt_helper.skprx\n\n"
    "# For users plugins...\n\n*KERNEL\nur0:tai/nonpdrm.skprx\nur0:tai/0syscall6.skprx\n"
    "ur0:tai/PSVshell.skprx\n\n*main\nur0:tai/henkaku.suprx\n";

static void test_detect(void) {
  assert(!taicfg_has_repatch(REAL));
  assert(taicfg_has_repatch("*KERNEL\nur0:tai/repatch.skprx\n"));
  assert(taicfg_has_repatch("*KERNEL\r\nux0:tai/rePatch.skprx\r\n"));
  assert(taicfg_has_repatch("*KERNEL\nur0:tai/repatch_ex.skprx\n"));
  assert(taicfg_has_repatch("*main\nx\n*KERNEL\n  ur0:tai/repatch.skprx  \n"));
  /* commented out, wrong section, user plugin */
  assert(!taicfg_has_repatch("*KERNEL\n# ur0:tai/repatch.skprx\n"));
  assert(!taicfg_has_repatch("*main\nur0:tai/repatch.skprx\n"));
  assert(!taicfg_has_repatch("*KERNEL\nur0:tai/repatch.suprx\n"));
  assert(!taicfg_has_repatch("*KERNEL\nur0:tai/notrepatch.skprx\n"));
  assert(!taicfg_has_repatch(""));
}

static void test_add_into_first_kernel_section(void) {
  char *out = taicfg_add_repatch(REAL, LINE);
  assert(out && taicfg_has_repatch(out));
  assert(strstr(out, "*KERNEL\nur0:tai/yamt_helper.skprx\n" LINE "\n\n# For users"));
  assert(strlen(out) == strlen(REAL) + strlen(LINE) + 1);
  free(out);
}

static void test_add_keeps_crlf(void) {
  char *out = taicfg_add_repatch("*KERNEL\r\nur0:tai/a.skprx\r\n*main\r\nx\r\n", LINE);
  assert(out && strcmp(out, "*KERNEL\r\nur0:tai/a.skprx\r\n" LINE "\r\n*main\r\nx\r\n") == 0);
  free(out);
}

static void test_add_new_section(void) {
  char *out = taicfg_add_repatch("*main\nur0:tai/henkaku.suprx", LINE);
  assert(out && strcmp(out, "*main\nur0:tai/henkaku.suprx\n*KERNEL\n" LINE "\n") == 0);
  free(out);
  out = taicfg_add_repatch("", LINE);
  assert(out && strcmp(out, "*KERNEL\n" LINE "\n") == 0);
  free(out);
}

static void test_add_empty_kernel_section_last_line_without_newline(void) {
  char *out = taicfg_add_repatch("*KERNEL", LINE);
  assert(out && strcmp(out, "*KERNEL\n" LINE "\n") == 0);
  free(out);
}

int main(void) {
  test_detect();
  test_add_into_first_kernel_section();
  test_add_keeps_crlf();
  test_add_new_section();
  test_add_empty_kernel_section_last_line_without_newline();
  puts("taicfg_test: ok");
  return 0;
}
