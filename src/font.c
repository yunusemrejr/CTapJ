/* ============================================================================
 * font.c - a compact TrueType engine.
 *
 * Reads the tables CTapJ needs (cmap, glyf, loca, hmtx, OS/2, GPOS kerning),
 * turns outlines into paths and rasterises them with the shared accumulator in
 * gfx.c. Hinting bytecode is ignored; instead the vertical scale is nudged so the
 * x-height lands on a whole pixel, which keeps small text crisp.
 *
 * Every read goes through u16be()/u32be(), which return 0 beyond the end of the
 * file, so a damaged font can produce wrong glyphs but never a bad memory access.
 * ========================================================================== */
#include "gfx_internal.h"
#include <math.h>
#include <stdlib.h>

struct Font {
    const u8 *d; size_t n; bool owned;
    u32 id, glyf, loca, hmtx, cmap, gpos;
    int  units, nglyphs, nhm, loca_long, asc, desc, gap, xh, cap;
    u32 kern_lookups[24]; int nkern;
    struct { u32 key; i16 v; } kcache[2048];        /* direct-mapped pair cache */
    i16 ascii[128];                                 /* glyph ids for the common case, -1 unknown */
};
static Font *fallback;
static u32 next_id = 1;

static u32 u16be(const Font *f, u32 o) { return (size_t)o + 2 <= f->n ? (u32)f->d[o] << 8 | f->d[o + 1] : 0; }
static i32 i16be(const Font *f, u32 o) { return (i16)u16be(f, o); }
static u32 u32at(const Font *f, u32 o) { return u16be(f, o) << 16 | u16be(f, o + 2); }

static u32 find_table(const Font *f, u32 base, const char *tag) {
    int n = (int)u16be(f, base + 4);
    for (int i = 0; i < n; i++) {
        u32 r = base + 12 + (u32)i * 16;
        if ((size_t)r + 16 <= f->n && !memcmp(f->d + r, tag, 4)) return u32at(f, r + 8);
    }
    return 0;
}
static u32 collection_base(const Font *f, int index) {
    if (f->n > 16 && !memcmp(f->d, "ttcf", 4)) return u32at(f, 12 + 4 * (u32)CLAMP(index, 0, (int)u32at(f, 8) - 1));
    return 0;
}

/* Collects the pair-adjustment lookups referenced by the 'kern' feature. */
static void load_kerning(Font *f) {
    u32 g = f->gpos;
    if (!g) return;
    u32 feats = g + u16be(f, g + 6), looks = g + u16be(f, g + 8);
    int nf = (int)u16be(f, feats);
    for (int i = 0; i < nf; i++) {
        u32 r = feats + 2 + (u32)i * 6;
        if ((size_t)r + 6 > f->n || memcmp(f->d + r, "kern", 4)) continue;
        u32 ft = feats + u16be(f, r + 4);
        int nl = (int)u16be(f, ft + 2);
        for (int j = 0; j < nl && f->nkern < COUNT(f->kern_lookups); j++) {
            u32 l = looks + u16be(f, looks + 2 + 2 * u16be(f, ft + 4 + 2 * (u32)j));
            bool dup = false;
            for (int k = 0; k < f->nkern; k++) dup |= f->kern_lookups[k] == l;
            if (!dup) f->kern_lookups[f->nkern++] = l;
        }
    }
}
Font *font_from_memory(const u8 *data, size_t n, bool owned) {
    Font *f = xcalloc(1, sizeof *f);
    f->d = data; f->n = n; f->owned = owned; f->id = next_id++;
    u32 base = collection_base(f, 0), head = find_table(f, base, "head"), hhea = find_table(f, base, "hhea"), maxp = find_table(f, base, "maxp");
    u32 cmap = find_table(f, base, "cmap"), os2 = find_table(f, base, "OS/2");
    f->glyf = find_table(f, base, "glyf"); f->loca = find_table(f, base, "loca"); f->hmtx = find_table(f, base, "hmtx"); f->gpos = find_table(f, base, "GPOS");
    if (!head || !hhea || !maxp || !cmap || !f->glyf || !f->loca || !f->hmtx) { font_free(f); return NULL; }
    f->units = MAX(16, (int)u16be(f, head + 18)); f->loca_long = i16be(f, head + 50);
    f->asc = i16be(f, hhea + 4); f->desc = i16be(f, hhea + 6); f->gap = i16be(f, hhea + 8); f->nhm = MAX(1, (int)u16be(f, hhea + 34));
    f->nglyphs = (int)u16be(f, maxp + 4);
    if (os2 && u16be(f, os2) >= 2) { f->xh = i16be(f, os2 + 86); f->cap = i16be(f, os2 + 88); }
    if (f->xh <= 0) f->xh = f->units / 2;
    if (f->cap <= 0) f->cap = f->units * 7 / 10;
    for (int i = 0, nt = (int)u16be(f, cmap + 2); i < nt; i++) {        /* prefer full Unicode (format 12) */
        u32 r = cmap + 4 + (u32)i * 8, sub = cmap + u32at(f, r + 4), pid = u16be(f, r), enc = u16be(f, r + 2), fmt = u16be(f, sub);
        if (!(pid == 0 || (pid == 3 && (enc == 1 || enc == 10)))) continue;
        if (fmt == 12) { f->cmap = sub; break; }
        if (fmt == 4 && !f->cmap) f->cmap = sub;
    }
    if (!f->cmap) { font_free(f); return NULL; }
    load_kerning(f);
    memset(f->ascii, 0xFF, sizeof f->ascii);
    return f;
}
void font_free(Font *f) {
    if (!f) return;
    if (f->owned) free((void *)(uintptr_t)f->d);
    if (fallback == f) fallback = NULL;
    free(f);
}
void font_set_fallback(Font *f) { fallback = f; }

static int lookup_glyph(const Font *f, u32 cp) {
    u32 t = f->cmap;
    if (u16be(f, t) == 12) {
        u32 lo = 0, hi = MIN(u32at(f, t + 12), (u32)(f->n / 12));      /* a damaged count must not make the search endless */
        while (lo < hi) {
            u32 m = (lo + hi) / 2, r = t + 16 + m * 12, a = u32at(f, r), b = u32at(f, r + 4);
            if (cp < a) hi = m; else if (cp > b) lo = m + 1; else return (int)(u32at(f, r + 8) + cp - a);
        }
        return 0;
    }
    if (cp > 0xFFFF) return 0;
    u32 sc = u16be(f, t + 6) / 2, ends = t + 14, starts = ends + sc * 2 + 2, deltas = starts + sc * 2, ranges = deltas + sc * 2, lo = 0, hi = sc;
    while (lo < hi) { u32 m = (lo + hi) / 2; if (u16be(f, ends + m * 2) < cp) lo = m + 1; else hi = m; }
    if (lo >= sc || u16be(f, starts + lo * 2) > cp) return 0;
    u32 ro = u16be(f, ranges + lo * 2), delta = u16be(f, deltas + lo * 2), st = u16be(f, starts + lo * 2);
    if (!ro) return (int)((cp + delta) & 0xFFFF);
    u32 g = u16be(f, ranges + lo * 2 + ro + (cp - st) * 2);
    return g ? (int)((g + delta) & 0xFFFF) : 0;
}
static int glyph_of(Font *f, u32 cp) {
    if (cp >= 128) return lookup_glyph(f, cp);
    if (f->ascii[cp] < 0) f->ascii[cp] = (i16)lookup_glyph(f, cp);
    return f->ascii[cp];
}
bool font_has(const Font *f, u32 cp) { return lookup_glyph(f, cp) != 0; }
static int advance(const Font *f, int g) { return (int)u16be(f, f->hmtx + 4 * (u32)MIN(g, f->nhm - 1)); }

/* ---- GPOS pair kerning ---------------------------------------------------------- */
static int coverage(const Font *f, u32 c, u32 g) {
    u32 n = u16be(f, c + 2), lo = 0, hi = n;
    bool ranges = u16be(f, c) == 2;
    while (lo < hi) {
        u32 m = (lo + hi) / 2, r = c + 4 + m * (ranges ? 6 : 2), a = u16be(f, r), b = ranges ? u16be(f, r + 2) : a;
        if (g < a) hi = m; else if (g > b) lo = m + 1; else return ranges ? (int)(u16be(f, r + 4) + g - a) : (int)m;
    }
    return -1;
}
static u32 class_of(const Font *f, u32 c, u32 g) {
    if (u16be(f, c) == 1) { u32 st = u16be(f, c + 2), n = u16be(f, c + 4); return g >= st && g < st + n ? u16be(f, c + 6 + (g - st) * 2) : 0; }
    for (u32 lo = 0, hi = u16be(f, c + 2); lo < hi;) {
        u32 m = (lo + hi) / 2, r = c + 4 + m * 6;
        if (g < u16be(f, r)) hi = m; else if (g > u16be(f, r + 2)) lo = m + 1; else return u16be(f, r + 4);
    }
    return 0;
}
static int kern_lookup(const Font *f, u32 a, u32 b) {
    for (int i = 0; i < f->nkern; i++) {
        u32 l = f->kern_lookups[i], type = u16be(f, l), n = u16be(f, l + 4);
        for (u32 j = 0; j < n; j++) {
            u32 s = l + u16be(f, l + 6 + j * 2), t = type;
            if (t == 9) { t = u16be(f, s + 2); s += u32at(f, s + 4); }
            if (t != 2) continue;
            int ci = coverage(f, s + u16be(f, s + 2), a);
            u32 v1 = u16be(f, s + 4), v2 = u16be(f, s + 6);
            if (ci < 0 || !(v1 & 4)) continue;
            u32 z1 = 2 * (u32)__builtin_popcount(v1), z2 = 2 * (u32)__builtin_popcount(v2), xo = 2 * (u32)__builtin_popcount(v1 & 3);
            if (u16be(f, s) == 1) {
                u32 ps = s + u16be(f, s + 10 + 2 * (u32)ci), lo = 0, hi = u16be(f, ps), rs = 2 + z1 + z2;
                while (lo < hi) {
                    u32 m = (lo + hi) / 2, g = u16be(f, ps + 2 + m * rs);
                    if (b < g) hi = m; else if (b > g) lo = m + 1; else return i16be(f, ps + 4 + m * rs + xo);
                }
            } else {
                u32 c1 = class_of(f, s + u16be(f, s + 8), a), c2 = class_of(f, s + u16be(f, s + 10), b), n2 = u16be(f, s + 14);
                return i16be(f, s + 16 + (c1 * n2 + c2) * (z1 + z2) + xo);
            }
        }
    }
    return 0;
}
static int kern(Font *f, int a, int b) {
    if (!f->nkern) return 0;
    u32 key = (u32)a << 16 | (u32)b, i = (key * 2654435761u) >> 21;
    if (f->kcache[i].key != key) { f->kcache[i].key = key; f->kcache[i].v = (i16)kern_lookup(f, (u32)a, (u32)b); }
    return f->kcache[i].v;
}

/* ---- outlines ---------------------------------------------------------------------- */
typedef struct { float a, b, c, d, e, f; } Mat;

static void glyph_path(const Font *f, int g, Mat m, Path *out, int depth) {
    if (g < 0 || g >= f->nglyphs || depth > 6) return;
    u32 o0 = f->loca_long ? u32at(f, f->loca + 4 * (u32)g) : 2 * u16be(f, f->loca + 2 * (u32)g);
    u32 o1 = f->loca_long ? u32at(f, f->loca + 4 * (u32)g + 4) : 2 * u16be(f, f->loca + 2 * (u32)g + 2);
    if (o1 <= o0) return;
    u32 p = f->glyf + o0;
    int nc = i16be(f, p);
    p += 10;
    if (nc < 0) {                                    /* composite: transformed copies of other glyphs */
        u32 flags;
        do {
            flags = u16be(f, p); int sub = (int)u16be(f, p + 2); p += 4;
            float e = 0, ff = 0, a = 1, b = 0, c = 0, d = 1;
            if (flags & 1) { if (flags & 2) { e = (float)i16be(f, p); ff = (float)i16be(f, p + 2); } p += 4; }
            else { if (flags & 2) { e = (float)(int8_t)(u16be(f, p) >> 8); ff = (float)(int8_t)(u16be(f, p) & 255); } p += 2; }
            #define F2 ((float)i16be(f, p) / 16384.f)
            if (flags & 8) { a = d = F2; p += 2; }
            else if (flags & 0x40) { a = F2; p += 2; d = F2; p += 2; }
            else if (flags & 0x80) { a = F2; p += 2; b = F2; p += 2; c = F2; p += 2; d = F2; p += 2; }
            #undef F2
            Mat k = {m.a * a + m.c * b, m.b * a + m.d * b, m.a * c + m.c * d, m.b * c + m.d * d, m.a * e + m.c * ff + m.e, m.b * e + m.d * ff + m.f};
            glyph_path(f, sub, k, out, depth + 1);
        } while (flags & 0x20 && p < f->n);
        return;
    }
    if (nc == 0) return;
    int np = (int)u16be(f, p + 2 * (u32)(nc - 1)) + 1;
    if (np > 8192) return;
    u32 ends = p;
    p += 2 * (u32)nc; p += 2 + u16be(f, p);          /* skip the hinting program */
    typedef struct { float x, y; bool on; } GP;
    GP *pt = xmalloc((size_t)np * sizeof *pt);
    u8 *fl = xmalloc((size_t)np);
    for (int i = 0; i < np;) {
        u8 v = p < f->n ? f->d[p] : 0; p++;
        int rep = v & 8 ? (p < f->n ? f->d[p] : 0) : 0;
        if (v & 8) p++;
        while (rep-- >= 0 && i < np) fl[i++] = v;
    }
    for (int axis = 0; axis < 2; axis++) {
        int v = 0, sb = axis ? 4 : 2, same = axis ? 32 : 16;
        for (int i = 0; i < np; i++) {
            if (fl[i] & sb) { int d = p < f->n ? f->d[p] : 0; p++; v += fl[i] & same ? d : -d; }
            else if (!(fl[i] & same)) { v += i16be(f, p); p += 2; }
            if (axis) pt[i].y = (float)v; else { pt[i].x = (float)v; pt[i].on = fl[i] & 1; }
        }
    }
    for (int i = 0; i < np; i++) { float x = pt[i].x, y = pt[i].y; pt[i].x = m.a * x + m.c * y + m.e; pt[i].y = m.b * x + m.d * y + m.f; }
    int start = 0;
    for (int c = 0; c < nc; c++) {
        int end = MIN((int)u16be(f, ends + 2 * (u32)c), np - 1), n = end - start + 1;
        if (n >= 2) {
            GP *q = pt + start, s = q[0], last = q[n - 1];
            if (!s.on) s = last.on ? last : (GP){(s.x + last.x) * .5f, (s.y + last.y) * .5f, true};
            path_move(out, s.x, s.y);
            GP ctl = {0}; bool have = false;
            for (int i = 0; i < n; i++) {
                GP k = q[i];
                if (k.on) { if (have) path_quad(out, ctl.x, ctl.y, k.x, k.y); else path_line(out, k.x, k.y); have = false; }
                else { if (have) path_quad(out, ctl.x, ctl.y, (ctl.x + k.x) * .5f, (ctl.y + k.y) * .5f); ctl = k; have = true; }
            }
            if (have) path_quad(out, ctl.x, ctl.y, s.x, s.y); else path_line(out, s.x, s.y);
        }
        start = end + 1;
    }
    free(pt); free(fl);
}

/* ---- metrics, measuring, drawing --------------------------------------------------------- */
float font_ascent(const Font *f, float size) { return (float)f->asc * size / (float)f->units; }
float font_height(const Font *f, float size) { return (float)(f->asc - f->desc + f->gap) * size / (float)f->units; }

static Mask *glyph_mask(Font *f, int g, float px, int phase) {
    u64 key = (u64)f->id << 40 ^ (u64)g << 20 ^ (u64)(u32)(px * 16.f + .5f) << 2 ^ (u64)phase;
    Mask *m = mask_find(key);
    if (m) return m;
    Path p = {0};
    glyph_path(f, g, (Mat){1, 0, 0, 1, 0, 0}, &p, 0);
    Mask n = {0};
    if (p.n) {
        float sx = px / (float)f->units, sy = sx;
        if (px < 40) { float xh = (float)f->xh * sy, r = roundf(xh); if (r >= 3) sy *= r / xh; }
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (int i = 0; i < p.n; i++) { x0 = MIN(x0, p.p[i].x); x1 = MAX(x1, p.p[i].x); y0 = MIN(y0, p.p[i].y); y1 = MAX(y1, p.p[i].y); }
        float ph = (float)phase * .25f;
        n.x = (int)floorf(x0 * sx + ph); n.y = (int)floorf(-y1 * sy);
        n.w = CLAMP((int)ceilf(x1 * sx + ph) - n.x + 1, 1, 4096); n.h = CLAMP((int)ceilf(-y0 * sy) - n.y + 1, 1, 4096);
        n.a = xcalloc((size_t)n.w * (size_t)n.h, 1);
        path_fill_mask(&p, n.a, n.w, n.h, sx, -sy, ph - (float)n.x, -(float)n.y, false);
        if (px < 30) for (int i = 0; i < n.w * n.h; i++) {          /* a touch more weight for small text */
            u32 v = n.a[i];
            n.a[i] = (u8)(v + (v * (255 - v) >> 10));
        }
    }
    path_free(&p);
    return mask_insert(key, n);
}
/* The one text loop: measures when c is NULL, draws otherwise. Returns the advance in device pixels. */
static float run(Canvas *c, Font *f, float px, float x, float y, const char *s, int n, Color col) {
    if (n < 0) n = (int)strlen(s);
    const char *end = s + n;
    float x0 = x;
    int prev = 0; Font *pf = NULL;
    int by = (int)roundf(y);
    while (s < end) {
        u32 cp;
        s += utf8_decode(s, end, &cp);
        if (cp == '\t') { x += (float)advance(f, glyph_of(f, ' ')) * px / (float)f->units * 4; prev = 0; continue; }
        if (cp < 32 || cp == 0xFE0F || cp == 0x200D) continue;
        Font *u = f;
        int g = glyph_of(f, cp);
        if (!g && fallback) { int h = glyph_of(fallback, cp); if (h) { g = h; u = fallback; } }
        if (prev && u == pf) x += (float)kern(u, prev, g) * px / (float)u->units;
        if (c && x < (float)c->cx1 + px && x > (float)c->cx0 - 3 * px) {
            int q = (int)floorf(x * 4.f + .5f), ix = q >> 2;
            Mask *m = glyph_mask(u, g, px, q & 3);
            if (m->a) blit_mask(c, m, ix + m->x, by + m->y, col);
        }
        x += (float)advance(u, g) * px / (float)u->units;
        prev = g; pf = u;
    }
    return x - x0;
}
float text_width(Canvas *c, Font *f, float size, const char *s, int n) { return run(NULL, f, size * c->s, 0, 0, s, n, 0) / c->s; }
float draw_text(Canvas *c, Font *f, float size, float x, float base, const char *s, int n, Color col) {
    float px = size * c->s, y = c->oy + base * c->s;
    if (y + px < (float)c->cy0 || y - 1.5f * px > (float)c->cy1) return text_width(c, f, size, s, n);
    return run(c, f, px, c->ox + x * c->s, y, s, n, col) / c->s;
}
void draw_label(Canvas *c, Font *f, float size, Rect r, const char *s, int align, Color col) {
    int n = (int)strcspn(s, "\n");
    float w = text_width(c, f, size, s, n), base = r.y + (r.h + (float)f->cap * size / (float)f->units) * .5f;
    if (w > r.w + .5f) {
        float ew = text_width(c, f, size, "…", -1), acc = 0;
        int k = 0;
        while (k < n) {
            int nx = utf8_next(s, k, n);
            float cw = text_width(c, f, size, s + k, nx - k);
            if (acc + cw + ew > r.w) break;
            acc += cw; k = nx;
        }
        if (r.w < ew) return;
        float x = r.x + (align == 2 ? r.w - acc - ew : 0);
        x += draw_text(c, f, size, x, base, s, k, col);
        draw_text(c, f, size, x, base, "…", -1, col);
        return;
    }
    draw_text(c, f, size, align == 1 ? r.x + (r.w - w) * .5f : align == 2 ? r.x + r.w - w : r.x, base, s, n, col);
}
float draw_wrapped(Canvas *c, Font *f, float size, float lh, Rect r, const char *s, int align, Color col) {
    float y = r.y;
    const char *end = s + strlen(s);
    while (s <= end) {
        const char *nl = memchr(s, '\n', (size_t)(end - s));
        const char *stop = nl ? nl : end, *line = s;
        do {
            const char *brk = NULL, *p = line;             /* longest prefix that fits, preferring spaces */
            float w = 0;
            while (p < stop) {
                const char *q = p;
                while (q < stop && *q == ' ') q++;
                while (q < stop && *q != ' ') q++;
                float ww = text_width(c, f, size, p, (int)(q - p));
                if (w + ww > r.w && brk) break;
                if (w + ww > r.w) {                        /* one word wider than the box: split it */
                    const char *k = p;
                    float a = w;
                    while (k < q) { const char *m = k + utf8_next(k, 0, (int)(q - k)); a += text_width(c, f, size, k, (int)(m - k)); if (a > r.w && k > line) break; k = m; }
                    brk = k; break;
                }
                w += ww; p = brk = q;
            }
            if (!brk) brk = stop;
            if (col) {
                float lw = align ? text_width(c, f, size, line, (int)(brk - line)) : 0;
                draw_text(c, f, size, r.x + (align == 1 ? (r.w - lw) * .5f : align == 2 ? r.w - lw : 0), y + lh * .5f + (float)f->cap * size / (float)f->units * .5f, line, (int)(brk - line), col);
            }
            y += lh;
            line = brk;
            while (line < stop && *line == ' ') line++;
        } while (line < stop);
        if (!nl) break;
        s = nl + 1;
    }
    return y - r.y;
}
void font_text_path(Font *f, const char *s, float size, float x, float y, Path *out) {
    const char *end = s + strlen(s);
    float k = size / (float)f->units;
    int prev = 0;
    while (s < end) {
        u32 cp;
        s += utf8_decode(s, end, &cp);
        int g = glyph_of(f, cp);
        if (prev) x += (float)kern(f, prev, g) * k;
        glyph_path(f, g, (Mat){k, 0, 0, -k, x, y}, out, 0);
        x += (float)advance(f, g) * k;
        prev = g;
    }
}

/* ---- name table --------------------------------------------------------------------------------- */
bool font_names(const u8 *data, size_t n, int index, char family[64], int *weight, bool *italic) {
    Font f = {.d = data, .n = n};
    u32 base = collection_base(&f, index), name = find_table(&f, base, "name"), os2 = find_table(&f, base, "OS/2");
    if (!name) return false;
    *weight = os2 ? (int)u16be(&f, os2 + 4) : 400;
    *italic = os2 && (u16be(&f, os2 + 62) & 1);
    family[0] = 0;
    int cnt = (int)u16be(&f, name + 2), best = 0;
    u32 str = name + u16be(&f, name + 4);
    for (int i = 0; i < cnt; i++) {
        u32 r = name + 6 + (u32)i * 12, pid = u16be(&f, r), lang = u16be(&f, r + 4), id = u16be(&f, r + 6), len = u16be(&f, r + 8), off = str + u16be(&f, r + 10);
        if ((id != 1 && id != 16) || (size_t)off + len > n) continue;
        int score = (id == 16 ? 4 : 2) + (pid == 3 && lang == 0x409 ? 1 : 0);
        if (score <= best || (pid != 3 && pid != 1)) continue;
        int o = 0;
        if (pid == 3) for (u32 k = 0; k + 1 < len && o < 60; k += 2) o += utf8_encode(u16be(&f, off + k), family + o);
        else for (u32 k = 0; k < len && o < 63; k++) family[o++] = (char)(data[off + k] & 127);
        family[o] = 0;
        best = score;
    }
    return family[0] != 0;
}
