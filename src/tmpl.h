/* ============================================================================
 * tmpl.h - the template engine behind every generated file.
 *
 * Templates are ordinary source files with a few markers that do not occur in
 * any supported language:
 *
 *   @@{app.name}              insert a value
 *   @@{app.name|pascal|json}  insert it through one or more filters
 *   @@{?!f.last:, }           insert the text after the colon when the test is true
 *                             (it may contain balanced { } pairs)
 *   @@if db.sql && !auth      conditional lines (@@elif, @@else, @@end)
 *   @@for f in c.fields       repeat lines for each entry of a list (@@end)
 *   @@include common/x.txt    insert another template
 *   @@# note                  comment, never copied to the output
 *
 * Directive lines disappear completely. Tests understand names, ! && || ( ) and
 * == or != against a quoted word. Inside a loop, f.first, f.last and f.n (1, 2, ...)
 * are available. docs/TEMPLATES.md lists every value.
 * ========================================================================== */
#ifndef CTAPJ_TMPL_H
#define CTAPJ_TMPL_H
#include "base.h"

/* A value tree. All nodes live in the frame arena, so nothing is ever freed. */
typedef struct Val Val;
Val *val_map(void);
void val_set(Val *map, const char *key, const char *str);
void val_flag(Val *map, const char *key, bool on);      /* "1" or "" */
void val_int(Val *map, const char *key, int v);
Val *val_list(Val *map, const char *key);
Val *val_item(Val *list);                               /* appends a new map */
Val *val_child(Val *map, const char *key);              /* a nested map: "b.coll.name" */
const char *val_get(const Val *map, const char *key);   /* "" when missing */
bool val_some(const Val *map, const char *list, const char *key);     /* true when any entry of the list has a non-empty member of that name */

const char *template_text(const char *name);            /* user folder first, then built in; NULL if unknown */
bool tmpl_test(const Val *root, const char *expr);
void tmpl_render(Buf *out, const char *name, const Val *root);
void tmpl_render_text(Buf *out, const char *text, const Val *root);
/* Loop helper for the manifest: calls fn with a scope where `var` is bound to each item. */
void tmpl_each(const Val *root, const char *var, const char *list, void (*fn)(const Val *scope, void *ctx), void *ctx);
extern int tmpl_problems;                               /* unknown names met so far; printed when CTAPJ_LINT is set */
#endif
