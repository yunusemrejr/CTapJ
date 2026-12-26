/* ============================================================================
 * codec.h - compression, archives and picture formats, all written from scratch.
 *
 *   DEFLATE   compress / decompress (RFC 1951)
 *   ZIP       writer with UTF-8 names and Unix permissions
 *   PNG       encoder and decoder (all colour types, interlacing not supported)
 *   JPEG      decoder, baseline and progressive
 *   BMP       decoder (24/32-bit)
 *   SVG       a practical subset: shapes, paths, groups, transforms, flat colours
 * ========================================================================== */
#ifndef CTAPJ_CODEC_H
#define CTAPJ_CODEC_H
#include "base.h"
#include "gfx.h"

u32  crc32_of(const void *data, size_t n, u32 crc);
void deflate(Buf *out, const u8 *in, size_t n);
/* Stops with false on damaged input or when the output would exceed max bytes. */
bool inflate(Buf *out, const u8 *in, size_t n, size_t max);

typedef struct { Buf out; Buf dir; int count; u32 dos_time; } ZipWriter;
void zip_begin(ZipWriter *z);
void zip_add(ZipWriter *z, const char *name, const void *data, size_t n, bool executable);
void zip_end(ZipWriter *z);                       /* z->out then holds the archive */

/* Detects the format by content. On failure *err explains why in plain words. */
bool image_decode(const u8 *data, size_t n, Image *out, const char **err);
void image_free(Image *im);
void png_encode(Buf *out, const Image *im);
/* Square, centred, high-quality resize used for app icons. */
Image image_square(const Image *im, int size, float pad);
void ico_encode(Buf *out, const Image *im);       /* 16..256 px sizes, PNG-compressed entries */
#endif
