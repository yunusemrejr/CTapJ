/* ============================================================================
 * check.h - finds mistakes while the user types and offers one-click fixes.
 *
 * check_text() is built in, instant and careful: it reports only what is almost
 * certainly wrong. deep_check_*() asks the real compiler or interpreter, when one
 * is installed, without blocking the window.
 * ========================================================================== */
#ifndef CTAPJ_CHECK_H
#define CTAPJ_CHECK_H
#include "gen.h"
#include "syntax.h"

typedef struct {
    int line, col, len;                 /* zero-based; col and len in bytes */
    bool error;                         /* false: advice */
    char msg[160];
    char fix[24], fix_label[48];        /* text to insert, "" when there is no automatic fix */
    int fix_line, fix_col;
} Problem;
typedef struct { Problem v[64]; int n; } Problems;

void check_text(SynLang lang, const char *text, int len, Problems *out);

bool deep_check_available(SynLang lang, const char **tool);     /* tool: name shown on the button */
bool deep_check_start(const FileSet *files, const char *path, SynLang lang);
/* 0 still running, 1 finished (out filled), -1 nothing running. */
int  deep_check_poll(Problems *out);
#endif
