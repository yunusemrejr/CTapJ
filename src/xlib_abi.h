/* xlib_abi.h - the slice of the Xlib ABI that platform_x11.c uses.
 *
 * Names end in '_' so tests/abi_check.c can include this file next to the real
 * <X11/Xlib.h> and assert that every offset and size is identical. */
#ifndef CTAPJ_XLIB_ABI_H
#define CTAPJ_XLIB_ABI_H

#ifndef CTAPJ_ABI_CHECK
typedef struct _XDisplay Display;
typedef unsigned long XID;               /* also Atom, Window, Time, KeySym: all unsigned long */
#endif

#define XHEAD int type; unsigned long serial; int send_event; Display *display
typedef struct { XHEAD; XID window, root, subwindow; unsigned long time; int x, y, x_root, y_root; unsigned state, keycode; int same_screen; } XKeyEvent_;
typedef struct { XHEAD; XID window, root, subwindow; unsigned long time; int x, y, x_root, y_root; unsigned state, button; int same_screen; } XButtonEvent_;
typedef struct { XHEAD; XID event, window; int x, y, width, height, border_width; XID above; int override_redirect; } XConfigureEvent_;
typedef struct { XHEAD; XID window; XID message_type; int format; long l[5]; } XClientMessageEvent_;
typedef struct { XHEAD; XID owner, requestor, selection, target, property; unsigned long time; } XSelectionRequestEvent_;
typedef struct { XHEAD; XID requestor, selection, target, property; unsigned long time; } XSelectionEvent_;
typedef struct { XHEAD; XID window, atom; unsigned long time; int state; } XPropertyEvent_;
typedef union {
    int type; XKeyEvent_ key; XButtonEvent_ button; XConfigureEvent_ conf; XClientMessageEvent_ client;
    XSelectionRequestEvent_ selreq; XSelectionEvent_ sel; XPropertyEvent_ prop; long pad[24];
} XEvent_;
typedef struct {
    XID background_pixmap; unsigned long background_pixel; XID border_pixmap; unsigned long border_pixel;
    int bit_gravity, win_gravity, backing_store; unsigned long backing_planes, backing_pixel; int save_under;
    long event_mask, do_not_propagate_mask; int override_redirect; XID colormap, cursor;
} XSetWindowAttributes_;
typedef struct {
    long flags; int x, y, width, height, min_width, min_height, max_width, max_height, width_inc, height_inc;
    struct { int x, y; } min_aspect, max_aspect; int base_width, base_height, win_gravity;
} XSizeHints_;
typedef struct { const char *res_name, *res_class; } XClassHint_;
typedef struct { int width, height, xoffset, format; char *data; int byte_order, bitmap_unit, bitmap_bit_order, bitmap_pad, depth, bytes_per_line, bits_per_pixel; } XImage_;
typedef struct { unsigned long shmseg; int shmid; char *shmaddr; int readOnly; } XShmSegmentInfo_;
#undef XHEAD
#endif
