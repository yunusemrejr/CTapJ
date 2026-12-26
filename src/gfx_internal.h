/* gfx_internal.h - shared between gfx.c and font.c only: the 8-bit mask cache. */
#ifndef CTAPJ_GFX_INTERNAL_H
#define CTAPJ_GFX_INTERNAL_H
#include "gfx.h"

typedef struct { u8 *a; int w, h, x, y; } Mask;   /* x,y: offset from the pen position */

Mask *mask_find(u64 key);
Mask *mask_insert(u64 key, Mask m);               /* takes ownership of m.a */
void  blit_mask(Canvas *c, const Mask *m, int x, int y, Color col);
#endif
