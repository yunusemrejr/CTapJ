/* codeview.c - the Code screen: every generated file, editable before anything is written.
 *
 * Edits are kept as overrides in the project. When the design changes later, untouched
 * files are generated again while edited ones stay exactly as the user left them. */
#include "app.h"
#include <stdio.h>
#include <stdlib.h>

static Scroll tree_scroll;
static char query[64];
static bool adding; static char new_name[160];

static void open_file(const char *path) {
    int i = gen_find(&A.files, path);
    if (i < 0 || A.files.f[i].binary) return;
    editor_open(&A.ed, path, A.files.f[i].data.p ? A.files.f[i].data.p : "", A.files.f[i].data.n);
}
static int by_path(const void *a, const void *b) {                 /* folders first, then names */
    const char *x = A.files.f[*(const int *)a].path, *y = A.files.f[*(const int *)b].path;
    for (;;) {
        size_t n = strcspn(x, "/"), m = strcspn(y, "/");
        if (n == m && !strncmp(x, y, n) && x[n] && y[m]) { x += n + 1; y += m + 1; continue; }
        bool dx = x[n] == '/', dy = y[m] == '/';
        return dx != dy ? (int)dy - (int)dx : strcmp(x, y);
    }
}
static const char *file_icon(const GenFile *f) { return f->binary ? IC_IMAGE : f->exec ? IC_TERM : IC_FILE; }

static void tree(Rect r) {
    Canvas *c = ui.cv;
    fill_rect(c, r, T.panel); fill_rect(c, rect(r.x + r.w - 1, r.y, 1, r.h), T.line);
    Rect top = rect_inset(cut_top(&r, 52), 12, 8);
    bool add = ui_icon_btn(cut_right(&top, 36), IC_PLUS, "New file", false); cut_right(&top, 6);
    ui_text(top, ui_id("filter"), query, sizeof query, "Find a file", TF_SEARCH);
    if (add) { adding = true; new_name[0] = 0; ui_focus_text(ui_id("new"), new_name); }
    if (adding) {
        Rect q = rect_inset(cut_top(&r, 44), 12, 3); u32 id = ui_id("new");
        bool ok = ui_key(K_ENTER, 0), no = ui_key(K_ESC, 0);
        ui_text(q, id, new_name, sizeof new_name, "folder/name.ext", TF_MONO);
        if (ok && new_name[0]) {
            if (gen_find(&A.files, new_name) >= 0) ui_toast(2, "%s exists already", new_name);
            else if (new_name[0] == '/' || strstr(new_name, "..")) ui_toast(2, "Use a path inside the project, such as docs/notes.md");
            else { override_set(&A.p, new_name, "", 0, false); A.over_rev++; app_files(); open_file(new_name); adding = false; }
        } else if (no || (ui.focus != id && !add)) adding = false;
    }
    int *order = frame_alloc(sizeof(int) * (size_t)(A.files.n + 1)), n = 0;
    for (int i = 0; i < A.files.n; i++) if (str_match(A.files.f[i].path, query)) order[n++] = i;
    qsort(order, (size_t)n, sizeof(int), by_path);
    Rect ct = ui_scroll_begin(r, 6000, &tree_scroll);
    float y = ct.y + 4; char dir[256] = "";
    static u32 closed[64]; static int nclosed;                      /* folded folders, by name hash */
    for (int k = 0; k < n; k++) {
        const GenFile *f = &A.files.f[order[k]];
        const char *base = path_base(f->path);
        char d[256]; STR_SET(d, tf("%.*s", (int)(base - f->path), f->path));
        int fold = -1;
        for (int i = 0; i < nclosed; i++) if (closed[i] == hash_str(d, 5)) fold = i;
        if (!str_eq(d, dir)) {
            STR_SET(dir, d);
            if (d[0]) {
                Rect b = rect(ct.x + 6, y, ct.w - 12, 28); y += 28;
                Hit h = ui_hit(b, hash_str(d, 6));
                if (h.hover) { fill_round(c, b, 6, T.sunken); ui.cursor = CUR_HAND; }
                draw_icon(c, fold >= 0 ? IC_CHEV_R : IC_CHEV_D, b.x + 4, b.y + 6, 16, T.faint);
                draw_label(c, F_MED, 13.5f, rect(b.x + 24, b.y, b.w - 28, b.h), tf("%.*s", (int)strlen(d) - 1, d), 0, T.dim);
                if (h.clicked) { if (fold >= 0) closed[fold] = closed[--nclosed]; else if (nclosed < COUNT(closed)) closed[nclosed++] = hash_str(d, 5); }
            }
        }
        if (fold >= 0 && d[0]) continue;
        Rect b = rect(ct.x + 6, y, ct.w - 12, 28); y += 28;
        if (!clip_visible(c, b)) continue;
        bool on = str_eq(A.ed.path, f->path);
        Hit h = ui_hit(b, hash_str(f->path, 8));
        if (on || h.hover) fill_round(c, b, 6, on ? T.teal_soft : T.sunken);
        if (h.hover) ui.cursor = f->binary ? CUR_ARROW : CUR_HAND;
        float in = d[0] ? 22 : 4;
        draw_icon(c, file_icon(f), b.x + in, b.y + 6, 16, on ? T.teal : T.faint);
        draw_label(c, on ? F_MED : F_UI, 13.5f, rect(b.x + in + 22, b.y, b.w - in - 44, b.h), base, 0, f->binary ? T.faint : T.text);
        if (f->edited) { fill_circle(c, b.x + b.w - 12, b.y + 14, 4, T.key); ui_tip(b, "Edited by you"); }
        if (h.pressed && !f->binary) { open_file(f->path); A.ed.wants_focus = true; }
        if (h.clicked && f->binary) ui_toast(0, "%s is a picture. Change it in Brand or Design.", base);
    }
    ui_scroll_end(r, 6000, &tree_scroll, y + 8 - ct.y);
}
void step_code(Rect r) {
    Canvas *c = ui.cv;
    app_files();
    if (gen_find(&A.files, A.ed.path) < 0) {                        /* first visit, or the file disappeared with a change of language */
        static const char *const first[] = {"core.py", "core.js", "core.ts", "core.go", "core.rs", "Core.java", "Core.php", "core.php", "core.c", "core.cpp", "README.md"};
        const char *best = NULL;
        for (int k = 0; k < COUNT(first) && !best; k++) for (int i = 0; i < A.files.n; i++) if (str_eq(path_base(A.files.f[i].path), first[k])) { best = A.files.f[i].path; break; }
        if (best) open_file(best);
    } else {                                                        /* the design changed underneath an untouched file: show the new text */
        const GenFile *f = &A.files.f[gen_find(&A.files, A.ed.path)];
        if (!f->edited && (A.ed.t.n != f->data.n || (f->data.n && memcmp(A.ed.t.p, f->data.p, f->data.n) != 0))) { open_file(f->path); A.ed.wants_focus = false; }
    }
    int before = A.p.nover;
    tree(cut_left(&r, r.w < 760 ? 190 : 250));
    if (A.p.nover != before) app_changed();                         /* a new file */
    int at = gen_find(&A.files, A.ed.path);
    bool edited = at >= 0 && A.files.f[at].edited;

    Rect bar = cut_top(&r, 44);
    fill_rect(c, bar, T.panel); fill_rect(c, rect(bar.x, bar.y + 43, bar.w, 1), T.line);
    bar = rect_inset(bar, 14, 6);
    static const char *const more[] = {"Copy the whole file", "Remove from the project"}; u32 mid = ui_id("file-menu");
    if (ui_icon_btn(cut_right(&bar, 32), IC_MORE, "More", false)) ui_menu_open(mid, more, 2);
    int m = ui_menu_result(mid);
    if (m == 0) { plat_clip_set(A.ed.t.p, A.ed.t.n); ui_toast(1, "Copied"); }
    if (m == 1 && at >= 0) { char gone[256]; STR_SET(gone, A.ed.path); override_set(&A.p, gone, "", 0, true); A.over_rev++; app_changed(); A.ed.path[0] = 0; app_files(); ui_toast(1, "%s will not be part of the app", gone); return; }
    int removed = 0; for (int i = 0; i < A.p.nover; i++) removed += A.p.over[i].removed;
    if (removed && ui_button(cut_right(&bar, 150), tf("Restore %d file%s", removed, removed == 1 ? "" : "s"), IC_REFRESH, BTN_GHOST, true)) { for (int i = A.p.nover; i-- > 0;) if (A.p.over[i].removed) override_clear(&A.p, A.p.over[i].path); A.over_rev++; app_changed(); }
    if (edited && ui_button(cut_right(&bar, 190), "Back to generated", IC_UNDO, BTN_GHOST, true)) {
        char keep[256]; STR_SET(keep, A.ed.path);
        override_clear(&A.p, keep); A.over_rev++; app_changed(); app_files();
        if (gen_find(&A.files, keep) >= 0) { open_file(keep); ui_toast(1, "Your changes to %s were removed", path_base(keep)); } else A.ed.path[0] = 0;
        return;
    }
    draw_label(c, F_MED, 14.5f, bar, A.ed.path, 0, T.text);
    float w = text_width(c, F_MED, 14.5f, A.ed.path, -1);
    if (edited && w + 90 < bar.w) ui_chip(rect(bar.x + w + 12, bar.y + 5, 62, 22), "Edited", col_mix(T.panel, T.key, .35f), T.text);

    if (!A.ed.t.p) return;
    Problems found;                                                 /* results of a compiler check started earlier */
    static u32 checked_rev; int st = deep_check_poll(&found);
    if (st == 0) ui_wake_in(.1);
    A.ed.checking = st == 0;
    if (st == 1) { if (checked_rev == A.ed.rev) { A.ed.prob = found; A.ed.deep = true; } ui.animating = true; ui_toast(found.n ? 2 : 1, found.n == 1 ? "1 problem found" : found.n ? "%d problems found" : "No problems found", found.n); }
    A.ed.blocked = dialog_active();
    if (editor_draw(&A.ed, r, ui_id("editor"))) {
        override_set(&A.p, A.ed.path, A.ed.t.p, A.ed.t.n, false);
        app_changed();
        if (at >= 0) {                                              /* patch the file list, so typing never triggers a full build */
            GenFile *f = &A.files.f[at];
            f->data.n = 0; buf_add(&f->data, A.ed.t.p, A.ed.t.n); f->edited = true;
        }
    }
    if (A.ed.ask_check) { A.ed.ask_check = false; checked_rev = A.ed.rev; if (!deep_check_start(&A.files, A.ed.path, A.ed.lang)) ui_toast(2, "The check could not be started"); ui_wake_in(.1); }
}
