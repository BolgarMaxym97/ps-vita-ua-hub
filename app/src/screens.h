/* The screens of the design canvas, driven once a frame from main. */
#pragma once

void screens_init(void);  /* starts loading: the splash shows first */
void screens_frame(void); /* draw the current screen and act on input */
