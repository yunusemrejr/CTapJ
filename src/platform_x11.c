/* platform_x11.c - X11 window without X11 headers.
 *
 * The structs below mirror the stable Xlib ABI (unchanged since 1987) and only
 * name the fields CTapJ reads. Functions are resolved with dlsym() into the X
 * table. tests/abi_check.c compares every offset with the real headers. */
#define _GNU_SOURCE
#include "platform.h"
#include "xlib_abi.h"
#include <dlfcn.h>
#include <locale.h>
#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/wait.h>
#include <unistd.h>

#define XFUNCS(X_) \
    X_(Display *, XOpenDisplay, (const char *)) X_(int, XCloseDisplay, (Display *)) X_(int, XDefaultScreen, (Display *)) \
    X_(XID, XRootWindow, (Display *, int)) X_(int, XDefaultDepth, (Display *, int)) X_(void *, XDefaultVisual, (Display *, int)) \
    X_(int, XDisplayWidth, (Display *, int)) X_(int, XDisplayHeight, (Display *, int)) X_(void *, XCreateGC, (Display *, XID, unsigned long, void *)) \
    X_(XID, XCreateSimpleWindow, (Display *, XID, int, int, unsigned, unsigned, unsigned, unsigned long, unsigned long)) \
    X_(int, XChangeWindowAttributes, (Display *, XID, unsigned long, XSetWindowAttributes_ *)) X_(int, XSelectInput, (Display *, XID, long)) X_(int, XMapWindow, (Display *, XID)) \
    X_(XID, XInternAtom, (Display *, const char *, int)) X_(int, XSetWMProtocols, (Display *, XID, XID *, int)) X_(int, XStoreName, (Display *, XID, const char *)) \
    X_(int, XChangeProperty, (Display *, XID, XID, XID, int, int, const unsigned char *, int)) X_(void, XSetWMNormalHints, (Display *, XID, XSizeHints_ *)) \
    X_(int, XSetClassHint, (Display *, XID, XClassHint_ *)) X_(int, XPending, (Display *)) X_(int, XNextEvent, (Display *, XEvent_ *)) X_(int, XFilterEvent, (XEvent_ *, XID)) \
    X_(int, XConnectionNumber, (Display *)) X_(int, XFlush, (Display *)) X_(int, XSync, (Display *, int)) X_(char *, XResourceManagerString, (Display *)) \
    X_(XImage_ *, XCreateImage, (Display *, void *, unsigned, int, int, char *, unsigned, unsigned, int, int)) \
    X_(int, XPutImage, (Display *, XID, void *, XImage_ *, int, int, int, int, unsigned, unsigned)) X_(int, XFree, (void *)) \
    X_(void *, XOpenIM, (Display *, void *, char *, char *)) X_(void *, XCreateIC, (void *, ...)) X_(void, XSetICFocus, (void *)) X_(void, XUnsetICFocus, (void *)) \
    X_(int, Xutf8LookupString, (void *, XKeyEvent_ *, char *, int, XID *, int *)) X_(int, XLookupString, (XKeyEvent_ *, char *, int, XID *, void *)) \
    X_(char *, XSetLocaleModifiers, (const char *)) X_(XID, XCreateFontCursor, (Display *, unsigned)) X_(int, XDefineCursor, (Display *, XID, XID)) \
    X_(int, XSetSelectionOwner, (Display *, XID, XID, unsigned long)) X_(XID, XGetSelectionOwner, (Display *, XID)) \
    X_(int, XConvertSelection, (Display *, XID, XID, XID, XID, unsigned long)) X_(int, XSendEvent, (Display *, XID, int, long, XEvent_ *)) \
    X_(int, XGetWindowProperty, (Display *, XID, XID, long, long, int, XID, XID *, int *, unsigned long *, unsigned long *, unsigned char **)) \
    X_(int, XDeleteProperty, (Display *, XID, XID)) X_(int, XCheckTypedWindowEvent, (Display *, XID, int, XEvent_ *)) \
    X_(void *, XSetErrorHandler, (int (*)(Display *, void *))) X_(XID, XkbKeycodeToKeysym, (Display *, unsigned char, unsigned, unsigned)) \
    X_(int, XkbSetDetectableAutoRepeat, (Display *, int, int *)) X_(int, XTranslateCoordinates, (Display *, XID, XID, int, int, int *, int *, XID *))
#define SHMFUNCS(X_) \
    X_(int, XShmQueryExtension, (Display *)) X_(int, XShmAttach, (Display *, XShmSegmentInfo_ *)) X_(int, XShmDetach, (Display *, XShmSegmentInfo_ *)) \
    X_(XImage_ *, XShmCreateImage, (Display *, void *, unsigned, int, char *, XShmSegmentInfo_ *, unsigned, unsigned)) \
    X_(int, XShmPutImage, (Display *, XID, void *, XImage_ *, int, int, int, int, unsigned, unsigned, int))

static struct {
    #define DECL(ret, name, args) ret (*name) args;
    XFUNCS(DECL) SHMFUNCS(DECL)
} X;

static struct {
    Display *d; XID win, root; void *visual, *gc, *ic; int screen, depth;
    int w, h; float scale; bool shm, dead_shm, focused;
    XImage_ *img; XShmSegmentInfo_ seg; int iw, ih;
    XID cursors[CUR_COUNT]; CursorKind cur;
    Buf clip, clip_in, drop; XID dnd_source; unsigned long dnd_time;
    Event queue[8]; int nq;                      /* one X event can produce two of ours (key + text) */
} P;

/* Atoms, interned once. The enum order matches the name table. */
#define ATOMS(A_) A_(WM_PROTOCOLS) A_(WM_DELETE_WINDOW) A_(_NET_WM_PING) A_(_NET_WM_NAME) A_(_NET_WM_ICON) A_(_NET_WM_PID) A_(UTF8_STRING) A_(CLIPBOARD) A_(TARGETS) A_(INCR) \
    A_(CTAPJ_SEL) A_(XdndAware) A_(XdndEnter) A_(XdndPosition) A_(XdndStatus) A_(XdndLeave) A_(XdndDrop) A_(XdndFinished) A_(XdndSelection) A_(XdndActionCopy)
#define ENUM(n) A_##n,
#define NAME(n) #n,
enum { ATOMS(ENUM) A_COUNT };
static const char *const atom_names[] = { ATOMS(NAME) };
static XID atom[A_COUNT], atom_uri, atom_text;

static int on_xerror(Display *d, void *e) { (void)d; (void)e; P.dead_shm = true; return 0; }

static bool load_xlib(const char **err) {
    void *x = dlopen("libX11.so.6", RTLD_NOW | RTLD_GLOBAL);
    if (!x) { *err = "libX11.so.6 was not found. On Ubuntu or Debian run: sudo apt install libx11-6"; return false; }
    #define LOAD(ret, name, args) *(void **)&X.name = dlsym(x, #name); if (!X.name) { *err = "This libX11 is missing " #name "."; return false; }
    XFUNCS(LOAD)
    void *e = dlopen("libXext.so.6", RTLD_NOW);  /* optional: shared memory only makes drawing faster */
    #define LOADX(ret, name, args) *(void **)&X.name = e ? dlsym(e, #name) : NULL;
    SHMFUNCS(LOADX)
    return true;
}
static float detect_scale(void) {
    const char *s = getenv("CTAPJ_SCALE");
    if (s && strtof(s, NULL) > 0) return CLAMP(strtof(s, NULL), .75f, 4.f);
    float k = 0;
    const char *rm = X.XResourceManagerString(P.d), *q = rm ? strstr(rm, "Xft.dpi:") : NULL;
    if (q) k = strtof(q + 8, NULL) / 96.f;
    if (k <= 0 && (s = getenv("GDK_SCALE"))) k = strtof(s, NULL);
    if (k <= 0) k = 1;
    return CLAMP(roundf(k * 8.f) / 8.f, 1.f, 4.f);
}
static void set_icon(const Image *im) {
    if (!im || !im->px) return;
    size_t n = (size_t)im->w * (size_t)im->h;
    unsigned long *d = xmalloc((n + 2) * sizeof *d);     /* format 32 means "array of long" in Xlib */
    d[0] = (unsigned long)im->w; d[1] = (unsigned long)im->h;
    for (size_t i = 0; i < n; i++) d[i + 2] = im->px[i];
    X.XChangeProperty(P.d, P.win, atom[A__NET_WM_ICON], 6, 32, 0, (unsigned char *)d, (int)n + 2);
    free(d);
}
bool plat_open(const char *title, int w, int h, const Image *icon, const char **err) {
    if (!load_xlib(err)) return false;
    setlocale(LC_CTYPE, "");
    X.XSetLocaleModifiers("");
    P.d = X.XOpenDisplay(NULL);
    if (!P.d) { *err = "No graphical desktop found (DISPLAY is not set or not reachable)."; return false; }
    P.screen = X.XDefaultScreen(P.d); P.root = X.XRootWindow(P.d, P.screen);
    P.depth = X.XDefaultDepth(P.d, P.screen); P.visual = X.XDefaultVisual(P.d, P.screen);
    if (P.depth < 24) { *err = "CTapJ needs a 24-bit colour display."; return false; }
    P.scale = detect_scale();
    int sw = X.XDisplayWidth(P.d, P.screen), sh = X.XDisplayHeight(P.d, P.screen);
    P.w = MIN((int)((float)w * P.scale), sw * 95 / 100); P.h = MIN((int)((float)h * P.scale), sh * 90 / 100);
    P.win = X.XCreateSimpleWindow(P.d, P.root, (sw - P.w) / 2, (sh - P.h) / 3, (unsigned)P.w, (unsigned)P.h, 0, 0, 0);
    XSetWindowAttributes_ at = {.background_pixmap = 0, .bit_gravity = 1};
    X.XChangeWindowAttributes(P.d, P.win, 1 | 16, &at);         /* no background: resizing never flashes */
    for (int i = 0; i < A_COUNT; i++) atom[i] = X.XInternAtom(P.d, atom_names[i], 0);
    atom_uri = X.XInternAtom(P.d, "text/uri-list", 0); atom_text = X.XInternAtom(P.d, "text/plain;charset=utf-8", 0);
    X.XSelectInput(P.d, P.win, 1 | 2 | 4 | 8 | 1 << 5 | 1 << 6 | 1 << 15 | 1 << 17 | 1 << 21 | 1 << 22);
    X.XSetWMProtocols(P.d, P.win, (XID[]){atom[A_WM_DELETE_WINDOW], atom[A__NET_WM_PING]}, 2);
    X.XSetClassHint(P.d, P.win, &(XClassHint_){"ctapj", "CTapJ"});
    X.XSetWMNormalHints(P.d, P.win, &(XSizeHints_){.flags = 16 | 8, .min_width = (int)(860 * P.scale), .min_height = (int)(560 * P.scale), .width = P.w, .height = P.h});
    unsigned long pid = (unsigned long)getpid(), five = 5;
    X.XChangeProperty(P.d, P.win, atom[A__NET_WM_PID], 6, 32, 0, (unsigned char *)&pid, 1);
    X.XChangeProperty(P.d, P.win, 67 /* WM_CLASS */, 31 /* STRING */, 8, 0, (const unsigned char *)"ctapj\0ctapj", 12);      /* ties the window to its menu entry */
    X.XChangeProperty(P.d, P.win, atom[A_XdndAware], 4, 32, 0, (unsigned char *)&five, 1);
    plat_title(title); set_icon(icon);
    P.gc = X.XCreateGC(P.d, P.win, 0, NULL);
    void *im = X.XOpenIM(P.d, NULL, NULL, NULL);
    if (!im) { X.XSetLocaleModifiers("@im=none"); im = X.XOpenIM(P.d, NULL, NULL, NULL); }
    if (im) P.ic = X.XCreateIC(im, "inputStyle", (long)(0x8 | 0x400), "clientWindow", P.win, "focusWindow", P.win, NULL);
    X.XkbSetDetectableAutoRepeat(P.d, 1, NULL);
    static const unsigned shapes[CUR_COUNT] = {68, 152, 60, 108, 116, 14, 52, 34};
    for (int i = 0; i < CUR_COUNT; i++) P.cursors[i] = X.XCreateFontCursor(P.d, shapes[i]);
    X.XDefineCursor(P.d, P.win, P.cursors[0]);
    X.XSetErrorHandler(on_xerror);
    P.shm = X.XShmQueryExtension && X.XShmQueryExtension(P.d) && !getenv("CTAPJ_NO_SHM");
    X.XMapWindow(P.d, P.win);
    X.XFlush(P.d);
    return true;
}
float plat_scale(void) { return P.scale; }
void plat_size(int *w, int *h) { *w = P.w; *h = P.h; }
void plat_title(const char *t) {
    X.XStoreName(P.d, P.win, t);
    X.XChangeProperty(P.d, P.win, atom[A__NET_WM_NAME], atom[A_UTF8_STRING], 8, 0, (const unsigned char *)t, (int)strlen(t));
}
void plat_cursor(CursorKind k) { if (k != P.cur) { P.cur = k; X.XDefineCursor(P.d, P.win, P.cursors[k]); } }

/* ---- framebuffer: MIT-SHM when possible, plain XPutImage otherwise ------------------------- */
static void drop_image(void) {
    if (!P.img) return;
    if (P.seg.shmaddr) { X.XShmDetach(P.d, &P.seg); X.XSync(P.d, 0); shmdt(P.seg.shmaddr); P.seg.shmaddr = NULL; }
    else free(P.img->data);
    P.img->data = NULL;
    X.XFree(P.img);
    P.img = NULL;
}
u32 *plat_framebuffer(int *w, int *h) {
    if (!P.img || P.iw != P.w || P.ih != P.h) {
        drop_image();
        P.iw = P.w; P.ih = P.h;
        if (P.shm) {
            P.img = X.XShmCreateImage(P.d, P.visual, (unsigned)P.depth, 2, NULL, &P.seg, (unsigned)P.w, (unsigned)P.h);
            P.seg.shmid = P.img ? shmget(IPC_PRIVATE, (size_t)P.img->bytes_per_line * (size_t)P.h, IPC_CREAT | 0600) : -1;
            P.seg.shmaddr = P.seg.shmid >= 0 ? shmat(P.seg.shmid, NULL, 0) : (char *)-1;
            bool ok = P.seg.shmaddr != (char *)-1;
            if (ok) { P.dead_shm = false; P.seg.readOnly = 0; X.XShmAttach(P.d, &P.seg); X.XSync(P.d, 0); ok = !P.dead_shm; if (!ok) shmdt(P.seg.shmaddr); }
            if (P.seg.shmid >= 0) shmctl(P.seg.shmid, IPC_RMID, NULL);   /* freed as soon as both sides detach */
            if (ok) P.img->data = P.seg.shmaddr;
            else { if (P.img) X.XFree(P.img); P.img = NULL; P.seg.shmaddr = NULL; P.shm = false; }
        }
        if (!P.img) P.img = X.XCreateImage(P.d, P.visual, (unsigned)P.depth, 2, 0, xcalloc((size_t)P.w * (size_t)P.h, 4), (unsigned)P.w, (unsigned)P.h, 32, P.w * 4);
    }
    *w = P.w; *h = P.h;
    return (u32 *)(void *)P.img->data;
}
void plat_present(void) {
    if (P.seg.shmaddr) { X.XShmPutImage(P.d, P.win, P.gc, P.img, 0, 0, 0, 0, (unsigned)P.iw, (unsigned)P.ih, 0); X.XSync(P.d, 0); }
    else { X.XPutImage(P.d, P.win, P.gc, P.img, 0, 0, 0, 0, (unsigned)P.iw, (unsigned)P.ih); X.XFlush(P.d); }
}
void plat_close(void) { if (P.d) { drop_image(); X.XCloseDisplay(P.d); P.d = NULL; } }

/* ---- selections (clipboard and drag-and-drop share the same transfer) ------------------------ */
static bool wait_event(int type, XEvent_ *e, double timeout) {
    double until = now_seconds() + timeout;
    while (now_seconds() < until) {
        if (X.XCheckTypedWindowEvent(P.d, P.win, type, e)) return true;
        struct pollfd f = {X.XConnectionNumber(P.d), POLLIN, 0};
        X.XFlush(P.d);
        poll(&f, 1, 20);
    }
    return false;
}
static bool read_property(XID prop, Buf *out, bool *incr) {
    XID type = 0; int fmt = 0; unsigned long n = 0, left = 0, off = 0; unsigned char *d = NULL;
    do {
        if (X.XGetWindowProperty(P.d, P.win, prop, (long)off / 4, 65536, 0, 0, &type, &fmt, &n, &left, &d) || !type) return false;
        if (type == atom[A_INCR]) { *incr = true; X.XFree(d); break; }
        size_t bytes = n * (size_t)(fmt / 8);
        buf_add(out, d, bytes); off += bytes;
        X.XFree(d);
    } while (left);
    X.XDeleteProperty(P.d, P.win, prop);
    return true;
}
static bool fetch_selection(XID sel, XID target, unsigned long t, Buf *out) {
    XEvent_ e; bool incr = false;
    out->n = 0;
    X.XDeleteProperty(P.d, P.win, atom[A_CTAPJ_SEL]);
    X.XConvertSelection(P.d, sel, target, atom[A_CTAPJ_SEL], P.win, t);
    if (!wait_event(31, &e, 1.0) || !e.sel.property || !read_property(atom[A_CTAPJ_SEL], out, &incr)) return false;
    while (incr) {                                          /* large data arrives in chunks */
        if (!wait_event(28, &e, 1.0)) break;
        if (e.prop.atom != atom[A_CTAPJ_SEL] || e.prop.state != 0) continue;
        size_t before = out->n; bool again = false;
        if (!read_property(atom[A_CTAPJ_SEL], out, &again) || out->n == before) break;
    }
    return true;
}
void plat_clip_set(const char *s, size_t n) {
    P.clip.n = 0;
    buf_add(&P.clip, s, n);
    X.XSetSelectionOwner(P.d, atom[A_CLIPBOARD], P.win, 0);
}
const char *plat_clip_get(void) {
    XID o = X.XGetSelectionOwner(P.d, atom[A_CLIPBOARD]);
    if (o == P.win) return P.clip.p ? P.clip.p : "";
    if (!o || (!fetch_selection(atom[A_CLIPBOARD], atom[A_UTF8_STRING], 0, &P.clip_in) && !fetch_selection(atom[A_CLIPBOARD], 31, 0, &P.clip_in))) return "";
    return P.clip_in.p ? P.clip_in.p : "";
}
static void answer_selection(const XSelectionRequestEvent_ *r) {
    XEvent_ e = {0};
    e.sel = (XSelectionEvent_){.type = 31, .display = r->display, .requestor = r->requestor, .selection = r->selection, .target = r->target, .property = r->property ? r->property : r->target, .time = r->time};
    if (r->target == atom[A_TARGETS]) {
        XID t[] = {atom[A_TARGETS], atom[A_UTF8_STRING], atom_text, 31};
        X.XChangeProperty(P.d, r->requestor, e.sel.property, 4, 32, 0, (unsigned char *)t, COUNT(t));
    } else if (r->target == atom[A_UTF8_STRING] || r->target == atom_text || r->target == 31)
        X.XChangeProperty(P.d, r->requestor, e.sel.property, r->target, 8, 0, (unsigned char *)(P.clip.p ? P.clip.p : ""), (int)P.clip.n);
    else e.sel.property = 0;
    X.XSendEvent(P.d, r->requestor, 0, 0, &e);
}
/* text/uri-list -> newline-separated plain paths */
static void parse_uris(const char *s) {
    P.drop.n = 0;
    while (*s) {
        size_t n = strcspn(s, "\r\n");
        if (n > 7 && !strncmp(s, "file://", 7)) {
            const char *p = memchr(s + 7, '/', n - 7), *e = s + n;
            for (; p && p < e; p++) {
                unsigned v;
                if (*p == '%' && e - p > 2 && sscanf(p + 1, "%2x", &v) == 1) { buf_putc(&P.drop, (char)v); p += 2; } else buf_putc(&P.drop, *p);
            }
            buf_putc(&P.drop, '\n');
        }
        s += n; s += strspn(s, "\r\n");
    }
    if (P.drop.n) P.drop.p[--P.drop.n] = 0;
}
static void dnd_reply(XID type, long l1, long l4) {
    XEvent_ e = {0};
    e.client = (XClientMessageEvent_){.type = 33, .display = P.d, .window = P.dnd_source, .message_type = type, .format = 32, .l = {(long)P.win, l1, 0, 0, l4}};
    if (type == atom[A_XdndFinished]) e.client.l[2] = l4;
    X.XSendEvent(P.d, P.dnd_source, 0, 0, &e);
}

/* ---- events ----------------------------------------------------------------------------------- */
static void push(Event e) { if (P.nq < COUNT(P.queue)) P.queue[P.nq++] = e; }

static int map_key(XID s) {
    if (s >= 0x20 && s < 0x7F) return s >= 'A' && s <= 'Z' ? (int)s + 32 : (int)s;
    if (s >= 0xFFBE && s <= 0xFFC9) return K_F1 + (int)(s - 0xFFBE);
    switch (s) {
    case 0xFF08: return K_BACKSPACE; case 0xFF09: case 0xFE20: return K_TAB; case 0xFF0D: case 0xFF8D: return K_ENTER;
    case 0xFF1B: return K_ESC; case 0xFFFF: case 0xFF9F: return K_DELETE; case 0xFF50: case 0xFF95: return K_HOME;
    case 0xFF51: case 0xFF96: return K_LEFT; case 0xFF52: case 0xFF97: return K_UP; case 0xFF53: case 0xFF98: return K_RIGHT;
    case 0xFF54: case 0xFF99: return K_DOWN; case 0xFF55: case 0xFF9A: return K_PGUP; case 0xFF56: case 0xFF9B: return K_PGDN;
    case 0xFF57: case 0xFF9C: return K_END; default: return 0;
    }
}
static u32 mods_of(unsigned s) { return (s & 1 ? MOD_SHIFT : 0) | (s & 4 ? MOD_CTRL : 0) | (s & 8 ? MOD_ALT : 0); }

static void on_key(XKeyEvent_ *k) {
    char text[64]; XID sym = 0; int status = 0, n;
    if (P.ic) n = X.Xutf8LookupString(P.ic, k, text, sizeof text - 1, &sym, &status);
    else n = X.XLookupString(k, text, sizeof text - 1, &sym, NULL);
    if (P.ic && status == -1) n = 0;
    text[MAX(n, 0)] = 0;
    u32 mods = mods_of(k->state);
    int key = map_key(sym);
    if (!key && (mods & (MOD_CTRL | MOD_ALT)))              /* Ctrl+C must work on Cyrillic, Greek... layouts too */
        for (unsigned g = 0; g < 4 && !key; g++) key = map_key(X.XkbKeycodeToKeysym(P.d, (unsigned char)k->keycode, g, 0));
    if (key) push((Event){.type = EV_KEY, .key = key, .mods = mods});
    bool alt_gr = (k->state & 0x80) != 0;
    if (n > 0 && (u8)text[0] >= 32 && text[0] != 127 && (alt_gr || !(mods & (MOD_CTRL | MOD_ALT)))) {
        Event e = {.type = EV_TEXT, .mods = mods};
        STR_SET(e.text, text);
        push(e);
    }
}
static void translate(XEvent_ *x) {
    float s = P.scale;
    switch (x->type) {
    case 2: on_key(&x->key); break;
    case 4: case 5: {
        const XButtonEvent_ *b = &x->button;
        if (b->button >= 4 && b->button <= 7) {
            if (x->type == 4) push((Event){.type = EV_WHEEL, .x = (float)b->x / s, .y = (float)b->y / s, .mods = mods_of(b->state),
                .wheel = b->button == 4 ? 1.f : b->button == 5 ? -1.f : 0, .wheelx = b->button == 6 ? 1.f : b->button == 7 ? -1.f : 0});
        } else if (b->button <= 3) push((Event){.type = x->type == 4 ? EV_DOWN : EV_UP, .x = (float)b->x / s, .y = (float)b->y / s, .button = (int)b->button, .mods = mods_of(b->state)});
        break; }
    case 6: push((Event){.type = EV_MOVE, .x = (float)x->button.x / s, .y = (float)x->button.y / s, .mods = mods_of(x->button.state)}); break;
    case 8: push((Event){.type = EV_LEAVE}); break;
    case 9: if (P.ic) X.XSetICFocus(P.ic); break;
    case 10: if (P.ic) X.XUnsetICFocus(P.ic); push((Event){.type = EV_FOCUS_LOST}); break;
    case 12: push((Event){.type = EV_EXPOSE}); break;
    case 22: if (x->conf.width != P.w || x->conf.height != P.h) { P.w = MAX(1, x->conf.width); P.h = MAX(1, x->conf.height); push((Event){.type = EV_RESIZE}); } break;
    case 30: answer_selection(&x->selreq); break;
    case 33: {
        XClientMessageEvent_ *c = &x->client;
        if (c->message_type == atom[A_WM_PROTOCOLS]) {
            if ((XID)c->l[0] == atom[A_WM_DELETE_WINDOW]) push((Event){.type = EV_CLOSE});
            else if ((XID)c->l[0] == atom[A__NET_WM_PING]) { c->window = P.root; X.XSendEvent(P.d, P.root, 0, 1 << 19 | 1 << 20, x); }
        } else if (c->message_type == atom[A_XdndEnter]) P.dnd_source = (XID)c->l[0];
        else if (c->message_type == atom[A_XdndPosition]) {
            int rx = (int)(c->l[2] >> 16 & 0xFFFF), ry = (int)(c->l[2] & 0xFFFF), wx, wy; XID ch;
            P.dnd_source = (XID)c->l[0];
            X.XTranslateCoordinates(P.d, P.root, P.win, rx, ry, &wx, &wy, &ch);
            push((Event){.type = EV_MOVE, .x = (float)wx / s, .y = (float)wy / s});
            dnd_reply(atom[A_XdndStatus], 1, (long)atom[A_XdndActionCopy]);
        } else if (c->message_type == atom[A_XdndDrop]) {
            Buf b = {0};
            if (fetch_selection(atom[A_XdndSelection], atom_uri, (unsigned long)c->l[2], &b)) { parse_uris(b.p); if (P.drop.n) push((Event){.type = EV_DROP, .path = P.drop.p}); }
            buf_free(&b);
            dnd_reply(atom[A_XdndFinished], 1, (long)atom[A_XdndActionCopy]);
        }
        break; }
    }
}
bool plat_poll(Event *e, int timeout) {
    for (;;) {
        if (P.nq) { *e = P.queue[0]; memmove(P.queue, P.queue + 1, (size_t)--P.nq * sizeof *P.queue); return true; }
        if (!X.XPending(P.d)) {
            struct pollfd f = {X.XConnectionNumber(P.d), POLLIN, 0};
            if (timeout == 0 || poll(&f, 1, timeout) <= 0 || !X.XPending(P.d)) return false;
        }
        XEvent_ x;
        X.XNextEvent(P.d, &x);
        if (!X.XFilterEvent(&x, 0)) translate(&x);
        timeout = 0;                                    /* never sleep again once something has arrived */
        if (!P.nq && !X.XPending(P.d)) return false;
    }
}
void plat_open_path(const char *path) {
    pid_t p = fork();
    if (p == 0) {                                       /* double fork: the grandchild is adopted by init */
        if (fork() == 0) { setsid(); if (!freopen("/dev/null", "w", stderr)) _exit(1); execlp("xdg-open", "xdg-open", path, (char *)NULL); _exit(127); }
        _exit(0);
    }
    if (p > 0) waitpid(p, NULL, 0);
}
