/* preview.c - draws the app being made and lets the user edit it by touch.
 *
 * Order of this file: text access, regions, drawing helpers, web blocks, desktop
 * windows, terminals, and finally the interaction that works on all of them. */
#include "preview.h"
#include "catalog.h"
#include "gen.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* ---- block items: "a|b|c" per line --------------------------------------------------------------- */
int item_count(const Block *b) { if (!b->items[0]) return 0; int n = 1; for (const char *p = b->items; *p; p++) n += *p == '\n'; return n; }
static const char *item_line(const Block *b, int line) { LineIter it = {b->items}; const char *l = ""; for (int i = 0; i <= line; i++) if (!(l = next_line(&it))) return ""; return l; }
const char *item_part(const Block *b, int line, int k) { return part(item_line(b, line), k); }
static void items_store(Block *b, const char **lines, int n) {
    Buf o = {0};
    for (int i = 0; i < n; i++) buf_printf(&o, "%s%s", i ? "\n" : "", lines[i]);
    STR_SET(b->items, o.p ? o.p : "");
    buf_free(&o);
}
static int items_load(const Block *b, const char **lines, int max) { int n = 0; LineIter it = {b->items}; for (const char *l; n < max && b->items[0] && (l = next_line(&it));) lines[n++] = l; return n; }
void item_set(Block *b, int line, int k, const char *text) {
    const char *lines[64];
    int n = items_load(b, lines, 64), parts = 1;
    if (line >= n) return;
    for (const char *p = lines[line]; *p; p++) parts += *p == '|';
    Buf o = {0};
    for (int i = 0; i < MAX(parts, k + 1); i++) {
        if (i) buf_putc(&o, '|');
        const char *s = i == k ? text : part(lines[line], i);
        for (; *s; s++) buf_putc(&o, i == k && *s == '|' ? '/' : *s == '\n' ? ' ' : *s);      /* the two separators cannot be part of a text */
    }
    lines[line] = tf("%s", o.p);
    buf_free(&o);
    items_store(b, lines, n);
}
void item_remove(Block *b, int line) { const char *l[64]; int n = items_load(b, l, 64); if (line >= n) return; memmove(l + line, l + line + 1, sizeof l[0] * (size_t)(n - line - 1)); items_store(b, l, n - 1); }
void item_move(Block *b, int line, int dir) { const char *l[64]; int n = items_load(b, l, 64), to = line + dir; if (line < 0 || line >= n || to < 0 || to >= n) return; const char *t = l[line]; l[line] = l[to]; l[to] = t; items_store(b, l, n); }

static const char *ref_get(Project *p, TextRef t) {
    Block *b = t.block ? block_find(p, t.block) : NULL;
    switch (t.field) {
    case FD_TITLE: return b ? b->title : ""; case FD_TEXT: case FD_PLACEHOLDER: return b ? b->text : ""; case FD_BUTTON: return b ? b->button : "";
    case FD_ITEM: return b ? item_part(b, t.line, t.part) : ""; case FD_APP_NAME: return p->name; case FD_TAGLINE: return p->tagline;
    case FD_PAGE: return t.line < p->npages ? p->pages[t.line].title : ""; default: return "";
    }
}
static void ref_set(Project *p, TextRef t, const char *s) {
    Block *b = t.block ? block_find(p, t.block) : NULL;
    switch (t.field) {
    case FD_TITLE: if (b) STR_SET(b->title, s); break; case FD_TEXT: case FD_PLACEHOLDER: if (b) STR_SET(b->text, s); break; case FD_BUTTON: if (b) STR_SET(b->button, s); break;
    case FD_ITEM: if (b) item_set(b, t.line, t.part, s); break;
    case FD_APP_NAME: if (*s) STR_SET(p->name, s); break; case FD_TAGLINE: STR_SET(p->tagline, s); break;
    case FD_PAGE: if (t.line < p->npages && *s && !str_eq(p->pages[t.line].title, s)) { STR_SET(p->pages[t.line].title, s); page_readdress(p, t.line); } break; default: break;
    }
}
static bool ref_eq(TextRef a, TextRef b) { return a.block == b.block && a.field == b.field && a.line == b.line && a.part == b.part; }

/* ---- regions: rectangles registered while drawing, in window coordinates --------------------------- */
typedef struct { Rect r; TextRef t; bool multi, left; } Region;
static Region regions[512]; static int nregions;
typedef struct { Rect r; u32 id; } Area;
static Area areas[512]; static int nareas;
static bool measuring;                                   /* first pass over a block: sizes only */

static Rect to_window(Rect r) { const Canvas *c = ui.cv; float s0 = c->nxf ? c->xfs[0].s : c->s; return rect((c->ox + r.x * c->s) / s0, (c->oy + r.y * c->s) / s0, r.w * c->s / s0, r.h * c->s / s0); }
static void region(Rect r, TextRef t, bool multi) { if (!measuring && nregions < COUNT(regions)) regions[nregions++] = (Region){to_window(r), t, multi, false}; }
static void area(Rect r, u32 id) { if (nareas < COUNT(areas)) areas[nareas++] = (Area){to_window(r), id}; }

/* ---- drawing helpers ------------------------------------------------------------------------------------ */
typedef struct { Project *p; Preview *v; Canvas *c; Font *head, *body; Color fg, muted, bg, line, surface; float vw; } Look;
static Look K;

/* Wrapped text that is also an editable region. Returns its height. */
static float text(Font *f, float size, float lh, Rect r, const char *s, int align, Color col, TextRef t) {
    const char *show = *s ? s : t.field && K.v->editable ? "Double-click to write" : "";
    float h = MAX(draw_wrapped(K.c, f, size, size * lh, r, show, align, measuring ? 0 : *s ? col : col_alpha(col, .4f)), size * lh);
    if (t.field) { region(rect(r.x, r.y, r.w, h), t, t.field == FD_TEXT); if (!measuring && nregions) regions[nregions - 1].left = align == 0; }
    return h;
}
static TextRef ref(const Block *b, FieldId f) { return (TextRef){b->id, f, 0, 0}; }
static TextRef iref(const Block *b, int line, int part) { return (TextRef){b->id, FD_ITEM, line, part}; }
static float button_at(float x, float y, const char *label, Color bg, Color fg, bool outline, TextRef t) {
    float w = text_width(K.c, F_SEMI, 16, label, -1) + 45, h = 45;
    if (!measuring) {
        if (outline) stroke_round(K.c, rect(x, y, w, h), (float)K.p->radius, 1.2f, K.line); else fill_round(K.c, rect(x, y, w, h), (float)K.p->radius, bg);
        draw_label(K.c, F_SEMI, 16, rect(x, y, w, h), label, 1, fg);
        if (t.field) region(rect(x, y, w, h), t, false);
    }
    return w;
}
static float field_box(Rect r, const char *label, const char *hint, float h) {
    if (!measuring) {
        draw_label(K.c, F_SEMI, 17, rect(r.x, r.y, r.w, 27), label, 0, K.fg);
        Rect b = rect(r.x, r.y + 33, r.w, h);
        fill_round(K.c, b, (float)K.p->radius * .75f, K.p->bg); stroke_round(K.c, b, (float)K.p->radius * .75f, 1.2f, K.line);
        if (*hint) draw_label(K.c, K.body, 16, rect(b.x + 14, b.y, b.w - 28, MIN(h, 48)), hint, 0, K.muted);
    }
    return 33 + h + 18;
}
static float check_box(Rect r, const char *label) {
    if (!measuring) { stroke_round(K.c, rect(r.x, r.y + 5, 18, 18), 4, 1.4f, K.muted); draw_label(K.c, F_SEMI, 17, rect(r.x + 28, r.y, r.w - 28, 28), label, 0, K.fg); }
    return 46;
}
static void picture(Rect r, const char *name, float radius) {
    if (measuring) return;
    Asset *a = asset_find(K.p, name);
    if (a) { draw_image(K.c, &a->img, fit_rect(r, (float)a->img.w, (float)a->img.h), radius); return; }
    fill_round(K.c, r, radius, K.surface); draw_dashed(K.c, r, 1.5f, K.muted);
    draw_icon(K.c, IC_IMAGE, r.x + r.w * .5f - 20, r.y + r.h * .5f - 34, 40, K.muted);
    draw_label(K.c, K.body, 16, rect(r.x, r.y + r.h * .5f + 12, r.w, 24), K.v->editable ? "Double-click to choose a picture" : "Picture", 1, K.muted);
}
/* The logo is rendered once per look and reused until the brand changes. */
static void logo(Rect r) {
    static Image im; static u32 key; static int size;
    const Project *p = K.p;
    u32 k = hash_str(p->name, hash_str(p->logo, hash_str(p->font_head, p->primary ^ p->accent * 3)));
    int want = (int)MIN(256.f, MAX(32.f, r.w * K.c->s));
    if (k != key || want != size) { free(im.px); im = gen_logo(K.p, want); key = k; size = want; }
    draw_image(K.c, &im, r, MIN(8.f, r.w * .2f));
}
static const char *human(const char *s) { char *o = (char *)(uintptr_t)tf("%s", s); for (char *q = o; *q; q++) if (*q == '_') *q = ' '; if (*o >= 'a' && *o <= 'z') *o = (char)(*o - 32); return o; }

/* ---- web pages: numbers follow templates/web/style.css ------------------------------------------------------ */
static int grid_cols(float w, float gap, int n) { int c = (int)((w + gap) / (230 + gap)); return CLAMP(c, 1, MAX(n, 1)); }

/* Draws (or, while measuring, only sizes) one block. Returns its height. */
static float web_block(Block *b, float y) {
    Project *p = K.p;
    float vw = K.vw, pad = b->type == B_HERO ? CLAMP(vw * .11f, 64, 128) : b->type == B_CTA ? CLAMP(vw * .07f, 48, 72) : CLAMP(vw * .08f, 48, 88);
    float w = MIN(1120, vw - 48), x = (vw - w) * .5f, y0 = y;
    float h1 = CLAMP(vw * .05f, 35.2f, 60), h2 = CLAMP(vw * .03f, 25.6f, 36);
    bool brand = b->tone == 2, center = b->align == 1;
    Color fg = brand ? col_on(p->primary) : p->fg, muted = brand ? fg : brand_muted(p), btn = brand ? p->accent : p->primary;
    int al = center ? 1 : 0;
    K.fg = fg; K.muted = muted;
    y += pad;
    #define NARROW(m) do { float nw = MIN(w, (m)); x += (w - nw) * .5f; w = nw; } while (0)
    #define H2(rx, rw) (y += text(K.head, h2, 1.15f, rect(rx, y, rw, 0), b->title, al, fg, ref(b, FD_TITLE)) + h2 * .6f)
    int n = item_count(b);
    switch (b->type) {
    case B_HERO: {
        bool split = b->items[0] && vw > 760;
        float tw = split ? (w - 48) * .55f : w, ch = text_width(K.c, K.head, h1, "0", 1), hw = MIN(tw, ch * 17), lw = MIN(tw, text_width(K.c, K.body, 19.2f, "0", 1) * 56), yt = y;
        float block_h = 0;
        for (int pass = split && !measuring ? 0 : 1; pass < 2; pass++) {              /* the text is centred against the picture */
            bool keep = measuring; if (!pass) measuring = true;
            y = yt; if (pass && split && !keep) y += MAX(0, (300 - block_h) * .5f);
            float ox = center ? x + (tw - hw) * .5f : x, lx = center ? x + (tw - lw) * .5f : x, s = y;
            y += text(K.head, h1, 1.15f, rect(ox, y, hw, 0), b->title, al, fg, ref(b, FD_TITLE)) + h1 * .6f;
            if (b->text[0]) y += text(K.body, 19.2f, 1.6f, rect(lx, y, lw, 0), b->text, al, muted, ref(b, FD_TEXT)) + 34;
            if (b->button[0]) { float bw = text_width(K.c, F_SEMI, 16, b->button, -1) + 45; button_at(center ? x + (tw - bw) * .5f : x, y, b->button, btn, col_on(btn), false, ref(b, FD_BUTTON)); y += 45; }
            block_h = y - s; measuring = keep;
        }
        if (b->items[0]) { Rect pr = split ? rect(x + tw + 48, yt, w - tw - 48, MAX(300, block_h)) : rect(x, y + 32, w, w * .6f); picture(pr, b->items, (float)p->radius); y = split ? yt + MAX(300, block_h) : y + 32 + w * .6f; }
        break; }
    case B_FEATURES: {
        H2(x, w);
        int c = grid_cols(w, 40, n); float cw = (w - 40 * (float)(c - 1)) / (float)c, row = 0;
        for (int i = 0; i < n; i++) {
            if (i && i % c == 0) { y += row + 40; row = 0; }
            float cx = x + (float)(i % c) * (cw + 40), cy = y;
            if (!measuring) fill_rect(K.c, rect(cx, cy, cw, 3), brand ? fg : p->primary);
            cy += 21; cy += text(K.head, 18.4f, 1.15f, rect(cx, cy, cw, 0), item_part(b, i, 0), al, fg, iref(b, i, 0)) + 11;
            cy += text(K.body, 17, 1.6f, rect(cx, cy, cw, 0), item_part(b, i, 1), al, muted, iref(b, i, 1));
            row = MAX(row, cy - y);
        }
        y += row; break; }
    case B_TEXT: NARROW(720); H2(x, w); y += text(K.body, 17, 1.6f, rect(x, y, w, 0), b->text, al, fg, ref(b, FD_TEXT)) + 17; break;
    case B_IMAGE: {
        Asset *a = asset_find(p, b->items);
        float iw = a ? MIN(w, (float)a->img.w) : b->items[0] ? w : MIN(w, 640), ih = a ? iw * (float)a->img.h / (float)a->img.w : 300;
        picture(rect(x + (w - iw) * .5f, y, iw, ih), b->items, (float)p->radius);
        y += ih;
        if (b->title[0]) { y += 13; y += text(K.body, 16, 1.6f, rect(x, y, w, 0), b->title, 1, muted, ref(b, FD_TITLE)); }
        break; }
    case B_STATS: {
        int c = grid_cols(w, 40, n); float cw = (w - 40 * (float)(c - 1)) / (float)c, row = 0;
        for (int i = 0; i < n; i++) {
            if (i && i % c == 0) { y += row + 40; row = 0; }
            float cx = x + (float)(i % c) * (cw + 40), cy = y;
            cy += text(K.head, 48, 1.1f, rect(cx, cy, cw, 0), item_part(b, i, 0), 1, brand ? fg : p->primary, iref(b, i, 0));
            cy += text(K.body, 17, 1.6f, rect(cx, cy, cw, 0), item_part(b, i, 1), 1, muted, iref(b, i, 1));
            row = MAX(row, cy - y);
        }
        y += row; break; }
    case B_PRICING: {
        H2(x, w);
        int c = grid_cols(w, 20, n); float cw = (w - 20 * (float)(c - 1)) / (float)c, row = 0;
        bool was = measuring; Color card_fg = p->fg, card_muted = brand_muted(p);
        for (int s = 0; s < n; s += c) {
            float tall = 0;
            for (int pass = was ? 1 : 0; pass < 2; pass++) {
                measuring = was || !pass;
                for (int i = s; i < MIN(n, s + c); i++) {
                    float cx = x + (float)(i - s) * (cw + 20), cy = y + 28, in = cw - 56;
                    if (!measuring) { fill_round(K.c, rect(cx, y, cw, tall), (float)p->radius, p->bg); stroke_round(K.c, rect(cx, y, cw, tall), (float)p->radius, 1.2f, K.line); }
                    cx += 28;
                    cy += text(K.head, 18.4f, 1.15f, rect(cx, cy, in, 0), item_part(b, i, 0), al, card_fg, iref(b, i, 0)) + 17;
                    cy += text(K.head, 38.4f, 1.2f, rect(cx, cy, in, 0), item_part(b, i, 1), al, card_fg, iref(b, i, 1)) + 6;
                    cy += text(K.body, 17, 1.6f, rect(cx, cy, in, 0), item_part(b, i, 2), al, card_muted, iref(b, i, 2)) + 25;
                    float bw = text_width(K.c, F_SEMI, 16, b->button, -1) + 45;
                    button_at(center ? cx + (in - bw) * .5f : cx, cy, b->button, 0, card_fg, true, ref(b, FD_BUTTON));
                    tall = MAX(tall, cy + 45 + 28 - y);
                }
            }
            measuring = was; row = tall; y += row + (s + c < n ? 20 : 0);
        }
        break; }
    case B_QUOTE: { NARROW(720); float q = CLAMP(vw * .03f, 22.4f, 32); y += text(K.head, q, 1.35f, rect(x, y, w, 0), b->text, 1, fg, ref(b, FD_TEXT)) + 17; y += text(K.body, 17, 1.6f, rect(x, y, w, 0), b->title, 1, muted, ref(b, FD_TITLE)); break; }
    case B_FAQ:
        NARROW(720); H2(x, w);
        for (int i = 0; i < n; i++) {
            if (!measuring) { fill_rect(K.c, rect(x, y, w, 1), K.line); draw_icon(K.c, i ? IC_CHEV_R : IC_CHEV_D, x - 2, y + 19, 18, muted); }
            y += 16; y += text(F_SEMI, 17, 1.6f, rect(x + 22, y, w - 22, 0), item_part(b, i, 0), 0, fg, iref(b, i, 0));
            if (i == 0 || K.v->sel == b->id) { y += 12; y += text(K.body, 17, 1.6f, rect(x, y, w, 0), item_part(b, i, 1), 0, muted, iref(b, i, 1)); }     /* answers open while selected */
            y += 16;
        }
        break;
    case B_CTA: {
        H2(x, w); y += text(K.body, 17, 1.6f, rect(x, y, w, 0), b->text, al, fg, ref(b, FD_TEXT)) + 17;
        float bw = text_width(K.c, F_SEMI, 16, b->button, -1) + 45; button_at(center ? x + (w - bw) * .5f : x, y, b->button, btn, col_on(btn), false, ref(b, FD_BUTTON)); y += 45; break; }
    case B_LIST: {
        const Collection *cl = coll_find(p, b->bind);
        float sw = vw > 760 ? 260 : 0, top = y;
        y += MAX(text(K.head, h2, 1.15f, rect(x, y + 8, w - sw, 0), b->title, 0, fg, ref(b, FD_TITLE)) + 8, 50) + 24;
        if (!measuring && sw > 0) { Rect s = rect(x + w - sw, top, sw, 50); stroke_round(K.c, s, (float)p->radius * .75f, 1.2f, K.line); draw_label(K.c, K.body, 17, rect_inset(s, 14, 0), "Search", 0, muted); }
        if (b->text[0]) y += text(K.body, 19.2f, 1.6f, rect(x, y, MIN(w, 620), 0), b->text, 0, muted, ref(b, FD_TEXT)) + 30;
        static const char *const nth[] = {"First", "Second", "Third"};
        for (int i = 0; i < 3; i++, y += 108) if (!measuring) {                         /* sample rows, named after the fields */
            fill_rect(K.c, rect(x, y, w, 1), K.line);
            draw_label(K.c, K.head, 18.4f, rect(x, y + 20, w, 24), tf("%s %s", nth[i], cl && cl->nf ? human(cl->f[0].name) : "record"), 0, fg);
            Buf s = {0}; if (cl) for (int k = 1; k < MIN(cl->nf, 4); k++) buf_printf(&s, "%s%s", k > 1 ? "  ·  " : "", human(cl->f[k].name));
            draw_label(K.c, K.body, 17, rect(x, y + 45, w, 26), s.p ? s.p : "", 0, muted); buf_free(&s);
            draw_label(K.c, K.body, 15, rect(x, y + 72, w, 22), "Name, date", 0, muted);
        }
        break; }
    case B_FORM: {
        NARROW(720); H2(x, w);
        if (b->text[0]) y += text(K.body, 17, 1.6f, rect(x, y, w, 0), b->text, 0, fg, ref(b, FD_TEXT)) + 17;
        const Collection *cl = coll_find(p, b->bind);
        for (int k = 0; cl && k < cl->nf; k++) y += cl->f[k].type == FT_BOOL ? check_box(rect(x, y, w, 0), human(cl->f[k].name)) : field_box(rect(x, y, w, 0), human(cl->f[k].name), "", cl->f[k].type == FT_LONG ? 150 : 50);
        button_at(x, y, b->button, btn, col_on(btn), false, ref(b, FD_BUTTON)); y += 45; break; }
    case B_AUTH: {
        NARROW(440); H2(x, w);
        bool up = str_eq(b->bind, "signup");
        if (b->text[0]) y += text(K.body, 17, 1.6f, rect(x, y, w, 0), b->text, 0, fg, ref(b, FD_TEXT)) + 17;
        if (up) y += field_box(rect(x, y, w, 0), "Name", "", 50);
        y += field_box(rect(x, y, w, 0), "Email", "", 50); y += field_box(rect(x, y, w, 0), "Password", "", 50);
        button_at(x, y, b->button, btn, col_on(btn), false, ref(b, FD_BUTTON)); y += 45 + 19;
        y += text(K.body, 16, 1.6f, rect(x, y, w, 0), up ? "Already registered? Log in" : "No account yet? Sign up", 0, muted, (TextRef){0}); break; }
    case B_TOOL: {
        NARROW(720); H2(x, w); y += text(K.body, 17, 1.6f, rect(x, y, w, 0), b->text, 0, fg, ref(b, FD_TEXT)) + 17;
        int a = ability_index(b->bind);
        for (int k = 0; a >= 0 && k < COUNT(ABILITIES[a].params) && ABILITIES[a].params[k]; k++) {
            const char *q = ABILITIES[a].params[k], *ty = part(q, 2);
            y += str_eq(ty, "yesno") ? check_box(rect(x, y, w, 0), part(q, 1)) : field_box(rect(x, y, w, 0), part(q, 1), str_eq(ty, "long") ? "" : part(q, 3), str_eq(ty, "long") ? 165 : 50);
        }
        button_at(x, y, b->button, btn, col_on(btn), false, ref(b, FD_BUTTON)); y += 45; break; }
    case B_HTML: {
        float h = draw_wrapped(K.c, F_CODE, 15, 23, rect(x + 20, y, w - 40, 0), b->text, 0, 0) + 36;
        if (!measuring) { fill_round(K.c, rect(x, y, w, h), (float)p->radius, K.surface); draw_dashed(K.c, rect(x, y, w, h), 1.2f, K.line); }
        text(F_CODE, 15, 23 / 15.f, rect(x + 20, y + 18, w - 40, 0), b->text, 0, muted, ref(b, FD_TEXT)); y += h; break; }
    default: break;
    }
    #undef H2
    #undef NARROW
    return y + pad - y0;
}
static float web_header(float vw) {
    Project *p = K.p;
    float w = MIN(1120, vw - 48), x = (vw - w) * .5f;
    fill_rect(K.c, rect(0, 0, vw, 68), p->bg); fill_rect(K.c, rect(0, 68, vw, 1), K.line);
    logo(rect(x, 17, 34, 34));
    float nw = MIN(text_width(K.c, K.head, 17.6f, p->name, -1) + 2, w * .5f);
    draw_label(K.c, K.head, 17.6f, rect(x + 44, 0, nw, 68), p->name, 0, p->fg);
    region(rect(x + 44, 18, nw, 32), (TextRef){0, FD_APP_NAME, 0, 0}, false);
    if (vw <= 760) { fill_rect(K.c, rect(x + w - 34, 30, 22, 2), p->fg); fill_rect(K.c, rect(x + w - 34, 38, 22, 2), p->fg); return 69; }
    float rx = x + w;
    if (uses_auth(p)) { float tw = text_width(K.c, K.body, 17, "Log in", -1); rx -= tw; draw_label(K.c, K.body, 17, rect(rx, 0, tw + 2, 68), "Log in", 0, K.muted); rx -= 24; }
    for (int i = p->npages; i-- > 0;) if (p->pages[i].nav) {
        float tw = text_width(K.c, K.body, 17, p->pages[i].title, -1);
        rx -= tw;
        if (rx < x + 60 + nw) break;
        bool on = i == K.v->page;
        draw_label(K.c, K.body, 17, rect(rx, 0, tw + 2, 68), p->pages[i].title, 0, on ? p->fg : K.muted);
        if (on) fill_rect(K.c, rect(rx, 47, tw, 2), p->primary);
        region(rect(rx, 18, tw, 32), (TextRef){0, FD_PAGE, i, 0}, false);
        rx -= 24;
    }
    return 69;
}
static float web_page(Preview *v, float vw, float min_h) {
    Project *p = K.p;
    int idx[256], n = page_blocks(p, v->page, idx, 256);
    float y = web_header(vw), foot = 124;
    for (int i = 0; i < n; i++) {
        Block *b = &p->blocks[idx[i]];
        measuring = true; float h = web_block(b, y); measuring = false;
        Rect r = rect(0, y, vw, h);
        if (b->tone == 1) fill_rect(K.c, r, K.surface); else if (b->tone == 2) fill_rect(K.c, r, p->primary);
        if (clip_visible(K.c, r)) web_block(b, y);
        area(r, b->id);
        y += h;
    }
    if (!n) { draw_label(K.c, K.body, 20, rect(0, y + 60, vw, 40), "This page is empty", 1, K.muted); if (v->editable) draw_label(K.c, K.body, 17, rect(0, y + 96, vw, 30), "Drag a block here from the list on the left", 1, K.muted); y += 220; }
    y = MAX(y, min_h - foot);
    K.muted = brand_muted(p);
    float w = MIN(1120, vw - 48), x = (vw - w) * .5f;
    fill_rect(K.c, rect(0, y, vw, 1), K.line);
    draw_label(K.c, F_SEMI, 16, rect(x, y + 40, w * .6f, 24), p->name, 0, p->fg);
    draw_label(K.c, K.body, 16, rect(x, y + 65, w * .6f, 24), p->tagline, 0, K.muted);
    region(rect(x, y + 65, MIN(w * .6f, text_width(K.c, K.body, 16, p->tagline, -1)), 24), (TextRef){0, FD_TAGLINE, 0, 0}, false);
    draw_label(K.c, K.body, 16, rect(x + w * .5f, y + 40, w * .5f, 24), tf("© %s", p->author[0] ? p->author : p->name), 2, K.muted);
    return y + foot;
}

/* ---- desktop windows -------------------------------------------------------------------------------------------- */
static void widget(Block *b, float ox, float oy) {
    Project *p = K.p;
    Rect r = rect(ox + b->x, oy + b->y, b->w, b->h);
    float rad = MIN((float)p->radius, 10);
    Color tint = K.surface;
    switch (b->type) {
    case B_HEADING: draw_label(K.c, K.head, 21, r, b->title[0] ? b->title : "Heading", 0, p->fg); region(r, ref(b, FD_TITLE), false); break;
    case B_LABEL:   draw_label(K.c, K.body, 14.5f, r, b->title, 0, K.muted); region(r, ref(b, FD_TITLE), false); break;
    case B_PANEL:   fill_round(K.c, r, rad, tint); stroke_round(K.c, r, rad, 1, K.line); break;
    case B_LINE:    fill_rect(K.c, rect(r.x, r.y + r.h * .5f - .5f, r.w, 1), K.line); break;
    case B_PICTURE: logo(fit_rect(r, 1, 1)); break;
    case B_BUTTON: {
        bool main = b->tone == 2 || str_starts(b->bind, "run:");
        fill_round(K.c, r, rad, main ? p->primary : tint); if (!main) stroke_round(K.c, r, rad, 1, K.line);
        draw_label(K.c, F_SEMI, 14.5f, rect_inset(r, 6, 0), b->title, 1, main ? col_on(p->primary) : p->fg); region(r, ref(b, FD_TITLE), false); break; }
    case B_CHECK:
        fill_round(K.c, rect(r.x, r.y + (r.h - 16) * .5f, 16, 16), 4, tint); stroke_round(K.c, rect(r.x, r.y + (r.h - 16) * .5f, 16, 16), 4, 1.2f, K.muted);
        draw_label(K.c, K.body, 14.5f, rect(r.x + 24, r.y, r.w - 24, r.h), b->title, 0, p->fg); region(rect(r.x + 22, r.y, r.w - 22, r.h), ref(b, FD_TITLE), false); break;
    default:                                                            /* text field, text area, dropdown */
        fill_round(K.c, r, rad, tint); stroke_round(K.c, r, rad, 1, K.line);
        if (b->type == B_SELECT) { draw_icon(K.c, IC_CHEV_D, r.x + r.w - 26, r.y + (r.h - 16) * .5f, 16, K.muted); draw_label(K.c, K.body, 14.5f, rect(r.x + 10, r.y, r.w - 38, r.h), item_line(b, 0), 0, p->fg); }
        else if (b->type == B_INPUT) { draw_label(K.c, K.body, 14.5f, rect_inset(r, 10, 0), b->text, 0, p->fg); region(r, ref(b, FD_PLACEHOLDER), false); }
        else { clip_push(K.c, r); draw_wrapped(K.c, F_CODE, 13.5f, 20, rect(r.x + 10, r.y + 8, r.w - 20, 0), b->text, 0, p->fg); clip_pop(K.c); region(r, ref(b, FD_TEXT), true); }
    }
}
static Rect gui_content(const Project *p) { float sb = p->npages > 1 ? 200 : 0; return rect(sb, 36, (float)p->win_w - sb, (float)p->win_h); }
static void gui_window(Preview *v) {
    Project *p = K.p;
    float w = (float)p->win_w, h = (float)p->win_h + 36;
    draw_shadow(K.c, rect(0, 0, w, h), 10, 30, 10, col_alpha(RGB(0), T.shadow * 1.4f));
    fill_round(K.c, rect(0, 0, w, 60), 10, col_mix(K.surface, p->fg, .05f));
    fill_rect(K.c, rect(0, 36, w, h - 36), p->bg);
    logo(rect(10, 9, 18, 18));
    draw_label(K.c, F_MED, 14, rect(60, 0, w - 120, 36), p->name, 1, p->fg); region(rect(w * .5f - 110, 4, 220, 28), (TextRef){0, FD_APP_NAME, 0, 0}, false);
    for (int i = 0; i < 3; i++) draw_icon(K.c, i == 0 ? IC_X : i == 1 ? IC_WINDOW : IC_MINUS, w - 28 - (float)i * 30, 10, 16, K.muted);
    Rect ct = gui_content(p);
    if (ct.x > 0) {
        fill_rect(K.c, rect(0, 36, ct.x, h - 36), K.surface); fill_rect(K.c, rect(ct.x - 1, 36, 1, h - 36), K.line);
        draw_label(K.c, K.head, 17, rect(16, 48, ct.x - 24, 28), p->name, 0, p->fg);
        for (int i = 0; i < p->npages; i++) {
            Rect r = rect(0, 88 + (float)i * 36, ct.x, 36);
            if (i == v->page) fill_rect(K.c, r, p->primary);
            draw_label(K.c, K.body, 14.5f, rect_inset(r, 16, 0), p->pages[i].title, 0, i == v->page ? col_on(p->primary) : p->fg);
            region(r, (TextRef){0, FD_PAGE, i, 0}, false);
        }
    }
    clip_push(K.c, ct);
    int idx[256], n = page_blocks(p, v->page, idx, 256);
    for (int i = 0; i < n; i++) { Block *b = &p->blocks[idx[i]]; widget(b, ct.x, ct.y); area(rect(ct.x + b->x, ct.y + b->y, b->w, b->h), b->id); }
    if (v->dragging && v->drag == 1 && v->sel) { Block *b = block_find(p, v->sel); if (b) widget(b, ct.x, ct.y); }      /* the one in hand stays on top */
    clip_pop(K.c);
}

/* ---- terminals: one character is one cell of the code font ----------------------------------------------------------- */
enum { TW = 104 };
static const float CH = 22, FS = 15;
static float cell(void) { return text_width(K.c, F_CODE, FS, "M", 1); }
static void put(float x, float y, const char *s, Color c, bool bold) { draw_text(K.c, bold ? F_CODEB : F_CODE, FS, x, y + 16, s, -1, c); }
static float terminal_frame(const char *title, float h) {
    float w = cell() * TW + 32;
    draw_shadow(K.c, rect(0, 0, w, h), 10, 30, 10, col_alpha(RGB(0), T.shadow * 1.4f));
    fill_round(K.c, rect(0, 0, w, h), 10, RGB(0x12181B));
    fill_round(K.c, rect(0, 0, w, 34), 10, RGB(0x232C30)); fill_rect(K.c, rect(0, 24, w, 10), RGB(0x232C30));
    draw_label(K.c, F_MED, 13.5f, rect(0, 0, w, 34), title, 1, RGB(0xB9C6CA));
    return w;
}
#define TX RGB(0xDCE5E7)
#define TD RGB(0x87979C)
static float tui_screen(Preview *v) {
    Project *p = K.p;
    int idx[256], n = page_blocks(p, 0, idx, 256), rows = MAX(26, n + 5);
    float h = 34 + (float)rows * CH + 16, w = terminal_frame(p->name, h), cw = cell(), x = 16, y = 42;
    Color pick = col_contrast(p->accent, RGB(0x12181B)) > 3 ? p->accent : RGB(0xFFC42E);
    fill_rect(K.c, rect(0, y, w, CH), p->primary);
    float nw = text_width(K.c, F_CODE, FS, p->name, -1);
    put(x, y, p->name, col_on(p->primary), false); region(rect(x, y, nw, CH), (TextRef){0, FD_APP_NAME, 0, 0}, false);
    put(x + nw + cw * 2, y, p->tagline, col_on(p->primary), false); region(rect(x + nw + cw * 2, y, text_width(K.c, F_CODE, FS, p->tagline, -1), CH), (TextRef){0, FD_TAGLINE, 0, 0}, false);
    y += CH;
    Block *cur = v->sel ? block_find(p, v->sel) : NULL;
    if (!cur && n) cur = &p->blocks[idx[0]];
    for (int i = 0; i < n; i++) {
        Block *b = &p->blocks[idx[i]];
        Rect r = rect(x - 8, y + (float)i * CH, cw * 29 + 8, CH);
        put(x, r.y, tf("%s %.26s", b == cur ? ">" : " ", b->title), b == cur ? pick : TX, b == cur);
        area(r, b->id); region(rect(x + cw * 2, r.y, cw * 26, CH), ref(b, FD_TITLE), false);
    }
    for (int i = 0; i < rows - 3; i++) put(x + cw * 29, y + (float)i * CH, "|", RGB(0x3A474C), false);
    if (cur) {
        float dx = x + cw * 31, dy = y;
        put(dx, dy, cur->title, TX, true); dy += CH;
        put(dx, dy, cur->text, TD, false); region(rect(dx, dy, MAX(200, text_width(K.c, F_CODE, FS, cur->text, -1)), CH), ref(cur, FD_TEXT), false); dy += CH * 2;
        int m = item_count(cur);
        for (int i = 0; i < m; i++, dy += CH) { put(dx, dy, tf("%s:", item_part(cur, i, 1)), pick, false); put(dx + cw * (float)(strlen(item_part(cur, i, 1)) + 2), dy, item_part(cur, i, 3), TX, false); region(rect(dx, dy, cw * (float)(strlen(item_part(cur, i, 1)) + 1), CH), iref(cur, i, 1), false); }
        put(dx, dy + (m ? CH : 0), "Press Enter to start.", TX, false);
    }
    put(x, h - CH * 2 - 10, tf("%.*s", TW, "--------------------------------------------------------------------------------------------------------"), RGB(0x3A474C), false);
    put(x, h - CH - 10, "Up/Down choose   Enter run   Tab result   q quit", TD, false);
    return h;
}
static float cli_screen(Preview *v) {
    Project *p = K.p;
    int idx[256], n = page_blocks(p, 0, idx, 256);
    Block *cur = v->sel ? block_find(p, v->sel) : NULL;
    if (!cur && n) cur = &p->blocks[idx[0]];
    int rows = MAX(26, n + 9 + (cur ? item_count(cur) + 6 : 0));
    float h = 34 + (float)rows * CH + 16, cw = cell(), x = 16, y = 44;
    terminal_frame("Terminal", h);
    const char *exe = to_slug(p->name);
    put(x, y, "$", RGB(0x7FD1A5), true); put(x + cw * 2, y, tf("%s --help", exe), TX, false); y += CH;
    put(x, y, tf("%s %s", p->name, p->version), TX, true); region(rect(x, y, text_width(K.c, F_CODEB, FS, p->name, -1), CH), (TextRef){0, FD_APP_NAME, 0, 0}, false); y += CH;
    put(x, y, p->tagline, TX, false); region(rect(x, y, MAX(120, text_width(K.c, F_CODE, FS, p->tagline, -1)), CH), (TextRef){0, FD_TAGLINE, 0, 0}, false); y += CH * 2;
    put(x, y, tf("Usage: %s <command> [values] [--option value]", exe), TX, false); y += CH * 2;
    put(x, y, "Commands:", TX, true); y += CH;
    for (int i = 0; i < n; i++, y += CH) {
        Block *b = &p->blocks[idx[i]];
        put(x + cw * 2, y, tf("%.18s", b->name[0] ? b->name : to_slug(b->title)), b == cur ? RGB(0xFFD66B) : RGB(0x7FC8F8), b == cur);
        put(x + cw * 22, y, b->text, TX, false);
        area(rect(x - 8, y, cw * TW + 8, CH), b->id); region(rect(x + cw * 22, y, cw * 80, CH), ref(b, FD_TEXT), false);
    }
    if (cur) {
        y += CH; put(x, y, "$", RGB(0x7FD1A5), true); put(x + cw * 2, y, tf("%s %s --help", exe, cur->name[0] ? cur->name : to_slug(cur->title)), TX, false); y += CH;
        put(x, y, tf("%s: %s", cur->name[0] ? cur->name : to_slug(cur->title), cur->text), TX, false); y += CH * 2;
        int m = item_count(cur);
        if (m) { put(x, y, "Options:", TX, true); y += CH; }
        for (int i = 0; i < m; i++, y += CH) { put(x + cw * 2, y, tf("--%s", item_part(cur, i, 0)), RGB(0x7FC8F8), false); const char *d = item_part(cur, i, 3); put(x + cw * 22, y, item_part(cur, i, 1), TX, false); region(rect(x + cw * 22, y, cw * 20, CH), iref(cur, i, 1), false); if (*d) put(x + cw * 44, y, tf("default: %s", d), TD, false); }
    }
    return h;
}

/* ---- interaction ----------------------------------------------------------------------------------------------------------- */
void preview_init(Preview *v, bool editable) { *v = (Preview){.editable = editable, .add_type = -1, .gx = -1, .gy = -1}; }
bool preview_editing(const Preview *v) { return v->edit.field != FD_NONE; }
static void begin_edit(Preview *v, Project *p, const Region *g) {
    v->edit = g->t; v->edit_multi = g->multi; v->edit_new = true;
    STR_SET(v->buf, ref_get(p, g->t)); STR_SET(v->backup, v->buf);
}
/* The text box floating over the text being edited. It writes through on every key. */
static void inline_editor(Preview *v, Project *p, Rect view) {
    if (!v->edit.field) return;
    const Region *g = NULL; int gi = -1;
    for (int i = 0; i < nregions; i++) if (ref_eq(regions[i].t, v->edit)) { g = &regions[i]; gi = i; break; }
    if (!g) { v->edit.field = FD_NONE; return; }
    float tw = text_width(ui.cv, F_UI, 14.5f, v->buf, -1) + 70, w = CLAMP(v->edit_multi ? g->r.w + 22 : MIN(g->r.w + 22, tw), 240, MIN(620, view.w - 24)), h = v->edit_multi ? CLAMP(g->r.h + 18, 92, 220) : 36;
    Rect r = rect(CLAMP(g->left ? g->r.x - 11 : g->r.x + (g->r.w - w) * .5f, view.x + 8, view.x + view.w - w - 8), CLAMP(g->r.y + (g->r.h - h) * .5f, view.y + 8, view.y + view.h - h - 8), w, h);
    u32 id = ui_id("inline-edit");
    ui_layer_begin(1, r, false);
    draw_shadow(ui.cv, r, 8, 20, 6, col_alpha(RGB(0), .3f));
    fill_round(ui.cv, r, 8, T.raised);
    if (v->edit_new) { ui_focus_text(id, v->buf); v->edit_new = false; }
    bool done = !v->edit_multi && ui_key(K_ENTER, 0);
    done |= ui_key(K_ENTER, MOD_CTRL);
    int step = ui_key(K_TAB, 0) ? 1 : ui_key(K_TAB, MOD_SHIFT) ? -1 : 0;           /* Tab walks through every text on the page */
    if (ui_key(K_ESC, 0)) { ref_set(p, v->edit, v->backup); done = true; }
    else if (ui_text(r, id, v->buf, v->edit_multi ? 600 : 160, "Write something", v->edit_multi ? TF_MULTI : 0)) ref_set(p, v->edit, v->buf);
    if (ui.pressed && !rect_has(r, ui.mx, ui.my)) done = true;
    ui_layer_end();
    if (step && nregions > 1) { const Region *nx = &regions[(gi + step + nregions) % nregions]; if (nx->t.block) v->sel = nx->t.block; begin_edit(v, p, nx); ui.animating = true; return; }
    if (done) { v->edit.field = FD_NONE; if (ui.focus == id) ui.focus = 0; }
}
/* Snaps one edge to the 8 px grid or, preferably, to an edge or centre of another widget. */
static float snap(const Project *p, const Block *self, float v, float size, bool vertical, float *guide) {
    float best = 5, out = roundf(v / 4) * 4;
    *guide = -1;
    for (int i = -1; i < p->nblocks; i++) {
        const Block *b = i < 0 ? NULL : &p->blocks[i];
        if (b && (b == self || b->page != self->page || !IS_WIDGET(b->type))) continue;
        Rect ct = gui_content(p);
        float a = b ? (vertical ? b->y : b->x) : 28, s = b ? (vertical ? b->h : b->w) : (vertical ? ct.h : ct.w) - 56;
        const float target[3] = {a, a + s * .5f, a + s}, mine[3] = {0, size * .5f, size};
        for (int t = 0; t < 3; t++) for (int m = 0; m < 3; m++) if ((t == 1) == (m == 1) && fabsf(v + mine[m] - target[t]) < best) { best = fabsf(v + mine[m] - target[t]); out = target[t] - mine[m]; *guide = target[t]; }
    }
    return out;
}
static void block_menu(Preview *v, Project *p) {
    static const char *const web[] = {"Edit properties", "Duplicate", "Move up", "Move down", "Delete"}, *const gui[] = {"Edit properties", "Duplicate", "Send to back", "Bring to front", "Delete"};
    static u32 target; u32 id = ui_id("block-menu");
    if (ui.rpressed && v->sel) { target = v->sel; ui_menu_open(id, p->kind == KIND_GUI ? gui : web, 5); }
    int r = ui_menu_result(id);
    Block *b = r >= 0 ? block_find(p, target) : NULL;
    if (!b) return;
    int idx[256], n = page_blocks(p, b->page, idx, 256), at = 0, page = b->page;
    for (int i = 0; i < n; i++) if (p->blocks[idx[i]].id == target) at = i;
    if (r == 0) v->want_inspector = target;
    if (r == 1) { Block *d = block_duplicate(p, target); if (d) v->sel = d->id; }
    if (r == 2) block_move(p, target, page, p->kind == KIND_GUI ? 0 : MAX(0, at - 1));
    if (r == 3) block_move(p, target, page, p->kind == KIND_GUI ? n : at + 1);
    if (r == 4) { block_remove(p, target); v->sel = 0; }
}
static void handles(Rect r, Rect out[8]) {
    const float s = 9, x[3] = {r.x - s * .5f, r.x + r.w * .5f - s * .5f, r.x + r.w - s * .5f}, y[3] = {r.y - s * .5f, r.y + r.h * .5f - s * .5f, r.y + r.h - s * .5f};
    const int px[8] = {0, 1, 2, 2, 2, 1, 0, 0}, py[8] = {0, 0, 0, 1, 2, 2, 2, 1};
    for (int i = 0; i < 8; i++) out[i] = rect(x[px[i]], y[py[i]], s, s);
}
/* Where a dragged web block or command would land: index within the page plus the line to draw. */
static int drop_index(float my, float *line_y) {
    int at = 0;
    *line_y = nareas ? areas[0].r.y : 0;
    for (int i = 0; i < nareas; i++) if (my > areas[i].r.y + areas[i].r.h * .5f) { at = i + 1; *line_y = areas[i].r.y + areas[i].r.h; }
    return at;
}
static void toolbar(Preview *v, Project *p, Rect a, Rect view) {
    Block *b = block_find(p, v->sel);
    if (!b) return;
    float lw = text_width(ui.cv, F_MED, 13, BLOCKS[b->type].name, -1) + 22, w = lw + 4 * 30 + 6;
    Rect r = rect(CLAMP(a.x + a.w - w - 10, view.x + 8, view.x + view.w - w - 8), CLAMP(a.y + (a.h > 60 ? 10.f : -42.f), view.y + 8, view.y + view.h - 44), w, 34);
    ui_layer_begin(1, r, false);
    draw_shadow(ui.cv, r, 9, 14, 4, col_alpha(RGB(0), .28f)); fill_round(ui.cv, r, 9, T.raised); stroke_round(ui.cv, r, 9, 1, T.line2);
    draw_label(ui.cv, F_MED, 13, rect(r.x + 12, r.y, lw, r.h), BLOCKS[b->type].name, 0, T.text);
    int idx[256], n = page_blocks(p, b->page, idx, 256), at = 0, page = b->page; u32 id = b->id;
    for (int i = 0; i < n; i++) if (p->blocks[idx[i]].id == id) at = i;
    Rect q = rect(r.x + lw, r.y + 2, 30, 30);
    if (ui_icon_btn(q, IC_UP, "Move up", false) && at > 0) block_move(p, id, page, at - 1);
    q.x += 30;
    if (ui_icon_btn(q, IC_DOWN, "Move down", false) && at < n - 1) block_move(p, id, page, at + 1);
    q.x += 30;
    if (ui_icon_btn(q, IC_COPY, "Duplicate (Ctrl+D)", false)) { Block *d = block_duplicate(p, id); if (d) v->sel = d->id; }
    q.x += 30;
    if (ui_icon_btn(q, IC_TRASH, "Delete (Del)", false)) { block_remove(p, id); v->sel = 0; }
    ui_layer_end();
}
static void interact(Preview *v, Project *p, Rect view, float scale, Rect origin) {
    Canvas *c = ui.cv;
    bool gui = p->kind == KIND_GUI;
    float mx = ui.mx, my = ui.my;
    Rect ct = gui_content(p);
    int over = -1, reg = -1, sel = -1;
    for (int i = 0; i < nareas; i++) { if (rect_has(areas[i].r, mx, my)) over = i; if (areas[i].id == v->sel) sel = i; }
    for (int i = 0; i < nregions; i++) if (rect_has(regions[i].r, mx, my)) reg = i;
    if (over >= 0 && reg >= 0 && regions[reg].t.block && regions[reg].t.block != areas[over].id) reg = -1;       /* text hidden below another widget */
    Rect hd[8]; int hot = -1;
    if (gui && sel >= 0) { handles(areas[sel].r, hd); for (int i = 0; i < 8; i++) if (rect_has(rect_inset(hd[i], -3, -3), mx, my)) hot = i; }
    Rect grip = gui ? rect(origin.x + (float)p->win_w * scale - 9, origin.y + ((float)p->win_h + 36) * scale - 9, 20, 20) : rect(0, 0, 0, 0);
    bool on_grip = gui && rect_has(grip, mx, my);

    Hit h = ui_hit(view, ui_id("canvas"));
    if (h.pressed) {
        ui.focus = 0;
        v->dragging = false; v->drag = 0; v->handle = hot;
        if (on_grip) { v->drag = 3; v->drag_from = rect(0, 0, (float)p->win_w, (float)p->win_h); }
        else if (hot >= 0) { Block *b = block_find(p, v->sel); v->drag = 2; v->drag_from = rect(b->x, b->y, b->w, b->h); }
        else if (reg >= 0 && !regions[reg].t.block) {                        /* application name, menu entries */
            if (regions[reg].t.field == FD_PAGE && !h.dbl) { v->page = regions[reg].t.line; v->sel = 0; v->ty = v->sy = 0; }
            if (h.dbl) begin_edit(v, p, &regions[reg]);
            v->sel = 0;
        } else if (over >= 0) {
            Block *b = block_find(p, areas[over].id);
            v->sel = areas[over].id;
            v->drag = 1; v->drag_from = rect(b->x, b->y, b->w, b->h);
            if (h.dbl) {
                v->drag = 0;
                if (reg >= 0) begin_edit(v, p, &regions[reg]);
                else if (b->type == B_IMAGE || (b->type == B_HERO && b->items[0])) v->want_picture = b->id;
                else v->want_inspector = b->id;
            }
        } else v->sel = 0;
        v->drag_x = mx; v->drag_y = my;
    }
    if (h.right && over >= 0) v->sel = areas[over].id;
    block_menu(v, p);

    /* dragging */
    float dx = (mx - v->drag_x) / scale, dy = (my - v->drag_y) / scale;
    v->gx = v->gy = -1;
    if (h.held && v->drag && !v->dragging && fabsf(mx - v->drag_x) + fabsf(my - v->drag_y) > 4) v->dragging = true;
    Block *b = v->sel ? block_find(p, v->sel) : NULL;
    if (h.held && v->dragging) {
        ui.animating = true;
        if (v->drag == 3) {                                                 /* resizing the window: stretching widgets follow, as they will in the real app */
            int ow = p->win_w, oh = p->win_h;
            p->win_w = CLAMP((int)(v->drag_from.w + dx), 480, 1600); p->win_h = CLAMP((int)(v->drag_from.h + dy), 320, 1200);
            for (int i = 0; i < p->nblocks; i++) { Block *q = &p->blocks[i]; if (q->grow_w) q->w = MAX(24, q->w + (float)(p->win_w - ow)); if (q->grow_h) q->h = MAX(16, q->h + (float)(p->win_h - oh)); }
        } else if (gui && b && v->drag == 1) {
            float gx, gy;
            b->x = CLAMP(snap(p, b, v->drag_from.x + dx, b->w, false, &gx), 0, MAX(0, ct.w - 16)); b->y = CLAMP(snap(p, b, v->drag_from.y + dy, b->h, true, &gy), 0, MAX(0, ct.h - 12));
            v->gx = gx; v->gy = gy;
        } else if (b && v->drag == 2) {
            Rect f = v->drag_from; int k = v->handle; float g;
            bool l = k == 0 || k == 6 || k == 7, rr = k == 2 || k == 3 || k == 4, t = k <= 2, bt = k >= 4 && k <= 6;
            if (l) { float nx = MIN(snap(p, b, f.x + dx, 0, false, &g), f.x + f.w - 16); v->gx = g; b->x = MAX(0, nx); b->w = f.x + f.w - b->x; }
            if (rr) { b->w = MAX(16, snap(p, b, f.x + f.w + dx, 0, false, &g) - f.x); v->gx = g; }
            if (t) { float ny = MIN(snap(p, b, f.y + dy, 0, true, &g), f.y + f.h - 2); v->gy = g; b->y = MAX(0, ny); b->h = f.y + f.h - b->y; }
            if (bt) { b->h = MAX(2, snap(p, b, f.y + f.h + dy, 0, true, &g) - f.y); v->gy = g; }
        } else if (!gui && v->drag == 1) {
            float ly; v->drop_at = drop_index(my, &ly);
            if (my < view.y + 40) v->ty -= 14;
            if (my > view.y + view.h - 40) v->ty += 14;
            Rect span = nareas ? areas[0].r : view;
            fill_round(c, rect(span.x, ly - 2, span.w, 4), 2, T.key); fill_circle(c, span.x, ly, 6, T.key); fill_circle(c, span.x + span.w, ly, 6, T.key);
            if (b) { Rect tag = rect(mx + 12, my + 10, text_width(c, F_MED, 14, BLOCKS[b->type].name, -1) + 50, 34); draw_shadow(c, tag, 8, 12, 4, col_alpha(RGB(0), .3f)); fill_round(c, tag, 8, T.key); draw_icon(c, BLOCKS[b->type].icon, tag.x + 10, tag.y + 8, 18, T.on_key); draw_label(c, F_MED, 14, rect(tag.x + 36, tag.y, tag.w, tag.h), BLOCKS[b->type].name, 0, T.on_key); }
        }
    }
    if (!h.held) { 
        if (v->dragging && v->drag == 1 && gui && b && b->type != B_PANEL) {       /* never let a dropped widget vanish behind another one */
            Rect br = rect(b->x, b->y, b->w, b->h); bool hidden = false;
            for (int i = block_index(p, b->id) + 1; i < p->nblocks; i++) { const Block *q = &p->blocks[i]; Rect x = rect_and(br, rect(q->x, q->y, q->w, q->h)); hidden |= q->page == b->page && x.w > 1 && x.h > 1; }
            if (hidden) block_move(p, b->id, b->page, -1);
        }
        if (v->dragging && v->drag == 1 && !gui && b) block_move(p, b->id, b->page, v->drop_at > sel ? v->drop_at - 1 : v->drop_at);     /* the slot count drops by one once the block is lifted out */
        if (!ui.down) { v->dragging = false; v->drag = 0; }
    }

    /* a new block arriving from the palette */
    if (v->add_type >= 0 && rect_has(view, mx, my)) {
        float ly = 0; int at = drop_index(my, &ly);
        const char *nm = BLOCKS[v->add_type].name;
        if (!gui && nareas) { Rect s = areas[0].r; fill_round(c, rect(s.x, ly - 2, s.w, 4), 2, T.key); }
        if (ui.released) {
            Block *nb = block_add(p, v->add_type, v->page, gui ? -1 : at);
            if (gui) { nb->x = roundf(CLAMP((mx - origin.x) / scale - ct.x - nb->w * .5f, 0, MAX(0, ct.w - nb->w)) / 4) * 4; nb->y = roundf(CLAMP((my - origin.y) / scale - ct.y - nb->h * .5f, 0, MAX(0, ct.h - nb->h)) / 4) * 4; }
            v->sel = nb->id; ui_toast(0, "%s added. Double-click any text to change it.", nm);
        }
    }

    b = v->sel ? block_find(p, v->sel) : NULL;                              /* dropping something moved the blocks in memory */

    /* outlines, guides and handles */
    if (over >= 0 && h.hover && !v->dragging && areas[over].id != v->sel) stroke_round(c, areas[over].r, 3, 1.5f, col_alpha(T.teal, .7f));
    if (reg >= 0 && h.hover && !v->dragging && !v->edit.field) { draw_dashed(c, rect_inset(regions[reg].r, -3, -2), 1.2f, T.teal); ui_tip(regions[reg].r, regions[reg].t.field == FD_PAGE ? "Click to open, double-click to rename" : "Double-click to edit"); }
    if (gui && v->gx >= 0) fill_rect(c, rect(origin.x + (ct.x + v->gx) * scale, origin.y + 36 * scale, 1, (float)p->win_h * scale), RGB(0xE5484D));
    if (gui && v->gy >= 0) fill_rect(c, rect(origin.x + ct.x * scale, origin.y + (ct.y + v->gy) * scale, ct.w * scale, 1), RGB(0xE5484D));
    if (sel >= 0 && !(v->dragging && !gui)) {
        stroke_round(c, rect_inset(areas[sel].r, -1, -1), 3, 2, T.teal);
        if (gui && b) {
            Rect ar = rect(origin.x + (ct.x + b->x) * scale, origin.y + (ct.y + b->y) * scale, b->w * scale, b->h * scale);
            handles(ar, hd);
            for (int i = 0; i < 8; i++) { fill_round(c, hd[i], 2, T.raised); stroke_round(c, hd[i], 2, 1.5f, T.teal); }
            if (v->dragging) { const char *s = v->drag == 2 ? tf("%.0f x %.0f", b->w, b->h) : tf("%.0f, %.0f", b->x, b->y); Rect tg = rect(ar.x, ar.y + ar.h + 8, text_width(c, F_MED, 12, s, -1) + 16, 22); fill_round(c, tg, 6, T.teal); draw_label(c, F_MED, 12, tg, s, 1, T.on_teal); }
        }
    }
    if (gui) { draw_line(c, grip.x + 4, grip.y + 14, grip.x + 14, grip.y + 4, 2, on_grip ? T.key : T.faint); draw_line(c, grip.x + 9, grip.y + 15, grip.x + 15, grip.y + 9, 2, on_grip ? T.key : T.faint); ui_tip(grip, "Drag to resize the window"); }
    static const CursorKind hc[8] = {CUR_RESIZE_NWSE, CUR_RESIZE_V, CUR_CROSS, CUR_RESIZE_H, CUR_RESIZE_NWSE, CUR_RESIZE_V, CUR_CROSS, CUR_RESIZE_H};
    if (h.hover || h.held) ui.cursor = v->drag == 2 ? hc[v->handle & 7] : on_grip || v->drag == 3 ? CUR_RESIZE_NWSE : hot >= 0 ? hc[hot] : v->dragging ? CUR_MOVE : reg >= 0 && regions[reg].t.field == FD_PAGE ? CUR_HAND : over >= 0 ? CUR_MOVE : CUR_ARROW;

    /* keys work on the selection unless a text box has the focus */
    if (b && !ui.focus && !v->edit.field && !ui_popup_open()) {
        float st = ui.mods & MOD_SHIFT ? 8 : 1; u32 m = ui.mods & MOD_SHIFT;
        if (gui) { if (ui_key(K_LEFT, m)) b->x = MAX(0, b->x - st); if (ui_key(K_RIGHT, m)) b->x += st; if (ui_key(K_UP, m)) b->y = MAX(0, b->y - st); if (ui_key(K_DOWN, m)) b->y += st; }
        if (ui_key(K_ENTER, 0) || ui_key(K_F1 + 1, 0)) for (int i = 0; i < nregions; i++) if (regions[i].t.block == b->id) { begin_edit(v, p, &regions[i]); break; }
        if (ui_key(K_DELETE, 0) || ui_key(K_BACKSPACE, 0)) { block_remove(p, v->sel); v->sel = 0; }
        else if (ui_key('d', MOD_CTRL)) { Block *d = block_duplicate(p, v->sel); if (d) v->sel = d->id; }
        else if (ui_key(K_ESC, 0)) v->sel = 0;
    }
    if (!gui && sel >= 0 && !v->dragging && !v->edit.field) toolbar(v, p, areas[sel].r, view);
    inline_editor(v, p, view);
}

void preview_draw(Preview *v, Project *p, Rect r) {
    Canvas *c = ui.cv;
    bool web = p->kind == KIND_WEB || p->kind == KIND_MULTI;
    v->page = CLAMP(v->page, 0, MAX(0, p->npages - 1));
    if (v->sel && !block_find(p, v->sel)) v->sel = 0;
    nregions = nareas = 0; measuring = false;
    K = (Look){.p = p, .v = v, .c = c, .head = font_for(p->font_head, true), .body = font_for(p->font_body, false), .fg = p->fg, .muted = brand_muted(p), .bg = p->bg, .line = brand_line(p), .surface = brand_surface(p)};

    /* natural size of what is shown */
    static const float widths[] = {1180, 820, 390};
    float w = web ? (v->thumb ? 860 : widths[v->device]) : p->kind == KIND_GUI ? (float)p->win_w : (cell() * TW + 32) * (v->thumb ? .6f : 1), chrome = web && !v->thumb ? 40 : 0;
    float nat_h = p->kind == KIND_GUI ? (float)p->win_h + 36 : 0, margin = v->thumb ? (web ? 0 : 12) : v->editable ? 28 : 14;
    float fit = (r.w - 2 * margin) / w;
    if (nat_h > 0) fit = MIN(fit, (r.h - 2 * margin) / nat_h);
    float s = v->zoom > 0 ? v->zoom : MIN(fit, 1);
    float mx = ui.mx, my = ui.my;
    bool in = rect_has(r, mx, my);
    if (in && v->editable && (ui.mods & MOD_CTRL) && ui.wheel != 0) { v->zoom = CLAMP(s * powf(1.12f, ui.wheel), .2f, 3); ui.wheel = 0; s = v->zoom; }
    if (in && ui.wheel != 0 && !ui_popup_open()) { v->ty -= ui.wheel * 80; ui.wheel = 0; }
    if (in && ui.wheelx != 0) { v->sx -= ui.wheelx * 80; ui.wheelx = 0; }
    float over_w = MAX(0, w * s - r.w + 2 * margin), max = MAX(0, v->content_h * s + chrome + 2 * margin - r.h);
    v->sx = CLAMP(v->sx, 0, over_w); v->ty = CLAMP(v->ty, 0, max);
    if (fabsf(v->ty - v->sy) < .5f) v->sy = v->ty; else { v->sy += (v->ty - v->sy) * (1 - expf(-ui.dt * 24)); ui.animating = true; }

    clip_push(c, r);
    float ox = roundf(r.x + MAX(margin, (r.w - w * s) * .5f) - v->sx), oy = roundf(r.y + margin - v->sy);
    if (p->kind == KIND_GUI && max <= 0) oy = roundf(r.y + (r.h - nat_h * s) * .5f);
    Rect origin = rect(ox, oy + chrome, w * s, 0);
    if (web && v->thumb) {
        fill_rect(c, r, p->bg);
        xf_push(c, ox, oy, s); K.vw = w; web_page(v, w, r.h / s); xf_pop(c);
    } else if (web) {                                                     /* a quiet browser frame, or an app window for multi-platform apps */
        float vh = MAX(v->content_h * s, r.h - 2 * margin - chrome);
        draw_shadow(c, rect(ox, oy, w * s, vh + chrome), 10, 26, 8, col_alpha(RGB(0), T.shadow));
        fill_round(c, rect(ox, oy, w * s, 60), 10, T.raised);
        fill_rect(c, rect(ox, oy + chrome, w * s, vh), p->bg);
        if (p->kind == KIND_WEB) {
            for (int i = 0; i < 3; i++) fill_circle(c, ox + 18 + (float)i * 15, oy + 20, 4.5f, T.line2);
            float bw = MIN(w * s * .5f, 420); Rect bar = rect(ox + (w * s - bw) * .5f, oy + 8, bw, 24);
            fill_round(c, bar, 12, T.sunken); draw_label(c, F_UI, 13, rect_inset(bar, 10, 0), tf("%s/%s", *p->website ? p->website : tf("localhost:%d", p->port), v->page ? p->pages[v->page].slug : ""), 1, T.dim);
        } else { draw_label(c, F_MED, 14, rect(ox, oy, w * s, chrome), p->name, 1, T.text); draw_icon(c, IC_X, ox + w * s - 30, oy + 11, 17, T.dim); }
        clip_push(c, rect(ox, oy + chrome, w * s, vh));
        xf_push(c, ox, oy + chrome, s);
        K.vw = w;
        float used = web_page(v, w, (r.h - 2 * margin - chrome) / s);
        xf_pop(c); clip_pop(c);
        if (fabsf(used - v->content_h) > 1) { v->content_h = used; ui.animating = true; }
    } else {
        xf_push(c, ox, oy, s);
        float used = nat_h;
        if (p->kind == KIND_GUI) gui_window(v); else used = p->kind == KIND_TUI ? tui_screen(v) : cli_screen(v);
        xf_pop(c);
        if (fabsf(used - v->content_h) > 1) { v->content_h = used; ui.animating = true; }
    }
    if (v->editable) interact(v, p, r, s, origin);
    else if (!v->thumb) {                                                 /* the small live preview still follows its menu */
        Hit h = ui_hit(r, ui_id("mini"));
        for (int i = 0; i < nregions && h.hover; i++) if (regions[i].t.field == FD_PAGE && rect_has(regions[i].r, mx, my)) { ui.cursor = CUR_HAND; if (h.clicked) { v->page = regions[i].t.line; v->ty = v->sy = 0; } }
    }
    if (max > 0 && !v->thumb) {                                           /* scrollbar */
        float th = MAX(30, r.h * r.h / (max + r.h)); Rect bar = rect(r.x + r.w - 9, r.y, 9, r.h);
        Hit h = ui_hit(bar, ui_id("canvas-scroll"));
        if (h.held) v->ty = v->sy = CLAMP((my - r.y - th * .5f) / (r.h - th), 0, 1) * max;
        fill_round(c, rect(bar.x + 1, r.y + (r.h - th) * v->sy / max + 2, 6, th - 4), 3, h.hover || h.held ? T.faint : T.line2);
    }
    clip_pop(c);
}
