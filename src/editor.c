/* editor.c - text model first, then editing commands, suggestions and drawing. */
#include "editor.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

enum { TABW = 4 };
#define SIZE 14.f
#define LH   21.f

/* ---- text model ------------------------------------------------------------------------------- */
static void index_lines(Editor *e, int from) {
    const char *t = e->t.p;
    int len = (int)e->t.n, n = 0;
    if (from > 0) n = from; else { if (!e->cap) { e->cap = 256; e->ls = xmalloc(sizeof(int) * 256); e->st = xmalloc(256); } e->ls[0] = 0; e->st[0] = 0; }
    for (;;) {
        const char *nx = memchr(t + e->ls[n], '\n', (size_t)(len - e->ls[n]));
        int end = nx ? (int)(nx - t) : len;
        u8 kinds[2048], *k = end - e->ls[n] <= (int)sizeof kinds ? kinds : frame_alloc((size_t)(end - e->ls[n]) + 1);
        int st = syn_line(e->lang, e->st[n], t + e->ls[n], end - e->ls[n], k);
        n++;
        if (!nx) break;
        if (n + 1 >= e->cap) { e->cap *= 2; e->ls = xrealloc(e->ls, sizeof(int) * (size_t)e->cap); e->st = xrealloc(e->st, (size_t)e->cap); }
        e->ls[n] = end + 1; e->st[n] = (u8)st;
    }
    e->nl = n;
}
static int line_of(const Editor *e, int pos) { int a = 0, b = e->nl - 1; while (a < b) { int m = (a + b + 1) / 2; if (e->ls[m] <= pos) a = m; else b = m - 1; } return a; }
static int line_end(const Editor *e, int l) { return l + 1 < e->nl ? e->ls[l + 1] - 1 : (int)e->t.n; }
static int col_at(const Editor *e, int l, int pos) {              /* visual column: tabs advance to multiples of TABW */
    int c = 0;
    for (int i = e->ls[l]; i < pos; i = utf8_next(e->t.p, i, (int)e->t.n)) c = e->t.p[i] == '\t' ? (c / TABW + 1) * TABW : c + 1;
    return c;
}
static int pos_at(const Editor *e, int l, float col) {
    int c = 0, i = e->ls[l], end = line_end(e, l);
    while (i < end) { int n = e->t.p[i] == '\t' ? (c / TABW + 1) * TABW : c + 1; if ((float)(c + n) * .5f > col) break; c = n; i = utf8_next(e->t.p, i, end); }
    return i;
}
static void splice(Editor *e, int pos, int ndel, const char *ins, int nins) {
    int l = line_of(e, pos);
    buf_reserve(&e->t, (size_t)nins + 1);
    memmove(e->t.p + pos + nins, e->t.p + pos + ndel, e->t.n - (size_t)(pos + ndel) + 1);
    if (nins) memcpy(e->t.p + pos, ins, (size_t)nins);
    e->t.n = e->t.n - (size_t)ndel + (size_t)nins;
    index_lines(e, l);
    e->rev++;
}
static void drop_log(Editor *e, int from) { for (int i = from; i < e->nlog; i++) { free(e->log[i].del); free(e->log[i].ins); } e->nlog = from; }

/* The only way text changes. Edits sharing a group are undone together. */
static void change(Editor *e, int a, int b, const char *s, int n) {
    drop_log(e, e->at);
    if (e->nlog == e->caplog) { e->caplog = e->caplog ? e->caplog * 2 : 64; e->log = xrealloc(e->log, sizeof(Edit) * (size_t)e->caplog); }
    e->log[e->nlog++] = (Edit){a, b - a, n, e->caret, e->anchor, e->group, xstrndup(e->t.p + a, (size_t)(b - a)), xstrndup(s, (size_t)n)};
    e->at = e->nlog;
    splice(e, a, b - a, s, n);
    e->caret = e->anchor = a + n;
    e->check_at = now_seconds() + .25; e->deep = false; e->last_edit = ui.time; e->reveal = true;
}
static void undo(Editor *e, bool redo) {
    if (redo ? e->at >= e->nlog : e->at <= 0) return;
    int g = e->log[redo ? e->at : e->at - 1].group;
    while (redo ? e->at < e->nlog && e->log[e->at].group == g : e->at > 0 && e->log[e->at - 1].group == g) {
        Edit *x = &e->log[redo ? e->at++ : --e->at];
        if (redo) { splice(e, x->pos, x->ndel, x->ins, x->nins); e->caret = e->anchor = x->pos + x->nins; }
        else { splice(e, x->pos, x->nins, x->del, x->ndel); e->caret = x->caret; e->anchor = x->anchor; }
    }
    e->check_at = now_seconds() + .25; e->deep = false; e->reveal = true; e->typing = false;
}
void editor_open(Editor *e, const char *path, const char *text, size_t n) {
    editor_free(e);
    STR_SET(e->path, path);
    e->lang = syn_for_path(path);
    buf_add(&e->t, text, n);
    buf_reserve(&e->t, 1);
    e->t.p[n] = 0;
    e->tabs = e->lang == L_GO; e->indent = 4;
    for (const char *p = e->t.p; p && *p; p = strchr(p, '\n'), p = p ? p + 1 : NULL) {      /* learn the indentation from the file */
        if (*p == '\t') { e->tabs = true; break; }
        int k = (int)strspn(p, " ");
        if (k >= 2 && p[k] && p[k] != '*') { e->indent = k > 4 ? 4 : k; e->tabs = false; break; }
    }
    index_lines(e, 0);
    e->check_at = 1; e->wants_focus = true;
}
void editor_undo(Editor *e, bool redo) { undo(e, redo); e->wants_focus = true; }
void editor_free(Editor *e) { drop_log(e, 0); free(e->log); free(e->ls); free(e->st); buf_free(&e->t); *e = (Editor){0}; }
void editor_goto(Editor *e, int line, int col) {
    line = CLAMP(line, 0, e->nl - 1);
    e->caret = e->anchor = MIN(e->ls[line] + col, line_end(e, line));
    e->reveal = true; e->wants_focus = true; e->sug_open = false;
}

/* ---- editing commands ------------------------------------------------------------------------------ */
static int word_l(const Editor *e, int i) { const char *b = e->t.p; while (i > 0 && !syn_is_word(b[i - 1]) && b[i - 1] != '\n') i--; if (i > 0 && !syn_is_word(b[i - 1])) return i - (b[i - 1] == '\n' && i == e->caret); while (i > 0 && syn_is_word(b[i - 1])) i--; return i; }
static int word_r(const Editor *e, int i) { const char *b = e->t.p; int n = (int)e->t.n; if (i < n && b[i] == '\n') return i + 1; while (i < n && !syn_is_word(b[i]) && b[i] != '\n') i++; while (i < n && syn_is_word(b[i])) i++; return i; }
static const char *indent_unit(const Editor *e) { return e->tabs ? "\t" : tf("%*s", e->indent, ""); }

/* Runs fn on every selected line, keeping the same lines selected afterwards. */
static void each_line(Editor *e, void (*fn)(Editor *, int line, void *), void *arg) {
    int a = MIN(e->caret, e->anchor), b = MAX(e->caret, e->anchor), l0 = line_of(e, a), l1 = line_of(e, b);
    if (l1 > l0 && b == e->ls[l1]) l1--;
    int c0 = e->caret, a0 = e->anchor, line_len = line_end(e, l0) - a;
    for (int l = l0; l <= l1; l++) fn(e, l, arg);
    if (l0 == l1 && c0 == a0) e->caret = e->anchor = MAX(e->ls[l0], line_end(e, l0) - line_len);
    else { e->anchor = e->ls[l0]; e->caret = line_end(e, l1); }
}
static void indent_line(Editor *e, int l, void *arg) {
    int s = e->ls[l];
    if (!arg) { if (line_end(e, l) > s) { const char *u = indent_unit(e); change(e, s, s, u, (int)strlen(u)); } return; }
    int k = 0;
    if (e->t.p[s] == '\t') k = 1; else while (k < e->indent && e->t.p[s + k] == ' ') k++;
    if (k) change(e, s, s + k, "", 0);
}
static void comment_line(Editor *e, int l, void *arg) {
    const char *mark = SYN[e->lang].line_comment;
    int s = e->ls[l], end = line_end(e, l), n = (int)strlen(mark), i = s;
    while (i < end && (e->t.p[i] == ' ' || e->t.p[i] == '\t')) i++;
    if (i == end) return;
    bool has = i + n <= end && !memcmp(e->t.p + i, mark, (size_t)n);
    if (*(bool *)arg) { if (has) change(e, i, i + n + (e->t.p[i + n] == ' '), "", 0); }
    else change(e, i, i, tf("%s ", mark), n + 1);
}
static void toggle_comment(Editor *e) {
    const SynInfo *L = &SYN[e->lang];
    if (!L->line_comment) {
        if (!L->block_open) return;
        int a = MIN(e->caret, e->anchor), b = MAX(e->caret, e->anchor);
        if (a == b) { int l = line_of(e, a); a = e->ls[l]; b = line_end(e, l); }
        change(e, b, b, tf(" %s", L->block_close), (int)strlen(L->block_close) + 1);
        change(e, a, a, tf("%s ", L->block_open), (int)strlen(L->block_open) + 1);
        return;
    }
    int l0 = line_of(e, MIN(e->caret, e->anchor)), l1 = line_of(e, MAX(e->caret, e->anchor));
    bool all = true;
    for (int l = l0; l <= l1; l++) { int i = e->ls[l]; while (e->t.p[i] == ' ' || e->t.p[i] == '\t') i++; if (i < line_end(e, l) && strncmp(e->t.p + i, L->line_comment, strlen(L->line_comment)) != 0) all = false; }
    each_line(e, comment_line, &all);
}
static void move_line(Editor *e, int dir) {
    int l0 = line_of(e, MIN(e->caret, e->anchor)), l1 = line_of(e, MAX(e->caret, e->anchor));
    if (dir < 0 ? l0 == 0 : l1 == e->nl - 1) return;
    int o = dir < 0 ? l0 - 1 : l1 + 1, off_c = e->caret, off_a = e->anchor;
    int a = e->ls[MIN(l0, o)], b = line_end(e, MAX(l1, o)), olen = line_end(e, o) - e->ls[o];
    char *other = xstrndup(e->t.p + e->ls[o], (size_t)olen), *block = xstrndup(e->t.p + e->ls[l0], (size_t)(line_end(e, l1) - e->ls[l0]));
    const char *all = dir < 0 ? tf("%s\n%s", block, other) : tf("%s\n%s", other, block);
    change(e, a, b, all, (int)strlen(all));
    int shift = (olen + 1) * dir;
    e->caret = off_c + shift; e->anchor = off_a + shift;
    free(other); free(block);
}
static void new_line(Editor *e) {
    int l = line_of(e, MIN(e->caret, e->anchor)), i = e->ls[l], a = MIN(e->caret, e->anchor), b = MAX(e->caret, e->anchor);
    while (i < a && (e->t.p[i] == ' ' || e->t.p[i] == '\t')) i++;
    char before = 0, after = b < (int)e->t.n ? e->t.p[b] : 0;
    for (int j = a - 1; j >= e->ls[l]; j--) if (e->t.p[j] != ' ') { before = e->t.p[j]; break; }
    bool open = before == '{' || before == '[' || before == '(' || (before == ':' && (e->lang == L_PYTHON || e->lang == L_YAML)) || (e->lang == L_HTML && before == '>' && after == '<');
    const char *ind = tf("\n%.*s%s", i - e->ls[l], e->t.p + e->ls[l], open ? indent_unit(e) : "");
    bool split = open && (after == '}' || after == ']' || after == ')' || (e->lang == L_HTML && after == '<'));
    const char *text = split ? tf("%s\n%.*s", ind, i - e->ls[l], e->t.p + e->ls[l]) : ind;
    change(e, a, b, text, (int)strlen(text));
    e->caret = e->anchor = a + (int)strlen(ind);
}
/* Completes "<div>" to "<div></div>" when the closing tag is missing. */
static void close_tag(Editor *e) {
    int l = line_of(e, e->caret), i = e->caret - 2;
    while (i > e->ls[l] && e->t.p[i] != '<' && e->t.p[i] != '>') i--;
    if (e->t.p[i] != '<' || !syn_is_word(e->t.p[i + 1]) || e->t.p[e->caret - 2] == '/') return;
    int n = i + 1; while (syn_is_word(e->t.p[n])) n++;
    const char *tag = tf("%.*s", n - i - 1, e->t.p + i + 1);
    if (strstr(" area base br col embed hr img input link meta source track wbr ", tf(" %s ", tag))) return;
    const char *end = tf("</%s>", tag);
    int at = e->caret;
    change(e, at, at, end, (int)strlen(end));
    e->caret = e->anchor = at;
}
static void type_text(Editor *e, const char *s) {
    static const char open[] = "([{\"'`", close[] = ")]}\"'`";
    int a = MIN(e->caret, e->anchor), b = MAX(e->caret, e->anchor);
    char c = s[0], next = b < (int)e->t.n ? e->t.p[b] : 0, prev = a > 0 ? e->t.p[a - 1] : 0;
    const char *o = c && !s[1] ? strchr(open, c) : NULL;
    bool quote = o && o - open >= 3;
    if (!s[1] && a == b && next == c && c && strchr(close, c)) { e->caret = e->anchor = a + 1; return; }      /* type over */
    if (!s[1] && a == b && c == '}') {                                   /* a closing brace steps back one level */
        int l = line_of(e, a), i = e->ls[l], k = 0;
        while (i < a && (e->t.p[i] == ' ' || e->t.p[i] == '\t')) i++;
        if (i == a && a > e->ls[l]) { if (e->t.p[a - 1] == '\t') k = 1; else while (k < e->indent && k < a - e->ls[l] && e->t.p[a - 1 - k] == ' ') k++; a -= k; }
    }
    if (o && a != b && !(quote && b - a > 200)) {                         /* wrap the selection */
        const char *w = tf("%c%.*s%c", c, b - a, e->t.p + a, close[o - open]);
        change(e, a, b, w, (int)strlen(w)); e->anchor = a + 1; e->caret = b + 1;
        return;
    }
    bool pair = o && a == b && e->lang != L_PLAIN && e->lang != L_MARKDOWN && (!next || strchr(" \t\n)]};,>", next)) && !(quote && (syn_is_word(prev) || prev == c || (e->lang == L_RUST && c == '\'')));
    if (pair) { change(e, a, b, (char[]){c, close[o - open], 0}, 2); e->caret = e->anchor = a + 1; }
    else change(e, a, b, s, (int)strlen(s));
    if (c == '>' && !s[1] && e->lang == L_HTML) close_tag(e);
}

/* ---- suggestions: snippets, keywords, types and every word already in the file ------------------------- */
typedef struct { SynLang l; const char *word, *text; } Snippet;               /* $ marks where the caret lands */
static const Snippet SNIPS[] = {
    {L_C, "for", "for (int i = 0; i < $; i++) {\n\t\n}"}, {L_C, "if", "if ($) {\n\t\n}"}, {L_C, "while", "while ($) {\n\t\n}"}, {L_C, "struct", "typedef struct {\n\t$\n} Name;"},
    {L_CPP, "for", "for (const auto &item : $) {\n\t\n}"}, {L_CPP, "class", "class $ {\npublic:\n\t\n};"}, {L_JAVA, "for", "for (var item : $) {\n\t\n}"}, {L_JAVA, "method", "private static void $() {\n\t\n}"}, {L_JAVA, "sout", "System.out.println($);"},
    {L_JS, "function", "function $() {\n\t\n}"}, {L_JS, "for", "for (const item of $) {\n\t\n}"}, {L_JS, "log", "console.log($);"}, {L_JS, "try", "try {\n\t$\n} catch (error) {\n\tconsole.error(error);\n}"},
    {L_TS, "function", "function $(): void {\n\t\n}"}, {L_TS, "for", "for (const item of $) {\n\t\n}"}, {L_TS, "log", "console.log($);"}, {L_TS, "interface", "interface $ {\n\t\n}"},
    {L_GO, "func", "func $() {\n\t\n}"}, {L_GO, "iferr", "if err != nil {\n\treturn $\n}"}, {L_GO, "for", "for _, item := range $ {\n\t\n}"}, {L_RUST, "fn", "fn $() {\n\t\n}"}, {L_RUST, "for", "for item in $ {\n\t\n}"}, {L_RUST, "match", "match $ {\n\t_ => {}\n}"},
    {L_PHP, "foreach", "foreach ($ as $item) {\n\t\n}"}, {L_PHP, "function", "function $(): void {\n\t\n}"}, {L_PYTHON, "def", "def $():\n\t"}, {L_PYTHON, "for", "for item in $:\n\t"}, {L_PYTHON, "class", "class $:\n\tdef __init__(self):\n\t\t"}, {L_PYTHON, "with", "with open($) as file:\n\t"},
    {L_HTML, "link", "<a href=\"$\"></a>"}, {L_HTML, "image", "<img src=\"$\" alt=\"\">"}, {L_HTML, "section", "<section>\n\t<div class=\"wrap\">\n\t\t$\n\t</div>\n</section>"},
    {L_CSS, "media", "@media (max-width: 760px) {\n\t$\n}"}, {L_SQL, "select", "SELECT * FROM $ WHERE id = ?;"}, {L_SQL, "create", "CREATE TABLE IF NOT EXISTS $ (\n\tid INTEGER PRIMARY KEY\n);"},
};
static const char *const HTML_WORDS = "a article aside audio blockquote body br button canvas details dialog div em fieldset figcaption figure footer form h1 h2 h3 head header hr html iframe img input label legend li link main meta nav ol option p pre section select small span strong style summary table tbody td textarea th thead title tr ul video alt aria-label autocomplete checked class content disabled height hidden href id lang maxlength method min max name placeholder rel required role src target type value width";
static const char *const CSS_WORDS = "align-items align-self animation background background-color border border-bottom border-color border-radius border-top bottom box-shadow box-sizing color column-gap cursor display filter flex flex-direction flex-wrap font font-family font-size font-weight gap grid grid-template-columns height inset justify-content left letter-spacing line-height list-style margin margin-bottom margin-inline margin-top max-height max-width min-height min-width object-fit opacity outline overflow padding padding-bottom padding-top position right row-gap text-align text-decoration text-overflow text-transform top transform transition vertical-align visibility white-space width z-index absolute block center column fixed inline-block none relative row solid space-between sticky var";

static bool prefix_of(const char *w, int n, const char *q, int nq) { return n > nq && !strncasecmp(w, q, (size_t)nq); }
static void suggest(Editor *e, const char *w, int n, u8 kind, const char *insert) {
    if (e->nsug >= COUNT(e->sug) || n >= 63) return;
    for (int i = 0; i < e->nsug; i++) if ((int)strlen(e->sug[i].text) == n && !memcmp(e->sug[i].text, w, (size_t)n) && (e->sug[i].kind == 3) == (kind == 3)) return;
    Suggestion *s = &e->sug[e->nsug++];
    memcpy(s->text, w, (size_t)n); s->text[n] = 0; s->kind = kind; s->insert = insert;
}
static void suggest_list(Editor *e, const char *list, u8 kind, const char *q, int nq) {
    for (const char *p = list; *p;) { int n = (int)strcspn(p, " "); if (prefix_of(p, n, q, nq) || (kind == 1 && n == nq && !strncasecmp(p, q, (size_t)n) && nq == 0)) suggest(e, p, n, kind, NULL); p += n; while (*p == ' ') p++; }
}
static void find_suggestions(Editor *e, bool forced) {
    int a = e->caret;
    bool dash = e->lang == L_CSS || e->lang == L_HTML;
    while (a > 0 && (syn_is_word(e->t.p[a - 1]) || (dash && e->t.p[a - 1] == '-') || (e->lang == L_PHP && e->t.p[a - 1] == '$'))) a--;
    const char *q = e->t.p + a;
    int nq = e->caret - a;
    e->nsug = 0; e->sel = 0; e->sug_from = a; e->sug_open = false; e->sug_y = 0;
    if ((nq < 2 && !forced) || (nq && q[0] >= '0' && q[0] <= '9')) return;
    int l = line_of(e, e->caret);                                        /* silent inside comments and plain strings */
    u8 *k = frame_alloc((size_t)(line_end(e, l) - e->ls[l]) + 1);
    syn_line(e->lang, e->st[l], e->t.p + e->ls[l], line_end(e, l) - e->ls[l], k);
    int at = MAX(e->caret - e->ls[l] - 1, 0);
    if (!forced && at < line_end(e, l) - e->ls[l] && k[at] == SY_COMMENT) return;
    for (int i = 0; i < COUNT(SNIPS); i++) if (SNIPS[i].l == e->lang || (SNIPS[i].l == L_C && e->lang == L_CPP && !str_eq(SNIPS[i].word, "for"))) if (!strncasecmp(SNIPS[i].word, q, (size_t)nq)) suggest(e, SNIPS[i].word, (int)strlen(SNIPS[i].word), 3, SNIPS[i].text);
    suggest_list(e, SYN[e->lang].keywords, 1, q, nq);
    if (e->lang == L_HTML) suggest_list(e, HTML_WORDS, 1, q, nq);
    if (e->lang == L_CSS) suggest_list(e, CSS_WORDS, 1, q, nq);
    const char *t = e->t.p;                                              /* then words of this file, nearest first */
    int len = (int)e->t.n, from = MAX(0, e->caret - 60000), to = MIN(len, e->caret + 60000);
    for (int pass = 0; pass < 2; pass++) for (int i = pass ? e->caret : e->caret - nq; pass ? i < to : i > from;) {
        int s, w;
        if (pass) { while (i < to && !syn_is_word(t[i])) i++; s = i; while (i < to && syn_is_word(t[i])) i++; w = i - s; }
        else { while (i > from && !syn_is_word(t[i - 1])) i--; w = i; while (i > from && syn_is_word(t[i - 1])) i--; s = i; w -= i; }
        if (e->lang == L_PHP && s > 0 && t[s - 1] == '$' && nq && q[0] == '$') { s--; w++; }
        if (w > 2 && s != a && prefix_of(t + s, w, q, nq) && !(t[s] >= '0' && t[s] <= '9')) suggest(e, t + s, w, 0, NULL);
        if (e->nsug > 24) break;
    }
    suggest_list(e, SYN[e->lang].types, 2, q, nq);
    e->sug_open = e->nsug > 0;
}
static void accept(Editor *e) {
    const Suggestion s = e->sug[e->sel];
    e->sug_open = false; e->group++;
    if (!s.insert) { change(e, e->sug_from, e->caret, s.text, (int)strlen(s.text)); return; }
    int l = line_of(e, e->caret), i = e->ls[l], from = e->sug_from, land = -1;
    while (i < from && (e->t.p[i] == ' ' || e->t.p[i] == '\t')) i++;
    const char *lead = tf("%.*s", i - e->ls[l], e->t.p + e->ls[l]);
    Buf b = {0};
    for (const char *p = s.insert; *p; p++) {
        if (*p == '\n') { buf_putc(&b, '\n'); buf_puts(&b, lead); }
        else if (*p == '\t') buf_puts(&b, indent_unit(e));
        else if (*p == '$' && land < 0 && !(p[1] >= 'a' && p[1] <= 'z')) land = (int)b.n;
        else buf_putc(&b, *p);
    }
    change(e, from, e->caret, b.p, (int)b.n);
    if (land >= 0) e->caret = e->anchor = from + land;
    buf_free(&b);
}

/* ---- problems and search --------------------------------------------------------------------------------- */
static void apply_fix(Editor *e, const Problem *p) {
    if (!p->fix[0] || p->fix_line >= e->nl) return;
    int at = MIN(e->ls[p->fix_line] + p->fix_col, line_end(e, p->fix_line));
    e->group++;
    change(e, at, at, p->fix, (int)strlen(p->fix));
    e->check_at = 1; e->wants_focus = true;
}
static int find_from(const Editor *e, int from, bool back) {
    int n = (int)strlen(e->find), len = (int)e->t.n;
    if (!n || n > len) return -1;
    for (int k = 0; k <= len - n; k++) { int i = back ? (from - k + len - n + 1) % (len - n + 1) : (from + k) % (len - n + 1); if (i >= 0 && !strncasecmp(e->t.p + i, e->find, (size_t)n)) return i; }
    return -1;
}
static void find_next(Editor *e, bool back) {
    int at = find_from(e, back ? MIN(e->caret, e->anchor) - 1 : MAX(e->caret, e->anchor), back);
    if (at >= 0) { e->anchor = at; e->caret = at + (int)strlen(e->find); e->reveal = true; }
}
static void replace_all(Editor *e) {
    int n = (int)strlen(e->find), r = (int)strlen(e->repl), count = 0;
    if (!n) return;
    e->group++;
    for (int i = 0; i + n <= (int)e->t.n;) { if (!strncasecmp(e->t.p + i, e->find, (size_t)n)) { change(e, i, i + n, e->repl, r); i += r; count++; } else i++; }
    ui_toast(count ? 1 : 0, count == 1 ? "Replaced 1 match" : count ? "Replaced %d matches" : "Nothing to replace", count);
}
/* The bracket that belongs to the one at i, or -1. Strings and comments are respected per line. */
static int match_bracket(const Editor *e, int i) {
    static const char pairs[] = "()[]{}";
    const char *p = i >= 0 && i < (int)e->t.n && e->t.p[i] ? strchr(pairs, e->t.p[i]) : NULL;
    if (!p) return -1;
    bool fwd = (p - pairs) % 2 == 0;
    char a = *p, b = fwd ? p[1] : p[-1];
    int depth = 0, l = line_of(e, i);
    for (int k = 0; k < 3000 && l >= 0 && l < e->nl; k++, l += fwd ? 1 : -1) {
        int s = e->ls[l], n = line_end(e, l) - s;
        u8 stackk[512], *kinds = n < 512 ? stackk : frame_alloc((size_t)n + 1);
        syn_line(e->lang, e->st[l], e->t.p + s, n, kinds);
        for (int j = fwd ? 0 : n - 1; fwd ? j < n : j >= 0; j += fwd ? 1 : -1) {
            if (fwd ? s + j < i : s + j > i) continue;
            if (kinds[j] == SY_STRING || kinds[j] == SY_COMMENT) { if (s + j == i) return -1; continue; }
            if (e->t.p[s + j] == a) depth++; else if (e->t.p[s + j] == b && --depth == 0) return s + j;
        }
    }
    return -1;
}

/* ---- keyboard -------------------------------------------------------------------------------------------------- */
static void keyboard(Editor *e, float page) {
    for (int i = 0; i < ui.nkeys; i++) {
        KeyEv *k = &ui.keys[i];
        if (k->used) continue;
        bool shift = k->mods & MOD_SHIFT, ctrl = k->mods & MOD_CTRL, alt = k->mods & MOD_ALT, sel = e->caret != e->anchor, moved = false, keep_want = false;
        int key = k->key, l = line_of(e, e->caret), a = MIN(e->caret, e->anchor), b = MAX(e->caret, e->anchor);
        k->used = true;
        if (e->sug_open && !k->text[0] && !ctrl && !alt) {
            if (key == K_DOWN) { e->sel = (e->sel + 1) % e->nsug; continue; }
            if (key == K_UP) { e->sel = (e->sel + e->nsug - 1) % e->nsug; continue; }
            if (key == K_TAB || key == K_ENTER) { accept(e); continue; }
            if (key == K_ESC) { e->sug_open = false; continue; }
        }
        if (k->text[0]) {
            bool wordy = syn_is_word(k->text[0]) || k->text[0] == '-';
            if (!e->typing || ui.time - e->last_edit > .9 || !wordy) e->group++;      /* undo works word by word */
            e->typing = true;
            type_text(e, k->text);
            if (wordy || k->text[0] == '$') find_suggestions(e, false); else e->sug_open = false;
            continue;
        }
        if (key == K_BACKSPACE || key == K_DELETE) {
            if (!e->typing || ui.time - e->last_edit > .9 || sel) e->group++;
            e->typing = true;
            if (!sel) {
                if (key == K_DELETE) b = ctrl ? word_r(e, b) : utf8_next(e->t.p, b, (int)e->t.n);
                else {
                    char p = a ? e->t.p[a - 1] : 0, n = e->t.p[a];
                    if ((p == '(' && n == ')') || (p == '[' && n == ']') || (p == '{' && n == '}') || ((p == '"' || p == '\'') && n == p)) b++;       /* both halves of an empty pair */
                    int ws = e->ls[l]; while (ws < a && e->t.p[ws] == ' ') ws++;
                    if (ctrl) a = word_l(e, a); else if (ws == a && a - e->ls[l] >= e->indent && !e->tabs) a -= (a - e->ls[l] - 1) % e->indent + 1; else a = utf8_prev(e->t.p, a);
                }
            }
            if (a != b) change(e, a, b, "", 0);
            if (e->sug_open) find_suggestions(e, false);
            continue;
        }
        e->sug_open = false;
        if (key == K_LEFT)       { e->caret = sel && !shift ? a : ctrl ? word_l(e, e->caret) : utf8_prev(e->t.p, e->caret); moved = true; }
        else if (key == K_RIGHT) { e->caret = sel && !shift ? b : ctrl ? word_r(e, e->caret) : utf8_next(e->t.p, e->caret, (int)e->t.n); moved = true; }
        else if (alt && (key == K_UP || key == K_DOWN)) { e->group++; move_line(e, key == K_UP ? -1 : 1); e->reveal = true; }
        else if (key == K_UP || key == K_DOWN || key == K_PGUP || key == K_PGDN) {
            if (ctrl && (key == K_UP || key == K_DOWN)) { e->ty += key == K_UP ? -LH : LH; continue; }
            int to = l + (key == K_UP ? -1 : key == K_DOWN ? 1 : (int)(page / LH - 1) * (key == K_PGUP ? -1 : 1));
            if (e->want < 0) e->want = col_at(e, l, e->caret);
            e->caret = to < 0 ? 0 : to >= e->nl ? (int)e->t.n : pos_at(e, to, (float)e->want);
            moved = keep_want = true;
        } else if (key == K_HOME) { int i0 = e->ls[l]; while (e->t.p[i0] == ' ' || e->t.p[i0] == '\t') i0++; e->caret = ctrl ? 0 : e->caret == i0 ? e->ls[l] : i0; moved = true; }
        else if (key == K_END) { e->caret = ctrl ? (int)e->t.n : line_end(e, l); moved = true; }
        else if (key == K_ENTER && !alt) { e->group++; if (ctrl) e->caret = e->anchor = line_end(e, l); new_line(e); }
        else if (key == K_TAB && !ctrl) {
            e->group++;
            if (shift) each_line(e, indent_line, "x");
            else if (sel && line_of(e, a) != line_of(e, b)) each_line(e, indent_line, NULL);
            else { int c = col_at(e, line_of(e, a), a); const char *t = e->tabs ? "\t" : tf("%*s", e->indent - c % e->indent, ""); change(e, a, b, t, (int)strlen(t)); }
        }
        else if (ctrl && key == 'a') { e->anchor = 0; e->caret = (int)e->t.n; }
        else if (ctrl && (key == 'c' || key == 'x')) {                      /* without a selection: the whole line */
            if (!sel) { a = e->ls[l]; b = MIN(line_end(e, l) + 1, (int)e->t.n); }
            plat_clip_set(e->t.p + a, (size_t)(b - a));
            if (key == 'x') { e->group++; change(e, a, b, "", 0); }
        } else if (ctrl && key == 'v') { char *p = xstrdup(plat_clip_get()), *w = p; for (char *q = p; *q; q++) if (*q != '\r') *w++ = *q; *w = 0; e->group++; if (*p) change(e, a, b, p, (int)(w - p)); free(p); }
        else if (ctrl && key == 'z') undo(e, shift);
        else if (ctrl && key == 'y') undo(e, true);
        else if (ctrl && key == '/') { e->group++; toggle_comment(e); }
        else if (ctrl && key == 'd') { e->group++; int s = e->ls[l], end = line_end(e, l), at = e->caret; const char *c = tf("\n%.*s", end - s, e->t.p + s); change(e, end, end, c, (int)strlen(c)); e->caret = e->anchor = at + end - s + 1; }
        else if (ctrl && shift && key == 'k') { e->group++; change(e, e->ls[l], MIN(line_end(e, l) + 1, (int)e->t.n), "", 0); }
        else if (ctrl && key == ' ') find_suggestions(e, true);
        else if (ctrl && (key == 'f' || key == 'h')) {
            if (sel && b - a < 100 && line_of(e, a) == line_of(e, b)) STR_SET(e->find, tf("%.*s", b - a, e->t.p + a));
            e->find_open = e->focus_find = true; e->goto_open = false; e->replace_open = key == 'h';
        } else if (ctrl && key == 'g') { e->goto_open = e->focus_find = true; e->find_open = false; e->line_no[0] = 0; }
        else if (key == K_F1 + 2) find_next(e, shift);
        else if (key == K_F1 + 7 && e->prob.n) {
            int best = -1;
            for (int j = 0; j < e->prob.n && best < 0; j++) if (e->prob.v[j].line > l) best = j;
            const Problem *p = &e->prob.v[MAX(best, 0)]; editor_goto(e, p->line, p->col);
        } else if (ctrl && key == '.') { for (int j = 0; j < e->prob.n; j++) if (e->prob.v[j].fix[0] && (abs(e->prob.v[j].line - l) <= 1 || e->prob.n == 1)) { apply_fix(e, &e->prob.v[j]); break; } }
        else if (key == K_ESC) { if (sel) e->anchor = e->caret; else if (e->find_open || e->goto_open) e->find_open = e->goto_open = false; else k->used = false; }
        else k->used = false;
        if (k->used) e->typing = false;
        if (moved) { if (!shift) e->anchor = e->caret; e->reveal = true; }
        if (!keep_want) e->want = -1;
    }
}

/* ---- drawing -------------------------------------------------------------------------------------------------------- */
static Color token_color(TokenKind k) {
    switch (k) { case SY_KEYWORD: return T.syn_kw; case SY_STRING: return T.syn_str; case SY_NUMBER: return T.syn_num; case SY_COMMENT: return T.syn_com; case SY_FUNC: return T.syn_fn; case SY_TYPE: return T.syn_type; case SY_TAG: return T.syn_tag; case SY_PUNCT: return col_mix(T.text, T.dim, .55f); default: return T.text; }
}
static void squiggle(Canvas *c, float x, float y, float w, Color col) {
    for (float i = 0; i < w; i += 6) { draw_line(c, x + i, y + 2, x + i + 3, y, 1.4f, col); draw_line(c, x + i + 3, y, x + i + 6, y + 2, 1.4f, col); }
}
static void find_bar(Editor *e, Rect r, u32 id) {
    if (!e->find_open && !e->goto_open) return;
    Canvas *c = ui.cv;
    float w = e->goto_open ? 250 : MIN(r.w - 40, 470), h = e->replace_open && e->find_open ? 88 : 48;
    Rect box = rect(r.x + r.w - w - 24, r.y + 8, w, h);
    ui_layer_begin(1, box, false);
    draw_shadow(c, box, 10, 18, 5, col_alpha(RGB(0), T.shadow));
    fill_round(c, box, 10, T.raised); stroke_round(c, box, 10, 1, T.line2);
    Rect in = rect_inset(box, 8, 8), row = cut_top(&in, 32);
    u32 fid = id ^ 0xF1, rid = id ^ 0xF2;
    if (e->goto_open) {
        if (e->focus_find) { ui_focus_text(fid, e->line_no); e->focus_find = false; }
        if (ui.focus == fid && ui_key(K_ESC, 0)) { e->goto_open = false; e->wants_focus = true; }
        if (ui.focus == fid && ui_key(K_ENTER, 0)) { if (atoi(e->line_no) > 0) editor_goto(e, atoi(e->line_no) - 1, 0); e->goto_open = false; }
        ui_text(row, fid, e->line_no, sizeof e->line_no, tf("Go to line (1 to %d)", e->nl), 0);
        ui_layer_end();
        return;
    }
    if (e->focus_find) { ui_focus_text(fid, e->find); e->focus_find = false; }
    if ((ui.focus == fid || ui.focus == rid) && ui_key(K_ESC, 0)) { e->find_open = false; e->wants_focus = true; }
    if (ui.focus == fid || ui.focus == rid) { if (ui_key('h', MOD_CTRL)) e->replace_open = !e->replace_open; if (ui_key('f', MOD_CTRL)) e->focus_find = true; }
    if (ui.focus == fid && ui_key(K_ENTER, 0)) find_next(e, false);
    if (ui.focus == fid && ui_key(K_ENTER, MOD_SHIFT)) find_next(e, true);
    Rect rb = row;
    if (ui_icon_btn(cut_left(&row, 28), e->replace_open ? IC_CHEV_D : IC_CHEV_R, "Replace (Ctrl+H)", false)) e->replace_open = !e->replace_open;
    if (ui_icon_btn(cut_right(&row, 32), IC_X, "Close (Esc)", false)) { e->find_open = false; e->wants_focus = true; }
    if (ui_icon_btn(cut_right(&row, 32), IC_DOWN, "Next match (Enter)", false)) find_next(e, false);
    if (ui_icon_btn(cut_right(&row, 32), IC_UP, "Previous match (Shift+Enter)", false)) find_next(e, true);
    int total = 0, nth = 0, n = (int)strlen(e->find);
    if (n) for (int i = 0; i + n <= (int)e->t.n; i++) if (!strncasecmp(e->t.p + i, e->find, (size_t)n)) { total++; if (i <= MIN(e->caret, e->anchor)) nth = total; }
    draw_label(c, F_UI, 13, rect_inset(cut_right(&row, 74), 6, 0), n ? (total ? tf("%d of %d", MAX(nth, 1), total) : "No match") : "", 2, n && !total ? T.bad : T.faint);
    if (ui_text(row, fid, e->find, sizeof e->find, "Find", TF_SEARCH) && e->find[0]) { int at = find_from(e, MIN(e->caret, e->anchor), false); if (at >= 0) { e->anchor = at; e->caret = at + (int)strlen(e->find); e->reveal = true; } }
    if (e->replace_open) {
        cut_top(&in, 8);
        Rect r2 = rect(in.x, in.y, rb.w, 32);
        if (ui_button(cut_right(&r2, 54), "All", NULL, BTN_NORMAL, n > 0 && total > 0)) replace_all(e);
        cut_right(&r2, 6);
        if (ui_button(cut_right(&r2, 82), "Replace", NULL, BTN_NORMAL, total > 0)) {
            int a = MIN(e->caret, e->anchor), b = MAX(e->caret, e->anchor);
            if (b - a == n && !strncasecmp(e->t.p + a, e->find, (size_t)n)) { e->group++; change(e, a, b, e->repl, (int)strlen(e->repl)); }
            find_next(e, false);
        }
        cut_right(&r2, 8);
        ui_text(r2, rid, e->repl, sizeof e->repl, "Replace with", 0);
    }
    ui_layer_end();
}
static void suggestion_box(Editor *e, Rect r, float x, float y, u32 id) {
    if (!e->sug_open) return;
    Canvas *c = ui.cv;
    static const char *const kinds[] = {"in this file", "keyword", "type", "snippet"};
    const float rh = 27;
    int show = MIN(e->nsug, 8);
    float w = 320, h = (float)show * rh + 8;
    x = CLAMP(x - 12, r.x, MAX(r.x, r.x + r.w - w - 8));
    float by = y + LH + 3; if (by + h > r.y + r.h) by = y - h - 3;
    Rect box = rect(x, by, w, h);
    ui_layer_begin(2, box, false);
    draw_shadow(c, box, 9, 20, 7, col_alpha(RGB(0), T.shadow * 1.5f));
    fill_round(c, box, 9, T.raised); stroke_round(c, box, 9, 1, T.line2);
    if (rect_has(box, ui.mx, ui.my) && ui.wheel != 0) { e->sug_y -= ui.wheel * 3; ui.wheel = 0; }
    else { if ((float)e->sel < e->sug_y) e->sug_y = (float)e->sel; if (e->sel >= (int)e->sug_y + show) e->sug_y = (float)(e->sel - show + 1); }
    e->sug_y = CLAMP(roundf(e->sug_y), 0, (float)(e->nsug - show));
    for (int i = 0; i < show; i++) {
        int s = i + (int)e->sug_y;
        Rect row = rect(box.x + 4, box.y + 4 + (float)i * rh, w - 8, rh);
        Hit ht = ui_hit(row, id * 31 + (u32)s + 1);
        if (s == e->sel) fill_round(c, row, 6, T.teal_soft); else if (ht.hover) fill_round(c, row, 6, T.sunken);
        Color dot = e->sug[s].kind == 1 ? T.syn_kw : e->sug[s].kind == 2 ? T.syn_type : e->sug[s].kind == 3 ? T.key : T.faint;
        fill_circle(c, row.x + 12, row.y + rh * .5f, 3.5f, dot);
        Rect t = row; cut_left(&t, 24);
        draw_label(c, F_UI, 12, rect_inset(cut_right(&t, 84), 8, 0), kinds[e->sug[s].kind], 2, T.faint);
        draw_label(c, F_CODE, 13.5f, t, e->sug[s].text, 0, T.text);
        if (ht.pressed) { e->sel = s; accept(e); ui.active = 0; e->wants_focus = true; break; }
    }
    ui_layer_end();
}
static void status_bar(Editor *e, Rect b, u32 id) {
    Canvas *c = ui.cv;
    fill_rect(c, b, T.panel); fill_rect(c, rect(b.x, b.y, b.w, 1), T.line);
    b = rect_inset(b, 12, 0);
    int errors = 0; for (int i = 0; i < e->prob.n; i++) errors += e->prob.v[i].error;
    int l = line_of(e, e->caret);
    Color col = errors ? T.bad : e->prob.n ? T.warn : T.good;
    draw_icon(c, errors ? IC_ERROR : e->prob.n ? IC_WARN : IC_CHECK, b.x, b.y + 7, 16, col);
    const char *msg = e->prob.n ? tf("%s  %d problem%s, press F8 to jump", e->deep ? "Compiler:" : "", e->prob.n, e->prob.n == 1 ? "" : "s") : e->lang == L_PLAIN || e->lang == L_MARKDOWN ? "Plain text" : e->deep ? "The compiler found no problems" : "No problems found";
    while (*msg == ' ') msg++;
    Rect mr = rect(b.x + 23, b.y, 270, b.h);
    if (e->prob.n) { Hit h = ui_hit(mr, id ^ 0xB1); if (h.hover) ui.cursor = CUR_HAND; if (h.clicked) editor_goto(e, e->prob.v[0].line, e->prob.v[0].col); }
    draw_label(c, F_UI, 13, mr, msg, 0, e->prob.n ? T.text : T.dim);
    const char *tool = NULL;
    draw_label(c, F_UI, 13, cut_right(&b, 90), SYN[e->lang].name, 2, T.dim);
    draw_label(c, F_UI, 13, cut_right(&b, 84), e->tabs ? "Tabs" : tf("%d spaces", e->indent), 2, T.dim);
    draw_label(c, F_UI, 13, cut_right(&b, 118), tf("Line %d, col %d", l + 1, col_at(e, l, e->caret) + 1), 2, T.dim);
    if (deep_check_available(e->lang, &tool) && b.w > 460) {
        cut_right(&b, 16);
        if (e->checking) draw_label(c, F_UI, 13, cut_right(&b, 140), tf("Asking %s...", tool), 2, T.dim);
        else if (ui_button(rect_inset(cut_right(&b, 158), 0, 3), tf("Check with %s", tool), NULL, BTN_GHOST, true)) e->ask_check = e->wants_focus = true;
    }
}
bool editor_draw(Editor *e, Rect r, u32 id) {
    Canvas *c = ui.cv;
    u32 before = e->rev;
    status_bar(e, cut_bottom(&r, 30), id);
    if (!ui.focus && ui.nkeys && !e->blocked && !ui_popup_open()) e->wants_focus = true;      /* typing without a focused field means typing code */
    if (e->wants_focus) { ui.focus = id; e->wants_focus = false; }
    float cw = text_width(c, F_CODE, SIZE, "M", 1), gutter = cw * (float)MAX(3, snprintf(NULL, 0, "%d", e->nl)) + 34;
    Rect text = r; Rect gut = cut_left(&text, gutter); Rect bar = cut_right(&text, 12);
    float mx, my;
    ui_mouse(&mx, &my);

    /* mouse */
    Hit h = ui_hit(text, id);
    if (h.hover) ui.cursor = CUR_TEXT;
    if (h.pressed || h.held) {
        int l = CLAMP((int)((my - text.y + e->sy) / LH), 0, e->nl - 1), p = pos_at(e, l, (mx - text.x - 6 + e->sx) / cw);
        if (h.pressed) {
            ui.focus = id; e->sug_open = false; e->typing = false;
            if (!(ui.mods & MOD_SHIFT)) e->anchor = p;
            e->caret = p;
            if (ui.clicks == 2) { int a = p, b = p; while (a > 0 && syn_is_word(e->t.p[a - 1])) a--; while (b < (int)e->t.n && syn_is_word(e->t.p[b])) b++; e->anchor = a; e->caret = b; ui.active = 0; }
            if (ui.clicks == 3) { e->anchor = e->ls[l]; e->caret = MIN(line_end(e, l) + 1, (int)e->t.n); ui.active = 0; }
        } else if (fabsf(mx - ui.ax) + fabsf(my - ui.ay) > 3) {
            e->caret = p;
            if (my < text.y + 10) e->ty -= 12;
            if (my > text.y + text.h - 10) e->ty += 12;
            ui.animating = true;
        }
        e->want = -1;
    }
    bool foc = ui.focus == id;
    if (foc) keyboard(e, text.h);

    /* checks run a moment after typing stops */
    if (e->check_at > 0) {
        if (ui.time >= e->check_at || e->check_at == 1) { if (!e->deep) check_text(e->lang, e->t.p, (int)e->t.n, &e->prob); e->check_at = 0; }
        else ui_wake_in(e->check_at - ui.time + .01);
    }

    /* scrolling */
    float total = (float)e->nl * LH + text.h * .5f, maxy = MAX(0, total - text.h);
    if ((rect_has(text, mx, my) || rect_has(gut, mx, my)) && !ui_popup_open()) {
        if (ui.mods & MOD_SHIFT) { e->sx = MAX(0, e->sx - ui.wheel * 60); ui.wheel = 0; }
        if (ui.wheel != 0) { e->ty -= ui.wheel * LH * 3; ui.wheel = 0; e->sug_open = false; }
        if (ui.wheelx != 0) { e->sx = MAX(0, e->sx - ui.wheelx * 60); ui.wheelx = 0; }
    }
    int cl = line_of(e, e->caret);
    if (e->reveal) {
        float y = (float)cl * LH, x = (float)col_at(e, cl, e->caret) * cw;
        if (y < e->ty + LH) e->ty = y - LH;
        if (y + 2 * LH > e->ty + text.h) e->ty = y + 2 * LH - text.h;
        if (fabsf(e->ty - e->sy) > text.h) { e->ty = y - text.h * .4f; }
        if (x < e->sx) e->sx = MAX(0, x - 40);
        if (x > e->sx + text.w - 40) e->sx = x - text.w + 80;
        e->reveal = false;
    }
    e->ty = CLAMP(e->ty, 0, maxy);
    if (fabsf(e->ty - e->sy) < .5f) e->sy = e->ty; else { e->sy += (e->ty - e->sy) * (1 - expf(-ui.dt * 26)); ui.animating = true; }

    /* text */
    fill_rect(c, rect(r.x, r.y, r.w, r.h), T.dark ? T.sunken : T.raised);
    int a = MIN(e->caret, e->anchor), b = MAX(e->caret, e->anchor), first = MAX(0, (int)(e->sy / LH)), last = MIN(e->nl - 1, first + (int)(text.h / LH) + 1);
    int br = foc && a == b ? match_bracket(e, e->caret) : -1, br_at = e->caret;
    if (br < 0 && foc && a == b && e->caret > 0) { br_at = e->caret - 1; br = match_bracket(e, br_at); }
    int word_n = b > a && b - a < 60 && line_of(e, a) == line_of(e, b) && syn_is_word(e->t.p[a]) ? b - a : 0, find_n = e->find_open ? (int)strlen(e->find) : 0;
    float ox = text.x + 6 - e->sx, oy = roundf(text.y - e->sy), cx = 0, cy = 0;
    clip_push(c, r);
    for (int l = first; l <= last; l++) {
        int s = e->ls[l], end = line_end(e, l), n = end - s;
        float y = oy + (float)l * LH, base = y + LH * .5f + SIZE * .335f;
        if (l == cl && foc && a == b) fill_rect(c, rect(gut.x, y, r.w - 12, LH), col_alpha(T.teal, T.dark ? .10f : .06f));
        const char *num = tf("%d", l + 1);
        draw_text(c, F_CODE, 12.5f, gut.x + gutter - 18 - text_width(c, F_CODE, 12.5f, num, -1), base - .5f, num, -1, l == cl ? T.text : T.faint);
        const Problem *lp = NULL;
        for (int i = 0; i < e->prob.n && !lp; i++) if (e->prob.v[i].line == l) lp = &e->prob.v[i];
        if (lp) fill_circle(c, gut.x + 10, y + LH * .5f, 4, lp->error ? T.bad : T.warn);
        clip_push(c, text);
        if (b > a && a <= end && b >= s) {                                      /* selection */
            float x0 = (float)col_at(e, l, MAX(a, s)) * cw, x1 = (float)col_at(e, l, MIN(b, end)) * cw + (b > end ? cw * .6f : 0);
            fill_rect(c, rect(ox + x0, y, x1 - x0, LH), col_alpha(T.teal, .30f));
        }
        if (word_n || find_n) for (int i = s; i + (find_n ? find_n : word_n) <= end; i++) {
            bool hit = find_n ? !strncasecmp(e->t.p + i, e->find, (size_t)find_n) : i != a && !memcmp(e->t.p + i, e->t.p + a, (size_t)word_n) && (i == 0 || !syn_is_word(e->t.p[i - 1])) && !syn_is_word(e->t.p[i + word_n]);
            if (hit) { float x0 = (float)col_at(e, l, i) * cw; fill_round(c, rect(ox + x0 - 1, y + 2, cw * (float)(find_n ? find_n : word_n) + 2, LH - 4), 3, col_alpha(find_n ? T.key : T.teal, find_n ? .38f : .18f)); }
        }
        if (br >= 0) for (int q = 0; q < 2; q++) { int p = q ? br : br_at; if (p >= s && p < end) stroke_round(c, rect(ox + (float)col_at(e, l, p) * cw - 1, y + 2, cw + 2, LH - 4), 3, 1.5f, T.teal); }
        int lead = 0; for (int i = s; i < end && (e->t.p[i] == ' ' || e->t.p[i] == '\t'); i++) lead = e->t.p[i] == '\t' ? (lead / TABW + 1) * TABW : lead + 1;
        for (int g = e->tabs ? TABW : e->indent; g < lead; g += e->tabs ? TABW : e->indent) fill_rect(c, rect(ox + (float)g * cw, y, 1, LH), T.line);     /* indentation guides */
        u8 *k = frame_alloc((size_t)n + 1);
        syn_line(e->lang, e->st[l], e->t.p + s, n, k);
        for (int i = 0, col = 0; i < n;) {                                      /* one draw call per run of equal colour */
            if (e->t.p[s + i] == '\t') { col = (col / TABW + 1) * TABW; i++; continue; }
            int j = i, c0 = col;
            while (j < n && k[j] == k[i] && e->t.p[s + j] != '\t') { j = utf8_next(e->t.p + s, j, n); col++; }
            float x0 = ox + (float)c0 * cw;
            if (x0 < text.x + text.w && x0 + (float)(col - c0) * cw > text.x) draw_text(c, F_CODE, SIZE, x0, base, e->t.p + s + i, j - i, token_color(k[i]));
            Color sw; if (e->t.p[s + i] == '#' && (j - i == 7 || j - i == 4) && col_parse(tf("%.*s", j - i, e->t.p + s + i), &sw)) fill_round(c, rect(x0, y + LH - 4, (float)(col - c0) * cw, 3), 1.5f, sw);
            i = j;
        }
        int rows = 0;
        for (int i = 0; i < e->prob.n; i++) {                                   /* problems: squiggle, message, one-click fix */
            const Problem *p = &e->prob.v[i];
            if (p->line != l) continue;
            Color pc = p->error ? T.bad : T.warn;
            float x0 = (float)col_at(e, l, MIN(s + p->col, end)) * cw, w = MAX((float)MIN(p->len, 60) * cw, cw);
            squiggle(c, ox + x0, y + LH - 4, w, pc);
            if (rows++) continue;
            float mx0 = MAX(ox + (float)(col_at(e, l, end) + 3) * cw, text.x + 6), tw = text_width(c, F_UI, 13, p->msg, -1);
            draw_text(c, F_UI, 13, mx0, base - .5f, p->msg, -1, pc);
            if (p->fix[0]) {
                float fw = text_width(c, F_MED, 12.5f, p->fix_label, -1) + 18;
                Rect fr = rect(mx0 + tw + 10, y + 1.5f, fw, LH - 3);
                Hit fh = ui_hit(fr, id * 7 + (u32)i + 99);
                fill_round(c, fr, 6, fh.hover ? T.key : col_mix(T.raised, T.key, .35f));
                draw_label(c, F_MED, 12.5f, fr, p->fix_label, 1, fh.hover ? T.on_key : T.text);
                if (fh.hover) { ui.cursor = CUR_HAND; }
                ui_tip(fr, "Apply this fix (Ctrl+.)");
                if (ui.pressed && rect_has(fr, mx, my) && !fh.held) { apply_fix(e, p); ui.active = 0; clip_pop(c); goto done; }
            }
        }
        if (l == cl) {
            cx = ox + (float)col_at(e, l, e->caret) * cw; cy = y;
            double ph = fmod(ui.time - e->last_edit, 1.1);
            if (foc) { if (ph < .6 || ui.time - e->last_edit < .3) fill_rect(c, rect(cx - .5f, y + 2, 2, LH - 4), T.dark ? T.key : T.teal); ui_wake_in(ph < .6 ? .61 - ph : 1.11 - ph); }
        }
        clip_pop(c);
    }
done:
    clip_pop(c);
    fill_rect(c, rect(text.x - 6, r.y, 1, r.h), T.line);

    /* scrollbar with marks for problems and matches */
    float th = MAX(36, bar.h * text.h / total), tyy = bar.y + (bar.h - th) * (maxy > 0 ? e->sy / maxy : 0);
    Hit sh = ui_hit(bar, id ^ 0x5B);
    static float grab;
    if (sh.pressed) grab = my >= tyy && my < tyy + th ? my - tyy : th * .5f;
    if (sh.held && maxy > 0) e->ty = e->sy = CLAMP((my - grab - bar.y) / (bar.h - th), 0.f, 1.f) * maxy;
    if (maxy > 0) fill_round(c, rect(bar.x + 3, tyy + 2, 7, th - 4), 3.5f, col_mix(T.line2, T.faint, ui_anim(id ^ 0x5B, sh.hover || sh.held ? 1.f : 0.f)));
    for (int i = 0; i < e->prob.n; i++) fill_rect(c, rect(bar.x + 1, bar.y + bar.h * ((float)e->prob.v[i].line * LH / total), 10, 3), e->prob.v[i].error ? T.bad : T.warn);
    find_bar(e, r, id);                                       /* floats above the text, so it comes last */
    suggestion_box(e, r, cx, cy, id);
    if (e->wants_focus || e->reveal) ui.animating = true;
    return e->rev != before;
}
