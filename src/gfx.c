/* gfx.c - shapes, paths, masks and images. Text lives in font.c. */
#include "gfx_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* ---- colour ------------------------------------------------------------------ */
Color col_alpha(Color c, float a) {
    return (c & 0xFFFFFF) | (u32)(COL_A(c) * CLAMP(a, 0.f, 1.f) + .5f) << 24;
}
Color col_mix(Color a, Color b, float t) {
    t = CLAMP(t, 0.f, 1.f);
    #define M(ch) ((u32)(ch(a) + ((float)ch(b) - (float)ch(a)) * t + .5f))
    return M(COL_A) << 24 | M(COL_R) << 16 | M(COL_G) << 8 | M(COL_B);
    #undef M
}
static float lin(u32 v) { float f = (float)v / 255.f; return f <= .04045f ? f / 12.92f : powf((f + .055f) / 1.055f, 2.4f); }
static float rel_luma(Color c) { return .2126f * lin(COL_R(c)) + .7152f * lin(COL_G(c)) + .0722f * lin(COL_B(c)); }
float col_luma(Color c) { return (.299f * COL_R(c) + .587f * COL_G(c) + .114f * COL_B(c)) / 255.f; }
float col_contrast(Color a, Color b) {
    float x = rel_luma(a), y = rel_luma(b);
    return (MAX(x, y) + .05f) / (MIN(x, y) + .05f);
}
Color col_on(Color bg) { return col_contrast(bg, RGB(0x0F2429)) >= col_contrast(bg, RGB(0xFFFFFF)) ? RGB(0x0F2429) : RGB(0xFFFFFF); }
void col_to_hsv(Color c, float *h, float *s, float *v) {
    float r = COL_R(c) / 255.f, g = COL_G(c) / 255.f, b = COL_B(c) / 255.f;
    float mx = MAX(r, MAX(g, b)), mn = MIN(r, MIN(g, b)), d = mx - mn;
    *v = mx;
    *s = mx > 0 ? d / mx : 0;
    if (d <= 0) return;                         /* grey: keep the caller's hue so sliders don't jump */
    float hh = mx == r ? fmodf((g - b) / d + 6.f, 6.f) : mx == g ? (b - r) / d + 2.f : (r - g) / d + 4.f;
    *h = hh / 6.f;
}
Color col_from_hsv(float h, float s, float v) {
    float r[3];
    for (int i = 0; i < 3; i++) {
        float k = fmodf((float)(5 - 2 * i) + h * 6.f, 6.f);
        r[i] = v - v * s * MAX(0.f, MIN(MIN(k, 4.f - k), 1.f));
    }
    return 0xFF000000u | (u32)(r[0] * 255.f + .5f) << 16 | (u32)(r[1] * 255.f + .5f) << 8 | (u32)(r[2] * 255.f + .5f);
}
bool col_parse(const char *s, Color *out) {
    if (*s == '#') s++;
    size_t n = strspn(s, "0123456789abcdefABCDEF");
    if (s[n] || (n != 3 && n != 6)) return false;
    u32 v = (u32)strtoul(s, NULL, 16);
    if (n == 3) v = (v >> 8 & 15) * 0x110000u | (v >> 4 & 15) * 0x1100u | (v & 15) * 0x11u;
    *out = 0xFF000000u | v;
    return true;
}

/* ---- rect helpers ---------------------------------------------------------------- */
Rect rect(float x, float y, float w, float h) { return (Rect){x, y, w, h}; }
Rect rect_inset(Rect r, float dx, float dy) { return (Rect){r.x + dx, r.y + dy, MAX(0, r.w - 2 * dx), MAX(0, r.h - 2 * dy)}; }
Rect rect_and(Rect a, Rect b) {
    float x0 = MAX(a.x, b.x), y0 = MAX(a.y, b.y), x1 = MIN(a.x + a.w, b.x + b.w), y1 = MIN(a.y + a.h, b.y + b.h);
    return (Rect){x0, y0, MAX(0, x1 - x0), MAX(0, y1 - y0)};
}
bool rect_has(Rect r, float x, float y) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }
Rect cut_left(Rect *r, float w)   { w = MIN(w, r->w); Rect o = {r->x, r->y, w, r->h}; r->x += w; r->w -= w; return o; }
Rect cut_right(Rect *r, float w)  { w = MIN(w, r->w); r->w -= w; return (Rect){r->x + r->w, r->y, w, r->h}; }
Rect cut_top(Rect *r, float h)    { h = MIN(h, r->h); Rect o = {r->x, r->y, r->w, h}; r->y += h; r->h -= h; return o; }
Rect cut_bottom(Rect *r, float h) { h = MIN(h, r->h); r->h -= h; return (Rect){r->x, r->y + r->h, r->w, h}; }

/* ---- canvas state -------------------------------------------------------------------- */
void canvas_begin(Canvas *c, u32 *px, int w, int h, float scale) {
    *c = (Canvas){.px = px, .w = w, .h = h, .cx1 = w, .cy1 = h, .s = scale};
}
void clip_push(Canvas *c, Rect r) {
    if (c->nclip < COUNT(c->clips)) {
        c->clips[c->nclip].x0 = c->cx0; c->clips[c->nclip].y0 = c->cy0;
        c->clips[c->nclip].x1 = c->cx1; c->clips[c->nclip].y1 = c->cy1;
    }
    c->nclip++;
    c->cx0 = MAX(c->cx0, (int)roundf(c->ox + r.x * c->s));
    c->cy0 = MAX(c->cy0, (int)roundf(c->oy + r.y * c->s));
    c->cx1 = MAX(c->cx0, MIN(c->cx1, (int)roundf(c->ox + (r.x + r.w) * c->s)));
    c->cy1 = MAX(c->cy0, MIN(c->cy1, (int)roundf(c->oy + (r.y + r.h) * c->s)));
}
void clip_pop(Canvas *c) {
    c->nclip--;
    if (c->nclip < COUNT(c->clips)) {
        c->cx0 = c->clips[c->nclip].x0; c->cy0 = c->clips[c->nclip].y0;
        c->cx1 = c->clips[c->nclip].x1; c->cy1 = c->clips[c->nclip].y1;
    }
}
bool clip_visible(const Canvas *c, Rect r) {
    return c->ox + r.x * c->s < (float)c->cx1 && c->ox + (r.x + r.w) * c->s > (float)c->cx0 &&
           c->oy + r.y * c->s < (float)c->cy1 && c->oy + (r.y + r.h) * c->s > (float)c->cy0;
}
void xf_push(Canvas *c, float ox, float oy, float s) {
    if (c->nxf < COUNT(c->xfs)) { c->xfs[c->nxf].ox = c->ox; c->xfs[c->nxf].oy = c->oy; c->xfs[c->nxf].s = c->s; }
    c->nxf++;
    c->ox += ox * c->s; c->oy += oy * c->s; c->s *= s;
}
void xf_pop(Canvas *c) {
    c->nxf--;
    if (c->nxf < COUNT(c->xfs)) { c->ox = c->xfs[c->nxf].ox; c->oy = c->xfs[c->nxf].oy; c->s = c->xfs[c->nxf].s; }
}

/* ---- pixels ------------------------------------------------------------------------------ */
/* a is 0..256. Red/blue and green are blended in parallel inside one 32-bit word. */
static inline u32 blend(u32 d, u32 s, u32 a) {
    u32 rb = d & 0xFF00FF, g = d & 0x00FF00;
    rb += ((s & 0xFF00FF) - rb) * a >> 8;
    g  += ((s & 0x00FF00) - g) * a >> 8;
    return (rb & 0xFF00FF) | (g & 0x00FF00);
}
static inline u32 a256(u32 a255) { return a255 + (a255 >> 7); }
static void span(u32 *p, int n, u32 col, u32 a) {
    if (n <= 0 || !a) return;
    if (a >= 256) { u32 v = col & 0xFFFFFF; for (int i = 0; i < n; i++) p[i] = v; }
    else for (int i = 0; i < n; i++) p[i] = blend(p[i], col, a);
}

typedef struct { int x0, y0, x1, y1; } IBox;
static IBox snap(const Canvas *c, Rect r) {
    IBox b = {(int)roundf(c->ox + r.x * c->s), (int)roundf(c->oy + r.y * c->s),
              (int)roundf(c->ox + (r.x + r.w) * c->s), (int)roundf(c->oy + (r.y + r.h) * c->s)};
    if (b.x1 == b.x0 && r.w > 0) b.x1++;            /* a visible rect never vanishes */
    if (b.y1 == b.y0 && r.h > 0) b.y1++;
    return b;
}
void fill_rect(Canvas *c, Rect r, Color col) {
    IBox b = snap(c, r);
    int x0 = MAX(b.x0, c->cx0), x1 = MIN(b.x1, c->cx1), y0 = MAX(b.y0, c->cy0), y1 = MIN(b.y1, c->cy1);
    u32 a = a256(COL_A(col));
    for (int y = y0; y < y1; y++) span(c->px + (size_t)y * (size_t)c->w + x0, x1 - x0, col, a);
}

/* Coverage of a rounded rectangle at a pixel centre, from the signed distance to its edge. */
static inline float round_cov(float px, float py, float cx, float cy, float hw, float hh, float r) {
    float qx = fabsf(px - cx) - hw + r, qy = fabsf(py - cy) - hh + r;
    float d = (qx > 0 && qy > 0) ? sqrtf(qx * qx + qy * qy) - r : MAX(qx, qy) - r;
    return CLAMP(.5f - d, 0.f, 1.f);
}
void fill_round_grad(Canvas *c, Rect r, float radius, Color top, Color bot) {
    IBox b = snap(c, r);
    float w = (float)(b.x1 - b.x0), h = (float)(b.y1 - b.y0);
    float rad = MIN(radius * c->s, MIN(w, h) * .5f), cx = (float)b.x0 + w * .5f, cy = (float)b.y0 + h * .5f;
    int ir = (int)ceilf(rad), x0 = MAX(b.x0, c->cx0), x1 = MIN(b.x1, c->cx1);
    for (int y = MAX(b.y0, c->cy0); y < MIN(b.y1, c->cy1); y++) {
        Color col = top == bot ? top : col_mix(top, bot, ((float)(y - b.y0) + .5f) / h);
        u32 a = a256(COL_A(col)), *row = c->px + (size_t)y * (size_t)c->w;
        if (y >= b.y0 + ir && y < b.y1 - ir) { span(row + x0, x1 - x0, col, a); continue; }
        int l = b.x0 + ir, rr = b.x1 - ir;
        for (int x = x0; x < MIN(l, x1); x++)
            row[x] = blend(row[x], col, (u32)((float)a * round_cov((float)x + .5f, (float)y + .5f, cx, cy, w * .5f, h * .5f, rad)));
        span(row + MAX(l, x0), MIN(rr, x1) - MAX(l, x0), col, a);
        for (int x = MAX(MAX(rr, l), x0); x < x1; x++)
            row[x] = blend(row[x], col, (u32)((float)a * round_cov((float)x + .5f, (float)y + .5f, cx, cy, w * .5f, h * .5f, rad)));
    }
}
void fill_round(Canvas *c, Rect r, float radius, Color col) {
    if (radius * c->s < .5f) fill_rect(c, r, col); else fill_round_grad(c, r, radius, col, col);
}
void stroke_round(Canvas *c, Rect r, float radius, float width, Color col) {
    IBox b = snap(c, r);
    float w = (float)(b.x1 - b.x0), h = (float)(b.y1 - b.y0), bw = MAX(1.f, roundf(width * c->s));
    float rad = MIN(radius * c->s, MIN(w, h) * .5f), cx = (float)b.x0 + w * .5f, cy = (float)b.y0 + h * .5f;
    float rin = MAX(0.f, rad - bw);
    int edge = (int)ceilf(MAX(rad, bw)) + 1, side = (int)bw + (rad > 0);
    u32 a = a256(COL_A(col));
    for (int y = MAX(b.y0, c->cy0); y < MIN(b.y1, c->cy1); y++) {
        u32 *row = c->px + (size_t)y * (size_t)c->w;
        bool mid = y >= b.y0 + edge && y < b.y1 - edge;
        for (int x = MAX(b.x0, c->cx0); x < MIN(b.x1, c->cx1); x++) {
            if (mid && x == b.x0 + side) { x = MAX(x, b.x1 - side); if (x >= c->cx1) break; }
            float fx = (float)x + .5f, fy = (float)y + .5f;
            float v = round_cov(fx, fy, cx, cy, w * .5f, h * .5f, rad) - round_cov(fx, fy, cx, cy, w * .5f - bw, h * .5f - bw, rin);
            if (v > 0) row[x] = blend(row[x], col, (u32)((float)a * v));
        }
    }
}
void draw_shadow(Canvas *c, Rect r, float radius, float blur, float dy, Color col) {
    float s = c->s, bl = blur * s;
    IBox b = snap(c, (Rect){r.x, r.y + dy, r.w, r.h});
    float w = (float)(b.x1 - b.x0), h = (float)(b.y1 - b.y0), rad = MIN((radius + blur * .35f) * s, MIN(w, h) * .5f);
    float cx = (float)b.x0 + w * .5f, cy = (float)b.y0 + h * .5f;
    int m = (int)ceilf(bl), d = (int)(dy * s), in = (int)(radius * s) + 1;
    int sx0 = b.x0 + in, sx1 = b.x1 - in, sy0 = b.y0 - d + in, sy1 = b.y1 - d - in;   /* covered by the panel itself */
    u32 a = a256(COL_A(col));
    for (int y = MAX(b.y0 - m, c->cy0); y < MIN(b.y1 + m, c->cy1); y++) {
        u32 *row = c->px + (size_t)y * (size_t)c->w;
        for (int x = MAX(b.x0 - m, c->cx0); x < MIN(b.x1 + m, c->cx1); x++) {
            if (y >= sy0 && y < sy1 && x >= sx0 && x < sx1) { x = sx1 - 1; continue; }
            float qx = fabsf((float)x + .5f - cx) - w * .5f + rad, qy = fabsf((float)y + .5f - cy) - h * .5f + rad;
            float dist = (qx > 0 && qy > 0) ? sqrtf(qx * qx + qy * qy) - rad : MAX(qx, qy) - rad;
            float t = CLAMP(.5f - dist / (2.f * bl), 0.f, 1.f);
            t = t * t * (3.f - 2.f * t);
            row[x] = blend(row[x], col, (u32)((float)a * t));
        }
    }
}
void draw_line(Canvas *c, float x0, float y0, float x1, float y1, float width, Color col) {
    if (y0 == y1 || x0 == x1) {                           /* axis-aligned: snapped hairline */
        float hw = width * .5f;
        fill_rect(c, y0 == y1 ? rect(MIN(x0, x1), y0 - hw, fabsf(x1 - x0), width) : rect(x0 - hw, MIN(y0, y1), width, fabsf(y1 - y0)), col);
        return;
    }
    float s = c->s, ax = c->ox + x0 * s, ay = c->oy + y0 * s, bx = c->ox + x1 * s, by = c->oy + y1 * s, hw = width * s * .5f;
    float dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
    u32 a = a256(COL_A(col));
    for (int y = MAX((int)(MIN(ay, by) - hw - 1), c->cy0); y < MIN((int)(MAX(ay, by) + hw + 2), c->cy1); y++)
        for (int x = MAX((int)(MIN(ax, bx) - hw - 1), c->cx0); x < MIN((int)(MAX(ax, bx) + hw + 2), c->cx1); x++) {
            float px = (float)x + .5f - ax, py = (float)y + .5f - ay, t = CLAMP((px * dx + py * dy) / l2, 0.f, 1.f);
            float ex = px - t * dx, ey = py - t * dy, v = CLAMP(hw + .5f - sqrtf(ex * ex + ey * ey), 0.f, 1.f);
            if (v > 0) { u32 *p = c->px + (size_t)y * (size_t)c->w + x; *p = blend(*p, col, (u32)((float)a * v)); }
        }
}
void fill_circle(Canvas *c, float x, float y, float r, Color col) {
    float s = c->s, cx = c->ox + x * s, cy = c->oy + y * s, rr = r * s;
    u32 a = a256(COL_A(col));
    for (int j = MAX((int)(cy - rr - 1), c->cy0); j < MIN((int)(cy + rr + 2), c->cy1); j++)
        for (int i = MAX((int)(cx - rr - 1), c->cx0); i < MIN((int)(cx + rr + 2), c->cx1); i++) {
            float dx = (float)i + .5f - cx, dy = (float)j + .5f - cy, v = CLAMP(rr + .5f - sqrtf(dx * dx + dy * dy), 0.f, 1.f);
            if (v > 0) { u32 *p = c->px + (size_t)j * (size_t)c->w + i; *p = blend(*p, col, (u32)((float)a * v)); }
        }
}
void draw_dashed(Canvas *c, Rect r, float width, Color col) {
    const float dash = 5.f, step = 9.f;
    for (float x = r.x; x < r.x + r.w; x += step) {
        float w = MIN(dash, r.x + r.w - x);
        fill_rect(c, rect(x, r.y, w, width), col);
        fill_rect(c, rect(x, r.y + r.h - width, w, width), col);
    }
    for (float y = r.y; y < r.y + r.h; y += step) {
        float h = MIN(dash, r.y + r.h - y);
        fill_rect(c, rect(r.x, y, width, h), col);
        fill_rect(c, rect(r.x + r.w - width, y, width, h), col);
    }
}

/* ---- paths ------------------------------------------------------------------------------------ */
void path_reset(Path *p) { p->n = 0; p->cx = p->cy = p->sx = p->sy = 0; }
void path_free(Path *p)  { free(p->p); *p = (Path){0}; }
static void push_pt(Path *p, float x, float y, bool move) {
    if (p->n == p->cap) { p->cap = p->cap ? p->cap * 2 : 64; p->p = xrealloc(p->p, (size_t)p->cap * sizeof *p->p); }
    p->p[p->n++] = (PathPt){x, y, move};
    p->cx = x; p->cy = y;
}
void path_move(Path *p, float x, float y) { push_pt(p, x, y, true); p->sx = x; p->sy = y; }
void path_line(Path *p, float x, float y) { push_pt(p, x, y, false); }
void path_close(Path *p) { if (p->n && (p->cx != p->sx || p->cy != p->sy)) push_pt(p, p->sx, p->sy, false); }
void path_quad(Path *p, float x1, float y1, float x, float y) {
    float x0 = p->cx, y0 = p->cy;
    for (int i = 1; i <= 8; i++) {
        float t = (float)i / 8.f, u = 1.f - t;
        push_pt(p, u * u * x0 + 2 * u * t * x1 + t * t * x, u * u * y0 + 2 * u * t * y1 + t * t * y, false);
    }
}
void path_cubic(Path *p, float x1, float y1, float x2, float y2, float x, float y) {
    float x0 = p->cx, y0 = p->cy;
    for (int i = 1; i <= 14; i++) {
        float t = (float)i / 14.f, u = 1.f - t, a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
        push_pt(p, a * x0 + b * x1 + c * x2 + d * x, a * y0 + b * y1 + c * y2 + d * y, false);
    }
}
/* Endpoint-to-centre arc conversion, from the SVG 1.1 implementation notes (F.6.5). */
void path_arc(Path *p, float rx, float ry, float rot, bool large, bool sweep, float x, float y) {
    float x0 = p->cx, y0 = p->cy;
    rx = fabsf(rx); ry = fabsf(ry);
    if (rx < 1e-6f || ry < 1e-6f || (x0 == x && y0 == y)) { path_line(p, x, y); return; }
    float ph = rot * (float)M_PI / 180.f, cp = cosf(ph), sp = sinf(ph);
    float dx = (x0 - x) * .5f, dy = (y0 - y) * .5f, x1 = cp * dx + sp * dy, y1 = -sp * dx + cp * dy;
    float l = x1 * x1 / (rx * rx) + y1 * y1 / (ry * ry);
    if (l > 1) { rx *= sqrtf(l); ry *= sqrtf(l); }
    float num = rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1, den = rx * rx * y1 * y1 + ry * ry * x1 * x1;
    float k = (large == sweep ? -1.f : 1.f) * sqrtf(MAX(0.f, num / den));
    float cxp = k * rx * y1 / ry, cyp = -k * ry * x1 / rx;
    float cx = cp * cxp - sp * cyp + (x0 + x) * .5f, cy = sp * cxp + cp * cyp + (y0 + y) * .5f;
    float t0 = atan2f((y1 - cyp) / ry, (x1 - cxp) / rx), t1 = atan2f((-y1 - cyp) / ry, (-x1 - cxp) / rx), dt = t1 - t0;
    if (sweep && dt < 0) dt += 2 * (float)M_PI;
    if (!sweep && dt > 0) dt -= 2 * (float)M_PI;
    int n = MAX(3, (int)(fabsf(dt) * 8.f));
    for (int i = 1; i <= n; i++) {
        float t = t0 + dt * (float)i / (float)n, ex = rx * cosf(t), ey = ry * sinf(t);
        push_pt(p, i == n ? x : cp * ex - sp * ey + cx, i == n ? y : sp * ex + cp * ey + cy, false);
    }
}
static const char *num(const char *s, float *v) {
    while (*s == ' ' || *s == ',' || *s == '\n' || *s == '\t' || *s == '\r') s++;
    char *e;
    *v = strtof(s, &e);
    return e == s ? NULL : e;
}
void path_svg(Path *p, const char *s) {
    char cmd = 0;
    float v[7], lx = 0, ly = 0;                 /* lx,ly: last control point for S and T */
    char prev = 0;
    while (*s) {
        while (*s && strchr(" ,\n\t\r", *s)) s++;
        if (!*s) break;
        if (strchr("MmLlHhVvCcSsQqTtAaZz", *s)) cmd = *s++;
        else if (!cmd || cmd == 'Z' || cmd == 'z') return;
        bool rel = cmd >= 'a';
        char C = rel ? (char)(cmd - 32) : cmd;
        int want = C == 'Z' ? 0 : C == 'H' || C == 'V' ? 1 : C == 'M' || C == 'L' || C == 'T' ? 2 : C == 'Q' || C == 'S' ? 4 : C == 'C' ? 6 : 7;
        for (int i = 0; i < want; i++) {
            if (C == 'A' && (i == 3 || i == 4)) {       /* arc flags may be packed: "a1 1 0 01.5.5" */
                while (*s == ' ' || *s == ',') s++;
                if (*s != '0' && *s != '1') return;
                v[i] = (float)(*s++ - '0');
            } else if (!(s = num(s, &v[i]))) return;
        }
        float ox = rel ? p->cx : 0, oy = rel ? p->cy : 0;
        switch (C) {
        case 'M': path_move(p, ox + v[0], oy + v[1]); cmd = rel ? 'l' : 'L'; break;
        case 'L': path_line(p, ox + v[0], oy + v[1]); break;
        case 'H': path_line(p, ox + v[0], p->cy); break;
        case 'V': path_line(p, p->cx, oy + v[0]); break;
        case 'C': lx = ox + v[2]; ly = oy + v[3]; path_cubic(p, ox + v[0], oy + v[1], lx, ly, ox + v[4], oy + v[5]); break;
        case 'S': { bool pc = prev == 'C' || prev == 'S'; float ax = pc ? 2 * p->cx - lx : p->cx, ay = pc ? 2 * p->cy - ly : p->cy;
                    lx = ox + v[0]; ly = oy + v[1]; path_cubic(p, ax, ay, lx, ly, ox + v[2], oy + v[3]); break; }
        case 'Q': lx = ox + v[0]; ly = oy + v[1]; path_quad(p, lx, ly, ox + v[2], oy + v[3]); break;
        case 'T': { bool pq = prev == 'Q' || prev == 'T'; lx = pq ? 2 * p->cx - lx : p->cx; ly = pq ? 2 * p->cy - ly : p->cy;
                    path_quad(p, lx, ly, ox + v[0], oy + v[1]); break; }
        case 'A': path_arc(p, v[0], v[1], v[2], v[3] != 0, v[4] != 0, ox + v[5], oy + v[6]); break;
        case 'Z': path_close(p); p->cx = p->sx; p->cy = p->sy; break;
        }
        prev = C;
    }
}

/* A coordinate as a row or column number in 0..hi. Pictures from outside can hold anything,
 * including "nan" and 1e38, and converting those to int is undefined. */
static int bound(float v, int hi) { return v > 0 ? (int)MIN(v, (float)hi) : 0; }

/* Accumulates the signed area of one edge. Each cell stores the change in coverage
 * relative to its left neighbour, so a running sum over the row gives exact
 * anti-aliased coverage without sorting edges or supersampling. */
static void acc_edge(float *A, int stride, int w, int h, float x0, float y0, float x1, float y1) {
    if (y0 == y1) return;
    float dir = 1.f;
    if (y0 > y1) { float t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; dir = -1.f; }
    if (!(y1 > 0 && y0 < (float)h)) return;
    float dxdy = (x1 - x0) / (y1 - y0), x = x0;
    if (y0 < 0) { x -= y0 * dxdy; y0 = 0; }
    int yend = bound(ceilf(y1), h);
    for (int y = (int)y0; y < yend; y++) {
        float *row = A + (size_t)y * (size_t)stride;
        float dy = MIN((float)(y + 1), y1) - MAX((float)y, y0), xn = x + dxdy * dy, d = dy * dir;
        float a = MIN(x, xn), b = MAX(x, xn);
        a = a > 0 ? MIN(a, (float)w) : 0; b = b > a ? MIN(b, (float)w) : a;
        int i0 = (int)a, i1 = (int)ceilf(b);
        if (i1 <= i0 + 1) {
            float m = .5f * (a + b) - (float)i0;
            row[i0] += d - d * m; row[i0 + 1] += d * m;
        } else {
            float s = 1.f / (b - a), f0 = a - (float)i0, a0 = .5f * s * (1 - f0) * (1 - f0), f1 = b - (float)i1 + 1, am = .5f * s * f1 * f1;
            row[i0] += d * a0;
            if (i1 == i0 + 2) row[i0 + 1] += d * (1 - a0 - am);
            else {
                float a1 = s * (1.5f - f0);
                row[i0 + 1] += d * (a1 - a0);
                for (int i = i0 + 2; i < i1 - 1; i++) row[i] += d * s;
                row[i1 - 1] += d * (1 - (a1 + (float)(i1 - i0 - 3) * s) - am);
            }
            row[i1] += d * am;
        }
        x = xn;
    }
}
void path_fill_mask(const Path *p, u8 *mask, int w, int h, float sx, float sy, float ox, float oy, bool evenodd) {
    int stride = w + 2;
    float *A = xcalloc((size_t)stride * (size_t)h + 2, sizeof *A);
    float px = 0, py = 0, mx = 0, my = 0;
    for (int i = 0; i < p->n; i++) {
        float x = p->p[i].x * sx + ox, y = p->p[i].y * sy + oy;
        if (p->p[i].move) { acc_edge(A, stride, w, h, px, py, mx, my); mx = x; my = y; }
        else acc_edge(A, stride, w, h, px, py, x, y);
        px = x; py = y;
    }
    acc_edge(A, stride, w, h, px, py, mx, my);
    for (int y = 0; y < h; y++) {
        float sum = 0;
        for (int x = 0; x < w; x++) {
            sum += A[(size_t)y * (size_t)stride + (size_t)x];
            float v = fabsf(sum);
            if (evenodd) { v = fmodf(v, 2.f); if (v > 1.f) v = 2.f - v; }
            mask[(size_t)y * (size_t)w + (size_t)x] = (u8)(MIN(v, 1.f) * 255.f + .5f);
        }
    }
    free(A);
}
/* Strokes with round caps and joins: the distance to the nearest segment gives the coverage. */
void path_stroke_mask(const Path *p, u8 *mask, int w, int h, float s, float ox, float oy, float width) {
    float hw = width * s * .5f;
    for (int i = 0; i < p->n; i++) {
        bool dot = p->p[i].move && (i + 1 == p->n || p->p[i + 1].move);
        if (p->p[i].move && !dot) continue;
        int j = dot ? i : i - 1;
        float ax = p->p[j].x * s + ox, ay = p->p[j].y * s + oy, bx = p->p[i].x * s + ox, by = p->p[i].y * s + oy;
        float dx = bx - ax, dy = by - ay, l2 = MAX(dx * dx + dy * dy, 1e-9f);
        int x1 = bound(MAX(ax, bx) + hw + 2, w), y1 = bound(MAX(ay, by) + hw + 2, h);
        for (int y = bound(MIN(ay, by) - hw - 1, h); y < y1; y++)
            for (int x = bound(MIN(ax, bx) - hw - 1, w); x < x1; x++) {
                float px = (float)x + .5f - ax, py = (float)y + .5f - ay, t = CLAMP((px * dx + py * dy) / l2, 0.f, 1.f);
                float ex = px - t * dx, ey = py - t * dy, v = CLAMP(hw + .5f - sqrtf(ex * ex + ey * ey), 0.f, 1.f);
                u8 q = (u8)(v * 255.f + .5f), *m = mask + (size_t)y * (size_t)w + x;
                if (q > *m) *m = q;
            }
    }
}
void fill_path(Canvas *c, const Path *p, float x, float y, float s, Color col) {
    if (!p->n) return;
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (int i = 0; i < p->n; i++) { x0 = MIN(x0, p->p[i].x); x1 = MAX(x1, p->p[i].x); y0 = MIN(y0, p->p[i].y); y1 = MAX(y1, p->p[i].y); }
    float k = s * c->s, ox = c->ox + x * c->s, oy = c->oy + y * c->s;
    int bx = (int)floorf(ox + x0 * k), by = (int)floorf(oy + y0 * k), w = (int)ceilf(ox + x1 * k) - bx + 1, h = (int)ceilf(oy + y1 * k) - by + 1;
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return;
    Mask m = {.w = w, .h = h, .a = xcalloc((size_t)w * (size_t)h, 1)};
    path_fill_mask(p, m.a, w, h, k, k, ox - (float)bx, oy - (float)by, false);
    blit_mask(c, &m, bx, by, col);
    free(m.a);
}

/* ---- mask cache: glyphs and icons, keyed by a 64-bit id ------------------------------------------ */
static struct { u64 key; Mask m; } *mc;
static u32 mc_cap, mc_n;

Mask *mask_find(u64 key) {
    if (!mc_cap) return NULL;
    u64 h = key * 0x9E3779B97F4A7C15ull;
    for (u32 i = (u32)(h >> 32) & (mc_cap - 1);; i = (i + 1) & (mc_cap - 1)) {
        if (!mc[i].key) return NULL;
        if (mc[i].key == key) return &mc[i].m;
    }
}
Mask *mask_insert(u64 key, Mask m) {
    if (mc_n >= 6000) {                       /* simple and rare: throw everything away and start over */
        for (u32 i = 0; i < mc_cap; i++) free(mc[i].m.a);
        memset(mc, 0, mc_cap * sizeof *mc);
        mc_n = 0;
    }
    if (!mc_cap) { mc_cap = 16384; mc = xcalloc(mc_cap, sizeof *mc); }
    u64 h = key * 0x9E3779B97F4A7C15ull;
    u32 i = (u32)(h >> 32) & (mc_cap - 1);
    while (mc[i].key) i = (i + 1) & (mc_cap - 1);
    mc[i].key = key; mc[i].m = m; mc_n++;
    return &mc[i].m;
}
void blit_mask(Canvas *c, const Mask *m, int x, int y, Color col) {
    int x0 = MAX(x, c->cx0), x1 = MIN(x + m->w, c->cx1), y0 = MAX(y, c->cy0), y1 = MIN(y + m->h, c->cy1);
    u32 a = a256(COL_A(col));
    for (int j = y0; j < y1; j++) {
        const u8 *src = m->a + (size_t)(j - y) * (size_t)m->w;
        u32 *row = c->px + (size_t)j * (size_t)c->w;
        for (int i = x0; i < x1; i++) {
            u32 v = src[i - x];
            if (v) row[i] = blend(row[i], col, a256(v) * a >> 8);
        }
    }
}
void draw_icon(Canvas *c, const char *svg, float x, float y, float size, Color col) {
    int px = (int)ceilf(size * c->s);
    if (px <= 0 || px > 512) return;
    u64 key = (u64)(uintptr_t)svg << 12 ^ (u64)px ^ 1ull << 63;
    Mask *m = mask_find(key);
    if (!m) {
        Path p = {0};
        path_svg(&p, svg);
        Mask n = {.w = px, .h = px, .a = xcalloc((size_t)px * (size_t)px, 1)};
        path_stroke_mask(&p, n.a, px, px, (float)px / 24.f, 0, 0, size >= 28 ? 1.6f : 1.9f);
        path_free(&p);
        m = mask_insert(key, n);
    }
    blit_mask(c, m, (int)roundf(c->ox + x * c->s), (int)roundf(c->oy + y * c->s), col);
}

/* ---- images: box filter when shrinking, bilinear when enlarging ------------------------------------- */
static void sample(const Image *im, float u0, float v0, float u1, float v1, float out[4]) {
    float r = 0, g = 0, b = 0, a = 0, n = 0;
    int x0 = CLAMP((int)u0, 0, im->w - 1), x1 = CLAMP((int)ceilf(u1), x0 + 1, im->w);
    int y0 = CLAMP((int)v0, 0, im->h - 1), y1 = CLAMP((int)ceilf(v1), y0 + 1, im->h);
    if (x1 - x0 <= 2 && y1 - y0 <= 2) {
        float u = CLAMP((u0 + u1) * .5f - .5f, 0.f, (float)im->w - 1.001f), v = CLAMP((v0 + v1) * .5f - .5f, 0.f, (float)im->h - 1.001f);
        u = MAX(u, 0); v = MAX(v, 0);
        int x = (int)u, y = (int)v, xr = MIN(x + 1, im->w - 1), yb = MIN(y + 1, im->h - 1);
        float fx = u - (float)x, fy = v - (float)y;
        const u32 px[4] = {im->px[y * im->w + x], im->px[y * im->w + xr], im->px[yb * im->w + x], im->px[yb * im->w + xr]};
        const float wt[4] = {(1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy};
        for (int i = 0; i < 4; i++) { float q = wt[i] * COL_A(px[i]); a += q; r += q * COL_R(px[i]); g += q * COL_G(px[i]); b += q * COL_B(px[i]); }
        n = 1;
    } else {
        int sx = MAX(1, (x1 - x0) / 8), sy = MAX(1, (y1 - y0) / 8);
        for (int y = y0; y < y1; y += sy) for (int x = x0; x < x1; x += sx) {
            u32 p = im->px[y * im->w + x];
            float q = COL_A(p);
            a += q; r += q * COL_R(p); g += q * COL_G(p); b += q * COL_B(p); n++;
        }
    }
    out[3] = a / n;
    out[0] = a > 0 ? r / a : 0; out[1] = a > 0 ? g / a : 0; out[2] = a > 0 ? b / a : 0;
}
void draw_image(Canvas *c, const Image *im, Rect dst, float radius) {
    if (!im->px || im->w <= 0 || im->h <= 0) return;
    IBox b = snap(c, dst);
    float w = (float)(b.x1 - b.x0), h = (float)(b.y1 - b.y0), su = (float)im->w / w, sv = (float)im->h / h, rad = MIN(radius * c->s, MIN(w, h) * .5f);
    for (int y = MAX(b.y0, c->cy0); y < MIN(b.y1, c->cy1); y++)
        for (int x = MAX(b.x0, c->cx0); x < MIN(b.x1, c->cx1); x++) {
            float o[4], u = (float)(x - b.x0) * su, v = (float)(y - b.y0) * sv;
            sample(im, u, v, u + su, v + sv, o);
            if (rad > 0) o[3] *= round_cov((float)x + .5f, (float)y + .5f, (float)b.x0 + w * .5f, (float)b.y0 + h * .5f, w * .5f, h * .5f, rad);
            u32 *p = c->px + (size_t)y * (size_t)c->w + x;
            *p = blend(*p, (u32)(o[0] + .5f) << 16 | (u32)(o[1] + .5f) << 8 | (u32)(o[2] + .5f), a256((u32)(o[3] + .5f)));
        }
}
Rect fit_rect(Rect box, float w, float h) {
    if (w <= 0 || h <= 0) return box;
    float k = MIN(box.w / w, box.h / h);
    return (Rect){box.x + (box.w - w * k) * .5f, box.y + (box.h - h * k) * .5f, w * k, h * k};
}
