/* ============================================================================
 * app.h - the application state and the functions the screens share.
 *
 *   main.c      start-up and the event loop
 *   app.c       window frame, navigation, undo, open / save / generate
 *   steps.c     Start, Stack, Abilities, Brand, Details and Ship
 *   design.c    Design: palette, pages, property panel around the preview
 *   codeview.c  Code: file list around the editor
 *   dialog.c    file dialog
 * ========================================================================== */
#ifndef CTAPJ_APP_H
#define CTAPJ_APP_H
#include "catalog.h"
#include "editor.h"
#include "gen.h"
#include "preview.h"
#include "ui.h"

typedef enum { STEP_START, STEP_STACK, STEP_ABILITIES, STEP_BRAND, STEP_DETAILS, STEP_DESIGN, STEP_CODE, STEP_SHIP, STEP_COUNT } Step;
typedef enum { DLG_NONE, DLG_OPEN, DLG_SAVE, DLG_SHIP, DLG_LOGO, DLG_PICTURE } DialogKind;

/* What an undo snapshot leaves out. When another project takes over the window, these wait next
 * to the undo step and are swapped back in when the user goes back over it. */
typedef struct { Asset *assets; int nassets; Override *over; int nover; char path[1024]; } Parked;

typedef struct {
    Project p;
    int     step;
    char    path[1024];                       /* project file, "" until saved */
    bool    dirty, quit;
    /* undo: serialised projects, see history_tick() */
    struct { char *s; size_t n; Parked *other; } hist[100]; int nhist, hist_at; u32 hist_hash; double hist_time;
    double  autosave_at;
    /* design and code */
    Preview view, mini;
    FileSet files; u32 files_key; int over_rev;
    Editor  ed;
    /* result of the last generation */
    char    shipped[1024]; size_t shipped_bytes; int shipped_files;
    u32     picture_for;                      /* block waiting for a picture from the dialog */
} App;
extern App A;

/* app.c */
void app_init(const char *open_path);
void app_frame(void);
void app_shutdown(void);
void app_files(void);                         /* brings A.files up to date with the project */
void app_generate(void);                      /* asks where to put the ZIP */
void app_go(int step);
void app_undo(bool redo);
void app_take(Project *q, const char *path);  /* shows q instead; Ctrl+Z returns to the project before it */
void app_changed(void);                       /* pictures and code edits are not in the undo history: say so by hand */
void app_picture(const char *file);           /* logo or block picture, from the dialog or a drop */
void history_reset(void);
void dialog_result(DialogKind kind, const char *path);

/* dialog.c */
void dialog_open(DialogKind kind, const char *title, const char *name, const char *exts);
bool dialog_active(void);
void dialog_frame(void);

/* screens */
void step_start(Rect r);
void step_stack(Rect r);
void step_abilities(Rect r);
void step_brand(Rect r);
void step_details(Rect r);
void step_ship(Rect r);
void step_design(Rect r);
void step_code(Rect r);
void thumbs_forget(void);                     /* after a theme change */

/* small form helpers used by several screens (steps.c) */
void  form_label(Rect *col, const char *label);
bool  form_text(Rect *col, const char *label, char *buf, int cap, const char *hint, int flags);
bool  form_number(Rect r, u32 id, float *v);
void  form_section(Rect *col, const char *title, const char *sub);
#endif
