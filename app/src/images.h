/* Pictures from the catalog (icon, banner, screenshots): fetched in the background into
 * ux0:data/uahub/cache/<key>, checked by sha256, loaded as textures on the drawing thread. */
#pragma once
#include "catalog.h"
#include "ui/gfx.h"

/* The picture if it is ready, else NULL (and it is queued). radius > 0 rounds its corners. */
Tex *img_get(const CatAsset *a, int radius);
/* Drop every texture and forget the queue (the catalog was reloaded). */
void img_reset(void);
