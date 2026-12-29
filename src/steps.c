/* steps.c - the form screens: Start, Stack, Abilities, Brand, Details, Ship. */
#include "app.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* ---- form helpers --------------------------------------------------------------------------------------
 * A column is a Rect whose top is cut off piece by piece; what is left is where the next row goes. */
void form_section(Rect *col, const char *title, const char *sub) {
    cut_top(col, 14);
    Rect t = cut_top(col, 26);
    draw_text(ui.cv, F_SEMI, 18, t.x, t.y + 19, title, -1, T.text);
    if (sub) { float h = draw_wrapped(ui.cv, F_UI, 14, 20, rect(col->x, col->y, MIN(col->w, 620), 0), sub, 0, T.dim); cut_top(col, h); }
    cut_top(col, 12);
}
void form_label(Rect *col, const char *label) { draw_label(ui.cv, F_MED, 13.5f, cut_top(col, 22), label, 0, T.dim); }
bool form_text(Rect *col, const char *label, char *buf, int cap, const char *hint, int flags) {
    if (label) form_label(col, label);
    bool ch = ui_text(cut_top(col, flags & TF_MULTI ? 96 : 38), ui_id(tf("field:%s", label ? label : hint)), buf, cap, hint, flags);
    cut_top(col, 14);
    return ch;
}
bool form_number(Rect r, u32 id, float *v) {
    static char buf[24]; static u32 owner;                                 /* text while typing, number otherwise */
    char shown[24];
    snprintf(shown, sizeof shown, "%.0f", *v);
    bool foc = ui.focus == id;
    if (foc && owner != id) { owner = id; STR_SET(buf, shown); }
    if (!foc && owner == id) owner = 0;
    char *b = owner == id ? buf : shown;
    if (ui_text(r, id, b, sizeof buf, "0", 0)) { if (b == shown) { STR_SET(buf, shown); owner = id; } *v = (float)atof(b); return true; }
    if (foc) { if (ui_key(K_UP, 0)) { *v += 1; owner = 0; return true; } if (ui_key(K_DOWN, 0)) { *v -= 1; owner = 0; return true; } }
    return false;
}
/* Splits a row into two columns when there is room. */
static bool two_columns(Rect *col, Rect *a, Rect *b) {
    *a = *col; *b = *col;
    if (col->w < 520) return false;
    a->w = (col->w - 18) * .5f; b->x += a->w + 18; b->w = a->w;
    return true;
}
/* A selectable card. Returns true when it was clicked. */
static bool choice(Rect r, u32 id, bool on, const char *icon, const char *badge, const char *name, const char *blurb, bool enabled) {
    Canvas *c = ui.cv;
    Hit h = {0};
    if (enabled) h = ui_hit_focus(r, id);
    float a = ui_anim(id, on ? 1.f : 0.f), hot = ui_anim(id ^ 0xC0, h.hover ? 1.f : 0.f), op = enabled ? 1.f : .45f;
    if (h.hover) ui.cursor = CUR_HAND;
    fill_round(c, r, 10, col_mix(col_mix(T.panel, T.raised, hot), T.teal_soft, a * .8f));
    stroke_round(c, r, 10, on ? 2 : 1, col_mix(col_mix(T.line, T.line2, hot), T.teal, a));
    float x = r.x + 13, ty = r.y + (blurb ? 10 : (r.h - 22) * .5f);
    if (badge) { Rect q = rect(x, r.y + (r.h - 32) * .5f, 38, 32); fill_round(c, q, 7, col_alpha(on ? T.teal : T.sunken, op)); if (!on) stroke_round(c, q, 7, 1, T.line); draw_label(c, F_CODEB, 13, q, badge, 1, on ? T.on_teal : col_alpha(T.text, op)); x += 50; }
    else if (icon) { draw_icon(c, icon, x, r.y + (r.h - 22) * .5f, 22, col_alpha(on ? T.teal : T.dim, op)); x += 34; }
    float w = r.x + r.w - 12 - x;
    draw_label(c, F_MED, 15, rect(x, ty, w, 22), name, 0, col_alpha(T.text, op));
    if (blurb) draw_label(c, F_UI, 13, rect(x, ty + 21, w, 19), blurb, 0, col_alpha(T.dim, op));
    return h.clicked;
}
/* Lays out n equal cards; cell(i) returns the rectangle of card i. */
typedef struct { float x, y, w, h, gap; int cols; } Grid;
static Grid grid(Rect *col, int n, float min_w, float h, float gap) {
    Grid g = {col->x, col->y, 0, h, gap, MAX(1, (int)((col->w + gap) / (min_w + gap)))};
    g.w = (col->w - gap * (float)(g.cols - 1)) / (float)g.cols;
    int rows = (n + g.cols - 1) / g.cols;
    cut_top(col, (float)rows * (h + gap));
    return g;
}
static Rect cell(const Grid *g, int i) { return rect(g->x + (float)(i % g->cols) * (g->w + g->gap), g->y + (float)(i / g->cols) * (g->h + g->gap), g->w, g->h); }

static Scroll scrolls[STEP_COUNT];
static Rect page_begin(Rect r, Rect *view) {
    *view = r;
    float pad = r.w > 700 ? 36 : 20;
    Rect ct = ui_scroll_begin(r, 700 + (u32)A.step, &scrolls[A.step]);
    ct = rect(ct.x + pad, ct.y + 26, MIN(ct.w - 2 * pad, 1180), ct.h);
    return ct;
}
/* The way forward at the bottom of each form screen. */
static void page_end(Rect view, Rect col, const char *next) {
    if (next) {
        cut_top(&col, 16);
        fill_rect(ui.cv, rect(col.x, col.y, col.w, 1), T.line);
        cut_top(&col, 18);
        Rect row = cut_top(&col, 40);
        if (A.step > 0 && ui_button(cut_left(&row, 100), "Back", NULL, BTN_GHOST, true)) app_go(A.step - 1);
        float w = text_width(ui.cv, F_MED, 14, next, -1) + 66;
        if (ui_button(cut_right(&row, w), next, IC_RIGHT, BTN_NORMAL, true)) app_go(A.step + 1);
    }
    ui_scroll_end(view, 700 + (u32)A.step, &scrolls[A.step], col.y + 32 - (view.y - roundf(scrolls[A.step].y)));
}

/* ---- Start: examples with real thumbnails ------------------------------------------------------------------- */
static Image thumbs[32];
void thumbs_forget(void) { for (int i = 0; i < COUNT(thumbs); i++) { free(thumbs[i].px); thumbs[i] = (Image){0}; } }
/* Renders the finished app of an example with the same code as the designer, off screen. */
static void make_thumb(int i, float w, float h) {
    float s = ui.cv->nxf ? ui.cv->xfs[0].s : ui.cv->s;
    Image im = {.w = (int)(w * s), .h = (int)(h * s)};
    im.px = xcalloc((size_t)im.w * (size_t)im.h, 4);
    Project p = {0}; Preview v; Canvas cv, *keep = ui.cv; float mx = ui.mx; bool anim = ui.animating;
    project_example(&p, i);
    preview_init(&v, false); v.thumb = true;
    canvas_begin(&cv, im.px, im.w, im.h, s);
    ui.cv = &cv; ui.mx = -1e5f;
    for (int pass = 0; pass < 2; pass++) { fill_rect(&cv, rect(0, 0, w, h), T.sunken); preview_draw(&v, &p, rect(0, 0, w, h)); }      /* the first pass measures */
    ui.cv = keep; ui.mx = mx; ui.animating = anim;
    project_free(&p);
    for (int k = 0; k < im.w * im.h; k++) im.px[k] |= 0xFF000000u;
    thumbs[i] = im;
}
void step_start(Rect r) {
    static char query[64]; static int kind = -1;
    Canvas *c = ui.cv;
    Rect view, col = page_begin(r, &view);
    cut_top(&col, ui_heading(col, "What are you making?", "Start from a finished example and change everything, or begin with an empty project. Nothing is final: every choice can be revisited."));
    Rect bar = cut_top(&col, 38);
    ui_text(cut_left(&bar, MIN(280, bar.w * .4f)), ui_id("search"), query, sizeof query, "Search examples", TF_SEARCH);
    cut_left(&bar, 14);
    static const char *const tabs[] = {"All", "Website", "Desktop", "Everywhere", "Terminal", "Command"};
    kind = ui_segments(rect(bar.x, bar.y, MIN(bar.w, 560), 38), "kinds", tabs, 6, kind + 1) - 1;
    cut_top(&col, 20);

    int list[32], n = 0;
    for (int i = 0; i < NEXAMPLES; i++) { const Example *x = &EXAMPLES[i]; if ((kind < 0 || x->kind == kind) && str_match(tf("%s %s %s %s %s %s", x->name, x->blurb, KINDS[x->kind].name, LANGS[x->lang].name, x->features, x->abilities), query)) list[n++] = i; }
    float th = 158;
    Grid g = grid(&col, n, 250, th + 74, 18);
    bool made = false;
    for (int k = 0; k < n; k++) {
        int i = list[k]; const Example *x = &EXAMPLES[i];
        Rect b = cell(&g, k);
        if (!clip_visible(c, b)) continue;
        Hit h = ui_hit_focus(b, ui_id(x->name));
        float hot = ui_anim(ui_id(x->name), h.hover ? 1.f : 0.f);
        if (h.hover) ui.cursor = CUR_HAND;
        if (hot > 0) draw_shadow(c, b, 12, 18, 6, col_alpha(RGB(0), T.shadow * hot));
        fill_round(c, b, 12, T.panel);
        Rect t = rect(b.x + 1, b.y + 1, b.w - 2, th);
        int want = (int)(t.w * (c->nxf ? c->xfs[0].s : c->s));
        if ((!thumbs[i].px || abs(thumbs[i].w - want) > 2) && !made) { free(thumbs[i].px); make_thumb(i, t.w, th); made = ui.animating = true; }         /* one per frame keeps the window responsive */
        if (thumbs[i].px) draw_image(c, &thumbs[i], t, 11); else { fill_round(c, t, 11, T.sunken); ui.animating = true; }
        fill_rect(c, rect(b.x, b.y + th - 8, b.w, 9), T.panel); fill_rect(c, rect(b.x, b.y + th - 8, b.w, 1), T.line);
        stroke_round(c, b, 12, hot > .5f ? 2 : 1, col_mix(T.line, T.teal, hot));
        draw_label(c, F_SEMI, 15.5f, rect(b.x + 14, b.y + th + 4, b.w - 28, 22), x->name, 0, T.text);
        draw_label(c, F_UI, 13, rect(b.x + 14, b.y + th + 25, b.w - 28, 18), x->blurb, 0, T.dim);
        draw_label(c, F_UI, 12.5f, rect(b.x + 14, b.y + th + 45, b.w - 28, 18), tf("%s, %s", KINDS[x->kind].name, LANGS[x->lang].name), 0, T.faint);
        if (h.clicked) {
            project_example(&A.p, i);
            A.view.page = A.mini.page = 0; A.view.sel = 0; A.view.zoom = 0; A.path[0] = 0; A.over_rev++; editor_free(&A.ed);
            app_go(STEP_STACK);
            ui_toast(1, "%s loaded. Ctrl+Z brings the previous project back.", x->name);
        }
    }
    if (!n) { draw_label(c, F_UI, 15, cut_top(&col, 60), "No example matches. Start with an empty project below and add what you need.", 0, T.dim); }
    form_section(&col, "Start empty", NULL);
    Grid e = grid(&col, KIND_COUNT, 310, 58, 12);
    for (int i = 0; i < KIND_COUNT; i++) if (choice(cell(&e, i), ui_id(KINDS[i].id), false, KINDS[i].icon, NULL, KINDS[i].name, KINDS[i].blurb, true)) {
        project_free(&A.p); project_init(&A.p); project_set_kind(&A.p, i);
        A.view.page = A.mini.page = 0; A.view.sel = 0; A.path[0] = 0; A.over_rev++; editor_free(&A.ed);
        app_go(STEP_STACK);
    }
    page_end(view, col, NULL);
}

/* ---- Stack --------------------------------------------------------------------------------------------------------- */
static void version_row(Rect *col, const char *label, const Version *v, int n, int *cur) {
    if (n < 2 || !v[0].ver[0]) return;
    form_label(col, label);
    const char *items[6];
    for (int i = 0; i < n; i++) items[i] = v[i].ver;
    *cur = ui_segments(rect(col->x, col->y, MIN(col->w, 96.f * (float)n), 38), label, items, n, CLAMP(*cur, 0, n - 1));
    if (v[*cur].note && col->w > 96.f * (float)n + 120) draw_label(ui.cv, F_UI, 13.5f, rect(col->x + 96.f * (float)n + 14, col->y, col->w - 96.f * (float)n - 14, 38), v[*cur].note, 0, T.dim);
    cut_top(col, 38 + 14);
}
void step_stack(Rect r) {
    static const char *const badge[LANG_COUNT] = {"Py", "JS", "TS", "Go", "Rs", "Ja", "PHP", "C", "C++"};
    Project *p = &A.p;
    Rect view, col = page_begin(r, &view);
    cut_top(&col, ui_heading(col, "Pick the technology", "CTapJ writes the same app in any of these languages. Switch as often as you like: the design and the texts stay."));
    form_section(&col, "Kind of app", NULL);
    Grid g = grid(&col, KIND_COUNT, 250, 58, 10);
    for (int i = 0; i < KIND_COUNT; i++) if (choice(cell(&g, i), ui_id(KINDS[i].id), p->kind == i, KINDS[i].icon, NULL, KINDS[i].name, KINDS[i].blurb, true) && p->kind != i) { project_set_kind(p, i); A.view.page = A.mini.page = 0; A.view.sel = 0; }

    form_section(&col, "Language", NULL);
    g = grid(&col, LANG_COUNT, 250, 58, 10);
    for (int i = 0; i < LANG_COUNT; i++) if (choice(cell(&g, i), ui_id(LANGS[i].id), p->lang == i, NULL, badge[i], LANGS[i].name, p->kind == KIND_GUI ? LANGS[i].gui : LANGS[i].blurb, true) && p->lang != i) {
        p->lang = i; p->lang_ver = 0;
        if (p->nover) ui_toast(0, "Files you edited stay in the project. Remove them in Code if they belong to the old language.");
    }
    cut_top(&col, 6);
    version_row(&col, "Version", LANGS[p->lang].v, LANGS[p->lang].nv, &p->lang_ver);
    Rect note = rect(col.x, col.y, col.w, 0);
    float h = draw_wrapped(ui.cv, F_UI, 13.5f, 20, rect(note.x + 26, note.y, note.w - 26, 0), tf("To run the finished app you need %s.", LANGS[p->lang].needs), 0, T.dim);
    draw_icon(ui.cv, IC_INFO, note.x, note.y + 1, 18, T.teal);
    cut_top(&col, h + 14);

    bool web = p->kind == KIND_WEB || p->kind == KIND_MULTI;
    if (web) {
        form_section(&col, "Database", uses_data(p) || uses_auth(p) ? "Tables, queries and a schema file are written for the one you choose." : "Your app stores nothing yet. The choice takes effect when you add accounts or records in the next step.");
        g = grid(&col, DB_COUNT, 250, 58, 10);
        for (int i = 0; i < DB_COUNT; i++) if (choice(cell(&g, i), ui_id(DBS[i].id), p->db == i, IC_DB, NULL, DBS[i].name, DBS[i].blurb, true) && p->db != i) { p->db = i; p->db_ver = 0; p->db_port = DBS[i].port; STR_SET(p->db_user, DBS[i].user); }
        cut_top(&col, 6);
        version_row(&col, "Database version", DBS[p->db].v, DBS[p->db].nv, &p->db_ver);
    }
    if (web || p->kind == KIND_CLI) {
        form_section(&col, "Settings file", "Where the finished app reads its options from.");
        p->cfg = ui_segments(rect(col.x, col.y, MIN(col.w, 560), 38), "cfg", CFG_NAMES, CFG_COUNT, p->cfg);
        cut_top(&col, 52);
    }
    form_section(&col, "Runs on", "Start scripts, build scripts and the build pipeline cover every system you tick.");
    static const char *const os[3] = {"Linux", "macOS", "Windows"}, *const cpu[3][2] = {{"x86-64", "ARM64"}, {"Intel", "Apple silicon"}, {"x86-64", "ARM64"}};
    g = grid(&col, 3, 200, 104, 10);
    for (int i = 0; i < 3; i++) {
        Rect b = cell(&g, i);
        fill_round(ui.cv, b, 10, T.panel); stroke_round(ui.cv, b, 10, 1, T.line);
        draw_label(ui.cv, F_SEMI, 15, rect(b.x + 14, b.y + 8, b.w - 28, 24), os[i], 0, T.text);
        for (int k = 0; k < 2; k++) {
            u32 bit = 1u << (i * 2 + k); bool on = p->targets & bit;
            ui_push_id(bit);
            if (ui_check(rect(b.x + 14, b.y + 38 + (float)k * 28, b.w - 28, 26), cpu[i][k], &on)) { if ((p->targets ^ bit) & 63) p->targets ^= bit; else ui_toast(0, "At least one system has to stay selected"); }
            ui_pop_id();
        }
    }
    page_end(view, col, "Next: Abilities");
}

/* ---- Abilities ------------------------------------------------------------------------------------------------------------ */
static bool ability_row(Rect r, u32 id, const char *icon, const char *name, const char *blurb, bool *on, bool enabled) {
    bool was = *on;
    if (choice(r, id, *on, icon, NULL, name, blurb, enabled)) *on = !*on;
    if (*on) { fill_circle(ui.cv, r.x + r.w - 20, r.y + 20, 9, T.teal); draw_icon(ui.cv, IC_CHECK, r.x + r.w - 27, r.y + 13, 14, T.on_teal); }
    return *on != was;
}
static void clean_name(char *s) { for (char *q = s; *q; q++) { if (*q >= 'A' && *q <= 'Z') *q = (char)(*q + 32); else if (!((*q >= 'a' && *q <= 'z') || (*q >= '0' && *q <= '9' && q > s))) *q = '_'; } }
static void add_field(Collection *k) {
    Field *f = &k->f[k->nf];
    *f = (Field){.type = FT_TEXT};
    for (int n = k->nf + 1;; n++) {                    /* after removing one, "field_3" may still be there */
        STR_SET(f->name, tf("field_%d", n));
        int i = 0;
        while (i < k->nf && !str_eq(k->f[i].name, f->name)) i++;
        if (i == k->nf) break;
    }
    k->nf++;
}
static void collections(Rect *col) {
    Project *p = &A.p; Canvas *c = ui.cv;
    form_section(col, "What it stores", "Each kind of record becomes a table with forms, an API and access rules.");
    for (int i = 0; i < p->ncoll; i++) {
        Collection *k = &p->coll[i];
        ui_push_id(3000 + (u32)i);
        bool narrow = col->w < 560;
        float h = 62 + (narrow ? 44.f : 0.f) + 40.f * (float)k->nf + 46;
        Rect b = cut_top(col, h), in = rect_inset(b, 14, 12);
        fill_round(c, b, 10, T.panel); stroke_round(c, b, 10, 1, T.line);
        Rect top = cut_top(&in, 38);
        bool gone = ui_icon_btn(cut_right(&top, 36), IC_TRASH, "Remove this kind of record", false);
        if (narrow) { ui_text(top, ui_id("label"), k->label, sizeof k->label, "Name", 0); cut_top(&in, 6); top = cut_top(&in, 38); }
        else { ui_text(cut_left(&top, MIN(200, top.w * .32f)), ui_id("label"), k->label, sizeof k->label, "Name", 0); cut_left(&top, 14); }
        float half = (top.w - 12) * .5f;
        Rect ra = cut_left(&top, half); cut_left(&top, 12); Rect rb = cut_left(&top, half);
        draw_label(c, F_UI, 13, cut_left(&ra, 36), "Read", 0, T.dim); ui_select_list(ra, ui_id("read"), ACCESS_NAMES, ACC_COUNT, &k->read);
        draw_label(c, F_UI, 13, cut_left(&rb, 32), "Add", 0, T.dim); ui_select_list(rb, ui_id("create"), ACCESS_NAMES, ACC_COUNT, &k->create);
        cut_top(&in, 10);
        for (int f = 0; f < k->nf; f++) {
            Rect row = cut_top(&in, 40); row.h = 34;
            ui_push_id((u32)f);
            if (ui_icon_btn(cut_right(&row, 34), IC_X, "Remove this field", false)) { memmove(k->f + f, k->f + f + 1, sizeof(Field) * (size_t)(k->nf - f - 1)); k->nf--; ui_pop_id(); break; }
            cut_right(&row, 8);
            ui_check(cut_right(&row, 96), "Required", &k->f[f].required);
            cut_right(&row, 12);
            ui_select_list(cut_right(&row, MIN(150, row.w * .4f)), ui_id("type"), FIELD_NAMES, FT_COUNT, &k->f[f].type);
            cut_right(&row, 8);
            if (ui_text(row, ui_id("name"), k->f[f].name, sizeof k->f[f].name, "field_name", TF_MONO)) clean_name(k->f[f].name);
            ui_pop_id();
        }
        Rect foot = cut_top(&in, 34);
        if (ui_button(cut_left(&foot, 112), "Add field", IC_PLUS, BTN_GHOST, k->nf < COUNT(k->f))) add_field(k);
        bool shown = false;
        for (int q = 0; q < p->nblocks; q++) shown |= str_eq(p->blocks[q].bind, k->name);
        if (!shown && ui_button(cut_left(&foot, 150), "Make a page for it", NULL, BTN_GHOST, true)) {
            int g = page_add(p, k->label, -1);
            Block *l = block_add(p, B_LIST, g, -1); STR_SET(l->title, k->label); STR_SET(l->bind, k->name);
            Block *f = block_add(p, B_FORM, g, -1); STR_SET(f->title, "Add one"); STR_SET(f->bind, k->name);
            ui_toast(1, "The page %s was added", p->pages[g].title);
        }
        cut_top(col, 12);
        ui_pop_id();
        if (gone) { coll_remove(p, i); break; }
    }
    Rect row = cut_top(col, 40);
    if (ui_button(cut_left(&row, 200), "Add a kind of record", IC_PLUS, BTN_NORMAL, p->ncoll < MAX_COLL)) {
        Collection *k = coll_add(p, "Records", -1);
        if (k) { k->f[0] = (Field){.name = "title", .type = FT_TEXT, .required = true}; k->f[1] = (Field){.name = "details", .type = FT_LONG}; k->nf = 2; }
    }
}
void step_abilities(Rect r) {
    static char query[64];
    Project *p = &A.p;
    bool web = p->kind == KIND_WEB || p->kind == KIND_MULTI, term = p->kind == KIND_TUI || p->kind == KIND_CLI;
    Rect view, col = page_begin(r, &view);
    cut_top(&col, ui_heading(col, "What should it be able to do?", web ? "Tick a feature and its pages, tables and forms appear. Untick it and they are gone." : "Each ability is finished, working code. Tick what you need and add your own later."));
    ui_text(rect(col.x, col.y, MIN(col.w, 320), 38), ui_id("search"), query, sizeof query, "Search abilities", TF_SEARCH);
    cut_top(&col, 44);
    if (web) {
        int list[FEAT_COUNT], n = 0;
        for (int i = 0; i < FEAT_COUNT; i++) if (str_match(tf("%s %s", FEATURES[i].name, FEATURES[i].blurb), query)) list[n++] = i;
        if (n) form_section(&col, "Site features", NULL);
        Grid g = grid(&col, n, 250, 58, 10);
        for (int k = 0; k < n; k++) { int i = list[k]; bool on = p->features[i]; if (ability_row(cell(&g, k), ui_id(FEATURES[i].id), FEATURES[i].icon, FEATURES[i].name, FEATURES[i].blurb, &on, true)) feature_set(p, i, on); }
    }
    const char *seen[16]; int groups = 0;                                 /* the groups in catalogue order */
    for (int i = 0; i < NABILITIES; i++) { bool old = false; for (int k = 0; k < groups; k++) old |= str_eq(seen[k], ABILITIES[i].group); if (!old && groups < COUNT(seen)) seen[groups++] = ABILITIES[i].group; }
    bool any_local = false;
    for (int q = 0; q < groups; q++) {
        int list[MAX_ABIL], n = 0;
        for (int i = 0; i < NABILITIES; i++) if (str_eq(ABILITIES[i].group, seen[q]) && str_match(tf("%s %s %s", ABILITIES[i].name, ABILITIES[i].blurb, seen[q]), query)) list[n++] = i;
        if (!n) continue;
        form_section(&col, seen[q], NULL);
        Grid g = grid(&col, n, 250, 58, 10);
        for (int k = 0; k < n; k++) {
            int i = list[k]; bool on = p->abil[i], ok = !(p->kind == KIND_WEB && ABILITIES[i].local);
            any_local |= !ok;
            Rect b = cell(&g, k);
            if (ability_row(b, ui_id(ABILITIES[i].id), ABILITIES[i].icon, ABILITIES[i].name, ABILITIES[i].blurb, &on, ok)) ability_set(p, i, on);
            if (!ok) ui_tip(b, "Works on files or the network of its machine, so it is not offered for public websites. Choose Everywhere, Desktop or Terminal to use it.");
        }
    }
    if (term) {
        form_section(&col, "Your own commands", "A command of your own starts as a text template: {name} inserts a value the user enters. Its code is one function you can extend in the Code step.");
        int idx[256], n = page_blocks(p, 0, idx, 256);
        for (int i = 0; i < n; i++) {
            Block *b = &p->blocks[idx[i]];
            if (!str_eq(b->bind, "custom")) continue;
            ui_push_id(b->id);
            Rect box = cut_top(&col, 190), in = rect_inset(box, 14, 12);
            fill_round(ui.cv, box, 10, T.panel); stroke_round(ui.cv, box, 10, 1, T.line);
            Rect a = cut_top(&in, 38); bool gone = ui_icon_btn(cut_right(&a, 36), IC_TRASH, "Remove this command", false); cut_right(&a, 8);
            ui_text(cut_left(&a, a.w * .36f), ui_id("t"), b->title, sizeof b->title, "Name", 0); cut_left(&a, 10); ui_text(a, ui_id("d"), b->text, sizeof b->text, "What it does", 0);
            cut_top(&in, 8); form_label(&in, "Output"); ui_text(cut_top(&in, 38), ui_id("o"), b->link, sizeof b->link, "Hello {name}", TF_MONO);
            cut_top(&in, 8); Rect q = cut_top(&in, 38); draw_label(ui.cv, F_UI, 13.5f, cut_left(&q, 64), "Asks for", 0, T.dim);
            char ask[32]; STR_SET(ask, item_part(b, 0, 1));
            if (ui_text(q, ui_id("p"), ask, sizeof ask, "Name", 0)) { char nm[32]; STR_SET(nm, ask); clean_name(nm); STR_SET(b->items, ask[0] ? tf("%s|%s|text|", nm, ask) : ""); }
            ui_pop_id(); cut_top(&col, 12);
            if (gone) { block_remove(p, b->id); break; }
        }
        Rect row = cut_top(&col, 40);
        if (ui_button(cut_left(&row, 170), "Add a command", IC_PLUS, BTN_NORMAL, true)) { Block *b = block_add(p, B_COMMAND, 0, -1); int k = command_number(p); STR_SET(b->title, tf("Command %d", k)); STR_SET(b->name, tf("command-%d", k)); }
    }
    if (any_local && !query[0]) { cut_top(&col, 6); draw_label(ui.cv, F_UI, 13.5f, cut_top(&col, 24), "Greyed-out abilities need access to a computer's own files or network.", 0, T.faint); }
    if (web && !query[0]) collections(&col);
    page_end(view, col, "Next: Brand");
}

/* ---- Brand ------------------------------------------------------------------------------------------------------------------------ */
static const char *color_name(void *ctx, int i) { (void)ctx; return COLORS[i].name; }
static void color_row(void *ctx, int i, Rect r, bool hot) { (void)ctx; (void)hot; Rect s = rect(r.x, r.y + (r.h - 18) * .5f, 26, 18); fill_round(ui.cv, s, 5, RGB(COLORS[i].rgb)); stroke_round(ui.cv, s, 5, 1, T.line2); draw_label(ui.cv, F_UI, 14, rect(r.x + 36, r.y, r.w - 36, r.h), COLORS[i].name, 0, T.text); }
static const char *font_name(void *ctx, int i) { (void)ctx; return FONTS[i].name; }
static void font_row(void *ctx, int i, Rect r, bool hot) {
    static const char *const cls[] = {"Sans", "Serif", "Geometric", "Code", "Display"};
    (void)ctx; (void)hot;
    draw_label(ui.cv, F_UI, 12, rect(r.x + r.w - 76, r.y, 76, r.h), cls[FONTS[i].cls], 2, T.faint);
    draw_label(ui.cv, font_for(FONTS[i].name, false), 16, rect(r.x, r.y, r.w - 80, r.h), FONTS[i].name, 0, T.text);
}
/* One colour: swatch that opens the picker, hex field, searchable list of names. */
static void color_field(Rect *col, const char *label, Color *v) {
    static u32 open;
    Canvas *c = ui.cv;
    u32 id = ui_id(label);
    ui_push_id(id);
    form_label(col, label);
    Rect row = cut_top(col, 38), sw = cut_left(&row, 44);
    Hit h = ui_hit_focus(sw, id);
    if (h.hover) ui.cursor = CUR_HAND;
    fill_round(c, sw, 8, *v); stroke_round(c, sw, 8, open == id ? 2 : 1, open == id ? T.teal : T.line2);
    ui_tip(sw, open == id ? "Close the picker" : "Open the colour picker");
    if (h.clicked) open = open == id ? 0 : id;
    cut_left(&row, 8);
    static char hx[16]; static u32 own; char cur[16];
    snprintf(cur, sizeof cur, "#%06X", *v & 0xFFFFFF);
    u32 tid = ui_id("hex"); bool foc = ui.focus == tid;
    if (foc && own != tid) { own = tid; STR_SET(hx, cur); }
    if (!foc && own == tid) own = 0;
    char *b = own == tid ? hx : cur; Color parsed;
    if (ui_text(cut_left(&row, 96), tid, b, sizeof hx, "#000000", TF_MONO)) { if (b == cur) { STR_SET(hx, cur); own = tid; } bool ok; Color nm = named_color(b, &ok); if (col_parse(b, &parsed)) *v = parsed; else if (ok) *v = nm; }
    cut_left(&row, 8);
    int pick = -1; for (int i = 0; i < NCOLORS; i++) if (RGB(COLORS[i].rgb) == *v) pick = i;
    if (ui_select(row, ui_id("name"), color_name, NULL, NCOLORS, &pick, color_row) && pick >= 0) *v = RGB(COLORS[pick].rgb);
    if (pick < 0) draw_label(c, F_UI, 14, rect_inset(row, 11, 0), "Pick by name", 0, T.faint);
    cut_top(col, 10);
    if (open == id) { ui_color_picker(cut_top(col, 170), id ^ 0x77, v); cut_top(col, 12); }
    ui_pop_id();
}
void step_brand(Rect r) {
    Project *p = &A.p; Canvas *c = ui.cv;
    Rect view, col = page_begin(r, &view), a, b;
    cut_top(&col, ui_heading(col, "Make it yours", "Name, logo, colours and type. They go into every page, window, icon and start-up message."));
    form_text(&col, "Name", p->name, sizeof p->name, "My App", 0);
    form_text(&col, "Slogan", p->tagline, sizeof p->tagline, "Say what it does in one line", 0);

    form_section(&col, "Logo", NULL);
    Rect row = cut_top(&col, 112), box = cut_left(&row, 112);
    static Image lg; static u32 lk;
    u32 k = hash_str(p->name, hash_str(p->logo, hash_str(p->font_head, p->primary ^ p->accent * 3)));
    if (k != lk) { free(lg.px); lg = gen_logo(p, 224); lk = k; }
    fill_round(c, box, 12, T.raised); stroke_round(c, box, 12, 1, T.line);
    draw_image(c, &lg, rect_inset(box, 14, 14), 4);
    cut_left(&row, 18);
    draw_wrapped(c, F_UI, 14, 20, rect(row.x, row.y + 4, MIN(row.w, 420), 0), p->logo[0] ? "Your picture is used as the logo, the app icon and the browser icon." : "This one is drawn from your name and colours. Upload your own, or drop a picture anywhere on this window.", 0, T.dim);
    Rect br = rect(row.x, row.y + 66, 150, 38);
    if (ui_button(br, "Upload logo", IC_UPLOAD, BTN_NORMAL, true)) { A.picture_for = 0; dialog_open(DLG_LOGO, "Choose a logo", "", "png jpg jpeg svg bmp"); }
    if (p->logo[0] && ui_button(rect(br.x + 160, br.y, 150, 38), "Use the drawn one", NULL, BTN_GHOST, true)) p->logo[0] = 0;

    form_section(&col, "Colours", "Start from a set, then change any of the four.");
    Grid g = grid(&col, NPALETTES, 128, 62, 10);
    for (int i = 0; i < NPALETTES; i++) {
        const Palette *q = &PALETTES[i]; Rect cr = cell(&g, i);
        bool on = p->primary == RGB(q->primary) && p->accent == RGB(q->accent) && p->bg == RGB(q->bg) && p->fg == RGB(q->fg);
        Hit h = ui_hit_focus(cr, ui_id(q->name));
        if (h.hover) ui.cursor = CUR_HAND;
        fill_round(c, cr, 9, RGB(q->bg));
        for (int s = 0; s < 3; s++) fill_circle(c, cr.x + 20 + (float)s * 21, cr.y + 21, 8.5f, RGB(s == 0 ? q->primary : s == 1 ? q->accent : q->fg));
        draw_label(c, F_MED, 12.5f, rect(cr.x + 11, cr.y + 36, cr.w - 18, 20), q->name, 0, RGB(q->fg));
        stroke_round(c, cr, 9, on ? 2.5f : 1, on ? T.teal : h.hover ? T.faint : T.line2);
        if (h.clicked) { p->primary = RGB(q->primary); p->accent = RGB(q->accent); p->bg = RGB(q->bg); p->fg = RGB(q->fg); }
    }
    cut_top(&col, 8);
    bool two = two_columns(&col, &a, &b);
    color_field(&a, "Main colour", &p->primary); if (!two) b = a;
    color_field(&b, "Accent", &p->accent); if (!two) a = b;
    color_field(&a, "Background", &p->bg); if (!two) b = a;
    color_field(&b, "Text", &p->fg);
    cut_top(&col, MAX(a.y, b.y) - col.y);
    float cr = col_contrast(p->fg, p->bg), cp = col_contrast(p->primary, p->bg);
    if (cr < 4.5f || cp < 2.f) {
        Rect w = cut_top(&col, 36); draw_icon(c, IC_WARN, w.x, w.y + 8, 18, T.warn);
        draw_label(c, F_UI, 14, rect(w.x + 28, w.y, w.w - 170, w.h), cr < 4.5f ? tf("Text on this background is hard to read (contrast %.1f, aim for 4.5).", cr) : "The main colour almost disappears on this background.", 0, T.text);
        if (cr < 4.5f && ui_button(cut_right(&w, 120), "Fix text", NULL, BTN_NORMAL, true)) p->fg = col_luma(p->bg) > .5f ? RGB(0x14181A) : RGB(0xF2F5F5);
        cut_top(&col, 8);
    }
    form_section(&col, "Type", tf("%d fonts: a built-in catalogue plus everything installed on this computer.", NFONTS));
    two = two_columns(&col, &a, &b);
    int fh = font_index(p->font_head), fb = font_index(p->font_body);
    form_label(&a, "Headings"); if (ui_select(cut_top(&a, 40), ui_id("fh"), font_name, NULL, NFONTS, &fh, font_row)) STR_SET(p->font_head, FONTS[fh].name);
    if (!two) { b = a; cut_top(&b, 12); }
    form_label(&b, "Body text"); if (ui_select(cut_top(&b, 40), ui_id("fb"), font_name, NULL, NFONTS, &fb, font_row)) STR_SET(p->font_body, FONTS[fb].name);
    cut_top(&col, b.y - col.y + 10);
    /* Be open about what the preview can show. Four families are built in and therefore always exact. */
    bool site = p->kind == KIND_WEB || p->kind == KIND_MULTI, loads = site && (p->opts & OPT_WEBFONTS);
    for (int k = 0; k < (fh == fb ? 1 : 2); k++) {
        int f = k ? fb : fh;
        if (f < 0 || FONTS[f].file || FONTS[f].bold) continue;
        const char *name = FONTS[f].name;
        bool exact = str_eq(name, "Fira Sans") || str_eq(name, "Source Code Pro") || str_eq(name, "Lora") || str_eq(name, "Montserrat");
        if (exact && (loads || !site)) continue;
        const char *how = loads ? "Your app loads the real one from Google Fonts." : site ? "Switch on \"Load fonts from Google\" in Details to deliver it to every visitor." : "Install it to see and use the real one.";
        const char *note = exact ? tf("People see %s only when it is installed on their device. %s", name, how) : tf("%s is not installed on this computer, so the preview shows a similar typeface. %s", name, how);
        float h = draw_wrapped(c, F_UI, 13.5f, 20, rect(col.x + 26, col.y, col.w - 26, 0), note, 0, T.dim);
        draw_icon(c, IC_INFO, col.x, col.y + 1, 18, T.teal);
        cut_top(&col, h + 6);
    }
    cut_top(&col, 8);
    form_label(&col, tf("Corner roundness: %d px", p->radius));
    float rad = (float)p->radius;
    if (ui_slider(rect(col.x, col.y, MIN(col.w, 360), 26), ui_id("radius"), &rad, 0, 24)) p->radius = (int)(rad + .5f);
    cut_top(&col, 34);
    page_end(view, col, "Next: Details");
}

/* ---- Details --------------------------------------------------------------------------------------------------------------------------- */
static void option(Rect *col, const char *name, const char *blurb, u32 bit) {
    Rect row = cut_top(col, 50);
    bool on = A.p.opts & (int)bit;
    if (ui_toggle(rect(row.x, row.y + 2, 36, 24), ui_id(name), &on)) A.p.opts ^= (int)bit;
    draw_label(ui.cv, F_MED, 14.5f, rect(row.x + 50, row.y + 2, row.w - 50, 22), name, 0, T.text);
    draw_label(ui.cv, F_UI, 13, rect(row.x + 50, row.y + 23, row.w - 50, 18), blurb, 0, T.dim);
}
void step_details(Rect r) {
    Project *p = &A.p;
    bool web = p->kind == KIND_WEB || p->kind == KIND_MULTI;
    Rect view, col = page_begin(r, &view), a, b;
    cut_top(&col, ui_heading(col, "Fill in the details", "These end up in the licence, the package files, the settings and the read-me. Everything has a working default."));
    form_text(&col, "Description", p->about, sizeof p->about, "A few sentences for the read-me and package files", TF_MULTI);
    bool two = two_columns(&col, &a, &b);
    form_text(&a, "Author or company", p->author, sizeof p->author, "Your name", 0);
    form_text(&a, "Email", p->email, sizeof p->email, "you@example.com", 0);
    form_text(&a, "Website address", p->website, sizeof p->website, "example.com", 0);
    if (!two) b = a;
    form_text(&b, "Version", p->version, sizeof p->version, "1.0.0", 0);
    form_text(&b, "App identifier", p->app_id, sizeof p->app_id, "com.example.app", TF_MONO);
    form_label(&b, "Licence"); ui_select_list(cut_top(&b, 38), ui_id("license"), LICENSES, NLICENSES, &p->license); cut_top(&b, 14);
    cut_top(&col, MAX(b.y, two ? a.y : 0) - col.y);

    if (web) {
        form_section(&col, "Server", NULL);
        Rect pr = rect(col.x, col.y, 140, 60); form_label(&pr, "Port"); float port = (float)p->port;
        if (form_number(cut_top(&pr, 38), ui_id("port"), &port)) p->port = (int)CLAMP(port, 1, 65535);
        cut_top(&col, 74);
        if (p->db > DB_SQLITE) {
            form_section(&col, tf("%s connection", DBS[p->db].name), "The password is never stored in the project. The finished app reads it from its settings file or the APP_DB_PASSWORD variable.");
            two = two_columns(&col, &a, &b);
            form_text(&a, "Server name", p->db_host, sizeof p->db_host, "127.0.0.1", 0); form_text(&a, "Database", p->db_name, sizeof p->db_name, "my_app", 0);
            if (!two) b = a;
            form_text(&b, "User", p->db_user, sizeof p->db_user, DBS[p->db].user, 0);
            form_label(&b, "Port "); float dp = (float)p->db_port; if (form_number(cut_top(&b, 38), ui_id("dbport"), &dp)) p->db_port = (int)CLAMP(dp, 1, 65535);
            cut_top(&b, 14);
            cut_top(&col, MAX(b.y, two ? a.y : 0) - col.y);
        }
    }
    if (p->kind == KIND_GUI) {
        form_section(&col, "Window", "The size when the app opens. Users can resize it; widgets marked as stretching follow.");
        Rect w = rect(col.x, col.y, 120, 60), h = rect(col.x + 136, col.y, 120, 60); float ww = (float)p->win_w, wh = (float)p->win_h;
        form_label(&w, "Width"); if (form_number(cut_top(&w, 38), ui_id("ww"), &ww) && ww >= 480) p->win_w = (int)MIN(ww, 1600);
        form_label(&h, "Height"); if (form_number(cut_top(&h, 38), ui_id("wh"), &wh) && wh >= 320) p->win_h = (int)MIN(wh, 1200);
        cut_top(&col, 74);
    }
    form_section(&col, "Extras", NULL);
    if (p->kind == KIND_WEB) option(&col, "Container files", "Dockerfile and compose.yaml, including the database", OPT_DOCKER);
    option(&col, "Build pipeline", "A GitHub Actions file that builds and tests on every system you ticked", OPT_CI);
    if (!web || p->kind == KIND_MULTI) option(&col, "Menu entry", "A launcher file for the Linux application menu", OPT_LAUNCHER);
    if (web) option(&col, "Load fonts from Google", "Off: visitors see the font only when it is installed, and no request leaves your site", OPT_WEBFONTS);
    page_end(view, col, "Next: Design");
}

/* ---- Ship ---------------------------------------------------------------------------------------------------------------------------------- */
static void fact(Rect *col, const char *k, const char *v) {
    Rect row = cut_top(col, 34);
    draw_label(ui.cv, F_UI, 14.5f, cut_left(&row, 150), k, 0, T.dim); draw_label(ui.cv, F_MED, 14.5f, row, v, 0, T.text);
    fill_rect(ui.cv, rect(row.x - 150, row.y + 33, row.w + 150, 1), T.line);
}
void step_ship(Rect r) {
    Project *p = &A.p; Canvas *c = ui.cv;
    app_files();
    Rect view, col = page_begin(r, &view);
    col.w = MIN(col.w, 760);
    cut_top(&col, ui_heading(col, A.shipped[0] ? "Your app is ready" : "Ready to ship", A.shipped[0] ? "Unpack it anywhere and run the start script. Change something here and generate again whenever you like." : "One ZIP with the complete source code, start and build scripts, a read-me and your project file."));
    if (A.shipped[0]) {
        Rect b = cut_top(&col, 186), in = rect_inset(b, 20, 16);
        fill_round(c, b, 12, T.panel); stroke_round(c, b, 12, 1, T.line);
        ui_logo(c, in.x, in.y + 4, 44);
        draw_label(c, F_SEMI, 17, rect(in.x + 60, in.y, in.w - 60, 26), path_base(A.shipped), 0, T.text);
        draw_label(c, F_UI, 14, rect(in.x + 60, in.y + 26, in.w - 60, 22), tf("%d files, %.0f KB, in %.*s", A.shipped_files, (double)A.shipped_bytes / 1024 + .5, (int)(path_base(A.shipped) - A.shipped - 1), A.shipped), 0, T.dim);
        const char *cmd = tf("unzip %s && cd %s && ./run.sh", path_base(A.shipped), to_slug(p->name));
        Rect cr = rect(in.x, in.y + 62, in.w, 40); fill_round(c, cr, 8, T.sunken); draw_label(c, F_CODE, 13.5f, rect(cr.x + 12, cr.y, cr.w - 60, cr.h), cmd, 0, T.text);
        if (ui_icon_btn(rect(cr.x + cr.w - 38, cr.y + 3, 34, 34), IC_COPY, "Copy these commands", false)) { const char *full = tf("cd '%.*s' && %s", (int)(path_base(A.shipped) - A.shipped - 1), A.shipped, cmd); plat_clip_set(full, strlen(full)); ui_toast(1, "Copied. Paste it into a terminal."); }
        if (ui_button(rect(in.x, in.y + 116, 140, 38), "Open folder", IC_FOLDER, BTN_NORMAL, true)) plat_open_path(tf("%.*s", (int)(path_base(A.shipped) - A.shipped - 1), A.shipped));
        cut_top(&col, 14);
    }
    Buf t = {0};
    static const char *const os[] = {"Linux", "macOS", "Windows"};
    for (int i = 0; i < 3; i++) {                                       /* "Linux" when both processors are ticked, "Linux ARM64" otherwise */
        u32 both = p->targets >> (i * 2) & 3;
        if (both) buf_printf(&t, "%s%s", t.n ? ", " : "", both == 3 ? os[i] : TARGET_NAMES[i * 2 + (both == 2)]);
    }
    size_t total = 0; int edited = 0;
    for (int i = 0; i < A.files.n; i++) { total += A.files.f[i].data.n; edited += A.files.f[i].edited; }
    fact(&col, "App", tf("%s %s", p->name, p->version));
    fact(&col, "Kind", KINDS[p->kind].name);
    fact(&col, "Language", tf("%s %s%s%s", LANGS[p->lang].name, LANGS[p->lang].v[p->lang_ver].ver, p->kind == KIND_GUI ? " with " : "", p->kind == KIND_GUI ? LANGS[p->lang].gui : ""));
    if (uses_data(p) || uses_auth(p)) fact(&col, "Database", tf("%s %s", DBS[p->db].name, DBS[p->db].nv ? DBS[p->db].v[p->db_ver].ver : ""));
    fact(&col, "Runs on", t.p ? t.p : "");
    fact(&col, "Contents", tf("%d files, %.0f KB%s", A.files.n, (double)total / 1024, edited ? tf(", %d edited by you", edited) : ""));
    buf_free(&t);
    cut_top(&col, 24);
    int ndead; const Block *dead = broken_links(p, &ndead);
    if (dead) {
        const char *to = p->kind == KIND_GUI ? dead->bind + 5 : dead->link;
        Rect w = cut_top(&col, 40);
        draw_icon(c, IC_WARN, w.x, w.y + 8, 18, T.warn);
        if (ui_button(cut_right(&w, 130), "Show me", NULL, BTN_NORMAL, true)) { A.view.page = dead->page; A.view.sel = dead->id; app_go(STEP_DESIGN); }
        draw_label(c, F_UI, 14, rect(w.x + 28, w.y, w.w - 40, 36), ndead == 1 ? tf("One button leads to %s, which does not exist.", to) : tf("%d buttons lead to pages that do not exist, such as %s.", ndead, to), 0, T.text);
        cut_top(&col, 16);
    }
    Rect row = cut_top(&col, 46);
    if (ui_button(cut_left(&row, 230), A.shipped[0] ? "Generate again" : "Generate the app", IC_SHIP, BTN_PRIMARY, true)) app_generate();
    cut_left(&row, 10);
    if (ui_button(rect(row.x, row.y + 2, 140, 40), "Look at the code", NULL, BTN_GHOST, true)) app_go(STEP_CODE);
    page_end(view, col, NULL);
}
