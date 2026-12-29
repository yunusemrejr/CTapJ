/* base.c - see base.h for the contract of every function in this file. */
#define _GNU_SOURCE
#include "base.h"
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* ---- allocation -------------------------------------------------------------- */
static void *check(void *p) {
    if (!p) { fputs("ctapj: out of memory\n", stderr); exit(1); }
    return p;
}
void *xmalloc(size_t n)              { return check(malloc(n ? n : 1)); }
void *xcalloc(size_t n, size_t size) { return check(calloc(n ? n : 1, size ? size : 1)); }
void *xrealloc(void *p, size_t n)    { return check(realloc(p, n ? n : 1)); }
char *xstrdup(const char *s)         { return xstrndup(s, strlen(s)); }
char *xstrndup(const char *s, size_t n) {
    char *d = xmalloc(n + 1);
    memcpy(d, s, n);
    d[n] = 0;
    return d;
}

/* ---- Buf ------------------------------------------------------------------------ */
void buf_reserve(Buf *b, size_t extra) {
    if (b->n + extra + 1 <= b->cap) return;
    size_t cap = b->cap ? b->cap * 2 : 256;
    while (cap < b->n + extra + 1) cap *= 2;
    b->p = xrealloc(b->p, cap);
    b->cap = cap;
    b->p[b->n] = 0;
}
void buf_add(Buf *b, const void *data, size_t n) {
    buf_reserve(b, n);
    if (n) memcpy(b->p + b->n, data, n);
    b->n += n;
    b->p[b->n] = 0;
}
void buf_puts(Buf *b, const char *s) { buf_add(b, s, strlen(s)); }
void buf_putc(Buf *b, char c)        { buf_add(b, &c, 1); }
void buf_free(Buf *b)                { free(b->p); *b = (Buf){0}; }
void buf_printf(Buf *b, const char *fmt, ...) {
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n > 0) {
        buf_reserve(b, (size_t)n);
        vsnprintf(b->p + b->n, (size_t)n + 1, fmt, ap2);
        b->n += (size_t)n;
    }
    va_end(ap2);
}
void buf_u16le(Buf *b, u32 v) { u8 d[2] = {(u8)v, (u8)(v >> 8)}; buf_add(b, d, 2); }
void buf_u32le(Buf *b, u32 v) { u8 d[4] = {(u8)v, (u8)(v >> 8), (u8)(v >> 16), (u8)(v >> 24)}; buf_add(b, d, 4); }
void buf_u32be(Buf *b, u32 v) { u8 d[4] = {(u8)(v >> 24), (u8)(v >> 16), (u8)(v >> 8), (u8)v}; buf_add(b, d, 4); }

/* ---- frame arena: a chain of blocks, rewound (not freed) every frame ---------------- */
typedef struct Block { struct Block *next; size_t used, cap; char data[]; } ArenaBlock;
static ArenaBlock *arena_first, *arena_cur;

void *frame_alloc(size_t n) {
    n = (n + 15) & ~(size_t)15;
    while (arena_cur && arena_cur->used + n > arena_cur->cap) {
        if (!arena_cur->next) break;
        arena_cur = arena_cur->next;
        arena_cur->used = 0;
    }
    if (!arena_cur || arena_cur->used + n > arena_cur->cap) {
        size_t cap = MAX(n, (size_t)1 << 20);
        ArenaBlock *b = xmalloc(sizeof *b + cap);
        b->next = NULL; b->used = 0; b->cap = cap;
        if (arena_cur) arena_cur->next = b; else arena_first = b;
        arena_cur = b;
    }
    void *p = arena_cur->data + arena_cur->used;
    arena_cur->used += n;
    return p;
}
void frame_reset(void) {
    arena_cur = arena_first;
    if (arena_cur) arena_cur->used = 0;
}
const char *tf(const char *fmt, ...) {
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    char *s = frame_alloc((size_t)MAX(n, 0) + 1);
    vsnprintf(s, (size_t)MAX(n, 0) + 1, fmt, ap2);
    va_end(ap2);
    return s;
}

/* ---- strings --------------------------------------------------------------------------- */
void str_set(char *dst, size_t cap, const char *src) {
    size_t n = strlen(src);
    if (n >= cap) {
        n = cap - 1;
        while (n > 0 && ((u8)src[n] & 0xC0) == 0x80) n--;   /* never cut a code point in half */
    }
    memmove(dst, src, n);
    dst[n] = 0;
}
bool str_eq(const char *a, const char *b)  { return strcmp(a, b) == 0; }
bool str_ieq(const char *a, const char *b) { return strcasecmp(a, b) == 0; }
bool str_starts(const char *s, const char *p) { return strncmp(s, p, strlen(p)) == 0; }
bool str_ends(const char *s, const char *x) {
    size_t n = strlen(s), m = strlen(x);
    return n >= m && strcmp(s + n - m, x) == 0;
}
bool str_match(const char *hay, const char *query) {
    char word[64];
    while (*query) {
        while (*query == ' ') query++;
        size_t n = strcspn(query, " ");
        if (!n) break;
        size_t c = MIN(n, sizeof word - 1);
        memcpy(word, query, c);
        word[c] = 0;
        if (!strcasestr(hay, word)) return false;
        query += n;
    }
    return true;
}
const char *path_base(const char *path) {
    const char *s = strrchr(path, '/');
    return s ? s + 1 : path;
}
const char *path_ext(const char *path) {
    const char *b = path_base(path), *d = strrchr(b, '.');
    return d ? d + 1 : "";
}
bool path_inside(const char *p) {
    if (!*p || strchr("/\\", *p) || (isalpha((u8)*p) && p[1] == ':')) return false;      /* "C:" and \ matter when the ZIP is unpacked on Windows */
    for (;;) {
        size_t n = strcspn(p, "/\\");
        if (n == 2 && p[0] == '.' && p[1] == '.') return false;
        if (!p[n]) return true;
        p += n + 1;
    }
}

/* Folds one Latin letter with a diacritic to plain ASCII so Turkish, French, German...
 * names still give usable identifiers ("Güneş Çay" -> "gunes-cay"). 0 = no mapping. */
static char fold_latin(u32 c) {
    static const struct { u32 lo, hi; char to; } map[] = {
        {0xC0,0xC6,'A'},{0xC7,0xC7,'C'},{0xC8,0xCB,'E'},{0xCC,0xCF,'I'},{0xD1,0xD1,'N'},{0xD2,0xD8,'O'},
        {0xD9,0xDC,'U'},{0xDD,0xDD,'Y'},{0xDF,0xDF,'s'},{0xE0,0xE6,'a'},{0xE7,0xE7,'c'},{0xE8,0xEB,'e'},
        {0xEC,0xEF,'i'},{0xF1,0xF1,'n'},{0xF2,0xF8,'o'},{0xF9,0xFC,'u'},{0xFD,0xFF,'y'},{0x100,0x105,'a'},
        {0x106,0x10D,'c'},{0x10E,0x111,'d'},{0x112,0x11B,'e'},{0x11C,0x123,'g'},{0x124,0x127,'h'},
        {0x128,0x131,'i'},{0x134,0x135,'j'},{0x136,0x138,'k'},{0x139,0x142,'l'},{0x143,0x14B,'n'},
        {0x14C,0x153,'o'},{0x154,0x159,'r'},{0x15A,0x161,'s'},{0x162,0x167,'t'},{0x168,0x173,'u'},
        {0x174,0x175,'w'},{0x176,0x178,'y'},{0x179,0x17E,'z'},{0x218,0x219,'s'},{0x21A,0x21B,'t'},
    };
    for (int i = 0; i < COUNT(map); i++) if (c >= map[i].lo && c <= map[i].hi) return map[i].to;
    return 0;
}
/* Shared worker for the identifier styles. sep==0 joins words by capitalisation. */
static const char *ident(const char *s, char sep, bool cap_first) {
    size_t n = strlen(s);
    char *out = frame_alloc(n + 8), *o = out;
    bool boundary = true, first = true, prev_lower = false;
    const char *end = s + n;
    while (s < end) {
        u32 cp;
        s += utf8_decode(s, end, &cp);
        char c = cp < 128 ? (char)cp : fold_latin(cp);
        if (!c || !isalnum((u8)c)) { boundary = true; prev_lower = false; continue; }
        if (isupper((u8)c) && prev_lower) boundary = true;      /* camelCase boundary */
        prev_lower = islower((u8)c) || isdigit((u8)c);
        if (first && isdigit((u8)c)) { *o++ = sep ? 'a' : (cap_first ? 'A' : 'a'); if (sep) *o++ = sep; }
        if (boundary && !first && sep) *o++ = sep;
        if (sep) *o++ = (char)tolower((u8)c);
        else if (boundary && (cap_first || !first)) *o++ = (char)toupper((u8)c);
        else *o++ = boundary ? (char)tolower((u8)c) : c;
        boundary = first = false;
    }
    if (o == out) { memcpy(o, cap_first ? "App" : "app", 3); o += 3; }
    *o = 0;
    return out;
}
const char *to_slug(const char *s)   { return ident(s, '-', false); }
const char *to_snake(const char *s)  { return ident(s, '_', false); }
const char *to_pascal(const char *s) { return ident(s, 0, true); }
const char *to_camel(const char *s)  { return ident(s, 0, false); }

const char *next_line(LineIter *it) {
    if (!it->p || !*it->p) return NULL;
    size_t n = strcspn(it->p, "\n");
    char *s = frame_alloc(n + 1);
    memcpy(s, it->p, n);
    s[n] = 0;
    it->p += n + (it->p[n] == '\n');
    return s;
}
const char *part(const char *s, int i) {
    while (i-- > 0) { s = strchr(s, '|'); if (!s) return ""; s++; }
    size_t n = strcspn(s, "|");
    char *d = frame_alloc(n + 1);
    memcpy(d, s, n);
    d[n] = 0;
    return d;
}

/* ---- UTF-8 --------------------------------------------------------------------------------- */
int utf8_decode(const char *s, const char *end, u32 *cp) {
    const u8 *p = (const u8 *)s;
    size_t left = (size_t)(end - s);
    if (p[0] < 0x80) { *cp = p[0]; return 1; }
    if ((p[0] & 0xE0) == 0xC0 && left >= 2 && (p[1] & 0xC0) == 0x80) {
        *cp = (u32)(p[0] & 31) << 6 | (p[1] & 63); return 2;
    }
    if ((p[0] & 0xF0) == 0xE0 && left >= 3 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
        *cp = (u32)(p[0] & 15) << 12 | (u32)(p[1] & 63) << 6 | (p[2] & 63); return 3;
    }
    if ((p[0] & 0xF8) == 0xF0 && left >= 4 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80 && (p[3] & 0xC0) == 0x80) {
        *cp = (u32)(p[0] & 7) << 18 | (u32)(p[1] & 63) << 12 | (u32)(p[2] & 63) << 6 | (p[3] & 63); return 4;
    }
    *cp = 0xFFFD;       /* invalid byte: show the replacement character and move on */
    return 1;
}
int utf8_encode(u32 c, char o[4]) {
    if (c < 0x80)    { o[0] = (char)c; return 1; }
    if (c < 0x800)   { o[0] = (char)(0xC0 | c >> 6); o[1] = (char)(0x80 | (c & 63)); return 2; }
    if (c < 0x10000) { o[0] = (char)(0xE0 | c >> 12); o[1] = (char)(0x80 | (c >> 6 & 63)); o[2] = (char)(0x80 | (c & 63)); return 3; }
    o[0] = (char)(0xF0 | c >> 18); o[1] = (char)(0x80 | (c >> 12 & 63)); o[2] = (char)(0x80 | (c >> 6 & 63)); o[3] = (char)(0x80 | (c & 63));
    return 4;
}
int utf8_prev(const char *s, int pos) {
    if (pos > 0) pos--;
    while (pos > 0 && ((u8)s[pos] & 0xC0) == 0x80) pos--;
    return pos;
}
int utf8_next(const char *s, int pos, int len) {
    if (pos < len) pos++;
    while (pos < len && ((u8)s[pos] & 0xC0) == 0x80) pos++;
    return pos;
}

/* ---- hashing: FNV-1a ---------------------------------------------------------------------------- */
u32 hash_bytes(const void *p, size_t n, u32 seed) {
    const u8 *b = p;
    u32 h = seed ^ 2166136261u;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 16777619u;
    return h ? h : 1;
}
u32 hash_str(const char *s, u32 seed) { return hash_bytes(s, strlen(s), seed); }

/* ---- files ---------------------------------------------------------------------------------------- */
bool file_read(const char *path, Buf *out) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    char tmp[65536];
    size_t n;
    while ((n = fread(tmp, 1, sizeof tmp, f)) > 0) buf_add(out, tmp, n);
    bool ok = !ferror(f);
    fclose(f);
    if (ok) buf_reserve(out, 0);
    return ok;
}
bool file_write(const char *path, const void *data, size_t n) {
    char tmp[4096], real[PATH_MAX];
    struct stat old;
    bool replace = stat(path, &old) == 0 && S_ISREG(old.st_mode);
    if (replace && realpath(path, real)) path = real;                 /* write through a link instead of replacing it */
    if (snprintf(tmp, sizeof tmp, "%s.tmp%d", path, (int)getpid()) >= (int)sizeof tmp) return false;
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    bool ok = (n == 0 || fwrite(data, 1, n, f) == n);
    ok = (fflush(f) == 0) && ok;
    if (replace) {                                                    /* the old version goes only once the new one is on disk */
        if (fchmod(fileno(f), old.st_mode & 07777) != 0) errno = 0;   /* some file systems have no permissions */
        if (fsync(fileno(f)) != 0 && (errno == EIO || errno == ENOSPC || errno == EDQUOT)) ok = false;
    }
    ok = (fclose(f) == 0) && ok;
    if (ok) ok = rename(tmp, path) == 0;
    if (!ok) unlink(tmp);
    return ok;
}
bool file_exists(const char *path) { struct stat st; return stat(path, &st) == 0 && S_ISREG(st.st_mode); }
bool dir_exists(const char *path)  { struct stat st; return stat(path, &st) == 0 && S_ISDIR(st.st_mode); }
bool make_dirs(const char *path) {
    char tmp[4096];
    STR_SET(tmp, path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p != '/') continue;
        *p = 0;
        if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return false;
        *p = '/';
    }
    return mkdir(tmp, 0755) == 0 || errno == EEXIST;
}
double now_seconds(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
const char *home_dir(void) {
    const char *h = getenv("HOME");
    return h && *h ? h : "/tmp";
}
const char *data_dir(void) {
    static char dir[2048];
    if (!dir[0]) {
        const char *x = getenv("XDG_DATA_HOME");
        if (x && *x == '/') snprintf(dir, sizeof dir, "%s/ctapj", x);
        else snprintf(dir, sizeof dir, "%s/.local/share/ctapj", home_dir());
        make_dirs(dir);
    }
    return dir;
}
