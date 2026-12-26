/* ============================================================================
 * preview.h - the editable preview: what the generated app will look like.
 *
 * The canvas draws the project with the same measurements the generated CSS and
 * window code use. While drawing, every block and every piece of text registers
 * the rectangle it covers; selection, dragging, resizing and double-click editing
 * all work on those rectangles, so new block types need no interaction code.
 * ========================================================================== */
#ifndef CTAPJ_PREVIEW_H
#define CTAPJ_PREVIEW_H
#include "model.h"
#include "ui.h"

/* Text that can be edited in place. FD_ITEM uses line and part: "Title|Description" rows. */
typedef enum { FD_NONE, FD_TITLE, FD_TEXT, FD_BUTTON, FD_ITEM, FD_APP_NAME, FD_TAGLINE, FD_PAGE, FD_PLACEHOLDER } FieldId;
typedef struct { u32 block; FieldId field; int line, part; } TextRef;

typedef struct {
    int   page; u32 sel;                       /* shown page, selected block (0 = none) */
    int   device;                              /* web pages: 0 desktop, 1 tablet, 2 phone */
    float zoom;                                /* 0 = fit the window */
    float sx, sy, ty;                          /* scroll position and vertical target */
    bool  editable, thumb;                     /* thumb: only the app, without frame or scrollbar */
    int   add_type;                            /* block being dragged in from the palette, -1 = none */
    u32   want_picture, want_inspector;        /* requests to the application, cleared by it */
    /* --- private to preview.c --- */
    TextRef edit; char buf[900], backup[900]; bool edit_new, edit_multi;
    int   drag; int handle; Rect drag_from; float drag_x, drag_y; int drop_at; bool dragging;
    float gx, gy;                              /* alignment guides, < 0 when hidden */
    float content_h;
} Preview;

void preview_init(Preview *v, bool editable);
void preview_draw(Preview *v, Project *p, Rect r);
bool preview_editing(const Preview *v);        /* a text is being edited in place */
/* Reads and writes one part of a block's items; used by the property panel as well. */
const char *item_part(const Block *b, int line, int part);
void item_set(Block *b, int line, int part, const char *text);
int  item_count(const Block *b);
void item_remove(Block *b, int line);
void item_move(Block *b, int line, int dir);
#endif
