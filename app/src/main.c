/* PS Vita UA Hub: Ukrainian translations for PS Vita games, installed through rePatch.
 * The screens follow the design canvas "PS Vita UA Hub — дизайн екранів". */
#include <psp2/kernel/processmgr.h>
#include <psp2/power.h>

#include "app.h"
#include "config.h"
#include "fsx.h"
#include "net.h"
#include "screens.h"
#include "ui/gfx.h"
#include "ui/ime.h"
#include "ui/input.h"

int _newlib_heap_size_user = 96 * 1024 * 1024;

int main(void) {
  fsx_mkdirs(HUB_DATA_DIR);
  app_log("UA Hub " HUB_VERSION " starting");
  if (gfx_init() != 0) app_log("fonts missing in app0:res/fonts");
  input_init();
  ime_init();
  net_init();
  if (state_load(STATE_PATH, &app.st) != 0) app_log("state.json unreadable: starting empty");
  stats_ensure_id(&app.st);
  screens_init();
  for (;;) {
    input_poll();
    gfx_frame_begin();
    screens_frame();
    gfx_frame_end();
    /* keep the screen on while something runs in the background */
    if (app.job.running) sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
  }
  return 0;
}
