/* taiHEN config.txt helpers. Pure text in, text out: no I/O, testable on the host. */
#ifndef UAHUB_TAICFG_H
#define UAHUB_TAICFG_H

#include <stddef.h>

/* Does an uncommented line under a *KERNEL section load a rePatch plugin
 * (any path whose file name starts with "repatch" and ends with ".skprx")? */
int taicfg_has_repatch(const char *text);

/* Returns a new malloc'd config with plugin_line added as the last entry of the
 * first *KERNEL section (a new section at the end if there is none). Keeps the
 * file's line endings. NULL on allocation failure. Caller frees. */
char *taicfg_add_repatch(const char *text, const char *plugin_line);

#endif
