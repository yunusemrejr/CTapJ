/* ============================================================================
 * editor.h - the code editor.
 *
 * One Editor is one open file. The text is a flat buffer plus an index of line
 * starts and the lexer state at each line, so only visible lines are coloured.
 * Every change goes through one function, which also writes the undo log.
 *
 * Keys: Ctrl+F find, Ctrl+H replace, Ctrl+G go to line, Ctrl+Space suggestions,
 * Ctrl+/ comment, Ctrl+D duplicate line, Ctrl+Shift+K delete line, Alt+Up/Down
 * move line, Tab / Shift+Tab indent, F8 next problem, Ctrl+. apply its fix.
 * ========================================================================== */
#ifndef CTAPJ_EDITOR_H
#define CTAPJ_EDITOR_H
#include "check.h"
#include "ui.h"

typedef struct { int pos, ndel, nins, caret, anchor, group; char *del, *ins; } Edit;
typedef struct { char text[64]; const char *insert; u8 kind; } Suggestion;     /* kind: 0 word, 1 keyword, 2 type, 3 snippet */

typedef struct {
    char path[256];
    SynLang lang;
    Buf t;
    u32 rev;                                       /* counts changes; compare it to notice edits */
    int *ls; u8 *st; int nl, cap;                  /* line starts, lexer state before each line */
    int caret, anchor, want;                       /* want: column kept while moving up and down */
    float sx, sy, ty;                              /* scroll position and the target it glides to */
    Edit *log; int nlog, caplog, at, group; double last_edit; bool typing;
    Problems prob; double check_at; bool deep;     /* deep: prob holds compiler results for this exact text */
    bool find_open, replace_open, goto_open, focus_find; char find[128], repl[128], line_no[12];
    Suggestion sug[40]; int nsug, sel, sug_from; bool sug_open; float sug_y;
    bool tabs; int indent;
    bool reveal, wants_focus;
    bool blocked;                                  /* set by the owner while a dialog is open */
    bool checking;                                 /* set by the owner while a deep check runs */
    bool ask_check;                                /* the user pressed the "check with" button */
} Editor;

void editor_open(Editor *e, const char *path, const char *text, size_t n);
void editor_free(Editor *e);
bool editor_draw(Editor *e, Rect r, u32 id);        /* true when the text changed this frame */
void editor_undo(Editor *e, bool redo);
void editor_goto(Editor *e, int line, int col);
#endif
