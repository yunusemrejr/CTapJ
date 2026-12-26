/* json.h - a small JSON reader. Used for project files and for the editor's checks. */
#ifndef CTAPJ_JSON_H
#define CTAPJ_JSON_H
#include "base.h"

typedef enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ } JType;
typedef struct JNode {
    JType type;
    const char *key;            /* for members of an object */
    const char *str; size_t len; /* J_STR: decoded, NUL-terminated */
    double num;                 /* J_NUM, and 0/1 for J_BOOL */
    struct JNode *child, *next;
} JNode;
typedef struct { int pos; const char *msg; } JError;     /* byte offset of the problem */

/* Nodes live in memory owned by *mem (a chain freed by json_free). NULL on error. */
typedef struct JMem JMem;
JNode *json_parse(const char *s, size_t n, JMem **mem, JError *err);
void   json_free(JMem *mem);

const JNode *json_get(const JNode *o, const char *key);   /* NULL-safe */
const char  *json_str(const JNode *o, const char *key, const char *def);
double       json_num(const JNode *o, const char *key, double def);
void         json_quote(Buf *b, const char *s, size_t n);  /* appends a quoted, escaped string */
#endif
