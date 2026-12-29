/* image.c - PNG, JPEG, BMP and SVG decoding; PNG and ICO encoding; icon resizing. */
#define _GNU_SOURCE
#include "codec.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

enum { MAX_DIM = 8192 };
static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static u32 le32(const u8 *p) { return (u32)p[3] << 24 | (u32)p[2] << 16 | (u32)p[1] << 8 | p[0]; }
void image_free(Image *im) { free(im->px); *im = (Image){0}; }

/* ---- PNG ---------------------------------------------------------------------------- */
static bool png_decode(const u8 *d, size_t n, Image *im, const char **err) {
    int w = 0, h = 0, depth = 0, type = 0;
    u32 pal[256] = {0}; i32 key[3] = {-1, -1, -1};
    Buf z = {0}, raw = {0};
    for (int i = 0; i < 256; i++) pal[i] = 0xFF000000;
    for (size_t o = 8; o + 12 <= n;) {
        u32 len = be32(d + o); const u8 *t = d + o + 4, *b = d + o + 8;
        if (len > n - o - 12) break;
        if (!memcmp(t, "IHDR", 4) && len >= 13) {
            w = (int)be32(b); h = (int)be32(b + 4); depth = b[8]; type = b[9];
            if (b[12]) { *err = "Interlaced PNG files are not supported. Re-save it without interlacing."; return false; }
        } else if (!memcmp(t, "PLTE", 4)) for (u32 i = 0; i < len / 3 && i < 256; i++) pal[i] = 0xFF000000 | (u32)b[i * 3] << 16 | (u32)b[i * 3 + 1] << 8 | b[i * 3 + 2];
        else if (!memcmp(t, "tRNS", 4)) {
            if (type == 3) for (u32 i = 0; i < len && i < 256; i++) pal[i] = (pal[i] & 0xFFFFFF) | (u32)b[i] << 24;
            else for (u32 i = 0; i < 3 && i * 2 + 1 < len; i++) key[i] = b[i * 2] << 8 | b[i * 2 + 1];
        } else if (!memcmp(t, "IDAT", 4)) buf_add(&z, b, len);
        else if (!memcmp(t, "IEND", 4)) break;
        o += 12 + len;
    }
    int ch = type == 0 ? 1 : type == 2 ? 3 : type == 3 ? 1 : type == 4 ? 2 : type == 6 ? 4 : 0;
    *err = "This PNG file is damaged.";
    if (w <= 0 || h <= 0 || w > MAX_DIM || h > MAX_DIM || !ch || z.n < 6 || (depth != 1 && depth != 2 && depth != 4 && depth != 8 && depth != 16)) { buf_free(&z); return false; }
    size_t bpp = (size_t)MAX(1, ch * depth / 8), row = ((size_t)w * (size_t)ch * (size_t)depth + 7) / 8, need = (row + 1) * (size_t)h;
    bool ok = inflate(&raw, (u8 *)z.p + 2, z.n - 2, need + 1024) && raw.n >= need;
    buf_free(&z);
    if (!ok) { buf_free(&raw); return false; }
    im->w = w; im->h = h; im->px = xmalloc((size_t)w * (size_t)h * 4);
    u8 *prev = xcalloc(row, 1);
    for (int y = 0; y < h; y++) {
        u8 *l = (u8 *)raw.p + (size_t)y * (row + 1), f = *l++;
        for (size_t i = 0; i < row; i++) {                       /* undo the per-row prediction filter */
            int a = i >= bpp ? l[i - bpp] : 0, b = prev[i], c = i >= bpp ? prev[i - bpp] : 0, v = 0;
            if (f == 1) v = a; else if (f == 2) v = b; else if (f == 3) v = (a + b) / 2;
            else if (f == 4) { int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c); v = pa <= pb && pa <= pc ? a : pb <= pc ? b : c; }
            l[i] = (u8)(l[i] + v);
        }
        memcpy(prev, l, row);
        for (int x = 0; x < w; x++) {
            int s[4] = {0}, r16[4] = {0};
            for (int k = 0; k < ch; k++) {
                size_t i = (size_t)(x * ch + k);
                if (depth == 8) s[k] = r16[k] = l[i];
                else if (depth == 16) { s[k] = l[i * 2]; r16[k] = l[i * 2] << 8 | l[i * 2 + 1]; }
                else { int v = l[i * (size_t)depth / 8] >> (8 - depth - (int)(i * (size_t)depth % 8)) & ((1 << depth) - 1); r16[k] = v; s[k] = type == 3 ? v : v * 255 / ((1 << depth) - 1); }
            }
            u32 r, g, b, a = 255;
            if (type == 3) { im->px[y * w + x] = pal[s[0] & 255]; continue; }
            if (ch < 3) { r = g = b = (u32)s[0]; if (ch == 2) a = (u32)s[1]; else if (key[0] == r16[0]) a = 0; }
            else { r = (u32)s[0]; g = (u32)s[1]; b = (u32)s[2]; if (ch == 4) a = (u32)s[3]; else if (key[0] == r16[0] && key[1] == r16[1] && key[2] == r16[2]) a = 0; }
            im->px[y * w + x] = a << 24 | r << 16 | g << 8 | b;
        }
    }
    free(prev); buf_free(&raw);
    return true;
}
static void png_chunk(Buf *o, const char *type, const void *data, size_t n) {
    buf_u32be(o, (u32)n);
    size_t at = o->n;
    buf_add(o, type, 4); buf_add(o, data, n);
    buf_u32be(o, crc32_of(o->p + at, n + 4, 0));
}
void png_encode(Buf *o, const Image *im) {
    Buf hd = {0}, raw = {0}, z = {0};
    buf_add(o, "\x89PNG\r\n\x1a\n", 8);
    buf_u32be(&hd, (u32)im->w); buf_u32be(&hd, (u32)im->h); buf_add(&hd, "\x08\x06\0\0\0", 5);
    png_chunk(o, "IHDR", hd.p, hd.n);
    size_t row = (size_t)im->w * 4;
    u8 *cur = xmalloc(row), *prev = xcalloc(row, 1);
    for (int y = 0; y < im->h; y++) {                             /* "up" filter: cheap and good for flat artwork */
        for (int x = 0; x < im->w; x++) { u32 p = im->px[y * im->w + x]; u8 *q = cur + x * 4; q[0] = (u8)(p >> 16); q[1] = (u8)(p >> 8); q[2] = (u8)p; q[3] = (u8)(p >> 24); }
        buf_putc(&raw, 2);
        for (size_t i = 0; i < row; i++) buf_putc(&raw, (char)(cur[i] - prev[i]));
        u8 *t = cur; cur = prev; prev = t;
    }
    u32 a = 1, b = 0;
    for (size_t i = 0; i < raw.n; i++) { a = (a + (u8)raw.p[i]) % 65521; b = (b + a) % 65521; }
    buf_add(&z, "\x78\x9c", 2); deflate(&z, (u8 *)raw.p, raw.n); buf_u32be(&z, b << 16 | a);
    png_chunk(o, "IDAT", z.p, z.n); png_chunk(o, "IEND", NULL, 0);
    free(cur); free(prev); buf_free(&hd); buf_free(&raw); buf_free(&z);
}

/* ---- JPEG: coefficients for the whole picture are decoded first, then transformed once.
 * That one structure serves both baseline and progressive files. ------------------------- */
typedef struct { u8 bits[17], val[256]; int minc[17], maxc[17], ptr[17]; } JHuff;
typedef struct { int id, h, v, tq, td, ta, pred, bw, bh; i16 *co; u8 *px; } JComp;
typedef struct {
    const u8 *p, *end; u32 buf; int cnt; bool bad;
    u16 qt[4][64]; JHuff dc[4], ac[4]; JComp c[3];
    int w, h, nc, hm, vm, mx, my, restart, eob; bool prog;
    int ss, se, ah, al;
} Jpg;
static const u8 zig[64] = {0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};

static int jbit(Jpg *j) {
    if (!j->cnt) {
        u8 b = 0;
        if (j->p < j->end) { b = *j->p; if (b == 0xFF) { if (j->p + 1 < j->end && j->p[1] == 0) j->p += 2; else b = 0; } else j->p++; }
        j->buf = b; j->cnt = 8;
    }
    return (int)(j->buf >> --j->cnt & 1);
}
static int jbits(Jpg *j, int n) { int v = 0; while (n--) v = v << 1 | jbit(j); return v; }
static int jext(Jpg *j, int n) { if (!n) return 0; int v = jbits(j, n); return v < 1 << (n - 1) ? v - (1 << n) + 1 : v; }
static int jsym(Jpg *j, const JHuff *h) {
    int c = 0;
    for (int l = 1; l <= 16; l++) { c = c << 1 | jbit(j); if (h->maxc[l] >= 0 && c <= h->maxc[l] && c >= h->minc[l]) return h->val[(h->ptr[l] + c - h->minc[l]) & 255]; }
    j->bad = true;
    return 0;
}
static void jblock(Jpg *j, JComp *c, i16 *b) {
    const JHuff *ac = &j->ac[c->ta];
    if (!j->prog) {
        c->pred += jext(j, jsym(j, &j->dc[c->td]) & 15); b[0] = (i16)c->pred;
        for (int k = 1; k < 64; k++) { int s = jsym(j, ac), r = s >> 4; s &= 15; if (!s) { if (r < 15) break; k += 15; continue; } k += r; if (k > 63) break; b[zig[k]] = (i16)jext(j, s); }
        return;
    }
    if (j->ss == 0) {
        if (!j->ah) { c->pred += jext(j, jsym(j, &j->dc[c->td]) & 15); b[0] = (i16)(c->pred * (1 << j->al)); }
        else if (jbit(j)) b[0] |= (i16)(1 << j->al);
        return;
    }
    if (!j->ah) {
        if (j->eob) { j->eob--; return; }
        for (int k = j->ss; k <= j->se; k++) {
            int s = jsym(j, ac), r = s >> 4; s &= 15;
            if (!s) { if (r < 15) { j->eob = (1 << r) - 1 + (r ? jbits(j, r) : 0); break; } k += 15; continue; }
            k += r; if (k > 63) break;
            b[zig[k]] = (i16)(jext(j, s) * (1 << j->al));
        }
        return;
    }
    int bit = 1 << j->al, k = j->ss;                                /* AC refinement scan */
    #define REFINE(q) do { if (jbit(j) && !(*(q) & bit)) *(q) = (i16)(*(q) + (*(q) > 0 ? bit : -bit)); } while (0)
    if (!j->eob) for (; k <= j->se; k++) {
        int s = jsym(j, ac), r = s >> 4; s &= 15;
        int v = 0;
        if (s) v = jbit(j) ? bit : -bit;
        else if (r < 15) { j->eob = (1 << r) + (r ? jbits(j, r) : 0); break; }
        for (; k <= j->se; k++) { i16 *q = &b[zig[k]]; if (*q) REFINE(q); else { if (!r) { if (v) *q = (i16)v; break; } r--; } }
        if (j->bad) return;
    }
    if (j->eob) { for (; k <= j->se; k++) { i16 *q = &b[zig[k]]; if (*q) REFINE(q); } j->eob--; }
    #undef REFINE
}
static void jscan(Jpg *j, JComp **sc, int ns) {
    int total, cols = 0;
    if (ns == 1) { JComp *c = sc[0]; cols = (j->w * c->h + 8 * j->hm - 1) / (8 * j->hm); total = cols * ((j->h * c->v + 8 * j->vm - 1) / (8 * j->vm)); }
    else total = j->mx * j->my;
    j->cnt = 0; j->eob = 0;
    for (int i = 0; i < ns; i++) sc[i]->pred = 0;
    for (int m = 0; m < total && !j->bad; m++) {
        if (j->restart && m && m % j->restart == 0) {
            j->cnt = 0; j->eob = 0;
            while (j->p + 1 < j->end && !(j->p[0] == 0xFF && j->p[1] >= 0xD0 && j->p[1] <= 0xD7)) j->p++;
            j->p = MIN(j->p + 2, j->end);
            for (int i = 0; i < ns; i++) sc[i]->pred = 0;
        }
        if (ns == 1) jblock(j, sc[0], sc[0]->co + 64 * (size_t)(m / cols * sc[0]->bw + m % cols));
        else for (int i = 0; i < ns; i++) for (int v = 0; v < sc[i]->v; v++) for (int h = 0; h < sc[i]->h; h++)
            jblock(j, sc[i], sc[i]->co + 64 * (size_t)((m / j->mx * sc[i]->v + v) * sc[i]->bw + m % j->mx * sc[i]->h + h));
    }
}
static void idct(const i16 *co, const u16 *q, u8 *out, int stride) {
    static float C[8][8];
    if (C[0][0] == 0) for (int x = 0; x < 8; x++) for (int u = 0; u < 8; u++) C[x][u] = (u ? .5f : .35355339f) * cosf((float)((2 * x + 1) * u) * (float)M_PI / 16.f);
    float t[64], in[64];
    for (int i = 0; i < 64; i++) in[i] = (float)co[i] * (float)q[i];
    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) { float s = 0; for (int u = 0; u < 8; u++) s += C[x][u] * in[y * 8 + u]; t[y * 8 + x] = s; }
    for (int x = 0; x < 8; x++) for (int y = 0; y < 8; y++) { float s = 0; for (int v = 0; v < 8; v++) s += C[y][v] * t[v * 8 + x]; out[y * stride + x] = (u8)CLAMP(s + 128.5f, 0.f, 255.f); }
}
static bool jpg_decode(const u8 *d, size_t n, Image *im, const char **err) {
    Jpg *j = xcalloc(1, sizeof *j);
    bool ok = false;
    j->p = d + 2; j->end = d + n;
    *err = "This JPEG file is damaged or uses an unsupported variant.";
    while (j->p + 4 <= j->end) {
        if (*j->p != 0xFF) { j->p++; continue; }
        int m = j->p[1];
        if (m == 0xFF || m == 0 || (m >= 0xD0 && m <= 0xD8)) { j->p += m == 0xFF ? 1 : 2; continue; }
        if (m == 0xD9) break;
        const u8 *b = j->p + 4; int len = (j->p[2] << 8 | j->p[3]) - 2;
        if (len < 0 || b + len > j->end) break;
        j->p = b + len;
        const u8 *e = b + len;
        if (m == 0xDB) while (b < e) { int t = *b & 3, w = *b++ >> 4; if (b + 64 * (w + 1) > e) goto out; for (int i = 0; i < 64; i++) { j->qt[t][zig[i]] = w ? (u16)(b[0] << 8 | b[1]) : b[0]; b += w + 1; } }
        else if (m == 0xC4) while (b + 17 <= e) {
            JHuff *h = (*b >> 4) ? &j->ac[*b & 3] : &j->dc[*b & 3]; b++;
            int tot = 0, code = 0;
            for (int l = 1; l <= 16; l++) { int c = *b++; h->ptr[l] = tot; h->minc[l] = code; h->maxc[l] = c ? code + c - 1 : -1; tot += c; code = (code + c) << 1; }
            if (tot > 256 || b + tot > e) goto out;
            memcpy(h->val, b, (size_t)tot); b += tot;
        } else if (m == 0xDD && len >= 2) j->restart = b[0] << 8 | b[1];
        else if (m == 0xC0 || m == 0xC1 || m == 0xC2) {
            if (len < 6 || j->w) goto out;
            j->prog = m == 0xC2; j->h = b[1] << 8 | b[2]; j->w = b[3] << 8 | b[4]; j->nc = b[5];
            if (b[0] != 8 || (j->nc != 1 && j->nc != 3) || !j->w || !j->h || j->w > MAX_DIM || j->h > MAX_DIM || len < 6 + 3 * j->nc) { j->w = 0; goto out; }
            for (int i = 0; i < j->nc; i++) { JComp *c = &j->c[i]; c->id = b[6 + i * 3]; c->h = b[7 + i * 3] >> 4; c->v = b[7 + i * 3] & 15; c->tq = b[8 + i * 3] & 3; if (!c->h || !c->v || c->h > 4 || c->v > 4) goto out; j->hm = MAX(j->hm, c->h); j->vm = MAX(j->vm, c->v); }
            j->mx = (j->w + 8 * j->hm - 1) / (8 * j->hm); j->my = (j->h + 8 * j->vm - 1) / (8 * j->vm);
            for (int i = 0; i < j->nc; i++) { JComp *c = &j->c[i]; c->bw = j->mx * c->h; c->bh = j->my * c->v; c->co = xcalloc((size_t)c->bw * (size_t)c->bh, 64 * sizeof(i16)); }
        } else if (m == 0xDA) {
            if (!j->w || len < 1) goto out;
            JComp *sc[3]; int ns = b[0];
            if (ns < 1 || ns > j->nc || len < 4 + 2 * ns) goto out;
            for (int i = 0; i < ns; i++) { sc[i] = NULL; for (int k = 0; k < j->nc; k++) if (j->c[k].id == b[1 + i * 2]) sc[i] = &j->c[k]; if (!sc[i]) goto out; sc[i]->td = b[2 + i * 2] >> 4 & 3; sc[i]->ta = b[2 + i * 2] & 3; }
            b += 1 + ns * 2; j->ss = b[0]; j->se = MIN((int)b[1], 63); j->ah = b[2] >> 4; j->al = b[2] & 15;
            jscan(j, sc, ns);
            if (j->bad) goto out;
            ok = true;
        } else if (m >= 0xC3 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) goto out;
    }
out:
    if (ok) {
        im->w = j->w; im->h = j->h; im->px = xmalloc((size_t)j->w * (size_t)j->h * 4);
        for (int i = 0; i < j->nc; i++) {
            JComp *c = &j->c[i];
            c->px = xmalloc((size_t)c->bw * (size_t)c->bh * 64);
            for (int y = 0; y < c->bh; y++) for (int x = 0; x < c->bw; x++) idct(c->co + 64 * (size_t)(y * c->bw + x), j->qt[c->tq], c->px + (size_t)y * 64 * (size_t)c->bw + x * 8, c->bw * 8);
        }
        for (int y = 0; y < j->h; y++) for (int x = 0; x < j->w; x++) {
            float s[3] = {0, 128, 128};
            for (int i = 0; i < j->nc; i++) { JComp *c = &j->c[i]; s[i] = c->px[(size_t)(y * c->v / j->vm) * (size_t)c->bw * 8 + (size_t)(x * c->h / j->hm)]; }
            float cb = s[1] - 128, cr = s[2] - 128;
            int r = (int)(s[0] + 1.402f * cr + .5f), g = (int)(s[0] - .344136f * cb - .714136f * cr + .5f), b = (int)(s[0] + 1.772f * cb + .5f);
            im->px[y * j->w + x] = 0xFF000000 | (u32)CLAMP(r, 0, 255) << 16 | (u32)CLAMP(g, 0, 255) << 8 | (u32)CLAMP(b, 0, 255);
        }
    }
    for (int i = 0; i < 3; i++) { free(j->c[i].co); free(j->c[i].px); }
    free(j);
    return ok;
}

/* ---- BMP --------------------------------------------------------------------------------------- */
static bool bmp_decode(const u8 *d, size_t n, Image *im, const char **err) {
    *err = "Only 24-bit and 32-bit uncompressed BMP files are supported.";
    if (n < 54) return false;
    u32 off = le32(d + 10); int w = (int)le32(d + 18), h = (int)le32(d + 22), bpp = d[28] | d[29] << 8, comp = (int)le32(d + 30);
    bool flip = h > 0;
    if (h == INT32_MIN) return false;
    h = abs(h);
    if (w <= 0 || h <= 0 || w > MAX_DIM || h > MAX_DIM || (bpp != 24 && bpp != 32) || (comp != 0 && comp != 3)) return false;
    size_t row = ((size_t)w * (size_t)bpp / 8 + 3) & ~(size_t)3;
    if (off + row * (size_t)h > n) return false;
    im->w = w; im->h = h; im->px = xmalloc((size_t)w * (size_t)h * 4);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        const u8 *p = d + off + row * (size_t)(flip ? h - 1 - y : y) + x * bpp / 8;
        im->px[y * w + x] = 0xFF000000 | (u32)p[2] << 16 | (u32)p[1] << 8 | p[0];
    }
    return true;
}

/* ---- SVG subset ------------------------------------------------------------------------------------ */
typedef struct { float a, b, c, d, e, f; } Xf;
typedef struct { Xf m; Color fill, stroke; float sw, op; bool evenodd; } SvgState;
static Xf xf_mul(Xf m, Xf k) { return (Xf){m.a * k.a + m.c * k.b, m.b * k.a + m.d * k.b, m.a * k.c + m.c * k.d, m.b * k.c + m.d * k.d, m.a * k.e + m.c * k.f + m.e, m.b * k.e + m.d * k.f + m.f}; }

/* Finds name="value" inside one tag; also looks inside style="name:value". */
static bool svg_attr(const char *tag, const char *end, const char *name, char *out, size_t cap) {
    size_t nl = strlen(name);
    for (const char *p = tag; p + nl < end; p++) {
        if (strncmp(p, name, nl) || (p > tag && (isalnum((u8)p[-1]) || p[-1] == '-' || p[-1] == ':'))) continue;
        const char *q = p + nl;
        while (q < end && isspace((u8)*q)) q++;
        char stop1, stop2;
        if (*q == '=') { q++; while (q < end && isspace((u8)*q)) q++; if (*q != '"' && *q != '\'') continue; stop1 = stop2 = *q++; }
        else if (*q == ':') { q++; stop1 = ';'; stop2 = '"'; while (q < end && *q == ' ') q++; }
        else continue;
        size_t i = 0;
        while (q < end && *q != stop1 && *q != stop2 && i + 1 < cap) out[i++] = *q++;
        out[i] = 0;
        return true;
    }
    return false;
}
Color named_color(const char *name, bool *ok);                 /* catalog.c */
static Color svg_color(const char *doc, const char *v, Color cur) {
    Color c;
    if (!strncmp(v, "none", 4) || !strncmp(v, "transparent", 11)) return 0;
    if (col_parse(v, &c)) return c;
    int r, g, b;
    if (sscanf(v, "rgb(%d,%d,%d", &r, &g, &b) == 3 || sscanf(v, "rgb(%d %d %d", &r, &g, &b) == 3) return 0xFF000000 | (u32)CLAMP(r, 0, 255) << 16 | (u32)CLAMP(g, 0, 255) << 8 | (u32)CLAMP(b, 0, 255);
    if (!strncmp(v, "url(#", 5)) {                              /* gradients are flattened to their first stop */
        const char *id = tf("id=\"%.*s\"", (int)strcspn(v + 5, ")"), v + 5), *g0 = strstr(doc, id), *st = g0 ? strstr(g0, "<stop") : NULL;
        char val[64];
        if (st && svg_attr(st, st + strcspn(st, ">"), "stop-color", val, sizeof val) && strncmp(val, "url(", 4)) return svg_color(doc, val, cur);      /* a stop naming a gradient could name itself */
        return RGB(0x808080);
    }
    bool ok;
    c = named_color(v, &ok);
    return ok ? c : cur;
}
static Xf svg_transform(const char *s) {
    Xf m = {1, 0, 0, 1, 0, 0};
    while (*s) {
        while (*s && !isalpha((u8)*s)) s++;
        const char *name = s; size_t nl = strcspn(s, "(");
        if (!s[nl]) break;
        s += nl + 1;
        float v[6] = {0}; int n = 0;
        while (n < 6 && *s && *s != ')') { char *e; while (*s == ' ' || *s == ',') s++; v[n] = strtof(s, &e); if (e == s) break; s = e; n++; while (*s == ' ' || *s == ',') s++; }
        while (*s && *s != ')') s++;
        Xf k = {1, 0, 0, 1, 0, 0};
        if (!strncmp(name, "translate", 9)) { k.e = v[0]; k.f = v[1]; }
        else if (!strncmp(name, "scale", 5)) { k.a = v[0]; k.d = n > 1 ? v[1] : v[0]; }
        else if (!strncmp(name, "rotate", 6)) { float t = v[0] * (float)M_PI / 180.f; k = (Xf){cosf(t), sinf(t), -sinf(t), cosf(t), 0, 0}; k = xf_mul((Xf){1, 0, 0, 1, v[1], v[2]}, xf_mul(k, (Xf){1, 0, 0, 1, -v[1], -v[2]})); }
        else if (!strncmp(name, "matrix", 6)) k = (Xf){v[0], v[1], v[2], v[3], v[4], v[5]};
        m = xf_mul(m, k);
    }
    return m;
}
static void over(u32 *dst, Color c, u32 cov) {                   /* source-over with a real destination alpha */
    float sa = (float)COL_A(c) * (float)cov / 65025.f, da = (float)COL_A(*dst) / 255.f, oa = sa + da * (1 - sa);
    if (oa <= 0) return;
    #define CH(f) ((u32)(((float)f(c) * sa + (float)f(*dst) * da * (1 - sa)) / oa + .5f))
    *dst = (u32)(oa * 255 + .5f) << 24 | CH(COL_R) << 16 | CH(COL_G) << 8 | CH(COL_B);
    #undef CH
}
static bool svg_decode(const char *s, Image *im, const char **err) {
    char v[8192];
    const char *svg = strstr(s, "<svg");
    *err = "This SVG has no usable shapes. Try exporting it as PNG.";
    if (!svg) return false;
    const char *e = svg + strcspn(svg, ">");
    float vb[4] = {0, 0, 0, 0};
    if (svg_attr(svg, e, "viewBox", v, sizeof v)) { char *q = v; for (int i = 0; i < 4; i++) { while (*q == ' ' || *q == ',') q++; vb[i] = strtof(q, &q); } }
    if (vb[2] <= 0) { if (svg_attr(svg, e, "width", v, sizeof v)) vb[2] = strtof(v, NULL); if (svg_attr(svg, e, "height", v, sizeof v)) vb[3] = strtof(v, NULL); }
    if (!(vb[2] > 1e-3f && vb[2] < 1e7f && vb[3] > 1e-3f && vb[3] < 1e7f)) { vb[2] = vb[3] = 100; }      /* also when it is not a number */
    float k = 512.f / MAX(vb[2], vb[3]);
    int w = MAX(1, (int)(vb[2] * k + .5f)), h = MAX(1, (int)(vb[3] * k + .5f));
    im->w = w; im->h = h; im->px = xcalloc((size_t)w * (size_t)h, 4);
    u8 *mask = xmalloc((size_t)w * (size_t)h);
    SvgState st[32] = {{.m = {k, 0, 0, k, -vb[0] * k, -vb[1] * k}, .fill = RGB(0), .sw = 1, .op = 1}};
    int sp = 0; bool drawn = false, defs = false;
    Path p = {0};
    for (const char *t = svg; (t = strchr(t, '<')); ) {
        if (!strncmp(t, "<!--", 4)) { const char *q = strstr(t, "-->"); if (!q) break; t = q + 3; continue; }
        const char *te = strchr(t, '>');
        if (!te) break;
        bool closing = t[1] == '/', self = te[-1] == '/';
        const char *nm = t + 1 + closing; size_t nl = strcspn(nm, " \t\r\n/>");
        #define IS(x) (nl == sizeof(x) - 1 && !strncmp(nm, x, nl))
        if (IS("defs") || IS("clipPath") || IS("mask") || IS("symbol")) { defs = !closing && !self; t = te + 1; continue; }
        if (closing) { if ((IS("g") || IS("svg")) && sp > 0) sp--; t = te + 1; continue; }
        SvgState c = st[sp];
        if (svg_attr(t, te, "transform", v, sizeof v)) c.m = xf_mul(c.m, svg_transform(v));
        if (svg_attr(t, te, "fill", v, sizeof v)) c.fill = svg_color(s, v, c.fill);
        if (svg_attr(t, te, "stroke", v, sizeof v)) c.stroke = svg_color(s, v, c.stroke);
        if (svg_attr(t, te, "stroke-width", v, sizeof v)) c.sw = strtof(v, NULL);
        if (svg_attr(t, te, "opacity", v, sizeof v)) { float o = strtof(v, NULL); c.op *= o > 0 ? MIN(o, 1) : 0; }
        if (svg_attr(t, te, "fill-rule", v, sizeof v)) c.evenodd = !strcmp(v, "evenodd");
        if (IS("g") || IS("svg")) { if (!self && sp < 31) st[++sp] = c; t = te + 1; continue; }
        path_reset(&p);
        #define A(n) (svg_attr(t, te, n, v, sizeof v) ? strtof(v, NULL) : 0.f)
        if (IS("path")) {
            const char *d = t; char *big = NULL;
            while ((d = strstr(d, " d=")) && d < te) { char qc = d[3]; const char *q = d + 4, *z = strchr(q, qc); if (z && z <= te) big = xstrndup(q, (size_t)(z - q)); break; }
            if (big) { path_svg(&p, big); free(big); }
        } else if (IS("rect")) {
            float x = A("x"), y = A("y"), ww = A("width"), hh = A("height"), r = A("rx"); r = MIN(MAX(r, A("ry")), MIN(ww, hh) * .5f);
            path_move(&p, x + r, y); path_line(&p, x + ww - r, y); path_arc(&p, r, r, 0, false, true, x + ww, y + r); path_line(&p, x + ww, y + hh - r); path_arc(&p, r, r, 0, false, true, x + ww - r, y + hh);
            path_line(&p, x + r, y + hh); path_arc(&p, r, r, 0, false, true, x, y + hh - r); path_line(&p, x, y + r); path_arc(&p, r, r, 0, false, true, x + r, y);
        } else if (IS("circle") || IS("ellipse")) {
            float x = A("cx"), y = A("cy"), rx = IS("circle") ? A("r") : A("rx"), ry = IS("circle") ? rx : A("ry");
            path_move(&p, x + rx, y); path_arc(&p, rx, ry, 0, false, true, x - rx, y); path_arc(&p, rx, ry, 0, false, true, x + rx, y);
        } else if (IS("line")) { path_move(&p, A("x1"), A("y1")); path_line(&p, A("x2"), A("y2")); }
        else if ((IS("polygon") || IS("polyline")) && svg_attr(t, te, "points", v, sizeof v)) {
            char *q = v; bool first = true;
            for (;;) { char *n1; while (*q == ' ' || *q == ',' || *q == '\n') q++; float x = strtof(q, &n1); if (n1 == q) break; q = n1; while (*q == ' ' || *q == ',') q++; float y = strtof(q, &q); if (first) path_move(&p, x, y); else path_line(&p, x, y); first = false; }
            if (IS("polygon")) path_close(&p);
        }
        #undef A
        if (p.n && !defs) {
            for (int i = 0; i < p.n; i++) { float x = p.p[i].x, y = p.p[i].y; p.p[i].x = c.m.a * x + c.m.c * y + c.m.e; p.p[i].y = c.m.b * x + c.m.d * y + c.m.f; }
            float sc = sqrtf(fabsf(c.m.a * c.m.d - c.m.b * c.m.c));
            for (int pass = 0; pass < 2; pass++) {
                Color col = pass ? c.stroke : c.fill;
                if (!COL_A(col)) continue;
                memset(mask, 0, (size_t)w * (size_t)h);
                if (pass) path_stroke_mask(&p, mask, w, h, 1, 0, 0, c.sw * sc); else path_fill_mask(&p, mask, w, h, 1, 1, 0, 0, c.evenodd);
                col = col_alpha(col, c.op);
                for (int i = 0; i < w * h; i++) if (mask[i]) over(&im->px[i], col, mask[i]);
                drawn = true;
            }
        }
        #undef IS
        t = te + 1;
    }
    free(mask); path_free(&p);
    if (!drawn) image_free(im);
    return drawn;
}

bool image_decode(const u8 *d, size_t n, Image *im, const char **err) {
    static const char *dummy;
    if (!err) err = &dummy;
    *im = (Image){0};
    if (n > 8 && !memcmp(d, "\x89PNG\r\n\x1a\n", 8)) return png_decode(d, n, im, err);
    if (n > 4 && d[0] == 0xFF && d[1] == 0xD8) return jpg_decode(d, n, im, err);
    if (n > 2 && d[0] == 'B' && d[1] == 'M') return bmp_decode(d, n, im, err);
    if (n > 4 && memmem(d, MIN(n, (size_t)4096), "<svg", 4)) { char *s = xstrndup((const char *)d, n); bool ok = svg_decode(s, im, err); free(s); return ok; }
    *err = "Unknown picture format. Use PNG, JPEG, BMP or SVG.";
    return false;
}

/* ---- icons ---------------------------------------------------------------------------------------------- */
Image image_square(const Image *im, int size, float pad) {
    Image o = {.w = size, .h = size, .px = xcalloc((size_t)size * (size_t)size, 4)};
    Rect r = fit_rect(rect(pad, pad, (float)size - 2 * pad, (float)size - 2 * pad), (float)im->w, (float)im->h);
    float su = (float)im->w / r.w, sv = (float)im->h / r.h;
    for (int y = 0; y < size; y++) for (int x = 0; x < size; x++) {
        float u0 = ((float)x - r.x) * su, v0 = ((float)y - r.y) * sv, sr = 0, sg = 0, sb = 0, sa = 0, cnt = 0;
        int nx = MAX(1, MIN(8, (int)ceilf(su))), ny = MAX(1, MIN(8, (int)ceilf(sv)));
        for (int j = 0; j < ny; j++) for (int i = 0; i < nx; i++) {     /* area average; outside counts as transparent */
            int px = (int)floorf(u0 + su * ((float)i + .5f) / (float)nx), py = (int)floorf(v0 + sv * ((float)j + .5f) / (float)ny);
            cnt++;
            if (px < 0 || py < 0 || px >= im->w || py >= im->h) continue;
            u32 p = im->px[py * im->w + px]; float a = COL_A(p);
            sa += a; sr += a * COL_R(p); sg += a * COL_G(p); sb += a * COL_B(p);
        }
        if (sa > 0) o.px[y * size + x] = (u32)(sa / cnt + .5f) << 24 | (u32)(sr / sa + .5f) << 16 | (u32)(sg / sa + .5f) << 8 | (u32)(sb / sa + .5f);
    }
    return o;
}
void ico_encode(Buf *o, const Image *im) {
    static const int sizes[] = {16, 32, 48, 256};
    Buf data = {0};
    buf_u16le(o, 0); buf_u16le(o, 1); buf_u16le(o, COUNT(sizes));
    for (int i = 0; i < COUNT(sizes); i++) {
        Image s = image_square(im, sizes[i], 0);
        size_t at = data.n;
        png_encode(&data, &s);
        image_free(&s);
        u8 d = (u8)(sizes[i] & 255);
        buf_putc(o, (char)d); buf_putc(o, (char)d); buf_u16le(o, 0); buf_u16le(o, 1); buf_u16le(o, 32);
        buf_u32le(o, (u32)(data.n - at)); buf_u32le(o, (u32)(6 + 16 * COUNT(sizes) + at));
    }
    buf_add(o, data.p, data.n);
    buf_free(&data);
}
