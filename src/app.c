/* app.c - the window around the screens: header, step rail, live preview, undo, files. */
#include "app.h"
#include "json.h"
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

App A;

typedef struct { const char *name, *icon; } StepInfo;
static const StepInfo STEPS[STEP_COUNT] = {
    {"Start", IC_START}, {"Stack", IC_STACK}, {"Abilities", IC_BOLT}, {"Brand", IC_BRAND}, {"Details", IC_SLIDERS}, {"Design", IC_DESIGN}, {"Code", IC_CODE}, {"Ship", IC_SHIP},
};

/* ---- undo: the whole project as text ---------------------------------------------------------------
 * A project is a few kilobytes, so keeping complete snapshots is simpler and safer than
 * recording every kind of change. Pictures and code edits are not part of a snapshot. */
static void snapshot(Buf *b) { b->n = 0; project_write(&A.p, b, false); }
static void swap_parked(Parked *k) {
    Parked now = {.assets = A.p.assets, .nassets = A.p.nassets, .over = A.p.over, .nover = A.p.nover};
    STR_SET(now.path, A.path);
    A.p.assets = k->assets; A.p.nassets = k->nassets; A.p.over = k->over; A.p.nover = k->nover; STR_SET(A.path, k->path);
    *k = now;
}
static void history_free(int i) {
    free(A.hist[i].s);
    Parked *k = A.hist[i].other;
    if (k) { Project q = {.assets = k->assets, .nassets = k->nassets, .over = k->over, .nover = k->nover}; project_free(&q); free(k); }
    A.hist[i].s = NULL; A.hist[i].other = NULL;
}
static void history_push(const Buf *b, Parked *other) {
    while (A.nhist > A.hist_at + 1) history_free(--A.nhist);
    if (A.nhist == COUNT(A.hist)) { history_free(0); memmove(A.hist, A.hist + 1, sizeof A.hist - sizeof A.hist[0]); A.nhist--; }
    A.hist_at = A.nhist++;
    A.hist[A.hist_at].s = xstrndup(b->p, b->n); A.hist[A.hist_at].n = b->n; A.hist[A.hist_at].other = other;
    A.hist_hash = hash_bytes(b->p, b->n, 1);
}
void history_reset(void) {
    for (int i = 0; i < A.nhist; i++) history_free(i);
    Buf b = {0};
    snapshot(&b);
    A.hist[0].s = xstrndup(b.p, b.n); A.hist[0].n = b.n;
    A.hist_hash = hash_bytes(b.p, b.n, 1);
    A.nhist = 1; A.hist_at = 0;
    buf_free(&b);
}
/* Called after every frame with input: records a step when the project differs from the last one. */
static void history_tick(bool typing) {
    if (ui.down) return;                                      /* a drag counts as one change, recorded on release */
    static Buf b;
    snapshot(&b);
    u32 h = hash_bytes(b.p, b.n, 1);
    if (h == A.hist_hash) return;
    app_changed();
    bool merge = typing && A.hist_at > 0 && A.hist_at == A.nhist - 1 && now_seconds() - A.hist_time < 1.2;
    A.hist_time = now_seconds();
    if (!merge) { history_push(&b, NULL); return; }
    A.hist_hash = h;
    free(A.hist[A.hist_at].s);
    A.hist[A.hist_at].s = xstrndup(b.p, b.n); A.hist[A.hist_at].n = b.n;
}
void app_changed(void) { A.dirty = true; A.autosave_at = now_seconds() + 2; }
/* The files, the code editor and the last ZIP belong to the project that was shown before. */
static void other_project(void) {
    A.files_key = 0; A.over_rev++; A.shipped[0] = 0; A.picture_for = 0;
    editor_free(&A.ed); preview_init(&A.view, true); preview_init(&A.mini, false);
}
void app_take(Project *q, const char *path) {
    Parked *k = xcalloc(1, sizeof *k);
    Buf b = {0};
    snapshot(&b);
    if (A.nhist && hash_bytes(b.p, b.n, 1) != A.hist_hash) history_push(&b, NULL);      /* the very last change counts too */
    swap_parked(k);
    project_free(&A.p);
    A.p = *q;
    STR_SET(A.path, path);
    snapshot(&b);
    history_push(&b, k);
    A.hist_time = 0;                                                      /* typing from now on is a step of its own */
    buf_free(&b);
    app_changed(); A.dirty = !*path;
    other_project();
}
void app_undo(bool redo) {
    if (A.step == STEP_CODE) { editor_undo(&A.ed, redo); return; }      /* the open file has its own history */
    int to = A.hist_at + (redo ? 1 : -1);
    if (to < 0 || to >= A.nhist) { ui_toast(0, redo ? "Nothing to redo" : "Nothing to undo"); return; }
    const char *err = NULL;
    Page before[MAX_PAGES]; int nbefore = A.p.npages, kind = A.p.kind;
    memcpy(before, A.p.pages, sizeof before);
    if (!project_read(&A.p, A.hist[to].s, A.hist[to].n, &err)) { ui_toast(2, "%s", err); return; }
    Parked *other = A.hist[redo ? to : A.hist_at].other;                 /* this step leads into another project */
    if (other) { swap_parked(other); other_project(); }
    else if (nbefore == A.p.npages && kind == A.p.kind) {                /* a new title was undone: the edited file of that page goes back too */
        int at = -1, n = 0;
        for (int i = 0; i < nbefore; i++) if (!str_eq(before[i].slug, A.p.pages[i].slug)) { at = i; n++; }
        if (n == 1) override_move(&A.p, before[at].slug, A.p.pages[at].slug);      /* more than one: pages changed places, none was renamed */
    }
    A.hist_at = to; app_changed();
    Buf b = {0}; snapshot(&b); A.hist_hash = hash_bytes(b.p, b.n, 1); buf_free(&b);
    A.view.edit.field = FD_NONE; ui.focus = 0;
}

/* ---- files --------------------------------------------------------------------------------------------- */
static const char *autosave_path(void) { return tf("%s/session.ctapj", data_dir()); }
static void settings_save(void) { const char *s = tf("{\"dark\":%s}\n", T.dark ? "true" : "false"); file_write(tf("%s/settings.json", data_dir()), s, strlen(s)); }
static void settings_load(void) {
    Buf b = {0}; JMem *m = NULL; JError e; bool dark = false;
    if (file_read(tf("%s/settings.json", data_dir()), &b)) { JNode *j = json_parse(b.p, b.n, &m, &e); dark = json_num(j, "dark", 0) != 0; json_free(m); }
    buf_free(&b);
    theme_set(dark);
}
/* The session is a normal project file that also knows which file it belongs to. */
static void session_save(void) {
    Buf b = {0};
    project_write(&A.p, &b, true);
    while (b.n && b.p[b.n - 1] != '}') b.n--;
    b.n--;
    buf_puts(&b, ",\n\"file\":"); json_quote(&b, A.path, strlen(A.path)); buf_printf(&b, ",\"changed\":%s}\n", A.dirty ? "true" : "false");
    file_write(autosave_path(), b.p, b.n);
    buf_free(&b);
}
static bool session_load(void) {
    Buf b = {0}; JMem *m = NULL; JError e; const char *err;
    bool ok = file_read(autosave_path(), &b) && project_read(&A.p, b.p, b.n, &err);
    if (ok) {
        const JNode *j = json_parse(b.p, b.n, &m, &e);
        const char *file = json_str(j, "file", "");
        if (file[0] == '/' && file_exists(file)) { STR_SET(A.path, file); A.dirty = json_num(j, "changed", 1) != 0; }
        json_free(m);
    }
    buf_free(&b);
    return ok;
}
static void title(void) { plat_title(tf("%s%s - CTapJ", A.dirty && A.path[0] ? "* " : "", A.p.name)); }
static void open_project(const char *path) {
    const char *err = NULL;
    char full[PATH_MAX];
    if (realpath(path, full)) path = full;                               /* the session may be restored from another folder */
    Project q = {0};
    if (!project_load(&q, path, &err)) { ui_toast(2, "%s", err ? err : "The project could not be opened"); return; }
    bool first = !A.nhist, unsaved = !first && (A.dirty || !A.path[0]);
    app_take(&q, path);
    if (first) history_reset();
    app_go(STEP_DESIGN);
    ui_toast(1, unsaved ? "Opened %s. Ctrl+Z brings the previous project back." : "Opened %s", path_base(path));
}
static void save_project(const char *path) {
    if (!project_save(&A.p, path)) { ui_toast(2, "Could not write to %s. Choose another folder.", path); return; }
    STR_SET(A.path, path); A.dirty = false;
    ui_toast(1, "Saved as %s", path_base(path));
}
static void save(bool as) { if (as || !A.path[0]) dialog_open(DLG_SAVE, "Save project", tf("%s.ctapj", to_slug(A.p.name)), "ctapj"); else save_project(A.path); }
void app_files(void) {
    Buf b = {0};
    snapshot(&b);
    buf_printf(&b, "%d %d", A.over_rev, A.p.nassets);
    u32 key = hash_bytes(b.p, b.n, 3) | 1;
    buf_free(&b);
    if (key == A.files_key) return;
    A.files_key = key;
    gen_build(&A.p, &A.files);
}
void app_generate(void) { dialog_open(DLG_SHIP, "Where should the ZIP go?", tf("%s.zip", to_slug(A.p.name)), "zip"); }
static void ship(const char *path) {
    app_files();
    Buf z = {0};
    gen_zip(&A.p, &A.files, &z);
    if (!file_write(path, z.p, z.n)) ui_toast(2, "Could not write to %s. Choose another folder.", path);
    else {
        STR_SET(A.shipped, path); A.shipped_bytes = z.n; A.shipped_files = A.files.n;
        app_go(STEP_SHIP);
        ui_toast(1, "%s is ready", path_base(path));
    }
    buf_free(&z);
}
void app_picture(const char *file) {
    const char *err = NULL, *name = asset_add(&A.p, file, &err);
    if (!name) { ui_toast(2, "%s", err ? err : "This picture could not be read"); return; }
    Block *b = A.picture_for ? block_find(&A.p, A.picture_for) : NULL;
    if (b && (b->type == B_IMAGE || b->type == B_HERO)) STR_SET(b->items, name); else STR_SET(A.p.logo, name);
    A.picture_for = 0; A.over_rev++; app_changed();
    ui_toast(1, b ? "Picture placed" : "Logo updated");
}
void dialog_result(DialogKind kind, const char *path) {
    if (kind == DLG_OPEN) open_project(path);
    else if (kind == DLG_SAVE) save_project(path);
    else if (kind == DLG_SHIP) ship(path);
    else app_picture(path);
}
void app_init(const char *open_path) {
    settings_load();
    preview_init(&A.view, true); preview_init(&A.mini, false);
    project_example(&A.p, 0);
    if (open_path) { open_project(open_path); if (!A.path[0]) history_reset(); }
    else {
        if (file_exists(autosave_path()) && session_load()) ui_toast(0, "Your last session is back");
        history_reset();
    }
}
void app_shutdown(void) {
    session_save();
    settings_save();
    editor_free(&A.ed); gen_free(&A.files); project_free(&A.p);
    for (int i = 0; i < A.nhist; i++) history_free(i);
}
void app_go(int step) {
    if (step == A.step) return;
    A.step = CLAMP(step, 0, STEP_COUNT - 1);
    A.view.edit.field = FD_NONE; ui.focus = 0;
}

/* ---- header --------------------------------------------------------------------------------------------------- */
/* The slogan explains the name: C(hoose) Tap J(ump). Those letters are drawn stronger. */
static float slogan(float x, float y, float size) {
    static const struct { const char *s; bool on; } bits[] = {{"C", true}, {"hoose. ", false}, {"Tap", true}, {". ", false}, {"J", true}, {"ump in.", false}};
    for (int i = 0; i < COUNT(bits); i++) x += draw_text(ui.cv, bits[i].on ? F_BOLD : F_UI, size, x, y, bits[i].s, -1, bits[i].on ? T.text : T.dim);
    return x;
}
static void header(Rect r) {
    Canvas *c = ui.cv;
    fill_rect(c, r, T.panel); fill_rect(c, rect(r.x, r.y + r.h - 1, r.w, 1), T.line);
    r = rect_inset(r, 16, 0);
    ui_logo(c, r.x, r.y + 11, 38);
    float x = r.x + 50;
    x += draw_text(c, F_BOLD, 22, x, r.y + 37, "CTapJ", -1, T.text) + 16;
    if (r.w > 1080) slogan(x, r.y + 36, 15);

    float bx = r.x + r.w - 132;
    if (ui_button(rect(bx, r.y + 11, 132, 40), "Generate", IC_SHIP, BTN_PRIMARY, true)) app_generate();
    bx -= 12;
    #define HBTN(icon, tip) ui_icon_btn(rect(bx -= 38, r.y + 13, 36, 36), icon, tip, false)
    if (HBTN(T.dark ? IC_SUN : IC_MOON, T.dark ? "Light theme" : "Dark theme")) { theme_set(!T.dark); thumbs_forget(); settings_save(); }
    if (HBTN(IC_SAVE, "Save project (Ctrl+S)")) save(false);
    if (HBTN(IC_FOLDER, "Open project (Ctrl+O)")) dialog_open(DLG_OPEN, "Open project", "", "ctapj");
    if (HBTN(IC_REDO, "Redo (Ctrl+Shift+Z)")) app_undo(true);
    if (HBTN(IC_UNDO, "Undo (Ctrl+Z)")) app_undo(false);
    #undef HBTN
    float left = r.w > 1080 ? x + 200 : x;
    if (bx - left > 160) {                                                  /* what is being worked on */
        const char *state = !A.path[0] ? "Not saved to a file yet" : A.dirty ? "Changed since the last save" : "Saved";
        draw_label(c, F_SEMI, 14.5f, rect(left, r.y + 12, bx - left - 16, 20), A.p.name, 2, T.text);
        draw_label(c, F_UI, 12.5f, rect(left, r.y + 31, bx - left - 16, 18), state, 2, T.faint);
    }
}

/* ---- step rail ------------------------------------------------------------------------------------------------------ */
static void rail(Rect r) {
    Canvas *c = ui.cv;
    bool wide = r.w > 100;
    fill_rect(c, r, T.panel); fill_rect(c, rect(r.x + r.w - 1, r.y, 1, r.h), T.line);
    const float rh = 46;
    float y0 = r.y + 14, pos = ui_anim(ui_id("rail"), (float)A.step);
    fill_round(c, rect(r.x + 10, y0 + pos * rh, r.w - 20, rh - 4), 9, T.teal_soft);
    for (int i = 0; i < STEP_COUNT; i++) {
        Rect b = rect(r.x + 10, y0 + (float)i * rh, r.w - 20, rh - 4);
        Hit h = ui_hit_focus(b, 9000 + (u32)i);
        bool on = i == A.step;
        Color col = on ? T.teal : h.hover ? T.text : T.dim;
        if (h.hover) ui.cursor = CUR_HAND;
        draw_icon(c, STEPS[i].icon, wide ? b.x + 13 : b.x + (b.w - 22) * .5f, b.y + 10, 22, col);
        if (wide) draw_label(c, on ? F_SEMI : F_MED, 15, rect(b.x + 47, b.y, b.w - 50, b.h), STEPS[i].name, 0, on ? T.text : col);
        else ui_tip_right(b, STEPS[i].name);
        if (h.clicked) app_go(i);
    }
    if (wide && r.h > 500) {
        float y = r.y + r.h - 58;
        fill_rect(c, rect(r.x + 20, y - 12, r.w - 40, 1), T.line);
        draw_label(c, F_UI, 12.5f, rect(r.x + 20, y, r.w - 30, 18), "a project by", 0, T.faint);
        draw_label(c, F_MED, 13, rect(r.x + 20, y + 18, r.w - 26, 18), "Yunus Emre Vurgun", 0, T.dim);
    }
}

/* ---- frame ----------------------------------------------------------------------------------------------------------------- */
static void shortcuts(void) {
    if (dialog_active()) return;
    if (ui_key('s', MOD_CTRL)) save(false);
    if (ui_key('s', MOD_CTRL | MOD_SHIFT)) save(true);
    if (ui_key('o', MOD_CTRL)) dialog_open(DLG_OPEN, "Open project", "", "ctapj");
    if (ui_key('e', MOD_CTRL)) app_generate();
    for (int i = 0; i < STEP_COUNT; i++) if (ui_key('1' + i, MOD_CTRL)) app_go(i);
    if (!ui.focus && A.step != STEP_CODE) {
        if (ui_key('z', MOD_CTRL)) app_undo(false);
        if (ui_key('z', MOD_CTRL | MOD_SHIFT) || ui_key('y', MOD_CTRL)) app_undo(true);
    }
}
static void live_preview(Rect r) {
    Canvas *c = ui.cv;
    fill_rect(c, r, T.bg); fill_rect(c, rect(r.x, r.y, 1, r.h), T.line);
    Rect top = cut_top(&r, 46);
    draw_label(c, F_MED, 14, rect(top.x + 18, top.y, 200, top.h), "Live preview", 0, T.dim);
    if (ui_button(rect(top.x + top.w - 128, top.y + 7, 116, 32), "Edit design", NULL, BTN_GHOST, true)) app_go(STEP_DESIGN);
    preview_draw(&A.mini, &A.p, r);
}
void app_frame(void) {
    Canvas *c = ui.cv;
    bool input = ui.nkeys > 0 || ui.released || ui.pressed || ui.drop, typing = ui.nkeys > 0;
    fill_rect(c, rect(0, 0, ui.w, ui.h), T.bg);
    shortcuts();
    if (ui.drop && !dialog_active()) {                                       /* files dropped anywhere on the window */
        LineIter it = {ui.drop}; const char *f = next_line(&it);
        if (f && str_ends(f, ".ctapj")) open_project(f);
        else if (f) { Block *b = A.step == STEP_DESIGN && A.view.sel ? block_find(&A.p, A.view.sel) : NULL; A.picture_for = b && (b->type == B_IMAGE || b->type == B_HERO) ? b->id : 0; app_picture(f); }
    }
    Rect r = rect(0, 0, ui.w, ui.h), head = cut_top(&r, 62), side = cut_left(&r, ui.w >= 1100 ? 188 : 64);
    if (((A.step >= STEP_STACK && A.step <= STEP_DETAILS) || A.step == STEP_SHIP) && r.w > 1000) live_preview(cut_right(&r, MIN(r.w * .42f, 640)));
    static void (*const screens[STEP_COUNT])(Rect) = {step_start, step_stack, step_abilities, step_brand, step_details, step_design, step_code, step_ship};
    ui_push_id((u32)A.step + 100);
    clip_push(c, r);
    screens[A.step](r);
    clip_pop(c);
    ui_pop_id();
    header(head);
    rail(side);
    dialog_frame();

    if (input || ui.active) history_tick(typing);
    if (input) title();
    if (A.autosave_at > 0) { if (ui.time >= A.autosave_at) { session_save(); A.autosave_at = 0; } else ui_wake_in(A.autosave_at - ui.time + .01); }
}
