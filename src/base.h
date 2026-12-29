/* ============================================================================
 * base.h - the small foundation every other CTapJ module stands on.
 *
 * Contents: fixed-width type names, a growable byte buffer, a per-frame scratch
 * arena, UTF-8 helpers, hashing and file helpers. Nothing here knows about
 * windows, fonts or projects.
 *
 * Conventions used across the whole code base
 *   - Strings are UTF-8 and NUL-terminated unless a length is passed with them.
 *   - Functions that can fail return false / NULL; they never abort the program.
 *   - Out-of-memory is the one exception: xmalloc() prints a message and exits,
 *     because an editor that silently loses data is worse than one that stops.
 * ========================================================================== */
#ifndef CTAPJ_BASE_H
#define CTAPJ_BASE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#include <string.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int16_t  i16;
typedef int32_t  i32;
typedef int64_t  i64;

#define CTAPJ_VERSION "1.0.0"

#define COUNT(a)      ((int)(sizeof(a) / sizeof((a)[0])))
#define MIN(a, b)     ((a) < (b) ? (a) : (b))
#define MAX(a, b)     ((a) > (b) ? (a) : (b))
#define CLAMP(v, l, h) ((v) < (l) ? (l) : (v) > (h) ? (h) : (v))
#define PRINTF_LIKE(f, a) __attribute__((format(printf, f, a)))

/* ---- allocation ---------------------------------------------------------- */
void *xmalloc(size_t n);
void *xcalloc(size_t n, size_t size);
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);
char *xstrndup(const char *s, size_t n);

/* ---- Buf: growable byte buffer, always NUL-terminated ---------------------- */
typedef struct { char *p; size_t n, cap; } Buf;

void buf_reserve(Buf *b, size_t extra);
void buf_add(Buf *b, const void *data, size_t n);
void buf_puts(Buf *b, const char *s);
void buf_putc(Buf *b, char c);
void buf_printf(Buf *b, const char *fmt, ...) PRINTF_LIKE(2, 3);
void buf_free(Buf *b);
void buf_u16le(Buf *b, u32 v);
void buf_u32le(Buf *b, u32 v);
void buf_u32be(Buf *b, u32 v);

/* ---- frame arena: scratch memory that lives until the next frame ------------ */
void *frame_alloc(size_t n);
void  frame_reset(void);
/* tf("%d files", n) formats into the frame arena. Never free the result. */
const char *tf(const char *fmt, ...) PRINTF_LIKE(1, 2);

/* ---- strings ---------------------------------------------------------------- */
void  str_set(char *dst, size_t cap, const char *src);   /* UTF-8 safe truncating copy */
#define STR_SET(dst, src) str_set((dst), sizeof(dst), (src))
bool  str_eq(const char *a, const char *b);
bool  str_ieq(const char *a, const char *b);
bool  str_starts(const char *s, const char *prefix);
bool  str_ends(const char *s, const char *suffix);
/* Case-insensitive fuzzy search: every space-separated word must occur in hay. */
bool  str_match(const char *hay, const char *query);
const char *path_base(const char *path);
const char *path_ext(const char *path);                  /* "" when there is none */
bool  path_inside(const char *path);                     /* relative and never climbs out of its folder with ".." */
/* Identifier styles, all returned in the frame arena. */
const char *to_slug(const char *s);     /* "My App" -> "my-app"  */
const char *to_snake(const char *s);    /* "My App" -> "my_app"  */
const char *to_pascal(const char *s);   /* "My App" -> "MyApp"   */
const char *to_camel(const char *s);    /* "My App" -> "myApp"   */

/* Line iterator: copies each line of text (without the newline) into the frame arena. */
typedef struct { const char *p; } LineIter;
const char *next_line(LineIter *it);
/* Splits "a|b|c" and returns part i, or "" - frame arena. */
const char *part(const char *s, int i);

/* ---- UTF-8 -------------------------------------------------------------------- */
int  utf8_decode(const char *s, const char *end, u32 *cp);   /* returns bytes consumed (>=1) */
int  utf8_encode(u32 cp, char out[4]);
int  utf8_prev(const char *s, int pos);                      /* start of the previous code point */
int  utf8_next(const char *s, int pos, int len);

/* ---- hashing ---------------------------------------------------------------------- */
u32 hash_bytes(const void *p, size_t n, u32 seed);
u32 hash_str(const char *s, u32 seed);

/* ---- files and time ------------------------------------------------------------------ */
bool   file_read(const char *path, Buf *out);
bool   file_write(const char *path, const void *data, size_t n);   /* atomic: temp file + rename */
bool   file_exists(const char *path);
bool   dir_exists(const char *path);
bool   make_dirs(const char *path);
double now_seconds(void);
const char *home_dir(void);
const char *data_dir(void);      /* ~/.local/share/ctapj, created on first use */

#endif
