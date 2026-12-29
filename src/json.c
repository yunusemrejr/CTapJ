/* json.c - recursive-descent JSON reader with exact error positions. */
#include "json.h"
#include <stdlib.h>

struct JMem { JMem *next; size_t used, cap; char data[]; };
typedef struct { const char *s, *p, *end; JMem **mem; JError *err; int depth; } P;

static void *alloc(P *p, size_t n) {
    n = (n + 15) & ~(size_t)15;
    if (!*p->mem || (*p->mem)->used + n > (*p->mem)->cap) {
        size_t cap = MAX(n, (size_t)65536);
        JMem *m = xmalloc(sizeof *m + cap);
        m->next = *p->mem; m->used = 0; m->cap = cap;
        *p->mem = m;
    }
    void *r = (*p->mem)->data + (*p->mem)->used;
    (*p->mem)->used += n;
    return r;
}
static JNode *fail(P *p, const char *msg) {
    if (p->err && !p->err->msg) { p->err->pos = (int)(p->p - p->s); p->err->msg = msg; }
    return NULL;
}
static void ws(P *p) { while (p->p < p->end && (*p->p == ' ' || *p->p == '\n' || *p->p == '\t' || *p->p == '\r')) p->p++; }
static int hex4(const char *s, const char *end) {
    int v = 0;
    if (end - s < 4) return -1;
    for (int i = 0; i < 4; i++) { char c = s[i]; int d = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; if (d < 0) return -1; v = v * 16 + d; }
    return v;
}
static char *string(P *p, size_t *len) {
    const char *q = ++p->p;
    while (q < p->end && *q != '"') q += *q == '\\' ? 2 : 1;
    if (q >= p->end) { p->p--; fail(p, "This string is never closed. Add a \" at the end."); return NULL; }
    char *out = alloc(p, (size_t)(q - p->p) + 1), *o = out;
    while (*p->p != '"') {
        char c = *p->p;
        if ((u8)c < 32) { fail(p, "Line breaks are not allowed inside a string. Write \\n instead."); return NULL; }
        if (c != '\\') { *o++ = c; p->p++; continue; }
        static const char base[] = "\"\"\\\\//b\bf\fn\nr\rt\t";
        c = p->p[1];
        const char *map = c ? strchr(base, c) : NULL;                  /* strchr() would also find the end of the list */
        if (c == 'u') {
            int v = hex4(p->p + 2, p->end), lo;
            if (v < 0) { fail(p, "\\u needs four hexadecimal digits."); return NULL; }
            p->p += 6;
            if (v >= 0xD800 && v < 0xDC00 && p->p[0] == '\\' && p->p[1] == 'u' && (lo = hex4(p->p + 2, p->end)) >= 0xDC00 && lo < 0xE000) { v = 0x10000 + ((v - 0xD800) << 10) + lo - 0xDC00; p->p += 6; }
            if (v >= 0xD800 && v < 0xE000) v = 0xFFFD;                    /* half a pair is not a character */
            char u[4]; int k = utf8_encode((u32)v, u);
            memcpy(o, u, (size_t)k); o += k;
        } else if (map && (map - base) % 2 == 0) { *o++ = map[1]; p->p += 2; }
        else { fail(p, "Unknown escape. Use \\\\ for a backslash."); return NULL; }
    }
    p->p++;
    *o = 0;
    *len = (size_t)(o - out);
    return out;
}
static JNode *value(P *p) {
    ws(p);
    if (p->p >= p->end) return fail(p, "The file ends too early. A value is missing here.");
    if (++p->depth > 200) return fail(p, "Nested too deeply.");
    JNode *n = alloc(p, sizeof *n);
    memset(n, 0, sizeof *n);
    char c = *p->p;
    if (c == '{' || c == '[') {
        char close = c == '{' ? '}' : ']';
        n->type = c == '{' ? J_OBJ : J_ARR;
        JNode **tail = &n->child;
        p->p++; ws(p);
        if (p->p < p->end && *p->p == close) { p->p++; p->depth--; return n; }
        for (;;) {
            char *key = NULL; size_t kl;
            ws(p);
            if (close == '}') {
                if (p->p < p->end && *p->p == '}') return fail(p, "Remove the comma before }.");
                if (p->p >= p->end || *p->p != '"') return fail(p, "Expected a property name in double quotes.");
                if (!(key = string(p, &kl))) return NULL;
                ws(p);
                if (p->p >= p->end || *p->p != ':') return fail(p, "Expected : after the property name.");
                p->p++;
            } else if (p->p < p->end && *p->p == ']') return fail(p, "Remove the comma before ].");
            JNode *v = value(p);
            if (!v) return NULL;
            v->key = key; *tail = v; tail = &v->next;
            ws(p);
            if (p->p < p->end && *p->p == ',') { p->p++; continue; }
            if (p->p < p->end && *p->p == close) { p->p++; p->depth--; return n; }
            return fail(p, close == '}' ? "Expected , or } here." : "Expected , or ] here.");
        }
    }
    if (c == '"') { char *s = string(p, &n->len); if (!s) return NULL; n->type = J_STR; n->str = s; p->depth--; return n; }
    static const struct { const char *w; JType t; double v; } words[] = {{"true", J_BOOL, 1}, {"false", J_BOOL, 0}, {"null", J_NULL, 0}};
    for (int i = 0; i < 3; i++) { size_t l = strlen(words[i].w); if ((size_t)(p->end - p->p) >= l && !memcmp(p->p, words[i].w, l)) { n->type = words[i].t; n->num = words[i].v; p->p += l; p->depth--; return n; } }
    if (c == '-' || (c >= '0' && c <= '9')) {
        char tmp[64]; size_t l = strspn(p->p, "+-0123456789.eE");
        l = MIN(l, sizeof tmp - 1);
        memcpy(tmp, p->p, l); tmp[l] = 0;
        char *e; n->num = strtod(tmp, &e);
        if (e == tmp || *e) return fail(p, "This number is not valid.");
        n->type = J_NUM; p->p += l; p->depth--;
        return n;
    }
    return fail(p, c == '\'' ? "JSON uses double quotes, not single quotes." : "Unexpected text. Strings need double quotes.");
}
JNode *json_parse(const char *s, size_t n, JMem **mem, JError *err) {
    P p = {.s = s, .p = s, .end = s + n, .mem = mem, .err = err};
    *mem = NULL;
    if (err) *err = (JError){0};
    JNode *r = value(&p);
    if (r) { ws(&p); if (p.p < p.end) r = fail(&p, "Extra text after the end of the JSON value."); }
    return r;
}
void json_free(JMem *m) { while (m) { JMem *n = m->next; free(m); m = n; } }
const JNode *json_get(const JNode *o, const char *key) {
    if (o && o->type == J_OBJ) for (const JNode *c = o->child; c; c = c->next) if (str_eq(c->key, key)) return c;
    return NULL;
}
const char *json_str(const JNode *o, const char *key, const char *def) { const JNode *v = json_get(o, key); return v && v->type == J_STR ? v->str : def; }
double json_num(const JNode *o, const char *key, double def) { const JNode *v = json_get(o, key); return v && (v->type == J_NUM || v->type == J_BOOL) ? v->num : def; }
void json_quote(Buf *b, const char *s, size_t n) {
    buf_putc(b, '"');
    for (size_t i = 0; i < n; i++) {
        u8 c = (u8)s[i];
        if (c == '"' || c == '\\') { buf_putc(b, '\\'); buf_putc(b, (char)c); }
        else if (c == '\n') buf_puts(b, "\\n"); else if (c == '\t') buf_puts(b, "\\t"); else if (c == '\r') buf_puts(b, "\\r");
        else if (c < 32) buf_printf(b, "\\u%04x", c);
        else buf_putc(b, (char)c);
    }
    buf_putc(b, '"');
}
