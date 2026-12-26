/* ============================================================================
 * gfx.h - software renderer: anti-aliased shapes, vector paths, text and images.
 *
 * CTapJ draws every pixel itself. There is no GPU, Cairo or FreeType underneath:
 * the same few hundred lines give identical output on every Linux machine.
 *
 * Coordinates are "logical pixels" (floats). The canvas carries a transform
 * (offset + scale), so UI code never thinks about HiDPI and the designer can zoom
 * a preview by pushing one transform. Edges are snapped to device pixels, which
 * keeps hairlines crisp at any scale.
 *
 * Colours are 0xAARRGGBB with straight (non-premultiplied) alpha.
 * ========================================================================== */
#ifndef CTAPJ_GFX_H
#define CTAPJ_GFX_H
#include "base.h"

typedef u32 Color;
typedef struct { float x, y, w, h; } Rect;

#define RGB(hex)  (0xFF000000u | (u32)(hex))
#define COL_A(c)  ((c) >> 24)
#define COL_R(c)  ((c) >> 16 & 255)
#define COL_G(c)  ((c) >> 8 & 255)
#define COL_B(c)  ((c) & 255)
Color col_alpha(Color c, float a);             /* multiply alpha by a (0..1) */
Color col_mix(Color a, Color b, float t);      /* linear blend, t = 0 gives a */
float col_luma(Color c);                       /* perceived brightness, 0..1 */
Color col_on(Color bg);                        /* readable text colour on top of bg */
float col_contrast(Color a, Color b);          /* WCAG contrast ratio, 1..21 */
void  col_to_hsv(Color c, float *h, float *s, float *v);
Color col_from_hsv(float h, float s, float v);
bool  col_parse(const char *hex, Color *out);  /* "#RGB" or "#RRGGBB" */

/* ---- rectangles: the layout vocabulary of the UI (slice pieces off a rect) ---- */
Rect rect(float x, float y, float w, float h);
Rect rect_inset(Rect r, float dx, float dy);
Rect rect_and(Rect a, Rect b);
bool rect_has(Rect r, float x, float y);
Rect cut_left(Rect *r, float w);
Rect cut_right(Rect *r, float w);
Rect cut_top(Rect *r, float h);
Rect cut_bottom(Rect *r, float h);

/* ---- canvas ------------------------------------------------------------------- */
typedef struct {
    u32 *px;                    /* 0x00RRGGBB, stride == w */
    int  w, h;
    int  cx0, cy0, cx1, cy1;    /* clip rectangle in device pixels */
    float ox, oy, s;            /* device = o + logical * s */
    struct { int x0, y0, x1, y1; } clips[32]; int nclip;
    struct { float ox, oy, s; } xfs[16];      int nxf;
} Canvas;

void canvas_begin(Canvas *c, u32 *px, int w, int h, float scale);
void clip_push(Canvas *c, Rect r);
void clip_pop(Canvas *c);
bool clip_visible(const Canvas *c, Rect r);
void xf_push(Canvas *c, float ox, float oy, float s);   /* composes with the current transform */
void xf_pop(Canvas *c);

void fill_rect(Canvas *c, Rect r, Color col);
void fill_round(Canvas *c, Rect r, float radius, Color col);
void fill_round_grad(Canvas *c, Rect r, float radius, Color top, Color bottom);
void stroke_round(Canvas *c, Rect r, float radius, float width, Color col);  /* drawn inside r */
void draw_shadow(Canvas *c, Rect r, float radius, float blur, float dy, Color col);
void draw_line(Canvas *c, float x0, float y0, float x1, float y1, float width, Color col);
void fill_circle(Canvas *c, float x, float y, float r, Color col);
void draw_dashed(Canvas *c, Rect r, float width, Color col);

/* ---- vector paths --------------------------------------------------------------- */
typedef struct { float x, y; bool move; } PathPt;
typedef struct { PathPt *p; int n, cap; float cx, cy, sx, sy; } Path;
void path_reset(Path *p);
void path_free(Path *p);
void path_move(Path *p, float x, float y);
void path_line(Path *p, float x, float y);
void path_quad(Path *p, float x1, float y1, float x, float y);
void path_cubic(Path *p, float x1, float y1, float x2, float y2, float x, float y);
void path_arc(Path *p, float rx, float ry, float rot, bool large, bool sweep, float x, float y);
void path_close(Path *p);
void path_svg(Path *p, const char *d);                   /* the SVG "d" mini-language */
/* Coverage of a filled path into an 8-bit mask, non-zero or even-odd winding. */
void path_fill_mask(const Path *p, u8 *mask, int w, int h, float sx, float sy, float ox, float oy, bool evenodd);
void path_stroke_mask(const Path *p, u8 *mask, int w, int h, float s, float ox, float oy, float width);
void fill_path(Canvas *c, const Path *p, float x, float y, float s, Color col);

/* ---- icons: 24x24 stroke paths, cached per size ------------------------------------ */
void draw_icon(Canvas *c, const char *svg, float x, float y, float size, Color col);

/* ---- images ------------------------------------------------------------------------- */
typedef struct { u32 *px; int w, h; } Image;             /* 0xAARRGGBB */
void draw_image(Canvas *c, const Image *im, Rect dst, float radius);
Rect fit_rect(Rect box, float w, float h);               /* centred, keeps the aspect ratio */

/* ---- fonts and text -------------------------------------------------------------------- */
typedef struct Font Font;
Font *font_from_memory(const u8 *data, size_t n, bool owned);   /* TrueType outlines (.ttf/.ttc) */
void  font_free(Font *f);
bool  font_has(const Font *f, u32 cp);
void  font_set_fallback(Font *f);                         /* used for glyphs a font lacks */
/* Vertical metrics in logical pixels for a given size. */
float font_ascent(const Font *f, float size);
float font_height(const Font *f, float size);
float text_width(Canvas *c, Font *f, float size, const char *s, int n);          /* n < 0: strlen */
float draw_text(Canvas *c, Font *f, float size, float x, float baseline, const char *s, int n, Color col);
/* Single line inside r: align 0 left, 1 centre, 2 right; vertically centred on x-height; ends with ... */
void  draw_label(Canvas *c, Font *f, float size, Rect r, const char *s, int align, Color col);
/* Word-wrapped text. Returns the used height; col == 0 only measures. */
float draw_wrapped(Canvas *c, Font *f, float size, float line_h, Rect r, const char *s, int align, Color col);
/* Outline access, used to export a generated logo. */
void  font_text_path(Font *f, const char *s, float size, float x, float y, Path *out);
/* Family / style names read from the font's name table. */
bool  font_names(const u8 *data, size_t n, int index, char family[64], int *weight, bool *italic);

#endif
