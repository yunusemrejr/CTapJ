/* json.c - parser and writer for json.h. */
#include "json.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const char *start, *p, *error; int depth; } Parser;

Json *json_new(JsonType type, const char *text) {
    Json *j = mem(NULL, sizeof *j);
    *j = (Json){.type = type, .text = text ? dup_text(text) : NULL};
    return j;
}
void json_free(Json *j) {
    while (j) {
        Json *next = j->next;
        json_free(j->child);
        free(j->key);
        free(j->text);
        free(j);
        j = next;
    }
}
Json *json_get(const Json *o, const char *key) {
    for (Json *c = o ? o->child : NULL; c; c = c->next) if (c->key && !strcmp(c->key, key)) return c;
    return NULL;
}
Json *json_put(Json *parent, const char *key, Json *child) {
    if (!child->key) child->key = key ? dup_text(key) : NULL;
    for (Json **at = &parent->child; key && *at; at = &(*at)->next) if (!strcmp((*at)->key, key)) {
        Json *old = *at;                                   /* replace in place, keeping the order */
        child->next = old->next;
        if (parent->last == old) parent->last = child;
        *at = child;
        old->next = NULL;
        json_free(old);
        return child;
    }
    if (parent->last) parent->last->next = child; else parent->child = child;
    parent->last = child;
    return child;
}
Json *json_copy(const Json *j) {
    Json *c = json_new(j->type, j->text);
    if (j->key) c->key = dup_text(j->key);
    for (const Json *k = j->child; k; k = k->next) {
        Json *kid = json_copy(k);
        if (c->last) c->last->next = kid; else c->child = kid;
        c->last = kid;
    }
    return c;
}
const char *json_text(const Json *o, const char *key) {
    const Json *v = json_get(o, key);
    return !v || v->type == JSON_NULL ? "" : v->type == JSON_TRUE ? "true" : v->type == JSON_FALSE ? "false" : v->text ? v->text : "";
}

static void space(Parser *p) { while (*p->p == ' ' || *p->p == '\n' || *p->p == '\r' || *p->p == '\t') p->p++; }
static bool fail(Parser *p, const char *message) { if (!p->error) p->error = message; return false; }

static bool string(Parser *p, char **out) {
    Buf b = {0};
    for (p->p++; *p->p != '"'; p->p++) {
        unsigned char c = (unsigned char)*p->p;
        if (!c) { free(b.p); return fail(p, "this string is never closed"); }
        if (c < 32) { free(b.p); return fail(p, "line breaks are not allowed inside a string"); }
        if (c != '\\') { buf_putc(&b, (char)c); continue; }
        c = (unsigned char)*++p->p;
        const char *from = "\"\\/bfnrt", *hit = c ? strchr(from, c) : NULL;
        if (hit) { buf_putc(&b, "\"\\/\b\f\n\r\t"[hit - from]); continue; }
        unsigned code = 0, low = 0;
        if (c != 'u' || sscanf(p->p + 1, "%4x", &code) != 1) { free(b.p); return fail(p, "unknown escape"); }
        p->p += 4;
        if (code >= 0xD800 && code < 0xDC00 && p->p[1] == '\\' && p->p[2] == 'u' && sscanf(p->p + 3, "%4x", &low) == 1) { code = 0x10000 + ((code - 0xD800) << 10) + low - 0xDC00; p->p += 6; }
        char u[5] = {0};
        if (code < 0x80) u[0] = (char)code;
        else if (code < 0x800) { u[0] = (char)(0xC0 | code >> 6); u[1] = (char)(0x80 | (code & 63)); }
        else if (code < 0x10000) { u[0] = (char)(0xE0 | code >> 12); u[1] = (char)(0x80 | (code >> 6 & 63)); u[2] = (char)(0x80 | (code & 63)); }
        else { u[0] = (char)(0xF0 | code >> 18); u[1] = (char)(0x80 | (code >> 12 & 63)); u[2] = (char)(0x80 | (code >> 6 & 63)); u[3] = (char)(0x80 | (code & 63)); }
        buf_puts(&b, u);
    }
    p->p++;
    *out = buf_take(&b);
    return true;
}
static Json *value(Parser *p) {
    space(p);
    char c = *p->p;
    if (++p->depth > 200) { fail(p, "nested too deeply"); return NULL; }
    if (c == '{' || c == '[') {
        char close = c == '{' ? '}' : ']';
        Json *j = json_new(c == '{' ? JSON_OBJECT : JSON_ARRAY, NULL);
        p->p++;
        space(p);
        while (*p->p != close || j->child) {
            char *key = NULL;
            space(p);
            if (close == '}') {
                if (*p->p != '"') { fail(p, "expected a name in double quotes"); break; }
                if (!string(p, &key)) break;
                space(p);
                if (*p->p != ':') { free(key); fail(p, "expected :"); break; }
                p->p++;
            }
            Json *v = value(p);
            if (!v) { free(key); break; }
            json_put(j, key, v);
            free(key);
            space(p);
            if (*p->p == close) break;
            if (*p->p != ',') { fail(p, close == '}' ? "expected , or }" : "expected , or ]"); break; }
            p->p++;
        }
        if (p->error) { json_free(j); return NULL; }
        p->p++;
        p->depth--;
        return j;
    }
    p->depth--;
    if (c == '"') {
        char *text;
        if (!string(p, &text)) return NULL;
        Json *j = json_new(JSON_STRING, NULL);
        j->text = text;
        return j;
    }
    static const struct { const char *word; JsonType type; } words[] = {{"true", JSON_TRUE}, {"false", JSON_FALSE}, {"null", JSON_NULL}};
    for (int i = 0; i < 3; i++) if (starts_with(p->p, words[i].word)) { p->p += strlen(words[i].word); return json_new(words[i].type, NULL); }
    size_t n = strspn(p->p, "+-0123456789.eE");
    char *digits = dup_part(p->p, n);
    Json *j = json_is_number(digits) ? json_new(JSON_NUMBER, digits) : NULL;
    free(digits);
    if (!j) fail(p, *p->p ? "unexpected text" : "the text ends too early"); else p->p += n;
    return j;
}
Json *json_parse(const char *text, char **error) {
    Parser p = {.start = text, .p = text};
    Json *j = value(&p);
    if (j) {
        space(&p);
        if (*p.p) { fail(&p, "extra text after the end"); json_free(j); j = NULL; }
    }
    if (!j && error) {
        int line = 1, column = 1;
        for (const char *c = p.start; c < p.p; c++) if (*c == '\n') { line++; column = 1; } else column++;
        Buf b = {0};
        buf_printf(&b, "Line %d, column %d: %s", line, column, p.error);
        *error = buf_take(&b);
    }
    return j;
}

/* Codes with leading zeros, like 007, are not numbers in JSON. */
bool json_is_number(const char *s) {
    if (*s == '-') s++;
    if (!isdigit((unsigned char)*s) || (*s == '0' && isdigit((unsigned char)s[1]))) return false;
    while (isdigit((unsigned char)*s)) s++;
    if (*s == '.') { if (!isdigit((unsigned char)*++s)) return false; while (isdigit((unsigned char)*s)) s++; }
    if (*s == 'e' || *s == 'E') { s++; if (*s == '+' || *s == '-') s++; if (!isdigit((unsigned char)*s)) return false; while (isdigit((unsigned char)*s)) s++; }
    return !*s;
}
void json_quote(Buf *b, const char *s) {
    buf_putc(b, '"');
    for (; *s; s++) {
        const char *from = "\"\\\n\r\t", *hit = strchr(from, *s);
        if (hit) { buf_putc(b, '\\'); buf_putc(b, "\"\\nrt"[hit - from]); }
        else if ((unsigned char)*s < 32) buf_printf(b, "\\u%04x", *s);
        else buf_putc(b, *s);
    }
    buf_putc(b, '"');
}
static void newline(Buf *b, int indent, int depth) {
    if (!indent) return;
    buf_putc(b, '\n');
    for (int i = 0; i < indent * depth; i++) buf_putc(b, ' ');
}
void json_write(Buf *b, const Json *j, int indent, int depth) {
    switch (j->type) {
    case JSON_NULL: buf_puts(b, "null"); return;
    case JSON_TRUE: buf_puts(b, "true"); return;
    case JSON_FALSE: buf_puts(b, "false"); return;
    case JSON_NUMBER: buf_puts(b, j->text); return;
    case JSON_STRING: json_quote(b, j->text); return;
    default: break;
    }
    bool object = j->type == JSON_OBJECT;
    buf_putc(b, object ? '{' : '[');
    for (const Json *c = j->child; c; c = c->next) {
        newline(b, indent, depth + 1);
        if (object) { json_quote(b, c->key); buf_puts(b, indent ? ": " : ":"); }
        json_write(b, c, indent, depth + 1);
        if (c->next) buf_putc(b, ',');
    }
    if (j->child) newline(b, indent, depth);
    buf_putc(b, object ? '}' : ']');
}
