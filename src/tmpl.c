/* tmpl.c - see tmpl.h for the language. */
#define _GNU_SOURCE
#include "tmpl.h"
#include "assets.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>

struct Val { const char *key, *str; Val *child, *last, *next, *up; bool list; };
int tmpl_problems;

Val *val_map(void) { Val *v = frame_alloc(sizeof *v); memset(v, 0, sizeof *v); return v; }
static Val *append(Val *m, const char *key) {
    Val *v = val_map();
    v->key = key ? tf("%s", key) : "";
    if (m->last) m->last->next = v; else m->child = v;
    m->last = v;
    return v;
}
void val_set(Val *m, const char *key, const char *s) { append(m, key)->str = tf("%s", s); }
void val_flag(Val *m, const char *key, bool on) { append(m, key)->str = on ? "1" : ""; }
void val_int(Val *m, const char *key, int v) { append(m, key)->str = tf("%d", v); }
Val *val_list(Val *m, const char *key) { Val *v = append(m, key); v->list = true; v->str = ""; return v; }
Val *val_item(Val *l) { l->str = "1"; return append(l, NULL); }       /* a list with entries counts as true */

Val *val_child(Val *m, const char *key) { return append(m, key); }

static const Val *find(const Val *m, const char *key, size_t n) {
    for (const Val *c = m->child; c; c = c->next) if (strlen(c->key) == n && !memcmp(c->key, key, n)) return c;
    return NULL;
}
static const Val *member(const Val *v, const char *key, size_t n) {
    const Val *m = find(v, key, n);
    const char *dot = m ? NULL : memchr(key, '.', n);
    if (dot && (m = find(v, key, (size_t)(dot - key)))) return member(m, dot + 1, n - (size_t)(dot + 1 - key));
    return m;
}
/* Innermost scope first; "f.name" looks for the loop variable f, then its member. */
static const Val *lookup(const Val *sc, const char *key, size_t n) {
    const char *dot = memchr(key, '.', n);
    for (; sc; sc = sc->up) {
        const Val *v = find(sc, key, n);
        if (v) return v;
        if (dot && (v = find(sc, key, (size_t)(dot - key))) && !v->list && v->child) return member(v, dot + 1, n - (size_t)(dot + 1 - key));
    }
    return NULL;
}
const char *val_get(const Val *m, const char *key) { const Val *v = lookup(m, key, strlen(key)); return v && v->str ? v->str : ""; }
bool val_some(const Val *m, const char *list, const char *key) {
    const Val *l = lookup(m, list, strlen(list));
    for (const Val *it = l ? l->child : NULL; it; it = it->next) { const Val *v = find(it, key, strlen(key)); if (v && v->str && *v->str) return true; }
    return false;
}
static const char *get(const Val *sc, const char *k, size_t n) {
    const Val *v = lookup(sc, k, n);
    if (!v) { tmpl_problems++; if (getenv("CTAPJ_LINT")) fprintf(stderr, "template: unknown name %.*s\n", (int)n, k); return ""; }
    return v->str ? v->str : "";
}

const char *template_text(const char *name) {
    static struct { char *name, *text; } user[64]; static int n; static int has_dir = -1;
    if (has_dir < 0) has_dir = dir_exists(tf("%s/templates", data_dir()));
    if (has_dir) {
        for (int i = 0; i < n; i++) if (str_eq(user[i].name, name)) return user[i].text;
        Buf b = {0};
        if (n < COUNT(user) && file_read(tf("%s/templates/%s", data_dir(), name), &b)) { user[n].name = xstrdup(name); user[n].text = b.p ? b.p : xstrdup(""); return user[n++].text; }
        buf_free(&b);
    }
    return (const char *)asset_get(tf("templates/%s", name), NULL);
}

/* ---- tests: or := and { || and }, and := unary { && unary } --------------------------------- */
typedef struct { const char *p; const Val *sc; } Ex;
static bool ex_or(Ex *e);
static void sp(Ex *e) { while (*e->p == ' ') e->p++; }
static size_t name_len(const char *s) { size_t n = 0; while (isalnum((u8)s[n]) || s[n] == '_' || s[n] == '.') n++; return n; }
static bool ex_unary(Ex *e) {
    sp(e);
    if (*e->p == '!') { e->p++; return !ex_unary(e); }
    if (*e->p == '(') { e->p++; bool v = ex_or(e); sp(e); if (*e->p == ')') e->p++; return v; }
    size_t n = name_len(e->p);
    if (!n) return false;
    const char *v = get(e->sc, e->p, n);
    e->p += n; sp(e);
    bool eq = e->p[0] == '=' && e->p[1] == '=', ne = e->p[0] == '!' && e->p[1] == '=';
    if (!eq && !ne) return *v && !str_eq(v, "0");
    e->p += 2; sp(e);
    char q = *e->p == '\'' || *e->p == '"' ? *e->p++ : 0;
    size_t m = q ? strcspn(e->p, q == '"' ? "\"" : "'") : name_len(e->p);
    bool same = strlen(v) == m && !memcmp(v, e->p, m);
    e->p += m + (q && e->p[m]);
    return same == eq;
}
static bool ex_and(Ex *e) { bool v = ex_unary(e); for (sp(e); e->p[0] == '&' && e->p[1] == '&'; sp(e)) { e->p += 2; bool r = ex_unary(e); v = v && r; } return v; }
static bool ex_or(Ex *e)  { bool v = ex_and(e);   for (sp(e); e->p[0] == '|' && e->p[1] == '|'; sp(e)) { e->p += 2; bool r = ex_and(e); v = v || r; } return v; }
bool tmpl_test(const Val *root, const char *s) { Ex e = {s, root}; return ex_or(&e); }

/* ---- filters ------------------------------------------------------------------------------------ */
static const char *escape(const char *s, const char *from, const char *const *to) {
    Buf b = {0};
    for (; *s; s++) { const char *k = strchr(from, *s); if (k) buf_puts(&b, to[k - from]); else buf_putc(&b, *s); }
    const char *r = tf("%s", b.p ? b.p : "");
    buf_free(&b);
    return r;
}
/* One line that cannot end the comment around it in any language: no star-slash, no PHP end
 * tag, no quotes that close a Python docstring, no backslash (Java reads \\u even in comments,
 * and one at the end of a C++ comment pulls in the next line). */
static const char *comment_text(const char *v) {
    char *o = frame_alloc(2 * strlen(v) + 1), *q = o;
    for (; *v; v++) {
        char c = *v == '\n' ? ' ' : *v == '\\' ? '/' : *v == '"' ? '\'' : *v, before = q > o ? q[-1] : 0;
        if (c == '\r') continue;
        if ((before == '*' && c == '/') || (before == '/' && c == '*') || (before == '?' && c == '>')) *q++ = ' ';
        *q++ = c;
    }
    *q = 0;
    return o;
}
static const char *filter(const char *v, const char *name, size_t n) {
    #define F(x) (n == sizeof(x) - 1 && !memcmp(name, x, n))
    if (F("snake")) return to_snake(v);
    if (F("slug")) return to_slug(v);
    if (F("pascal")) return to_pascal(v);
    if (F("camel")) return to_camel(v);
    if (F("html")) return escape(v, "&<>\"'", (const char *const[]){"&amp;", "&lt;", "&gt;", "&quot;", "&#39;"});
    if (F("json")) return escape(v, "\\\"\n\t\r", (const char *const[]){"\\\\", "\\\"", "\\n", "\\t", ""});      /* any "double-quoted" string */
    if (F("dollar")) return escape(v, "$", (const char *const[]){"\\$"});                                         /* PHP and shell double quotes */
    if (F("sq")) return escape(v, "\\'\r", (const char *const[]){"\\\\", "\\'", ""});                             /* 'single-quoted' string */
    if (F("br")) return escape(v, "\n", (const char *const[]){"<br>"});
    if (F("line")) return escape(v, "\n\r", (const char *const[]){" ", ""});                                      /* a single line of plain text */
    if (F("comment")) return comment_text(v);
    if (F("upper") || F("lower")) { char *r = frame_alloc(strlen(v) + 1), *o = r; for (; *v; v++) *o++ = (char)(n == 5 && name[0] == 'u' ? toupper((u8)*v) : tolower((u8)*v)); *o = 0; return r; }
    #undef F
    tmpl_problems++;
    if (getenv("CTAPJ_LINT")) fprintf(stderr, "template: unknown filter %.*s\n", (int)n, name);
    return v;
}
static void expand(Buf *o, const char *s, size_t n, const Val *sc) {
    const char *end = s + n;
    while (s < end) {
        const char *m = memmem(s, (size_t)(end - s), "@@{", 3);
        if (!m) { buf_add(o, s, (size_t)(end - s)); return; }
        buf_add(o, s, (size_t)(m - s));
        const char *b = m + 3, *e = b;
        for (int depth = 0; e < end && (*e != '}' || depth); e++) depth += (*e == '{') - (*e == '}');   /* inserted text may hold { } pairs */
        if (e == end) { buf_add(o, m, (size_t)(end - m)); return; }
        if (*b == '?') {
            const char *c = memchr(b, ':', (size_t)(e - b));
            if (c && tmpl_test(sc, tf("%.*s", (int)(c - b - 1), b + 1))) buf_add(o, c + 1, (size_t)(e - c - 1));
        } else {
            size_t k = 0; while (b + k < e && b[k] != '|') k++;
            const char *v = get(sc, b, k);
            for (b += k; b < e;) { b++; size_t f = 0; while (b + f < e && b[f] != '|') f++; v = filter(v, b, f); b += f; }
            buf_puts(o, v);
        }
        s = e + 1;
    }
}

/* ---- block structure ---------------------------------------------------------------------------------- */
typedef struct { const char *s; size_t n; const char *dir; } Line;     /* dir: text after @@ for directive lines */
static bool is_dir(const Line *l, const char *w) { size_t n = strlen(w); return l->dir && !strncmp(l->dir, w, n) && !isalnum((u8)l->dir[n]); }
static const char *dir_arg(const Line *l) { const char *a = l->dir; while (isalpha((u8)*a)) a++; while (*a == ' ') a++; return tf("%.*s", (int)(l->s + l->n - a), a); }

static int matching(const Line *l, int i, int to, bool branches) {     /* next @@end (or @@elif/@@else) on this level */
    for (int depth = 0; i < to; i++) {
        if (is_dir(&l[i], "if") || is_dir(&l[i], "for")) depth++;
        else if (is_dir(&l[i], "end")) { if (!depth) return i; depth--; }
        else if (branches && !depth && (is_dir(&l[i], "elif") || is_dir(&l[i], "else"))) return i;
    }
    return to;
}
static void exec(Buf *o, const Line *l, int i, int to, const Val *sc) {
    for (; i < to; i++) {
        if (!l[i].dir) { expand(o, l[i].s, l[i].n, sc); buf_putc(o, '\n'); continue; }
        if (is_dir(&l[i], "if")) {
            bool done = false; int k = i, end = matching(l, i + 1, to, false);
            while (k < end) {
                int nx = matching(l, k + 1, to, true);
                bool on = !done && (is_dir(&l[k], "else") || tmpl_test(sc, dir_arg(&l[k])));
                if (on) { exec(o, l, k + 1, nx, sc); done = true; }
                k = nx;
            }
            i = end;
        } else if (is_dir(&l[i], "for")) {
            const char *a = dir_arg(&l[i]); size_t vn = name_len(a);
            const char *list = strstr(a, " in "); int end = matching(l, i + 1, to, false);
            if (list) {
                list += 4; while (*list == ' ') list++;
                const Val *v = lookup(sc, list, name_len(list));
                if (!v) get(sc, list, name_len(list));                  /* report it */
                int n = 0;
                for (const Val *it = v ? v->child : NULL; it; it = it->next) {
                    Val *scope = val_map(), *bound = append(scope, tf("%.*s", (int)vn, a));
                    scope->up = (Val *)(uintptr_t)sc;
                    val_flag(bound, "first", n == 0); val_flag(bound, "last", !it->next); val_int(bound, "n", ++n);
                    bound->last->next = it->child;                       /* share the item's members */
                    exec(o, l, i + 1, end, scope);
                }
            }
            i = end;
        } else if (is_dir(&l[i], "include")) tmpl_render(o, dir_arg(&l[i]), sc);
    }
}
void tmpl_render_text(Buf *o, const char *t, const Val *root) {
    int n = 1;
    for (const char *p = t; *p; p++) n += *p == '\n';
    Line *l = frame_alloc(sizeof(Line) * (size_t)n);
    int c = 0;
    while (*t) {
        size_t k = strcspn(t, "\n");
        l[c].s = t; l[c].n = k; l[c].dir = NULL;
        size_t w = strspn(t, " \t");
        if (w < k && t[w] == '@' && t[w + 1] == '@' && t[w + 2] != '{') l[c].dir = t + w + 2;
        c++; t += k + (t[k] == '\n');
    }
    exec(o, l, 0, c, root);
}
void tmpl_render(Buf *o, const char *name, const Val *root) {
    const char *t = template_text(name);
    if (!t) { tmpl_problems++; if (getenv("CTAPJ_LINT")) fprintf(stderr, "template: missing file %s\n", name); return; }
    tmpl_render_text(o, t, root);
}
void tmpl_each(const Val *root, const char *var, const char *list, void (*fn)(const Val *, void *), void *ctx) {
    const Val *v = lookup(root, list, strlen(list));
    for (const Val *it = v ? v->child : NULL; it; it = it->next) {
        Val *scope = val_map(), *bound = append(scope, var);
        scope->up = (Val *)(uintptr_t)root; bound->child = it->child; bound->last = it->last;
        fn(scope, ctx);
    }
}
