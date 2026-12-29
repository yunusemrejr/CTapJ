/* dialog.c - CTapJ's own file dialog: open, save, pictures. */
#define _GNU_SOURCE
#include "app.h"
#include "codec.h"
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

typedef struct { char name[256]; bool dir; long long size; } Entry;
static struct {
    DialogKind kind; char title[64], dir[1024], name[256], exts[64], filter[64];
    Entry *e; int n, cap, sel; Scroll sc; bool fresh; u32 sure; Image preview; char preview_of[1300];
} D;

bool dialog_active(void) { return D.kind != DLG_NONE; }
static bool saving(void) { return D.kind == DLG_SAVE || D.kind == DLG_SHIP; }
static bool ext_ok(const char *name) {
    const char *x = path_ext(name);
    for (const char *p = D.exts; *p;) { size_t n = strcspn(p, " "); if (strlen(x) == n && !strncasecmp(p, x, n)) return true; p += n; while (*p == ' ') p++; }
    return false;
}
static int by_kind(const void *a, const void *b) { const Entry *x = a, *y = b; return x->dir != y->dir ? y->dir - x->dir : strcasecmp(x->name, y->name); }
static void list(void) {
    DIR *d = opendir(D.dir);
    D.n = 0; D.sel = -1; D.sc = (Scroll){0};
    if (!d) return;
    for (struct dirent *x; (x = readdir(d));) {
        if (x->d_name[0] == '.') continue;
        struct stat st;
        if (stat(tf("%s/%s", D.dir, x->d_name), &st) != 0) continue;
        if (!S_ISDIR(st.st_mode) && !ext_ok(x->d_name)) continue;
        if (D.n == D.cap) { D.cap = D.cap ? D.cap * 2 : 128; D.e = xrealloc(D.e, sizeof(Entry) * (size_t)D.cap); }
        Entry *e = &D.e[D.n++];
        STR_SET(e->name, x->d_name); e->dir = S_ISDIR(st.st_mode); e->size = (long long)st.st_size;
    }
    closedir(d);
    if (D.n) qsort(D.e, (size_t)D.n, sizeof(Entry), by_kind);
}
static void enter(const char *dir) {
    char real[4096];
    if (realpath(dir, real) && dir_exists(real)) { STR_SET(D.dir, real); D.filter[0] = 0; list(); }
}
void dialog_open(DialogKind kind, const char *title, const char *name, const char *exts) {
    static char last[2][1024];                               /* start where the user was last time: pictures and projects apart */
    static int group;
    if (D.dir[0]) STR_SET(last[group], D.dir);
    group = kind == DLG_LOGO || kind == DLG_PICTURE;
    D.kind = kind; D.fresh = true; D.sure = 0;
    STR_SET(D.title, title); STR_SET(D.name, name); STR_SET(D.exts, exts);
    const char *first = tf("%s/%s", home_dir(), group ? "Pictures" : kind == DLG_SHIP ? "Downloads" : "Documents");
    enter(last[group][0] && dir_exists(last[group]) ? last[group] : dir_exists(first) ? first : home_dir());
}
static void finish(const char *path) { DialogKind k = D.kind; D.kind = DLG_NONE; ui.focus = 0; dialog_result(k, path); }
static const char *human_size(long long n) { return n < 1024 ? tf("%lld B", n) : n < 1024 * 1024 ? tf("%.0f KB", (double)n / 1024) : tf("%.1f MB", (double)n / 1048576); }

void dialog_frame(void) {
    if (!D.kind) return;
    Canvas *c = ui.cv;
    fill_rect(c, rect(0, 0, ui.w, ui.h), col_alpha(RGB(0x04090B), .45f));
    Rect box = rect(0, 0, MIN(ui.w - 40, 760), MIN(ui.h - 40, 560));
    box.x = roundf((ui.w - box.w) * .5f); box.y = roundf((ui.h - box.h) * .45f);
    ui_layer_begin(1, box, true);
    draw_shadow(c, box, 14, 40, 14, col_alpha(RGB(0), .4f));
    fill_round(c, box, 14, T.panel); stroke_round(c, box, 14, 1, T.line2);
    Rect in = rect_inset(box, 20, 18), top = cut_top(&in, 34);
    bool pictures = D.kind == DLG_LOGO || D.kind == DLG_PICTURE;
    if (ui_icon_btn(cut_right(&top, 34), IC_X, "Close (Esc)", false) || (!ui_popup_open() && ui_key(K_ESC, 0))) { D.kind = DLG_NONE; ui.focus = 0; }
    draw_text(c, F_BOLD, 20, top.x, top.y + 24, D.title, -1, T.text);
    cut_top(&in, 8);

    Rect bar = cut_top(&in, 36);
    if (ui_icon_btn(cut_left(&bar, 36), IC_UP, "Parent folder", false)) enter(tf("%s/..", D.dir));
    cut_left(&bar, 6);
    u32 fid = ui_id("dialog-filter");
    ui_text(cut_right(&bar, 190), fid, D.filter, sizeof D.filter, "Filter", TF_SEARCH);
    cut_right(&bar, 10);
    float x = bar.x;                                        /* breadcrumbs: each part of the path is a button */
    clip_push(c, bar);
    float need = text_width(c, F_UI, 14, D.dir, -1) + 60;
    if (need > bar.w) x -= need - bar.w;
    char part_path[1024] = "";
    for (const char *p = D.dir; *p;) {
        while (*p == '/') p++;
        size_t n = strcspn(p, "/");
        if (!n && part_path[0]) break;
        STR_SET(part_path, *p ? tf("%s/%.*s", part_path, (int)n, p) : "/");
        const char *label = n ? tf("%.*s", (int)n, p) : "/";
        float w = text_width(c, F_UI, 14, label, -1) + 14;
        Rect r = rect(x, bar.y + 4, w, 28);
        Hit h = ui_hit(r, hash_str(part_path, 77));
        if (h.hover) { fill_round(c, r, 6, T.line); ui.cursor = CUR_HAND; }
        draw_label(c, p[n] ? F_UI : F_MED, 14, r, label, 1, p[n] ? T.dim : T.text);
        if (h.clicked) { enter(part_path); break; }
        x += w; p += n;
        if (*p) { draw_label(c, F_UI, 14, rect(x, bar.y, 8, 36), "/", 1, T.faint); x += 8; }
    }
    clip_pop(c);
    cut_top(&in, 10);

    Rect foot = cut_bottom(&in, 38);
    cut_bottom(&in, 14);
    static const char *const places[] = {"Home", "Desktop", "Documents", "Downloads", "Pictures"};
    Rect side = cut_left(&in, 132);
    for (int i = 0; i < COUNT(places); i++) {
        const char *path = i ? tf("%s/%s", home_dir(), places[i]) : home_dir();
        if (!dir_exists(path)) continue;
        Rect r = cut_top(&side, 34); r.w -= 10;
        Hit h = ui_hit_focus(r, hash_str(path, 78));
        bool on = str_eq(path, D.dir);
        if (on || h.hover) fill_round(c, r, 7, on ? T.teal_soft : T.sunken);
        if (h.hover) ui.cursor = CUR_HAND;
        draw_icon(c, IC_FOLDER, r.x + 9, r.y + 8, 18, on ? T.teal : T.dim); draw_label(c, on ? F_MED : F_UI, 14, rect(r.x + 34, r.y, r.w - 34, r.h), places[i], 0, T.text);
        if (h.clicked) enter(path);
    }
    if (pictures && in.w > 420) {                           /* picture preview on the right */
        Rect pv = cut_right(&in, 170); cut_right(&in, 12);
        fill_round(c, pv, 10, T.sunken);
        const char *path = D.sel >= 0 && !D.e[D.sel].dir ? tf("%s/%s", D.dir, D.e[D.sel].name) : "";
        if (!str_eq(path, D.preview_of)) {
            Buf b = {0}; const char *err;
            image_free(&D.preview); STR_SET(D.preview_of, path);
            if (*path && file_read(path, &b) && !image_decode((u8 *)b.p, b.n, &D.preview, &err)) D.preview = (Image){0};
            buf_free(&b);
        }
        if (D.preview.px) { draw_image(c, &D.preview, fit_rect(rect_inset(pv, 14, 40), (float)D.preview.w, (float)D.preview.h), 4); draw_label(c, F_UI, 13, rect(pv.x, pv.y + pv.h - 32, pv.w, 20), tf("%d x %d", D.preview.w, D.preview.h), 1, T.dim); }
        else draw_wrapped(c, F_UI, 13, 19, rect(pv.x + 16, pv.y + pv.h * .5f - 28, pv.w - 32, 0), *path ? "This picture cannot be read" : "Select a picture to see it here", 1, T.faint);
    }
    fill_round(c, in, 9, T.raised); stroke_round(c, in, 9, 1, T.line);
    Rect view = rect_inset(in, 5, 5), ct = ui_scroll_begin(view, 5001, &D.sc);
    float y = ct.y; int shown = 0;
    bool keys = ui.focus == 0 || ui.focus == fid;
    bool picked = false;
    int move = keys && ui_key(K_DOWN, 0) ? 1 : keys && ui_key(K_UP, 0) ? -1 : 0, prev = -1, first = -1; bool take = false;
    for (int i = 0; i < D.n; i++) {
        Entry *e = &D.e[i];
        if (D.filter[0] && !str_match(e->name, D.filter)) continue;
        if (first < 0) first = i;
        Rect r = rect(ct.x, y, ct.w, 32); y += 32; shown++;
        if (move == 1 && take) { D.sel = i; take = false; move = 0; }
        else if (move == 1 && D.sel == i) take = true;
        else if (move == -1 && D.sel == i && prev >= 0) { D.sel = prev; move = 0; }
        prev = i;
        if (!clip_visible(c, r)) continue;
        Hit h = ui_hit(r, 5100 + (u32)i);
        if (D.sel == i) fill_round(c, r, 7, T.teal_soft); else if (h.hover) fill_round(c, r, 7, T.sunken);
        if (h.hover) ui.cursor = CUR_HAND;
        draw_icon(c, e->dir ? IC_FOLDER : pictures ? IC_IMAGE : IC_FILE, r.x + 9, r.y + 7, 18, e->dir ? T.teal : T.dim);
        draw_label(c, F_UI, 14, rect(r.x + 36, r.y, r.w - 120, r.h), e->name, 0, T.text);
        if (!e->dir) draw_label(c, F_UI, 13, rect(r.x + r.w - 90, r.y, 80, r.h), human_size(e->size), 2, T.faint);
        if (h.pressed) { D.sel = i; ui.focus = 0; if (saving() && !e->dir) STR_SET(D.name, e->name); }
        if (h.dbl) { if (e->dir) { enter(tf("%s/%s", D.dir, e->name)); break; } if (saving()) { picked = true; break; } finish(tf("%s/%s", D.dir, e->name)); break; }
    }
    if (move == 1 && D.sel < 0) D.sel = first;
    if (!shown) draw_label(c, F_UI, 14, rect(ct.x, ct.y + 16, ct.w, 30), D.n ? "Nothing matches the filter" : saving() ? "No files of this type here yet" : "No matching files in this folder", 1, T.faint);
    ui_scroll_end(view, 5001, &D.sc, y - ct.y);

    /* footer: file name when saving, then the action */
    const char *act = D.kind == DLG_SHIP ? "Generate here" : D.kind == DLG_SAVE ? "Save" : D.kind == DLG_OPEN ? "Open" : "Use picture";
    bool dir_sel = D.sel >= 0 && D.sel < D.n && D.e[D.sel].dir, ready = saving() ? D.name[0] != 0 : D.sel >= 0 && D.sel < D.n;
    Rect ok = cut_right(&foot, 150);
    u32 nid = ui_id("dialog-name");
    if (saving()) {
        cut_right(&foot, 12);
        draw_label(c, F_MED, 14, cut_left(&foot, 88), "File name", 0, T.dim);
        if (D.fresh) { ui_focus_text(nid, D.name); D.fresh = false; }
        ui_text(foot, nid, D.name, sizeof D.name, "name", 0);
    } else draw_label(c, F_UI, 13, foot, pictures ? "PNG, JPEG, SVG and BMP. You can also drop a file on the window." : "CTapJ projects end in .ctapj", 0, T.faint);
    bool go = picked | ui_button(ok, dir_sel && !saving() ? "Open folder" : act, NULL, BTN_PRIMARY, ready) || (ready && !ui_popup_open() && (ui.focus == nid || ui.focus == fid || !ui.focus) && ui_key(K_ENTER, 0));
    ui_layer_end();
    if (!go || !D.kind) return;
    if (!saving()) { const char *p = tf("%s/%s", D.dir, D.e[D.sel].name); if (dir_sel) enter(p); else finish(p); return; }
    const char *ext = tf(".%.*s", (int)strcspn(D.exts, " "), D.exts), *path = tf("%s/%s%s", D.dir, D.name, str_ends(D.name, ext) ? "" : ext);
    u32 h = hash_str(path, 1);
    if (file_exists(path) && h != D.sure && !str_eq(path, D.kind == DLG_SHIP ? A.shipped : A.path)) {      /* one more press for a file that is not ours */
        D.sure = h;
        ui_toast(2, "%s exists already. Press again to replace it.", path_base(path));
        return;
    }
    finish(path);
}
