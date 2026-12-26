/* ============================================================================
 * ui.h - immediate-mode widgets on top of gfx.h.
 *
 * How it works: there is no widget tree. Every frame the application calls
 * ui_button(), ui_text(), ... in drawing order; each call draws itself, looks at
 * the mouse and keyboard, and returns what happened. The only state kept between
 * frames is "which id is hot / pressed / focused" plus small animations.
 *
 * Ids are hashes. ui_id("name") mixes the name with the innermost ui_push_id().
 *
 * Layers: 0 is the main window, 1 modal dialogs, 2 popups and menus. A widget
 * reacts to the mouse only when nothing on a higher layer covers that spot.
 * ========================================================================== */
#ifndef CTAPJ_UI_H
#define CTAPJ_UI_H
#include "gfx.h"
#include "platform.h"
#include "icons.h"

/* ---- theme ------------------------------------------------------------------- */
typedef struct {
    bool  dark;
    Color bg, panel, raised, sunken, line, line2;       /* surfaces from back to front, hairlines */
    Color text, dim, faint;                             /* text by importance */
    Color key, key_edge, on_key;                        /* the yellow "J" key: one primary action per view */
    Color teal, teal_soft, on_teal;                     /* selection and focus */
    Color good, warn, bad, bad_soft;
    float shadow;
    Color syn_kw, syn_str, syn_num, syn_com, syn_fn, syn_type, syn_tag;   /* code editor */
} Theme;
extern Theme T;
void theme_set(bool dark);

extern Font *F_UI, *F_MED, *F_SEMI, *F_BOLD, *F_CODE, *F_CODEB, *F_SERIF, *F_SERIFB, *F_GEO, *F_GEOB;
void ui_load_fonts(void);

/* ---- frame ---------------------------------------------------------------------- */
typedef struct { int key; u32 mods; char text[64]; bool used; } KeyEv;
typedef struct {
    Canvas *cv;
    float w, h, dt; double time;
    float mx, my, wheel, wheelx;                  /* mouse in window coordinates */
    bool  down, pressed, released, rpressed;      /* left button state and edges, right press */
    int   clicks;                                 /* 1, 2, 3 on the frame of a press */
    u32   mods;
    KeyEv keys[64]; int nkeys;
    const char *drop;                             /* files dropped this frame, or NULL */
    u32   hot, active, focus;                     /* active: holds the mouse; focus: owns the keyboard */
    float ax, ay;                                 /* where the active press began (local coordinates) */
    int   layer; bool animating, focus_ring;
    CursorKind cursor;
    double next_wake;                             /* earliest time a widget wants another frame */
} UI;
extern UI ui;

void ui_begin(Canvas *cv, float w, float h);
void ui_feed(const Event *e);                     /* call for each event before ui_begin() */
void ui_end(void);                                /* draws popups, tooltips and toasts */

u32  ui_id(const char *name);
void ui_push_id(u32 id);
void ui_pop_id(void);

/* ---- low-level interaction ----------------------------------------------------------- */
typedef struct { bool hover, held, pressed, clicked, dbl, right; } Hit;
Hit  ui_hit(Rect r, u32 id);                      /* also registers nothing: purely mouse */
Hit  ui_hit_focus(Rect r, u32 id);                /* same, plus Tab focus and Enter / Space */
void ui_mouse(float *x, float *y);                /* mouse in the current transform */
bool ui_key(int key, u32 mods);                   /* consumes a matching key press */
float ui_anim(u32 id, float target);              /* smooth approach, about 150 ms */
void ui_layer_begin(int layer, Rect r, bool modal);
void ui_layer_end(void);
void ui_wake_in(double seconds);
void ui_tip(Rect r, const char *text);            /* tooltip after a short hover */
void ui_tip_right(Rect r, const char *text);      /* the same, beside a narrow column of icons */
void ui_toast(int kind, const char *fmt, ...) PRINTF_LIKE(2, 3);     /* kind: 0 info, 1 success, 2 problem */

/* ---- widgets ------------------------------------------------------------------------------ */
typedef enum { BTN_PRIMARY, BTN_NORMAL, BTN_GHOST, BTN_DANGER } BtnKind;
bool ui_button(Rect r, const char *label, const char *icon, BtnKind kind, bool enabled);
bool ui_icon_btn(Rect r, const char *icon, const char *tip, bool on);
bool ui_toggle(Rect r, u32 id, bool *v);
bool ui_check(Rect r, const char *label, bool *v);
int  ui_segments(Rect r, const char *name, const char *const *items, int n, int cur);   /* returns the selection */
bool ui_slider(Rect r, u32 id, float *v, float lo, float hi);

enum { TF_MULTI = 1, TF_MONO = 2, TF_BARE = 4, TF_SEARCH = 8, TF_SELECT_ALL = 16, TF_CENTER = 32 };
bool ui_text(Rect r, u32 id, char *buf, int cap, const char *hint, int flags);          /* true when changed */
void ui_focus_text(u32 id, const char *buf);     /* give focus and select everything */

/* Searchable dropdown. item(ctx, i) names entry i; draw is optional custom row painting.
 * The list opens at the end of the frame, so ctx must live that long: static or frame_alloc(). */
typedef const char *(*ItemFn)(void *ctx, int i);
typedef void (*ItemDrawFn)(void *ctx, int i, Rect r, bool hot);
bool ui_select(Rect r, u32 id, ItemFn item, void *ctx, int n, int *cur, ItemDrawFn draw);
bool ui_select_list(Rect r, u32 id, const char *const *items, int n, int *cur);
bool ui_popup_open(void);

/* Context menu at the mouse: open once, then ask every frame which entry was picked (-1: none). */
void ui_menu_open(u32 id, const char *const *items, int n);
int  ui_menu_result(u32 id);

/* Scroll area: content is drawn between begin and end, already clipped and offset. */
typedef struct { float y, target, content; } Scroll;
Rect ui_scroll_begin(Rect view, u32 id, Scroll *s);       /* returns the content rect (h is huge) */
void ui_scroll_end(Rect view, u32 id, Scroll *s, float used_h);

/* Panels and text helpers */
void ui_card(Rect r, float radius, bool shadow);
void ui_logo(Canvas *c, float x, float y, float size);    /* the CTapJ keycap */
Image ui_logo_image(int size);
float ui_heading(Rect r, const char *title, const char *sub);   /* returns the used height */
bool ui_color_picker(Rect r, u32 id, Color *c);           /* saturation/value square + hue bar */
void ui_chip(Rect r, const char *label, Color bg, Color fg);

#endif
