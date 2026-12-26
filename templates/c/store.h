/* store.h - storage. The rest of the app only uses these functions.
@@if db.file
 * Records live in one JSON file per collection inside data/. Writes are atomic.
@@else
 * SQL is built from the schema table; values always travel as parameters.
@@end
 * None of them is thread-safe: the server calls them while holding its lock. */
#ifndef STORE_H
#define STORE_H
#include "json.h"

typedef struct { const char *name, *type; bool required; } Field;
/* One kind of record and who may do what with it. */
typedef struct { const char *name, *read, *create, *parent; Field fields[14]; } Collection;
extern const Collection schema[];                       /* ends with a NULL name */
const Collection *collection(const char *name);

const char *data_file(const char *name);                /* path inside the data folder, static buffer */
bool store_open(void);
/* Newest first. key1/key2: exact matches, NULL for none. q: text any field may contain.
 * Returns an array (free it) and the number of all matches, or NULL when storage failed. */
Json *store_find(const char *name, const char *key1, const char *value1, const char *key2, const char *value2, const char *q, long limit, long offset, long *total);
bool store_insert(const char *name, const Json *record);
bool store_update(const char *name, const char *id, const Json *values);
bool store_delete(const char *name, const char *id);    /* also deletes everything that belongs to it */
#endif
