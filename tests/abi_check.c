/* abi_check.c - proves that src/xlib_abi.h matches the real Xlib headers.
 * Needs libx11-dev and libxext-dev; it is only a developer check:
 *     cc -c tests/abi_check.c -o /dev/null
 * Everything is a static assertion, so "it compiles" means "it is correct". */
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
#include <stddef.h>
#define CTAPJ_ABI_CHECK
#include "../src/xlib_abi.h"

#define F(T, U, a, b) _Static_assert(offsetof(T, a) == offsetof(U, b), #T "." #a)
_Static_assert(sizeof(XEvent_) == sizeof(XEvent), "XEvent");
_Static_assert(sizeof(XSizeHints_) == sizeof(XSizeHints), "XSizeHints");
_Static_assert(sizeof(XSetWindowAttributes_) == sizeof(XSetWindowAttributes), "XSetWindowAttributes");
_Static_assert(sizeof(XShmSegmentInfo_) == sizeof(XShmSegmentInfo), "XShmSegmentInfo");
F(XKeyEvent_, XKeyEvent, x, x); F(XKeyEvent_, XKeyEvent, state, state); F(XKeyEvent_, XKeyEvent, keycode, keycode); F(XKeyEvent_, XKeyEvent, time, time);
F(XButtonEvent_, XButtonEvent, x, x); F(XButtonEvent_, XButtonEvent, button, button); F(XButtonEvent_, XMotionEvent, x, x); F(XButtonEvent_, XMotionEvent, state, state);
F(XConfigureEvent_, XConfigureEvent, width, width); F(XConfigureEvent_, XConfigureEvent, height, height);
F(XClientMessageEvent_, XClientMessageEvent, window, window); F(XClientMessageEvent_, XClientMessageEvent, message_type, message_type); F(XClientMessageEvent_, XClientMessageEvent, l, data);
F(XSelectionRequestEvent_, XSelectionRequestEvent, requestor, requestor); F(XSelectionRequestEvent_, XSelectionRequestEvent, target, target); F(XSelectionRequestEvent_, XSelectionRequestEvent, time, time);
F(XSelectionEvent_, XSelectionEvent, property, property); F(XSelectionEvent_, XSelectionEvent, time, time);
F(XPropertyEvent_, XPropertyEvent, atom, atom); F(XPropertyEvent_, XPropertyEvent, state, state);
F(XSetWindowAttributes_, XSetWindowAttributes, bit_gravity, bit_gravity); F(XSetWindowAttributes_, XSetWindowAttributes, event_mask, event_mask);
F(XSizeHints_, XSizeHints, min_width, min_width); F(XSizeHints_, XSizeHints, win_gravity, win_gravity);
F(XImage_, XImage, data, data); F(XImage_, XImage, bytes_per_line, bytes_per_line); F(XImage_, XImage, bits_per_pixel, bits_per_pixel);
F(XShmSegmentInfo_, XShmSegmentInfo, shmaddr, shmaddr);
