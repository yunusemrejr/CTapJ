/* gui.c - desktop window built with GTK 4.
 *
 * Every control sits at the position chosen in the designer; controls that stretch keep
 * their distance to the right or bottom edge. */
@@if cmds
#include "core.h"
@@else
#include "util.h"
@@end

#include <gtk/gtk.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = @@{win.w}, HEIGHT = @@{win.h}, SIDE = @@{win.side} };

typedef struct { const char *type, *name, *text, *value, *action, *arg; int x, y, w, h; bool grow_w, grow_h; const char *options[12]; } Control;
typedef struct { const char *id, *title; const Control *controls; int n; } Screen;

@@for p in pages
static const Control screen_@@{p.n}[] = {
@@for b in p.blocks
    {"@@{b.type}", "@@{b.name}", "@@{b.title|json}", "@@{b.init|json}", "@@{b.action}", "@@{b.arg}", @@{b.x}, @@{b.y}, @@{b.w}, @@{b.h}, @@{?b.gw:true}@@{?!b.gw:false}, @@{?b.gh:true}@@{?!b.gh:false}, {@@{b.option_list}@@{?!b.option_list:NULL}}},
@@end
    {0},
};
@@end
static const Screen screens[] = {
@@for p in pages
    {"@@{p.slug}", "@@{p.title|json}", screen_@@{p.n}, sizeof screen_@@{p.n} / sizeof(Control) - 1},
@@end
};
enum { SCREENS = sizeof screens / sizeof *screens };

static const char CSS[] =
    "window, .page { background: @@{brand.bg}; color: @@{brand.fg}; font-family: \"@@{brand.font_body|json|json}\", sans-serif; font-size: 14px; }"
    ".side { background: @@{brand.surface}; border-right: 1px solid @@{brand.line}; }"
    ".side list { background: transparent; } .side row { padding: 8px 14px; } .side row:selected { background: @@{brand.primary}; color: @@{brand.on_primary}; }"
    ".app-name { font-size: 17px; font-weight: bold; padding: 16px; }"
    ".heading { font-family: \"@@{brand.font_head|json|json}\", sans-serif; font-size: 24px; font-weight: bold; } .hint { color: @@{brand.muted}; }"
    "entry, textview, textview text, dropdown > button { background: @@{brand.surface}; color: @@{brand.fg}; }"
    "entry, scrolledwindow.area, dropdown > button, .panel { border: 1px solid @@{brand.line}; border-radius: 6px; }"
    "textview { font-family: monospace; font-size: 13px; }"
    ".plain { background: @@{brand.surface}; color: @@{brand.fg}; border: 1px solid @@{brand.line}; }"
    ".brand { background: @@{brand.primary}; color: @@{brand.on_primary}; font-weight: bold; }"
    ".line { background: @@{brand.line}; } .panel { background: @@{brand.surface}; }";

static GtkWidget *window, *stack, *widgets[SCREENS][64];

/* ---- reading and writing fields ------------------------------------------------------------------ */
static int find_control(int screen, const char *name) {
    for (int i = 0; i < screens[screen].n; i++) if (!strcmp(screens[screen].controls[i].name, name)) return i;
    return -1;
}
static GtkWidget *text_view(GtkWidget *scroller) { return gtk_scrolled_window_get_child(GTK_SCROLLED_WINDOW(scroller)); }
static char *get_field(int screen, int i) {                 /* free() the result */
    const Control *c = &screens[screen].controls[i];
    GtkWidget *w = widgets[screen][i];
    if (!strcmp(c->type, "input")) return dup_text(gtk_editable_get_text(GTK_EDITABLE(w)));
    if (!strcmp(c->type, "check")) return dup_text(gtk_check_button_get_active(GTK_CHECK_BUTTON(w)) ? "yes" : "no");
    if (!strcmp(c->type, "select")) return dup_text(c->options[gtk_drop_down_get_selected(GTK_DROP_DOWN(w))]);
    if (strcmp(c->type, "area")) return dup_text("");
    GtkTextIter a, b;
    GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(text_view(w)));
    gtk_text_buffer_get_bounds(buffer, &a, &b);
    char *text = gtk_text_buffer_get_text(buffer, &a, &b, FALSE), *copy = dup_text(text);
    g_free(text);
    return copy;
}
static void set_field(int screen, int i, const char *text) {
    const Control *c = &screens[screen].controls[i];
    GtkWidget *w = widgets[screen][i];
    char *valid = g_utf8_make_valid(text, -1);
    if (!strcmp(c->type, "input")) gtk_editable_set_text(GTK_EDITABLE(w), valid);
    else if (!strcmp(c->type, "area")) gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(text_view(w))), valid, -1);
    else if (!strcmp(c->type, "check")) gtk_check_button_set_active(GTK_CHECK_BUTTON(w), !strcmp(text, "yes"));
    g_free(valid);
}
static void message(const char *text) {
    GtkAlertDialog *d = gtk_alert_dialog_new("%s", text);
    gtk_alert_dialog_show(d, GTK_WINDOW(window));
    g_object_unref(d);
}
@@if cmds

/* ---- running an ability without freezing the window ------------------------------------------------ */
typedef struct { int screen; const char *id; Args args; char *result; } Job;

static gboolean job_done(gpointer data) {
    Job *j = data;
    int out = find_control(j->screen, "output");
    if (out >= 0) set_field(j->screen, out, j->result); else message(j->result);
    free(j->result);
    args_free(&j->args);
    free(j);
    return G_SOURCE_REMOVE;
}
static gpointer job_work(gpointer data) {
    Job *j = data;
    char *error = NULL;
    j->result = run(j->id, &j->args, &error);
    if (!j->result) {
        Buf b = {0};
        buf_printf(&b, "Error: %s", error ? error : "?");
        j->result = buf_take(&b);
    }
    free(error);
    g_idle_add(job_done, j);
    return NULL;
}
static void start_job(int screen, const char *id) {
    Job *j = mem(NULL, sizeof *j);
    *j = (Job){.screen = screen, .id = id};
    for (int i = 0; i < screens[screen].n; i++) {
        const Control *c = &screens[screen].controls[i];
        bool field = !strcmp(c->type, "input") || !strcmp(c->type, "area") || !strcmp(c->type, "select") || !strcmp(c->type, "check");
        if (!field || !strcmp(c->name, "output")) continue;
        char *value = get_field(screen, i);
        args_set(&j->args, c->name, value);
        free(value);
    }
    int out = find_control(screen, "output");
    if (out >= 0) set_field(screen, out, "Working...");
    g_thread_unref(g_thread_new("job", job_work, j));
}
@@end

/* ---- buttons ------------------------------------------------------------------------------------------ */
typedef struct { int screen; const Control *control; } Button;

static void open_ready(GObject *dialog, GAsyncResult *result, gpointer data) {
    Button *b = data;
    GFile *file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(dialog), result, NULL);
    if (!file) return;
    char *path = g_file_get_path(file), *text = path ? read_file(path, NULL) : NULL;
    int i = find_control(b->screen, b->control->arg);
    if (text && i >= 0) set_field(b->screen, i, text);
    if (!text) message("This file cannot be read.");
    free(text);
    g_free(path);
    g_object_unref(file);
}
static void save_ready(GObject *dialog, GAsyncResult *result, gpointer data) {
    Button *b = data;
    GFile *file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(dialog), result, NULL);
    int i = find_control(b->screen, b->control->arg);
    if (!file) return;
    char *path = g_file_get_path(file), *text = i >= 0 ? get_field(b->screen, i) : dup_text("");
    if (!path || !write_file(path, text, strlen(text))) message("The file could not be written.");
    free(text);
    g_free(path);
    g_object_unref(file);
}
/* Runs what a button is bound to: run:ability, open:field, save:field, goto:screen... */
static void clicked(GtkButton *button, gpointer data) {
    (void)button;
    Button *b = data;
    const char *action = b->control->action, *arg_name = b->control->arg;
    if (!strcmp(action, "open") || !strcmp(action, "save")) {
        GtkFileDialog *d = gtk_file_dialog_new();
        if (*action == 'o') gtk_file_dialog_open(d, GTK_WINDOW(window), NULL, open_ready, b); else gtk_file_dialog_save(d, GTK_WINDOW(window), NULL, save_ready, b);
        g_object_unref(d);
    } else if (!strcmp(action, "copy")) {
        int i = find_control(b->screen, arg_name);
        char *text = i >= 0 ? get_field(b->screen, i) : dup_text("");
        gdk_clipboard_set_text(gtk_widget_get_clipboard(window), text);
        free(text);
    } else if (!strcmp(action, "clear")) { for (int i = 0; i < screens[b->screen].n; i++) set_field(b->screen, i, ""); }
    else if (!strcmp(action, "goto")) gtk_stack_set_visible_child_name(GTK_STACK(stack), arg_name);
    else if (!strcmp(action, "about")) message(APP_NAME " " APP_VERSION "\n" APP_AUTHOR);
    else if (!strcmp(action, "quit")) gtk_window_close(GTK_WINDOW(window));
@@if cmds
    else if (!strcmp(action, "run")) start_job(b->screen, arg_name);
@@end
}

/* ---- building the window -------------------------------------------------------------------------------- */
static GtkWidget *create(int screen, const Control *c) {
    GtkWidget *w;
    if (!strcmp(c->type, "heading") || !strcmp(c->type, "label")) {
        w = gtk_label_new(c->text);
        gtk_label_set_xalign(GTK_LABEL(w), 0);
        gtk_label_set_ellipsize(GTK_LABEL(w), PANGO_ELLIPSIZE_END);
        gtk_widget_add_css_class(w, *c->type == 'h' ? "heading" : "hint");
    } else if (!strcmp(c->type, "input")) {
        w = gtk_entry_new();
        gtk_editable_set_text(GTK_EDITABLE(w), c->value);
    } else if (!strcmp(c->type, "area")) {
        GtkWidget *view = gtk_text_view_new();
        gtk_text_view_set_left_margin(GTK_TEXT_VIEW(view), 10);
        gtk_text_view_set_top_margin(GTK_TEXT_VIEW(view), 8);
        gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(view)), c->value, -1);
        w = gtk_scrolled_window_new();
        gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(w), view);
        gtk_widget_add_css_class(w, "area");
    } else if (!strcmp(c->type, "select")) w = gtk_drop_down_new_from_strings(c->options);
    else if (!strcmp(c->type, "check")) w = gtk_check_button_new_with_label(c->text);
    else if (!strcmp(c->type, "button")) {
        Button *b = mem(NULL, sizeof *b);                     /* lives as long as the window */
        *b = (Button){screen, c};
        w = gtk_button_new_with_label(c->text);
        gtk_widget_add_css_class(w, !strcmp(c->value, "brand") ? "brand" : "plain");
        g_signal_connect(w, "clicked", G_CALLBACK(clicked), b);
    } else if (!strcmp(c->type, "picture")) {
        const char *root = getenv("APP_ROOT");
        char *path = g_build_filename(root ? root : ".", "icon.png", NULL);
        w = gtk_picture_new_for_filename(path);
        g_free(path);
    } else {
        w = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_add_css_class(w, !strcmp(c->type, "line") ? "line" : "panel");
    }
    return w;
}
/* Called on every frame while the window is visible; does nothing unless its size changed. */
static gboolean arrange(GtkWidget *page, GdkFrameClock *clock, gpointer data) {
    (void)clock;
    static int last_w[SCREENS], last_h[SCREENS];
    int screen = GPOINTER_TO_INT(data), w = gtk_widget_get_width(page), h = gtk_widget_get_height(page);
    if (w == last_w[screen] && h == last_h[screen]) return G_SOURCE_CONTINUE;
    last_w[screen] = w;
    last_h[screen] = h;
    for (int i = 0; i < screens[screen].n; i++) {
        const Control *c = &screens[screen].controls[i];
        int cw = c->grow_w ? w - (WIDTH - SIDE - c->w) : c->w, ch = c->grow_h ? h - (HEIGHT - c->h) : c->h;
        gtk_widget_set_size_request(widgets[screen][i], cw > 40 || !c->grow_w ? cw : 40, ch > 40 || !c->grow_h ? ch : 40);
    }
    return G_SOURCE_CONTINUE;
}
static void row_selected(GtkListBox *list, GtkListBoxRow *row, gpointer data) {
    (void)list; (void)data;
    if (row) gtk_stack_set_visible_child_name(GTK_STACK(stack), screens[gtk_list_box_row_get_index(row)].id);
}
static void activate(GtkApplication *app, gpointer data) {
    (void)data;
    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(css, CSS, -1);
    gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    window = gtk_application_window_new(app);
    gtk_window_set_title(GTK_WINDOW(window), APP_NAME);
    gtk_window_set_default_size(GTK_WINDOW(window), WIDTH, HEIGHT);
    stack = gtk_stack_new();
    gtk_widget_set_hexpand(stack, TRUE);
    for (int s = 0; s < SCREENS; s++) {
        GtkWidget *fixed = gtk_fixed_new(), *scroll = gtk_scrolled_window_new();
        for (int pass = 0; pass < 2; pass++) for (int i = 0; i < screens[s].n && i < 64; i++) {      /* panels first: they sit behind */
            const Control *c = &screens[s].controls[i];
            bool panel = !strcmp(c->type, "panel");
            if (panel != (pass == 0)) continue;
            widgets[s][i] = create(s, c);
            gtk_widget_set_size_request(widgets[s][i], c->w, c->h);
            gtk_fixed_put(GTK_FIXED(fixed), widgets[s][i], c->x, c->y);
        }
        gtk_widget_add_css_class(fixed, "page");
        gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_EXTERNAL, GTK_POLICY_EXTERNAL);  /* lets the window shrink */
        gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), fixed);
        gtk_widget_add_tick_callback(scroll, arrange, GINT_TO_POINTER(s), NULL);
        gtk_stack_add_named(GTK_STACK(stack), scroll, screens[s].id);
    }
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    if (SIDE) {
        GtkWidget *side = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), *name = gtk_label_new(APP_NAME), *list = gtk_list_box_new();
        gtk_label_set_xalign(GTK_LABEL(name), 0);
        gtk_label_set_wrap(GTK_LABEL(name), TRUE);
        gtk_widget_add_css_class(name, "app-name");
        gtk_widget_add_css_class(side, "side");
        gtk_widget_set_size_request(side, SIDE, -1);
        for (int s = 0; s < SCREENS; s++) {
            GtkWidget *label = gtk_label_new(screens[s].title);
            gtk_label_set_xalign(GTK_LABEL(label), 0);
            gtk_list_box_append(GTK_LIST_BOX(list), label);
        }
        g_signal_connect(list, "row-selected", G_CALLBACK(row_selected), NULL);
        gtk_box_append(GTK_BOX(side), name);
        gtk_box_append(GTK_BOX(side), list);
        gtk_box_append(GTK_BOX(box), side);
        gtk_list_box_select_row(GTK_LIST_BOX(list), gtk_list_box_get_row_at_index(GTK_LIST_BOX(list), 0));
    }
    gtk_box_append(GTK_BOX(box), stack);
    gtk_window_set_child(GTK_WINDOW(window), box);
    gtk_window_present(GTK_WINDOW(window));
}

int gui(int argc, char **argv) {
    GtkApplication *app = gtk_application_new("@@{app.id|json}", G_APPLICATION_NON_UNIQUE);
    g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
    int status = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    return status;
}
