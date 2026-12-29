/* design.c - the Design screen: pages and building blocks on the left, the editable
 * preview in the middle, properties of the selection on the right. */
#include "app.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static Scroll left_scroll, right_scroll;

static bool is_web(void) { return A.p.kind == KIND_WEB || A.p.kind == KIND_MULTI; }
static void panel_title(Rect *col, const char *s) { draw_label(ui.cv, F_SEMI, 14, cut_top(col, 26), s, 0, T.text); cut_top(col, 4); }

/* ---- left: pages, then blocks to click or drag ------------------------------------------------------ */
static void pages_list(Rect *col) {
    Project *p = &A.p; Canvas *c = ui.cv; Preview *v = &A.view;
    static int renaming = -1;
    Rect head = *col; panel_title(col, p->kind == KIND_GUI ? "Screens" : "Pages");
    if (ui_icon_btn(rect(head.x + head.w - 30, head.y - 2, 30, 30), IC_PLUS, p->kind == KIND_GUI ? "Add a screen" : "Add a page", false)) {
        int n = page_add(p, "New page", -1);
        if (is_web()) block_add(p, B_TEXT, n, -1);
        v->page = n; v->sel = 0; renaming = n;
        ui_focus_text(ui_id("rename"), p->pages[n].title);
    }
    static const char *const web_menu[] = {"Rename", "Show in menu / hide", "Delete"}, *const gui_menu[] = {"Rename", "Delete"};
    static int menu_for; u32 mid = ui_id("page-menu");
    for (int i = 0; i < p->npages; i++) {
        Rect b = cut_top(col, 34);
        bool on = i == v->page;
        if (renaming == i) {
            u32 id = ui_id("rename");
            bool done = ui_key(K_ENTER, 0) || ui_key(K_ESC, 0);
            if (ui_text(b, id, p->pages[i].title, sizeof p->pages[i].title, "Page name", 0)) page_readdress(p, i);
            if (done || ui.focus != id) { if (!p->pages[i].title[0]) { STR_SET(p->pages[i].title, "Page"); page_readdress(p, i); } renaming = -1; ui.focus = 0; }
            continue;
        }
        Hit h = ui_hit_focus(b, 4000 + (u32)i);
        if (on || h.hover) fill_round(c, b, 7, on ? T.teal_soft : T.sunken);
        if (h.hover) ui.cursor = CUR_HAND;
        draw_label(c, on ? F_MED : F_UI, 14, rect(b.x + 11, b.y, b.w - 46, b.h), p->pages[i].title, 0, p->pages[i].nav || !is_web() ? T.text : T.faint);
        bool more = false;
        if (on || h.hover) more = ui_icon_btn(rect(b.x + b.w - 31, b.y + 3, 28, 28), IC_MORE, "Rename, hide or delete", false);
        if (h.dbl) { renaming = i; ui_focus_text(ui_id("rename"), p->pages[i].title); }
        else if (h.clicked) { v->page = i; v->sel = 0; v->ty = 0; }
        if (more || h.right) { menu_for = i; if (is_web()) ui_menu_open(mid, web_menu, i ? 3 : 1); else ui_menu_open(mid, gui_menu, p->npages > 1 ? 2 : 1); }
        cut_top(col, 2);
    }
    int m = ui_menu_result(mid);
    if (m == 0) { renaming = menu_for; ui_focus_text(ui_id("rename"), p->pages[menu_for].title); }
    else if (m == 1 && is_web()) p->pages[menu_for].nav = !p->pages[menu_for].nav;
    else if (m > 0) { page_remove(p, menu_for); v->page = MIN(v->page, p->npages - 1); v->sel = 0; }
    cut_top(col, 14);
}
static void palette(Rect *col) {
    Canvas *c = ui.cv; Project *p = &A.p; Preview *v = &A.view;
    int from = is_web() ? B_HERO : p->kind == KIND_GUI ? B_HEADING : B_COMMAND, to = is_web() ? B_HTML : p->kind == KIND_GUI ? B_PANEL : B_COMMAND;
    static int pressed = -1; static float px, py;
    panel_title(col, "Add");
    draw_label(c, F_UI, 13, cut_top(col, 18), "Click or drag to add", 0, T.faint);
    cut_top(col, 8);
    for (int t = from; t <= to; t++) {
        Rect b = cut_top(col, 36);
        Hit h = ui_hit_focus(b, 4200 + (u32)t);
        fill_round(c, b, 8, h.hover ? T.raised : T.panel); stroke_round(c, b, 8, 1, h.hover ? T.teal : T.line);
        if (h.hover) ui.cursor = CUR_HAND;
        draw_icon(c, BLOCKS[t].icon, b.x + 10, b.y + 9, 18, T.teal);
        draw_label(c, F_UI, 14, rect(b.x + 38, b.y, b.w - 44, b.h), BLOCKS[t].name, 0, T.text);
        if (h.pressed) { pressed = t; px = ui.mx; py = ui.my; }
        if (pressed == t && h.held && fabsf(ui.mx - px) + fabsf(ui.my - py) > 6) v->add_type = t;
        if (h.clicked && v->add_type < 0) {                                   /* a plain click appends after the selection */
            int idx[256], n = page_blocks(p, v->page, idx, 256), at = -1;
            for (int i = 0; i < n; i++) if (p->blocks[idx[i]].id == v->sel) at = i + 1;
            Block *nb = block_add(p, t, v->page, p->kind == KIND_GUI ? -1 : at);
            if (p->kind == KIND_GUI) { nb->x = 40 + (float)(n % 6) * 20; nb->y = 40 + (float)(n % 6) * 20; }
            if (t == B_COMMAND) STR_SET(nb->name, tf("command-%d", command_number(p)));
            v->sel = nb->id;
            if (is_web() && at < 0) v->ty = 1e6f;                             /* show it: new blocks go to the end */
        }
        cut_top(col, 6);
    }
    if (!ui.down && !ui.released) pressed = -1;
}

/* ---- right: properties -------------------------------------------------------------------------------------- */
static const char *coll_label(void *ctx, int i) { (void)ctx; return A.p.coll[i].label; }
static const char *abil_label(void *ctx, int i) { (void)ctx; return ABILITIES[i].name; }
static void picture_field(Rect *col, Block *b) {
    form_label(col, "Picture");
    Rect row = cut_top(col, 38);
    if (ui_button(cut_left(&row, b->items[0] ? row.w - 44 : row.w), b->items[0] ? b->items : "Choose a picture", IC_IMAGE, BTN_NORMAL, true)) A.view.want_picture = b->id;
    if (b->items[0] && ui_icon_btn(cut_right(&row, 36), IC_X, "Remove the picture", false)) b->items[0] = 0;
    cut_top(col, 14);
}
/* Rows of "a|b|c" shown as small cards that can be reordered. */
static void item_rows(Rect *col, Block *b, const char *const *names, int parts) {
    int n = item_count(b);
    for (int i = 0; i < n; i++) {
        ui_push_id((u32)i + 1);
        Rect box = cut_top(col, 36 + 40.f * (float)parts), in = rect_inset(box, 9, 6), top = cut_top(&in, 26);
        fill_round(ui.cv, box, 9, T.raised); stroke_round(ui.cv, box, 9, 1, T.line);
        draw_label(ui.cv, F_MED, 12.5f, top, tf("%d", i + 1), 0, T.faint);
        bool gone = ui_icon_btn(rect(top.x + top.w - 26, top.y, 26, 26), IC_X, "Remove", false), up = ui_icon_btn(rect(top.x + top.w - 80, top.y, 26, 26), IC_UP, "Move up", false), dn = ui_icon_btn(rect(top.x + top.w - 53, top.y, 26, 26), IC_DOWN, "Move down", false);
        for (int k = 0; k < parts; k++) {
            char s[300]; STR_SET(s, item_part(b, i, k));
            if (ui_text(cut_top(&in, 34), ui_id(names[k]), s, sizeof s, names[k], 0)) item_set(b, i, k, s);
            cut_top(&in, 6);
        }
        ui_pop_id();
        cut_top(col, 8);
        if (gone) { item_remove(b, i); break; }
        if (up || dn) { item_move(b, i, up ? -1 : 1); break; }
    }
    if (ui_button(cut_top(col, 34), "Add an entry", IC_PLUS, BTN_GHOST, strlen(b->items) < sizeof b->items - 40)) {
        Buf t = {0}; buf_printf(&t, "%s%s", b->items, n ? "\n" : ""); for (int k = 0; k < parts; k++) buf_printf(&t, "%s%s", k ? "|" : "", names[k]);
        STR_SET(b->items, t.p); buf_free(&t);
    }
    cut_top(col, 12);
}
static const char *const TONES[] = {"Plain", "Tinted", "Brand"}, *const ALIGNS[] = {"Left", "Centre"};
static void tone_align(Rect *col, Block *b, bool align) {
    form_label(col, "Background"); b->tone = ui_segments(cut_top(col, 34), "tone", TONES, 3, b->tone); cut_top(col, 12);
    if (align) { form_label(col, "Alignment"); b->align = ui_segments(cut_top(col, 34), "align", ALIGNS, 2, b->align ? 1 : 0); cut_top(col, 12); }
}
static void broken_note(Rect *col, const char *text) {
    draw_icon(ui.cv, IC_WARN, col->x, col->y, 17, T.warn);
    cut_top(col, draw_wrapped(ui.cv, F_UI, 13, 19, rect(col->x + 24, col->y, col->w - 24, 0), text, 0, T.text) + 6);
}
/* A link is a page of this app or any address. */
static void link_field(Rect *col, Block *b) {
    Project *p = &A.p;
    const char **names = frame_alloc(sizeof *names * (MAX_PAGES + 1)); int cur = p->npages;
    for (int i = 0; i < p->npages; i++) { names[i] = p->pages[i].title; const char *url = i ? tf("/%s", p->pages[i].slug) : "/"; if (str_eq(b->link, url)) cur = i; }
    names[p->npages] = "Another address";
    form_label(col, "Button leads to");
    if (ui_select_list(cut_top(col, 36), ui_id("link-page"), names, p->npages + 1, &cur)) STR_SET(b->link, cur == p->npages ? "https://" : cur ? tf("/%s", p->pages[cur].slug) : "/");
    cut_top(col, 6);
    if (cur == p->npages) { ui_text(cut_top(col, 36), ui_id("link-url"), b->link, sizeof b->link, "https://example.com", 0); }
    cut_top(col, 12);
    if (link_broken(p, b)) broken_note(col, "There is no page with this address. Choose another one, or add the page.");
}
static void web_properties(Rect *col, Block *b) {
    Project *p = &A.p;
    static const char *const feat[] = {"Title", "Description"}, *const stat[] = {"Figure", "Meaning"}, *const price[] = {"Name", "Price", "Description"}, *const faq[] = {"Question", "Answer"};
    int t = b->type;
    if (t != B_STATS && t != B_IMAGE && t != B_QUOTE && t != B_HTML) form_text(col, "Title", b->title, sizeof b->title, "Title", 0);
    if (t == B_IMAGE) form_text(col, "Caption", b->title, sizeof b->title, "Optional", 0);
    if (t == B_HERO || t == B_TEXT || t == B_CTA || t == B_LIST || t == B_FORM || t == B_AUTH || t == B_TOOL) form_text(col, "Text", b->text, sizeof b->text, "Optional", TF_MULTI);
    if (t == B_IMAGE) form_text(col, "Description for screen readers", b->text, sizeof b->text, "What the picture shows", TF_MULTI);
    if (t == B_QUOTE) { form_text(col, "Quote", b->text, sizeof b->text, "What they said", TF_MULTI); form_text(col, "Who said it", b->title, sizeof b->title, "Name, role", 0); }
    if (t == B_HTML) form_text(col, "HTML", b->text, sizeof b->text, "<p>...</p>", TF_MULTI | TF_MONO);
    if (t == B_HERO || t == B_CTA || t == B_PRICING || t == B_FORM || t == B_AUTH || t == B_TOOL) form_text(col, "Button", b->button, sizeof b->button, "No button", 0);
    if (t == B_HERO || t == B_CTA || t == B_PRICING) link_field(col, b);
    if (t == B_LIST || t == B_FORM) {
        form_label(col, "Records"); int cur = -1; for (int i = 0; i < p->ncoll; i++) if (str_eq(p->coll[i].name, b->bind)) cur = i;
        if (!p->ncoll) { float h = draw_wrapped(ui.cv, F_UI, 13.5f, 20, rect(col->x, col->y, col->w, 0), "There is nothing to show yet. Add a kind of record in Abilities.", 0, T.dim); cut_top(col, h + 6); if (ui_button(cut_top(col, 34), "Go to Abilities", NULL, BTN_NORMAL, true)) app_go(STEP_ABILITIES); }
        else if (ui_select(cut_top(col, 36), ui_id("coll"), coll_label, NULL, p->ncoll, &cur, NULL)) STR_SET(b->bind, p->coll[cur].name);
        cut_top(col, 14);
    }
    if (t == B_AUTH) { static const char *const modes[] = {"Log in", "Sign up"}; form_label(col, "Purpose"); int m = ui_segments(cut_top(col, 34), "auth", modes, 2, str_eq(b->bind, "signup")); STR_SET(b->bind, m ? "signup" : "login"); cut_top(col, 12); }
    if (t == B_TOOL) { form_label(col, "Ability"); int cur = ability_index(b->bind); if (ui_select(cut_top(col, 36), ui_id("abil"), abil_label, NULL, NABILITIES, &cur, NULL)) { if (p->kind == KIND_WEB && ABILITIES[cur].local) ui_toast(2, "%s needs files or the network and cannot run on a public website", ABILITIES[cur].name); else { STR_SET(b->bind, ABILITIES[cur].id); STR_SET(b->title, ABILITIES[cur].name); STR_SET(b->text, ABILITIES[cur].blurb); } } cut_top(col, 14); }
    if (t == B_HERO || t == B_IMAGE) picture_field(col, b);
    tone_align(col, b, t == B_HERO || t == B_FEATURES || t == B_TEXT || t == B_PRICING || t == B_CTA);
    if (t == B_FEATURES) item_rows(col, b, feat, 2);
    if (t == B_STATS) item_rows(col, b, stat, 2);
    if (t == B_PRICING) item_rows(col, b, price, 3);
    if (t == B_FAQ) item_rows(col, b, faq, 2);
}
/* Everything a desktop button can do, collected from the project. */
static void action_field(Rect *col, Block *b) {
    Project *p = &A.p;
    enum { MAXA = MAX_ABIL + MAX_PAGES + 40 };
    const char **names = frame_alloc(sizeof *names * MAXA), **acts = frame_alloc(sizeof *acts * MAXA); int n = 0, cur = -1;
    #define ACT(name, act) do { if (n < MAXA) { names[n] = (name); acts[n++] = (act); } } while (0)
    for (int i = 0; i < NABILITIES; i++) ACT(tf("Run: %s", ABILITIES[i].name), tf("run:%s", ABILITIES[i].id));
    for (int i = 0; i < p->nblocks; i++) { Block *q = &p->blocks[i]; if (q->page == b->page && q->type == B_AREA && q->name[0]) { ACT(tf("Open a file into %s", q->name), tf("open:%s", q->name)); ACT(tf("Save %s to a file", q->name), tf("save:%s", q->name)); ACT(tf("Copy %s", q->name), tf("copy:%s", q->name)); } }
    for (int i = 0; i < p->npages; i++) ACT(tf("Go to: %s", p->pages[i].title), tf("goto:%s", p->pages[i].slug));
    ACT("Clear all fields", "clear"); ACT("About this app", "about"); ACT("Quit", "quit");
    #undef ACT
    for (int i = 0; i < n; i++) if (str_eq(acts[i], b->bind)) cur = i;
    form_label(col, "When pressed");
    if (ui_select_list(cut_top(col, 36), ui_id("action"), names, n, &cur)) STR_SET(b->bind, acts[cur]);
    cut_top(col, 6);
    if (link_broken(p, b)) broken_note(col, "The screen this button opened is gone. Choose what it should do.");
    int a = str_starts(b->bind, "run:") ? ability_index(b->bind + 4) : -1;
    if (a >= 0) {                                                            /* explain which fields the ability reads */
        Buf s = {0};
        for (int k = 0; k < COUNT(ABILITIES[a].params) && ABILITIES[a].params[k]; k++) buf_printf(&s, "%s%s", s.n ? ", " : "", part(ABILITIES[a].params[k], 0));
        cut_top(col, draw_wrapped(ui.cv, F_UI, 13, 19, rect(col->x, col->y, col->w, 0), s.n ? tf("Reads the fields named %s and writes to output.", s.p) : "Writes its result to the field named output.", 0, T.faint));
        buf_free(&s);
    }
    cut_top(col, 14);
}
static void gui_properties(Rect *col, Block *b) {
    int t = b->type;
    if (t == B_HEADING || t == B_LABEL || t == B_BUTTON || t == B_CHECK) form_text(col, "Text", b->title, sizeof b->title, "Text", 0);
    if (t == B_INPUT) form_text(col, "Initial value", b->text, sizeof b->text, "Empty", 0);
    if (t == B_AREA) form_text(col, "Initial text", b->text, sizeof b->text, "Empty", TF_MULTI);
    if (t == B_SELECT) form_text(col, "Choices, one per line", b->items, sizeof b->items, "First", TF_MULTI);
    if (t == B_BUTTON) action_field(col, b);
    if (t == B_INPUT || t == B_AREA || t == B_SELECT || t == B_CHECK) form_text(col, "Field name", b->name, sizeof b->name, "text", TF_MONO);
    form_label(col, "Position and size");
    float *v[4] = {&b->x, &b->y, &b->w, &b->h}; static const char *const nm[4] = {"X", "Y", "W", "H"};
    for (int i = 0; i < 4; i += 2) {
        Rect row = cut_top(col, 34);
        for (int k = i; k < i + 2; k++) { Rect q = cut_left(&row, (col->w - 8) * .5f); cut_left(&row, 8); draw_label(ui.cv, F_UI, 13, cut_left(&q, 20), nm[k], 0, T.faint); if (form_number(q, ui_id(nm[k]), v[k])) *v[k] = CLAMP(*v[k], k > 1 ? 2 : 0, 2000); }
        cut_top(col, 6);
    }
    cut_top(col, 8);
    ui_check(cut_top(col, 28), "Stretch with window width", &b->grow_w);
    ui_check(cut_top(col, 28), "Stretch with window height", &b->grow_h);
    cut_top(col, 12);
}
static void command_properties(Rect *col, Block *b) {
    form_text(col, "Title", b->title, sizeof b->title, "Title", 0);
    form_text(col, "Command", b->name, sizeof b->name, "command", TF_MONO);
    form_text(col, "What it does", b->text, sizeof b->text, "One line", 0);
    if (str_eq(b->bind, "custom")) {
        form_text(col, "Output", b->link, sizeof b->link, "Hello {name}", TF_MONO);
        static const char *const opt[] = {"name", "Label", "text", "default"};
        draw_label(ui.cv, F_MED, 13.5f, cut_top(col, 24), "Values it asks for: name, label, type, default", 0, T.dim);
        item_rows(col, b, opt, 4);
    }
}
static void properties(Rect r) {
    Canvas *c = ui.cv; Project *p = &A.p; Preview *v = &A.view;
    fill_rect(c, r, T.panel); fill_rect(c, rect(r.x, r.y, 1, r.h), T.line);
    Rect ct = ui_scroll_begin(r, 4900, &right_scroll), col = rect(ct.x + 16, ct.y + 14, ct.w - 30, ct.h);
    Block *b = v->sel ? block_find(p, v->sel) : NULL;
    ui_push_id(b ? b->id : 1);
    if (b) {
        Rect t = cut_top(&col, 30);
        draw_icon(c, BLOCKS[b->type].icon, t.x, t.y + 4, 20, T.teal);
        draw_label(c, F_SEMI, 16, rect(t.x + 28, t.y, t.w - 90, 28), BLOCKS[b->type].name, 0, T.text);
        bool del = ui_icon_btn(rect(t.x + t.w - 30, t.y, 30, 30), IC_TRASH, "Delete (Del)", false), dup = ui_icon_btn(rect(t.x + t.w - 62, t.y, 30, 30), IC_COPY, "Duplicate (Ctrl+D)", false);
        cut_top(&col, 10);
        if (IS_WEB_BLOCK(b->type)) web_properties(&col, b); else if (IS_WIDGET(b->type)) gui_properties(&col, b); else command_properties(&col, b);
        if (dup) { Block *d = block_duplicate(p, b->id); if (d) v->sel = d->id; } else if (del) { block_remove(p, b->id); v->sel = 0; }
    } else {
        panel_title(&col, "App");
        form_text(&col, "Name", p->name, sizeof p->name, "My App", 0);
        form_text(&col, "Slogan", p->tagline, sizeof p->tagline, "One line", 0);
        if (is_web() || p->kind == KIND_GUI) {
            Page *g = &p->pages[v->page];
            panel_title(&col, p->kind == KIND_GUI ? "This screen" : "This page");
            if (form_text(&col, "Title", g->title, sizeof g->title, "Title", 0)) page_readdress(p, v->page);
            if (is_web()) { ui_check(cut_top(&col, 28), "Show in the menu", &g->nav); cut_top(&col, 10); draw_label(c, F_UI, 13, cut_top(&col, 20), tf("Address: /%s", v->page ? g->slug : ""), 0, T.faint); cut_top(&col, 14); }
        }
        fill_rect(c, rect(col.x, col.y, col.w, 1), T.line); cut_top(&col, 14);
        static const char *const tips[] = {"Click a block to select it.", "Double-click any text to rewrite it, Tab moves on.", "Drag to move. Del removes, Ctrl+D duplicates.", "Drop a picture file on the window to use it.", "Ctrl+wheel zooms, Ctrl+Z undoes."};
        for (int i = 0; i < COUNT(tips); i++) { float h = draw_wrapped(c, F_UI, 13.5f, 19, rect(col.x, col.y, col.w, 0), tips[i], 0, T.dim); cut_top(&col, h + 7); }
    }
    ui_pop_id();
    ui_scroll_end(r, 4900, &right_scroll, col.y + 24 - ct.y);
}

void step_design(Rect r) {
    Canvas *c = ui.cv; Preview *v = &A.view; Project *p = &A.p;
    bool narrow = r.w < 820;
    Rect left = cut_left(&r, narrow ? 178 : 216), right = narrow && !v->sel ? rect(0, 0, 0, 0) : cut_right(&r, narrow ? 236 : 284);

    /* toolbar */
    Rect bar = cut_top(&r, 48);
    fill_rect(c, bar, T.bg); fill_rect(c, rect(bar.x, bar.y + 47, bar.w, 1), T.line);
    bar = rect_inset(bar, 12, 7);
    static const char *const dev[] = {"Desktop", "Tablet", "Phone"};
    if (is_web() && bar.w > 400) { int d = ui_segments(rect(bar.x, bar.y, 234, 34), "device", dev, 3, v->device); if (d != v->device) { v->device = d; v->zoom = 0; } }
    float zx = bar.x + bar.w - 34;
    static float shown = 1; float cur = v->zoom > 0 ? v->zoom : 0;
    if (ui_icon_btn(rect(zx, bar.y, 34, 34), IC_PLUS, "Zoom in", false)) v->zoom = CLAMP((cur > 0 ? cur : shown) * 1.15f, .2f, 3);
    if (ui_button(rect(zx - 62, bar.y, 60, 34), cur > 0 ? tf("%.0f%%", cur * 100) : "Fit", NULL, BTN_GHOST, true)) v->zoom = cur > 0 ? 0 : 1;
    if (ui_icon_btn(rect(zx - 98, bar.y, 34, 34), IC_MINUS, "Zoom out", false)) v->zoom = CLAMP((cur > 0 ? cur : shown) / 1.15f, .2f, 3);
    float nat = is_web() ? (v->device == 0 ? 1180.f : v->device == 1 ? 820.f : 390.f) : p->kind == KIND_GUI ? (float)p->win_w : 968;
    shown = MIN(1.f, (r.w - 56) / nat);

    fill_rect(c, r, T.bg);
    preview_draw(v, p, r);

    /* left panel, drawn after the canvas so a dragged block floats above it */
    fill_rect(c, left, T.panel); fill_rect(c, rect(left.x + left.w - 1, left.y, 1, left.h), T.line);
    Rect ct = ui_scroll_begin(left, 4901, &left_scroll), col = rect(ct.x + 14, ct.y + 12, ct.w - 28, ct.h);
    if (is_web() || p->kind == KIND_GUI) pages_list(&col);
    palette(&col);
    ui_scroll_end(left, 4901, &left_scroll, col.y + 16 - ct.y);
    if (right.w > 0) properties(right);

    if (v->add_type >= 0) {
        ui.animating = true; ui.cursor = CUR_MOVE;
        Rect g = rect(ui.mx + 10, ui.my + 8, text_width(c, F_MED, 14, BLOCKS[v->add_type].name, -1) + 50, 34);
        clip_push(c, rect(0, 0, ui.w, ui.h));
        draw_shadow(c, g, 8, 12, 4, col_alpha(RGB(0), .3f)); fill_round(c, g, 8, T.key);
        draw_icon(c, BLOCKS[v->add_type].icon, g.x + 10, g.y + 8, 18, T.on_key); draw_label(c, F_MED, 14, rect(g.x + 36, g.y, g.w, g.h), BLOCKS[v->add_type].name, 0, T.on_key);
        clip_pop(c);
        if (!ui.down) v->add_type = -1;
    }
    if (v->want_picture) { A.picture_for = v->want_picture; v->want_picture = 0; dialog_open(DLG_PICTURE, "Choose a picture", "", "png jpg jpeg svg bmp"); }
    if (v->want_inspector) { v->sel = v->want_inspector; v->want_inspector = 0; right_scroll.target = 0; }
}
