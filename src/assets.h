/* assets.h - read-only files compiled into the binary.
 *
 * tools/pack.c squeezes assets/ and templates/ into one DEFLATE-compressed blob at
 * build time; assets.c embeds it with the assembler's .incbin and unpacks it once
 * at start-up (about ten milliseconds). */
#ifndef CTAPJ_ASSETS_H
#define CTAPJ_ASSETS_H
#include "base.h"

bool assets_init(void);
const u8 *asset_get(const char *name, size_t *n);        /* NULL when there is no such file */
const char *asset_text(const char *name);                /* NUL-terminated, "" when missing */
int  asset_count(void);
const char *asset_name(int i);
#endif
