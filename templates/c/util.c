/* util.c - see util.h for what each function promises. */
#ifndef _WIN32
#define _GNU_SOURCE
#endif
#include "util.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

void *mem(void *old, size_t size) {
    void *p = realloc(old, size ? size : 1);
    if (!p) {
        fputs("out of memory\n", stderr);
        exit(1);
    }
    return p;
}
char *dup_part(const char *s, size_t n) {
    char *d = mem(NULL, n + 1);
    memcpy(d, s, n);
    d[n] = 0;
    return d;
}
char *dup_text(const char *s) { return dup_part(s, strlen(s)); }

void buf_add(Buf *b, const char *s, size_t n) {
    if (b->n + n + 1 > b->cap) {
        b->cap = (b->n + n + 1) * 2;
        b->p = mem(b->p, b->cap);
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}
void buf_puts(Buf *b, const char *s) { buf_add(b, s, strlen(s)); }
void buf_putc(Buf *b, char c) { buf_add(b, &c, 1); }
void buf_printf(Buf *b, const char *format, ...) {
    va_list args, again;
    va_start(args, format);
    va_copy(again, args);
    int n = vsnprintf(NULL, 0, format, args);
    va_end(args);
    if (n > 0) {
        char *text = mem(NULL, (size_t)n + 1);
        vsnprintf(text, (size_t)n + 1, format, again);
        buf_add(b, text, (size_t)n);
        free(text);
    }
    va_end(again);
}
char *buf_take(Buf *b) {
    char *p = b->p ? b->p : dup_text("");
    *b = (Buf){0};
    return p;
}

void list_add(List *l, char *owned) {
    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 16;
        l->v = mem(l->v, l->cap * sizeof *l->v);
    }
    l->v[l->n++] = owned;
}
void list_free(List *l) {
    for (size_t i = 0; i < l->n; i++) free(l->v[i]);
    free(l->v);
    *l = (List){0};
}
char *list_join(List *l, const char *separator) {
    Buf b = {0};
    for (size_t i = 0; i < l->n; i++) {
        if (i) buf_puts(&b, separator);
        buf_puts(&b, l->v[i]);
    }
    list_free(l);
    return buf_take(&b);
}

void args_set(Args *a, const char *name, const char *value) {
    for (int i = 0; i < a->n; i++) if (!strcmp(a->v[i].name, name)) {
        char *copy = dup_text(value);
        free(a->v[i].value);
        a->v[i].value = copy;
        return;
    }
    if (a->n < (int)(sizeof a->v / sizeof *a->v)) {
        a->v[a->n].name = dup_text(name);
        a->v[a->n++].value = dup_text(value);
    }
}
bool args_has(const Args *a, const char *name) {
    for (int i = 0; i < a->n; i++) if (!strcmp(a->v[i].name, name)) return true;
    return false;
}
const char *arg(const Args *a, const char *name) {
    for (int i = 0; i < a->n; i++) if (!strcmp(a->v[i].name, name)) return a->v[i].value;
    return "";
}
void args_free(Args *a) {
    for (int i = 0; i < a->n; i++) {
        free(a->v[i].name);
        free(a->v[i].value);
    }
    a->n = 0;
}

bool starts_with(const char *s, const char *prefix) { return strncmp(s, prefix, strlen(prefix)) == 0; }
static int fold(char c) { return c >= 'A' && c <= 'Z' ? c + 32 : (unsigned char)c; }
int compare_nocase(const char *a, const char *b) {
    while (*a && fold(*a) == fold(*b)) { a++; b++; }
    return fold(*a) - fold(*b);
}
const char *find_nocase(const char *haystack, const char *needle) {
    for (;; haystack++) {
        const char *h = haystack, *n = needle;
        while (*n && fold(*h) == fold(*n)) { h++; n++; }
        if (!*n) return haystack;
        if (!*haystack) return NULL;
    }
}
char *replace_all(const char *s, const char *from, const char *to, size_t *count) {
    Buf b = {0};
    size_t n = 0, len = strlen(from);
    for (const char *hit; len && (hit = strstr(s, from)); s = hit + len, n++) {
        buf_add(&b, s, (size_t)(hit - s));
        buf_puts(&b, to);
    }
    buf_puts(&b, s);
    if (count) *count = n;
    return buf_take(&b);
}
char *trimmed(const char *s) {
    while (isspace((unsigned char)*s)) s++;
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n - 1])) n--;
    return dup_part(s, n);
}
size_t utf8_length(const char *s) {
    size_t n = 0;
    for (; *s; s++) n += ((unsigned char)*s & 0xC0) != 0x80;
    return n;
}
size_t utf8_prefix(const char *s, size_t chars) {
    size_t i = 0;
    while (s[i] && chars) {
        i++;
        while (((unsigned char)s[i] & 0xC0) == 0x80) i++;
        chars--;
    }
    return i;
}

char *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    Buf b = {0};
    char part[65536];
    for (size_t n; (n = fread(part, 1, sizeof part, f)) > 0;) buf_add(&b, part, n);
    bool ok = !ferror(f);
    fclose(f);
    if (!ok) {
        free(b.p);
        return NULL;
    }
    if (size) *size = b.n;
    return buf_take(&b);
}
bool write_file(const char *path, const char *data, size_t size) {
    char tmp[4200];
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) return false;
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    bool ok = fwrite(data, 1, size, f) == size;
    ok = fclose(f) == 0 && ok;
#ifdef _WIN32
    ok = ok && MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING);
#else
    ok = ok && rename(tmp, path) == 0;
#endif
    if (!ok) remove(tmp);
    return ok;
}
void make_dir(const char *path) {
#ifdef _WIN32
    _mkdir(path);
#else
    mkdir(path, 0755);
#endif
}
@@if web || kind.cli

/* The project folder is where @@{cfg.file} lives: APP_ROOT, the working folder, or near the program. */
const char *project_file(const char *name) {
    static char root[2048], path[4096];
    struct stat st;
    if (!root[0]) {
        const char *env = getenv("APP_ROOT");
        snprintf(root, sizeof root, "%s", env ? env : ".");
        snprintf(path, sizeof path, "%s/@@{cfg.file}", root);
#ifndef _WIN32
        if (!env && stat(path, &st) != 0) {
            char exe[1900];
            ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
            for (int up = 0; n > 0 && up < 2; up++) {
                exe[n] = 0;
                char *slash = strrchr(exe, '/');
                if (!slash) break;
                *slash = 0;
                n = slash - exe;
                snprintf(path, sizeof path, "%s/@@{cfg.file}", exe);
                if (stat(path, &st) == 0) {
                    snprintf(root, sizeof root, "%s", exe);
                    break;
                }
            }
        }
#endif
    }
    snprintf(path, sizeof path, "%s/%s", root, name);
    return path;
}

/* Reads flat JSON, YAML, TOML, INI and .env files, so the format can change freely. */
static void load_config(Args *out) {
    char *text = read_file(project_file("@@{cfg.file}"), NULL);
    for (char *line = text, *next; line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        while (isspace((unsigned char)*line)) line++;
        size_t cut = strcspn(line, "=:");
        if (!*line || strchr("{}[#;/", *line) || !line[cut]) continue;
        char *value = line + cut + 1, *parts[2] = {line, value};
        line[cut] = 0;
        for (int i = 0; i < 2; i++) {
            while (*parts[i] == ' ' || *parts[i] == '"' || *parts[i] == '\'' || *parts[i] == '\t') parts[i]++;
            size_t n = strlen(parts[i]);
            while (n && strchr(" \t\r,\"'", parts[i][n - 1])) parts[i][--n] = 0;
        }
        args_set(out, parts[0], parts[1]);
    }
    free(text);
}
const char *config(const char *key, const char *fallback) {
    static Args values;
    static bool loaded;
    if (!loaded) {
        loaded = true;
        load_config(&values);
    }
    char env[64] = "APP_";
    for (size_t i = 0; key[i] && i < sizeof env - 5; i++) env[4 + i] = (char)toupper((unsigned char)key[i]);
    const char *v = getenv(env);
    return v ? v : args_has(&values, key) ? arg(&values, key) : fallback;
}
@@end
@@if auth || need.sha

/* ---- SHA-256 (FIPS 180-4) ------------------------------------------------------------------ */
static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

#define ROT(x, n) ((x) >> (n) | (x) << (32 - (n)))
static void compress(Sha256 *s) {
    uint32_t w[64], v[8];
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)s->block[i * 4] << 24 | (uint32_t)s->block[i * 4 + 1] << 16 | (uint32_t)s->block[i * 4 + 2] << 8 | s->block[i * 4 + 3];
    for (int i = 16; i < 64; i++) w[i] = w[i - 16] + (ROT(w[i - 15], 7) ^ ROT(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] + (ROT(w[i - 2], 17) ^ ROT(w[i - 2], 19) ^ w[i - 2] >> 10);
    memcpy(v, s->h, sizeof v);
    for (int i = 0; i < 64; i++) {
        uint32_t t1 = v[7] + (ROT(v[4], 6) ^ ROT(v[4], 11) ^ ROT(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
        uint32_t t2 = (ROT(v[0], 2) ^ ROT(v[0], 13) ^ ROT(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        memmove(v + 1, v, 7 * sizeof *v);
        v[4] += t1;
        v[0] = t1 + t2;
    }
    for (int i = 0; i < 8; i++) s->h[i] += v[i];
}
void sha256_init(Sha256 *s) {
    *s = (Sha256){.h = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19}};
}
void sha256_add(Sha256 *s, const void *data, size_t n) {
    const uint8_t *p = data;
    s->total += n;
    while (n) {
        size_t take = 64 - s->fill < n ? 64 - s->fill : n;
        memcpy(s->block + s->fill, p, take);
        s->fill += take; p += take; n -= take;
        if (s->fill == 64) { compress(s); s->fill = 0; }
    }
}
void sha256_end(Sha256 *s, uint8_t out[32]) {
    uint64_t bits = s->total * 8;
    uint8_t size[8];
    for (int i = 0; i < 8; i++) size[i] = (uint8_t)(bits >> (56 - 8 * i));
    sha256_add(s, "\x80", 1);
    while (s->fill != 56) sha256_add(s, "", 1);
    sha256_add(s, size, 8);
    for (int i = 0; i < 32; i++) out[i] = (uint8_t)(s->h[i / 4] >> (24 - 8 * (i % 4)));
}
void to_hex(const uint8_t *data, size_t n, char *out) {
    for (size_t i = 0; i < n; i++) snprintf(out + 2 * i, 3, "%02x", data[i]);
}
@@end
@@if auth

/* ---- HMAC (RFC 2104) and PBKDF2 (RFC 8018) ---------------------------------------------------- */
typedef struct { Sha256 inner, outer; } Hmac;       /* both hashes after their key block */

static void hmac_key(Hmac *h, const char *key) {
    uint8_t k[64] = {0}, pad[64];
    size_t n = strlen(key);
    if (n > 64) { Sha256 s; sha256_init(&s); sha256_add(&s, key, n); sha256_end(&s, k); } else memcpy(k, key, n);
    sha256_init(&h->inner); sha256_init(&h->outer);
    for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x36;
    sha256_add(&h->inner, pad, 64);
    for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x5c;
    sha256_add(&h->outer, pad, 64);
}
static void hmac_run(const Hmac *h, const void *a, size_t an, const void *b, size_t bn, uint8_t out[32]) {
    Sha256 s = h->inner;
    sha256_add(&s, a, an); sha256_add(&s, b, bn); sha256_end(&s, out);
    s = h->outer;
    sha256_add(&s, out, 32); sha256_end(&s, out);
}
void hmac_sha256(const char *key, const char *data, uint8_t out[32]) {
    Hmac h;
    hmac_key(&h, key);
    hmac_run(&h, data, strlen(data), "", 0, out);
}
void pbkdf2_sha256(const char *password, const char *salt, unsigned rounds, uint8_t out[32]) {
    Hmac h;
    uint8_t u[32];
    hmac_key(&h, password);
    hmac_run(&h, salt, strlen(salt), "\0\0\0\1", 4, u);
    memcpy(out, u, 32);
    while (--rounds) {
        hmac_run(&h, u, 32, "", 0, u);
        for (int i = 0; i < 32; i++) out[i] ^= u[i];
    }
}
@@end
