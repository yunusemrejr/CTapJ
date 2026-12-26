/* ui.c - see ui.h for the ideas. Widgets are ordered from simple to complex. */
#include "ui.h"
#include "assets.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

UI ui;
Theme T;
Font *F_UI, *F_MED, *F_SEMI, *F_BOLD, *F_CODE, *F_CODEB, *F_SERIF, *F_SERIFB, *F_GEO, *F_GEOB;

/* ---- theme: cool mist and deep petrol, with one keycap-yellow accent ------------------ */
void theme_set(bool dark) {
    if (dark) T = (Theme){.dark = true, .bg = RGB(0x0B1518), .panel = RGB(0x122024), .raised = RGB(0x1A2C31), .sunken = RGB(0x0D191C), .line = RGB(0x24383E), .line2 = RGB(0x3A555D),
        .text = RGB(0xE6EFF0), .dim = RGB(0xA3B8BC), .faint = RGB(0x7C959B), .key = RGB(0xFFC42E), .key_edge = RGB(0xB98200), .on_key = RGB(0x1C1600),
        .teal = RGB(0x56C2CC), .teal_soft = RGB(0x16383D), .on_teal = RGB(0x06181A), .good = RGB(0x4CC38A), .warn = RGB(0xF0A840), .bad = RGB(0xF2755F), .bad_soft = RGB(0x3A1D19), .shadow = .5f,
        .syn_kw = RGB(0x7FC8F8), .syn_str = RGB(0xA5D88A), .syn_num = RGB(0xF4B26A), .syn_com = RGB(0x6F8A91), .syn_fn = RGB(0xFFD66B), .syn_type = RGB(0x6ED6C6), .syn_tag = RGB(0xF2958A)};
    else T = (Theme){.bg = RGB(0xE2E8EA), .panel = RGB(0xF5F8F8), .raised = RGB(0xFFFFFF), .sunken = RGB(0xEAEFF0), .line = RGB(0xD0DADC), .line2 = RGB(0xAFBEC2),
        .text = RGB(0x0F2429), .dim = RGB(0x456067), .faint = RGB(0x6B8087), .key = RGB(0xFFC42E), .key_edge = RGB(0xD39400), .on_key = RGB(0x1C1600),
        .teal = RGB(0x0E6B75), .teal_soft = RGB(0xD2E7E8), .on_teal = RGB(0xFFFFFF), .good = RGB(0x1B7F54), .warn = RGB(0xA86200), .bad = RGB(0xC2351D), .bad_soft = RGB(0xFAE3DE), .shadow = .16f,
        .syn_kw = RGB(0x0B5CAD), .syn_str = RGB(0x3B7A1E), .syn_num = RGB(0xA9500A), .syn_com = RGB(0x72868C), .syn_fn = RGB(0x7A5200), .syn_type = RGB(0x0B7A70), .syn_tag = RGB(0xB03A2A)};
}
static Font *load_font(const char *name) {
    size_t n;
    const u8 *d = asset_get(tf("fonts/%s.ttf", name), &n);
    Font *f = d ? font_from_memory(d, n, false) : NULL;
    if (!f) { fprintf(stderr, "ctapj: embedded font %s is missing\n", name); exit(1); }
    return f;
}
void ui_load_fonts(void) {
    F_UI = load_font("ui-regular"); F_MED = load_font("ui-medium"); F_SEMI = load_font("ui-semibold"); F_BOLD = load_font("ui-extrabold");
    F_CODE = load_font("code-regular"); F_CODEB = load_font("code-bold"); F_SERIF = load_font("serif-regular"); F_SERIFB = load_font("serif-bold");
    F_GEO = load_font("geo-regular"); F_GEOB = load_font("geo-bold");
    font_set_fallback(F_CODE);                              /* has the widest symbol coverage */
}

/* ---- frame-to-frame state --------------------------------------------------------------- */
static struct { u32 id; float v; int frame; } anims[1024];
static int frame_no;
static u32 id_stack[16]; static int nid;
static struct { Rect r; int layer; bool modal; } layers[16], prev_layers[16];
static int nlayers, nprev_layers;
static int layer_stack[8], nlayer_stack;
static u32 tab_order[512]; static int ntab;
static double last_click; static float lcx, lcy; static int click_run;
static struct { char text[200]; double until; int kind; } toasts[4];
static struct { Rect r; const char *text; bool right; } tip_now; static u32 tip_id; static double tip_since;

void ui_feed(const Event *e) {
    ui.mods = e->mods;
    switch (e->type) {
    case EV_MOVE: ui.mx = e->x; ui.my = e->y; break;
    case EV_LEAVE: if (!ui.down) ui.mx = ui.my = -1e5f; break;
    case EV_DOWN:
        ui.mx = e->x; ui.my = e->y;
        if (e->button == 1) {
            double t = now_seconds();
            click_run = t - last_click < .4 && fabsf(e->x - lcx) + fabsf(e->y - lcy) < 6 ? click_run % 3 + 1 : 1;
            last_click = t; lcx = e->x; lcy = e->y;
            ui.down = ui.pressed = true; ui.clicks = click_run; ui.focus_ring = false;
        } else if (e->button == 3) ui.rpressed = true;
        break;
    case EV_UP: ui.mx = e->x; ui.my = e->y; if (e->button == 1) { ui.down = false; ui.released = true; } break;
    case EV_WHEEL: ui.mx = e->x; ui.my = e->y; ui.wheel += e->wheel; ui.wheelx += e->wheelx; break;
    case EV_KEY: case EV_TEXT:
        if (ui.nkeys < COUNT(ui.keys)) { KeyEv *k = &ui.keys[ui.nkeys++]; *k = (KeyEv){.key = e->type == EV_KEY ? e->key : 0, .mods = e->mods}; if (e->type == EV_TEXT) STR_SET(k->text, e->text); }
        break;
    case EV_FOCUS_LOST: ui.mods = 0; break;
    case EV_DROP: ui.drop = e->path; break;
    default: break;
    }
}
static int top_layer_at(float x, float y) {
    int top = 0;
    for (int i = 0; i < nprev_layers; i++) if (prev_layers[i].layer > top && (prev_layers[i].modal || rect_has(prev_layers[i].r, x, y))) top = prev_layers[i].layer;
    return top;
}
void ui_begin(Canvas *cv, float w, float h) {
    double t = now_seconds();
    ui.dt = CLAMP((float)(t - ui.time), .001f, .034f);
    ui.time = t; ui.cv = cv; ui.w = w; ui.h = h;
    ui.animating = false; ui.cursor = CUR_ARROW; ui.next_wake = 1e18;
    ui.hot = 0; ui.layer = 0; nid = 0; ntab = 0; nlayer_stack = 0;
    memcpy(prev_layers, layers, sizeof layers); nprev_layers = nlayers; nlayers = 0;
    tip_now.text = NULL;
    frame_no++;
}
u32 ui_id(const char *name) { return hash_str(name, nid ? id_stack[nid - 1] : 7); }
void ui_push_id(u32 id) { if (nid < COUNT(id_stack)) { id_stack[nid] = hash_bytes(&id, sizeof id, nid ? id_stack[nid - 1] : 7); nid++; } }     /* hashed, so nested numbers cannot collide */
void ui_pop_id(void) { if (nid) nid--; }

void ui_mouse(float *x, float *y) {
    const Canvas *c = ui.cv;
    float s0 = c->nxf ? c->xfs[0].s : c->s;                 /* the window scale is the bottom of the stack */
    *x = (ui.mx * s0 - c->ox) / c->s;
    *y = (ui.my * s0 - c->oy) / c->s;
}
static bool mouse_allowed(void) {
    const Canvas *c = ui.cv;
    float s0 = c->nxf ? c->xfs[0].s : c->s, dx = ui.mx * s0, dy = ui.my * s0;
    return dx >= (float)c->cx0 && dx < (float)c->cx1 && dy >= (float)c->cy0 && dy < (float)c->cy1 && ui.layer >= top_layer_at(ui.mx, ui.my);
}
Hit ui_hit(Rect r, u32 id) {
    Hit h = {0};
    float x, y;
    ui_mouse(&x, &y);
    bool over = rect_has(r, x, y) && mouse_allowed();
    h.hover = over && (!ui.active || ui.active == id);
    if (h.hover) ui.hot = id;
    if (over && ui.pressed && !ui.active) { ui.active = id; ui.ax = x; ui.ay = y; h.pressed = true; h.dbl = ui.clicks == 2; if (ui.focus && ui.focus != id) ui.focus = 0; }
    h.held = ui.active == id && ui.down;
    h.clicked = ui.active == id && ui.released && over;
    h.right = over && ui.rpressed;
    return h;
}
Hit ui_hit_focus(Rect r, u32 id) {
    Hit h = ui_hit(r, id);
    if (ui.layer >= top_layer_at(-1, -1) && ntab < COUNT(tab_order)) tab_order[ntab++] = id;
    if (ui.focus == id) {
        if (ui.focus_ring) stroke_round(ui.cv, rect_inset(r, -3, -3), 9, 2, T.teal);
        if (ui_key(K_ENTER, 0) || ui_key(' ', 0)) h.clicked = true;
    }
    return h;
}
bool ui_key(int key, u32 mods) {
    for (int i = 0; i < ui.nkeys; i++) if (!ui.keys[i].used && ui.keys[i].key == key && ui.keys[i].mods == mods) {
        ui.keys[i].used = true;
        if (i + 1 < ui.nkeys && ui.keys[i + 1].text[0]) ui.keys[i + 1].used = true;       /* and the text it produced */
        return true;
    }
    return false;
}
float ui_anim(u32 id, float target) {
    u32 i = id * 2654435761u >> 22, n = 0;
    while (anims[i].id && anims[i].id != id && anims[i].frame >= frame_no - 2 && ++n < 64) i = (i + 1) & 1023;
    if (anims[i].id != id) { anims[i].id = id; anims[i].v = target; }
    anims[i].frame = frame_no;
    float d = target - anims[i].v;
    if (fabsf(d) < .004f) anims[i].v = target;
    else { anims[i].v += d * (1.f - expf(-ui.dt * 20.f)); ui.animating = true; }
    return anims[i].v;
}
void ui_layer_begin(int layer, Rect r, bool modal) {
    if (nlayers < COUNT(layers)) { layers[nlayers].r = r; layers[nlayers].layer = layer; layers[nlayers++].modal = modal; }
    if (nlayer_stack < COUNT(layer_stack)) layer_stack[nlayer_stack++] = ui.layer;
    ui.layer = layer;
}
void ui_layer_end(void) { if (nlayer_stack) ui.layer = layer_stack[--nlayer_stack]; }
void ui_wake_in(double s) { ui.next_wake = MIN(ui.next_wake, ui.time + s); }

void ui_tip(Rect r, const char *text) {
    float x, y;
    ui_mouse(&x, &y);
    if (!text || !*text || ui.down || !rect_has(r, x, y) || !mouse_allowed()) return;
    const Canvas *c = ui.cv;
    float s0 = c->nxf ? c->xfs[0].s : c->s;
    tip_now.r = rect((c->ox + r.x * c->s) / s0, (c->oy + r.y * c->s) / s0, r.w * c->s / s0, r.h * c->s / s0);
    tip_now.text = text; tip_now.right = false;
}
void ui_tip_right(Rect r, const char *text) { const char *old = tip_now.text; ui_tip(r, text); if (tip_now.text == text && text != old) tip_now.right = true; }
void ui_toast(int kind, const char *fmt, ...) {
    memmove(toasts + 1, toasts, sizeof toasts - sizeof toasts[0]);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(toasts[0].text, sizeof toasts[0].text, fmt, ap);
    va_end(ap);
    toasts[0].kind = kind;
    toasts[0].until = now_seconds() + (kind == 2 ? 6 : 3.2);
}

/* ---- simple widgets ------------------------------------------------------------------------ */
bool ui_button(Rect r, const char *label, const char *icon, BtnKind kind, bool enabled) {
    Canvas *c = ui.cv;
    ui_push_id(hash_bytes(&r, sizeof(float) * 2, 0));
    u32 id = ui_id(label ? label : icon);
    ui_pop_id();
    Hit h = {0};
    if (enabled) h = ui_hit_focus(r, id);
    float hot = ui_anim(id, h.hover ? 1.f : 0.f), press = h.held && h.hover ? 1.f : 0.f;
    Color fg = T.text;
    float op = enabled ? 1.f : .45f;
    if (h.hover) ui.cursor = CUR_HAND;
    if (kind == BTN_PRIMARY && !enabled) {                  /* a key that cannot be pressed lies flat */
        fill_round(c, r, 8, T.sunken); stroke_round(c, r, 8, 1, T.line);
        fg = T.faint; op = 1;
    } else if (kind == BTN_PRIMARY) {                              /* a keycap: it sinks into its own edge when pressed */
        Color top = col_mix(T.key, RGB(0xFFFFFF), .16f * hot);
        fill_round(c, rect(r.x, r.y + 3, r.w, r.h - 3), 8, col_alpha(T.key_edge, op));
        Rect f = rect(r.x, r.y + 2 * press, r.w, r.h - 3);
        fill_round(c, f, 8, col_alpha(top, op));
        r = f; fg = T.on_key;
    } else if (kind == BTN_NORMAL) {
        fill_round(c, r, 8, col_alpha(col_mix(T.raised, T.teal_soft, hot * .7f), op));
        stroke_round(c, r, 8, 1, col_alpha(col_mix(T.line2, T.teal, hot * .6f), op));
        r.y += press;
    } else {
        Color a = kind == BTN_DANGER ? T.bad_soft : T.teal_soft;
        if (hot > 0) fill_round(c, r, 8, col_alpha(a, hot * op));
        fg = kind == BTN_DANGER ? T.bad : T.text;
        r.y += press;
    }
    fg = col_alpha(fg, op);
    float tw = label ? text_width(c, F_MED, 14, label, -1) : 0, iw = icon ? 18 : 0, gap = icon && label ? 7 : 0, x = r.x + (r.w - MIN(tw + iw + gap, r.w - 12)) * .5f;
    if (icon) draw_icon(c, icon, x, r.y + (r.h - 18) * .5f, 18, fg);
    if (label) draw_label(c, F_MED, 14, rect(x + iw + gap, r.y, r.x + r.w - 6 - (x + iw + gap), r.h), label, 0, fg);
    return h.clicked;
}
bool ui_icon_btn(Rect r, const char *icon, const char *tip, bool on) {
    ui_push_id(hash_bytes(&r, sizeof(float) * 2, 0));
    u32 id = ui_id(tip ? tip : icon);
    ui_pop_id();
    Hit h = ui_hit_focus(r, id);
    float hot = ui_anim(id, h.hover || on ? 1.f : 0.f);
    if (hot > 0) fill_round(ui.cv, r, 7, col_alpha(on ? T.teal_soft : T.line, hot));
    if (h.hover) ui.cursor = CUR_HAND;
    draw_icon(ui.cv, icon, r.x + (r.w - 18) * .5f, r.y + (r.h - 18) * .5f + (h.held ? 1.f : 0.f), 18, on ? T.teal : col_mix(T.dim, T.text, hot));
    ui_tip(r, tip);
    return h.clicked;
}
bool ui_toggle(Rect r, u32 id, bool *v) {
    Rect t = rect(r.x, r.y + (r.h - 20) * .5f, 36, 20);
    Hit h = ui_hit_focus(r, id);
    if (h.clicked) *v = !*v;
    if (h.hover) ui.cursor = CUR_HAND;
    float a = ui_anim(id, *v ? 1.f : 0.f);
    fill_round(ui.cv, t, 10, col_mix(T.line2, T.teal, a));
    fill_circle(ui.cv, t.x + 10 + 16 * a, t.y + 10, 7.5f, *v ? T.on_teal : T.raised);
    return h.clicked;
}
bool ui_check(Rect r, const char *label, bool *v) {
    u32 id = ui_id(label);
    Hit h = ui_hit_focus(r, id);
    if (h.clicked) *v = !*v;
    if (h.hover) ui.cursor = CUR_HAND;
    Rect b = rect(r.x, r.y + (r.h - 18) * .5f, 18, 18);
    float a = ui_anim(id, *v ? 1.f : 0.f);
    fill_round(ui.cv, b, 5, col_mix(T.raised, T.teal, a));
    if (a < 1) stroke_round(ui.cv, b, 5, 1.5f, col_mix(h.hover ? T.teal : T.line2, T.teal, a));
    if (a > .1f) draw_icon(ui.cv, IC_CHECK, b.x + 1.5f, b.y + 1.5f, 15, col_alpha(T.on_teal, a));
    draw_label(ui.cv, F_UI, 14, rect(b.x + 26, r.y, r.w - 26, r.h), label, 0, T.text);
    return h.clicked;
}
int ui_segments(Rect r, const char *name, const char *const *items, int n, int cur) {
    fill_round(ui.cv, r, 8, T.sunken);
    stroke_round(ui.cv, r, 8, 1, T.line);
    float w = (r.w - 6) / (float)n;
    ui_push_id(ui_id(name));
    float x = ui_anim(ui_id("pos"), (float)cur);
    if (cur >= 0) {
        Rect s = rect(r.x + 3 + x * w, r.y + 3, w, r.h - 6);
        draw_shadow(ui.cv, s, 6, 4, 1, col_alpha(RGB(0), T.shadow));
        fill_round(ui.cv, s, 6, T.raised);
    }
    for (int i = 0; i < n; i++) {
        Rect b = rect(r.x + 3 + (float)i * w, r.y + 3, w, r.h - 6);
        Hit h = ui_hit_focus(b, ui_id(items[i]));
        if (h.hover) ui.cursor = CUR_HAND;
        draw_label(ui.cv, i == cur ? F_MED : F_UI, 13.5f, rect_inset(b, 4, 0), items[i], 1, i == cur ? T.text : h.hover ? T.text : T.dim);
        if (h.clicked) cur = i;
    }
    ui_pop_id();
    return cur;
}
bool ui_slider(Rect r, u32 id, float *v, float lo, float hi) {
    Hit h = ui_hit_focus(r, id);
    float x, y, old = *v;
    ui_mouse(&x, &y);
    if (h.held) *v = lo + (hi - lo) * CLAMP((x - r.x - 8) / (r.w - 16), 0.f, 1.f);
    if (ui.focus == id) { if (ui_key(K_LEFT, 0)) *v = MAX(lo, *v - (hi - lo) / 20); if (ui_key(K_RIGHT, 0)) *v = MIN(hi, *v + (hi - lo) / 20); }
    if (h.hover || h.held) ui.cursor = CUR_HAND;
    float t = (*v - lo) / (hi - lo), cy = r.y + r.h * .5f, kx = r.x + 8 + t * (r.w - 16);
    fill_round(ui.cv, rect(r.x, cy - 2, r.w, 4), 2, T.line2);
    fill_round(ui.cv, rect(r.x, cy - 2, kx - r.x, 4), 2, T.teal);
    fill_circle(ui.cv, kx, cy, h.held ? 9.f : 8.f, T.teal);
    fill_circle(ui.cv, kx, cy, 5, T.raised);
    return *v != old;
}
void ui_card(Rect r, float radius, bool shadow) {
    if (shadow) draw_shadow(ui.cv, r, radius, 18, 5, col_alpha(RGB(0), T.shadow));
    fill_round(ui.cv, r, radius, T.panel);
    stroke_round(ui.cv, r, radius, 1, T.line);
}
void ui_chip(Rect r, const char *label, Color bg, Color fg) {
    fill_round(ui.cv, r, r.h * .5f, bg);
    draw_label(ui.cv, F_MED, 12, rect_inset(r, 6, 0), label, 1, fg);
}
float ui_heading(Rect r, const char *title, const char *sub) {
    draw_text(ui.cv, F_BOLD, 26, r.x, r.y + 24, title, -1, T.text);
    if (!sub) return 40;
    return 38 + draw_wrapped(ui.cv, F_UI, 15, 22, rect(r.x, r.y + 38, MIN(r.w, 720), 0), sub, 0, T.dim) + 18;
}

/* ---- the keycap logo -------------------------------------------------------------------------- */
void ui_logo(Canvas *c, float x, float y, float s) {
    fill_round(c, rect(x, y + s * .06f, s, s * .94f), s * .24f, RGB(0xC98A00));
    fill_round_grad(c, rect(x, y, s, s * .9f), s * .24f, RGB(0xFFCF4F), RGB(0xFFBE1C));
    fill_round(c, rect(x + s * .11f, y + s * .07f, s * .78f, s * .72f), s * .18f, RGB(0xFFD567));
    Path p = {0};
    font_text_path(F_BOLD, "J", s * .74f, 0, 0, &p);
    float x0 = 1e9f, x1 = -1e9f;
    for (int i = 0; i < p.n; i++) { x0 = MIN(x0, p.p[i].x); x1 = MAX(x1, p.p[i].x); }
    fill_path(c, &p, x + s * .5f - (x0 + x1) * .5f, y + s * .64f, 1, RGB(0x12272C));
    path_free(&p);
    fill_round(c, rect(x + s * .38f, y + s * .715f, s * .24f, s * .045f), s * .02f, RGB(0xD79A0E));     /* the home-row bump */
}
/* Renders the logo with real transparency: drawn once on black and once on white, the
 * difference between the two is exactly the alpha channel. */
Image ui_logo_image(int size) {
    Image im = {.w = size, .h = size, .px = xmalloc((size_t)size * (size_t)size * 4)};
    u32 *b = xcalloc((size_t)size * (size_t)size, 4), *w = xmalloc((size_t)size * (size_t)size * 4);
    memset(w, 0xFF, (size_t)size * (size_t)size * 4);
    Canvas c;
    canvas_begin(&c, b, size, size, 1); ui_logo(&c, 0, 0, (float)size);
    canvas_begin(&c, w, size, size, 1); ui_logo(&c, 0, 0, (float)size);
    for (int i = 0; i < size * size; i++) {
        u32 a = 255 - (COL_G(w[i]) - MIN(COL_G(b[i]), COL_G(w[i])));
        #define UN(f) MIN(255u, a ? f(b[i]) * 255u / a : 0u)
        im.px[i] = a << 24 | UN(COL_R) << 16 | UN(COL_G) << 8 | UN(COL_B);
        #undef UN
    }
    free(b); free(w);
    return im;
}

/* ---- text field ---------------------------------------------------------------------------------- */
static struct {
    u32 id; int caret, anchor; float sx, sy; double blink, last_edit;
    struct { char *s; int caret; } undo[40]; int nundo, redo_at;
} ed;

static void undo_clear(void) { for (int i = 0; i < ed.nundo; i++) free(ed.undo[i].s); ed.nundo = ed.redo_at = 0; }
static void undo_push(const char *buf) {
    while (ed.nundo > ed.redo_at) free(ed.undo[--ed.nundo].s);
    if (ed.nundo == COUNT(ed.undo)) { free(ed.undo[0].s); memmove(ed.undo, ed.undo + 1, sizeof ed.undo - sizeof ed.undo[0]); ed.nundo--; }
    ed.undo[ed.nundo].s = xstrdup(buf); ed.undo[ed.nundo++].caret = ed.caret;
    ed.redo_at = ed.nundo;
}
void ui_focus_text(u32 id, const char *buf) {
    ui.focus = id; ui.active = ui.pressed ? 0xFFFFFFFE : 0;         /* the press that led here belongs to nobody else */
    undo_clear();
    ed.id = id; ed.anchor = 0; ed.caret = (int)strlen(buf); ed.sx = ed.sy = 0; ed.blink = ui.time; ed.last_edit = 0;
}
typedef struct { int s, e; } VLine;
/* Splits text into visual lines; soft-wraps at spaces when wrap > 0. */
static int visual_lines(Font *f, float size, const char *b, int len, float wrap, VLine *out, int max) {
    int n = 0, i = 0;
    while (n < max) {
        int e = i;
        while (e < len && b[e] != '\n') e++;
        int s = i;
        while (wrap > 0 && n < max - 1 && text_width(ui.cv, f, size, b + s, e - s) > wrap) {
            int k = s, brk = -1; float w = 0;
            while (k < e) { int nx = utf8_next(b, k, e); w += text_width(ui.cv, f, size, b + k, nx - k); if (w > wrap && k > s) break; if (b[k] == ' ') brk = nx; k = nx; }
            if (brk <= s) brk = k;
            out[n++] = (VLine){s, brk}; s = brk;
        }
        out[n++] = (VLine){s, e};
        if (e >= len) break;
        i = e + 1;
    }
    return n;
}
static bool word_char(char c) { return (u8)c >= 128 || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
static int word_left(const char *b, int i)           { while (i > 0 && !word_char(b[i - 1])) i--; while (i > 0 && word_char(b[i - 1])) i--; return i; }
static int word_right(const char *b, int i, int len) { while (i < len && !word_char(b[i])) i++; while (i < len && word_char(b[i])) i++; return i; }

static bool replace_sel(char *buf, int cap, int *len, const char *s, int n) {
    int a = MIN(ed.caret, ed.anchor), b = MAX(ed.caret, ed.anchor);
    while (n > 0 && *len - (b - a) + n > cap - 1) n = utf8_prev(s, n);
    if (n <= 0 && a == b) return false;
    memmove(buf + a + n, buf + b, (size_t)(*len - b + 1));
    if (n > 0) memcpy(buf + a, s, (size_t)n);
    *len += n - (b - a);
    ed.caret = ed.anchor = a + n;
    return true;
}
bool ui_text(Rect r, u32 id, char *buf, int cap, const char *hint, int flags) {
    Canvas *c = ui.cv;
    bool multi = flags & TF_MULTI, changed = false;
    Font *f = flags & TF_MONO ? F_CODE : F_UI;
    float size = flags & TF_MONO ? 13.5f : 14.5f, lh = 21, pad = flags & TF_BARE ? 4 : 10, mx, my;
    int len = (int)strlen(buf);
    Hit h = ui_hit(r, id);
    if (ntab < COUNT(tab_order) && ui.layer >= top_layer_at(-1, -1)) tab_order[ntab++] = id;
    if (h.pressed || (ui.focus == id && ed.id != id)) { bool was = ui.focus == id && ed.id == id; if (!was) { ui_focus_text(id, buf); ui.active = h.pressed ? id : 0; } }
    bool foc = ui.focus == id;
    if (h.hover) ui.cursor = CUR_TEXT;
    ui_mouse(&mx, &my);

    if (!(flags & TF_BARE)) {
        fill_round(c, r, 8, foc ? T.raised : T.sunken);
        stroke_round(c, r, 8, foc ? 2 : 1, foc ? T.teal : h.hover ? T.line2 : T.line);
    }
    Rect in = rect_inset(r, pad, multi ? 7 : 0);
    if (flags & TF_SEARCH) { draw_icon(c, IC_SEARCH, in.x - 1, r.y + (r.h - 17) * .5f, 17, T.faint); in.x += 24; in.w -= 24; }
    if (foc) { ed.caret = CLAMP(ed.caret, 0, len); ed.anchor = CLAMP(ed.anchor, 0, len); }

    enum { MAXV = 1200 };
    VLine *vl = frame_alloc(sizeof(VLine) * MAXV);
    int nv = visual_lines(f, size, buf, len, multi ? in.w : 0, vl, MAXV);
    float sx = foc ? ed.sx : 0, sy = foc ? ed.sy : 0;
    float cx0 = (flags & TF_CENTER) ? MAX(0, (in.w - text_width(c, f, size, buf, len)) * .5f) : 0;

    if (foc && (h.held || h.pressed)) {                          /* mouse: place the caret or extend the selection */
        int li = multi ? CLAMP((int)((my - in.y + sy) / lh), 0, nv - 1) : 0, k = vl[li].s;
        float x = in.x - sx + cx0;
        while (k < vl[li].e) { int nx = utf8_next(buf, k, len); float w = text_width(c, f, size, buf + k, nx - k); if (mx < x + w * .5f) break; x += w; k = nx; }
        ed.caret = k;
        if (h.pressed && !(ui.mods & MOD_SHIFT)) ed.anchor = k;
        if (h.pressed && ui.clicks == 2) { ed.anchor = word_left(buf, MIN(k + 1, len)); ed.caret = word_right(buf, ed.anchor, len); ui.active = 0; }
        if (h.pressed && ui.clicks == 3) { ed.anchor = 0; ed.caret = len; ui.active = 0; }
        ed.blink = ui.time;
    }
    if (foc) for (int i = 0; i < ui.nkeys; i++) {                 /* keyboard */
        KeyEv *k = &ui.keys[i];
        if (k->used) continue;
        bool shift = k->mods & MOD_SHIFT, ctrl = k->mods & MOD_CTRL, move = false, edit = false;
        int old_len = len, key = k->key;
        char *before = NULL;
        if (k->text[0] || key == K_BACKSPACE || key == K_DELETE || (ctrl && (key == 'v' || key == 'x')) || (multi && key == K_ENTER)) before = xstrdup(buf);
        k->used = true;
        if (k->text[0]) edit = replace_sel(buf, cap, &len, k->text, (int)strlen(k->text));
        else if (ctrl && key == 'a') { ed.anchor = 0; ed.caret = len; }
        else if (ctrl && (key == 'c' || key == 'x')) {
            int a = MIN(ed.caret, ed.anchor), b = MAX(ed.caret, ed.anchor);
            if (b > a) { plat_clip_set(buf + a, (size_t)(b - a)); if (key == 'x') edit = replace_sel(buf, cap, &len, "", 0); }
        } else if (ctrl && key == 'v') {
            char *p = xstrdup(plat_clip_get());
            if (!multi) for (char *q = p; *q; q++) if (*q == '\n' || *q == '\r' || *q == '\t') *q = ' ';
            edit = replace_sel(buf, cap, &len, p, (int)strlen(p));
            free(p);
        } else if (ctrl && (key == 'z' || key == 'y')) {
            bool redo = key == 'y' || shift;
            if (!redo && ed.redo_at > 0) {
                if (ed.redo_at == ed.nundo) { undo_push(buf); ed.redo_at--; }
                ed.redo_at--;
            } else if (redo && ed.redo_at + 1 < ed.nundo) ed.redo_at++;
            else continue;
            str_set(buf, (size_t)cap, ed.undo[ed.redo_at].s);
            len = (int)strlen(buf); ed.caret = ed.anchor = MIN(ed.undo[ed.redo_at].caret, len); changed = true;
        } else if (key == K_BACKSPACE) { if (ed.caret == ed.anchor) ed.anchor = ctrl ? word_left(buf, ed.caret) : utf8_prev(buf, ed.caret); edit = replace_sel(buf, cap, &len, "", 0); }
        else if (key == K_DELETE) { if (ed.caret == ed.anchor) ed.anchor = ctrl ? word_right(buf, ed.caret, len) : utf8_next(buf, ed.caret, len); edit = replace_sel(buf, cap, &len, "", 0); }
        else if (key == K_LEFT)  { if (ed.caret != ed.anchor && !shift) ed.caret = MIN(ed.caret, ed.anchor); else ed.caret = ctrl ? word_left(buf, ed.caret) : utf8_prev(buf, ed.caret); move = true; }
        else if (key == K_RIGHT) { if (ed.caret != ed.anchor && !shift) ed.caret = MAX(ed.caret, ed.anchor); else ed.caret = ctrl ? word_right(buf, ed.caret, len) : utf8_next(buf, ed.caret, len); move = true; }
        else if (key == K_HOME || key == K_END || (multi && (key == K_UP || key == K_DOWN))) {
            int li = 0;
            for (int j = 0; j < nv; j++) if (ed.caret >= vl[j].s && ed.caret <= vl[j].e) li = j;
            if (key == K_HOME) ed.caret = ctrl ? 0 : vl[li].s;
            else if (key == K_END) ed.caret = ctrl ? len : vl[li].e;
            else {
                float x = text_width(c, f, size, buf + vl[li].s, ed.caret - vl[li].s), w = 0;
                int to = li + (key == K_UP ? -1 : 1);
                if (to < 0) ed.caret = 0; else if (to >= nv) ed.caret = len;
                else { int q = vl[to].s; while (q < vl[to].e) { int nx = utf8_next(buf, q, len); float cw = text_width(c, f, size, buf + q, nx - q); if (w + cw * .5f > x) break; w += cw; q = nx; } ed.caret = q; }
            }
            move = true;
        } else if (multi && key == K_ENTER) edit = replace_sel(buf, cap, &len, "\n", 1);
        else if (key == K_ESC) { ui.focus = 0; k->used = false; }
        else k->used = false;
        if (move && !shift) ed.anchor = ed.caret;
        if (edit) {
            changed = true;
            int now = ed.caret;
            if (ui.time - ed.last_edit > .7 || abs(len - old_len) > 1) { ed.caret = MIN(now, old_len); undo_push(before); ed.caret = now; }     /* group fast typing */
            ed.last_edit = ui.time;
            nv = visual_lines(f, size, buf, len, multi ? in.w : 0, vl, MAXV);
        }
        free(before);
        ed.blink = ui.time;
    }

    clip_push(c, multi ? rect_inset(r, 2, 2) : rect(in.x - 1, r.y, in.w + 2, r.h));
    float th = (float)nv * lh;
    int cl = 0;
    if (foc) for (int j = 0; j < nv; j++) if (ed.caret >= vl[j].s && ed.caret <= vl[j].e) cl = j;
    if (foc) {                                                       /* keep the caret in view */
        float cxp = text_width(c, f, size, buf + vl[cl].s, ed.caret - vl[cl].s);
        if (!multi) { if (cxp - ed.sx > in.w - 2) ed.sx = cxp - in.w + 2; if (cxp - ed.sx < 0) ed.sx = cxp; ed.sx = CLAMP(ed.sx, 0, MAX(0, text_width(c, f, size, buf, len) - in.w + 2)); }
        else {
            if (h.hover && ui.wheel != 0) { ed.sy -= ui.wheel * 42; ui.wheel = 0; }
            else if (changed || ui.time - ed.blink < .02) { float y = (float)cl * lh; if (y < ed.sy) ed.sy = y; if (y + lh > ed.sy + in.h) ed.sy = y + lh - in.h; }
            ed.sy = CLAMP(ed.sy, 0, MAX(0, th - in.h));
        }
        sx = ed.sx; sy = ed.sy;
    }
    float ty = multi ? in.y - sy : r.y + (r.h - lh) * .5f;
    int a = MIN(ed.caret, ed.anchor), b = MAX(ed.caret, ed.anchor);
    for (int j = 0; j < nv; j++) {
        Rect row = rect(in.x - sx + cx0, ty + (float)j * lh, 1e5f, lh);
        if (!clip_visible(c, row)) continue;
        if (foc && b > a && a <= vl[j].e && b >= vl[j].s) {
            float x0 = text_width(c, f, size, buf + vl[j].s, MAX(a, vl[j].s) - vl[j].s), x1 = text_width(c, f, size, buf + vl[j].s, MIN(b, vl[j].e) - vl[j].s);
            fill_rect(c, rect(row.x + x0, row.y + 1, MAX(x1 - x0, b > vl[j].e ? 5.f : 0.f), lh - 2), col_alpha(T.teal, .28f));
        }
        draw_text(c, f, size, row.x, row.y + lh * .5f + size * .345f, buf + vl[j].s, vl[j].e - vl[j].s, T.text);
        if (foc && j == cl) {
            double ph = fmod(ui.time - ed.blink, 1.1);
            if (ph < .6) fill_rect(c, rect(row.x + text_width(c, f, size, buf + vl[j].s, ed.caret - vl[j].s), row.y + 2, 1.5f, lh - 4), T.text);
            ui_wake_in(ph < .6 ? .61 - ph : 1.11 - ph);
        }
    }
    if (!len && hint) draw_label(c, f, size, multi ? rect(in.x, in.y, in.w, lh) : in, hint, flags & TF_CENTER ? 1 : 0, T.faint);
    clip_pop(c);
    return changed;
}

/* ---- popup list and context menu (one can be open at a time) ------------------------------------------- */
static struct {
    u32 id; bool menu, just_opened; Rect anchor; ItemFn item; void *ctx; ItemDrawFn draw; int n, hot, result; u32 result_id;
    char query[64]; Scroll sc; int seen;           /* seen: last frame the owning field was drawn */
} pop;
static const char *list_item(void *ctx, int i) { return ((const char *const *)ctx)[i]; }

bool ui_popup_open(void) { return pop.id != 0; }
bool ui_select(Rect r, u32 id, ItemFn item, void *ctx, int n, int *cur, ItemDrawFn draw) {
    Canvas *c = ui.cv;
    Hit h = ui_hit_focus(r, id);
    bool open = pop.id == id;
    if (h.hover) ui.cursor = CUR_HAND;
    fill_round(c, r, 8, T.raised);
    stroke_round(c, r, 8, open ? 2 : 1, open || h.hover ? T.teal : T.line2);
    Rect in = rect_inset(r, 11, 0);
    draw_icon(c, IC_CHEV_D, in.x + in.w - 14, r.y + (r.h - 16) * .5f, 16, T.dim);
    in.w -= 20;
    if (*cur >= 0 && *cur < n) { if (draw) draw(ctx, *cur, in, false); else draw_label(c, F_UI, 14.5f, in, item(ctx, *cur), 0, T.text); }
    if (h.clicked && !open) {
        const Canvas *k = ui.cv;
        float s0 = k->nxf ? k->xfs[0].s : k->s;
        memset(&pop, 0, sizeof pop);
        pop.id = id; pop.anchor = rect((k->ox + r.x * k->s) / s0, (k->oy + r.y * k->s) / s0, r.w, r.h);
        pop.item = item; pop.draw = draw; pop.hot = *cur; pop.just_opened = true;
        pop.sc.y = pop.sc.target = MAX(0, (float)(*cur - 3) * 32);
    }
    if (pop.id == id) { pop.ctx = ctx; pop.n = n; pop.seen = frame_no; }
    if (pop.result_id == id) { pop.result_id = 0; if (*cur != pop.result) { *cur = pop.result; return true; } }
    return false;
}
bool ui_select_list(Rect r, u32 id, const char *const *items, int n, int *cur) {
    return ui_select(r, id, list_item, (void *)(uintptr_t)items, n, cur, NULL);
}
void ui_menu_open(u32 id, const char *const *items, int n) {
    memset(&pop, 0, sizeof pop);
    pop.id = id; pop.menu = true; pop.just_opened = true; pop.n = n; pop.item = list_item; pop.ctx = (void *)(uintptr_t)items; pop.hot = -1;
    float w = 150;
    for (int i = 0; i < n; i++) w = MAX(w, text_width(ui.cv, F_UI, 14, items[i], -1) + 32);
    pop.anchor = rect(ui.mx, ui.my, w, 0);
}
int ui_menu_result(u32 id) { if (pop.result_id != id) return -1; pop.result_id = 0; return pop.result; }

static void draw_popup(void) {
    if (pop.id && !pop.menu && pop.seen != frame_no) pop.id = 0;         /* its field left the screen, and its list with it */
    if (!pop.id) return;
    Canvas *c = ui.cv;
    const float row = 32;
    bool search = !pop.menu && pop.n > 9;
    int *vis = frame_alloc(sizeof(int) * (size_t)(pop.n + 1)), nv = 0;
    size_t nq = search ? strlen(pop.query) : 0;
    for (int pass = nq ? 0 : 1; pass < 2; pass++) for (int i = 0; i < pop.n; i++) {      /* names that begin with the query come first */
        const char *s = pop.item(pop.ctx, i);
        bool starts = nq && !strncasecmp(s, pop.query, nq);
        if (nq ? (pass ? !starts && str_match(s, pop.query) : starts) : true) vis[nv++] = i;
    }
    float w = MAX(pop.anchor.w, search ? 260.f : 120.f), h = MIN((float)MAX(nv, 1) * row + 10, 340) + (search ? 46 : 0);
    float x = CLAMP(pop.anchor.x, 6, MAX(6, ui.w - w - 6)), y = pop.anchor.y + pop.anchor.h + 5;
    if (y + h > ui.h - 6) y = MAX(6, pop.anchor.y - h - 5);
    Rect box = rect(x, y, w, h);
    ui_layer_begin(2, box, false);
    draw_shadow(c, box, 10, 22, 8, col_alpha(RGB(0), T.shadow * 1.6f));
    fill_round(c, box, 10, T.raised);
    stroke_round(c, box, 10, 1, T.line2);
    Rect in = rect_inset(box, 5, 5);
    if (search) {
        u32 qid = ui_id("popup-search");
        if (pop.just_opened) ui_focus_text(qid, pop.query);
        if (ui_text(cut_top(&in, 36), qid, pop.query, sizeof pop.query, "Search", TF_SEARCH)) { pop.hot = nv ? vis[0] : -1; pop.sc.target = 0; }
        cut_top(&in, 5);
    }
    int at = -1;
    for (int i = 0; i < nv; i++) if (vis[i] == pop.hot) at = i;
    bool moved = false;
    if (ui_key(K_DOWN, 0) && nv) { at = MIN(at + 1, nv - 1); moved = true; }
    if (ui_key(K_UP, 0) && nv)   { at = MAX(at - 1, 0); moved = true; }
    if (moved) { pop.hot = vis[at]; float ty = (float)at * row; if (ty < pop.sc.target) pop.sc.target = ty; if (ty + row > pop.sc.target + in.h) pop.sc.target = ty + row - in.h; }
    bool pick = ui_key(K_ENTER, 0) && at >= 0, close = ui_key(K_ESC, 0);
    u32 sid = ui_id("popup-scroll");
    Rect ct = ui_scroll_begin(in, sid, &pop.sc);
    if (!nv) draw_label(c, F_UI, 14, rect(ct.x + 9, ct.y, ct.w - 18, row), "No matches", 0, T.faint);
    for (int i = 0; i < nv; i++) {
        Rect rr = rect(ct.x, ct.y + (float)i * row, ct.w, row);
        if (!clip_visible(c, rr)) continue;
        Hit ht = ui_hit(rr, hash_bytes(&vis[i], sizeof(int), sid));
        if (ht.hover) { pop.hot = vis[i]; ui.cursor = CUR_HAND; }
        bool hot = vis[i] == pop.hot;
        if (hot) fill_round(c, rr, 7, T.teal_soft);
        Rect t = rect_inset(rr, 9, 0);
        if (pop.draw) pop.draw(pop.ctx, vis[i], t, hot); else draw_label(c, F_UI, 14, t, pop.item(pop.ctx, vis[i]), 0, T.text);
        if (ht.clicked) pick = true;
    }
    ui_scroll_end(in, sid, &pop.sc, (float)nv * row);
    ui_layer_end();
    if ((ui.pressed || ui.rpressed) && !pop.just_opened && !rect_has(box, ui.mx, ui.my)) close = true;
    pop.just_opened = false;
    if (pick && pop.hot >= 0) { pop.result = pop.hot; pop.result_id = pop.id; close = true; ui.animating = true; }
    if (close) { pop.id = 0; if (search) ui.focus = 0; ui.animating = true; }
}

/* ---- scroll areas ------------------------------------------------------------------------------------------- */
Rect ui_scroll_begin(Rect view, u32 id, Scroll *s) {
    float x, y;
    ui_mouse(&x, &y);
    float max = MAX(0, s->content - view.h);
    if (rect_has(view, x, y) && mouse_allowed() && ui.wheel != 0 && max > 0) { s->target -= ui.wheel * 78; ui.wheel = 0; }
    s->target = CLAMP(s->target, 0, max);
    float d = s->target - s->y;
    if (fabsf(d) < .5f) s->y = s->target; else { s->y += d * (1 - expf(-ui.dt * 24)); ui.animating = true; }
    (void)id;
    clip_push(ui.cv, view);
    return rect(view.x, view.y - roundf(s->y), view.w - (max > 0 ? 10 : 0), 1e6f);
}
void ui_scroll_end(Rect view, u32 id, Scroll *s, float used) {
    clip_pop(ui.cv);
    if (fabsf(s->content - used) > .5f) ui.animating = true;            /* the size just changed: settle next frame */
    s->content = used;
    float max = used - view.h;
    if (max <= 0) return;
    float th = MAX(30, view.h * view.h / used), ty = view.y + (view.h - th) * CLAMP(s->y / max, 0.f, 1.f), x, y;
    Rect tr = rect(view.x + view.w - 10, view.y, 10, view.h);
    Hit h = ui_hit(tr, id ^ 0x5C011u);
    ui_mouse(&x, &y);
    static float grab;
    if (h.pressed) grab = y >= ty && y < ty + th ? y - ty : th * .5f;
    if (h.held) s->target = s->y = CLAMP((y - grab - view.y) / (view.h - th), 0.f, 1.f) * max;
    float a = ui_anim(id ^ 0x5C012u, h.hover || h.held ? 1.f : 0.f);
    fill_round(ui.cv, rect(tr.x + 6 - 3 * a, ty + 2, 4 + 3 * a, th - 4), 4, col_mix(T.line2, T.faint, a));
}

/* ---- colour picker ------------------------------------------------------------------------------------------------ */
bool ui_color_picker(Rect r, u32 id, Color *col) {
    static u32 owner; static float H, S, V; static Color last;
    if (owner != id || last != *col) { owner = id; last = *col; col_to_hsv(*col, &H, &S, &V); }
    Canvas *c = ui.cv;
    Rect hue = cut_right(&r, 18), sv = r;
    sv.w -= 10;
    float x, y;
    ui_mouse(&x, &y);
    Hit a = ui_hit(sv, id ^ 1), b = ui_hit(hue, id ^ 2);
    if (a.held) { S = CLAMP((x - sv.x) / sv.w, 0.f, 1.f); V = 1 - CLAMP((y - sv.y) / sv.h, 0.f, 1.f); }
    if (b.held) H = CLAMP((y - hue.y) / hue.h, 0.f, .9999f);
    if (a.hover || b.hover) ui.cursor = CUR_CROSS;
    const int NX = 48, NY = 32;
    for (int j = 0; j < NY; j++) for (int i = 0; i < NX; i++)
        fill_rect(c, rect(sv.x + sv.w * (float)i / (float)NX, sv.y + sv.h * (float)j / (float)NY, sv.w / (float)NX + .6f, sv.h / (float)NY + .6f), col_from_hsv(H, ((float)i + .5f) / (float)NX, 1 - ((float)j + .5f) / (float)NY));
    for (int i = 0; i < 48; i++) fill_rect(c, rect(hue.x, hue.y + hue.h * (float)i / 48.f, hue.w, hue.h / 48.f + .6f), col_from_hsv((float)i / 48.f, .85f, .95f));
    stroke_round(c, sv, 0, 1, T.line2); stroke_round(c, hue, 0, 1, T.line2);
    float px = sv.x + S * sv.w, py = sv.y + (1 - V) * sv.h;
    fill_circle(c, px, py, 8, RGB(0xFFFFFF)); fill_circle(c, px, py, 6, *col);
    fill_round(c, rect(hue.x - 3, hue.y + H * hue.h - 3, hue.w + 6, 6), 3, RGB(0xFFFFFF)); stroke_round(c, rect(hue.x - 3, hue.y + H * hue.h - 3, hue.w + 6, 6), 3, 1, T.text);
    if (!a.held && !b.held) return false;
    *col = last = col_from_hsv(H, S, V);
    return true;
}

/* ---- end of frame: popup, tooltip, toasts, Tab order -------------------------------------------------------------- */
void ui_end(void) {
    Canvas *c = ui.cv;
    draw_popup();
    if (tip_now.text) {
        u32 id = hash_str(tip_now.text, hash_bytes(&tip_now.r, sizeof(Rect), 1));
        if (id != tip_id) { tip_id = id; tip_since = ui.time; }
        if (ui.time - tip_since < .45) ui_wake_in(.46 - (ui.time - tip_since));
        else {
            float w = MIN(300, text_width(c, F_UI, 13, tip_now.text, -1) + .5f), h = draw_wrapped(c, F_UI, 13, 18, rect(0, 0, w, 0), tip_now.text, 0, 0);
            float x = CLAMP(tip_now.r.x + tip_now.r.w * .5f - w * .5f - 9, 6, ui.w - w - 24), y = tip_now.r.y + tip_now.r.h + 7;
            if (y + h + 12 > ui.h) y = tip_now.r.y - h - 19;
            if (tip_now.right) { x = tip_now.r.x + tip_now.r.w + 8; y = tip_now.r.y + (tip_now.r.h - h - 12) * .5f; }
            Rect b = rect(x, y, w + 18, h + 12);
            draw_shadow(c, b, 7, 12, 3, col_alpha(RGB(0), .28f));
            fill_round(c, b, 7, T.dark ? RGB(0xE6EFF0) : RGB(0x0F2429));
            draw_wrapped(c, F_UI, 13, 18, rect(x + 9, y + 6, w + 1, h), tip_now.text, 0, T.dark ? RGB(0x0F2429) : RGB(0xF5F8F8));
        }
    } else tip_id = 0;
    float ty = ui.h - 24;
    for (int i = 0; i < COUNT(toasts); i++) {
        double left = toasts[i].until - ui.time;
        if (left <= 0) continue;
        float a = (float)MIN(1.0, left * 4), w = MIN(ui.w - 60, text_width(c, F_MED, 14, toasts[i].text, -1) + 58);
        Rect b = rect((ui.w - w) * .5f, ty - 42, w, 42);
        draw_shadow(c, b, 10, 18, 5, col_alpha(RGB(0), .3f * a));
        fill_round(c, b, 10, col_alpha(T.dark ? RGB(0xE6EFF0) : RGB(0x0F2429), a));
        Color ic = toasts[i].kind == 1 ? (T.dark ? RGB(0x1B7F54) : RGB(0x5BD69B)) : toasts[i].kind == 2 ? (T.dark ? RGB(0xC2351D) : RGB(0xFF8C75)) : (T.dark ? RGB(0x0E6B75) : RGB(0x7FD6DE));
        draw_icon(c, toasts[i].kind == 1 ? IC_CHECK : toasts[i].kind == 2 ? IC_WARN : IC_INFO, b.x + 14, b.y + 12, 18, col_alpha(ic, a));
        draw_label(c, F_MED, 14, rect(b.x + 42, b.y, b.w - 54, b.h), toasts[i].text, 0, col_alpha(T.dark ? RGB(0x0F2429) : RGB(0xF5F8F8), a));
        ty -= 50;
        if (left < .26) ui.animating = true; else ui_wake_in(left - .25);
    }
    bool back = ui_key(K_TAB, MOD_SHIFT);
    if ((back || ui_key(K_TAB, 0)) && ntab) {
        int i = -1;
        for (int k = 0; k < ntab; k++) if (tab_order[k] == ui.focus) i = k;
        i = back ? (i <= 0 ? ntab - 1 : i - 1) : (i + 1) % ntab;
        ui.focus = tab_order[i]; ui.focus_ring = true; ui.animating = true;
    }
    if (ui.pressed && !ui.active) { ui.active = 0xFFFFFFFF; ui.focus = 0; }     /* pressed on nothing */
    if (!ui.down) ui.active = 0;
    ui.pressed = ui.released = ui.rpressed = false; ui.wheel = ui.wheelx = 0; ui.nkeys = 0; ui.clicks = 0; ui.drop = NULL;
    plat_cursor(ui.cursor);
}
