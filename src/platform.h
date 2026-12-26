/* ============================================================================
 * platform.h - one window, its events, the clipboard and file drops.
 *
 * platform_x11.c is the only implementation. It loads libX11 at run time with
 * dlopen(), so CTapJ compiles on a machine without any -dev packages and still
 * runs on every X11 desktop and, through XWayland, on every Wayland desktop.
 * ========================================================================== */
#ifndef CTAPJ_PLATFORM_H
#define CTAPJ_PLATFORM_H
#include "gfx.h"

typedef enum { EV_NONE, EV_CLOSE, EV_RESIZE, EV_EXPOSE, EV_MOVE, EV_DOWN, EV_UP, EV_WHEEL, EV_KEY, EV_TEXT, EV_LEAVE, EV_FOCUS_LOST, EV_DROP } EventType;

enum { MOD_SHIFT = 1, MOD_CTRL = 2, MOD_ALT = 4 };
enum {                                   /* printable keys use their lower-case ASCII code */
    K_BACKSPACE = 8, K_TAB = 9, K_ENTER = 13, K_ESC = 27, K_DELETE = 127,
    K_LEFT = 256, K_RIGHT, K_UP, K_DOWN, K_HOME, K_END, K_PGUP, K_PGDN, K_F1, K_F12 = K_F1 + 11
};
typedef struct {
    EventType type;
    float x, y;          /* logical pixels */
    int   button;        /* 1 left, 2 middle, 3 right */
    float wheel, wheelx; /* +1 = one notch up / left */
    int   key;
    u32   mods;
    char  text[64];      /* EV_TEXT: UTF-8 */
    const char *path;    /* EV_DROP: newline-separated absolute paths, valid until the next poll */
} Event;

typedef enum { CUR_ARROW, CUR_TEXT, CUR_HAND, CUR_RESIZE_H, CUR_RESIZE_V, CUR_RESIZE_NWSE, CUR_MOVE, CUR_CROSS, CUR_COUNT } CursorKind;

bool  plat_open(const char *title, int w, int h, const Image *icon, const char **err);
void  plat_close(void);
float plat_scale(void);                          /* 1.0 at 96 dpi */
void  plat_size(int *w, int *h);                 /* device pixels */
bool  plat_poll(Event *e, int timeout_ms);       /* false when nothing arrived in time; -1 waits forever */
u32  *plat_framebuffer(int *w, int *h);          /* buffer for the current size, 0x00RRGGBB */
void  plat_present(void);
void  plat_title(const char *title);
void  plat_cursor(CursorKind k);
void  plat_clip_set(const char *text, size_t n);
const char *plat_clip_get(void);                 /* "" when empty; valid until the next call */
void  plat_open_path(const char *path);          /* xdg-open: folder, file or URL */
#endif
