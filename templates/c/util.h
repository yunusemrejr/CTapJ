/* util.h - the small toolbox the rest of the program is built with. */
#ifndef UTIL_H
#define UTIL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define APP_NAME    "@@{app.name|json}"
#define APP_TAGLINE "@@{app.tagline|json}"
#define APP_VERSION "@@{app.version|json}"
#define APP_AUTHOR  "@@{app.author|json}"

/* Checked allocation: a program this small has nothing useful to do without memory. */
void *mem(void *old, size_t size);
char *dup_text(const char *s);
char *dup_part(const char *s, size_t n);

/* Text that grows. Always NUL-terminated once something was added. */
typedef struct { char *p; size_t n, cap; } Buf;
void buf_add(Buf *b, const char *s, size_t n);
void buf_puts(Buf *b, const char *s);
void buf_putc(Buf *b, char c);
void buf_printf(Buf *b, const char *format, ...);
char *buf_take(Buf *b);                         /* hands the text over; never NULL */

/* A list of strings that owns its entries. */
typedef struct { char **v; size_t n, cap; } List;
void list_add(List *l, char *owned);
char *list_join(List *l, const char *separator); /* also frees the list */
void list_free(List *l);

/* Named values, for example the parameters of an ability. */
typedef struct { struct { char *name, *value; } v[16]; int n; } Args;
void args_set(Args *a, const char *name, const char *value);
bool args_has(const Args *a, const char *name);
const char *arg(const Args *a, const char *name); /* "" when missing */
void args_free(Args *a);

/* Text helpers. Case is folded for ASCII letters; other bytes must match exactly. */
bool starts_with(const char *s, const char *prefix);
const char *find_nocase(const char *haystack, const char *needle);
int compare_nocase(const char *a, const char *b);
char *replace_all(const char *s, const char *from, const char *to, size_t *count);
char *trimmed(const char *s);                   /* new copy without outer white space */
size_t utf8_length(const char *s);
size_t utf8_prefix(const char *s, size_t chars); /* bytes taken by the first chars characters */

/* Files */
char *read_file(const char *path, size_t *size); /* NULL when it cannot be read */
bool write_file(const char *path, const char *data, size_t size); /* temporary file, then rename */
void make_dir(const char *path);
@@if web || kind.cli

/* Settings from @@{cfg.file}; the environment wins (port -> APP_PORT). */
const char *project_file(const char *name);      /* path inside the project folder, static buffer */
const char *config(const char *key, const char *fallback);
@@end
@@if auth || need.sha

/* SHA-256 */
typedef struct { uint32_t h[8]; uint8_t block[64]; size_t fill; uint64_t total; } Sha256;
void sha256_init(Sha256 *s);
void sha256_add(Sha256 *s, const void *data, size_t n);
void sha256_end(Sha256 *s, uint8_t out[32]);
void to_hex(const uint8_t *data, size_t n, char *out); /* writes 2n characters and a NUL */
@@end
@@if auth
void hmac_sha256(const char *key, const char *data, uint8_t out[32]);
void pbkdf2_sha256(const char *password, const char *salt, unsigned rounds, uint8_t out[32]);
@@end
#endif
