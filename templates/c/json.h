/* json.h - a small JSON tree. Objects keep their order, numbers keep their exact text. */
#ifndef JSON_H
#define JSON_H
#include "util.h"

typedef enum { JSON_NULL, JSON_FALSE, JSON_TRUE, JSON_NUMBER, JSON_STRING, JSON_ARRAY, JSON_OBJECT } JsonType;
typedef struct Json {
    JsonType type;
    char *key, *text;                 /* text: string content or the digits of a number */
    struct Json *child, *last, *next;
} Json;

Json *json_parse(const char *text, char **error);      /* NULL and a message on bad input */
Json *json_new(JsonType type, const char *text);       /* text may be NULL */
Json *json_put(Json *parent, const char *key, Json *child);  /* appends or replaces; returns child */
Json *json_copy(const Json *j);
void json_free(Json *j);
Json *json_get(const Json *object, const char *key);
const char *json_text(const Json *object, const char *key);  /* "" when missing or null */
void json_quote(Buf *b, const char *s);
void json_write(Buf *b, const Json *j, int indent, int depth);  /* indent 0: compact */
bool json_is_number(const char *s);
#endif
