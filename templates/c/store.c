/* store.c - see store.h. */
#include "store.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
@@if db.sqlite
#include <sqlite3.h>
@@elif db.odbc
#ifdef _WIN32
#include <windows.h>
#endif
#include <sql.h>
#include <sqlext.h>
@@end

const Collection schema[] = {
@@for c in collections
    {"@@{c.name}", "@@{c.read}", "@@{c.create}", "@@{c.parent}", {
@@for f in c.fields
        {"@@{f.name}", "@@{f.type}", @@{?f.required:true}@@{?!f.required:false}},
@@end
        {0}}},
@@end
    {0},
};
const Collection *collection(const char *name) {
    for (const Collection *c = schema; c->name; c++) if (!strcmp(c->name, name)) return c;
    return NULL;
}
const char *data_file(const char *name) {
    static char path[4096];
    const char *dir = getenv("APP_DATA_DIR");
    if (dir) snprintf(path, sizeof path, "%s/%s", dir, name);
    else {
        char inside[256];
        snprintf(inside, sizeof inside, "data/%s", name);
        snprintf(path, sizeof path, "%s", project_file(inside));
    }
    return path;
}
@@if db.file

/* Every collection is loaded on first use and stays in memory. */
static struct { char name[64]; Json *rows; } tables[32];

static Json **rows_of(const char *name) {
    int i = 0;
    while (tables[i].rows && strcmp(tables[i].name, name)) i++;
    if (!tables[i].rows) {
        char file[80];
        snprintf(file, sizeof file, "%s.json", name);
        char *text = read_file(data_file(file), NULL);
        Json *rows = text ? json_parse(text, NULL) : NULL;
        free(text);
        snprintf(tables[i].name, sizeof tables[i].name, "%s", name);
        tables[i].rows = rows ? rows : json_new(JSON_ARRAY, NULL);
    }
    return &tables[i].rows;
}
static bool save(const char *name) {
    char file[80];
    Buf b = {0};
    json_write(&b, *rows_of(name), 0, 0);
    snprintf(file, sizeof file, "%s.json", name);
    bool ok = write_file(data_file(file), b.p, b.n);
    free(b.p);
    return ok;
}
bool store_open(void) {
    make_dir(data_file(""));
    return true;
}
Json *store_find(const char *name, const char *k1, const char *v1, const char *k2, const char *v2, const char *q, long limit, long offset, long *total) {
    const Collection *c = collection(name);
    Json *rows = *rows_of(name), *out = json_new(JSON_ARRAY, NULL);
    size_t n = 0, i = 0;
    for (Json *r = rows->child; r; r = r->next) n++;
    Json **all = mem(NULL, (n + 1) * sizeof *all);          /* the list is singly linked: newest first needs an index */
    for (Json *r = rows->child; r; r = r->next) all[i++] = r;
    long hits = 0;
    while (i--) {
        bool hit = (!k1 || !strcmp(json_text(all[i], k1), v1)) && (!k2 || !strcmp(json_text(all[i], k2), v2));
        if (hit && q && *q) {
            hit = false;
            for (const Field *f = c ? c->fields : NULL; f && f->name; f++) hit |= find_nocase(json_text(all[i], f->name), q) != NULL;
        }
        if (!hit) continue;
        if (hits >= offset && hits < offset + limit) json_put(out, NULL, json_copy(all[i]));
        hits++;
    }
    free(all);
    if (total) *total = hits;
    return out;
}
bool store_insert(const char *name, const Json *record) {
    json_put(*rows_of(name), NULL, json_copy(record));
    return save(name);
}
bool store_update(const char *name, const char *id, const Json *values) {
    for (Json *r = (*rows_of(name))->child; r; r = r->next) if (!strcmp(json_text(r, "id"), id))
        for (const Json *v = values->child; v; v = v->next) json_put(r, v->key, json_copy(v));
    return save(name);
}
static void remove_where(const char *name, const char *key, const char *value) {
    Json *rows = *rows_of(name), **at = &rows->child;
    rows->last = NULL;
    while (*at) {
        Json *r = *at;
        if (strcmp(json_text(r, key), value)) { rows->last = r; at = &r->next; continue; }
        for (const Collection *c = schema; c->name; c++) if (!strcmp(c->parent, name)) remove_where(c->name, "parent_id", json_text(r, "id"));
        *at = r->next;
        r->next = NULL;
        json_free(r);
        save(name);
    }
}
bool store_delete(const char *name, const char *id) {
    remove_where(name, "id", id);
    return true;
}
@@else

/* ---- one statement: text with ? placeholders, values as strings, a kind per column --------------- */
enum { TEXT = 't', INT = 'i', NUMBER = 'n', BOOL = 'b' };
typedef struct { const char *v[48]; char kind[48]; int n; } Values;    /* v == NULL: SQL NULL */

static void bind(Values *a, char kind, const char *v) {
    if (a->n < 48) { a->kind[a->n] = kind; a->v[a->n++] = v; }
}
static char kind_of(const char *table, const char *column) {
    if (!strcmp(column, "created_at")) return INT;
    const Collection *c = collection(table);
    for (const Field *f = c ? c->fields : NULL; f && f->name; f++) if (!strcmp(f->name, column)) return !strcmp(f->type, "number") ? NUMBER : !strcmp(f->type, "bool") ? BOOL : TEXT;
    return TEXT;
}
static int columns(const char *table, const char *out[24]) {
    static const char *const base[] = {"id", "parent_id", "user_id", "author", "created_at"};
@@if auth
    static const char *const users[] = {"id", "name", "email", "password", "role", "created_at"};
    if (!strcmp(table, "users")) { memcpy(out, users, sizeof users); return 6; }
@@end
    memcpy(out, base, sizeof base);
    int n = 5;
    const Collection *c = collection(table);
    for (const Field *f = c ? c->fields : NULL; f && f->name; f++) out[n++] = f->name;
    return n;
}
static void put_cell(Json *row, const char *column, char kind, const char *text) {
    if (kind == BOOL) json_put(row, column, json_new(text && strcmp(text, "0") ? JSON_TRUE : JSON_FALSE, NULL));
    else if (kind == TEXT) json_put(row, column, json_new(JSON_STRING, text ? text : ""));
    else json_put(row, column, text ? json_new(JSON_NUMBER, text) : json_new(JSON_NULL, NULL));
}
@@if db.sqlite

static sqlite3 *db;

bool store_open(void) {
    make_dir(data_file(""));
    char *tables = read_file(project_file("database/schema.sql"), NULL), *error = NULL;
    bool ok = tables && sqlite3_open(data_file("app.db"), &db) == SQLITE_OK && sqlite3_exec(db, tables, NULL, NULL, &error) == SQLITE_OK;
    if (!ok) fprintf(stderr, "database: %s\n", error ? error : db ? sqlite3_errmsg(db) : "database/schema.sql is missing");
    sqlite3_free(error);
    free(tables);
    return ok;
}
/* Returns the rows, or NULL on error. names may be NULL for statements without a result. */
static Json *query(const char *sql, const Values *a, const char *table, const char *const *names, int n) {
    sqlite3_stmt *s;
    if (sqlite3_prepare_v2(db, sql, -1, &s, NULL) != SQLITE_OK) { fprintf(stderr, "database: %s\n", sqlite3_errmsg(db)); return NULL; }
    for (int i = 0; i < a->n; i++) {
        if (!a->v[i]) sqlite3_bind_null(s, i + 1);
        else if (a->kind[i] == TEXT) sqlite3_bind_text(s, i + 1, a->v[i], -1, SQLITE_TRANSIENT);
        else if (a->kind[i] == NUMBER) sqlite3_bind_double(s, i + 1, strtod(a->v[i], NULL));
        else sqlite3_bind_int64(s, i + 1, strtoll(a->v[i], NULL, 10));
    }
    Json *rows = json_new(JSON_ARRAY, NULL);
    int step;
    while ((step = sqlite3_step(s)) == SQLITE_ROW) {
        Json *row = json_put(rows, NULL, json_new(JSON_OBJECT, NULL));
        for (int i = 0; i < n; i++) {
            char kind = kind_of(table, names[i]), number[40];
            const char *text = (const char *)sqlite3_column_text(s, i);
            if (kind == NUMBER && text) { snprintf(number, sizeof number, "%.15g", sqlite3_column_double(s, i)); text = number; }
            put_cell(row, names[i], kind, text);
        }
    }
    if (step != SQLITE_DONE) { fprintf(stderr, "database: %s\n", sqlite3_errmsg(db)); json_free(rows); rows = NULL; }
    sqlite3_finalize(s);
    return rows;
}
@@else

static SQLHENV env;
static SQLHDBC link;

static void explain(SQLSMALLINT type, SQLHANDLE h) {
    SQLCHAR state[6], text[512];
    SQLINTEGER code;
    SQLSMALLINT n;
    if (SQL_SUCCEEDED(SQLGetDiagRec(type, h, 1, state, &code, text, sizeof text, &n))) fprintf(stderr, "database: %s\n", (char *)text);
}
static bool connect_db(void) {
    Buf c = {0};
    SQLCHAR out[1024];
    SQLSMALLINT n;
    buf_printf(&c, "Driver={%s};Server=%s@@{?db.mssql:,}@@{?!db.mssql:;Port=}%s;Database=%s;Uid=%s;Pwd={%s};@@{?db.mssql:TrustServerCertificate=yes;}@@{?db.my:CharSet=utf8mb4;}", config("db_driver", ""), config("db_host", "@@{db.host}"), config("db_port", "@@{db.port}"), config("db_name", "@@{db.database}"), config("db_user", "@@{db.user}"), config("db_password", ""));
    if (link) { SQLDisconnect(link); SQLFreeHandle(SQL_HANDLE_DBC, link); link = NULL; }
    if (!env) { SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &env); SQLSetEnvAttr(env, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, 0); }
    SQLAllocHandle(SQL_HANDLE_DBC, env, &link);
    bool ok = SQL_SUCCEEDED(SQLDriverConnect(link, NULL, (SQLCHAR *)c.p, SQL_NTS, out, sizeof out, &n, SQL_DRIVER_NOPROMPT));
    if (!ok) explain(SQL_HANDLE_DBC, link);
    free(c.p);
    return ok;
}
bool store_open(void) {
    make_dir(data_file(""));
    return connect_db();
}
/* Returns the rows, or NULL on error. names may be NULL for statements without a result. */
static Json *query(const char *sql, const Values *a, const char *table, const char *const *names, int n) {
    for (int attempt = 0; attempt < 2; attempt++) {
        SQLHSTMT s;
        SQLLEN size[48], got;
        if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, link, &s))) { if (attempt || !connect_db()) return NULL; continue; }
        for (int i = 0; i < a->n; i++) {
            size[i] = a->v[i] ? (SQLLEN)strlen(a->v[i]) : SQL_NULL_DATA;
            SQLSMALLINT type = a->kind[i] == TEXT ? SQL_WLONGVARCHAR : a->kind[i] == NUMBER ? SQL_DOUBLE : a->kind[i] == INT ? SQL_BIGINT : SQL_SMALLINT;
            if (a->kind[i] == TEXT && (size[i] < 250)) type = SQL_VARCHAR;
            SQLBindParameter(s, (SQLUSMALLINT)(i + 1), SQL_PARAM_INPUT, SQL_C_CHAR, type, size[i] > 0 ? (SQLULEN)size[i] : 1, 0, (SQLPOINTER)(a->v[i] ? a->v[i] : ""), size[i] > 0 ? size[i] : 0, &size[i]);
        }
        if (!SQL_SUCCEEDED(SQLExecDirect(s, (SQLCHAR *)sql, SQL_NTS))) {
            SQLUINTEGER dead = SQL_CD_FALSE;
            SQLGetConnectAttr(link, SQL_ATTR_CONNECTION_DEAD, &dead, 0, NULL);
            explain(SQL_HANDLE_STMT, s);
            SQLFreeHandle(SQL_HANDLE_STMT, s);
            if (dead == SQL_CD_TRUE && !attempt && connect_db()) continue;       /* the server had closed an idle connection */
            return NULL;
        }
        Json *rows = json_new(JSON_ARRAY, NULL);
        while (n && SQL_SUCCEEDED(SQLFetch(s))) {
            Json *row = json_put(rows, NULL, json_new(JSON_OBJECT, NULL));
            for (int i = 0; i < n; i++) {
                Buf cell = {0};
                char part[4096];
                bool null = false;
                while (SQL_SUCCEEDED(SQLGetData(s, (SQLUSMALLINT)(i + 1), SQL_C_CHAR, part, sizeof part, &got))) { if (got == SQL_NULL_DATA) { null = true; break; } buf_puts(&cell, part); }
                char *text = buf_take(&cell);
                put_cell(row, names[i], kind_of(table, names[i]), null ? NULL : text);
                free(text);
            }
        }
        SQLFreeHandle(SQL_HANDLE_STMT, s);
        return rows;
    }
    return NULL;
}
@@end

Json *store_find(const char *name, const char *k1, const char *v1, const char *k2, const char *v2, const char *q, long limit, long offset, long *total) {
    const char *cols[24], *count_name[] = {"created_at"};       /* created_at: read the count as a whole number */
    int n = columns(name, cols);
    Buf cond = {0}, sql = {0}, like = {0};
    Values a = {0};
    if (k1) { buf_printf(&cond, " WHERE %s = ?", k1); bind(&a, TEXT, v1); }
    if (k2) { buf_printf(&cond, "%s %s = ?", cond.n ? " AND" : " WHERE", k2); bind(&a, TEXT, v2); }
    if (q && *q) {
        buf_printf(&like, "%%%s%%", q);
        for (char *c = like.p; *c; c++) if (*c >= 'A' && *c <= 'Z') *c += 32;
        const Collection *c = collection(name);
        int words = 0;
        for (const Field *f = c ? c->fields : NULL; f && f->name; f++) if (kind_of(name, f->name) == TEXT) {
            buf_printf(&cond, "%sLOWER(%s) LIKE ?", words++ ? " OR " : cond.n ? " AND (" : " WHERE (", f->name);
            bind(&a, TEXT, like.p);
        }
        if (words) buf_putc(&cond, ')');
    }
    buf_printf(&sql, "SELECT COUNT(*) FROM %s%s", name, cond.p ? cond.p : "");
    Json *count = total ? query(sql.p, &a, name, count_name, 1) : NULL;
    if (total) *total = count && count->child ? strtol(json_text(count->child, "created_at"), NULL, 10) : 0;
    json_free(count);
    sql.n = 0;
    buf_puts(&sql, "SELECT ");
    for (int i = 0; i < n; i++) buf_printf(&sql, "%s%s", i ? ", " : "", cols[i]);
@@if db.mssql
    buf_printf(&sql, " FROM %s%s ORDER BY created_at DESC, id DESC OFFSET %ld ROWS FETCH NEXT %ld ROWS ONLY", name, cond.p ? cond.p : "", offset, limit);
@@else
    buf_printf(&sql, " FROM %s%s ORDER BY created_at DESC, id DESC LIMIT %ld OFFSET %ld", name, cond.p ? cond.p : "", limit, offset);
@@end
    Json *rows = query(sql.p, &a, name, cols, n);
    free(cond.p);
    free(sql.p);
    free(like.p);
    return rows;
}
/* The value of a column in the form bind() expects. */
static void bind_member(Values *a, const char *table, const char *column, const Json *record) {
    char kind = kind_of(table, column);
    const char *v = json_text(record, column);
    bind(a, kind, kind == BOOL ? (!strcmp(v, "true") ? "1" : "0") : kind == NUMBER && !*v ? NULL : v);
}
bool store_insert(const char *name, const Json *record) {
    const char *cols[24];
    int n = columns(name, cols);
    Buf sql = {0};
    Values a = {0};
    buf_printf(&sql, "INSERT INTO %s (", name);
    for (int i = 0; i < n; i++) { buf_printf(&sql, "%s%s", i ? ", " : "", cols[i]); bind_member(&a, name, cols[i], record); }
    buf_puts(&sql, ") VALUES (");
    for (int i = 0; i < n; i++) buf_puts(&sql, i ? ", ?" : "?");
    buf_putc(&sql, ')');
    Json *done = query(sql.p, &a, name, NULL, 0);
    free(sql.p);
    json_free(done);
    return done != NULL;
}
bool store_update(const char *name, const char *id, const Json *values) {
    Buf sql = {0};
    Values a = {0};
    if (!values->child) return true;
    buf_printf(&sql, "UPDATE %s SET ", name);
    for (const Json *v = values->child; v; v = v->next) { buf_printf(&sql, "%s%s = ?", v == values->child ? "" : ", ", v->key); bind_member(&a, name, v->key, values); }
    buf_puts(&sql, " WHERE id = ?");
    bind(&a, TEXT, id);
    Json *done = query(sql.p, &a, name, NULL, 0);
    free(sql.p);
    json_free(done);
    return done != NULL;
}
bool store_delete(const char *name, const char *id) {
    for (const Collection *c = schema; c->name; c++) if (!strcmp(c->parent, name)) {
        Json *kids = store_find(c->name, "parent_id", id, NULL, NULL, NULL, 100000, 0, NULL);
        for (Json *k = kids ? kids->child : NULL; k; k = k->next) store_delete(c->name, json_text(k, "id"));
        json_free(kids);
    }
    char sql[128];
    Values a = {0};
    snprintf(sql, sizeof sql, "DELETE FROM %s WHERE id = ?", name);
    bind(&a, TEXT, id);
    Json *done = query(sql, &a, name, NULL, 0);
    json_free(done);
    return done != NULL;
}
@@end
